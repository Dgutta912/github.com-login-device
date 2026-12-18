// GUTTA SLICER v1.0.1 harness: start-zero/A/red, capture/waveform,
// exact-word freeze, CHOP/DOUBLE (x2 cap16 knob untouched)/REVERSE
// (backwards measurable, A dry exact, state saved, LEARN untouched),
// AUTO reverse, SOLO, gain-stage -12, 20 presets distinct (10 vocal
// + 10 beat, mash zero/A/red, LEARN sets), Producer suggestions ADD,
// auto reverb + watery/rising measurable, LEARN 25s, numbered
// what+why, resize 672x420..1050x656 + text-size, v7 editor render,
// NaN/soak/restore. Bench only - his LUNA/eye/ear gates it.
#include "Source/PluginProcessor.h"
#include "Source/PluginEditor.h"
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>
static int pass=0, fail=0;
static void check (bool ok, const char* name, double v=0)
{ std::printf ("%s %s %.4f\n", ok?"PASS":"FAIL", name, v); ok?++pass:++fail; }
static void setP (GuttaSlicerProcessor& p, const char* id, float v)
{ auto* par=p.apvts.getParameter(id); par->setValueNotifyingHost(par->convertTo0to1(v)); }
static float getP (GuttaSlicerProcessor& p, const char* id)
{ return p.apvts.getRawParameterValue(id)->load(); }
static std::vector<float> vocal (double sr, double secs, float amp=0.9f)
{ int n=(int)(sr*secs); std::vector<float> x((size_t)n,0);
  for(int i=0;i<n;++i){ double t=i/sr; double ph=std::fmod(t,0.5);
    x[(size_t)i]= ph<0.3 ? amp*(float)(std::sin(2*3.14159*220*t)*(0.7+0.3*std::sin(2*3.14159*5*t))) : 0.0f; }
  return x; }
struct R { double rms=0, peak=0; bool finite=true; double maxStep=0;
           std::vector<float> out; };
static R render (GuttaSlicerProcessor& p, const std::vector<float>& in, double sr=44100, int block=512)
{ R r; double sum=0; float prev=0; r.out.reserve(in.size());
  for(size_t pos=0;pos<in.size();pos+=(size_t)block){ int n=(int)std::min((size_t)block,in.size()-pos);
    juce::AudioBuffer<float> buf(2,n); juce::MidiBuffer midi;
    for(int c=0;c<2;++c) for(int i=0;i<n;++i) buf.setSample(c,i,in[pos+(size_t)i]);
    p.processBlock(buf,midi);
    for(int i=0;i<n;++i){ float v=buf.getSample(0,i); if(!std::isfinite(v))r.finite=false;
      r.peak=std::max(r.peak,(double)std::abs(v)); r.maxStep=std::max(r.maxStep,(double)std::abs(v-prev)); prev=v;
      sum+=(double)v*v; r.out.push_back(v); } }
  r.rms=std::sqrt(sum/std::max<size_t>(1,in.size())); return r; }
static double windowRms (const std::vector<float>& x, double sr, double t0, double t1)
{ double s=0; int a=(int)(t0*sr), b=std::min((int)x.size(),(int)(t1*sr));
  for(int i=a;i<b;++i) s+=(double)x[(size_t)i]*x[(size_t)i];
  return std::sqrt(s/std::max(1,b-a)); }
