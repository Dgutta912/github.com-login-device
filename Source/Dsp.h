// GUTTA THE ONLY FINAL BOSS v1.0.0 — fresh DSP core, nothing from old plugins.
// Header-only, no JUCE dependency: the same code runs in the JUCE plugin and
// in the offline test harness (no separate "simulation" DSP).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace gutta {

inline float db2lin(float db) { return std::pow(10.0f, db * 0.05f); }
inline float lin2db(float x) { return 20.0f * std::log10(std::max(x, 1e-9f)); }
inline float clampf(float x, float lo, float hi) { return std::min(hi, std::max(lo, x)); }
// Safety ceiling: identity below +12 dBFS, soft knee to max 6.0. Extreme
// EQ/Reverb stacking cannot blow past it; normal levels unchanged.
inline float ceiling(float x){ float a=std::abs(x); if(a<=4.0f) return x;
    return (x<0?-1.0f:1.0f)*(4.0f+2.0f*std::tanh((a-4.0f)*0.5f)); }

// ---------- 31 parameters, IDs frozen in build-layout.md ----------
struct Params {
    float in_trim = 0, out_trim = 0; bool bypass = false;
    bool analog_on = false, dyn_on = false, eq_on = false, delay_on = false, reverb_on = false; // open dry, turn sections on one at a time
    float analog_drive = 0, analog_warmth = 0; int analog_voice = 1; // 0 Tape 1 Tube
    float dyn_comp = 0; bool dyn_gate_on = false; float dyn_gate_amt = 30;
    bool dyn_deess_on = false; float dyn_deess_amt = 40; bool dyn_focus = false;
    int eq_mode = 0; float eq_low = 0, eq_high = 0, eq_air = 0; // HOLD HALF EXACT SHARP
    float delay_time_ms = 375; int delay_sync = 1; // Free 1/4 1/8 Dotted
    float delay_mix = 0, delay_ducking = 0, delay_feedback = 25;
    float reverb_size = 50, reverb_decay = 1.8f, reverb_mix = 0, reverb_predelay = 20;
    int reverb_type = 1; // Room Hall Plate
};

// ---------- biquad (RBJ) ----------
struct Biquad {
    double b0=1,b1=0,b2=0,a1=0,a2=0; double x1=0,x2=0,y1=0,y2=0;
    void reset(){x1=x2=y1=y2=0;}
    float process(float x){ double y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2; x2=x1;x1=x;y2=y1;y1=y; return (float)y; }
    double mag2(double w) const { // |H(e^jw)|^2
        double c1=std::cos(w),s1=std::sin(w),c2=std::cos(2*w),s2=std::sin(2*w);
        double nr=b0+b1*c1+b2*c2, ni=-(b1*s1+b2*s2);
        double dr=1+a1*c1+a2*c2,  di=-(a1*s1+a2*s2);
        return (nr*nr+ni*ni)/std::max(1e-18,dr*dr+di*di);
    }
    void setIdentity(){b0=1;b1=b2=a1=a2=0;}
    void lowShelf(double sr,double f,double q,double gainDb){
        double A=std::pow(10,gainDb/40), w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w);
        double al=sw/(2*q), sq=2*std::sqrt(A)*al;
        double B0=A*((A+1)-(A-1)*cw+sq), B1=2*A*((A-1)-(A+1)*cw), B2=A*((A+1)-(A-1)*cw-sq);
        double A0=(A+1)+(A-1)*cw+sq, A1=-2*((A-1)+(A+1)*cw), A2=(A+1)+(A-1)*cw-sq;
        b0=B0/A0;b1=B1/A0;b2=B2/A0;a1=A1/A0;a2=A2/A0; }
    void highShelf(double sr,double f,double q,double gainDb){
        double A=std::pow(10,gainDb/40), w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w);
        double al=sw/(2*q), sq=2*std::sqrt(A)*al;
        double B0=A*((A+1)+(A-1)*cw+sq), B1=-2*A*((A-1)+(A+1)*cw), B2=A*((A+1)+(A-1)*cw-sq);
        double A0=(A+1)-(A-1)*cw+sq, A1=2*((A-1)-(A+1)*cw), A2=(A+1)-(A-1)*cw-sq;
        b0=B0/A0;b1=B1/A0;b2=B2/A0;a1=A1/A0;a2=A2/A0; }
    void peaking(double sr,double f,double q,double gainDb){
        double A=std::pow(10,gainDb/40), w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w);
        double al=sw/(2*q);
        double B0=1+al*A,B1=-2*cw,B2=1-al*A,A0=1+al/A,A1=-2*cw,A2=1-al/A;
        b0=B0/A0;b1=B1/A0;b2=B2/A0;a1=A1/A0;a2=A2/A0; }
    void bandpass(double sr,double f,double q){ // constant 0 dB peak
        double w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w), al=sw/(2*q);
        double B0=al,B1=0,B2=-al,A0=1+al,A1=-2*cw,A2=1-al;
        b0=B0/A0;b1=B1/A0;b2=B2/A0;a1=A1/A0;a2=A2/A0; }
    void highpass(double sr,double f,double q){
        double w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w), al=sw/(2*q);
        double B0=(1+cw)/2,B1=-(1+cw),B2=(1+cw)/2,A0=1+al,A1=-2*cw,A2=1-al;
        b0=B0/A0;b1=B1/A0;b2=B2/A0;a1=A1/A0;a2=A2/A0; }
};
struct StereoBiquad { Biquad l,r; void reset(){l.reset();r.reset();}
    template<class F> void set(F f){f(l);f(r);} };

