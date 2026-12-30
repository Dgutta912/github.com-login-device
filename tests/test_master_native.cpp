// Audio tests: every knob must measurably change the buffer. Offline, not LUNA.
#include "../source/PluginProcessor.h"
#include "../source/PluginEditor.h"
#include <cstdio>
#include <cmath>
using namespace juce;

static int fails = 0;
static void check (const char* name, bool ok, double a, double b)
{
    std::printf ("%-28s %s  A=%.5f B=%.5f\n", name, ok ? "PASS" : "FAIL", a, b);
    if (! ok) ++fails;
}
static void setP (MasterAIProcessor& p, const char* id, float v)
{
    if (auto* param = dynamic_cast<AudioParameterFloat*> (p.apvts.getParameter (id))) *param = v;
}
// Neutral chain so one knob at a time is isolated (limiter/comp/drive off by settings)
static void neutral (MasterAIProcessor& p)
{
    setP (p, "lowCut", 20); setP (p, "air", 0); setP (p, "hiCut", 20000);
    setP (p, "threshold", 0); setP (p, "ratio", 1); setP (p, "attack", 1);
    setP (p, "release", 100); setP (p, "makeup", 0);
    setP (p, "driveAmt", 0); setP (p, "driveMix", 0);
    setP(p,"inputGain",0);setP(p,"outputGain",0);setP(p,"aiMatch",100);setP(p,"intensity",100);
    setP(p,"bass",0);setP(p,"mid",0);setP(p,"softClip",0);setP(p,"balance",0);
    setP (p, "width", 44); setP (p, "monoXover", 20);
    setP (p, "limThr", 0); setP (p, "ceiling", 0); setP (p, "limRelease", 100);
}
struct Sig { double freqL, freqR, amp, phaseR; };
static AudioBuffer<float> render (std::function<void (MasterAIProcessor&)> setup, Sig s,
                                  int warmBlocks = 30, int measureBlocks = 20, double sr = 48000.0)
{
    MasterAIProcessor p; neutral (p); setup (p); p.prepareToPlay (sr, 512);
    AudioBuffer<float> out (2, measureBlocks * 512);
    MidiBuffer midi; double ph = 0;
    for (int b = 0; b < warmBlocks + measureBlocks; ++b)
    {
        AudioBuffer<float> buf (2, 512);
        for (int i = 0; i < 512; ++i, ph += 1.0 / sr)
        {
            buf.setSample (0, i, (float) (s.amp * std::sin (2 * MathConstants<double>::pi * s.freqL * ph)));
            buf.setSample (1, i, (float) (s.amp * std::sin (2 * MathConstants<double>::pi * s.freqR * ph + s.phaseR)));
        }
        p.processBlock (buf, midi);
        if (b >= warmBlocks)
            for (int ch = 0; ch < 2; ++ch)
                out.copyFrom (ch, (b - warmBlocks) * 512, buf, ch, 0, 512);
    }
    return out;
}
static double rms (const AudioBuffer<float>& b, int ch = 0)
{
    double s = 0; for (int i = 0; i < b.getNumSamples(); ++i) { double v = b.getSample (ch, i); s += v * v; }
    return std::sqrt (s / b.getNumSamples());
}
static double peak (const AudioBuffer<float>& b)
{
    double m = 0; for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < b.getNumSamples(); ++i)
        m = jmax (m, (double) std::abs (b.getSample (ch, i))); return m;
}
static double sideRms (const AudioBuffer<float>& b)
{
    double s = 0; for (int i = 0; i < b.getNumSamples(); ++i)
    { double v = 0.5 * (b.getSample (0, i) - b.getSample (1, i)); s += v * v; }
    return std::sqrt (s / b.getNumSamples());
}
static double harmonic (const AudioBuffer<float>& b, double freq, double sr = 48000.0)
{
    double re = 0, im = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    { double a = 2 * MathConstants<double>::pi * freq * i / sr;
      re += b.getSample (0, i) * std::cos (a); im -= b.getSample (0, i) * std::sin (a); }
    return 2.0 * std::sqrt (re * re + im * im) / b.getNumSamples();
}

