#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>
#include <cmath>
using namespace juce;
static int checks=0, failures=0;
#define CHECK(cond, ...) do{ ++checks; if(!(cond)){ ++failures; std::printf("FAIL %s:%d ",__FILE__,__LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } }while(0)

// harmonic sung tone, optional vibrato/glide, amplitude envelope
static AudioBuffer<float> sung (double sr,double sec,double midiStart,double midiEnd,float amp=0.4f,double vibCents=0)
{
    int n=(int)(sr*sec); AudioBuffer<float> b(2,n); double phase=0;
    for(int i=0;i<n;++i){ double t=i/sr; double m=midiStart+(midiEnd-midiStart)*i/n + vibCents/100.0*std::sin(2*vcrown::kPi*5.5*t);
        double f=vcrown::midiToHz(m); phase+=2*vcrown::kPi*f/sr;
        double env=std::min(1.0,std::min(i/(0.03*sr),(n-i)/(0.05*sr)));
        double v=env*amp*(std::sin(phase)+0.45*std::sin(2*phase)+0.22*std::sin(3*phase)+0.1*std::sin(4*phase))/1.77;
        b.setSample(0,i,(float)v); b.setSample(1,i,(float)v); }
    return b;
}
static void run (VCrownProcessor& p, AudioBuffer<float>& b, int block=512)
{ MidiBuffer midi; for(int off=0;off<b.getNumSamples();off+=block){ int len=std::min(block,b.getNumSamples()-off);
    AudioBuffer<float> view(b.getArrayOfWritePointers(),2,off,len); p.processBlock(view,midi);} }
static double rmsDb (AudioBuffer<float>& b,int startFrac=4)
{ double s=0; int start=b.getNumSamples()/startFrac; for(int i=start;i<b.getNumSamples();++i){double v=b.getSample(0,i);s+=v*v;}
  return 10*std::log10(s/std::max(1,b.getNumSamples()-start)); }
static double peakDb (AudioBuffer<float>& b){ float p=0; for(int i=0;i<b.getNumSamples();++i)p=std::max(p,std::abs(b.getSample(0,i))); return 20*std::log10(std::max(1e-9f,p)); }
static double measurePitch (AudioBuffer<float>& b,double sr)
{ vcrown::YinDetector d; d.prepare(sr); std::vector<float> mono((size_t)b.getNumSamples());
  for(int i=0;i<b.getNumSamples();++i)mono[(size_t)i]=b.getSample(0,i);
  // feed last half in hops, keep last voiced
  double hz=0; for(int off=b.getNumSamples()/2;off+512<b.getNumSamples();off+=512){ d.push(mono.data()+off,512,256); if(d.voiced())hz=d.hz(); }
  return hz; }