// one-pole smoother, ~time constant in ms
struct Smooth { float v=0, coeff=0; void prepare(double sr,double ms){coeff=(float)std::exp(-1.0/(sr*ms/1000.0));}
    void snap(float t){v=t;} float tick(float t){v=t+(v-t)*coeff; return v;} };
struct Env { float v=0; float tick(float x,double sr,double atkMs,double relMs){
    double c=std::exp(-1.0/(sr*((x>v?atkMs:relMs)/1000.0))); v=(float)(x+(v-x)*c); return v; } };

// ============================ SECTION CARDS ============================
// Each card: own cardId, own state, own ON crossfade, works on its own.
struct Card { const char* cardId; float onGain=1; Smooth onSm;
    void prepareOn(double sr){onSm.prepare(sr,8); onSm.snap(0);} // sections open OFF
    float tickOn(bool on){ return onSm.tick(on?1.0f:0.0f); } };

// ---- 1 ANALOG: ADAA tanh (Tube, asymmetric) / soft-clip (Tape), Warmth tilt
struct AnalogCard : Card {
    AnalogCard(){cardId="analog";}
    double sr=48000; float prevDriveIn[2]={0,0}, prevWarmIn[2]={0,0};
    StereoBiquad warmthLow, warmthHigh; float lastWarmth=-1; int lastVoice=-1;
    void prepare(double s){sr=s;prepareOn(s);warmthLow.reset();warmthHigh.reset();lastWarmth=-1;}
    static double adaaTanh(double x,double prev){ // antiderivative log cosh
        double d=x-prev; if(std::abs(d)<1e-6) return std::tanh((x+prev)*0.5);
        auto F=[](double t){ double a=std::abs(t); return a+std::log1p(std::exp(-2*a))-std::log(2.0); };
        return (F(x)-F(prev))/d; }
    float shape(float x,float drive,int voice,int ch,float* prevArr=nullptr){
        if(!prevArr)prevArr=prevDriveIn;
        if(drive<=0.001f){prevArr[ch]=x;return x;}
        float g=1.0f+drive*0.9f;
        if(voice==1){ float bias=0.12f*(drive/10.0f); // tube even-harmonic lean
            double y=adaaTanh(g*x+bias,g*prevArr[ch]+bias)-std::tanh(bias);
            prevArr[ch]=x; return (float)(y/std::pow(g,0.55f)); } // gain comp, measured
        double t=g*x, pt=g*prevArr[ch]; prevArr[ch]=x;
        auto sc=[](double v){return v/(1.0+std::abs(v));}; // tape soft clip
        return (float)(sc(t)*1.6f/std::pow(g,0.5f)); (void)pt; }
    void process(float& L,float& R,const Params& p){
        float amt=clampf(p.analog_drive,0,10), warm=clampf(p.analog_warmth,0,10);
        if(warm!=lastWarmth||p.analog_voice!=lastVoice){ lastWarmth=warm; lastVoice=p.analog_voice;
            float tilt=warm*0.35f*(p.analog_voice==0?1.2f:1.0f);
            warmthLow.set([&](Biquad&b){b.lowShelf(sr,180,0.7,tilt);});
            warmthHigh.set([&](Biquad&b){b.highShelf(sr,6000,0.7,-tilt*0.45f);}); }
        float inL=L,inR=R;
        float oL=shape(L,amt,p.analog_voice,0), oR=shape(R,amt,p.analog_voice,1);
        if(warm>0.001f){ float wAmt=clampf(warm/6.0f,0,1);
            float sL=shape(oL,warm*0.35f,p.analog_voice,0,prevWarmIn), sR=shape(oR,warm*0.35f,p.analog_voice,1,prevWarmIn);
            oL=oL+(warmthHigh.l.process(warmthLow.l.process(sL))-oL)*wAmt;
            oR=oR+(warmthHigh.r.process(warmthLow.r.process(sR))-oR)*wAmt; }
        float g=tickOn(p.analog_on); L=inL+(oL-inL)*g; R=inR+(oR-inR)*g; }
};