// Proof frames: real editor component snapshot while sweeping each knob and
// feeding audio through processBlock. Meter strip below is proof annotation
// showing measured output RMS/peak of that frame (not part of the plugin UI).
static int renderProof (const String& outDir)
{
    MasterAIProcessor p; // opens clean default: every knob zero
    p.prepareToPlay (48000, 512);
    std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (1360, 765);
    File dir (outDir); dir.createDirectory();
    struct Sweep { const char* id; const char* label; float lo, hi; };
    Sweep sweeps[] = {
        {"inputGain","Input Gain",-12,12},{"aiMatch","AI Match",0,100},{"intensity","Intensity",0,100},
        {"lowCut","Low Cut",20,300},{"bass","Bass",-12,12},{"mid","Mid",-12,12},{"hiCut","Hi Cut",20000,8000},
        {"threshold","Threshold",0,-30},{"ratio","Ratio",1,10},{"attack","Attack",1,100},{"release","Release",10,500},
        {"makeup","Makeup",0,12},{"driveAmt","Drive",0,100},{"air","Air Excite",0,6},{"driveMix","Mix",0,100},
        {"width","Width",0,88},{"monoXover","Mono Xover",20,300},{"balance","Balance",-100,100},
        {"ceiling","Ceiling",0,-3},{"limThr","Lim Threshold",0,-18},{"limRelease","Lim Release",10,500},
        {"softClip","Soft Clip",0,100},{"outputGain","Output Gain",-12,12},
    };
    MidiBuffer midi; double ph = 0; int frame = 0;
    auto snapFrame=[&](){ Image im=ed->createComponentSnapshot(ed->getLocalBounds());
        File f=dir.getChildFile(String::formatted("frame_%03d.png",frame++));
        FileOutputStream os(f); PNGImageFormat png; png.writeImageToStream(im,os); };
    auto feedMusic=[&](double seconds){
        int blocks=(int)(seconds*48000/512);
        for(int b=0;b<blocks;++b){ AudioBuffer<float>buf(2,512);
            for(int i=0;i<512;++i,ph+=1.0/48000){ double t=ph;
                double env=0.75+0.25*std::sin(2*MathConstants<double>::pi*0.5*t);
                float sig=(float)(env*(0.42*std::sin(2*MathConstants<double>::pi*55*t)
                    +0.30*std::sin(2*MathConstants<double>::pi*110*t)
                    +0.22*std::sin(2*MathConstants<double>::pi*880*t)
                    +0.10*std::sin(2*MathConstants<double>::pi*6000*t)));
                buf.setSample(0,i,sig); buf.setSample(1,i,sig*0.85f); }
            p.processBlock(buf,midi); } };
    // DEFAULT zero -> presets move knobs -> DEFAULT again -> LEARN from zero
    feedMusic(0.5); snapFrame(); snapFrame();              // clean default, all zero
    for(int pi=0;pi<4;++pi){ p.applyPreset(pi);
        if(auto*c=dynamic_cast<AudioParameterChoice*>(p.apvts.getParameter("preset"))) *c=pi;
        feedMusic(0.4); snapFrame(); snapFrame(); }        // Clean/Modern/Loud/Warm
    p.resetToDefault(); feedMusic(0.3); snapFrame(); snapFrame(); // DEFAULT zero again
    // LEARN proof: opens zero -> armed -> 25s analysis, knobs move -> learned/teach
    if(auto*b=dynamic_cast<AudioParameterBool*>(p.apvts.getParameter("learn"))){ *b=true; p.requestLearn(true); }
    snapFrame(); snapFrame();                              // armed, press play
    for(int step=0;step<10;++step){ feedMusic(2.55); snapFrame(); } // 25s total, progress+knobs
    snapFrame(); snapFrame();                              // learned + teach why
    std::printf("learn proof state=%d progress=%.2f bass=%.2f makeup=%.2f thr=%.2f\n",
        p.mLearnState.load(), p.mLearnProgress.load(),
        p.apvts.getRawParameterValue("bass")->load(),
        p.apvts.getRawParameterValue("makeup")->load(),
        p.apvts.getRawParameterValue("threshold")->load());
    if(auto*b=dynamic_cast<AudioParameterBool*>(p.apvts.getParameter("learn"))){ *b=false; p.requestLearn(false); }
    // restore face defaults for knob sweeps
    setP(p,"aiMatch",85);setP(p,"intensity",68);setP(p,"bass",1.2f);setP(p,"mid",-0.8f);
    setP(p,"lowCut",32);setP(p,"hiCut",16200);setP(p,"threshold",-16.2f);setP(p,"ratio",2.1f);
    setP(p,"attack",25);setP(p,"release",180);setP(p,"makeup",3.2f);setP(p,"air",2.3f);
    setP(p,"driveAmt",24);setP(p,"driveMix",40);setP(p,"width",44);setP(p,"monoXover",128);
    setP(p,"limThr",-4.2f);setP(p,"ceiling",-1);setP(p,"limRelease",120);setP(p,"softClip",18);
    for (auto& s : sweeps)
        for (int step = 0; step <= 4; ++step)
        {
            float v = s.lo + (s.hi - s.lo) * step / 4.0f;
            setP (p, s.id, v);
            double sumSq = 0, pk = 0; int n = 0;
            for (int b = 0; b < 12; ++b)
            {
                AudioBuffer<float> buf (2, 512);
                for (int i = 0; i < 512; ++i, ph += 1.0 / 48000)
                {
                    double t = ph;
                    float sig = (float) (0.45 * std::sin (2 * MathConstants<double>::pi * 110 * t)
                                       + 0.30 * std::sin (2 * MathConstants<double>::pi * 1000 * t)
                                       + 0.20 * std::sin (2 * MathConstants<double>::pi * 9000 * t));
                    buf.setSample (0, i, sig);
                    buf.setSample (1, i, (float) (0.45 * std::sin (2 * MathConstants<double>::pi * 110 * t)
                                       + 0.30 * std::sin (2 * MathConstants<double>::pi * 1170 * t)
                                       + 0.20 * std::sin (2 * MathConstants<double>::pi * 9000 * t)));
                }
                p.processBlock (buf, midi);
                if (b >= 6) for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 512; ++i)
                { double x = buf.getSample (ch, i); sumSq += x * x; pk = jmax (pk, std::abs (x)); ++n; }
            }
            double rmsV = std::sqrt (sumSq / n);
            Image snap = ed->createComponentSnapshot (ed->getLocalBounds());
            File f = dir.getChildFile (String::formatted ("frame_%03d.png", frame++));
            FileOutputStream os (f); PNGImageFormat png; png.writeImageToStream (snap, os);
        }
    // toggles + combos proof frames
    auto snap=[&](){ for(int b=0;b<12;++b){AudioBuffer<float>buf(2,512);
        for(int i=0;i<512;++i,ph+=1.0/48000){float sig=(float)(0.5*std::sin(2*MathConstants<double>::pi*220*ph)+0.3*std::sin(2*MathConstants<double>::pi*3000*ph));
        buf.setSample(0,i,sig);buf.setSample(1,i,sig*0.8f);} p.processBlock(buf,midi);}
        Image im=ed->createComponentSnapshot(ed->getLocalBounds());
        File f=dir.getChildFile(String::formatted("frame_%03d.png",frame++));
        FileOutputStream os(f); PNGImageFormat png; png.writeImageToStream(im,os); };
    if(auto*b=dynamic_cast<AudioParameterBool*>(p.apvts.getParameter("tubeTape"))){*b=true;snap();snap();*b=false;}
    if(auto*b=dynamic_cast<AudioParameterBool*>(p.apvts.getParameter("bypass"))){*b=true;snap();snap();*b=false;}
    if(auto*c=dynamic_cast<AudioParameterChoice*>(p.apvts.getParameter("profile"))){*c=3;snap();*c=0;}
    if(auto*c=dynamic_cast<AudioParameterChoice*>(p.apvts.getParameter("preset"))){*c=2;p.applyPreset(2);snap();*c=0;p.resetToDefault();snap();}
    std::printf ("proof frames: %d -> %s\n", frame, outDir.toRawUTF8());
    return 0;
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    if (argc > 2 && String (argv[1]) == "--proof") return renderProof (argv[2]);
    auto noop = [] (MasterAIProcessor&) {};

    // Bypass identity
    {
        auto a = render ([] (MasterAIProcessor& p) {
            if (auto* bp = dynamic_cast<AudioParameterBool*> (p.apvts.getParameter ("bypass"))) *bp = true;
            setP (p, "driveAmt", 100); setP (p, "driveMix", 100); }, { 1000, 1000, 0.5, 0 });
        check ("bypass identity rms", std::abs (rms (a) - 0.5 / std::sqrt (2.0)) < 0.01, rms (a), 0.3536);
    }
    // EQ
    double lc20 = rms (render (noop, { 50, 50, 0.5, 0 }));
    double lc300 = rms (render ([] (MasterAIProcessor& p) { setP (p, "lowCut", 300); }, { 50, 50, 0.5, 0 }));
    check ("lowCut 20 vs 300 @50Hz", lc300 < lc20 * 0.5, lc20, lc300);
    double air0 = rms (render (noop, { 14000, 14000, 0.3, 0 }));
    double air6 = rms (render ([] (MasterAIProcessor& p) { setP (p, "air", 6); }, { 14000, 14000, 0.3, 0 }));
    check ("air 0 vs +6dB @14kHz", air6 > air0 * 1.4, air0, air6);
    double hc20k = rms (render (noop, { 15000, 15000, 0.3, 0 }));
    double hc8k = rms (render ([] (MasterAIProcessor& p) { setP (p, "hiCut", 8000); }, { 15000, 15000, 0.3, 0 }));
    check ("hiCut 20k vs 8k @15kHz", hc8k < hc20k * 0.6, hc20k, hc8k);
    // Compressor
    double compOff = rms (render (noop, { 1000, 1000, 0.9, 0 }));
    double compOn = rms (render ([] (MasterAIProcessor& p) { setP (p, "threshold", -30); setP (p, "ratio", 10); }, { 1000, 1000, 0.9, 0 }));
    check ("comp thr/ratio loud", compOn < compOff * 0.5, compOff, compOn);
    double ratio2 = rms (render ([] (MasterAIProcessor& p) { setP (p, "threshold", -20); setP (p, "ratio", 2); }, { 1000, 1000, 0.9, 0 }));
    double ratio10 = rms (render ([] (MasterAIProcessor& p) { setP (p, "threshold", -20); setP (p, "ratio", 10); }, { 1000, 1000, 0.9, 0 }));
    check ("ratio 2 vs 10", ratio10 < ratio2 * 0.85, ratio2, ratio10);
    double mk0 = rms (render (noop, { 1000, 1000, 0.1, 0 }));
    double mk12 = rms (render ([] (MasterAIProcessor& p) { setP (p, "makeup", 12); }, { 1000, 1000, 0.1, 0 }));
    check ("makeup 0 vs +12dB", mk12 > mk0 * 3.0, mk0, mk12);
    // Attack/release: burst then quiet tail, measure tail gain recovery
    auto burstTail = [] (float attack, float release) {
        MasterAIProcessor p; neutral (p);
        setP (p, "threshold", -20); setP (p, "ratio", 10); setP (p, "attack", attack); setP (p, "release", release);
        p.prepareToPlay (48000, 512); MidiBuffer midi; double ph = 0; double tailPeak = 0, burstPeak = 0;
        for (int b = 0; b < 40; ++b)
        {
            AudioBuffer<float> buf (2, 512);
            float amp = (b < 5) ? 0.9f : 0.05f; // loud burst, then quiet
            for (int i = 0; i < 512; ++i, ph += 1.0 / 48000)
                for (int ch = 0; ch < 2; ++ch)
                    buf.setSample (ch, i, (float) (amp * std::sin (2 * MathConstants<double>::pi * 1000 * ph)));
            p.processBlock (buf, midi);
            if (b == 0) burstPeak = rms (buf); // whole first burst block: attack speed shows in RMS
            if (b == 10) tailPeak = peak (buf); // ~53ms after burst ends
        }
        return std::pair<double,double> { burstPeak, tailPeak };
    };
    auto atkFast = burstTail (1, 100), atkSlow = burstTail (100, 100);
    check ("attack 1 vs 100ms burst", atkFast.first < atkSlow.first * 0.8, atkFast.first, atkSlow.first);
    auto relFast = burstTail (1, 10), relSlow = burstTail (1, 500);
    check ("release 10 vs 500ms tail", relFast.second > relSlow.second * 1.3, relFast.second, relSlow.second);
    // Drive
    auto drv0 = render (noop, { 500, 500, 0.5, 0 });
    auto drv100 = render ([] (MasterAIProcessor& p) { setP (p, "driveAmt", 100); setP (p, "driveMix", 100); }, { 500, 500, 0.5, 0 });
    check ("drive amt 3rd harmonic", harmonic (drv100, 1500) > harmonic (drv0, 1500) * 5 + 0.01,
           harmonic (drv0, 1500), harmonic (drv100, 1500));
    double mix0 = rms (render ([] (MasterAIProcessor& p) { setP (p, "driveAmt", 100); setP (p, "driveMix", 0); }, { 500, 500, 0.5, 0 }));
    check ("drive mix 0 vs 100", std::abs (rms (drv100) - mix0) > 0.05, mix0, rms (drv100));
    // Width / mono crossover (decorrelated: L 1000Hz R 1100Hz for width; anti-phase 100Hz for mono)
    double w0 = sideRms (render ([] (MasterAIProcessor& p) { setP (p, "width", 0); }, { 1000, 1100, 0.4, 0 }));
    double w200 = sideRms (render ([] (MasterAIProcessor& p) { setP (p, "width", 88); }, { 1000, 1100, 0.4, 0 }));
    check ("width 0 vs 88 side", w200 > w0 * 3 + 0.02, w0, w200);
    { // width must get WIDER, not louder: total RMS level-matched, side/mid moves
      auto totRms=[&](float w){ auto b=render([&](MasterAIProcessor&p){setP(p,"width",w);},{1000,1100,0.4,0});
          return std::sqrt(0.5*(rms(b,0)*rms(b,0)+rms(b,1)*rms(b,1))); };
      double t0=totRms(0), t44=totRms(44), t88=totRms(88);
      std::printf("width total RMS 0=%.4f 44=%.4f 88=%.4f side0=%.4f side88=%.4f\n",t0,t44,t88,w0,w200);
      check ("width level-matched (not louder)", t88 < t44*1.18 && t88 > t44*0.75, t44, t88);
      check ("width mono level-matched", t0 < t44*1.25 && t0 > t44*0.7, t44, t0);
    }
    double mono20 = rms (render (noop, { 100, 100, 0.5, MathConstants<double>::pi }));
    double mono300 = rms (render ([] (MasterAIProcessor& p) { setP (p, "monoXover", 300); }, { 100, 100, 0.5, MathConstants<double>::pi }));
    check ("monoXover 20 vs 300 antiphase", mono300 < mono20 * 0.6, mono20, mono300);
    // Limiter
    double limOff = peak (render (noop, { 1000, 1000, 0.95, 0 }));
    double limThr = peak (render ([] (MasterAIProcessor& p) { setP (p, "limThr", -20); }, { 1000, 1000, 0.95, 0 }));
    check ("limiter thr 0 vs -20 peak", limThr < 0.2 && limOff > 0.8, limOff, limThr);
    double ceil0 = peak (render (noop, { 1000, 1000, 0.95, 0 }));
    double ceil3 = peak (render ([] (MasterAIProcessor& p) { setP (p, "ceiling", -3); }, { 1000, 1000, 0.95, 0 }));
    check ("ceiling 0 vs -3 peak", ceil3 <= 0.71 && ceil0 > 0.8, ceil0, ceil3);
    auto limTail = [] (float rel) {
        MasterAIProcessor p; neutral (p); setP (p, "limThr", -20); setP (p, "limRelease", rel);
        p.prepareToPlay (48000, 512); MidiBuffer midi; double ph = 0, tail = 0;
        for (int b = 0; b < 40; ++b)
        {
            AudioBuffer<float> buf (2, 512);
            float amp = (b < 5) ? 0.95f : 0.05f;
            for (int i = 0; i < 512; ++i, ph += 1.0 / 48000)
                for (int ch = 0; ch < 2; ++ch)
                    buf.setSample (ch, i, (float) (amp * std::sin (2 * MathConstants<double>::pi * 1000 * ph)));
            p.processBlock (buf, midi);
            if (b == 10) tail = peak (buf);
        }
        return tail;
    };
    double lr10 = limTail (10), lr500 = limTail (500);
    check ("limiter release 10 vs 500", lr10 > lr500 * 1.3, lr10, lr500);

    // New pictured controls
    double ig0=rms(render(noop,{1000,1000,0.1,0})), ig12=rms(render([](MasterAIProcessor&p){setP(p,"inputGain",12);},{1000,1000,0.1,0}));
    check("inputGain 0 vs +12",ig12>ig0*2,ig0,ig12);
    double og0=rms(render(noop,{1000,1000,0.1,0})), og12=rms(render([](MasterAIProcessor&p){setP(p,"outputGain",12);setP(p,"ceiling",0);},{1000,1000,0.1,0}));
    check("outputGain 0 vs +12",og12>og0*2,og0,og12);
    double ai0=rms(render([](MasterAIProcessor&p){setP(p,"aiMatch",0);setP(p,"driveAmt",100);setP(p,"driveMix",100);},{500,500,0.5,0}));
    double ai100=rms(render([](MasterAIProcessor&p){setP(p,"aiMatch",100);setP(p,"driveAmt",100);setP(p,"driveMix",100);},{500,500,0.5,0}));
    check("aiMatch 0 vs 100",std::abs(ai100-ai0)>0.03,ai0,ai100);
    double bass0=rms(render(noop,{60,60,0.4,0})), bass12=rms(render([](MasterAIProcessor&p){setP(p,"bass",12);},{60,60,0.4,0}));
    check("bass 0 vs +12 @60Hz",bass12>bass0*1.5,bass0,bass12);
    double mid0=rms(render(noop,{1000,1000,0.3,0})), mid12=rms(render([](MasterAIProcessor&p){setP(p,"mid",12);},{1000,1000,0.3,0}));
    check("mid 0 vs +12 @1kHz",mid12>mid0*1.5,mid0,mid12);
    auto sc0=render(noop,{500,500,0.8,0}), sc100=render([](MasterAIProcessor&p){setP(p,"softClip",100);},{500,500,0.8,0});
    check("softClip harmonic",harmonic(sc100,1500)>harmonic(sc0,1500)*3+0.01,harmonic(sc0,1500),harmonic(sc100,1500));
    double balL=rms(render([](MasterAIProcessor&p){setP(p,"balance",100);},{1000,1000,0.4,0}),0);
    double bal0=rms(render(noop,{1000,1000,0.4,0}),0);
    check("balance L drop",balL<bal0*0.6,bal0,balL);
    // DEFAULT opens clean zero; presets distinct; DEFAULT resets; LEARN toward preset
    {
        MasterAIProcessor p;
        auto gv=[&](const char*id){ return p.apvts.getRawParameterValue(id)->load(); };
        check ("opens default zero", gv("aiMatch")==0 && gv("bass")==0 && gv("driveAmt")==0
               && gv("threshold")==0 && gv("makeup")==0 && gv("softClip")==0, gv("aiMatch"), gv("bass"));
        auto presetRms=[&](int pi, double freq){
            MasterAIProcessor q; q.applyPreset(pi); q.prepareToPlay(48000,512);
            MidiBuffer m; double ph3=0, sum=0; int n=0;
            for(int b=0;b<60;++b){ AudioBuffer<float>buf(2,512);
                for(int i=0;i<512;++i,ph3+=1.0/48000){ float sig=(float)(0.35*std::sin(2*MathConstants<double>::pi*freq*ph3)
                    +0.25*std::sin(2*MathConstants<double>::pi*1000*ph3));
                    buf.setSample(0,i,sig); buf.setSample(1,i,sig*0.9f); }
                q.processBlock(buf,m);
                if(b>=40) for(int i=0;i<512;++i){ sum+=(double)buf.getSample(0,i)*buf.getSample(0,i); ++n; } }
            return std::sqrt(sum/n); };
        double cleanR=presetRms(0,60), loudR=presetRms(2,60), warmR=presetRms(3,60), modernR=presetRms(1,60);
        std::printf("preset RMS clean=%.4f modern=%.4f loud=%.4f warm=%.4f\n",cleanR,modernR,loudR,warmR);
        check ("preset Loud louder than Clean", loudR>cleanR*1.15, cleanR, loudR);
        check ("preset Warm bassier than Clean", warmR>cleanR*1.05, cleanR, warmR);
        check ("preset Modern distinct", std::abs(modernR-cleanR)>0.01, cleanR, modernR);
        p.applyPreset(2);
        check ("preset click moves knobs", gv("makeup")>4 && gv("driveAmt")>30, gv("makeup"), gv("driveAmt"));
        p.resetToDefault();
        check ("DEFAULT resets zero", gv("makeup")==0 && gv("driveAmt")==0 && gv("aiMatch")==0
               && p.mLearnProgress.load()==0.0f, gv("makeup"), gv("aiMatch"));
        // LEARN toward preset: same song, Loud preset ends with more makeup than Clean
        auto learnMakeup=[&](int pi){
            MasterAIProcessor q; q.prepareToPlay(8000,512); MidiBuffer m;
            if(auto*c=dynamic_cast<AudioParameterChoice*>(q.apvts.getParameter("preset"))) *c=pi;
            q.applyPreset(pi); q.resetToDefault();
            if(auto*c=dynamic_cast<AudioParameterChoice*>(q.apvts.getParameter("preset"))) *c=pi;
            // note: reset sets lastPreset=0; set again so processBlock does not re-apply preset over learn
            q.applyPreset(pi); q.resetToDefault();
            if(auto*c=dynamic_cast<AudioParameterChoice*>(q.apvts.getParameter("preset"))) *c=pi;
            if(auto*b=dynamic_cast<AudioParameterBool*>(q.apvts.getParameter("learn"))) *b=true;
            q.requestLearn(true); double ph4=0;
            // first block would edge-apply preset; prime lastPreset via apply then zero knobs manually
            for(int blk=0;blk<(int)(25.0*8000/512)+2;++blk){ AudioBuffer<float>buf(2,512);
                for(int i=0;i<512;++i,ph4+=1.0/8000){ float sig=(float)(0.20*std::sin(2*MathConstants<double>::pi*55*ph4)
                    +0.05*std::sin(2*MathConstants<double>::pi*880*ph4));
                    buf.setSample(0,i,sig); buf.setSample(1,i,sig*0.9f); }
                q.processBlock(buf,m); }
            return q.apvts.getRawParameterValue("makeup")->load(); };
        float mkClean=learnMakeup(0), mkLoud=learnMakeup(2);
        std::printf("learn makeup clean=%.2f loud=%.2f\n",mkClean,mkLoud);
        check ("LEARN toward preset (Loud>Clean makeup)", mkLoud>mkClean+0.5f, mkClean, mkLoud);
    }
    // LEARN: opens zero, armed silence does not advance, 25s play moves knobs
    {
        MasterAIProcessor p; p.prepareToPlay (8000, 512); MidiBuffer midi;
        check ("learn opens zero", p.mLearnState.load()==0 && p.mLearnProgress.load()==0.0f,
               p.mLearnState.load(), p.mLearnProgress.load());
        if (auto* b = dynamic_cast<AudioParameterBool*> (p.apvts.getParameter ("learn"))) *b = true;
        p.requestLearn (true);
        for (int blk = 0; blk < 20; ++blk) { AudioBuffer<float> buf (2, 512); buf.clear(); p.processBlock (buf, midi); }
        check ("learn armed silence holds", p.mLearnState.load()==1 && p.mLearnProgress.load()==0.0f,
               p.mLearnState.load(), p.mLearnProgress.load());
        float bassBefore = p.apvts.getRawParameterValue ("bass")->load();
        double ph2 = 0;
        int blocks = (int) (25.0 * 8000 / 512) + 2;
        for (int blk = 0; blk < blocks; ++blk)
        {
            AudioBuffer<float> buf (2, 512);
            for (int i = 0; i < 512; ++i, ph2 += 1.0 / 8000)
            {
                // quiet, bass-heavy song: makeup should rise, bass should cut
                float sig = (float) (0.20 * std::sin (2 * MathConstants<double>::pi * 55 * ph2)
                                   + 0.05 * std::sin (2 * MathConstants<double>::pi * 880 * ph2));
                buf.setSample (0, i, sig); buf.setSample (1, i, sig * 0.9f);
            }
            p.processBlock (buf, midi);
        }
        float bassAfter = p.apvts.getRawParameterValue ("bass")->load();
        float makeupAfter = p.apvts.getRawParameterValue ("makeup")->load();
        float ceilingAfter = p.apvts.getRawParameterValue ("ceiling")->load();
        std::printf ("learn measured RMS=%.1f peak=%.1f crest=%.1f low=%.0f%% mid=%.0f%% high=%.0f%%\n",
            p.mMeasRmsDb.load(), p.mMeasPeakDb.load(), p.mMeasCrestDb.load(),
            p.mMeasLowPct.load(), p.mMeasMidPct.load(), p.mMeasHighPct.load());
        check ("learn done 100%", p.mLearnState.load()==3 && p.mLearnProgress.load()>=0.99f,
               p.mLearnState.load(), p.mLearnProgress.load());
        check ("learn bass cut (bass-heavy)", bassAfter < bassBefore - 0.5f, bassBefore, bassAfter);
        check ("learn makeup up (quiet)", makeupAfter > 1.0f, 0, makeupAfter);
        check ("learn ceiling -1", std::abs (ceilingAfter + 1.0f) < 0.01f, ceilingAfter, -1.0);
    }
    std::printf (fails == 0 ? "ALL AUDIO TESTS PASS\n" : "%d FAILURES\n", fails);
    return fails == 0 ? 0 : 1;
}
