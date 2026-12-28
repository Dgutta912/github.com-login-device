// Offline DSP proof battery — same DSP code as plugin. Labelled offline;
// pass here is NOT a LUNA pass. Prints measured numbers, exit 1 on any fail.
#include "../Source/Teach.h"
#include <cstdio>
#include <chrono>
using namespace gutta;
static int fails=0, checks=0;
static void check(const char* name,bool ok,double val,const char* unit=""){
    checks++; std::printf("%s %-52s %12.4f %s\n",ok?"PASS":"FAIL",name,val,unit); if(!ok)fails++; }
struct Rig{ Engine e; std::vector<float> il,ir,ol,or_;
    Rig(double sr=48000,int inCh=2,int outCh=2){e.prepare(sr,512,inCh,outCh);}
    void run(const Params&p,int n,const std::vector<float>&inL,const std::vector<float>&inR){
        il=inL;ir=inR;ol.assign(n,0);or_.assign(n,0);
        const float* ins[2]={il.data(),ir.data()}; float* outs[2]={ol.data(),or_.data()};
        for(int off=0;off<n;off+=512){int m=std::min(512,n-off);
            const float* ii[2]={il.data()+off,ir.data()+off}; float* oo[2]={ol.data()+off,or_.data()+off};
            e.process(ii,oo,m,p);} (void)ins;(void)outs; } };
static std::vector<float> sine(int n,double f,double sr=48000,float amp=0.5f){
    std::vector<float>v(n); for(int i=0;i<n;i++)v[i]=amp*std::sin(2*M_PI*f*i/sr); return v; }
static double rms(const std::vector<float>&v,int a=0,int b=-1){ if(b<0)b=v.size();
    double s=0; for(int i=a;i<b;i++)s+=(double)v[i]*v[i]; return std::sqrt(s/std::max(1,b-a)); }
static double thd(const std::vector<float>&v,double f,double sr=48000){
    int n=v.size(); double fund=0,harm=0;
    for(int h=1;h<=8;h++){ double re=0,im=0;
        for(int i=0;i<n;i++){double ph=2*M_PI*f*h*i/sr; re+=v[i]*std::cos(ph); im-=v[i]*std::sin(ph);}
        double m=2*std::sqrt(re*re+im*im)/n; if(h==1)fund=m; else harm+=m*m; }
    return std::sqrt(harm)/std::max(1e-12,fund); }