// ---- 2 DYNAMICS: gate + de-esser (detectors pre-Analog) + GUTTA COMP + Focus
struct DynamicsCard : Card {
    DynamicsCard(){cardId="dynamics";}
    double sr=48000; Env gateEnv, essEnv, compEnv, compRms;
    Biquad gateHP, essBP[2], focusBP;
    float grDb=0, gateGrDb=0, essGrDb=0, gateGain=1; int holdCount=0; bool gateOpen=true;
    void prepare(double s){sr=s;prepareOn(s);gateHP.highpass(s,120,0.7);
        essBP[0].bandpass(s,6500,0.8); essBP[1].bandpass(s,6500,0.8); focusBP.peaking(s,3500,0.8,6); }
    void process(float& L,float& R,float detL,float detR,const Params& p){
        float inL=L,inR=R; float gain=1.0f; gateGrDb=0; essGrDb=0;
        float det=std::max(std::abs(detL),std::abs(detR));
        if(p.dyn_gate_on){ float d=gateEnv.tick(std::abs(gateHP.process(det)),sr,0.5,120);
            float thrDb=-60.0f+clampf(p.dyn_gate_amt,0,100)*0.4f; // -60..-20
            float thr=db2lin(thrDb);
            if(d>thr*1.41f){gateOpen=true;holdCount=(int)(sr*0.03);} // hysteresis
            else if(d<thr){ if(holdCount>0)holdCount--; else gateOpen=false; }
            float rangeDb=-40.0f*clampf(p.dyn_gate_amt,0,100)/100.0f;
            float target=gateOpen?1.0f:db2lin(rangeDb);
            gateGain+=(target-gateGain)*(float)(1-std::exp(-1.0/(sr*0.005)));
            gain*=gateGain; gateGrDb=lin2db(gateGain); }
        if(p.dyn_deess_on){ float bandL=essBP[0].process(L), bandR=essBP[1].process(R);
            float d=essEnv.tick(std::max(std::abs(bandL),std::abs(bandR)),sr,0.3,60);
            float thr=db2lin(-34.0f+clampf(p.dyn_deess_amt,0,100)*0.14f);
            float over=lin2db(d)-lin2db(thr);
            float redDb=over>0? -std::min(12.0f*clampf(p.dyn_deess_amt,0,100)/100.0f, over*0.8f):0;
            float k=1.0f-db2lin(redDb); L-=bandL*k; R-=bandR*k; essGrDb=redDb; }
        float compGr=0;
        if(p.dyn_comp>0.001f){ float a=clampf(p.dyn_comp,0,10)/10.0f;
            float thrDb=-24.0f*a, ratio=1.0f+5.0f*a;
            float atk=30.0f-27.0f*a, rel=(250.0f-170.0f*a)*(p.dyn_focus?0.55f:1.0f);
            float sig=p.dyn_focus?std::abs(focusBP.process(detL)):det;
            float peak=compEnv.tick(sig,sr,atk,rel);
            float rms=std::sqrt(compRms.tick(sig*sig,sr,50,rel));
            float level=lin2db(0.65f*peak+0.35f*rms*1.41f);
            float over=level-thrDb; float knee=6.0f;
            if(over>-knee/2){ float x=over>knee/2?over:(over+knee/2)*(over+knee/2)/(2*knee);
                compGr=-x*(1.0f-1.0f/ratio); }
            float makeup=db2lin(-compGr*0.55f*a); // auto-makeup, even output
            gain*=db2lin(compGr)*makeup; }
        grDb=compGr+gateGrDb+essGrDb;
        float oL=L*gain,oR=R*gain; float g=tickOn(p.dyn_on);
        L=inL+(oL-inL)*g; R=inR+(oR-inR)*g; if(g<0.01f)grDb=0; }
};