static void pump (int ms=300)
{ auto end=juce::Time::getMillisecondCounter()+(juce::uint32)ms;
  while(juce::Time::getMillisecondCounter()<end) juce::MessageManager::getInstance()->runDispatchLoopUntil(20); }

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const double sr = 44100;
    auto silence = std::vector<float>((size_t)(sr*3), 0.0f);
    auto vox = vocal(sr,4);

    // ---- start zero / A / LEARN red ----
    GuttaSlicerProcessor p; p.prepareToPlay(sr,512);
    check(getP(p,"rate")==0 && getP(p,"repeats")==1 && getP(p,"mix")==0
          && getP(p,"length")==25 && getP(p,"decay")==0 && getP(p,"output")==0
          && getP(p,"reverb")==0 && getP(p,"watery")==0,
          "start zero knobs");
    check(getP(p,"ab")==0 && !p.reverseOn() && !p.soloChopOn()
          && p.learnState.load()==0, "start A dry, reverse/solo off, LEARN idle red");
    check(p.currentMode()==0 && p.snapOn(), "start FREESTYLE manual, BEAT SNAP on");
    p.setSnap(false); // legacy exact-word tests below run free-drag

    // A dry exact
    auto rA=render(p,vox);
    double inRms=0; for(auto v:vox)inRms+=(double)v*v; inRms=std::sqrt(inRms/vox.size());
    check(std::abs(rA.rms-inRms)<0.005 && rA.finite, "A dry exact", rA.rms-inRms);
    float maxBin=0; for(int i=0;i<GuttaSlicerProcessor::numBins;++i) maxBin=std::max(maxBin,p.peakBin(i));
    check(maxBin>0.05f, "waveform bins alive", maxBin);
    check(p.stageDb.load()<-3.0f, "gain stage pulls hot input toward -12", p.stageDb.load());

    // freeze exact word + CHOP
    p.freezeAndSelect(0.90f, 250.0f);
    check(p.isFrozen() && std::abs(getP(p,"length")-250)<1, "freeze+select exact word", getP(p,"length"));
    setP(p,"rate",2); setP(p,"repeats",4); setP(p,"mix",100); setP(p,"decay",0);
    p.triggerChop(); check(p.chopActive() && p.lastRepeatCount()==4, "CHOP triggers x4");
    auto rChop=render(p,silence);
    check(rChop.rms>0.01 && rChop.finite, "chop repeats audible over silence", rChop.rms);
    check(rChop.peak<=1.0, "ceiling held", rChop.peak);
    check(!p.chopActive(), "chop ends after repeats");
    check(rChop.maxStep<0.6, "anti-click no huge step", rChop.maxStep);

    auto energy=[&](int reps,int rate,float mix,float decay){
        setP(p,"repeats",(float)reps); setP(p,"rate",(float)rate); setP(p,"mix",mix); setP(p,"decay",decay);
        p.triggerChop(); return render(p,silence).rms; };
    double e2=energy(2,2,100,0), e8=energy(8,2,100,0);
    check(e8>e2*1.3, "REPEATS distinct (8 > 2 energy)", e8-e2);
    check(std::abs(energy(4,4,100,0)-energy(4,0,100,0))>0.005, "RATE distinct 1/32 vs 1/2");
    p.unfreeze(); check(energy(4,2,100,0)>energy(4,2,0,0)+0.01, "MIX distinct unlocked");
    render(p,vox); p.freezeAndSelect(0.90f,250.0f);
    check(energy(8,2,100,0)>energy(8,2,100,100)*1.15, "DECAY distinct");
    // word sizing: locked word never recut by LENGTH; reselect sizes it
    setP(p,"length",100); pump(400);
    check(std::abs(p.lockedWordLengthMs()-250)<1,"LENGTH knob does not recut locked word",p.lockedWordLengthMs());
    render(p,vox); p.freezeAndSelect(0.90f,100.0f);
    setP(p,"repeats",4); setP(p,"rate",2); setP(p,"mix",100); setP(p,"decay",0);
    p.triggerChop(); double eShort=render(p,silence).rms;
    render(p,vox); p.freezeAndSelect(0.85f,600.0f);
    p.triggerChop(); double eLong=render(p,silence).rms;
    check(std::abs(eLong-eShort)>0.003, "LENGTH word size distinct", eLong-eShort);
    render(p,vox); p.freezeAndSelect(0.90f,250.0f);
    // SOLO
    p.setSoloChop(true); setP(p,"mix",0); p.triggerChop();
    check(render(p,silence).rms>0.01, "SOLO CHOP full mix at MIX 0"); p.setSoloChop(false);
    setP(p,"mix",100);

    // ---- DOUBLE CHOP: x2, cap 16, REPEATS knob untouched ----
    setP(p,"repeats",3); setP(p,"rate",2); setP(p,"decay",0);
    p.triggerChop(); double eSingle=render(p,silence).rms; int singleCount=p.lastRepeatCount();
    p.triggerDoubleChop(); double eDouble=render(p,silence).rms;
    check(singleCount==3 && p.lastRepeatCount()==6, "DOUBLE CHOP repeat count x2", p.lastRepeatCount());
    check(eDouble>eSingle*1.25, "DOUBLE CHOP more energy than single", eDouble-eSingle);
    check(getP(p,"repeats")==3, "DOUBLE CHOP leaves REPEATS knob untouched", getP(p,"repeats"));
    setP(p,"repeats",12); p.triggerDoubleChop();
    check(p.lastRepeatCount()==16, "DOUBLE CHOP capped at 16", p.lastRepeatCount());
    render(p,silence); check(getP(p,"repeats")==12, "cap leaves knob at 12");

    // ---- REVERSE: frozen word backwards, measurable ----
    // Capture: loud burst only in first 60ms of the selected word.
    GuttaSlicerProcessor pr; pr.prepareToPlay(sr,512); pr.bpm.store(120.0f); pr.setSnap(false);
    std::vector<float> burst((size_t)(sr*2),0.0f);
    for(int i=0;i<(int)(sr*0.06);++i){ double env=std::min(1.0,std::min(i/(0.005*sr),((0.06*sr)-i)/(0.01*sr)));
      burst[(size_t)i]=0.8f*(float)env*(float)std::sin(2*3.14159*330*i/sr); }
    render(pr,burst); // burst sits at start of capture ring history
    // ring is 16s; burst start frac = (16-2)/16 = 0.875
    pr.freezeAndSelect(0.875f, 250.0f);
    setP(pr,"rate",2); setP(pr,"repeats",1); setP(pr,"mix",100); setP(pr,"decay",0);
    pr.setReverse(false); pr.triggerChop();
    auto fwd=render(pr,std::vector<float>((size_t)(sr*0.6),0.0f));
    double fEarly=windowRms(fwd.out,sr,0.0,0.08), fLate=windowRms(fwd.out,sr,0.17,0.25);
    pr.setReverse(true); check(pr.reverseOn(), "REVERSE toggles on");
    pr.triggerChop(); check(pr.lastChopReversed(), "chop reports reversed");
    auto rev=render(pr,std::vector<float>((size_t)(sr*0.6),0.0f));
    double rEarly=windowRms(rev.out,sr,0.0,0.08), rLate=windowRms(rev.out,sr,0.17,0.25);
    std::printf("INFO fwd early %.4f late %.4f | rev early %.4f late %.4f\n",fEarly,fLate,rEarly,rLate);
    check(fEarly>fLate*2.0, "forward word energy early", fEarly-fLate);
    check(rLate>rEarly*2.0, "REVERSE word energy late (backwards)", rLate-rEarly);
    check(rev.finite && rev.maxStep<0.6, "REVERSE anti-click finite", rev.maxStep);
    // REVERSE + DOUBLE + SOLO together
    setP(pr,"repeats",2); pr.setSoloChop(true); setP(pr,"mix",0);
    pr.triggerDoubleChop();
    auto rd=render(pr,std::vector<float>((size_t)(sr*1.2),0.0f));
    check(p.lastRepeatCount()>=0 && pr.lastRepeatCount()==4 && pr.lastChopReversed()
          && rd.rms>0.005 && rd.finite, "REVERSE+DOUBLE+SOLO together", rd.rms);
    pr.setSoloChop(false);
    // A dry exact with REVERSE on (never reversed)
    setP(pr,"ab",0); render(pr,std::vector<float>((size_t)(sr*0.5),0.0f)); // fade settles
    auto rRevA=render(pr,vox);
    check(std::abs(rRevA.rms-inRms)<0.005, "A dry exact with REVERSE on", rRevA.rms-inRms);
    // AUTO chop respects reverse
    setP(pr,"ab",1); setP(pr,"auto",1); setP(pr,"mix",100); setP(pr,"repeats",2);
    auto rAuto=render(pr,std::vector<float>((size_t)(sr*2.6),0.0f)); // 1 bar @120 = 2s
    check(pr.lastChopReversed() && rAuto.rms>0.002, "AUTO chop reversed", rAuto.rms);
    setP(pr,"auto",0);

    // ---- reverb trick + watery/rising measurable ----
    GuttaSlicerProcessor pv; pv.prepareToPlay(sr,512); pv.setSnap(false);
    render(pv,vox); pv.freezeAndSelect(0.90f,250.0f);
    setP(pv,"rate",2); setP(pv,"repeats",4); setP(pv,"mix",100); setP(pv,"decay",0);
    setP(pv,"reverb",0); setP(pv,"watery",0);
    pv.triggerChop(); auto dryChop=render(pv,silence);
    double tailDry=windowRms(dryChop.out,sr,1.45,2.4);
    auto trick=pv.applyAutoReverbTrick();
    check(getP(pv,"reverb")>=15 && trick.isNotEmpty(), "auto REVERB trick sets amount", getP(pv,"reverb"));
    pv.triggerChop(); auto revChop=render(pv,silence);
    double tailRev=windowRms(revChop.out,sr,1.45,2.4);
    check(tailRev>tailDry+0.001 && revChop.finite, "REVERB tail rings after chop", tailRev-tailDry);
    setP(pv,"reverb",0);
    auto wstate=pv.applyWateryTrick();
    check(getP(pv,"watery")==65 && wstate.contains("ON"), "WATERY trick on", getP(pv,"watery"));
    pv.triggerChop(); auto watChop=render(pv,silence);
    double diff=0; for(size_t i=0;i<watChop.out.size();++i){ double d=watChop.out[i]-dryChop.out[i]; diff+=d*d; }
    diff=std::sqrt(diff/watChop.out.size());
    check(diff>0.005 && watChop.finite, "WATERY/rising measurably differs", diff);
    pv.applyWateryTrick(); check(getP(pv,"watery")==0, "WATERY trick toggles off");

    // ---- Producer suggestions + ADD ----
    GuttaSlicerProcessor ps; ps.prepareToPlay(sr,512); ps.setSnap(false);
    check(ps.applySuggestion(0).isEmpty() && ps.smartEarActionCount()==0,
          "Smart Ear ADD honest no-word, no fake proof");
    render(ps,vox); ps.freezeAndSelect(0.90f,250.0f);
    setP(ps,"rate",2); setP(ps,"repeats",4); setP(ps,"mix",0);
    auto sug=ps.suggestions();
    check(sug.size()==3, "Producer gives 3 suggestions", (double)sug.size());
    bool sugWhy=true; for(auto& s:sug) sugWhy &= s.title.isNotEmpty() && s.why.isNotEmpty();
    check(sugWhy, "every suggestion has title + why");
    auto added=ps.applySuggestion(0);
    check(added.isNotEmpty() && ps.reverseOn() && ps.chopActive()
          && ps.producerLine().contains("SMART EAR ADDED")
          && ps.producerLine().contains("Why:"),
          "ADD 1 REVERSE audible proof + why");
    check(render(ps,silence).rms>0.005,"ADD 1 proof audible over silence");
    ps.applySuggestion(1);
    check(getP(ps,"reverb")>=15 && ps.chopActive(), "ADD 2 reverb audible proof", getP(ps,"reverb"));
    render(ps,silence);
    ps.applySuggestion(2);
    check(getP(ps,"watery")==65 && ps.chopActive(), "ADD 3 watery audible proof", getP(ps,"watery"));
    check(ps.smartEarActionCount()==3 && ps.smartEarStatus().contains("ADDED"),
          "Smart Ear status shows added proof",ps.smartEarActionCount());

    // ---- 20 presets: 10 vocal + 10 beat, mash zero/A/red, LEARN distinct ----
    int vocalCount=0, beatCount=0;
    for(int i=0;i<GuttaSlicerProcessor::numPresets;++i)
        (std::string(GuttaSlicerProcessor::presetCategory(i))=="VOCAL"?vocalCount:beatCount)++;
    check(vocalCount==10 && beatCount==10, "20 presets = 10 vocal + 10 beat", vocalCount+beatCount);
    GuttaSlicerProcessor pp; pp.prepareToPlay(sr,512);
    setP(pp,"mix",80); setP(pp,"ab",1); pp.applyPreset(5);
    check(getP(pp,"mix")==0 && getP(pp,"rate")==0 && getP(pp,"ab")==0
          && pp.learnState.load()==0, "preset mash waits zero/A/red");
    check(pp.producerLine().contains("Why:"), "preset Producer why shown");
    std::set<std::string> tuples;
    for(int i=0;i<GuttaSlicerProcessor::numPresets;++i){
        pp.applyPreset(i); pp.completeLearnForTest(2.0);
        char buf[128]; std::snprintf(buf,sizeof buf,"%.0f/%.0f/%.0f/%.0f/%.0f/%.0f/%.0f",
            getP(pp,"rate"),getP(pp,"repeats"),getP(pp,"mix"),getP(pp,"length"),
            getP(pp,"decay"),getP(pp,"reverb"),getP(pp,"watery"));
        tuples.insert(buf);
    }
    check((int)tuples.size()==20, "20 presets LEARN to 20 distinct settings", (double)tuples.size());

    // ---- LEARN 25s turtle + untouched controls ----
    p.resetAllForTest(); setP(p,"reverse",1); setP(p,"output",2.0f); setP(p,"textsize",120);
    p.applyPreset(0); // reverse/output/textsize survive preset mash
    check(p.reverseOn() && getP(p,"output")==2.0f && getP(p,"textsize")==120,
          "preset mash leaves REVERSE/OUTPUT/TEXT SIZE");
    p.startLearn(); render(p,vocal(sr,12)); pump();
    check(p.learnState.load()==1, "still learning at 12s");
    render(p,vocal(sr,14)); pump(600);
    check(p.learnState.load()==2, "learned after 25s+", p.learnState.load());
    check(getP(p,"ab")==1 && getP(p,"mix")>40, "LEARN sets B + mix sweet spot", getP(p,"mix"));
    check(p.reverseOn() && getP(p,"output")==2.0f && getP(p,"textsize")==120,
          "LEARN leaves REVERSE/OUTPUT/TEXT SIZE untouched");
    setP(p,"reverse",0); setP(p,"output",0); setP(p,"textsize",100);

    // numbered what+why 1-8
    auto why=p.whySteps();
    bool whyOk = why.size()==10;
    for(int i=0;i<why.size();++i)
        whyOk &= why[i].startsWith(juce::String(i+1)+".") && why[i].contains("Why:");
    check(whyOk, "numbered what+why 1-10", why.size());
    check(why[5].contains("REVERSE") && why[5].contains("backwards"),
          "why step 6 teaches REVERSE");
    check(why[8].contains("SNAP") && why[8].contains("UNDO")
          && why[9].contains("MODE"), "why steps 9-10 teach snap/undo/mode");

    // ---- UNDO last chop: prior chop/settings exactly ----
    { GuttaSlicerProcessor pu; pu.prepareToPlay(sr,512); pu.setSnap(false);
      render(pu,vox); pu.freezeAndSelect(0.90f,250.0f);
      setP(pu,"rate",2); setP(pu,"repeats",3); setP(pu,"mix",80); setP(pu,"decay",10);
      pu.setReverse(false); pu.triggerChop(); render(pu,silence);
      pu.freezeAndSelect(0.85f,400.0f);
      setP(pu,"rate",3); setP(pu,"repeats",6); setP(pu,"mix",40); setP(pu,"decay",30);
      pu.setReverse(true); pu.triggerChop(); render(pu,silence);
      check(pu.chopHistorySize()==2, "chop history holds prior chop");
      check(pu.undoLastChop(), "UNDO runs");
      check(getP(pu,"rate")==2 && getP(pu,"repeats")==3 && getP(pu,"mix")==80
            && getP(pu,"decay")==10 && getP(pu,"length")==250 && !pu.reverseOn()
            && std::abs(getP(pu,"start")-0.90f)<0.001 && pu.lastRepeatCount()==3,
            "UNDO restores prior chop/settings exactly");
      pu.triggerChop(); check(render(pu,silence).rms>0.005, "restored chop plays again");
      GuttaSlicerProcessor pu1; pu1.prepareToPlay(sr,512); render(pu1,vox);
      setP(pu1,"mix",70); pu1.triggerChop();
      check(pu1.undoLastChop() && getP(pu1,"mix")==0 && getP(pu1,"ab")==0,
            "UNDO single chop back to zero/A");
      check(!pu1.undoLastChop(), "UNDO with no chop is honest no-op"); }

    // ---- BEAT GRID SNAP: selection lands on exact divisions ----
    { GuttaSlicerProcessor pg; pg.prepareToPlay(sr,512); pg.bpm.store(120.0f);
      render(pg,vox); setP(pg,"rate",2); // 1/8 at 120bpm = 250ms grid
      check(std::abs(pg.gridMs()-250.0)<0.01, "grid = RATE division at tempo", pg.gridMs());
      pg.setSnap(true);
      pg.freezeAndSelect(1090.0f/16000.0f, 290.0f); // off-grid drag
      double startMs=getP(pg,"start")*16000.0;
      check(std::abs(startMs-1000.0)<1.0, "snap start lands on beat grid", startMs);
      check(std::abs(getP(pg,"length")-250.0)<1.0, "snap length lands on beat grid", getP(pg,"length"));
      check(std::fmod(startMs,250.0)<1.0 && std::fmod((double)getP(pg,"length"),250.0)<1.0,
            "snapped values exact grid multiples");
      pg.setSnap(false); pg.freezeAndSelect(1090.0f/16000.0f, 290.0f);
      check(std::abs(getP(pg,"start")*16000.0-1090.0)<2.0, "snap off = free exact drag"); }

    // ---- Smart Ear modes: freestyle / whole song / specific words ----
    { GuttaSlicerProcessor pm; pm.prepareToPlay(sr,512); pm.setSnap(false);
      check(pm.currentMode()==0, "mode starts FREESTYLE zero-safe");
      auto sFree=pm.suggestions();
      check(sFree[0].why.contains("Freestyle") && pm.smartEarStatus().contains("FREESTYLE"), "freestyle status obvious");
      pm.applyPreset(12); check(pm.currentPreset()==12 && getP(pm,"mix")==0,
            "freestyle best presets up top (20) still mash zero/A/red");
      pm.setMode(1);
      check(pm.producerLine().contains("SMART EAR SONG") && pm.producerLine().contains("Why:"),
            "Producer explains SONG mode why");
      render(pm,vocal(sr,9));
      check(pm.songHeardSeconds()>5.0, "Smart Ear listened to song run-through", pm.songHeardSeconds());
      auto sSong=pm.suggestions();
      check(sSong[0].why.contains("Smart Ear heard") && pm.smartEarStatus().contains("heard"), "song suggestions/status from what it heard");
      pm.setMode(2);
      check(pm.producerLine().contains("SMART EAR WORDS"), "Producer explains WORDS mode why");
      render(pm,vox); pm.freezeAndSelect(0.90f,250.0f);
      auto sWords=pm.suggestions();
      check(sWords[0].why.contains("locked word 250ms") && pm.smartEarStatus().contains("locked word 250ms"), "words suggestions/status read exact locked word");
      std::set<std::string> modeTitles;
      for(auto& s:sFree) modeTitles.insert(s.title.toStdString());
      int songNew=0, wordNew=0;
      for(auto& s:sSong) if(!modeTitles.count(s.title.toStdString())) ++songNew;
      for(auto& s:sWords) if(!modeTitles.count(s.title.toStdString())) ++wordNew;
      check(songNew>0 && wordNew>0, "each mode suggestions distinct", songNew+wordNew);
      auto addedW=pm.applySuggestion(0);
      check(addedW.isNotEmpty() && pm.chopActive() && render(pm,silence).rms>0.005,
            "ADD audible proof in WORDS mode");
      pm.setMode(0); check(pm.currentMode()==0, "back to FREESTYLE manual"); }

    // ---- editor: size, resize, text-size, render vs v7 ----
    { std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
      check(ed->getWidth()==840 && ed->getHeight()==525, "editor default 840x525");
      auto* sed = dynamic_cast<GuttaSlicerEditor*>(ed.get());
      bool inside=true;
      for(auto wh:{std::pair<int,int>{672,420},{840,525},{1050,656}}){
          ed->setSize(wh.first,wh.second);
          for(auto* ch:ed->getChildren())
              inside &= ed->getLocalBounds().contains(ch->getBounds()); }
      check(inside, "slide-resize controls inside 672x420..1050x656");
      ed->setSize(1050,656);
      check(ed->getWidth()<=1050 && ed->getHeight()<=656, "blueprint max 1050x656 held");
      ed->setSize(840,525);
      float ts100 = sed ? sed->textScaleForTest() : 0;
      setP(p,"textsize",140); ed->resized();
      float ts140 = sed ? sed->textScaleForTest() : 0;
      check(ts140>ts100*1.3f, "TEXT SIZE scales words up", ts140-ts100);
      setP(p,"textsize",100); ed->resized();
      if (sed) { sed->setProducerOpen(true); pump(150);
                 check(sed->producerOpen(), "Producer OPEN drawer opens");
                 sed->setProducerOpen(false); }
      // render proof: frozen word selected so red block + white word show
      render(p,vox); p.freezeAndSelect(0.88f,250.0f);
      p.applyPreset(0); p.completeLearnForTest(2.0); pump(200);
      juce::Image img=ed->createComponentSnapshot(ed->getLocalBounds());
      juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile("editor-render-v101.png"));
      f.deleteFile(); { juce::FileOutputStream os(f); juce::PNGImageFormat png; png.writeImageToStream(img,os); }
      check(f.existsAsFile() && f.getSize()>8000, "v7 editor render written", (double)f.getSize());
      // no blue/cyan/magenta face: sample corners + header are gray/black/red family
      auto px = img.getPixelAt(6,6);
      check(px.getBlue() < 90 && px.getRed() < 90, "face corner gray/black, no blue",
            px.getBlue()); }

    // ---- state restore incl reverse/solo/reverb/watery/textsize/preset ----
    setP(p,"reverse",1); setP(p,"solo",1); setP(p,"reverb",33); setP(p,"watery",44);
    setP(p,"textsize",115); setP(p,"preset",13); setP(p,"mix",57); setP(p,"snap",1); setP(p,"mode",2);
    juce::MemoryBlock mb; p.getStateInformation(mb);
    GuttaSlicerProcessor p2; p2.prepareToPlay(sr,512); p2.setStateInformation(mb.getData(),(int)mb.getSize());
    check(p2.reverseOn() && p2.soloChopOn() && getP(p2,"reverb")==33 && getP(p2,"watery")==44
          && getP(p2,"textsize")==115 && p2.currentPreset()==13 && getP(p2,"mix")==57
          && p2.snapOn() && p2.currentMode()==2,
          "state restore reverse/solo/reverb/watery/text/preset/snap/mode");
    auto bad=vox; bad[100]=std::nanf(""); bad[200]=1e30f;
    check(render(p,bad).finite, "NaN/huge input finite out");
    bool soak=true; for(int i=0;i<10;++i){ p.triggerDoubleChop(); soak &= render(p,vox).finite; }
    check(soak, "10x double-chop soak finite");

    // ---- ZERO law: A/red/all-zero, stays, fresh LEARN after ----
    { GuttaSlicerProcessor pz; pz.prepareToPlay(sr,512); pz.setSnap(false);
      render(pz,vox); pz.freezeAndSelect(0.90f,250.0f);
      pz.applyPreset(8); pz.completeLearnForTest(2.0);
      setP(pz,"output",3.0f); pz.setReverse(true); pz.triggerChop(); render(pz,vox);
      pz.zeroAll(); pump(300);
      check(getP(pz,"rate")==0 && getP(pz,"repeats")==1 && getP(pz,"mix")==0
            && getP(pz,"length")==25 && getP(pz,"decay")==0 && getP(pz,"output")==0
            && getP(pz,"reverb")==0 && getP(pz,"watery")==0 && getP(pz,"ab")==0
            && !pz.reverseOn() && !pz.soloChopOn() && !pz.isFrozen()
            && pz.learnState.load()==0 && pz.chopHistorySize()==0,
            "ZERO = A/red/all-zero, learned+selection cleared");
      render(pz,vox); pump(300);
      check(getP(pz,"mix")==0 && getP(pz,"ab")==0 && pz.learnState.load()==0,
            "ZERO stays zero through playback");
      pz.startLearn();
      check(pz.learnState.load()==1 && getP(pz,"ab")==0 && getP(pz,"mix")==0,
            "LEARN after ZERO fresh, no instant B/old numbers");
      render(pz,vocal(sr,26)); pump(600);
      check(pz.learnState.load()==2 && getP(pz,"ab")==1 && getP(pz,"mix")>40,
            "fresh LEARN after ZERO learns full 25s then B", getP(pz,"mix")); }

    // ---- LEARN-lock + double-tap takeover + manual sticks ----
    { GuttaSlicerProcessor pk; pk.prepareToPlay(sr,512);
      setP(pk,"mix",33); pump(300);
      check(getP(pk,"mix")==33, "manual knob before LEARN sticks", getP(pk,"mix"));
      pk.applyPreset(0); pk.completeLearnForTest(2.0);
      float learnedMix=getP(pk,"mix");
      check(pk.knobLocked(GuttaSlicerProcessor::Mix), "learned knob locked");
      setP(pk,"mix",10); pump(400);
      check(std::abs(getP(pk,"mix")-learnedMix)<0.01,
            "locked knob snaps back to learned spot", getP(pk,"mix"));
      pk.takeOverKnob(GuttaSlicerProcessor::Mix);
      check(!pk.knobLocked(GuttaSlicerProcessor::Mix), "double-tap takeover frees knob");
      setP(pk,"mix",10); pump(400); render(pk,vox); pump(200);
      check(getP(pk,"mix")==10, "taken-over knob sticks where user put it", getP(pk,"mix"));
      check(!pk.knobLocked(GuttaSlicerProcessor::Output), "OUTPUT never locked");
      pk.completeLearnForTest(2.0); // repeat LEARN same preset
      check(std::abs(getP(pk,"mix")-learnedMix)<0.01 && pk.knobLocked(GuttaSlicerProcessor::Mix),
            "repeat LEARN same numbers, relocks", getP(pk,"mix")); }

    // ---- A/B loudness match on programme ----
    { GuttaSlicerProcessor pl; pl.prepareToPlay(sr,512); pl.setSnap(false);
      auto prog=vocal(sr,6,0.5f);
      render(pl,prog); pl.freezeAndSelect(0.90f,250.0f);
      setP(pl,"rate",2); setP(pl,"repeats",8); setP(pl,"mix",100); setP(pl,"decay",0);
      setP(pl,"ab",0); auto rDry=render(pl,prog);
      pl.triggerChop(); setP(pl,"auto",1);
      auto rWet=render(pl,prog); setP(pl,"auto",0);
      double dryTail=windowRms(rDry.out,sr,4.0,6.0);
      double wetTail=windowRms(rWet.out,sr,4.0,6.0);
      double dbDiff=20*std::log10(std::max(1e-9,wetTail)/std::max(1e-9,dryTail));
      check(std::abs(dbDiff)<2.5, "A/B loudness matched within 2.5dB tail", dbDiff);
      check(rWet.peak<=1.0 && rWet.finite, "matched B ceiling held", rWet.peak); }

    // ---- genre programmes x10 functions, chain/stacked, rates ----
    auto genre=[&](double bpm,double root,double density){
        int n=(int)(sr*4); std::vector<float> x((size_t)n,0);
        double beat=60.0/bpm;
        for(int i=0;i<n;++i){ double t=i/sr; double ph=std::fmod(t,beat);
          double kick=ph<0.12?std::sin(2*3.14159*55*t)*std::exp(-ph*30):0;
          double hat=std::fmod(t,beat/2)<0.03?0.25*std::sin(2*3.14159*8000*t):0;
          double voxPh=std::fmod(t,beat*2);
          double v=voxPh<beat*density?0.55*std::sin(2*3.14159*root*t)*(0.7+0.3*std::sin(2*3.14159*5*t)):0;
          x[(size_t)i]=(float)(0.55*(0.7*kick+hat+v)); }
        return x; };
    struct Genre{const char* name; double bpm,root,density;};
    for(auto g:{Genre{"RAP",90,196,1.4},Genre{"R&B",72,262,1.7},Genre{"ROCK",128,330,1.2},
                Genre{"EDM",140,440,0.9},Genre{"BALLAD",62,220,1.8}}){
        auto prog=genre(g.bpm,g.root,g.density);
        bool ok=true; double lastRms=0;
        for(int rep=0;rep<10;++rep){
            GuttaSlicerProcessor pg2; pg2.prepareToPlay(sr,512); pg2.bpm.store((float)g.bpm);
            render(pg2,prog); pg2.freezeAndSelect(0.88f,250.0f);
            pg2.applyPreset(rep%20); pg2.completeLearnForTest(2.0);
            if(rep%3==0) pg2.setReverse(true);
            if(rep%2==0) pg2.triggerDoubleChop(); else pg2.triggerChop();
            auto rr=render(pg2,prog); ok&=rr.finite && rr.peak<=1.0 && rr.rms>0.005;
            lastRms=rr.rms;
            pg2.undoLastChop(); pg2.zeroAll();
            ok&=getP(pg2,"mix")==0 && getP(pg2,"ab")==0;
        }
        char nm[96]; std::snprintf(nm,sizeof nm,"genre %s 10x chop/double/reverse/undo/zero",g.name);
        check(ok,nm,lastRms);
    }
    { // stacked: 3 Slicers in chain + insert/remove/bypass-A
      GuttaSlicerProcessor c1,c2,c3;
      for(auto* c:{&c1,&c2,&c3}){ c->prepareToPlay(sr,512); c->setSnap(false); }
      auto prog=genre(90,196,1.4);
      auto chain=[&](const std::vector<float>& in){
          std::vector<float> cur=in;
          for(auto* c:{&c1,&c2,&c3}){
              std::vector<float> nxt; nxt.reserve(cur.size());
              for(size_t pos=0;pos<cur.size();pos+=512){ int nn=(int)std::min<size_t>(512,cur.size()-pos);
                  juce::AudioBuffer<float> buf(2,nn); juce::MidiBuffer midi;
                  for(int ch=0;ch<2;++ch) for(int i=0;i<nn;++i) buf.setSample(ch,i,cur[pos+(size_t)i]);
                  c->processBlock(buf,midi);
                  for(int i=0;i<nn;++i) nxt.push_back(buf.getSample(0,i)); }
              cur=nxt; }
          return cur; };
      chain(prog);
      for(auto* c:{&c1,&c2,&c3}){ c->freezeAndSelect(0.88f,250.0f);
          setP(*c,"mix",60); setP(*c,"repeats",4); c->triggerChop(); }
      auto stacked=chain(prog);
      double sRms=0,sPeak=0; bool sFin=true;
      for(auto v:stacked){ sFin&=std::isfinite(v); sPeak=std::max(sPeak,(double)std::abs(v)); sRms+=(double)v*v; }
      sRms=std::sqrt(sRms/stacked.size());
      check(sFin && sPeak<=1.0 && sRms>0.005,"stacked 3x Slicer chain finite/ceiling/audible",sRms);
      for(auto* c:{&c1,&c2,&c3}) c->zeroAll();
      auto bypassed=chain(prog);
      double bDiff=0; for(size_t i=0;i<prog.size();++i){ double d=bypassed[i]-prog[i]; bDiff+=d*d; }
      check(std::sqrt(bDiff/prog.size())<0.01,"chain ZERO/A bypass returns dry",std::sqrt(bDiff/prog.size())); }
    for(double rate:{22050.0,44100.0,48000.0,96000.0}){
        GuttaSlicerProcessor pr2; pr2.prepareToPlay(rate,64);
        auto prog=vocal(rate,2);
        auto rr=render(pr2,prog,rate,64);
        char nm[64]; std::snprintf(nm,sizeof nm,"sample rate %.0f block64 finite",rate);
        check(rr.finite && rr.rms>0.01,nm,rr.rms);
    }
    { // mono bus
      GuttaSlicerProcessor pm2; pm2.prepareToPlay(sr,512);
      juce::AudioBuffer<float> buf(1,512); juce::MidiBuffer midi;
      for(int i=0;i<512;++i) buf.setSample(0,i,0.5f*std::sin(2*3.14159*220*i/sr));
      pm2.processBlock(buf,midi);
      check(std::isfinite(buf.getSample(0,256)),"mono bus finite",buf.getSample(0,256)); }

    // ---- real programme files passed on argv (optional) ----
    for(int a=1;a<argc;++a){
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(argv[a])));
        if(!rd){ check(false,"real file readable",a); continue; }
        int len=(int)std::min<juce::int64>(rd->lengthInSamples,(juce::int64)(rd->sampleRate*30));
        juce::AudioBuffer<float> fb(2,len); rd->read(&fb,0,len,0,true,true);
        std::vector<float> prog((size_t)len);
        for(int i=0;i<len;++i) prog[(size_t)i]=fb.getSample(0,i);
        GuttaSlicerProcessor pf; pf.prepareToPlay(rd->sampleRate,512); pf.setSnap(false);
        auto head=std::vector<float>(prog.begin(),prog.begin()+std::min<size_t>(prog.size(),(size_t)(rd->sampleRate*4)));
        render(pf,head,rd->sampleRate);
        pf.freezeAndSelect(0.88f,250.0f);
        pf.applyPreset(0); pf.completeLearnForTest(2.0);
        pf.triggerChop();
        auto rr=render(pf,head,rd->sampleRate);
        char nm[128]; std::snprintf(nm,sizeof nm,"real programme %s chop finite/audible",
                                    juce::File(argv[a]).getFileName().toRawUTF8());
        check(rr.finite && rr.peak<=1.0 && rr.rms>0.002,nm,rr.rms);
        pf.zeroAll();
        check(getP(pf,"mix")==0 && getP(pf,"ab")==0,"real programme ZERO after chop");
    }

    // ---- v1.0.1 live faults: word lock, transport stop, Smart Ear ----
    { // Highlight locks one capture while song keeps moving underneath.
      GuttaSlicerProcessor pw; pw.prepareToPlay(sr,512); pw.bpm.store(120); pw.setSnap(false);
      render(pw,vox);
      pw.beginWordSelect(0.90f,250.0f);
      float binBefore=pw.peakBin(470);
      render(pw,vocal(sr,2,0.2f));                 // song moves during drag
      pw.updateWordSelect(0.90f,250.0f);           // same frozen capture
      pw.endWordSelect();
      check(pw.isWordLocked() && std::abs(pw.lockedWordLengthMs()-250)<1
            && std::abs(pw.peakBin(470)-binBefore)<0.0001,
            "highlighted word + waveform lock while song moves",pw.lockedWordLengthMs());
      setP(pw,"rate",4); setP(pw,"repeats",1); setP(pw,"mix",0); setP(pw,"decay",0);
      pw.triggerChop();
      auto exact=render(pw,std::vector<float>((size_t)(sr*1.2),0.5f)); // loud dry under it
      double wordRms=windowRms(exact.out,sr,0.02,0.22);
      double gapRms=windowRms(exact.out,sr,0.35,0.95);
      check(wordRms>0.01 && gapRms<0.001,
            "CHOP just locked word once, no wrap/keep-going/dry song",gapRms);
      pw.completeLearnForTest(2.0);
      check(std::abs(pw.lockedWordLengthMs()-250)<1 && std::abs(getP(pw,"length")-250)<1,
            "LEARN does not move locked word",getP(pw,"length"));
    }
    { // Transport stop kills AUTO/chop/reverb/watery tap-tap.
      GuttaSlicerProcessor pt; pt.prepareToPlay(sr,512); pt.bpm.store(120); pt.setSnap(false);
      pt.setTransportForTest(true);
      render(pt,vox); pt.freezeAndSelect(0.90f,250.0f);
      setP(pt,"rate",2); setP(pt,"repeats",16); setP(pt,"mix",100);
      setP(pt,"reverb",80); setP(pt,"watery",65); setP(pt,"auto",1);
      pt.triggerChop(); render(pt,std::vector<float>((size_t)(sr*0.2),0.0f));
      check(pt.chopActive(),"chop active before transport stop");
      pt.setTransportForTest(false);
      auto stopped=render(pt,std::vector<float>((size_t)(sr*5),0.0f));
      check(!pt.chopActive() && stopped.rms<0.000001 && stopped.peak<0.000001,
            "transport stop silence: no AUTO/chop/tail tap-tap",stopped.rms);
      pt.triggerChop();
      check(!pt.chopActive() && pt.producerLine().contains("TRANSPORT STOPPED"),
            "manual CHOP while stopped honest, no tap");
      pt.setTransportForTest(true);
      auto restarted=render(pt,std::vector<float>((size_t)(sr*2.6),0.0f));
      check(restarted.rms>0.002,"AUTO resumes only after transport play",restarted.rms);
      // ZERO clears tails to exact silence too.
      pt.triggerChop(); render(pt,std::vector<float>((size_t)(sr*0.2),0.0f));
      pt.zeroAll();
      auto zeroed=render(pt,std::vector<float>((size_t)(sr*2),0.0f));
      check(zeroed.rms<0.000001 && !pt.isWordLocked(),"ZERO clears chop/reverb/watery tails",zeroed.rms);
    }
    { // Smart Ear three modes obvious + ADD proof each mode.
      GuttaSlicerProcessor pe2; pe2.prepareToPlay(sr,512); pe2.setSnap(false);
      render(pe2,vox); pe2.freezeAndSelect(0.90f,250.0f);
      setP(pe2,"rate",2); setP(pe2,"repeats",4);
      for(int mode=0;mode<3;++mode){
          pe2.setMode(mode);
          if(mode==1) render(pe2,vocal(sr,4));
          auto st=pe2.smartEarStatus();
          auto sg=pe2.suggestions();
          bool why=true; for(auto& x:sg) why&=x.why.isNotEmpty();
          auto added=pe2.applySuggestion(0);
          double rms=render(pe2,silence).rms;
          char nm[96]; std::snprintf(nm,sizeof nm,"Smart Ear mode %d status/why/ADD audible",mode);
          check(st.contains("SMART EAR") && why && added.isNotEmpty() && rms>0.003
                && pe2.producerLine().contains("Why:"),nm,rms);
      }
      check(pe2.smartEarActionCount()==3,"Smart Ear ADD count proof",pe2.smartEarActionCount());
    }

    // ---- renders min/default/max + open drawer ----
    { GuttaSlicerProcessor pe; pe.prepareToPlay(sr,512);
      render(pe,vox); pe.freezeAndSelect(0.88f,250.0f);
      pe.applyPreset(0); pe.completeLearnForTest(2.0);
      std::unique_ptr<juce::AudioProcessorEditor> ed(pe.createEditor());
      auto* sed=dynamic_cast<GuttaSlicerEditor*>(ed.get());
      pump(200);
      struct Sz{int w,h; const char* name;};
      for(auto sz:{Sz{672,420,"editor-render-min.png"},Sz{840,525,"editor-render-v101.png"},
                   Sz{1050,656,"editor-render-max.png"}}){
          ed->setSize(sz.w,sz.h); pump(120);
          bool inside=true;
          for(auto* ch:ed->getChildren()) inside&=ed->getLocalBounds().contains(ch->getBounds());
          juce::Image img=ed->createComponentSnapshot(ed->getLocalBounds());
          juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile(sz.name));
          f.deleteFile(); { juce::FileOutputStream os(f); juce::PNGImageFormat png; png.writeImageToStream(img,os); }
          char nm[96]; std::snprintf(nm,sizeof nm,"render %dx%d controls inside + written",sz.w,sz.h);
          check(inside && f.existsAsFile() && f.getSize()>8000,nm,(double)f.getSize());
      }
      if(sed){ ed->setSize(840,525); sed->setProducerOpen(true); pump(150);
          juce::Image img=ed->createComponentSnapshot(ed->getLocalBounds());
          juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile("editor-render-open.png"));
          f.deleteFile(); { juce::FileOutputStream os(f); juce::PNGImageFormat png; png.writeImageToStream(img,os); }
          check(f.existsAsFile() && f.getSize()>8000,"render Producer OPEN drawer",(double)f.getSize());
          sed->setProducerOpen(false); } }

    std::printf("RESULT %d PASS %d FAIL\n", pass, fail);
    return fail?1:0;
}