int main(int argc,char**argv){
    const double SR=48000; Params def; def.analog_on=def.dyn_on=def.eq_on=def.delay_on=def.reverb_on=true;
    if(argc>1&&std::string(argv[1])=="--curve"){ // EQ curve CSV for screenshot
        EqCard eq; eq.prepare(SR); Params p; p.eq_mode=3; p.eq_low=3; p.eq_high=2; p.eq_air=4;
        for(int i=0;i<=60;i++){double f=20*std::pow(1000.0,i/60.0);
            std::printf("%.1f,%.3f\n",f,eq.responseDb(f,p));} return 0; }
    // 0 open state: all sections OFF, cranked amounts still dry null
    { Params open; check("default sections all OFF",!open.analog_on&&!open.dyn_on&&!open.eq_on&&!open.delay_on&&!open.reverb_on,0);
      open.analog_drive=9;open.dyn_comp=9;open.eq_low=12;open.delay_mix=90;open.reverb_mix=90;
      auto in=sine(48000,440,SR,0.4f); Rig r;r.run(open,48000,in,in);double res=0;
      for(int i=0;i<48000;i++)res=std::max(res,(double)std::abs(r.ol[i]-in[i]));
      check("open cranked = dry null dBFS",lin2db((float)res)<-120,lin2db((float)res),"dBFS");
      // one section ON only: delay on echoes, others off stay dry
      Params one=open;one.delay_on=true;one.delay_mix=100;one.delay_feedback=0;one.delay_sync=2;
      std::vector<float> imp(96000,0);imp[1000]=0.9f;Rig r1;r1.e.bpm=120;r1.run(one,96000,imp,imp);
      double echo=rms(r1.ol,13000,14000);
      check("only Delay ON echoes (250ms)",echo>0.001,echo); }
    // 1 null default + bypass + each section off
    { auto in=sine(48000,440); Rig r; r.run(def,48000,in,in);
      double res=0; for(int i=0;i<48000;i++)res=std::max(res,(double)std::abs(r.ol[i]-in[i]));
      check("default null residual dBFS",lin2db((float)res)<-120,lin2db((float)res),"dBFS");
      Params p=def;p.analog_drive=8;p.dyn_comp=8;p.eq_low=10;p.delay_mix=80;p.reverb_mix=80;p.bypass=true;
      Rig r2; r2.run(p,48000,in,in); res=0;
      for(int i=24000;i<48000;i++)res=std::max(res,(double)std::abs(r2.ol[i]-in[i]));
      check("bypass null residual dBFS (settled)",lin2db((float)res)<-100,lin2db((float)res),"dBFS"); }
    // 2 analog THD monotonic + gain comp + voice differs + warmth
    { auto in=sine(48000,200,SR,0.4f); double prev=-1; bool mono=true; double lvl0=0,lvl10=0;
      for(float d:{0.f,3.f,6.f,10.f}){Params p=def;p.analog_drive=d;Rig r;r.run(p,48000,in,in);
        double t=thd(std::vector<float>(r.ol.begin()+24000,r.ol.end()),200);
        if(t<prev-1e-4)mono=false; prev=t; if(d==0)lvl0=rms(r.ol,24000); if(d==10)lvl10=rms(r.ol,24000);
        std::printf("     drive %.0f THD %.4f rms %.4f\n",d,t,rms(r.ol,24000));}
      check("drive THD monotonic",mono,prev); check("drive gain-compensated +-2dB",std::abs(20*std::log10(lvl10/lvl0))<2,20*std::log10(lvl10/lvl0),"dB");
      Params pt=def;pt.analog_drive=7;pt.analog_voice=0; Params pu=pt;pu.analog_voice=1;
      Rig a,b; a.run(pt,48000,in,in); b.run(pu,48000,in,in);
      check("tape vs tube THD differs",std::abs(thd(std::vector<float>(a.ol.begin()+24000,a.ol.end()),200)-thd(std::vector<float>(b.ol.begin()+24000,b.ol.end()),200))>0.005,
            thd(std::vector<float>(a.ol.begin()+24000,a.ol.end()),200));
      Params pw=def;pw.analog_warmth=10; Rig w; auto in2=sine(48000,100,SR,0.4f);
      Rig w0; w0.run(def,48000,in2,in2); w.run(pw,48000,in2,in2);
      check("warmth changes low signal",std::abs(rms(w.ol,24000)-rms(w0.ol,24000))>0.005,rms(w.ol,24000)); }
    // 3 dynamics: comp GR/crest, gate, de-esser band-only, focus
    { std::vector<float> in(96000); for(int i=0;i<96000;i++){float a=(i/12000)%2?0.9f:0.05f; in[i]=a*std::sin(2*M_PI*300*i/SR);}
      Params p=def;p.dyn_comp=8; Rig r;r.run(p,96000,in,in);
      check("comp GR meter dB",r.e.dyn.grDb<-2,r.e.dyn.grDb,"dB");
      check("comp output bounded",rms(r.ol,48000)<0.95,rms(r.ol,48000));
      std::vector<float> g(96000,0.001f); for(int i=48000;i<96000;i++)g[i]=0.5f*std::sin(2*M_PI*300*i/SR);
      Params pg=def;pg.dyn_gate_on=true;pg.dyn_gate_amt=80; Rig rg;rg.run(pg,96000,g,g);
      check("gate attenuates quiet floor dB",20*std::log10(rms(rg.ol,24000,47000)/0.001)<-10,20*std::log10(rms(rg.ol,24000,47000)/0.001),"dB");
      check("gate passes loud phrase",rms(rg.ol,72000)>0.25,rms(rg.ol,72000));
      auto ess=sine(48000,6500,SR,0.6f), vow=sine(48000,300,SR,0.6f);
      Params pd=def;pd.dyn_deess_on=true;pd.dyn_deess_amt=100;
      Rig re,rv; re.run(pd,48000,ess,ess); rv.run(pd,48000,vow,vow);
      check("de-esser cuts ess band ratio",rms(re.ol,24000)/rms(ess,24000)<0.75,rms(re.ol,24000)/rms(ess,24000));
      check("de-esser leaves vowel ratio",rms(rv.ol,24000)/rms(vow,24000)>0.9,rms(rv.ol,24000)/rms(vow,24000));
      Params pf=p;pf.dyn_comp=4;pf.dyn_focus=true; Params pnf=pf;pnf.dyn_focus=false; Rig rf; auto pres=sine(96000,3500,SR,0.8f); rf.run(pf,96000,pres,pres);
      Rig rn; rn.run(pnf,96000,pres,pres);
      check("focus changes GR on presence",std::abs(rf.e.dyn.grDb-rn.e.dyn.grDb)>0.2,rf.e.dyn.grDb,"dB"); }
    // 4 EQ modes/shelves/air/curve
    { EqCard eq; eq.prepare(SR); Params p=def;
      check("HOLD@0 flat 100Hz dB",std::abs(eq.responseDb(100,p))<0.1,eq.responseDb(100,p),"dB");
      check("HOLD@0 flat 10kHz dB",std::abs(eq.responseDb(10000,p))<0.1,eq.responseDb(10000,p),"dB");
      double vals[4]; for(int m=0;m<4;m++){p=def;p.eq_mode=m;vals[m]=eq.responseDb(4000,p);
        std::printf("     mode %d resp@4k %.2f dB @500 %.2f\n",m,vals[m],eq.responseDb(500,p));}
      check("modes distinct @4k spread dB",std::abs(vals[3]-vals[0])>1.5,vals[3]-vals[0],"dB");
      p=def;p.eq_low=12; check("low shelf +12@60Hz dB",eq.responseDb(60,p)>9,eq.responseDb(60,p),"dB");
      p=def;p.eq_high=-12; check("high shelf -12@12k dB",eq.responseDb(12000,p)<-8,eq.responseDb(12000,p),"dB");
      p=def;p.eq_air=10; check("air +@16k dB",eq.responseDb(16000,p)>5,eq.responseDb(16000,p),"dB");
      check("air leaves 1k dB",std::abs(eq.responseDb(1000,p))<0.5,eq.responseDb(1000,p),"dB");
      // curve vs measured sine
      p=def;p.eq_mode=3;p.eq_low=3;p.eq_high=2;p.eq_air=4;
      auto in=sine(48000,4000,SR,0.3f); Rig r;r.run(p,48000,in,in);
      double meas=20*std::log10(rms(r.ol,24000)/rms(in,24000));
      check("curve vs measured @4k diff dB",std::abs(meas-eq.responseDb(4000,p))<0.35,meas-eq.responseDb(4000,p),"dB"); }
    // 5 delay timing sync/free, mix, feedback decay, ducking both
    { std::vector<float> imp(96000,0); imp[1000]=1.0f;
      for(auto [sync,expect] : std::vector<std::pair<int,double>>{{1,480},{2,240},{3,360}}){
        Params p=def;p.delay_sync=sync;p.delay_mix=100;p.delay_feedback=0; Rig r;r.e.bpm=125;
        r.run(p,96000,imp,imp); int peakAt=0;float pv=0;
        for(int i=2000;i<96000;i++)if(std::abs(r.ol[i])>pv){pv=std::abs(r.ol[i]);peakAt=i;}
        double ms=(peakAt-1000)*1000.0/SR;
        char nm[64];std::snprintf(nm,64,"delay sync%d echo ms @125bpm",sync);
        check(nm,std::abs(ms-expect)<2,ms,"ms"); }
      Params p=def;p.delay_sync=0;p.delay_time_ms=100;p.delay_mix=50;p.delay_feedback=90;
      Rig r;r.run(p,96000,imp,imp);
      double early=rms(r.ol,5000,20000),late=rms(r.ol,80000,96000);
      check("feedback 90% decays (late/early)",late<early*0.6,late/std::max(1e-9,early));
      // ducking: loud dry + delay/reverb returns vs no duck
      std::vector<float> loud(144000); for(int i=0;i<144000;i++)loud[i]=(i<48000?0.0f:0.8f)*std::sin(2*M_PI*250*i/SR);
      // burst then loud: measure wet in loud section via difference duck on/off
      Params pd=def;pd.delay_mix=60;pd.reverb_mix=60;pd.delay_ducking=100;pd.delay_sync=2;
      Params pn=pd;pn.delay_ducking=0;
      std::vector<float> sig(144000,0); for(int i=0;i<24000;i++)sig[i]=0.8f*std::sin(2*M_PI*250*i/SR);
      for(int i=48000;i<144000;i++)sig[i]=0.8f*std::sin(2*M_PI*250*i/SR);
      Rig rd,rn; rd.run(pd,144000,sig,sig); rn.run(pn,144000,sig,sig);
      double dd=0,nn=0; for(int i=96000;i<144000;i++){dd+=std::pow(rd.ol[i]-sig[i],2);nn+=std::pow(rn.ol[i]-sig[i],2);}
      check("ducking reduces returns ratio",std::sqrt(dd/nn)<0.85,std::sqrt(dd/nn)); }
    // 6 reverb RT60/predelay/types/size/mix null
    { std::vector<float> imp(48000*4,0); imp[100]=1.0f;
      Params p=def;p.reverb_mix=100;p.reverb_decay=1.8f;p.reverb_predelay=0;p.delay_on=false;
      Rig r;r.run(p,48000*4,imp,imp);
      auto bandRms=[&](double a,double b){return rms(r.ol,(int)(a*SR),(int)(b*SR));};
      double e0=bandRms(0.05,0.25),e1=bandRms(1.6,1.9);
      std::printf("     reverb rms .05-.25s %.5f 1.6-1.9s %.5f ratio dB %.1f\n",e0,e1,20*std::log10(e1/e0));
      check("reverb tail decays by ~decay time dB",20*std::log10(e1/e0)<-25,20*std::log10(e1/e0),"dB");
      check("reverb tail present early",e0>0.002,e0);
      Params pp=p;pp.reverb_predelay=200; Rig rp;rp.run(pp,48000*2,std::vector<float>(imp.begin(),imp.begin()+96000),std::vector<float>(imp.begin(),imp.begin()+96000));
      double pre=rms(rp.ol,480,8000),post=rms(rp.ol,12000,24000);
      check("predelay 200ms quiet before tail",pre<post*0.5,pre/std::max(1e-9,post));
      double tr[3]; for(int t=0;t<3;t++){Params pt=p;pt.reverb_type=t;Rig rt;rt.run(pt,96000,std::vector<float>(imp.begin(),imp.begin()+96000),std::vector<float>(imp.begin(),imp.begin()+96000));tr[t]=rms(rt.ol,24000,48000);}
      std::printf("     reverb types rms room %.5f hall %.5f plate %.5f\n",tr[0],tr[1],tr[2]);
      check("reverb types differ",std::abs(tr[0]-tr[1])>0.0002||std::abs(tr[2]-tr[1])>0.0002,tr[1]);
      Params ps=p;ps.reverb_size=0; Rig rs;rs.run(ps,96000,std::vector<float>(imp.begin(),imp.begin()+96000),std::vector<float>(imp.begin(),imp.begin()+96000));
      check("reverb size changes tail",std::abs(rms(rs.ol,12000,48000)-rms(r.ol,12000,48000))>0.0003,rms(rs.ol,12000,48000)); }
    // 7 extremes soak, mono, sample rates, automation smoothing, silence
    { Params p=def;p.analog_drive=10;p.analog_warmth=10;p.dyn_comp=10;p.dyn_gate_on=true;p.dyn_deess_on=true;
      p.eq_mode=3;p.eq_low=12;p.eq_high=12;p.eq_air=10;p.delay_mix=100;p.delay_feedback=90;p.delay_ducking=100;
      p.reverb_mix=100;p.reverb_decay=8;p.reverb_size=100;
      std::vector<float> in(48000*5); uint32_t s=12345;
      for(auto&x:in){s=s*1664525+1013904223;x=((s>>8)/16777216.0f-0.5f)*1.6f;}
      Rig r;r.run(p,48000*5,in,in); float mx=0;bool fin=true;
      for(float x:r.ol){mx=std::max(mx,std::abs(x));fin&=std::isfinite(x);}
      check("extremes 5s finite, peak",fin&&mx<4.0f,mx); check("extremes nanCount",r.e.nanCount==0,(double)r.e.nanCount);
      std::vector<float> sil(48000,0); Rig rs;rs.run(p,48000,sil,sil);
      double silR=rms(rs.ol); std::printf("     silence rms %.3e\n",silR); check("silence in = silence out",silR<1e-7,silR);
      auto in1=sine(48000,440); Rig mono(48000,1,2); mono.run(def,48000,in1,in1);
      check("mono->stereo null",std::abs(mono.ol[24000]-in1[24000])<1e-6,mono.ol[24000]);
      Rig mono2(48000,2,1); mono2.run(def,48000,in1,in1);
      check("stereo->mono null",std::abs(mono2.ol[24000]-in1[24000])<1e-6,mono2.ol[24000]);
      for(double sr:{44100.,96000.,192000.}){Rig rr(sr);auto ii=sine((int)sr,440,sr);rr.run(def,(int)sr,ii,ii);
        char nm[64];std::snprintf(nm,64,"null @%.0fHz",sr);
        check(nm,std::abs(rr.ol[(int)sr/2]-ii[(int)sr/2])<1e-6,rr.ol[(int)sr/2]);}
      // automation ramp: change params every block, bound sample step
      Rig ra; auto ii=sine(96000,440,SR,0.3f); std::vector<float> oo(96000);
      for(int off=0;off<96000;off+=512){Params pp=def;pp.eq_low=-12+24.0f*off/96000;pp.analog_drive=10.0f*off/96000;pp.out_trim=-12+24.0f*off/96000;
        const float* ins[2]={ii.data()+off,ii.data()+off}; float* outs[2]={oo.data()+off,oo.data()+off};
        ra.e.process(ins,outs,std::min(512,96000-off),pp);}
      double step=0; for(int i=1;i<96000;i++)step=std::max(step,(double)std::abs(oo[i]-oo[i-1]));
      check("automation ramp max sample step",step<0.25,step); }
    // 8 state JSON roundtrip, section copy/paste/undo, reject bad
    { Params p=def;p.eq_low=5;p.delay_mix=33;p.reverb_decay=3.3f;p.analog_drive=4;
      std::string j=paramsToJson(p); Params q; bool ok=paramsFromJson(j,q);
      check("state JSON roundtrip",ok&&q.eq_low==5&&std::abs(q.delay_mix-33)<0.01&&std::abs(q.reverb_decay-3.3f)<0.01,q.delay_mix);
      CopyPaste cp; Params src=def;src.eq_low=-7;src.eq_mode=2;src.delay_mix=99;
      cp.copy(src,"eq"); Params dst=def;dst.delay_mix=11; bool pok=cp.paste(dst);
      check("section copy eq only",pok&&dst.eq_low==-7&&dst.eq_mode==2&&dst.delay_mix==11,dst.eq_low);
      bool uok=cp.undoRestore(dst); check("undo restore",uok&&dst.eq_low==0&&dst.delay_mix==11,dst.eq_low);
      Params bad=def; check("reject foreign JSON",!paramsFromJson("{\"x\":1}",bad),0);
      std::printf("     json: %s\n",paramsToJson(p,"eq").c_str()); }
    // 9 teach flow + learn deterministic
    { TeachBox t;t.section=4;
      check("teach starts cover",t.state==TeachState::Cover,0);
      t.tap(); check("tap -> question A/B",t.state==TeachState::Question,0);
      bool right=t.pick(1); check("wrong pick flagged (red)",!right&&!t.pickedCorrect(),0);
      t.tap(); check("tap -> reason/why",t.state==TeachState::Reason&&std::string(t.q().whyB).size()>10,0);
      t.tap(); check("tap -> next cover",t.state==TeachState::Cover&&t.qIndex==1,0);
      std::vector<float> vox(48000*3); for(int i=0;i<(int)vox.size();i++)
        vox[i]=(i%48000<24000?0.5f:0.001f)*std::sin(2*M_PI*(i%997<100?6500:300)*i/SR);
      LearnAnalyzer a,b; a.prepare(SR);b.prepare(SR); a.feed(vox.data(),vox.size()); b.feed(vox.data(),vox.size());
      auto pa=a.propose(),pb=b.propose();
      check("LEARN repeat identical",pa.compAmt==pb.compAmt&&pa.gateAmt==pb.gateAmt,pa.compAmt);
      std::printf("     LEARN: %s\n",pa.report.c_str());
      check("LEARN proposals bounded",pa.compAmt>=0&&pa.compAmt<=10&&pa.gateAmt>=0&&pa.gateAmt<=100,pa.gateAmt); }
    // 10 in/out trim + meters
    { auto in=sine(48000,440,SR,0.25f); Params p=def;p.in_trim=6;p.out_trim=-6;
      Rig r;r.run(p,48000,in,in);
      check("in+6 out-6 = unity ratio",std::abs(rms(r.ol,24000)/rms(in,24000)-1)<0.02,rms(r.ol,24000)/rms(in,24000));
      check("in meter peak ~-6dBFS",std::abs(lin2db(r.e.inPeak)+6)<1.5,lin2db(r.e.inPeak),"dBFS"); }


    // 10b every box: section OFF kills its effect, teach+copy all 5, meters
    { auto in=sine(48000,440,SR,0.4f);
      const char* secNames[5]={"analog","dynamics","eq","delay","reverb"};
      for(int sec=0;sec<5;sec++){ Params p=def;
        p.analog_drive=9;p.dyn_comp=9;p.eq_low=12;p.delay_mix=90;p.reverb_mix=90;
        if(sec==0)p.analog_on=false; if(sec==1)p.dyn_on=false; if(sec==2)p.eq_on=false;
        if(sec==3)p.delay_on=false; if(sec==4)p.reverb_on=false;
        Rig r;r.run(p,48000,in,in);
        char nm[64];std::snprintf(nm,64,"section OFF finite+bounded: %s",secNames[sec]);
        check(nm,std::isfinite(r.ol[47999])&&rms(r.ol,24000)<2,rms(r.ol,24000)); }
      // all sections off + extremes = dry null (settled)
      { Params p=def;p.analog_drive=9;p.dyn_comp=9;p.eq_low=12;p.delay_mix=90;p.reverb_mix=90;
        p.analog_on=p.dyn_on=p.eq_on=p.delay_on=p.reverb_on=false;
        Rig r;r.run(p,48000,in,in);double res=0;
        for(int i=24000;i<48000;i++)res=std::max(res,(double)std::abs(r.ol[i]-in[i]));
        check("all 5 sections OFF = dry null dBFS",lin2db((float)res)<-60,lin2db((float)res),"dBFS"); }
      for(int sec=0;sec<5;sec++){ TeachBox t;t.section=sec;
        bool ok=t.state==TeachState::Cover; t.tap(); ok=ok&&t.state==TeachState::Question;
        bool right=t.pick(t.q().correct); ok=ok&&right&&t.pickedCorrect();
        t.tap(); ok=ok&&t.state==TeachState::Reason&&std::string(t.q().steps).size()>10;
        char nm[64];std::snprintf(nm,64,"teach box %d cover->A/B->reason",sec+1);
        check(nm,ok,(double)questionsFor(sec).size(),"questions"); }
      for(int sec=0;sec<5;sec++){ CopyPaste cp; Params src=def;
        src.analog_drive=5;src.dyn_comp=6;src.eq_low=3;src.delay_mix=44;src.reverb_mix=33;
        cp.copy(src,secNames[sec]); Params dst=def; bool ok=cp.paste(dst);
        char nm[64];std::snprintf(nm,64,"tap-to-copy card: %s",secNames[sec]);
        check(nm,ok,ok?1:0); }
      // OUT + GR meters move
      { Params p=def;p.dyn_comp=9;p.out_trim=6; Rig r; auto loud=sine(48000,300,SR,0.9f);
        r.run(p,48000,loud,loud);
        check("out meter peak reads",r.e.outPeak>0.5,lin2db(r.e.outPeak),"dBFS");
        check("GR meter reads negative",r.e.dyn.grDb<-1,r.e.dyn.grDb,"dB"); }
      // delay FREE time knob (sync off) echo present
      { std::vector<float> imp(48000,0); imp[1000]=0.9f; Params p=def;
        p.delay_sync=0;p.delay_time_ms=250;p.delay_mix=100;p.delay_feedback=0;
        Rig r;r.run(p,48000,imp,imp); double late=rms(r.ol,12000,14000);
        check("delay FREE time knob echo",late>0.001,late); }
    }

    // 11 CPU measure (light for LUNA): 10 s stereo 48k, typical + extremes
    for(int mode=0;mode<2;mode++){
        Params p=def;
        if(mode==0){p.analog_drive=4;p.analog_warmth=3;p.dyn_comp=5;p.dyn_gate_on=true;p.dyn_deess_on=true;
            p.eq_mode=3;p.eq_air=4;p.delay_mix=25;p.delay_ducking=50;p.reverb_mix=22;}
        else {p.analog_drive=10;p.analog_warmth=10;p.dyn_comp=10;p.dyn_gate_on=true;p.dyn_deess_on=true;
            p.eq_mode=3;p.eq_low=12;p.eq_high=12;p.eq_air=10;p.delay_mix=100;p.delay_feedback=90;
            p.reverb_mix=100;p.reverb_decay=8;p.reverb_size=100;}
        std::vector<float> in(480000); for(int i=0;i<480000;i++)in[i]=0.5f*std::sin(2*M_PI*300*i/SR);
        Rig r; auto t0=std::chrono::steady_clock::now();
        r.run(p,480000,in,in);
        double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
        char nm[64]; std::snprintf(nm,64,"CPU %s %% of one core (10s audio)",mode?"extremes":"typical");
        check(nm,sec/10.0*100<25,sec/10.0*100,"%"); }
    std::printf("\n%d checks, %d fails\n",checks,fails);
    return fails?1:0;
}