// ---- 3 EQ: HOLD/HALF/EXACT/SHARP + Low/High/Air (DSP only)
struct EqCard : Card {
    EqCard(){cardId="eq";}
    double sr=48000; static constexpr int NB=6; StereoBiquad bands[NB];
    Params last; bool dirty=true;
    void prepare(double s){sr=s;prepareOn(s);dirty=true;for(auto&b:bands)b.reset();}
    void rebuild(const Params& p){
        for(auto&b:bands)b.set([](Biquad&x){x.setIdentity();});
        float low=clampf(p.eq_low,-12,12), high=clampf(p.eq_high,-12,12), air=clampf(p.eq_air,0,10);
        double lowF=120,highF=8000,lowQ=0.7,highQ=0.7;
        if(p.eq_mode==1){lowF=200;highF=5000;lowQ=0.9;highQ=0.9;}
        if(p.eq_mode==2){lowF=150;highF=6500;lowQ=1.4;highQ=1.4;}
        if(p.eq_mode==3){lowF=100;highF=7000;lowQ=0.8;highQ=0.8;}
        bands[0].set([&](Biquad&b){b.lowShelf(sr,lowF,lowQ,low);});
        bands[1].set([&](Biquad&b){b.highShelf(sr,highF,highQ,high);});
        if(p.eq_mode==1){ bands[2].set([&](Biquad&b){b.peaking(sr,250,1.0,1.5);});
                          bands[3].set([&](Biquad&b){b.peaking(sr,500,1.2,-2.0);}); }
        if(p.eq_mode==2){ bands[2].set([&](Biquad&b){b.peaking(sr,300,1.6,-2.5);});
                          bands[3].set([&](Biquad&b){b.peaking(sr,800,1.6,-2.0);});
                          bands[4].set([&](Biquad&b){b.peaking(sr,3500,1.8,-1.5);}); }
        if(p.eq_mode==3){ bands[2].set([&](Biquad&b){b.peaking(sr,4000,0.9,2.5);});
                          bands[3].set([&](Biquad&b){b.highShelf(sr,9000,0.7,1.5);}); }
        if(air>0.001f) bands[5].set([&](Biquad&b){b.highShelf(sr,p.eq_mode==3?10000:12000,0.7,air*0.8);});
        last=p; dirty=false; }
    bool same(const Params&p){return !dirty&&p.eq_mode==last.eq_mode&&p.eq_low==last.eq_low&&p.eq_high==last.eq_high&&p.eq_air==last.eq_air;}
    double responseDb(double freq,const Params&p){ if(!same(p))rebuild(p);
        double w=2*M_PI*freq/sr,m=1; for(auto&b:bands)m*=b.l.mag2(w); return 10*std::log10(std::max(m,1e-12)); }
    void process(float& L,float& R,const Params& p){ if(!same(p))rebuild(p);
        float inL=L,inR=R,oL=L,oR=R;
        for(auto&b:bands){oL=b.l.process(oL);oR=b.r.process(oR);}
        float g=tickOn(p.eq_on); L=inL+(ceiling(oL)-inL)*g; R=inR+(ceiling(oR)-inR)*g; } // off = exact dry, ceiling wet only
};

// ---- delay line helper
struct DelayLine { std::vector<float> buf; size_t w=0;
    void prepare(size_t n){buf.assign(n,0);w=0;}
    void write(float x){buf[w]=x;w=(w+1)%buf.size();}
    float read(double delaySamp) const { double pos=(double)w-delaySamp;
        while(pos<0)pos+=(double)buf.size(); size_t i=(size_t)pos%buf.size();
        size_t j=(i+1)%buf.size(); double f=pos-std::floor(pos);
        return (float)(buf[i]*(1-f)+buf[j]*f); } };

