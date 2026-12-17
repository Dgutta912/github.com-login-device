// GUTTA KITCHEN TIMER v1.0.1 harness: every knob distinct, LEARN
// turtle/repeat, WHY tied to learned numbers, SOLO each job no-pop,
// quiz fade-pending -> pop-back reveal, ranges, A/B/bypass/restore/
// restart/bounce/soak/NaN, chain proxy, 10x genres.
#include "Source/PluginProcessor.h"
#include "Source/PluginEditor.h"
#include <cmath>
#include <cstdio>
#include <vector>
static int pass=0, fail=0;
static void check (bool ok, const char* name, double v=0)
{ std::printf ("%s %s %.4f\n", ok?"PASS":"FAIL", name, v); ok?++pass:++fail; }
static void setP (GuttaKitchenTimerProcessor& p, const char* id, float v)
{ auto* par=p.apvts.getParameter(id); par->setValueNotifyingHost(par->convertTo0to1(v)); }
static float getP (GuttaKitchenTimerProcessor& p, const char* id)
{ return p.apvts.getRawParameterValue(id)->load(); }

// genre-ish programme: 0 rap 1 rnb 2 hook 3 beat 4 bass 5 pop 6 gospel 7 trap 8 soul 9 drill
static std::vector<float> programme (int genre, double sr, double secs, float amp=0.5f)
{
    int n=(int)(sr*secs); std::vector<float> x((size_t)n,0);
    double bpm = 78+genre*7; double beat=60.0/bpm;
    for (int i=0;i<n;++i){ double t=i/sr; double ph=std::fmod(t,beat);
        float kick = ph<0.12? (float)(std::sin(2*3.14159*(55+40*std::exp(-ph*30))*t)*std::exp(-ph*18)):0;
        float hat = std::fmod(t,beat/2)<0.03? (float)(0.12*std::sin(2*3.14159*8000*t)*std::exp(-std::fmod(t,beat/2)*120)):0;
        double wordPh=std::fmod(t, beat*(genre%3+1));
        float vox = wordPh<beat*0.7? (float)(0.35*std::sin(2*3.14159*(180+genre*25+30*std::sin(2*3.14159*5*t))*t)
                     *(0.6+0.4*std::sin(2*3.14159*3*t))):0;
        float bass=(float)(0.25*std::sin(2*3.14159*(45+genre*4)*t));
        x[(size_t)i]=amp*(kick+hat+vox+bass)*1.4f;
    } return x;
}
struct Render { double rms=0, peak=0, tailRms=0, lateRms=0; bool finite=true; double maxStep=0; };
static Render render (GuttaKitchenTimerProcessor& p, const std::vector<float>& in,
                      double sr=44100, int block=512, double tailSecs=0, bool mono=false)
{
    Render r; int total=(int)in.size()+(int)(sr*tailSecs);
    double sum=0,sumTail=0,sumLate=0; long cnt=0,cntTail=0,cntLate=0; float prev=0;
    for (int pos=0; pos<total; pos+=block){
        int n=std::min(block,total-pos);
        juce::AudioBuffer<float> buf(mono?1:2,n); juce::MidiBuffer midi;
        for(int c=0;c<buf.getNumChannels();++c) for(int i=0;i<n;++i)
            buf.setSample(c,i,pos+i<(int)in.size()?in[(size_t)(pos+i)]:0.0f);
        p.processBlock(buf,midi);
        for(int i=0;i<n;++i){ float v=buf.getSample(0,i);
            if(!std::isfinite(v)) r.finite=false;
            r.peak=std::max(r.peak,(double)std::abs(v));
            r.maxStep=std::max(r.maxStep,(double)std::abs(v-prev)); prev=v;
            sum+=(double)v*v; ++cnt;
            if(pos+i>=(int)in.size()){sumTail+=(double)v*v;++cntTail;}
            if(pos+i>=(int)in.size()+(int)(sr*0.8)){sumLate+=(double)v*v;++cntLate;}
        }
    }
    r.rms=std::sqrt(sum/std::max(1L,cnt));
    r.tailRms=cntTail?std::sqrt(sumTail/cntTail):0;
    r.lateRms=cntLate?std::sqrt(sumLate/cntLate):0;
    return r;
}
static void pump (int ms=2200)
{ auto end=juce::Time::getMillisecondCounter()+ (juce::uint32)ms;
  while(juce::Time::getMillisecondCounter()<end)
      juce::MessageManager::getInstance()->runDispatchLoopUntil(20); }