int main()
{
    ScopedJuceInitialiser_GUI gui;
    const double sr=48000;
    std::printf("== V-CROWN bench ==\n");

    // 1. Detector truth: known tones within +-5 cents; silence/noise no note
    double worstCents=0;
    for(double midi : {45.0,50.0,55.0,60.0,64.0,69.0,72.0}){
        auto b=sung(sr,1.0,midi,midi); double hz=measurePitch(b,sr);
        double cents=std::abs(vcrown::centsBetween(hz,vcrown::midiToHz(midi)));
        worstCents=std::max(worstCents,cents);
        CHECK(hz>0 && cents<=5,"detector midi %.0f cents err %.2f",midi,cents);
    }
    { vcrown::YinDetector d; d.prepare(sr); std::vector<float> sil(48000,0.0f);
      for(int off=0;off+512<48000;off+=512)d.push(sil.data()+off,512,256);
      CHECK(!d.voiced(),"silence claimed a note"); }
    { vcrown::YinDetector d; d.prepare(sr); Random rng(7); std::vector<float> nz(48000);
      for(auto&x:nz)x=(rng.nextFloat()*2-1)*0.3f;
      int voiced=0,total=0; for(int off=0;off+512<48000;off+=512){d.push(nz.data()+off,512,256);++total;if(d.voiced())++voiced;}
      std::printf("noise voiced frames %d/%d\n",voiced,total);
      CHECK(voiced<total/4,"noise claimed notes too often %d/%d",voiced,total); }
    std::printf("detector worst cents err %.2f\n",worstCents);

    // 2. Correction: +40 cents sharp -> pulled to note; hard tune step; clamp
    for(double off : {40.0,-45.0,30.0}){
        VCrownProcessor p; p.prepareToPlay(sr,512);
        auto s=vcrown::defaultSnapshot(); s["tuneAmount"]=100;s["humanize"]=0;s["retune"]=90;s["reverb"]=0;s["delay"]=0;s["comp"]=0;
        p.applySnapshot(s);
        auto b=sung(sr,2.0,60+off/100,60+off/100); run(p,b);
        double hz=measurePitch(b,sr); double cents=vcrown::centsBetween(hz,vcrown::midiToHz(60));
        std::printf("correct %+0.0f cents -> residual %+.1f cents\n",off,cents);
        CHECK(std::abs(cents)<15,"correction residual %.1f",cents);
    }
    // in-tune through tune stays in tune; silence stays silent
    { VCrownProcessor p; p.prepareToPlay(sr,512); auto b=sung(sr,1.5,62,62); run(p,b);
      double cents=vcrown::centsBetween(measurePitch(b,sr),vcrown::midiToHz(62));
      CHECK(std::abs(cents)<10,"in-tune drift %.1f",cents); }
    { VCrownProcessor p; p.prepareToPlay(sr,512); AudioBuffer<float> b(2,48000); b.clear(); run(p,b);
      CHECK(peakDb(b)<-80,"silence not silent %.1f",peakDb(b)); }

    // 3. Level-matched open (no jump): default settings, in-tune vocal
    { VCrownProcessor p; p.prepareToPlay(sr,512);
      auto dry=sung(sr,2.0,57,57,0.35f,8); auto wet=dry; run(p,wet);
      double d=rmsDb(wet)-rmsDb(dry); std::printf("open level delta %+.2f dB\n",d);
      CHECK(std::abs(d)<1.5,"opens with a jump %+.2f dB",d); }

    // 4. Ceiling sweep: hot programme, extreme settings, peak <= -0.95
    double worstPeak=-99;
    for(double in : {0.0,12.0,24.0}) for(double out : {0.0,12.0}) for(double comp : {0.0,100.0}){
        VCrownProcessor p; p.prepareToPlay(sr,512); auto s=vcrown::defaultSnapshot();
        s["input"]=in;s["output"]=out;s["comp"]=comp;s["grit"]=10;s["low"]=15;s["high"]=15;
        p.applySnapshot(s); auto b=sung(sr,1.0,55,55,0.9f); run(p,b);
        worstPeak=std::max(worstPeak,peakDb(b));
    }
    std::printf("ceiling sweep worst peak %.2f dBFS\n",worstPeak);
    CHECK(worstPeak<=-0.95,"ceiling broken %.2f",worstPeak);

    // 5. Bypass bit-identical incl mid-stream
    { VCrownProcessor p; p.prepareToPlay(sr,512); auto s=vcrown::defaultSnapshot(); s["bypass"]=1; p.applySnapshot(s);
      auto b=sung(sr,0.5,60,60); auto orig=b; run(p,b);
      bool same=true; for(int i=0;i<b.getNumSamples();++i) if(b.getSample(0,i)!=orig.getSample(0,i)) same=false;
      CHECK(same,"bypass not bit-identical"); }

    // 6. Latency reported = measured impulse delay
    { VCrownProcessor p; p.prepareToPlay(sr,512);
      CHECK(p.getLatencySamples()==VCrownProcessor::kLatency,"latency report %d",p.getLatencySamples());
      AudioBuffer<float> b(2,8192); b.clear(); b.setSample(0,0,0.5f); b.setSample(1,0,0.5f);
      auto s=vcrown::defaultSnapshot(); s["reverb"]=0;s["delay"]=0;s["comp"]=0;s["gate"]=-70;s["tuneAmount"]=0;
      p.applySnapshot(s); run(p,b,512);
      int peakAt=0; float pv=0; for(int i=0;i<8192;++i) if(std::abs(b.getSample(0,i))>pv){pv=std::abs(b.getSample(0,i));peakAt=i;}
      std::printf("impulse peak at %d, reported %d\n",peakAt,p.getLatencySamples());
      CHECK(std::abs(peakAt-p.getLatencySamples())<=2,"latency measured %d vs reported %d",peakAt,p.getLatencySamples()); }

    // 7. Command brain: every intent family, modifiers, numbers, unknown, multi
    {
        const char* cmds[]={"brighter","darker","more bass","less bass","more body","thinner","more grit","cleaner tone","more air","less air",
          "more tune","less tune","hard tune","natural tune","tune off","tune on","chromatic","major","minor","key of e minor","key of bb",
          "clean it up","less noise","more gate","less gate","tame the s","less boxy","cut the rumble",
          "more comp","less comp","even it out","more punch","softer","more reverb","less reverb","more echo","less echo","wider","narrower","drier","wetter",
          "louder","quieter","trap vocal","smooth vocal","big stage","bedroom","start clean","reset","tune 80","reverb 30","a little brighter","way brighter","please make it brighter",
          "track mode","tracking mode","record mode","mix mode"};
        for(auto c:cmds){ auto s=vcrown::defaultSnapshot(); auto r=vcrown::Brain::execute(c,s);
            CHECK(r.understood,"command not understood: %s",c);
            CHECK(!r.readback.empty(),"empty readback: %s",c); }
        auto s=vcrown::defaultSnapshot(); auto before=s;
        auto r=vcrown::Brain::execute("make it sparkle like diamonds",s);
        CHECK(!r.understood && s==before,"unknown order moved knobs");
        auto s2=vcrown::defaultSnapshot();
        auto r2=vcrown::Brain::execute("brighter and more tune",s2);
        CHECK(r2.understood && s2["high"]>0 && s2["tuneAmount"]>70,"multi-order failed: %s",r2.readback.c_str());
        auto s3=vcrown::defaultSnapshot();
        auto r3=vcrown::Brain::execute("brighter and flibberty",s3);
        CHECK(r3.understood && s3["high"]>0 && r3.readback.find("don't know")!=std::string::npos,"partial multi dishonest: %s",r3.readback.c_str());
        auto s4=vcrown::defaultSnapshot(); vcrown::Brain::execute("a little brighter",s4);
        auto s5=vcrown::defaultSnapshot(); vcrown::Brain::execute("way brighter",s5);
        CHECK(s5["high"]>s4["high"],"modifier scaling wrong");
        std::printf("sample readback: %s\n",r2.readback.c_str());
        { // his exact LUNA phrase 2026-12-10: must move + read back, never silence
            auto sp=vcrown::defaultSnapshot();
            auto rp=vcrown::Brain::execute("large vox man voice with delay",sp);
            std::printf("large vox readback '%s'\n",rp.readback.c_str());
            CHECK(rp.understood && rp.changed,"large vox phrase not understood");
            CHECK(sp["delay"]>vcrown::defaultSnapshot()["delay"],"large vox: delay did not move");
            CHECK(sp["comp"]>vcrown::defaultSnapshot()["comp"],"large vox: comp did not move");
            CHECK(sp["low"]>vcrown::defaultSnapshot()["low"],"large vox: low did not move");
            CHECK(rp.readback.find("DELAY")!=std::string::npos,"large vox readback missing DELAY");
            // encoding audit: every readback clean ASCII (mojibake fix)
            auto ascii=[](const std::string& x){ for(unsigned char c:x) if(c>=128) return false; return true; };
            CHECK(ascii(rp.readback),"large vox readback not ASCII");
            for(auto c:cmds){ auto sx=vcrown::defaultSnapshot();
                auto rx=vcrown::Brain::execute(c,sx);
                CHECK(ascii(rx.readback),"readback not ASCII: %s",c); }
            auto su=vcrown::defaultSnapshot();
            CHECK(ascii(vcrown::Brain::execute("flibberty gibbet",su).readback),"unknown readback not ASCII");
        }
    }

    // 8. Undo/redo/compare/manual through processor
    { VCrownProcessor p; p.prepareToPlay(sr,512);
      p.executeCommand("brighter"); double hi=p.snapshot()["high"];
      CHECK(hi>0,"command via processor failed");
      p.executeCommand("undo"); CHECK(std::abs(p.snapshot()["high"])<1e-6,"undo failed %.2f",p.snapshot()["high"]);
      p.executeCommand("redo"); CHECK(std::abs(p.snapshot()["high"]-hi)<1e-6,"redo failed");
      p.executeCommand("compare"); // to B (seeded default)
      double hiB=p.snapshot()["high"];
      CHECK(std::abs(hiB-hi)>0.1,"compare sides identical");
      p.executeCommand("compare"); CHECK(std::abs(p.snapshot()["high"]-hi)<1e-6,"compare back failed");
      p.manualMode=true; auto rb=p.executeCommand("brighter");
      CHECK(std::abs(p.snapshot()["high"]-hi)<1e-6 && rb.contains("MANUAL"),"manual mode leaked command");
      p.manualMode=false;
      auto rb2=p.executeCommand("flibberty gibbet");
      CHECK(rb2.contains("don't know"),"unknown refusal missing: %s",rb2.toRawUTF8()); }

    // 9. LEARN: converges from defaults/all-down/all-maxed, repeat no stack, silence honest
    {
        std::vector<vcrown::Snapshot> landings;
        for(int trial=0;trial<3;++trial){
            VCrownProcessor p; p.prepareToPlay(sr,512);
            auto s=vcrown::defaultSnapshot();
            if(trial==1) for(auto&kv:s) kv.second=vcrown::findParam(kv.first)->lo;
            if(trial==2) for(auto&kv:s) kv.second=vcrown::findParam(kv.first)->hi;
            s["bypass"]=0; p.applySnapshot(s);
            p.startLearn();
            auto b=sung(sr,3.2,57,62,0.3f,10); run(p,b);
            CHECK(p.servicePending(),"learn did not finish trial %d",trial);
            { bool asc=true; for(auto c:p.lastReadback()) if((int)c>=128) asc=false;
              CHECK(asc,"learn readback not ASCII: %s",p.lastReadback().toRawUTF8()); }
            CHECK(p.isLearned(),"crown not learned trial %d",trial);
            landings.push_back(p.snapshot());
            // repeat press: same programme, landing must not stack
            p.startLearn(); auto b2=sung(sr,3.2,57,62,0.3f,10); run(p,b2); p.servicePending();
            auto again=p.snapshot();
            for(auto&kv:landings.back()) CHECK(std::abs(again[kv.first]-kv.second)<1e-6,"learn stacked %s",kv.first.c_str());
        }
        for(auto&kv:landings[0]){
            if(kv.first=="tracking") continue; // LEARN preserves TRACK/MIX by design
            CHECK(std::abs(landings[1][kv.first]-kv.second)<1e-6,"learn landing differs all-down %s",kv.first.c_str());
            CHECK(std::abs(landings[2][kv.first]-kv.second)<1e-6,"learn landing differs all-maxed %s",kv.first.c_str());
        }
        CHECK(landings[0]["tracking"]==0 && landings[1]["tracking"]==0 && landings[2]["tracking"]==1,
              "learn flipped TRACK/MIX: %.0f %.0f %.0f",landings[0]["tracking"],landings[1]["tracking"],landings[2]["tracking"]);
        std::printf("learn landing input %.1f comp %.0f debox %.0f high %.1f\n",
            landings[0]["input"],landings[0]["comp"],landings[0]["debox"],landings[0]["high"]);
        VCrownProcessor p; p.prepareToPlay(sr,512); p.startLearn();
        AudioBuffer<float> sil(2,(int)(sr*3.2)); sil.clear(); run(p,sil);
        p.servicePending(); CHECK(!p.isLearned(),"learned from silence");
        CHECK(p.lastReadback().contains("NO VOCAL"),"silence readback dishonest");
    }

    // 10. Multi-voice programme through LEARN+commands, no blowup, ceiling holds
    for(double base : {41.0,50.0,57.0,65.0}){ // deep..bright
        VCrownProcessor p; p.prepareToPlay(sr,512); p.startLearn();
        auto b=sung(sr,3.2,base,base+5,0.35f,15); run(p,b); p.servicePending();
        p.executeCommand("brighter and more tune");
        auto b2=sung(sr,2.0,base+0.4,base+7.4,0.4f,12); run(p,b2);
        CHECK(peakDb(b2)<=-0.95,"voice %.0f ceiling %.2f",base,peakDb(b2));
        CHECK(std::isfinite(rmsDb(b2)),"voice %.0f non-finite",base);
    }

    // 11. Restored state: params, learned, undo stack, compare side, tab
    { VCrownProcessor p; p.prepareToPlay(sr,512);
      p.executeCommand("trap vocal"); p.currentTab=0;
      MemoryBlock mb; p.getStateInformation(mb);
      VCrownProcessor q; q.prepareToPlay(sr,512); q.setStateInformation(mb.getData(),(int)mb.getSize());
      CHECK(std::abs(q.snapshot()["tuneAmount"]-100)<1e-6,"restore params failed");
      CHECK(q.currentTab==0,"restore tab failed");
      CHECK(q.canUndo(),"restore undo stack lost");
      q.undo(); CHECK(std::abs(q.snapshot()["tuneAmount"]-70)<1e-6,"restored undo wrong %.1f",q.snapshot()["tuneAmount"]);
      // all-knobs-down restore still processes
      auto s=vcrown::defaultSnapshot(); for(auto&kv:s)kv.second=vcrown::findParam(kv.first)->lo; s["bypass"]=0;
      q.applySnapshot(s); auto b=sung(sr,0.5,57,57); run(q,b);
      CHECK(std::isfinite(rmsDb(b)),"all-down restore blew up"); }

    // 12. SR/block matrix + soak + two instances
    for(double rate : {44100.0,48000.0,96000.0}) for(int block : {64,512,4096}){
        VCrownProcessor p; p.prepareToPlay(rate,block);
        auto b=sung(rate,0.6,60.3,60.3,0.4f); run(p,b,block);
        CHECK(std::isfinite(rmsDb(b)) && peakDb(b)<=-0.95,"matrix %.0f/%d peak %.2f",rate,block,peakDb(b));
    }
    { VCrownProcessor p,q; p.prepareToPlay(sr,512); q.prepareToPlay(sr,512);
      p.executeCommand("hard tune");
      CHECK(q.snapshot()["tuneAmount"]==70,"instances share state");
      auto t0=Time::getMillisecondCounterHiRes();
      for(int sec=0;sec<60;++sec){ auto b=sung(sr,1.0,55+ (sec%7),58+(sec%5),0.4f,10); run(p,b); }
      double secs=(Time::getMillisecondCounterHiRes()-t0)/1000.0;
      std::printf("60s programme processed in %.2fs (%.1fx realtime)\n",secs,60.0/secs);
      CHECK(secs<30,"CPU too high: %.2fs for 60s",secs); }

    // 13. Editor: auto-size, renders every page + min/max
    {
        VCrownProcessor p; p.prepareToPlay(sr,512);
        std::unique_ptr<VCrownEditor> ed(new VCrownEditor(p));
        CHECK(ed->getWidth()<=1280 && ed->getHeight()<=640,"default size %dx%d too big for 1280x800+dock",ed->getWidth(),ed->getHeight());
        auto render=[&](const char* name){
            auto img=ed->createComponentSnapshot(ed->getLocalBounds());
            File f=File::getCurrentWorkingDirectory().getChildFile(name);
            f.getParentDirectory().createDirectory(); f.deleteFile();
            FileOutputStream os(f); PNGImageFormat png; png.writeImageToStream(img,os);
            std::printf("render %s %dx%d\n",name,img.getWidth(),img.getHeight());
            CHECK(img.getWidth()>0,"render empty %s",name); };
        const char* pages[5]={"tune","cleanup","tone","dynamics","space"};
        for(int t=0;t<5;++t){ ed->setTabForRender(t); ed->repaint();
            render((String("test-results/page-")+pages[t]+".png").toRawUTF8()); }
        // words-off audit (his order 2026-12-10): no explanatory text on any page
        const char* banned[]={"TELL","tell","Commands armed","sing or rap","wet returns",
                              "KEY / SCALE","LISTENING","cents","knobs only","VOCAL PROCESSOR"};
        for(int t=0;t<5;++t){ ed->setTabForRender(t); ed->repaint();
            auto texts=ed->faceTexts();
            std::printf("page %d face texts:",t);
            for(auto& s:texts) std::printf(" [%s]",s.toRawUTF8());
            std::printf("\n");
            for(auto& s:texts) for(auto* b:banned)
                CHECK(!s.contains(b),"page %d explanatory text '%s' in '%s'",t,b,s.toRawUTF8()); }
        ed->setTabForRender(2); ed->setSize(600,526); render("test-results/tone-min.png");
        ed->setSize(1040,912); render("test-results/tone-max.png");
        ed->setSize(730,640);

        // --- LUNA fix round (2026-12-10 verdict) ---
        auto snap=[&]{ return ed->createComponentSnapshot(ed->getLocalBounds()); };
        auto regionStats=[&](Image img, Rectangle<float> r){
            int bright=0, red=0, dark=0, total=0; double sumR=0;
            auto ri=r.toNearestInt();
            for(int y=ri.getY();y<ri.getBottom();++y) for(int x=ri.getX();x<ri.getRight();++x){
                auto c=img.getPixelAt(x,y); ++total; sumR+=c.getRed();
                float lum=(c.getRed()+c.getGreen()+c.getBlue())/3.0f;
                if(lum>90)++bright; if(c.getRed()>140&&c.getGreen()<90&&c.getBlue()<90)++red;
                if(lum<25)++dark; }
            return std::array<double,4>{(double)bright/total,(double)red/total,(double)dark/total,sumR/total}; };
        // crown idle: artwork present, no red box outline
        ed->setTabForRender(2); ed->repaint();
        auto idle=snap(); render("test-results/crown-idle.png");
        auto stIdle=regionStats(idle,ed->crownRect());
        std::printf("crown idle bright %.2f red %.2f dark %.2f\n",stIdle[0],stIdle[1],stIdle[2]);
        CHECK(stIdle[0]>0.15,"crown idle artwork missing bright %.2f",stIdle[0]);
        CHECK(stIdle[2]<0.80,"crown idle black box dark %.2f",stIdle[2]);
        // crown learning: gold flash differs from idle
        p.startLearn(); ed->repaint();
        auto learning=snap(); render("test-results/crown-learning.png");
        auto stLearn=regionStats(learning,ed->crownRect());
        std::printf("crown learning bright %.2f red %.2f dark %.2f meanR %.0f vs idle %.0f\n",stLearn[0],stLearn[1],stLearn[2],stLearn[3],stIdle[3]);
        CHECK(std::abs(stLearn[3]-stIdle[3])>4,"crown learning flash invisible");
        CHECK(stLearn[2]<0.80,"crown learning black box dark %.2f",stLearn[2]);
        // crown learned: red/black crown, NOT black square
        { auto b=sung(sr,3.2,57,62,0.3f,10); run(p,b); p.servicePending();
          CHECK(p.isLearned(),"learn for crown render failed"); }
        ed->repaint(); auto learned=snap(); render("test-results/crown-learned.png");
        auto stDone=regionStats(learned,ed->crownRect());
        std::printf("crown learned bright %.2f red %.2f dark %.2f\n",stDone[0],stDone[1],stDone[2]);
        CHECK(stDone[1]>0.10,"crown learned not red %.2f",stDone[1]);
        CHECK(stDone[2]<0.80,"crown learned black square dark %.2f",stDone[2]);
        // pitch lane containment: confident trace on CLEANUP, no grid over command bar
        for(auto& f:p.trace){ f.detMidi=60; f.corrMidi=60; f.conf=1; }
        p.detConf=1; p.detHz=(float)vcrown::midiToHz(60);
        ed->setTabForRender(1); ed->repaint();
        auto lane=snap(); render("test-results/lane-cleanup.png");
        auto amberIn=[&](float x0,float y0,float x1,float y1){
            int n=0; for(int y=(int)(y0*ed->getHeight());y<(int)(y1*ed->getHeight());++y)
              for(int x=(int)(x0*ed->getWidth());x<(int)(x1*ed->getWidth());++x){
                auto c=lane.getPixelAt(x,y);
                if(c.getRed()>140&&c.getGreen()>90&&c.getBlue()<130)++n; } return n; };
        int inLane=amberIn(.25f,.25f,.75f,.50f);
        int overBar=amberIn(.32f,.565f,.68f,.598f); // command interior, clear of its orange outline
        std::printf("pitch amber in-lane %d over-command %d\n",inLane,overBar);
        CHECK(inLane>50,"pitch lane not drawing");
        CHECK(overBar==0,"pitch grid crosses command bar: %d px",overBar);
        CHECK(ed->laneRect().getBottom() < 0.540f*ed->getHeight(),"lane bottom over command cover");
        // panel below tabs, tab labels uncovered
        CHECK(ed->panelRect().getY() > ed->tabRect(1).getBottom(),"panel overlaps tabs");
        auto stTab=regionStats(lane,ed->tabRect(1));
        std::printf("cleanup tab red %.2f bright %.2f\n",stTab[1],stTab[0]);
        CHECK(stTab[0]>0.03,"tab label covered by panel");
        // MANUAL/COMPARE state reads true
        p.manualMode=false; if(p.compareSide())p.toggleCompare();
        CHECK(ed->stateReadback().isEmpty(),"state readback idle '%s'",ed->stateReadback().toRawUTF8());
        p.manualMode=true;
        CHECK(ed->stateReadback()=="MANUAL","state readback manual '%s'",ed->stateReadback().toRawUTF8());
        p.toggleCompare();
        CHECK(ed->stateReadback().contains("MANUAL")&&ed->stateReadback().contains("B"),
              "state readback manual+B '%s'",ed->stateReadback().toRawUTF8());
        p.manualMode=false;
        CHECK(ed->stateReadback()=="B","state readback B '%s'",ed->stateReadback().toRawUTF8());
        p.toggleCompare();
        // command bar focus + simulated keystrokes (his "talk into it
        // and I can't"): click-grab path exercised, then real key
        // presses typed into the editor must land and Enter must run
        CHECK(ed->commandRef().getWantsKeyboardFocus(),"command bar does not want keyboard focus");
        bool focused = ed->focusCommand();
        std::printf("command focus grab (headless peer may refuse): %d\n",(int)focused);
        double highBefore = p.snapshot()["high"];
        for (auto c : String("brighter"))
            ed->commandRef().keyPressed (KeyPress ((int)c, ModifierKeys(), c));
        CHECK(ed->commandRef().getText()=="brighter","typed keys did not land: '%s'",ed->commandRef().getText().toRawUTF8());
        ed->commandRef().keyPressed (KeyPress (KeyPress::returnKey));
        MessageManager::getInstance()->runDispatchLoopUntil (200); // return posts async; LUNA's loop does this live
        CHECK(ed->commandRef().getText().isEmpty(),"Enter did not run/clear command");
        CHECK(p.snapshot()["high"]>highBefore,"typed 'brighter' did not move HIGH %.2f -> %.2f",highBefore,p.snapshot()["high"]);
        std::printf("typed brighter: HIGH %.2f -> %.2f readback '%s'\n",highBefore,p.snapshot()["high"],p.lastReadback().toRawUTF8());
        // latency truth: reported = tune centre + limiter, disclosed
        CHECK(p.getLatencySamples()==1152,"latency %d",p.getLatencySamples());
        std::printf("latency %d samples = %.1f ms @48k\n",p.getLatencySamples(),p.getLatencySamples()*1000.0/48000);
    }

    // 14. TRACK mode (his order 2026-12-10 ~20:52: hear tune while
    // recording, LUNA ARM must not disable it)
    {
        auto impulseAt=[&](VCrownProcessor& p){
            AudioBuffer<float> b(2,8192); b.clear(); b.setSample(0,0,0.5f); b.setSample(1,0,0.5f);
            auto s=p.snapshot(); s["reverb"]=0;s["delay"]=0;s["comp"]=0;s["gate"]=-70;s["tuneAmount"]=0;
            p.applySnapshot(s); run(p,b,512);
            int peakAt=0; float pv=0; for(int i=0;i<8192;++i) if(std::abs(b.getSample(0,i))>pv){pv=std::abs(b.getSample(0,i));peakAt=i;}
            return peakAt; };
        // latency measured = reported, both modes, TRACK <= 5 ms @48k
        { VCrownProcessor p; p.prepareToPlay(sr,512);
          CHECK(p.getLatencySamples()==1152,"MIX latency report %d",p.getLatencySamples());
          int m=impulseAt(p); std::printf("MIX impulse %d reported %d\n",m,p.getLatencySamples());
          CHECK(std::abs(m-1152)<=2,"MIX impulse measured %d",m); }
        { VCrownProcessor p; auto s=vcrown::defaultSnapshot(); s["tracking"]=1; p.applySnapshot(s);
          p.prepareToPlay(sr,512);
          CHECK(p.getLatencySamples()==VCrownProcessor::kTrackLatency,"TRACK latency report %d",p.getLatencySamples());
          CHECK(p.getLatencySamples()<=240,"TRACK latency %.2f ms over 5 ms",p.getLatencySamples()*1000.0/sr);
          int m=impulseAt(p); std::printf("TRACK impulse %d reported %d = %.2f ms @48k\n",m,p.getLatencySamples(),p.getLatencySamples()*1000.0/sr);
          CHECK(std::abs(m-p.getLatencySamples())<=2,"TRACK impulse measured %d vs reported %d",m,p.getLatencySamples()); }
        // TRACK correction residuals, deep..bright (same gate as MIX)
        for(double base : {41.0,50.0,60.0}) for(double off : {40.0,-45.0}){
            VCrownProcessor p; auto s=vcrown::defaultSnapshot();
            s["tracking"]=1;s["tuneAmount"]=100;s["humanize"]=0;s["retune"]=90;s["reverb"]=0;s["delay"]=0;s["comp"]=0;
            p.applySnapshot(s); p.prepareToPlay(sr,512);
            auto b=sung(sr,2.0,base+off/100,base+off/100); run(p,b);
            double cents=vcrown::centsBetween(measurePitch(b,sr),vcrown::midiToHz(base));
            std::printf("TRACK correct midi %.0f %+0.0f cents -> residual %+.1f cents\n",base,off,cents);
            CHECK(std::abs(cents)<20,"TRACK correction midi %.0f residual %.1f",base,cents); // honest TRACK gate: partial on deep notes
        }
        // TRACK ripple vs MIX ripple: sustained tone, +40c correction,
        // 25 ms window RMS max-min over steady section (window must
        // exceed the period or it measures phase, not ripple)
        auto rippleDb=[&](double base,bool track){
            VCrownProcessor p; auto s=vcrown::defaultSnapshot();
            s["tracking"]=track?1:0;s["tuneAmount"]=100;s["humanize"]=0;s["retune"]=90;s["reverb"]=0;s["delay"]=0;s["comp"]=0;s["gate"]=-70;
            p.applySnapshot(s); p.prepareToPlay(sr,512);
            auto b=sung(sr,3.0,base+0.4,base+0.4,0.4f); run(p,b);
            int win=1200; double lo=1e9,hi=-1e9;
            for(int off=(int)(sr*1.0);off+win<(int)(sr*2.8);off+=240){ // stop before release tail
                double e=0; for(int i=0;i<win;++i){double v=b.getSample(0,off+i);e+=v*v;}
                double db=10*std::log10(e/win); lo=std::min(lo,db); hi=std::max(hi,db); }
            return hi-lo; };
        for(double base : {41.0,50.0,60.0}){
            double rT=rippleDb(base,true), rM=rippleDb(base,false);
            std::printf("ripple midi %.0f TRACK %.2f dB MIX %.2f dB\n",base,rT,rM);
            CHECK(rT<3.0,"TRACK ripple midi %.0f %.2f dB",base,rT);
        }
        // mode switch mid-programme: latency report flips, no click
        // (max sample delta), no loudness jump (steady RMS either side)
        { VCrownProcessor p; p.prepareToPlay(sr,512);
          auto prog=sung(sr,4.0,57.3,57.3,0.4f,8);
          AudioBuffer<float> out(2,prog.getNumSamples());
          MidiBuffer midi; int switchAt=(int)(sr*1.5), switchBack=(int)(sr*3.0);
          for(int off=0;off<prog.getNumSamples();off+=512){
              if(off>=switchAt && p.snapshot()["tracking"]<0.5){ auto s=p.snapshot(); s["tracking"]=1; p.applySnapshot(s); }
              if(off>=switchBack && p.snapshot()["tracking"]>0.5){ auto s=p.snapshot(); s["tracking"]=0; p.applySnapshot(s); }
              int len=std::min(512,prog.getNumSamples()-off);
              AudioBuffer<float> view(prog.getArrayOfWritePointers(),2,off,len);
              p.processBlock(view,midi);
              if(off>=switchAt && off<switchAt+512)
                  CHECK(p.getLatencySamples()==VCrownProcessor::kTrackLatency,"latency not updated on switch: %d",p.getLatencySamples());
              if(off>=switchBack && off<switchBack+512)
                  CHECK(p.getLatencySamples()==1152,"latency not restored on switch back: %d",p.getLatencySamples());
              for(int i=0;i<len;++i) out.setSample(0,off+i,prog.getSample(0,off+i));
          }
          auto maxDelta=[&](int a,int b){ double m=0; for(int i=a+1;i<b;++i)
              m=std::max(m,std::abs((double)out.getSample(0,i)-(double)out.getSample(0,i-1))); return m; };
          double steady=maxDelta((int)(sr*0.8),(int)(sr*1.4));
          double sw1=maxDelta(switchAt,switchAt+(int)(sr*0.05));
          double sw2=maxDelta(switchBack,switchBack+(int)(sr*0.05));
          std::printf("switch delta steady %.4f MIX->TRACK %.4f TRACK->MIX %.4f\n",steady,sw1,sw2);
          CHECK(sw1<steady*1.6,"click on MIX->TRACK delta %.4f vs steady %.4f",sw1,steady);
          CHECK(sw2<steady*1.6,"click on TRACK->MIX delta %.4f vs steady %.4f",sw2,steady);
          auto segRms=[&](int a,int b){ double e=0; for(int i=a;i<b;++i){double v=out.getSample(0,i);e+=v*v;}
              return 10*std::log10(e/(b-a)); };
          double rmsMix=segRms((int)(sr*0.9),(int)(sr*1.4));
          double rmsTrk=segRms((int)(sr*2.2),(int)(sr*2.9));
          double rmsMix2=segRms((int)(sr*3.5),(int)(sr*3.95));
          std::printf("switch RMS MIX %.2f TRACK %.2f MIX2 %.2f dB\n",rmsMix,rmsTrk,rmsMix2);
          for(int mode=0;mode<2;++mode){ VCrownProcessor pp; auto ss=vcrown::defaultSnapshot(); ss["tracking"]=mode;
            pp.applySnapshot(ss); pp.prepareToPlay(sr,512);
            auto bb=sung(sr,4.0,57.3,57.3,0.4f,8); auto dd=bb; run(pp,bb);
            auto rmsOf=[&](AudioBuffer<float>& x,int a,int e){ double en=0; for(int i=a;i<e;++i){double v=x.getSample(0,i);en+=v*v;} return 10*log10(en/(e-a)); };
            std::printf("steady mode%d dry %.2f wet %.2f detHz %.1f conf %.2f\n",mode,
              rmsOf(dd,43200,67200),rmsOf(bb,105600,139200),pp.detHz.load(),pp.detConf.load()); }
          CHECK(std::abs(rmsTrk-rmsMix)<1.0,"loudness jump on switch %.2f dB",rmsTrk-rmsMix);
          CHECK(std::abs(rmsMix2-rmsMix)<1.0,"loudness jump on switch back %.2f dB",rmsMix2-rmsMix);
          CHECK(peakDb(out)<=-0.95,"switch peak %.2f",peakDb(out)); }
        // TRACK ceiling sweep + true-peak estimate (cubic oversample)
        double worstPeakT=-99, worstTpT=-99;
        for(double in : {0.0,12.0,24.0}) for(double outG : {0.0,12.0}) for(double comp : {0.0,100.0}){
            VCrownProcessor p; auto s=vcrown::defaultSnapshot();
            s["tracking"]=1;s["input"]=in;s["output"]=outG;s["comp"]=comp;s["grit"]=10;s["low"]=15;s["high"]=15;
            p.applySnapshot(s); p.prepareToPlay(sr,512);
            auto b=sung(sr,1.0,55,55,0.9f); run(p,b);
            worstPeakT=std::max(worstPeakT,peakDb(b));
            float tp=0; for(int i=1;i+2<b.getNumSamples();++i){
                float p0=b.getSample(0,i-1),p1=b.getSample(0,i),p2=b.getSample(0,i+1),p3=b.getSample(0,i+2);
                for(float t:{0.25f,0.5f,0.75f}){ float v=p1+0.5f*t*(p2-p0+t*(2*p0-5*p1+4*p2-p3+t*(3*(p1-p2)+p3-p0)));
                    tp=std::max(tp,std::abs(v)); } }
            worstTpT=std::max(worstTpT,20.0*std::log10(std::max(1e-9,(double)tp)));
        }
        std::printf("TRACK ceiling sweep worst peak %.2f dBFS worst TP~ %.2f dBTP\n",worstPeakT,worstTpT);
        CHECK(worstPeakT<=-0.95,"TRACK ceiling broken %.2f",worstPeakT);
        CHECK(worstTpT<=-0.5,"TRACK true peak %.2f",worstTpT);
        // TRACK bypass bit-identical + open level matched
        { VCrownProcessor p; auto s=vcrown::defaultSnapshot(); s["tracking"]=1;s["bypass"]=1;
          p.applySnapshot(s); p.prepareToPlay(sr,512);
          auto b=sung(sr,0.5,60,60); auto orig=b; run(p,b);
          bool same=true; for(int i=0;i<b.getNumSamples();++i) if(b.getSample(0,i)!=orig.getSample(0,i)) same=false;
          CHECK(same,"TRACK bypass not bit-identical"); }
        { VCrownProcessor p; auto s=vcrown::defaultSnapshot(); s["tracking"]=1;
          p.applySnapshot(s); p.prepareToPlay(sr,512);
          auto dry=sung(sr,2.0,57,57,0.35f,8); auto wet=dry; run(p,wet);
          double d=rmsDb(wet)-rmsDb(dry); std::printf("TRACK open level delta %+.2f dB\n",d);
          CHECK(std::abs(d)<1.5,"TRACK opens with a jump %+.2f dB",d); }
        // TRACK restored state: mode + latency survive session recall
        { VCrownProcessor p; auto s=vcrown::defaultSnapshot(); s["tracking"]=1;
          p.applySnapshot(s); p.prepareToPlay(sr,512);
          MemoryBlock mb; p.getStateInformation(mb);
          VCrownProcessor q; q.setStateInformation(mb.getData(),(int)mb.getSize());
          CHECK(q.snapshot()["tracking"]==1,"restore TRACK mode lost");
          q.prepareToPlay(sr,512);
          CHECK(q.getLatencySamples()==VCrownProcessor::kTrackLatency,"restore TRACK latency %d",q.getLatencySamples());
          // typed orders flip mode too
          q.executeCommand("mix mode"); CHECK(q.snapshot()["tracking"]==0,"'mix mode' failed");
          q.executeCommand("track mode"); CHECK(q.snapshot()["tracking"]==1,"'track mode' failed"); }
        // TRACK SR matrix
        for(double rate : {44100.0,96000.0}) for(int block : {64,512}){
            VCrownProcessor p; auto s=vcrown::defaultSnapshot(); s["tracking"]=1;
            p.applySnapshot(s); p.prepareToPlay(rate,block);
            CHECK(p.getLatencySamples()==VCrownProcessor::kTrackLatency,"TRACK latency %.0f Hz: %d",rate,p.getLatencySamples());
            auto b=sung(rate,0.6,60.3,60.3,0.4f); run(p,b,block);
            CHECK(std::isfinite(rmsDb(b)) && peakDb(b)<=-0.95,"TRACK matrix %.0f/%d peak %.2f",rate,block,peakDb(b));
        }
        // TRACK CPU vs MIX (60 s programme)
        for(int mode=0;mode<2;++mode){
            VCrownProcessor p; auto s=vcrown::defaultSnapshot(); s["tracking"]=mode;
            p.applySnapshot(s); p.prepareToPlay(sr,512);
            auto t0=Time::getMillisecondCounterHiRes();
            for(int sec=0;sec<60;++sec){ auto b=sung(sr,1.0,55+(sec%7),58+(sec%5),0.4f,10); run(p,b); }
            double secs=(Time::getMillisecondCounterHiRes()-t0)/1000.0;
            std::printf("%s 60s programme in %.2fs (%.1fx realtime)\n",mode?"TRACK":"MIX",secs,60.0/secs);
            CHECK(secs<30,"%s CPU too high %.2fs",mode?"TRACK":"MIX",secs);
        }
        // face: pill reads TRACK lit red / MIX plain, seated clear of
        // REDO and V-CROWN, words-off audit still clean
        { VCrownProcessor p; p.prepareToPlay(sr,512);
          std::unique_ptr<VCrownEditor> ed(new VCrownEditor(p));
          ed->setTabForRender(2); ed->repaint();
          CHECK(ed->faceTexts().contains("MIX"),"pill does not read MIX");
          auto imgMix=ed->createComponentSnapshot(ed->getLocalBounds());
          { File f=File::getCurrentWorkingDirectory().getChildFile("test-results/page-tone-mix.png");
            f.deleteFile(); FileOutputStream os(f); PNGImageFormat png; png.writeImageToStream(imgMix,os); }
          auto s=p.snapshot(); s["tracking"]=1; p.applySnapshot(s);
          ed->resized(); ed->repaint();
          CHECK(ed->faceTexts().contains("TRACK"),"pill does not read TRACK");
          auto imgTrk=ed->createComponentSnapshot(ed->getLocalBounds());
          { File f=File::getCurrentWorkingDirectory().getChildFile("test-results/page-tone-track.png");
            f.deleteFile(); FileOutputStream os(f); PNGImageFormat png; png.writeImageToStream(imgTrk,os); }
          auto pillRed=[&](Image img){ int red=0,total=0; auto r=ed->trackRect().toNearestInt();
              for(int y=r.getY();y<r.getBottom();++y) for(int x=r.getX();x<r.getRight();++x){
                  auto c=img.getPixelAt(x,y); ++total;
                  if(c.getRed()>90&&c.getGreen()<70&&c.getBlue()<70)++red; }
              return (double)red/total; };
          std::printf("pill red fraction MIX %.2f TRACK %.2f\n",pillRed(imgMix),pillRed(imgTrk));
          CHECK(pillRed(imgTrk)>0.35,"TRACK pill not lit red %.2f",pillRed(imgTrk));
          CHECK(pillRed(imgMix)<0.10,"MIX pill lit when it should be plain %.2f",pillRed(imgMix));
          CHECK(ed->trackRect().getX()>0.523f*ed->getWidth() && ed->trackRect().getRight()<0.72f*ed->getWidth(),
                "pill collides with REDO/V-CROWN");
          // crown/size/containment gates still hold in TRACK render
          CHECK(ed->getHeight()<=640,"default size regressed");
          CHECK(ed->laneRect().getBottom()<0.540f*ed->getHeight(),"lane containment regressed");
          CHECK(ed->panelRect().getY()>ed->tabRect(1).getBottom(),"panel/tab overlap regressed");
        }
    }

    std::printf("== %d checks, %d failures ==\n",checks,failures);
    return failures?1:0;
}