// ---- 4 DELAY + ducking (ducks delay AND reverb returns)
struct DelayCard : Card {
    DelayCard(){cardId="delay";}
    double sr=48000; DelayLine dl,dr; float lpL=0,lpR=0,hpL=0,hpR=0;
    Smooth timeSm,mixSm; Env duckEnv; float duckGain=1;
    void prepare(double s){sr=s;prepareOn(s);dl.prepare((size_t)(s*2.5));dr.prepare((size_t)(s*2.5));
        timeSm.prepare(s,30);timeSm.snap(375);mixSm.prepare(s,20);mixSm.snap(0);}
    static float syncMs(int sync,double bpm){ if(bpm<=0)bpm=120;
        double q=60000.0/bpm; return sync==1?(float)q:sync==2?(float)(q/2):sync==3?(float)(q*0.75):375.0f; }
    // returns wet; dryL/R = post-EQ vocal
    void process(float dryL,float dryR,float& wetL,float& wetR,const Params& p,double bpm){
        float targetMs=p.delay_sync==0?clampf(p.delay_time_ms,1,2000):syncMs(p.delay_sync,bpm);
        float ms=timeSm.tick(targetMs); double dSamp=ms*0.001*sr;
        float fb=clampf(p.delay_feedback,0,90)/100.0f;
        float eL=dl.read(dSamp), eR=dr.read(dSamp);
        float aLP=(float)(1-std::exp(-2*M_PI*4000/sr)), aHP=(float)std::exp(-2*M_PI*150/sr);
        lpL+=(eL-lpL)*aLP; lpR+=(eR-lpR)*aLP;
        float fL=lpL-hpL; hpL+=(lpL-hpL)*(1-aHP); float fR=lpR-hpR; hpR+=(lpR-hpR)*(1-aHP);
        float on=tickOn(p.delay_on);
        // ping-pong-lite: cross feedback
        dl.write((dryL+fR*fb)*on); dr.write((dryR+fL*fb)*on);
        float mix=mixSm.tick(clampf(p.delay_mix,0,100)/100.0f);
        float det=duckEnv.tick(std::max(std::abs(dryL),std::abs(dryR)),sr,5,250);
        float duckAmt=clampf(p.delay_ducking,0,100)/100.0f;
        float over=clampf((lin2db(det)+30.0f)/24.0f,0,1); // -30..-6 dBFS maps in
        duckGain=db2lin(-18.0f*duckAmt*over*on); // delay OFF = no ducking of reverb
        wetL=eL*mix*on; wetR=eR*mix*on; }
};

// ---- 5 REVERB: own 8-line FDN
struct ReverbCard : Card {
    ReverbCard(){cardId="reverb";}
    double sr=48000; static constexpr int N=8;
    DelayLine lines[N], preL, preR; float damp[N]={0};
    Smooth mixSm; float dcX[N]={0},dcY[N]={0};
    const double baseLen[N]={29.7,37.1,41.1,43.7,31.3,47.3,53.9,59.3}; // ms-ish primes scaled
    void prepare(double s){sr=s;prepareOn(s);
        for(int i=0;i<N;i++)lines[i].prepare((size_t)(s*0.25));
        preL.prepare((size_t)(s*0.3));preR.prepare((size_t)(s*0.3));
        mixSm.prepare(s,20);mixSm.snap(0); std::memset(damp,0,sizeof(damp));}
    void process(float inL,float inR,float& wetL,float& wetR,const Params& p){
        preL.write(inL); preR.write(inR);
        double preSamp=clampf(p.reverb_predelay,0,250)*0.001*sr;
        float x=(preL.read(preSamp)+preR.read(preSamp))*0.5f;
        float size=clampf(p.reverb_size,0,100)/100.0f;
        float typeScale=p.reverb_type==0?0.55f:p.reverb_type==2?0.8f:1.0f;
        float dampHz=p.reverb_type==0?3500.0f:p.reverb_type==2?8000.0f:5500.0f;
        float aD=(float)(1-std::exp(-2*M_PI*dampHz/sr));
        float decay=clampf(p.reverb_decay,0.2f,8.0f);
        float y[N]; double lens[N];
        for(int i=0;i<N;i++){ lens[i]=baseLen[i]*(0.4+1.6*size)*typeScale*0.001*sr;
            y[i]=lines[i].read(lens[i]); }
        // Hadamard mix (unitary /sqrt(8))
        float m[N]; const float s=0.35355339f;
        m[0]=( y[0]+y[1]+y[2]+y[3]+y[4]+y[5]+y[6]+y[7])*s;
        m[1]=( y[0]-y[1]+y[2]-y[3]+y[4]-y[5]+y[6]-y[7])*s;
        m[2]=( y[0]+y[1]-y[2]-y[3]+y[4]+y[5]-y[6]-y[7])*s;
        m[3]=( y[0]-y[1]-y[2]+y[3]+y[4]-y[5]-y[6]+y[7])*s;
        m[4]=( y[0]+y[1]+y[2]+y[3]-y[4]-y[5]-y[6]-y[7])*s;
        m[5]=( y[0]-y[1]+y[2]-y[3]-y[4]+y[5]-y[6]+y[7])*s;
        m[6]=( y[0]+y[1]-y[2]-y[3]-y[4]-y[5]+y[6]+y[7])*s;
        m[7]=( y[0]-y[1]-y[2]+y[3]-y[4]+y[5]+y[6]-y[7])*s;
        float on=tickOn(p.reverb_on);
        for(int i=0;i<N;i++){ double g=std::pow(10.0,-3.0*lens[i]/(decay*sr));
            damp[i]+=(m[i]-damp[i])*aD;
            float v=(float)(damp[i]*g)+x*0.5f*on;
            float w=v-dcX[i]+0.995f*dcY[i]; dcX[i]=v; dcY[i]=w; v=w;
            lines[i].write(v); }
        float mix=mixSm.tick(clampf(p.reverb_mix,0,100)/100.0f);
        float erL=0,erR=0; const double taps[4]={11,23,37,53};
        for(int t=0;t<4;t++){ double d=preSamp+taps[t]*0.001*sr*(0.5+size)*typeScale;
            erL+=preL.read(d)*(0.30f-0.05f*t); erR+=preR.read(d*1.13)*(0.30f-0.05f*t); }
        wetL=ceiling(((y[0]+y[2]+y[4]+y[6])*2.1f+erL*2.0f)*mix*on);
        wetR=ceiling(((y[1]+y[3]+y[5]+y[7])*2.1f+erR*2.0f)*mix*on); }
};