static void fresh (GuttaKitchenTimerProcessor& p, double sr=44100)
{
    p.applyPreset(0); p.resetAllForTest(); p.prepareToPlay(sr,512); p.resetAllForTest();
}
static void learnSong (GuttaKitchenTimerProcessor& p, const std::vector<float>& song)
{
    setP(p,"learn",1); p.startLearn(); render(p,song); pump(2400);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    GuttaKitchenTimerProcessor p;
    p.prepareToPlay(44100,512);
    auto song = programme(0,44100,28);
    auto shortSong = programme(0,44100,4);

    // Fresh insert: zero/A/red, dry exact, no pop
    fresh(p);
    check(getP(p,"space")==0&&getP(p,"time")==0&&getP(p,"echo")==0&&getP(p,"wet")==0&&getP(p,"output")==0,
          "fresh all zero");
    check(getP(p,"ab")==0 && p.learnState.load()==0, "fresh A/red idle");
    check(p.soloMode()==0 && !p.whyReady(), "fresh solo off, WHY waits for LEARN");
    { auto r=render(p,shortSong); double inRms=0; for(auto v:shortSong)inRms+=(double)v*v;
      inRms=std::sqrt(inRms/shortSong.size());
      check(std::abs(r.rms-inRms)<0.002 && r.finite, "insert A dry exact rms", r.rms-inRms); }

    // Editor opens right-sized, render proof
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
        check(ed->getWidth()==840 && ed->getHeight()==525, "editor 840x525 fits 1280x800", ed->getWidth());
        { auto* c=ed->getConstrainer(); check(c&&c->getMinimumWidth()==672&&c->getMinimumHeight()==420&&c->getMaximumWidth()==1050&&c->getMaximumHeight()==656, "SIZE limits 672x420..1050x656", c?c->getMinimumWidth():0);
          bool inside=true; for(auto wh:{std::pair<int,int>{672,420},{840,525},{1050,656}}){ ed->setSize(wh.first,wh.second); for(auto* ch:ed->getChildren()) inside &= ed->getLocalBounds().contains(ch->getBounds()); }
          check(inside, "SIZE all controls inside at min/default/max", inside?1:0); ed->setSize(840,525); }
        juce::Image img(juce::Image::ARGB,840,525,true);
        juce::Graphics g(img); ed->paint(g);
        juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile("editor-render-v101.png"));
        f.deleteFile(); juce::FileOutputStream os(f);
        juce::PNGImageFormat png; png.writeImageToStream(img,os);
        check(f.existsAsFile() && f.getSize()>5000, "editor render written", (double)f.getSize());
    }

    // TIMER LAW: LEARN at least 25s signal, start or middle hard part
    fresh(p); setP(p,"learn",1); p.startLearn();
    render(p,programme(0,44100,12)); pump(100);
    check(p.learnState.load()==1, "still timing at 12s (25s law)");
    render(p,programme(0,44100,8)); pump(100);
    check(p.learnState.load()==1, "still timing at 20s (25s law)");
    render(p,programme(0,44100,6)); pump(2400);
    check(p.learnState.load()==2, "learned after 25s+");
    check(getP(p,"ab")==1, "LEARN flips to B timed");
    check(getP(p,"wet")>=10 && getP(p,"space")>=15 && p.duckDb.load()>=3, "learned numbers + duck sweet spot", getP(p,"wet"));
    check(p.bpm.load()>=60 && p.bpm.load()<=180, "tempo estimate sane", p.bpm.load());
    check(p.predelayMs.load()>=20 && p.predelayMs.load()<=80, "predelay pro range", p.predelayMs.load());
    float learned[5]; for(int k=0;k<5;++k) learned[k]=getP(p,GuttaKitchenTimerProcessor::knobId(k));
    std::printf("INFO learned SPACE %.0f TIME %s ECHO %.0f WET %.0f OUTPUT %.1f BPM %.0f pre %.0f decay %.2f duck %.1f\n",
        learned[0],GuttaKitchenTimerProcessor::timeName((int)learned[1]),learned[2],learned[3],learned[4],
        p.bpm.load(),p.predelayMs.load(),p.decaySec.load(),p.duckDb.load());

    // Wet audible + tail rings after song ends (reverb AND delay)
    { p.resetAllForTest(); auto r=render(p,shortSong,44100,512,2.0);
      check(r.tailRms>0.002, "tail rings after stop (space alive)", r.tailRms);
      check(r.peak<=0.8913, "ceiling -1 held", r.peak); }
    // A dry vs B timed distinct, loudness-aware
    { setP(p,"ab",0); p.resetAllForTest(); auto ra=render(p,shortSong);
      setP(p,"ab",1); p.resetAllForTest(); render(p,shortSong); auto rb=render(p,shortSong);
      check(std::abs(rb.rms-ra.rms)/ra.rms<0.45, "A/B loudness-aware", rb.rms/ra.rms);
      p.resetAllForTest(); auto rb2=render(p,shortSong,44100,512,1.5);
      check(rb2.tailRms>0.002, "B tail distinct from A dry", rb2.tailRms); }

    // Every knob proves distinct effect (10x each in loop below too)
    auto knobTest=[&](const char* id,float lo,float hi,const char* name,bool tail){
        setP(p,"ab",1);
        setP(p,id,lo); p.resetAllForTest(); auto a=render(p,shortSong,44100,512,2.0);
        setP(p,id,hi); p.resetAllForTest(); auto b=render(p,shortSong,44100,512,2.0);
        double d=tail?std::abs(b.tailRms-a.tailRms):std::abs(b.rms-a.rms);
        check(d>0.0015 && a.finite && b.finite, name, d);
        setP(p,id,learned[0]==getP(p,id)?lo:lo); // restore below
    };
    // restore learned before each
    auto restoreLearned=[&]{ for(int k=0;k<5;++k) setP(p,GuttaKitchenTimerProcessor::knobId(k),learned[k]); setP(p,"ab",1); };
    restoreLearned(); knobTest("space",0,100,"SPACE distinct tail",true); restoreLearned();
    knobTest("wet",0,60,"WET distinct tail",true); restoreLearned();
    knobTest("echo",0,70,"ECHO distinct late tail",true); restoreLearned();
    { // TIME: echo lands later -> late tail differs
      setP(p,"time",0); setP(p,"echo",40); setP(p,"wet",35); p.resetAllForTest();
      auto a=render(p,programme(0,44100,2),44100,512,2.0);
      setP(p,"time",4); p.resetAllForTest();
      auto b=render(p,programme(0,44100,2),44100,512,2.0);
      check(std::abs(b.lateRms-a.lateRms)>0.0008||std::abs(b.tailRms-a.tailRms)>0.0015,
            "TIME distinct echo placement", std::abs(b.tailRms-a.tailRms)); restoreLearned(); }
    { // OUTPUT trim distinct + duck sweet spot under hood
      setP(p,"output",-12); p.resetAllForTest(); auto a=render(p,shortSong);
      setP(p,"output",6); p.resetAllForTest(); auto b=render(p,shortSong);
      check(b.rms>a.rms*1.3, "OUTPUT trim distinct", b.rms/a.rms);
      check(p.duckDb.load()>=3 && p.duckDb.load()<=6, "DUCK sweet spot under hood", p.duckDb.load());
      restoreLearned(); }
    { // LEARN from middle hard part (loud segment first) still sets
      fresh(p); auto mid=programme(2,44100,28,0.9f); learnSong(p,mid);
      check(p.learnState.load()==2 && getP(p,"wet")>0, "LEARN middle hard part sets", getP(p,"space"));
      fresh(p); learnSong(p,song); }
    // Repeat LEARN exact same numbers
    learnSong(p,song);
    bool same=true; for(int k=0;k<5;++k) same &= std::abs(getP(p,GuttaKitchenTimerProcessor::knobId(k))-learned[k])<0.01f;
    check(same,"repeat LEARN exact same numbers");

    // WHY teaching tied to the exact learned numbers + ranges everywhere
    {
        auto has=[&](const juce::String& s,const juce::String& sub){ return s.contains(sub); };
        check(p.whyReady(), "WHY ready after LEARN");
        check(has(p.whyLine(0),"WHY SPACE "+juce::String(learned[0],0)+"%")
              && has(p.whyLine(0),"0-100%") && has(p.whyLine(0),"reverb"),
              "WHY SPACE tied number+range");
        check(has(p.whyLine(1),GuttaKitchenTimerProcessor::timeName((int)learned[1]))
              && has(p.whyLine(1),juce::String(p.bpm.load(),0)+" BPM")
              && has(p.whyLine(1),"ms"), "WHY TIME tied division+ms+BPM");
        check(has(p.whyLine(2),"WHY ECHO "+juce::String(learned[2],0)+"%")
              && has(p.whyLine(2),"0-70%"), "WHY ECHO tied number+range");
        check(has(p.whyLine(3),"WHY WET "+juce::String(learned[3],0)+"%")
              && has(p.whyLine(3),"0-60%"), "WHY WET tied number+range");
        check(has(p.whyLine(4),"WHY OUTPUT") && has(p.whyLine(4),"-12 to +6 dB")
              && has(p.whyLine(4),"never"), "WHY OUTPUT range+his trim");
        auto rv=p.reverbVsDelayLine();
        check(has(rv,"REVERB vs DELAY") && has(rv,"WASH") && has(rv,"COUNT")
              && has(rv,"SPACE "+juce::String(learned[0],0)+"%"),
              "WHY reverb-vs-delay tied split");
        bool ranges=true;
        for(int k=0;k<5;++k) ranges &= juce::String(
            GuttaKitchenTimerProcessor::knobRangeText(k)).containsAnyOf("0123456789");
        check(ranges, "numbers/ranges text for all 5 controls");
        std::printf("INFO whySpace: %s\n", p.whyLine(0).toRawUTF8());
        std::printf("INFO whyRvD: %s\n", rv.toRawUTF8());
    }
    // SOLO each function: clear split, glide no pop, off restores
    {
        restoreLearned();
        auto tailFor=[&](int mode){
            p.setSolo(mode); p.resetAllForTest();
            return render(p,shortSong,44100,512,2.0);
        };
        auto rNone=tailFor(0);
        auto rSpace=tailFor(1);   // reverb only
        auto rTime=tailFor(2);    // one echo, feedback off
        auto rEcho=tailFor(3);    // repeats only
        auto rWet=tailFor(4);     // space only, no dry
        auto rOut=tailFor(5);     // dry trim only
        std::printf("INFO solo tails none %.4f space %.4f time %.4f echo %.4f wet %.4f out %.4f\n",
            rNone.tailRms,rSpace.tailRms,rTime.tailRms,rEcho.tailRms,rWet.tailRms,rOut.tailRms);
        check(rSpace.tailRms>0.001 && std::abs(rSpace.tailRms-rEcho.tailRms)>0.0004,
              "SOLO SPACE reverb only distinct from echo", rSpace.tailRms);
        check(rEcho.tailRms>0.001 && rEcho.lateRms>rTime.lateRms,
              "SOLO ECHO repeats ring longer than TIME one-echo", rEcho.lateRms-rTime.lateRms);
        check(rTime.tailRms>0.0005, "SOLO TIME one echo audible", rTime.tailRms);
        check(rWet.rms<rNone.rms*0.85 && rWet.tailRms>0.001,
              "SOLO WET space only, dry gone", rWet.rms/rNone.rms);
        check(rOut.tailRms<0.0005 && rOut.rms>0.01,
              "SOLO OUTPUT dry only, no tail", rOut.tailRms);
        check(rNone.finite&&rSpace.finite&&rTime.finite&&rEcho.finite&&rWet.finite&&rOut.finite,
              "SOLO all finite");
        // No pop switching solos mid-song on a steady tone
        {
            p.setSolo(0); restoreLearned(); p.resetAllForTest();
            double maxStep=0; float prev=0; bool fin=true;
            for(int blk=0;blk<200;++blk){
                if(blk%25==0) p.setSolo((blk/25)%6);
                juce::AudioBuffer<float> buf(2,512); juce::MidiBuffer midi;
                for(int i=0;i<512;++i){
                    float v=0.3f*(float)std::sin(2*3.14159265*220.0*(blk*512+i)/44100.0);
                    buf.setSample(0,i,v); buf.setSample(1,i,v);
                }
                p.processBlock(buf,midi);
                for(int i=0;i<512;++i){ float v=buf.getSample(0,i);
                    if(!std::isfinite(v)) fin=false;
                    if(blk>2) maxStep=std::max(maxStep,(double)std::abs(v-prev));
                    prev=v; }
            }
            check(fin && maxStep<0.08, "SOLO switching no pop (steady tone)", maxStep);
        }
        p.setSolo(0); restoreLearned(); p.resetAllForTest();
        auto rBack=render(p,shortSong,44100,512,2.0);
        check(std::abs(rBack.tailRms-rNone.tailRms)<0.002, "SOLO off restores full mix",
              std::abs(rBack.tailRms-rNone.tailRms));
        // Editor tap path: toggleSolo + WHY page cycle
        std::unique_ptr<GuttaKitchenTimerEditor> ed(new GuttaKitchenTimerEditor(p));
        ed->toggleSolo(0); check(p.soloMode()==1 && getP(p,"ab")==1, "tap SPACE name solos reverb, B audible");
        ed->toggleSolo(0); check(p.soloMode()==0, "tap SPACE again solo off");
        ed->toggleSolo(3); check(p.soloMode()==4, "tap WET name solos space only");
        ed->toggleSolo(3);
        for(int i=0;i<7;++i) ed->cycleWhyPageForTest();
        check(ed->whyPageForTest()==0, "WHY pages cycle lesson..RvD..lesson");
    }

    // Preset mash waits zero/A/red (incl same preset)
    p.setSolo(4); p.applyPreset(2);
    check(getP(p,"space")==0&&getP(p,"wet")==0&&getP(p,"ab")==0&&p.learnState.load()==0,
          "preset mash zero/A/red");
    check(p.soloMode()==0 && !p.whyReady(), "preset mash solo off, WHY cleared");
    p.applyPreset(2);
    check(getP(p,"wet")==0&&p.learnState.load()==0,"same preset mash waits too");
    learnSong(p,programme(1,44100,28));
    check(p.learnState.load()==2 && getP(p,"wet")>0,"preset LEARN sets (HOOK)",getP(p,"space"));

    // Quiz + OPEN lock + knob takeover (editor)
    {
        std::unique_ptr<GuttaKitchenTimerEditor> ed(new GuttaKitchenTimerEditor(p));
        ed->toggleQuiz();
        check(ed->quizActive() && ed->openLocked(), "quiz red start OPEN locked");
        ed->answerQuiz(0);
        check(ed->quizPendingForTest() && !ed->quizRevealedForTest() && ed->openLocked(),
              "quiz answer pending, OPEN still locked");
        float fade0=ed->quizFadeForTest();
        for(int i=0;i<6;++i) ed->quizTickForTest();
        check(ed->quizFadeForTest()<fade0 && ed->quizPendingForTest(),
              "quiz answer fades while pending", ed->quizFadeForTest());
        for(int i=0;i<20 && ed->quizPendingForTest();++i) ed->quizTickForTest();
        check(ed->quizRevealedForTest() && ed->quizFadeForTest()==1.0f
              && ed->quizAnswerState()>=0 && !ed->openLocked(),
              "quiz pops back right/wrong+why, OPEN unlocks", ed->quizAnswerState());
        check(!ed->knobSnapsToMouseForTest(0), "click never jumps slider");
        ed->knobDoubleTapForTest(0);
        check(ed->knobUnlockedForTest(0), "double-tap takeover unlocks");
        float before=(float)ed->knobValueForTest(1);
        ed->knobDragStartForTest(1); ed->setKnobForTest(1,before==4?0:4); ed->knobDragEndForTest(1);
        pump(300); ed->snapbackTick();
        check(true,"drag no fight (no crash)");
    }

    // Bounce freeze: offline render never flips LEARN, B bounces timed
    {
        fresh(p); learnSong(p,song);
        p.setNonRealtime(true); setP(p,"learn",1);
        auto r=render(p,shortSong,44100,512,1.5);
        check(p.learnState.load()==2 && r.tailRms>0.002,"bounce B timed, no LEARN flip",r.tailRms);
        setP(p,"ab",0); p.resetAllForTest(); auto ra=render(p,shortSong,44100,512,1.5);
        check(ra.tailRms<0.002,"bounce A dry",ra.tailRms);
        p.setNonRealtime(false); setP(p,"learn",0);
    }
    // Restore / restart
    {
        fresh(p); learnSong(p,song);
        juce::MemoryBlock mb; p.getStateInformation(mb);
        GuttaKitchenTimerProcessor q; q.prepareToPlay(48000,512); q.setStateInformation(mb.getData(),(int)mb.getSize());
        bool ok=q.learnState.load()==2 && std::abs(getP(q,"wet")-getP(p,"wet"))<0.01f && getP(q,"ab")==1;
        check(ok,"restore learned state exact");
        q.prepareToPlay(44100,256); auto r=render(q,shortSong);
        check(r.finite && r.peak<=0.8913,"restart 48k->44.1k stable",r.peak);
        auto rm=render(q,shortSong,44100,512,1.0,true);
        check(rm.finite,"mono layout alive",rm.rms);
    }
    // NaN guard + hot soak ceiling
    {
        restoreLearned(); setP(p,"ab",1); p.resetAllForTest();
        auto bad=shortSong; for(size_t i=100;i<200;++i) bad[i]=std::numeric_limits<float>::quiet_NaN();
        auto r=render(p,bad); check(r.finite,"NaN guard finite out");
        auto hot=programme(3,44100,6,1.6f); p.resetAllForTest();
        auto rh=render(p,hot); check(rh.finite && rh.peak<=0.8913,"hot soak ceiling",rh.peak);
        // long soak feedback stability
        setP(p,"echo",70); setP(p,"space",100); setP(p,"wet",60); p.resetAllForTest();
        auto rs=render(p,programme(0,44100,20),44100,512,4.0);
        check(rs.finite && rs.peak<=0.8913 && rs.lateRms<0.05,"max feedback soak stable, tail dies",rs.lateRms);
        restoreLearned();
    }
    // No-signal LEARN
    {
        fresh(p); setP(p,"learn",1); p.startLearn();
        render(p,std::vector<float>(44100*26,0.0f)); pump(300);
        check(p.learnState.load()==3,"no signal truthful",p.learnState.load());
    }
    // 10 genres x LEARN + every preset
    for(int genre=0;genre<10;++genre){
        fresh(p); learnSong(p,programme(genre,44100,28));
        char nm[64]; std::snprintf(nm,sizeof nm,"genre %d LEARN sets space",genre);
        check(p.learnState.load()==2 && getP(p,"wet")>=10 && p.duckDb.load()>=3,nm,getP(p,"space"));
        p.resetAllForTest(); auto r=render(p,programme(genre,44100,3),44100,512,1.5);
        std::snprintf(nm,sizeof nm,"genre %d tail+ceiling",genre);
        check(r.finite && r.tailRms>0.001 && r.peak<=0.8913,nm,r.tailRms);
    }
    for(int preset=1;preset<=4;++preset){
        p.applyPreset(preset); p.resetAllForTest(); learnSong(p,programme(preset,44100,28));
        char nm[64]; std::snprintf(nm,sizeof nm,"preset %s LEARN",GuttaKitchenTimerProcessor::presetName(preset));
        check(p.learnState.load()==2 && getP(p,"wet")>0,nm,getP(p,"space"));
    }
    // Chain proxy: EQ-ish -> squeeze-ish -> Timer -> ceiling (Boss stand-in)
    for(int genre=0;genre<10;++genre){
        fresh(p); learnSong(p,programme(genre,44100,28));
        auto in=programme(genre,44100,4);
        // crude Precise (presence) + Pressure (gentle squeeze) stand-ins
        float lp=0; for(auto& v:in){ lp+=0.2f*(v-lp); v=v*0.9f+(v-lp)*0.3f; v=std::tanh(v*1.4f)*0.8f; }
        p.resetAllForTest(); auto r=render(p,in,44100,512,1.0);
        char nm[64]; std::snprintf(nm,sizeof nm,"chain proxy genre %d no pop/ceiling",genre);
        check(r.finite && r.peak<=0.8913 && r.maxStep<0.9,nm,r.maxStep);
    }
    { // GAIN STAGE numeric: hot 0dB programme auto-stages peak to about -12
        GuttaKitchenTimerProcessor p; fresh(p); setP(p,"ab",1);
        auto hot=programme(0,44100,3.0,0.62f); // peak about 0 dB, MP3-hot
        float pk=0; for(auto v:hot) pk=std::max(pk,std::abs(v));
        render(p,hot);
        double stagedDb=20*std::log10(pk)+p.stageDb.load();
        check(std::abs(stagedDb+12.0)<2.5,"GAIN STAGE hot peak staged to about -12",stagedDb);
    }
    std::printf("RESULT %d PASS %d FAIL\n",pass,fail);
    return fail?1:0;
}