// ============================ ENGINE ============================
struct Engine {
    AnalogCard analog; DynamicsCard dyn; EqCard eq; DelayCard delay; ReverbCard reverb;
    double sr=48000; int inCh=2,outCh=2; double bpm=120;
    Smooth inSm,outSm,bypassSm; float inPeak=0,outPeak=0; long nanCount=0;
    void prepare(double s,int maxBlock,int inC,int outC){ (void)maxBlock;
        sr=s;inCh=inC;outCh=outC;
        analog.prepare(s);dyn.prepare(s);eq.prepare(s);delay.prepare(s);reverb.prepare(s);
        inSm.prepare(s,20);inSm.snap(0);outSm.prepare(s,20);outSm.snap(0);
        bypassSm.prepare(s,8);bypassSm.snap(0); }
    int latencySamples() const { return 0; } // ADAA, no lookahead
    // in/out: channel pointers; mono in duplicated, mono out summed
    void process(const float* const* in,float* const* out,int n,const Params& p){
        for(int i=0;i<n;i++){
            float rawL=in[0][i], rawR=inCh>1?in[1][i]:rawL;
            if(!std::isfinite(rawL))rawL=0; if(!std::isfinite(rawR))rawR=0;
            float inG=db2lin(inSm.tick(clampf(p.in_trim,-24,24)));
            float L=rawL*inG, R=rawR*inG;
            inPeak=std::max(inPeak*0.9995f,std::max(std::abs(L),std::abs(R)));
            float detL=L,detR=R; // gate/de-ess detectors hear pre-Analog
            analog.process(L,R,p);
            dyn.process(L,R,detL,detR,p);
            eq.process(L,R,p);
            float dryL=L,dryR=R, dWetL,dWetR,rWetL,rWetR;
            delay.process(dryL,dryR,dWetL,dWetR,p,bpm);
            reverb.process(dryL+dWetL*0.35f,dryR+dWetR*0.35f,rWetL,rWetR,p);
            float duck=delay.duckGain;
            L=dryL+(dWetL+rWetL)*duck; R=dryR+(dWetR+rWetR)*duck;
            float outG=db2lin(outSm.tick(clampf(p.out_trim,-24,24)));
            L*=outG; R*=outG;
            float bp=bypassSm.tick(p.bypass?1.0f:0.0f);
            if(bp>=0.9999f){L=rawL;R=rawR;}else{L=L+(rawL-L)*bp;R=R+(rawR-R)*bp;}
            if(!std::isfinite(L)){L=0;nanCount++;} if(!std::isfinite(R)){R=0;nanCount++;}
            outPeak=std::max(outPeak*0.9995f,std::max(std::abs(L),std::abs(R)));
            if(outCh==1) out[0][i]=(L+R)*0.5f;
            else { out[0][i]=L; out[1][i]=R; }
        } }
};

} // namespace gutta
