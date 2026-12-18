#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
static float db2lin (float db){ return std::exp (db*0.11512925f); } // v3.1.7: expf, not pow/sample (LUNA glitch CPU)
static float lin2db (float x){ return 8.6858896f*std::log (juce::jmax (1e-7f,x)); }

juce::AudioProcessorValueTreeState::ParameterLayout FinalBossProcessor::layout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto knob=[&](const char* id,const char* n,float d){
        p.push_back (std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id,1}, n, juce::NormalisableRange<float>(0,10,0.01f), d)); };
    knob ("pocket","POCKET",6.2f); knob ("punch","PUNCH",6.4f);
    knob ("weight","WEIGHT",7.1f); knob ("color","COLOR",4.5f);
    knob ("push","PUSH",5.2f);
    p.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"ceiling",1},"CEILING",
        juce::NormalisableRange<float>(-2,0,0.01f),-0.8f));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"preset",1},"PRESET",0,6,0));
    // A/B direction (Gutta 2026-12-12): A = his ORIGINAL sound,
    // B = learned pro sound. Plugin OPENS on A; LEARN flips itself to B.
    p.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"ab",1},"A/B (A=ORIGINAL, B=FINAL BOSS)",false));
    p.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"loudmatch",1},"LOUDNESS MATCH",true));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"monitor",1},"MONITOR",0,4,0));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"delivery",1},"DELIVERY",0,1,0));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"stempass",1},"STEM PASS",0,2,0));
    // SIMPLE face: 5 knobs TONE PUNCH WIDTH CLIP PUSH (pocket/weight/color stay in engine, LEARN/profile driven)
    p.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"tone",1},"TONE",juce::NormalisableRange<float>(-5,5,0.01f),1.2f));
    p.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"width",1},"WIDTH",juce::NormalisableRange<float>(0,200,0.1f),112.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"clip",1},"CLIP",juce::NormalisableRange<float>(0,12,0.01f),2.8f));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"profile",1},"PROFILE",0,2,0)); //0 2-TRACK+VOX 1 FULL MIX 2 STEMS
    p.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"ceiloverride",1},"CEILING OVERRIDE",false));
    // TASTE (Gutta 2026-12-12): HIS space knob by PUSH. Starts ZERO
    // always, LEARN/presets/lock NEVER touch it, only he turns it.
    // 0 = dry/level spoon, right = lift/give a taste (space up),
    // left = tip/spill, taking less (stays dry). He is the tester.
    p.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"taste",1},"TASTE",
        juce::NormalisableRange<float>(-5,5,0.01f),0.0f));
    // v3.3.14 KNOB MUTES (his idea): small MUTE pill under each knob.
    // ON = ONLY that knob silent (true bypass neutral), number/learned
    // spot untouched, every other knob keeps cooking. Default OFF all
    // = exactly v3.3.13.
    for (auto* id : {"muteTone","mutePunch","muteWidth","muteClip","mutePush","muteTaste"})
        p.push_back (std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{id,1}, juce::String("MUTE ")+id, false));
    return { p.begin(), p.end() };
}
FinalBossProcessor::FinalBossProcessor()
    : AudioProcessor (BusesProperties()
        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "FINALBOSS", layout())
{
    for (auto& b: bands) b.store (-90); for (auto& b: outBands) b.store (-90);
    for (int i=0;i<6;i++) learnTarget[i].store (presetVals[0][i]);
    learnTarget[6].store(1.2f); learnTarget[7].store(112.0f); learnTarget[8].store(2.8f);
    for (auto& u: knobUnlocked) u.store (false);
    startTimerHz (25); // message thread: LEARN apply + glide, never audio thread
}
FinalBossProcessor::~FinalBossProcessor(){ stopTimer(); }
void FinalBossProcessor::serviceLearn()
{
    if (isNonRealtime()) return; // SHOP bounce guard: message-thread glide/flip must never land mid-bounce (Move On intro eaten)
    if(learnState.load()==1 && !audioActive.load()){
        if(++listenWallTicks>25*25){ listenWallTicks=0; failLearn(); } // transport stopped: never stuck LISTENING
    } else listenWallTicks=0;
    // MESSAGE THREAD ONLY. v3.1.0 glided 9 params from processBlock AND
    // the editor timer: ~100s of host notifications/sec, fighting glides,
    // LUNA got stuck / could not hold up. One owner now, throttled 25Hz.
    if (learnApplyPending.exchange (false)){
        if(auto*par=apvts.getParameter("preset")) par->setValueNotifyingHost(par->convertTo0to1((float)learnAutoPreset.load()));
        if(auto*par=apvts.getParameter("profile")) par->setValueNotifyingHost(par->convertTo0to1((float)learnAutoProfile.load()));
        // v3.1.4: knobs glide to the learned targets FIRST, while he is
        // still hearing A original (learnState stays LISTEN). v3.1.3
        // flipped to B first and glided after, so B popped on at the old
        // settings then swelled by itself. Flip happens below, only
        // once every target has landed. NO SIGNAL never flips.
        learnReady.store (true);
    }
    if (learnReady.load()){
        const char* ids[9]={"pocket","punch","weight","color","push","ceiling","tone","width","clip"};
        bool done=true;
        for(int i=0;i<9;i++){
            float cur=apvts.getRawParameterValue(ids[i])->load();
            float tgt=learnTarget[i].load();
            // v3311 turtle glide ~1.5s at 25Hz, before the flip.
            // Final <=0.09 lands direct: a pure 0.12 exponential
            // stalls one 0.01 param step short and never flips
            // (caught in turtle probe: PUSH stuck 6.43 vs 6.47).
            float nxt=std::abs(tgt-cur)<=(i==7?1.5f:0.09f) ? tgt
                      : cur+(tgt-cur)*0.12f;
            if (std::abs(tgt-cur)>(i==7?0.5f:0.02f)) done=false; else nxt=tgt;
            if(auto*par=apvts.getParameter(ids[i])) par->setValueNotifyingHost(par->convertTo0to1(nxt));
        }
        if(done){
            learnReady.store(false);
            // v3.3.10: targets landed, still hearing A. Measure the
            // real B chain (learned knobs/PUSH into the limiter --
            // the solve estimate missed that by ~1.3dB on Additup,
            // so trim wound makeup up past settled then cooled).
            measResetPending.store(true); measActive.store(true);
            learnMeasuring.store(true); measWallTicks=0;
        }
    }
    if (learnMeasuring.load()){
        // v3311 turtle: ~4s of B audio, or 150 wall ticks (~6s) fallback if
        // transport stopped / no audio (never stuck LISTENING).
        if (measSamples.load()>=(int)(sr*4.0) || ++measWallTicks>150){
            measActive.store(false); learnMeasuring.store(false);
            if (measSamples.load()>(int)(sr*0.5)){
                // Section-normalized: predicted integrated B =
                // measured B + (capture input - window input), so
                // a quiet/loud window does not set makeup wrong.
                double aim=reportAimDb.load();
                double predB=measBDb.load()+(reportInIntDb.load()-measInDb.load());
                // v3311 turtle: measure window can sit in a quiet
                // verse while the hook is coming -- a big UP
                // correction there blasts red at flip (probe: gain
                // +4.00, first10 -7.3). Pulling down is safe,
                // pushing up is capped +1, and a window much
                // quieter than the capture never pushes up at all.
                double delta=juce::jlimit(-4.0,1.0,(aim-trimAimOffsetDb)-predB);
                if(measInDb.load()<reportInIntDb.load()-6.0f) delta=juce::jmin(delta,0.0);
                float ng=juce::jlimit(-6.0f,12.0f,learnGainDb.load()+(float)delta);
                learnGainDb.store(ng); trimInitGainDb=ng;
            }
            trimResetPending.store(true); snapGainPending.store(true); // makeup lands while still on A, no swell after flip
            if(auto*par=apvts.getParameter("ab")) par->setValueNotifyingHost(1.0f);
            relearnFromZero.store(false); // fresh numbers landed, ZERO wait over
            learnState.store (2); // after flip: editor repaint sees B lit
        }
    }
    // LEARN-LOCK (Gutta 2026-12-12, loved it on an earlier build, keep
    // it): once LEARNED, twisting a knob lets him hear the song mess
    // up, then the knob rolls slowly/smoothly right back to the
    // learned spot so he can't mess it up. Only re-LEARN (or a preset,
    // which clears LEARNED) changes the spot. Message thread only,
    // 25Hz, and ONLY while a knob is off its spot: at home this sends
    // zero host notifications (no automation flood / glitch). Ceiling
    // is excluded: DELIVERY/FINISH drawer own it deliberately.
    if (learnState.load()==2 && !learnReady.load()){
        const char* ids[9]={"pocket","punch","weight","color","push","ceiling","tone","width","clip"};
        for(int i=0;i<9;i++){
            if(i==5) continue; // ceiling: delivery owns it
            if(knobUnlocked[i].load()) continue; // he took control of this knob: it stays where he put it
            { const int faceOf[9]={-1,1,-1,-1,4,-1,0,2,3};
              if(faceOf[i]>=0 && dragFaceKnob.load()==faceOf[i]) continue; // never fight his hand
              if(juce::Time::getMillisecondCounterHiRes()<lockGraceUntilMs[i].load()) continue; // double-click window after twist
            }
            float cur=apvts.getRawParameterValue(ids[i])->load();
            float tgt=learnTarget[i].load();
            float tol=(i==7?0.5f:0.02f);
            // At home: send NOTHING. (Parameter steps quantize, so an
            // exact-land here would re-notify every tick forever =
            // the old automation flood/glitch.)
            if (std::abs(tgt-cur)<=tol) continue;
            // Slow smooth roll-back, ~1.5s home. Final <=0.09 lands
            // direct: a pure exponential stalls one parameter step
            // short (increment rounds to no move) and would notify
            // the host every tick forever - caught by LOCK tests.
            float nxt=std::abs(tgt-cur)<=(i==7?1.5f:0.09f) ? tgt
                      : cur+(tgt-cur)*0.08f;
            if(auto*par=apvts.getParameter(ids[i])) par->setValueNotifyingHost(par->convertTo0to1(nxt));
        }
    }
}
bool FinalBossProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    auto in=l.getMainInputChannelSet(), out=l.getMainOutputChannelSet();
    return (in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo()) && in==out;
}
void FinalBossProcessor::applyPreset (int idx)
{
    idx=juce::jlimit (0,6,idx);
    const char* ids[9]={"pocket","punch","weight","color","push","ceiling","tone","width","clip"};
    for (int i=0;i<9;i++){
        learnTarget[i].store (presetVals[idx][i]);
        knobUnlocked[i].store (false);
        if (auto* par=apvts.getParameter (ids[i]))
            par->setValueNotifyingHost (par->convertTo0to1 (presetVals[idx][i])); }
    if (auto* par=apvts.getParameter ("preset"))
        par->setValueNotifyingHost (par->convertTo0to1 ((float)idx));
    learnState.store (0); learnGainDb.store(0); confidence.store (-1); learnReady.store(false); learnApplyPending.store(false);
    relearnFromZero.store(false);
    reportValid.store(false); reportPresetPick.store(idx); // preset is HIS pick, never a stale LEARN report
}
void FinalBossProcessor::zeroAll()
{
    // ZERO law (Gutta 2026-12-17, restart button for Da Kitchen too):
    // one click back to A original / LEARN red waiting / every knob
    // zero on the face, TASTE/TESTER included, mutes cleared.
    // Learned memory CLEARED (targets, report, makeup, lock spots):
    // it stays zero, and LEARN after ZERO relearns fresh from zero
    // on A - no instant B, no old numbers snapping back. B and the
    // new numbers only land when LEARN finishes. Preset/profile/
    // delivery/monitor are his settings, untouched. Timer untouched.
    learnReady.store(false); learnApplyPending.store(false);
    learnStartPending.store(false); learnMeasuring.store(false);
    measActive.store(false); // cancel any pending glide/measure/flip
    const struct{const char* id;float v;} zero[]={
        {"pocket",6.2f},{"punch",6.4f},{"weight",7.1f},{"color",4.5f},
        {"push",5.2f},{"ceiling",-0.8f},{"tone",1.2f},{"width",112.0f},
        {"clip",2.8f},{"taste",0.0f},{"ab",0.0f},
        {"muteTone",0},{"mutePunch",0},{"muteWidth",0},
        {"muteClip",0},{"mutePush",0},{"muteTaste",0}};
    for(auto&z:zero) if(auto*par=apvts.getParameter(z.id))
        par->setValueNotifyingHost(par->convertTo0to1(z.v));
    const float zt[9]={6.2f,6.4f,7.1f,4.5f,5.2f,-0.8f,1.2f,112.0f,2.8f};
    for(int i=0;i<9;i++){ learnTarget[i].store(zt[i]);
        knobUnlocked[i].store(false); lockGraceUntilMs[i].store(0); }
    dragFaceKnob.store(-1);
    learnState.store(0); confidence.store(-1); learnGainDb.store(0);
    reportValid.store(false); reportPresetPick.store(-1);
    prevLearnState=0; prevAb=false; prevLearnGainDb=0; // fail can never restore old
    relearnFromZero.store(true);
}
bool FinalBossProcessor::takeControlKnob (int faceKnob)
{
    // Double-click gesture on the existing face, no new buttons.
    // Only meaningful after LEARNED: that knob's current spot becomes
    // its new home and the lock leaves it alone. Other knobs still
    // roll home. Re-LEARN takes the whole sound back.
    if (learnState.load()!=2 || faceKnob<0 || faceKnob>4) return false;
    const int idx[5]={6,1,7,8,4}; // TONE PUNCH WIDTH CLIP PUSH
    const char* ids[5]={"tone","punch","width","clip","push"};
    learnTarget[idx[faceKnob]].store (apvts.getRawParameterValue(ids[faceKnob])->load());
    knobUnlocked[idx[faceKnob]].store (true);
    return true;
}
bool FinalBossProcessor::knobTakenControl (int faceKnob) const
{
    if (faceKnob<0 || faceKnob>4) return false;
    const int idx[5]={6,1,7,8,4};
    return knobUnlocked[idx[faceKnob]].load();
}
juce::StringArray FinalBossProcessor::producerReportLines() const
{
    // Every word below is picked from the stored LEARN analysis
    // (band ratios, loud-section LUFS, peak, stereo) and the actual
    // learned targets the chain is running. Nothing invented.
    int ls=learnState.load();
    if (ls==1) return {"Heard: listening now.",
                       "Play the song, anywhere.",
                       "I will set it, then tell you."};
    if (ls==3) return {"Heard: no signal.",
                       "Play the song, mash LEARN.",
                       "Nothing set yet."};
    if (!reportValid.load()){
        int pick=reportPresetPick.load();
        if (pick>=0) return {juce::String("Preset you picked: ")+presetNames[pick]+".",
                             "Mash LEARN, play the song.",
                             "Then I will tell you what I hear."};
        if (ls==2) return {"Learned before this report.",
                           "Mash LEARN, play the song.",
                           "Then I will tell you what I did."};
        return {"Mash LEARN, play the song.",
                "I listen first, then I set it.",
                "No findings yet."};
    }
    float lowR=reportLowR.load(), mudR=reportMudR.load(), highR=reportHighR.load();
    float sideR=reportSideR.load(), inLufs=reportInLufs.load(), peak=reportPeak.load();
    juce::StringArray heard;
    if (lowR>0.55f) heard.add("heavy 808 low end");
    else if (lowR<0.30f) heard.add("light low end");
    if (mudR>0.10f) heard.add("muddy low-mids");
    if (highR>0.28f) heard.add("bright, harsh top");
    else if (highR<0.10f) heard.add("dark top");
    if (inLufs<-18.0f) heard.add("quiet song");
    else if (inLufs<-16.5f) heard.add("sitting quiet");
    else if (inLufs>-11.0f) heard.add("already loud");
    if (peak>=0.99f) heard.add("peaks hitting the top");
    if (sideR>0.18f) heard.add("wide stereo");
    if (heard.isEmpty()) heard.add("balanced song");
    while (heard.size()>3) heard.remove(heard.size()-1);
    // v3.2.9 (Gutta photo 01:19): "I did: kept 808 weight" alone was
    // incomplete -- pocket 4.2 missed the old >=5.8 gate, so vocal
    // tuck / harsh / mud / loudness work the chain ALWAYS does went
    // unreported. Report the whole job, each phrase tied to a real
    // stage + learned value: vocal tuck (pocket), 808 weight,
    // dynamic harsh guard, dynamic mud, loudness/width move.
    juce::StringArray did;
    did.add(learnTarget[0].load()>=2.0f ? "tucked vocal in the beat"
                                        : "left vocal where it sat");
    float weight=learnTarget[2].load();
    if (weight>5.5f) did.add(lowR<0.30f?"added low weight":"kept 808 weight");
    else if (weight<4.5f) did.add("tamed the low end");
    else did.add("held low end steady");
    did.add(highR>0.28f ? "tamed harsh top" : "guarded harsh top");
    did.add(mudR>0.10f ? "cut the mud" : "cleaned low-mids");
    if (learnTarget[4].load()>5.7f) did.add("pushed loudness up");
    else if (learnTarget[4].load()<4.7f) did.add("pulled loudness back");
    else if (learnTarget[7].load()>114.0f) did.add("opened width a little");
    else if (learnTarget[7].load()<=92.0f) did.add("pulled width in");
    else did.add("held loudness steady");
    while (did.size()>5) did.remove(did.size()-1);
    float ceilDb = apvts.getRawParameterValue("delivery")->load()>0.5f ? -0.3f : -1.0f;
    if (apvts.getRawParameterValue("ceiloverride")->load()>0.5f)
        ceilDb=apvts.getRawParameterValue("ceiling")->load();
    float aimDb = reportAimDb.load()
        + ((apvts.getRawParameterValue("delivery")->load()>0.5f?1:0)-learnDelivery.load())*2.0f;
    juce::String aimStr = std::abs(aimDb-std::round(aimDb))<0.05f
        ? juce::String((int)std::round(aimDb)) : juce::String(aimDb,1);
    juce::String ready="Set: "+juce::String(presetNames[juce::jlimit(0,6,learnAutoPreset.load())])
        +", aim "+aimStr+" LUFS, ceiling "+juce::String(ceilDb,1)+".";
    const char* faceNames[5]={"TONE","PUNCH","WIDTH","CLIP","PUSH"};
    const int faceIdx[5]={6,1,7,8,4};
    juce::StringArray yours;
    for(int i=0;i<5;i++) if(knobUnlocked[faceIdx[i]].load()) yours.add(faceNames[i]);
    if (!yours.isEmpty()) ready += " Your spot kept: "+yours.joinIntoString(", ")+".";
    // v3.3.17 TASTE recommendation: report only, face stays 0 till he turns it.
    if (sideR>0.18f) ready += " TASTE try -0.5, yours to turn.";
    else if (sideR<0.08f) ready += " TASTE try +0.5, yours to turn.";
    // v3.3.18 PUSH reads the song at its peak; staging rides makeup.
    if (learnTarget[4].load()>=7.69f) ready += " PUSH at top: song wants more.";
    return {"Heard: "+heard.joinIntoString(", ")+".",
            "I did: "+did.joinIntoString(", ")+".",
            ready};
}
void FinalBossProcessor::failLearn(){
    // Green LEARNED -> NO SIGNAL was the bug: failed re-learn restores
    // the previous learned state/B. Only a first-ever learn shows NO SIGNAL.
    if(prevLearnState==2){ learnState.store(2); learnGainDb.store(prevLearnGainDb);
        if(auto*par=apvts.getParameter("ab")) par->setValueNotifyingHost(prevAb?1.0f:0.0f); }
    else { learnState.store(3); confidence.store(0); reportValid.store(false); }
}
void FinalBossProcessor::startLearn()
{
    if (isNonRealtime()) return; // never start LEARN during offline bounce
    if(learnState.load()==1) return; // mash LEARN: never reset capture (stuck)
    prevLearnState=learnState.load(); prevLearnGainDb=learnGainDb.load(); learnGainDb.store(0); prevAb=apvts.getRawParameterValue("ab")->load()>0.5f;
    // Video proof: MONITOR was DELTA during LEARN = near-silence, then
    // sound popped in when learned/flipped. LEARN always hears MAIN.
    if(apvts.getRawParameterValue("monitor")->load()>0.5f)
        if(auto*par=apvts.getParameter("monitor")) par->setValueNotifyingHost(0.0f);
    // v3.2.1 honest engineer check: LEARN always starts with A/B
    // loudness match ON, even if an old session saved it OFF (raw) —
    // louder B must not trick the ear into "better". One notification
    // only when it was actually OFF; raw OFF still toggleable in the
    // FINISH drawer after LEARN starts.
    if(apvts.getRawParameterValue("loudmatch")->load()<0.5f)
        if(auto*par=apvts.getParameter("loudmatch")) par->setValueNotifyingHost(1.0f);
    // Message thread only flags it; audio thread resets its own capture
    // vars at the next block (no cross-thread writes to learn counters).
    // Only his LEARN click calls this: LEARN never starts by itself.
    learnReady.store (false); learnApplyPending.store (false); learnMeasuring.store(false); measActive.store(false);
    for (auto& u: knobUnlocked) u.store (false); for(auto&g:lockGraceUntilMs) g.store(0); dragFaceKnob.store(-1); // re-LEARN: engineer takes whole sound back, lock live again
    // v3.3.19 LEARN ALWAYS CAPTURES FROM ZERO (Gutta LUNA cooked Game
    // PUSH still +2.5): the PUSH solve is relative to the knob spot
    // at capture, so re-LEARN from a learned/preset/manual spot
    // (PUSH already +2.5) pinned PUSH at the top on the next song.
    // Engine knobs back to the zero lineup before capture - he is
    // hearing A original while listening, TASTE untouched, timer
    // untouched. Fresh insert was already zero: numbers unchanged.
    // A failed capture restores via prev state + LEARN-LOCK glide.
    { const struct{const char* id;float v;} zero[]={
        {"pocket",6.2f},{"punch",6.4f},{"weight",7.1f},{"color",4.5f},
        {"push",5.2f},{"ceiling",-0.8f},{"tone",1.2f},{"width",112.0f},
        {"clip",2.8f}};
      for(auto&z:zero) if(auto*par=apvts.getParameter(z.id))
          par->setValueNotifyingHost(par->convertTo0to1(z.v)); }
    learnStartPending.store (true); learnState.store (1);
    // v3.1.4: LISTEN hears A original. Re-LEARN from B returns to A
    // (audio thread crossfades, no pop) instead of staying on processed
    // B while listening. Audio also forces A while learnState==1.
    if(apvts.getRawParameterValue("ab")->load()>0.5f)
        if(auto*par=apvts.getParameter("ab")) par->setValueNotifyingHost(0.0f);
}
// RBJ
void FinalBossProcessor::peaking (Biquad& b,double s,double f,double q,double g){
    double A=std::pow(10,g/40),w=2*juce::MathConstants<double>::pi*f/s,al=std::sin(w)/(2*q),c=std::cos(w);
    double a0=1+al/A; b.set((1+al*A)/a0,(-2*c)/a0,(1-al*A)/a0,(-2*c)/a0,(1-al/A)/a0); }
void FinalBossProcessor::shelf (Biquad& b,double s,double f,double g,bool hi){
    double A=std::pow(10,g/40),w=2*juce::MathConstants<double>::pi*f/s,c=std::cos(w),al=std::sin(w)/2*std::sqrt(2.0);
    double t=2*std::sqrt(A)*al;
    if(hi){double a0=(A+1)-(A-1)*c+t;b.set(A*((A+1)+(A-1)*c+t)/a0,-2*A*((A-1)+(A+1)*c)/a0,A*((A+1)+(A-1)*c-t)/a0,2*((A-1)-(A+1)*c)/a0,((A+1)-(A-1)*c-t)/a0);}
    else{double a0=(A+1)+(A-1)*c+t;b.set(A*((A+1)-(A-1)*c+t)/a0,2*A*((A-1)-(A+1)*c)/a0,A*((A+1)-(A-1)*c-t)/a0,-2*((A-1)+(A+1)*c)/a0,((A+1)+(A-1)*c-t)/a0);} }
void FinalBossProcessor::lowpass (Biquad& b,double s,double f,double q){
    double w=2*juce::MathConstants<double>::pi*f/s,al=std::sin(w)/(2*q),c=std::cos(w),a0=1+al;
    b.set(((1-c)/2)/a0,(1-c)/a0,((1-c)/2)/a0,(-2*c)/a0,(1-al)/a0); }
void FinalBossProcessor::highpass (Biquad& b,double s,double f,double q){
    double w=2*juce::MathConstants<double>::pi*f/s,al=std::sin(w)/(2*q),c=std::cos(w),a0=1+al;
    b.set(((1+c)/2)/a0,(-(1+c))/a0,((1+c)/2)/a0,(-2*c)/a0,(1-al)/a0); }
void FinalBossProcessor::bandpass (Biquad& b,double s,double f,double q){
    double w=2*juce::MathConstants<double>::pi*f/s,al=std::sin(w)/(2*q),c=std::cos(w),a0=1+al;
    b.set(al/a0,0,-al/a0,(-2*c)/a0,(1-al)/a0); }

void FinalBossProcessor::prepareToPlay (double s,int)
{
    sr=s; setLatencySamples(0); glueEnv=limEnv=transEnv=voxEnv=mudEnv=harshEnv=0; limTrimDb=0;
    for (int c=0;c<2;c++){
        highpass (hpf[c],sr,25); // pro: sub-rumble HPF 25Hz
        lowpass (monoLP[c],sr,90); lowpass (monoLP2[c],sr,90);
        highpass (monoHP[c],sr,90); highpass (monoHP2[c],sr,90);
        bandpass (harshBP[c],sr,6500,1.4);
        lowpass (lowLP[c],sr,120); bandpass (midBP[c],sr,800,0.7);
        bandpass (voxBP[c],sr,1700,1.0); lowpass (toneLP[c],sr,900); // v328 tuck band below presence
        bandpass (mudBP[c],sr,275,0.9);
        { const double rf[4]={926,138,186,249}; for(int r=0;r<4;r++) bandpass(ringBP[r][c],sr,rf[r],18.0); }
        bandpass (stemBP[c],sr,2500,0.8); bandpass (monPhoneBP[c],sr,1800,0.6); lowpass (monLowLP[c],sr,120);
        if(c==0) for (int i=0;i<24;i++){ // mono analysis bands, once
            double f=30*std::pow (16000.0/30,i/23.0);
            bandpass (bandF[i],sr,f,2.2); bandpass (bandFout[i],sr,f,2.2);
        }
    }
    for (int i=0;i<6;i++) lastVals[i]=-99;
    std::memset (haasBuf,0,sizeof haasBuf); haasPos=0;
    { // TASTE space buffers, sized to sample rate, zero added latency
      const int combBase[4]={1557,1617,1491,1422};
      for(int c=0;c<2;c++){
        for(int k=0;k<4;k++){ int len=(int)(combBase[k]*(sr/44100.0))+(c?23:0);
          tasteComb[c][k].assign((size_t)juce::jmax(64,len),0.0f); tasteCombPos[c][k]=0; tasteCombLp[c][k]=0; }
        const int apBase[2]={225,556};
        for(int k=0;k<2;k++){ int len=(int)(apBase[k]*(sr/44100.0))+(c?17:0);
          tasteAp[c][k].assign((size_t)juce::jmax(32,len),0.0f); tasteApPos[c][k]=0; }
        tasteDelay[c].assign((size_t)juce::jmax(1024,(int)(sr*0.42)),0.0f); tasteDelayPos[c]=0;
      }
      tasteSm=0; }
    std::memset (tpHist,0,sizeof tpHist); std::memset (ringEnv,0,sizeof ringEnv);
    abMatchDb=0; abInEma=abBEma=0;
    // v3.1.4: prepare (host restart/bounce) must not swell or pop:
    // push/ceiling smoothers start AT the current settings (was
    // smoothPush=1, so B swelled up by itself after every prepare),
    // and the A/B crossfade starts on the side already selected
    // (no 20ms of the other side leaking into a bounce). Prepare
    // never starts LEARN and never flips A/B.
    { auto get=[&](const char* id){ return apvts.getRawParameterValue(id)->load(); };
      smoothPush=db2lin((get("push")-5.2f)*1.7f+0.65f); limGainSm=1.0f; learnGainSm=db2lin(learnGainDb.load()); trimSq=0; trimRecentSq=0; trimCnt=0; trimEvalCnt=0;
      float ceilDb=get("delivery")>0.5f?-0.3f:-0.8f;
      if(get("ceiloverride")>0.5f) ceilDb=get("ceiling");
      smoothCeil=db2lin(ceilDb);
      abFade=(learnState.load()!=1 && get("ab")>0.5f)?1.0f:0.0f;
      aGainLin=(learnState.load()==1||get("loudmatch")<0.5f)?1.0f:db2lin(juce::jlimit(-12.0f,12.0f,abMatchDb));
      restartFade=64; } // 1.3ms click-guard, never silence-then-pop
    auto rst=[](Biquad& b){ b.reset(); };
    for (int c=0;c<2;c++){ rst(hpf[c]);rst(mud[c]);rst(harsh[c]);rst(presence[c]);rst(weightF[c]);rst(air[c]);
        rst(lowLP[c]);rst(midBP[c]);rst(voxBP[c]);rst(toneLP[c]);rst(stemBP[c]);
        rst(monPhoneBP[c]);rst(monLowLP[c]);rst(mudBP[c]);rst(monoLP[c]);rst(monoLP2[c]);
        rst(monoHP[c]);rst(monoHP2[c]);rst(harshBP[c]);
        for(int r=0;r<4;r++) rst(ringBP[r][c]);
        if(c==0) for(int i=0;i<24;i++){ rst(bandF[i]); rst(bandFout[i]); } }
    // NOTE: learnState deliberately NOT reset here: host prepare calls
    // (bounce/restart) must not turn LEARNED off.
}
void FinalBossProcessor::updateFilters (const float v[6])
{
    // v: pocket punch weight color push ceiling
    for (int c=0;c<2;c++){
        peaking (mud[c],sr,275,0.9, -0.50 - v[0]*0.04); // v3312 mud clarity a tab more (Gutta)           // mild static; dynamic mud below does the 200-300 work
        peaking (harsh[c],sr,6000,1.2, -0.4f);                   // static part only; dynamic harsh below does the work
        shelf (presence[c],sr,3500, juce::jlimit(0.0,0.45,(double)(v[0]*0.08f)), true); // v3.2.8 vocal sat ABOVE beat in LUNA: presence lift nearly gone, pocket tucks not pops
        peaking (weightF[c],sr,130,0.7, juce::jlimit(-3.0,4.3,(double)((v[2]-5)*0.86f))); // Cryo low 60-200Hz up to +4.3dB, no sub boost
        shelf (air[c],sr,12000, juce::jlimit(-2.0,0.9,(double)((v[3]-4.5f)*0.35f+0.55f)), true); // v3.2.8 air base +1.0 lifted vocal off beat; gentle now
    }
}
void FinalBossProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals nd;
    const int n=buf.getNumSamples(), ch=juce::jmin (2,buf.getNumChannels());
    if (ch==0||n==0) return;
    if (measResetPending.exchange (false)){ measBSq=0; measInSq=0; measCnt=0; measSamples.store(0); }
    if (trimResetPending.exchange (false)){ trimSq=0; trimCnt=0; trimEvalCnt=0; trimAdjusts=0; }
    if (snapGainPending.exchange (false)) learnGainSm=db2lin(learnGainDb.load());
    if (learnStartPending.exchange (false)){ // audio thread owns capture vars
        learnSamples=0; learnLoudSamples=0; learnTotalSamples=0; learnLoudSq=0; learnBSq=0; learnBIntSq=0; trimSq=0; trimRecentSq=0; trimCnt=0; trimEvalCnt=0; trimAdjusts=0; learnSq=learnLow=learnMid=learnHigh=learnMud=learnPeak=learnSide=learnMidS=0; learnTimeout=0; learnQuiet=0; learnRecentSq=0; learnDelayLatch=false;
        abMatchDb=0; abInEma=abBEma=0; // v3.1.4: no stale loudmatch gain on A during LISTEN
    }
    // NO setValueNotifyingHost anywhere in processBlock (v3.1.0 freeze).
    auto get=[&](const char* id){ return apvts.getRawParameterValue(id)->load(); };
    float v[6]={get("pocket"),get("punch"),get("weight"),get("color"),get("push"),get("ceiling")};
    // v3.3.14 knob mutes: effective-only neutrals, params never move.
    const bool muteTone=get("muteTone")>0.5f, mutePunch=get("mutePunch")>0.5f,
               muteWidth=get("muteWidth")>0.5f, muteClip=get("muteClip")>0.5f,
               mutePush=get("mutePush")>0.5f, muteTaste=get("muteTaste")>0.5f;
    if (mutePunch) v[1]=0.0f;   // no transient hit, glue at its floor
    if (mutePush)  v[4]=5.2f;   // PUSH display zero, chain makeup stays
    bool changed=false; for(int i=0;i<6;i++) if(std::abs(v[i]-lastVals[i])>0.001f) changed=true;
    if (changed){ updateFilters(v); for(int i=0;i<6;i++) lastVals[i]=v[i]; }
    const bool offline=isNonRealtime();
    // SHOP bounce guard (Move On 2026-12-14): LEARN transition must never
    // be baked into a bounce. Offline: no capture, no A-forced intro;
    // freeze on B chain at current/learned settings for the whole file.
    const bool listening=learnState.load()==1 && !offline;
    // A=original, B=processed. While LISTEN the audible side is forced
    // to A true original, whatever the A/B param says.
    const bool targetB=offline ? (get("ab")>0.5f || learnState.load()==1) : (!listening && get("ab")>0.5f);
    const bool loudMatch=get("loudmatch")>0.5f;
    // v3.1.4 anti-pop: 20ms linear crossfade between A and B in the
    // audio thread (was a hard branch switch = pop on every flip).
    const float fadeStep=1.0f/(0.020f*(float)sr);
    // A loudmatch gain, smoothed per-sample. LISTEN (or match OFF)
    // target is exactly 1: true original at true level, no stale
    // gain turning A down/up and no ceiling clamp squashing it.
    const float aGainTgt=(listening||!loudMatch)?1.0f
        :db2lin(juce::jlimit(-12.0f,12.0f,abMatchDb));
    const float aGainCoef=1.0f-std::exp(-1.0f/(0.030f*(float)sr));
    const int monitor=(int)get("monitor"), delivery=(int)get("delivery"), stem=(int)get("stempass");
    const int profile=(int)get("profile"); // 0 2-TRACK+VOX carve hard, 1 FULL MIX gentler, 2 STEMS lightest
    const float pocketScale = profile==1?0.55f : profile==2?0.25f : 1.0f;
    const float glueScale   = profile==1?0.80f : profile==2?0.60f : 1.0f;
    float ceilDb = delivery==1 ? -0.3f : -1.0f; // v3.3.15 clean push: STREAM ceiling -1.0
    if (get("ceiloverride")>0.5f) ceilDb=v[5]; // drawer override only
    float ceilLin=db2lin (ceilDb);
    float tone=muteTone?0.0f:get("tone"), widthPct=muteWidth?100.0f:get("width"), clipDb=muteClip?0.0f:get("clip");
    float pushDb=(v[4]-5.2f)*1.7f;                 // v3.2.5 gentler PUSH slope: 2.1dB/unit drove limiter 5-6dB GR in LUNA
    float pushLin=db2lin (pushDb+0.65f); // +0.65dB chain makeup
    float inPeak=0,outPeak=0,gr=0; double outSq=0,inSq=0,bSq=0;
    std::array<double,24> bandSq{}; bandSq.fill(0);
    const int bandPhase=(bandBlockCounter++&1); // v332 analysis halves CPU
    std::array<double,24> outBandSq{}; outBandSq.fill(0);
    const float atk=std::exp(-1.0f/(0.003f*(float)sr)), rel=std::exp(-1.0f/(0.12f*(float)sr));
    const float gAtk=std::exp(-1.0f/(0.03f*(float)sr)), gRel=std::exp(-1.0f/(0.20f*(float)sr)); // pro glue slow 30ms/200ms
    // v3.1.6 CPU: envelope coeffs ONCE per block. v3.1.5 computed
    // std::exp + log10 PER SAMPLE (mud/harsh/ringing) = power-on
    // dropout / LEARN sticking / screen glitch on his 2017 Air.
    const float mAtk=std::exp(-1.0f/(0.005f*(float)sr)), mRel=std::exp(-1.0f/(0.12f*(float)sr));
    const float hAtk=std::exp(-1.0f/(0.002f*(float)sr)), hRel=std::exp(-1.0f/(0.08f*(float)sr));
    const float rAtk=std::exp(-1.0f/(0.003f*(float)sr)), rRel=std::exp(-1.0f/(0.10f*(float)sr));
    const float vAtk=std::exp(-1.0f/(0.012f*(float)sr)), vRel=std::exp(-1.0f/(0.28f*(float)sr)); // v3.2.5 slow vocal env: pocket must not pump verse/ad-libs

    const float toneGain=db2lin(tone*0.35f); const float clipDrive=db2lin(clipDb*0.22f);
    // v3.3.2 DROPOUT FIX (Gutta LUNA VST3: music cut, vocals cut, back):
    // per-sample exp/log + APVTS string lookup (get("taste") EVERY sample)
    // + editor full-face repaint starved his 2017 Air. Hoist all of it.
    const float tasteBlk=muteTaste?0.0f:get("taste")/5.0f; // v3.3.17 signed: left spills
    const float learnGainCoef=1.0f-std::exp(-1.0f/(0.4f*(float)sr)); // v338 slow makeup glide, no pumping
    const float limAtkCoef=std::exp(-1.0f/(0.002f*(float)sr));
    const float limRelCoef=std::exp(-1.0f/(0.18f*(float)sr));
    const float glueMakeup=db2lin(0.5f);
    float trimLin=db2lin(limTrimDb); float trimDbCached=limTrimDb; float glueGainHold=1.0f;
    const float clipComp=db2lin(-clipDb*0.18f); const float satC=0.01f+v[3]*0.03f;
    for (int i=0;i<n;i++){
        float dry[2]={buf.getSample(0,i), ch>1?buf.getSample(1,i):buf.getSample(0,i)};
        if(!std::isfinite(dry[0])) dry[0]=0; if(!std::isfinite(dry[1])) dry[1]=0;
        inPeak=juce::jmax(inPeak,std::abs(dry[0]),std::abs(dry[1]));
        inSq+=0.5*(dry[0]*dry[0]+dry[1]*dry[1]);
        float x[2]={dry[0],dry[1]};
        // analysis bands (always, for lanes + learn)
        if(bandPhase==0 && (i&1)==0){ float monoIn=0.5f*(dry[0]+dry[1]);
          for (int bI=0;bI<24;bI++){ float bb=bandF[bI].tick(monoIn); bandSq[bI]+=2.0*bb*bb; } } // v332 alternate blocks
        if (learnState.load()==1){
            if (std::abs(dry[0])>0.0002f || std::abs(dry[1])>0.0002f) learnTotalSamples++;
            // band splits handled after block via bandSq
            if (std::abs(dry[0])>0.004f || std::abs(dry[1])>0.004f){ // v3.1.5 gate low: quiet songs still LEARN (was 0.04, LUNA LEARN never finished)
              double sqNow=0.5*(dry[0]*dry[0]+dry[1]*dry[1]); learnSq+=sqNow;
              learnRecentSq += (sqNow-learnRecentSq)/(sr*3.0); // recent level EMA
              if (std::abs(dry[0])>0.04f || std::abs(dry[1])>0.04f){
                learnLoudSq+=0.5*(dry[0]*dry[0]+dry[1]*dry[1]); learnLoudSamples++; }
              { double ms=0.5*(dry[0]+dry[1]), ss=0.5*(dry[0]-dry[1]); learnMidS+=ms*ms; learnSide+=ss*ss; }
              learnPeak=juce::jmax(learnPeak,(double)std::abs(dry[0]));
              learnSamples++; learnQuiet=0; } else learnQuiet++;
        }
        { // B chain always runs (even while hearing A) so its filters/
          // envelopes are warm at the flip: v3.1.3 froze it on A, then
          // B hit cold and popped/swelled on entry. Mix is below.
            // 1 MASTER ENGINEER: HPF25 -> mud -2@275 -> dynamic harsh (only when 5.5k band is hot)
            for(int c=0;c<2;c++){ x[c]=hpf[c].tick(x[c]); x[c]=mud[c].tick(x[c]); x[c]=harsh[c].tick(x[c]); }
            { float mb=0.5f*(mudBP[0].tick(x[0])+mudBP[1].tick(x[1])); // DYNAMIC mud 200-300Hz: cuts only when band is hot
mudEnv=std::abs(mb)>mudEnv? mAtk*mudEnv+(1-mAtk)*std::abs(mb) : mRel*mudEnv+(1-mRel)*std::abs(mb);
              float over=juce::jlimit(0.0f,1.0f,(mudEnv/0.058f-1.0f)*0.34f); // v3312 ~-25dB thresh, mud clarity tab more
              float cut=over*0.42f*(0.4f+v[0]/10.0f*0.6f); // v3312 deeper dynamic mud cut, band-hot only
              x[0]-=mb*cut; x[1]-=mb*cut; }
            { float hb=0.5f*(harshBP[0].tick(x[0])+harshBP[1].tick(x[1]));
harshEnv=std::abs(hb)>harshEnv? hAtk*harshEnv+(1-hAtk)*std::abs(hb) : hRel*harshEnv+(1-hRel)*std::abs(hb);
              float over=juce::jlimit(0.0f,1.0f,(harshEnv/0.025f-1.0f)*0.35f); // v328 lower thresh: harsh on other songs
              float cut=over*0.58f; // v328 deeper dynamic harsh cut, peaks only
              // subtract band component proportionally (hb is mono sum of band; apply half per ch approx via re-deriving sign)
              x[0]-=hb*cut; x[1]-=hb*cut; }
            { // Cryo ringing: dynamic narrow cuts only when each band is hot (926 deepest)
              const float caps[4]={0.65f,0.37f,0.17f,0.12f}; // approx -9.2/-4/-1.6/-1.1dB at full over
              for(int r=0;r<4;r++){ float rb=0.5f*(ringBP[r][0].tick(x[0])+ringBP[r][1].tick(x[1]));
ringEnv[r]=std::abs(rb)>ringEnv[r]? rAtk*ringEnv[r]+(1-rAtk)*std::abs(rb) : rRel*ringEnv[r]+(1-rRel)*std::abs(rb);
                float over=juce::jlimit(0.0f,1.0f,(ringEnv[r]/0.040f-1.0f)*0.34f); // ~-28dB thresh
                float cut=over*caps[r]; x[0]-=rb*cut; x[1]-=rb*cut; } }
            { for(int c=0;c<2;c++){ float hi=x[c]-toneLP[c].tick(x[c]); x[c]=x[c]+hi*(toneGain-1.0f)*0.7f; } } // TONE tilt
            // stereo width (WIDTH knob, mono-safe)
            float midS=0.5f*(x[0]+x[1]), side=0.5f*(x[0]-x[1]);
            float width=widthPct/100.0f;
            x[0]=midS+side*width; x[1]=midS-side*width;
            { float loL=monoLP2[0].tick(monoLP[0].tick(x[0])), loR=monoLP2[1].tick(monoLP[1].tick(x[1]));
              float hiL=monoHP2[0].tick(monoHP[0].tick(x[0])), hiR=monoHP2[1].tick(monoHP[1].tick(x[1]));
              float monoLo=0.5f*(loL+loR); x[0]=hiL+monoLo; x[1]=hiR+monoLo; } // LR4 mono bass <90Hz
            // 2 MIXING ENGINEER: glue comp
            float lvl=juce::jmax(std::abs(x[0]),std::abs(x[1]));
            glueEnv = lvl>glueEnv ? gAtk*glueEnv+(1-gAtk)*lvl : gRel*glueEnv+(1-gRel)*lvl;
            // pro glue v3.2.5: gentle slope, capped 1.8dB GR (1-2dB
            // working range, never 5-6dB grabbing), +0.5 makeup.
            // CLEAN: log/exp quarter-rate only (env is 30/200ms slow);
            // per-sample log was dropout pile on his 2017 Air.
            if((i&3)==0){ float glueDb=lin2db(glueEnv+1e-7f);
              float grDb=juce::jmax(-1.8f,juce::jlimit(-1.8f,0.0f,(glueDb+13.0f)*-0.38f)*(0.50f+v[1]*0.04f)*glueScale);
              glueGainHold=db2lin(grDb)*glueMakeup; gr=juce::jmin(gr,grDb); }
            float glueGain=glueGainHold;
            // vocal + sub separation + weight
            float vox=0.5f*(voxBP[0].tick(x[0])+voxBP[1].tick(x[1]));
            float voxLvl=std::abs(vox)*1.8f; voxEnv=voxLvl>voxEnv? vAtk*voxEnv+(1-vAtk)*voxLvl:vRel*voxEnv+(1-vRel)*voxLvl;
            for(int c=0;c<2;c++){
                float low=lowLP[c].tick(x[c]);
                float duck=1.0f-juce::jlimit(0.0f,0.12f,voxEnv*1.6f)*(v[0]/10.0f)*pocketScale; // v3.2.8 beat stays under vocal, not hollowed out
                x[c]=x[c]-low+low*duck;
                x[c]=presence[c].tick(x[c]); x[c]=weightF[c].tick(x[c]); x[c]=air[c].tick(x[c]);
                x[c]*=glueGain;
            }
            // 3 PRODUCER: pocket (mid ducks under vocal), punch transient, color, depth
            float trans=lvl-transEnv; transEnv=0.995f*transEnv+0.005f*lvl;
            float punchGain=1.0f+juce::jlimit(-0.15f,0.3f,trans*2.0f)*(v[1]/10.0f); // v3.2.5 gentler transient pop
            float sat=satC;
            // haas depth on side
            float sideIn=0.5f*(x[0]-x[1]);
            float delayed=haasBuf[haasPos]; haasBuf[haasPos]=sideIn; haasPos=(haasPos+1)%28;
            float depthMix=v[3]/10.0f*0.35f;
            { // v3.2.8 VOCAL TUCK: loud vocal band rides DOWN ~1dB so
              // it sits IN the beat; quiet/low words under threshold
              // untouched (push still brings them up). No new knob.
              float over=juce::jlimit(0.0f,1.0f,(voxEnv-0.06f)*3.0f);
              float tuck=over*1.45f*(v[0]/10.0f)*pocketScale;
              x[0]-=vox*tuck; x[1]-=vox*tuck; }
            for(int c=0;c<2;c++){
                float midC=midBP[c].tick(x[c]);
                float pocketDuck=juce::jlimit(0.0f,0.10f,voxEnv*1.8f)*(v[0]/10.0f)*pocketScale; // v3.2.8 mid pocket halved: vocal IN beat
                x[c]-=midC*pocketDuck;
                x[c]*=punchGain;
                x[c]=x[c]*(1.0f-sat*0.45f)+std::tanh(x[c]*(1.0f+sat))/(1.0f+sat)*sat*0.45f; // color, level-ish matched
            }
            x[0]+=delayed*depthMix; x[1]-=delayed*depthMix;
            // TASTE: his space, only when HE dials it. 0 = skipped
            // entirely (dry, bit-exact chain). Gentle plate-ish verb +
            // soft dotted delay, ducked under vocal, before limiter
            // so ceiling still holds. LEARN never sets this value.
            { float tasteT=tasteBlk; // v3.3.17 left of 0 = spill: side pulls in, dry
              tasteSm+=0.0008f*(tasteT-tasteSm);
              if (tasteSm<-0.0005f){
                float spill=1.0f+tasteSm*0.30f; // -0.5 face = -3% side, -5 = -30%
                float mid=0.5f*(x[0]+x[1]), side=0.5f*(x[0]-x[1])*spill;
                x[0]=mid+side; x[1]=mid-side;
              }
              if (tasteSm>0.0005f){
                float wetG=tasteSm*0.42f*(1.0f-juce::jlimit(0.0f,0.45f,voxEnv*1.6f));
                float inS[2]={x[0],x[1]};
                for(int c=0;c<2;c++){
                    float acc=0;
                    for(int k=0;k<4;k++){
                        auto& buf=tasteComb[c][k]; int& pos=tasteCombPos[c][k];
                        float y=buf[(size_t)pos];
                        tasteCombLp[c][k]+=0.28f*(y-tasteCombLp[c][k]); // damped tail, no harsh ring
                        buf[(size_t)pos]=inS[c]*0.55f+tasteCombLp[c][k]*0.72f;
                        pos=(pos+1)%(int)buf.size(); acc+=y; }
                    float v=acc*0.25f;
                    for(int k=0;k<2;k++){
                        auto& buf=tasteAp[c][k]; int& pos=tasteApPos[c][k];
                        float y=buf[(size_t)pos];
                        float out=-v*0.5f+y;
                        buf[(size_t)pos]=v+y*0.5f;
                        pos=(pos+1)%(int)buf.size(); v=out; }
                    // soft delay tap ~0.31s L / 0.38s R, lowpassed in loop
                    auto& dbuf=tasteDelay[c]; int& dpos=tasteDelayPos[c];
                    int tap=(int)(sr*(c?0.38:0.31));
                    float dly=dbuf[(size_t)((dpos-tap+(int)dbuf.size())%(int)dbuf.size())];
                    tasteDelayLp[c]+=0.22f*(dly-tasteDelayLp[c]);
                    dbuf[(size_t)dpos]=inS[c]*0.5f+tasteDelayLp[c]*0.34f;
                    dpos=(dpos+1)%(int)dbuf.size();
                    x[c]+= (v*0.85f+tasteDelayLp[c]*0.55f)*wetG;
                }
              } }
            if (stem==1){ // SHOW vocal (dedicated filter, chain state untouched)
                x[0]=stemBP[0].tick(dry[0])*1.6f; x[1]=stemBP[1].tick(dry[1])*1.6f;
            } else if (stem==2){ // INST: vocal notch
                for(int c=0;c<2;c++) x[c]-=stemBP[c].tick(x[c])*0.8f;
            }
            // 4 FINAL MASTER: push + limiter + ceiling
            smoothPush+=0.001f*(pushLin-smoothPush);
            smoothCeil+=0.001f*(ceilLin-smoothCeil);
            for(int c=0;c<2;c++) x[c]*=smoothPush*trimLin; // servo trim, exp once/block v332
            if (clipDb>0.01f){ for(int c=0;c<2;c++) x[c]=std::tanh(x[c]*clipDrive)*clipComp; } // CLIP transient shave
            // v3.3.15 CLEAN PUSH (Gutta LUNA v3.3.14: jumping loud,
            // distorted pushing too hard, GR did not move, beat at
            // -17 still loud / -28 comfortable but too low): learned
            // makeup was AFTER the limiter into a tanh knee, so it
            // saturated peaks invisibly and GR never showed it.
            // Makeup now goes BEFORE the limiter: limiter does clean
            // gain reduction, GR meter tells the truth, ceiling -1.
            learnGainSm+=learnGainCoef*(db2lin(learnGainDb.load())-learnGainSm);
            if(std::abs(learnGainSm-1.0f)>0.0005f) for(int c=0;c<2;c++) x[c]*=learnGainSm;
            // true-peak STYLE: 4x cubic intersample peak estimate drives limiter (not certified BS.1770)
            float pk=juce::jmax(std::abs(x[0]),std::abs(x[1]));
            for(int c=0;c<2;c++){
                float p0=tpHist[c][0],p1=tpHist[c][1],p2=tpHist[c][2],p3=x[c];
                for(float t:{0.25f,0.5f,0.75f}){ // Catmull-Rom between p1..p2
                    float t2=t*t,t3=t2*t;
                    float v=0.5f*((2*p1)+(-p0+p2)*t+(2*p0-5*p1+4*p2-p3)*t2+(-p0+3*p1-3*p2+p3)*t3);
                    pk=juce::jmax(pk,std::abs(v)); }
                tpHist[c][0]=p1; tpHist[c][1]=p2; tpHist[c][2]=p3;
            }
            limEnv=pk>limEnv? atk*limEnv+(1-atk)*pk : rel*limEnv+(1-rel)*pk;
            float limTgt=limEnv>smoothCeil? smoothCeil/juce::jmax(limEnv,1e-7f):1.0f;
            // v3.2.5 smooth limiter gain (fast-ish in, slow out) so GR
            // does not jump -6..-5 on every vocal hit; ceiling clamp
            // below still guarantees no overshoot while it settles.
            float limCoef=limTgt<limGainSm? limAtkCoef : limRelCoef; // coeffs once/block v332
            limGainSm=limCoef*limGainSm+(1.0f-limCoef)*limTgt;
            float limGain=limGainSm;
            if(limGain<1 && (i&3)==0) gr=juce::jmin(gr,lin2db(limGain)); // CLEAN quarter-rate log
            { // v3.3.0 GR SERVO (Gutta industry mastered song: GR jumping
              // -5/-6): limiter was truthfully grabbing because chain
              // makeup+push drove mastered peaks ~5dB into ceiling.
              // Slow integrator trims drive BEFORE limiter until GR
              // sits gentle ~-2dB; slow release back toward 0 when
              // song is quiet. Ceiling clamp unchanged, no squash.
              if((i&3)==0){ float limDb=limGain<1?lin2db(limGain):0.0f; // CLEAN quarter-rate, 4x step = same servo trajectory
                if(limDb<-4.5f) limTrimDb-=4.0f*(-4.5f-limDb)/(0.10f*(float)sr); // v3.3.15 servo only rescues excessive GR; clean 1-3dB push stays and GR shows it
                else if(limDb>-0.5f) limTrimDb+=4.0f*(-limTrimDb)/(20.0f*(float)sr); // v331 hold trim, no pump-back
                limTrimDb=juce::jlimit(-9.0f,0.0f,limTrimDb);
                if(std::abs(limTrimDb-trimDbCached)>0.02f){trimDbCached=limTrimDb; trimLin=db2lin(limTrimDb);} } }
            for(int c=0;c<2;c++){
                x[c]*=limGain;
                x[c]=juce::jlimit(-smoothCeil,smoothCeil,x[c]); // sample ceiling safety, no tanh squash (clarity)
            }
            // v3.3.15: no post-limiter makeup (see clean push above).
        }
        bSq+=0.5*(x[0]*x[0]+x[1]*x[1]); // pure B level, for loudmatch learning
        if(!offline && measActive.load() && (std::abs(dry[0])>0.0002f || std::abs(dry[1])>0.0002f)){
            measBSq+=0.5*(x[0]*x[0]+x[1]*x[1]);
            measInSq+=0.5*(dry[0]*dry[0]+dry[1]*dry[1]);
            if(++measCnt>=(long)(sr*4.0)){
                measBDb.store((float)(10*std::log10(measBSq/measCnt)-0.7));
                measInDb.store((float)(10*std::log10(measInSq/measCnt)-0.7));
                measSamples.store((int)measCnt); measActive.store(false);
            } }
        // v3.3.5 closed loop: LEARN hears the actual B chain (it always
        // runs warm) on the same loud samples, so PUSH solves from real
        // output loudness, not a guessed chain gain per song.
        if(listening && (std::abs(dry[0])>0.04f || std::abs(dry[1])>0.04f))
            learnBSq+=0.5*(x[0]*x[0]+x[1]*x[1]);
        if(listening && (std::abs(dry[0])>0.0002f || std::abs(dry[1])>0.0002f))
            learnBIntSq+=0.5*(x[0]*x[0]+x[1]*x[1]); // true integrated denominator
        // v3.3.5 auto-trim: after LEARNED flip, measure B integrated
        // and nudge makeup to aim. Paused while he twists PUSH, if he
        // took PUSH control, on TASTE/monitor/stem, or hearing A.
        if(!offline && learnState.load()==2 && targetB && monitor==0 && stem==0
           && std::abs(get("taste"))<0.01f && !muteTone && !mutePunch && !muteWidth && !muteClip && !mutePush && !muteTaste && !knobUnlocked[4].load()
           && std::abs(v[4]-learnTarget[4].load())<0.05f
           && (std::abs(dry[0])>0.0002f || std::abs(dry[1])>0.0002f)){
            trimEvalCnt++;
            // v3.3.10 ADDITUP JUMP-THEN-COOL FIX (Gutta LUNA v3.3.9:
            // B pops on loud, then gradually cools/walks into the
            // song, knob numbers staying the same). Bench probe
            // (test-results/additup-jump-probe-v339.txt): makeup
            // started 0.00, trim wound it UP at max rate to
            // +2.00/+2.20dB, overshot settled +1.29, then cooled
            // slow. Cause: cumulative-since-flip measurement
            // included the flip ramp + quiet bins, so trim kept
            // repaying that early deficit at 0.5dB/s until the
            // cumulative average hit aim -- instantaneous level
            // hot, then a long cool-off, all invisible (PUSH
            // number never moves). Fix volume-only: 2s settle
            // with NO accumulation (flip ramp/quiet bins never
            // enter the measurement), first eval at 8s so the
            // cumulative average is the song, not the flip,
            // step <=0.12dB/0.5s. v338 vocal
            // dropout guards kept: 0.4s makeup glide, deadband.
            if(trimEvalCnt>(long)(sr*2.0)){
                const double leak=1.0; // cumulative integrated anchor (recent-window chased sections, broke pullup/rather)
                trimSq=trimSq*leak+0.5*(x[0]*x[0]+x[1]*x[1]);
                trimCnt=trimCnt*leak+1.0;
            }
            if(trimCnt>sr*4.0 && trimEvalCnt>=(long)(sr*8.0) && trimEvalCnt<=(long)(sr*180.0)
               && (trimEvalCnt%(long)(sr/2))==0){
                double meas=10*std::log10(trimSq/trimCnt)-0.7; trimMeasDb.store((float)meas);
                double aim=reportAimDb.load()+(delivery-learnDelivery.load())*2.0;
                double err=(aim-trimAimOffsetDb)-meas; // bounce calibration; high-crest dynamic capture targets lower (hook blast energy escapes meas)
                if(std::abs(err)>0.15 && err<3.0){ // v3.3.15 err>3dB under aim = fader pulled down on purpose, do not fight him back up
                    double step=juce::jlimit(-0.12,0.12,err*0.35); // <=0.24dB/s drift, no jump/cool walk
                    float ng=juce::jlimit(trimInitGainDb-10.0f,trimInitGainDb+trimUpCapDb,
                                           learnGainDb.load()+(float)step);
                    double applied=ng-learnGainDb.load();
                    if(std::abs(applied)>0.01){
                        learnGainDb.store(juce::jlimit(-6.0f,12.0f,ng));
                        trimSq*=std::pow(10.0,applied*0.10); // full anti-windup rescale
                        trimAdjusts++;
                    }
                }
            } }
        // A side: original. Loudness-matched only when not listening;
        // LISTEN/raw A is dry at exactly true level (no clamp squash).
        if(listening&&aGainLin<0.5f) aGainLin=1.0f; // never silent during LISTEN
        aGainLin+=aGainCoef*(aGainTgt-aGainLin);
        if (std::abs(aGainTgt-aGainLin)<1e-6f) aGainLin=aGainTgt;
        abFade=targetB?juce::jmin(1.0f,abFade+fadeStep)
                      :juce::jmax(0.0f,abFade-fadeStep);
        for(int c=0;c<2;c++){
            float a=dry[c]*aGainLin;
            if(!listening && loudMatch) a=juce::jlimit(-ceilLin,ceilLin,a);
            else a=juce::jlimit(-juce::jmax(1.0f,std::abs(dry[c])),
                                 juce::jmax(1.0f,std::abs(dry[c])),a);
            x[c]=a*(1.0f-abFade)+x[c]*abFade; // 20ms crossfade, no pop
        }
        if(bandPhase==1 && (i&1)==0){ float monoOut=0.5f*(x[0]+x[1]);
          for (int bI=0;bI<24;bI++){ float bb=bandFout[bI].tick(monoOut); outBandSq[bI]+=2.0*bb*bb; } } // v332
        // monitor
        if (monitor==1){ float m=0.5f*(x[0]+x[1]); x[0]=x[1]=m; }
        else if (monitor==2){ for(int c=0;c<2;c++) x[c]=monPhoneBP[c].tick(x[c])*1.4f; }
        else if (monitor==3){ for(int c=0;c<2;c++) x[c]=monLowLP[c].tick(x[c])*0.7f+x[c]*0.45f; }
        else if (monitor==4){ for(int c=0;c<2;c++) x[c]=(dry[c]-x[c])*1.5f; }
        // v3.1.5 FINAL SAFETY CEILING: every bounce <= delivery ceiling.
        // Bounce on A (original, hot +1.47 in LUNA) and monitor boosts
        // (PHONE/DELTA) bypassed the B limiter. Clamp last, always,
        // 2% under ceiling for intersample headroom (STREAM <= -0.97dB).
        { float safe=ceilLin*0.98f;
          for(int c=0;c<2;c++) x[c]=juce::jlimit(-safe,safe,x[c]); }
        { float rf=restartFade>0?1.0f-(float)juce::jmax(0,restartFade-i)/64.0f:1.0f;
          for(int c=0;c<ch;c++){ if(!std::isfinite(x[c])) x[c]=0; buf.setSample(c,i,x[c]*rf); } }
        outPeak=juce::jmax(outPeak,std::abs(x[0]),std::abs(x[1]));
        outSq+=0.5*(x[0]*x[0]+x[1]*x[1]);
    }
    { // Loudmatch learns only while B is audible, from pure B level.
      // v3.2.5: energy EMA ratio (per-block dB EMA was biased by
      // quiet blocks = A/B off by ~1.4LU, verse/hook balance lied).
      if(targetB && inSq>1e-10 && bSq>1e-10){
        double dtb=(double)n/(double)juce::jmax(1.0,sr);
        double a=1.0-std::exp(-dtb/1.5);
        if(abInEma<=0){ abInEma=inSq; abBEma=bSq; }
        else { abInEma+=a*(inSq-abInEma); abBEma+=a*(bSq-abBEma); }
        abMatchDb=juce::jlimit(-12.0f,12.0f,
            (float)(10*std::log10(abBEma/juce::jmax(1e-12,abInEma)))); } }
    if(abFade<0.5f) gr=0; // GR meter reports the side he hears
    // meter ballistics: peak-hold with slow decay so bars stay filled
    float dt=(float)n/(float)juce::jmax(1.0,sr);
    outLevel.store(juce::jmax(-90.0f,juce::jmax(lin2db(outPeak), outLevel.load()-(inPeak<0.001f?30.0f:2.5f)*dt)));
    { float cur=grDb.load(); float a=juce::jmin(1.0f,dt/(gr<cur?0.35f:0.60f)); // v331 GR meter slow both ways, holds steady
      grDb.store(cur+(gr-cur)*a); }
    double rms=std::sqrt(outSq/juce::jmax(1,n));
    float lufsNow=(float)(20*std::log10(juce::jmax(1e-7,rms))-0.7);
    { float cur=lufs.load(); float a=juce::jmin(1.0f,dt/0.30f); // LUFS meter 300ms smooth
      float tgt=inPeak<0.001f?-90.0f:juce::jmax(-90.0f,lufsNow); // silence decays to floor, never -119
      lufs.store(cur<-80.0f?tgt:cur+(tgt-cur)*a); }
    audioActive.store(inPeak>0.001f);
    if(restartFade>0) restartFade=juce::jmax(0,restartFade-n);
    for(int bI=0;bI<24;bI++){ if(bandPhase!=0) break;
        float db=(float)(10*std::log10(bandSq[bI]/juce::jmax(1,n)+1e-12));
        float old=bands[bI].load();
        bands[bI].store(inPeak>0.001f?old*0.82f+db*0.18f:old); // hold shape in silence, no EQ collapse/glitch
    }
    { // after bands measured from real output + QC flags
      for(int bI=0;bI<24;bI++){ if(bandPhase!=1) break; float db=(float)(10*std::log10(outBandSq[bI]/juce::jmax(1,n)+1e-12));
        float old=outBands[bI].load(); outBands[bI].store(inPeak>0.001f?old*0.82f+db*0.18f:old); }
      // v3.2.9 QC truth (Gutta photo): silence is NOT a QC fault and
      // floor numbers (LUFS -119 / TP -107) must never print idle.
      // No signal = QC 0, badge 0, editor shows QC -- NO SIGNAL.
      int qc=0;
      if(inPeak>=0.001f){ if(outPeak>ceilLin*0.99f) qc++;
        if(lufsNow>-8.5f) qc++; if(gr<-6.0f) qc++; }
      qcCount.store(qc); }
    // LEARN solve after ~3s or timeout
    if (learnState.load()==1 && !learnApplyPending.load() && !learnReady.load() && !learnMeasuring.load()){ // no re-solve during glide/measure
        learnTimeout+=n;
        double lowE=0,midE=0,highE=0,mudE=0;
        for(int bI=0;bI<24;bI++){ double e=bandSq[bI]; if(bI<7)lowE+=e; else if(bI<16)midE+=e; else highE+=e;
            if(bI==7||bI==8) mudE+=e; } // 200-300Hz mud band, for the producer report
        if(bandPhase==0){ learnLow+=lowE*2; learnMid+=midE*2; learnHigh+=highE*2; learnMud+=mudE*2; } // v332
        // LEARN ANYWHERE (Gutta): verse/hook/ad-libs all count. 8s of
        // music with 1s loud, or 12s total — quiet verse must finish,
        // not wait forever for hook-level loud samples.
        double loudRmsDb=learnLoudSamples>0?10*std::log10(learnLoudSq/learnLoudSamples):-90;
        double recentDb=learnRecentSq>0?10*std::log10(learnRecentSq):-90;
        // LEARN ANYWHERE: steady quiet verse/song finishes at 8s.
        // Only a song still BUILDING (recent >> captured average,
        // quiet intro into hook) keeps listening, max 16s, so it
        // never solves hot off the intro and never waits forever.
        bool building = recentDb > loudRmsDb + 4.0 && loudRmsDb < -18.0;
        // Sparse quiet intro (few loud samples, hook still coming)
        // is not the song yet: keep listening. Dense verse/hook/
        // ad-libs finish at 8s from anywhere.
        double loudDensity = learnTimeout>0 ? (double)learnLoudSamples/learnTimeout : 0; // of total time heard
        bool sparseIntro = loudDensity < 0.30 && learnPeak >= 0.10;
        double capturedDb = learnTotalSamples>0 ? 10*std::log10(learnSq/learnTotalSamples)-0.7 : -90;
        bool quietCapture = capturedDb < -18.0;
        // v3.3.5: quiet capture alone does NOT delay LEARN. A steady
        // quiet song/verse solves at 8s like any other; only a quiet
        // capture that is still BUILDING / SPARSE / RISING (hook still
        // coming) keeps listening, max 19s, so it never solves hot
        // off an intro and never waits on a steady quiet take.
        bool rising = recentDb-0.7 > capturedDb + 3.0;
        if(learnSamples>=(int)(sr*4.0) && quietCapture && (building || sparseIntro || rising)) learnDelayLatch=true;
        bool quietDelay = learnDelayLatch;
        // v3311 TURTLE LEARN (Gutta: snail-walk, read it slow or you
        // miss it): 8s read solved off a quiet verse (Play House
        // inInt -16.6) then the hook blasted red at PUSH +1.3.
        // Now minimum 14s audible read, building/sparse/quiet-delay
        // keeps listening to 20s, timeout 24s. Nothing else changed.
        bool enough=(learnSamples>=(int)(sr*14.0) && learnLoudSamples>=(int)(sr*1.0) && !building && !sparseIntro && !quietDelay)
                    || (learnSamples>=(int)(sr*14.0) && learnPeak<0.10) // genuinely quiet song: steady, no hook evidence
                    || learnSamples>=(int)(sr*((sparseIntro||quietDelay||building)?20.0:18.0));
        bool timeout=learnTimeout>=(int)(sr*24.0);
        // v3.1.4: timeout must not flip B on by itself long after the
        // click. <1s of loud audio in 20s = NO SIGNAL, stays on A.
        // >=1s heard but song now paused/quiet >2s: keep LISTENING
        // and solve when the song plays again, never during silence.
        bool giveUp=timeout && !enough && (learnSamples<(int)(sr*0.5) || (prevLearnState==2 && learnQuiet>(int)(sr*5.0))); // v3.1.7 silence after brief play: fail/restore, never stuck
        bool solve=enough || (timeout && learnQuiet<=(int)(sr*2.0));
        if (giveUp && (learnPeak<0.01 || learnQuiet>(int)(sr*5.0))){ failLearn(); }
        else if (solve || giveUp){
            double rmsIn=learnLoudSamples>=(int)(sr*0.5) ? std::sqrt(learnLoudSq/learnLoudSamples) : std::sqrt(learnSq/juce::jmax(1,learnSamples)); // loud-section RMS keeps -13 target; quiet songs use all
            if (rmsIn<0.002 && learnPeak>0.02 && learnQuiet<=(int)(sr*5.0)){ // music IS playing (meters jumping): keep listening, never NO SIGNAL
                learnTimeout=0; learnSamples=0; learnLoudSamples=0; learnSq=learnLoudSq=learnBSq=learnBIntSq=0; learnLow=learnMid=learnHigh=learnMud=0; learnRecentSq=0; }
            else if (rmsIn<0.002){ failLearn(); }
            else{
                double tot=learnLow+learnMid+learnHigh+1e-12;
                double lowR=learnLow/tot, highR=learnHigh/tot;
                double inLufs=20*std::log10(juce::jmax(1e-7,rmsIn))-0.7;
                // v3.3.5 LOW FIX (Gutta: certain songs a little too low):
                // STREAM aim -12 LUFS, CLUB aim -10. A song already loud
                // is never turned down below -11 STREAM (-9 CLUB).
                // PUSH slope calibrated: chain plays (push-5.2)*1.7 dB,
                // so LEARN must solve with 1.7 too -- the old 2.1 divisor
                // undershot every quiet song (the "little too low").
                // v3.3.5 VOLUME ONLY: aim is INTEGRATED loudness, not
                // loud-section (dynamic songs landed -14..-16). STREAM
                // -12 / CLUB -10; a song already louder is never turned
                // down below where it came in (cap -9 STREAM/-7 CLUB).
                double inInt = learnSamples>0
                    ? 10*std::log10(learnSq/juce::jmax(1,learnTotalSamples))-0.7 : inLufs;
                double bLufs = learnBSq>0 && learnLoudSamples>0
                    ? 10*std::log10(learnBSq/learnLoudSamples)-0.7 : inLufs+1.2;
                double bInt = learnSamples>0 && learnBIntSq>0
                    ? 10*std::log10(learnBIntSq/juce::jmax(1,learnTotalSamples))-0.7 : bLufs;
                // v3.3.18 GAIN-INVARIANT PUSH (Gutta LUNA cooked Game:
                // PUSH +2.5 staged vs supposed +1.7): PUSH reads the
                // SONG, not the fader. Solve on the capture peak-
                // normalised to -1dB (cooked capture peak is -1.0 at
                // unity, so unity numbers do not move); the staging
                // offset rides internal makeup below, so output still
                // lands on aim and PUSH matches at any staging.
                double peakDbRaw=20*std::log10(juce::jmax(1e-4,learnPeak));
                // v3.3.20 CREST-FLIP FIX (Gutta LUNA: cooked Game PUSH
                // still +2.5, supposed +1.7): cooked MP3 crest 15.7 sat
                // 0.3dB under the old 16.0 steady threshold; Precise EQ
                // in front cut RMS more than peak, crest 16.17 flipped
                // into the dynamic solve and PUSH capped +2.5. Steady
                // R&B mastered capture now crest <=17.5, peak-normalised
                // to -1, so PUSH derives from crest (normalised inInt =
                // -1-crest) and EQ/staging loudness loss rides internal
                // makeup, never PUSH. Preserved dynamic: quiet-intro
                // R&B (original Game peak -5.1/inInt -22.2/crest 17.1,
                // peak is not the song yet, PUSH +2.5 stands), non-R&B
                // (Smoke RAP crest 16.3, unity +1.15/staged +2.5), and
                // high-crest (Stay 21.5, PUSH +2.5).
                double crestRaw=peakDbRaw-inInt;
                // v3.3.21 START INVARIANCE (Gutta LUNA v3.3.20 middle
                // start cooked Game: TONE -0.1 WIDTH +6 PUSH +2.5):
                // lowR alone flips genre by section (cooked lowR
                // 0.016 top -> 0.30-0.37 middle, RAP signature).
                // Section-proof classes from highR/crest/gap:
                // bright R&B highR>=0.15 lowR<0.45 (Game/cooked every
                // start; Smoke highR<=0.12 stays RAP), mastered
                // crest<=16.7 vs dynamic crest>16.7, dark ballad
                // lowR>=0.45 highR<0.15 crest>=14.3 gap>=0.85 dense
                // (Stay middle; Smoke top is sparse intro, Smoke
                // middle crest<=13.9, both stay RAP).
                double gapRaw=inLufs-inInt;
                double sideR=learnSide/(learnMidS+learnSide+1e-12);
                bool brightRB = highR>=0.15 && lowR<0.45;
                bool masteredRB = brightRB && crestRaw<=16.7;
                bool dynamicRB = brightRB && crestRaw>16.7;
                // v3.3.23 SMOKE CHAIN (Gutta LUNA behind Rescue+Precise:
                // TONE-0.2 PUNCH-0.8 WIDTH+6 PUSH+2.5, supposed RAP
                // -0.1/-1.2/+6/0/+2.5): Precise EQ raised Smoke lowR
                // .50->.58 and crest to 17.7/gap4.1, so the v3.3.22
                // staged-verse clause stole it to R&B at unity, and
                // at -6 staging gap>5.2 fell out to HEAVY808 -0.2/-0.8.
                // Stay staged-verse crest<=15.54, so gap>1.7 clauses
                // cap crest<=16.5; RAP/HEAVY split lowR .55->.60
                // (King HEAVY lowR>=.617 preserved) and RAP anchors
                // TONE-0.1/PUNCH-1.2/WIDTH+6 any start/staging.
                // v3.3.22 STAY REPEAT INSTABILITY (Gutta LUNA: Stay
                // R&B -> RAP -0.1/+6 -> R&B exact): the v3.3.21 dark
                // ballad gate was too narrow for Stay's own sections.
                // Verse lowR .49-.60/crest>=14/gap .85-1.7, staged or
                // EQ'd verse lowR>=.52 with gap inflated to 5.2 by the
                // absolute loud gate, and the wide hook lowR>=.40/
                // sideR>=.20/crest>=12/gap<=.9 all fell out to RAP/
                // HEAVY808 depending where LEARN caught the song.
                // Smoke/Additup RAP stay out: lowR<=.50 with gap2.5
                // sparse top, sideR<=.054, dense crest<=12.4.
                bool darkBallad = !brightRB && highR<0.15 && (
                    (!sparseIntro && lowR>=0.45 && crestRaw>=14.3 && gapRaw>=0.85 && gapRaw<=1.7)
                    || (lowR>=0.52 && crestRaw>=14.3 && crestRaw<=16.5 && gapRaw>1.7 && gapRaw<=5.2)
                    || (lowR>=0.48 && crestRaw>=14.3 && crestRaw<=16.5 && gapRaw>1.7 && gapRaw<=5.2 && (highR>=0.10 || sideR>=0.10))
                    || (!sparseIntro && lowR>=0.48 && crestRaw>=14.3 && gapRaw>=0.25 && gapRaw<0.85 && highR>=0.10)
                    || (!sparseIntro && lowR>=0.40 && sideR>=0.20 && crestRaw>=12.0 && gapRaw<=0.9)
                    || (!sparseIntro && lowR>=0.40 && sideR>=0.35 && crestRaw>=12.0 && gapRaw<=3.2));
                int gpEarly = (brightRB||darkBallad)?3
                    : lowR>0.60?0 : lowR<0.30?3 : highR>0.28?4 : 1;
                bool quietIntro = peakDbRaw<-4.0 && inInt<-20.0 && crestRaw>16.5;
                bool steadyCapture = masteredRB
                    || (gpEarly==3 && crestRaw<=17.5 && !quietIntro
                        && !dynamicRB && !darkBallad);
                double stageDb=!steadyCapture?0.0
                    :juce::jlimit(-12.0,12.0,-1.0-peakDbRaw);
                inLufs+=stageDb; inInt+=stageDb; bLufs+=stageDb; bInt+=stageDb;
                if(steadyCapture){
                    // v3.3.19 steady capture: measured B is nonlinear
                    // at extreme staging (limiter GR changes), so
                    // normalising it lied (cooked -12dB PUSH +0.99,
                    // +3dB PUSH 0). Predict B from normalised input
                    // with the zero-lineup chain offset instead:
                    // unity cooked numbers unchanged by construction.
                    bInt=inInt+1.27; bLufs=inLufs+0.10; }
                double baseAim = (int)get("delivery")==1 ? -10.0 : -12.0;
                double aimDb = juce::jmax(baseAim, juce::jmin(inInt, baseAim+1.0)); // v3.3.15 clean push: already-loud cap -11 STREAM, was -9 blast
                reportBLufs.store((float)bLufs);
                reportAimDb.store((float)aimDb); reportInIntDb.store((float)inInt);
                learnDelivery.store((int)get("delivery"));
                // PUSH knob stays in his familiar range (display max
                // +2.5); any remaining loudness is internal makeup
                // after the limiter + auto-trim, no peak cap starving.
                double needDb = aimDb-bInt+0.35; // v338 slow trim: solve a hair hotter up front
                // Dynamic/intro guard: loud sections must not blast
                // past aim+1.5 even if integrated capture was quiet.
                needDb = juce::jmin(needDb, (aimDb+2.0)-bLufs);
                // v3312 BEAT-ONLY guard (Gutta: beat-only LEARN jumped,
                // bass muddy/blown; words read right at +2.5/-12..-13):
                // bass-heavy capture with few words heard solves 1dB
                // safer and trim cannot wind up before the words land.
                // First-pass anywhere, no re-LEARN needed.
                bool beatOnly = lowR>0.40 && highR<0.08 && needDb>1.5 && aimDb<=-11.9; // loud bass-heavy full songs untouched
                if(beatOnly){ needDb-=1.0; trimUpCapDb=juce::jmin(trimUpCapDb,0.75f); }
                // Peak-crest guard (Pull Up / Rather Be): quiet-body
                // capture, hot peaks = loud hook likely coming. Cap
                // initial need by peak headroom +3dB limiter shave,
                // minus extra for very high crest, and cap trim-up
                // so quiet intro cannot wind gain back up pre-hook.
                { double peakDb=peakDbRaw+stageDb; // v3.3.18 normalised peak, crest unchanged
                  double ceilDb=(int)get("delivery")==1?-0.3:-1.0;
                  double crest=peakDb-inInt;
                  needDb=juce::jmin(needDb, ceilDb-peakDb+3.0);
                  if(crest>16.0) needDb-=(crest-16.0)*0.30;
                  trimUpCapDb=crest>18.0?0.75f:1.0f; // v3.3.15 trim is a correction, not a fader fighter (was +4 windup)
                  trimAimOffsetDb=crest>18.0?1.30f:0.30f;
                  // Quiet capture, loud sections >> integrated, low
                  // crest: gated loudness reads ~1.2dB hotter than
                  // ungated trim meas (Rather Be quiet) -- aim lower.
                  if(bLufs-inInt>7.5 && inInt<-24.0 && crest<17.0) trimAimOffsetDb=1.50f;
                  if(inInt<-28.0 && crest>16.0){ needDb=juce::jmin(needDb,14.2); trimUpCapDb=0.75f; } if(beatOnly) trimUpCapDb=juce::jmin(trimUpCapDb,0.75f); } // v3312 beat-only cap survives crest block // v338 gated reads hotter than trim meas; solve lower, trim drifts up slow
                float pushT=juce::jlimit(2.2f,7.7f,(float)(v[4]+needDb/1.7));
                // v3.3.21 anchored PUSH per class, any start/staging/
                // delivery: mastered R&B +1.7, dynamic/dark R&B +2.5.
                // Loudness difference rides makeup below, never PUSH.
                if(masteredRB) pushT=6.9f;
                else if(dynamicRB||darkBallad) pushT=7.7f;
                double pushDbDone=(pushT-v[4])*1.7;
                float gainDb=(float)juce::jlimit(-6.0,16.0,needDb-pushDbDone+stageDb); // v3.3.18 staging rides makeup, PUSH invariant
                learnGainDb.store(gainDb); trimInitGainDb=gainDb; trimAdjusts=0; trimSq=0; trimRecentSq=0; trimCnt=0; trimEvalCnt=0; trimEvalCnt=0;
                float weightT=juce::jlimit(6.2f,9.0f,(float)(7.5-lowR*6.0)); // v3.2.8 floor: cutting 808 weight thinned beat, vocal floated above
                float colorT=juce::jlimit(2.0f,6.0f,(float)(6.0-highR*7.0)); // v328 air/color cap, harsh guard
                learnTarget[0].store(lowR>0.60?4.2f:4.0f); learnTarget[1].store(lowR>0.60?5.6f:5.2f); // v3.2.8 pocket/punch down: vocal was above beat
                learnTarget[2].store(weightT); learnTarget[3].store(colorT);
                learnTarget[4].store(pushT); learnTarget[5].store(-1.0f);
                // v3.3.19 REPEAT STABILITY (Gutta repeat LEARN cooked:
                // WIDTH +6, then TONE -0.2): raw highR/sideR swing by
                // capture section, so TONE/WIDTH flipped repeat to
                // repeat. Genre-anchored base + clamped song
                // adjustment: same song reads same numbers from any
                // section, still adjusted by what it heard.
                { int gp = gpEarly;
                  double toneBase = gp==3?0.70 : gp==1?1.10 : 0.95;
                  double toneRef  = gp==3?0.34 : gp==1?0.09 : 0.18;
                  double toneAdj  = juce::jlimit(-0.25,0.25,(toneRef-highR)*0.8);
                  learnTarget[6].store(juce::jlimit(-0.5f,1.3f,(float)(toneBase+toneAdj)));
                  learnTarget[7].store(gp==3?112.0f : gp==1?118.0f : (sideR>0.06?112.0f:118.0f));
                  // v3.3.21 anchored face numbers per class, any start:
                  // mastered TONE-0.5, dynamic TONE-0.4 (crest>19
                  // TONE-0.7), dark ballad TONE-0.7; WIDTH 0,
                  // PUNCH -1.2 all three.
                  if(masteredRB){ learnTarget[6].store(0.7f); learnTarget[7].store(112.0f); learnTarget[1].store(5.2f); }
                  else if(dynamicRB){ learnTarget[6].store(crestRaw>19.0?0.5f:0.8f); learnTarget[7].store(112.0f); learnTarget[1].store(5.2f); }
                  else if(darkBallad){ learnTarget[6].store(0.5f); learnTarget[7].store(112.0f); learnTarget[1].store(5.2f); }
                  else if(gp==1){ learnTarget[6].store(1.1f); learnTarget[7].store(118.0f); learnTarget[1].store(5.2f); } }
                learnTarget[8].store(2.8f); // WIDTH never narrows beat around vocal
                confidence.store(juce::jlimit(55.0f,97.0f,(float)(60+rmsIn*90)));
                // AUTO-DETECT: no preset picking. Song tells FINAL BOSS what it needs.
                // v3.3.16 SMART EAR (Gutta: slow R&B "Game On Me" read
                // GUTTA RADIO): light-low-end R&B must be recognised
                // BEFORE the bright-top RADIO rule steals it. A bright
                // top on a light-low song is R&B sheen, not radio;
                // RADIO now needs a full low end under the bright top.
                // Recognition only: LEARN targets/timer/DSP unchanged.
                int autoPreset = gpEarly; // v3.3.21 section-proof class genre
                learnAutoPreset.store(autoPreset);
                // Two-track workflow focus (goal): LEARN auto-detects the
                // GUTTA preset/numbers, but never moves him off his chosen
                // workflow. Home is 2-TRACK+VOX; a stereo file cannot
                // honestly prove it is stems/full-mix, so don't pretend.
                learnAutoProfile.store((int)get("profile"));
                // Producer report: store ONLY what was measured here.
                reportInLufs.store((float)inLufs); reportLowR.store((float)lowR);
                reportMudR.store((float)(learnMud/tot)); reportHighR.store((float)highR);
                reportSideR.store((float)(learnSide/(learnMidS+learnSide+1e-12)));
                reportPeak.store((float)learnPeak); reportPresetPick.store(-1);
                reportValid.store(true);
                learnApplyPending.store(true); // serviceLearn (message thread) flips to B
            }
        }
    }
}
void FinalBossProcessor::releaseResources(){ glueEnv=limEnv=transEnv=voxEnv=mudEnv=harshEnv=0; audioActive.store(false); }
void FinalBossProcessor::processBlockBypassed(juce::AudioBuffer<float>&,juce::MidiBuffer&){ audioActive.store(false); } // dry passes untouched, no silence/pop
juce::AudioProcessorEditor* FinalBossProcessor::createEditor(){ return new FinalBossEditor(*this); }
void FinalBossProcessor::getStateInformation (juce::MemoryBlock& d){
    auto state=apvts.copyState();
    state.setProperty("stateVersion",335,nullptr); // v3.3.23 stamp: pre-335 learned numbers must not ghost (Smoke chain)
    state.setProperty("learnState",learnState.load(),nullptr);
    state.setProperty("confidence",confidence.load(),nullptr);
    // LEARN-LOCK spot persists: a restored LEARNED session must roll
    // knobs back to HIS learned spot, never to factory defaults.
    for(int i=0;i<9;i++) state.setProperty("learnTarget"+juce::String(i),learnTarget[i].load(),nullptr);
    for(int i=0;i<9;i++) state.setProperty("knobUnlocked"+juce::String(i),knobUnlocked[i].load(),nullptr);
    state.setProperty("reportValid",reportValid.load(),nullptr);
    state.setProperty("reportPresetPick",reportPresetPick.load(),nullptr);
    state.setProperty("reportInLufs",reportInLufs.load(),nullptr);
    state.setProperty("reportLowR",reportLowR.load(),nullptr);
    state.setProperty("reportMudR",reportMudR.load(),nullptr);
    state.setProperty("reportHighR",reportHighR.load(),nullptr);
    state.setProperty("reportSideR",reportSideR.load(),nullptr);
    state.setProperty("reportPeak",reportPeak.load(),nullptr);
    state.setProperty("learnGainDb",learnGainDb.load(),nullptr);
    state.setProperty("reportAimDb",reportAimDb.load(),nullptr);
    state.setProperty("reportInIntDb",reportInIntDb.load(),nullptr);
    state.setProperty("learnDelivery",learnDelivery.load(),nullptr);
    if(auto xml=state.createXml()) copyXmlToBinary(*xml,d);
}
void FinalBossProcessor::setStateInformation (const void* data,int size){
    if(auto xml=getXmlFromBinary(data,size)){
        auto state=juce::ValueTree::fromXml(*xml);
        if(state.isValid()){
            // v3.2.8: legacy state (pre-stamp, e.g. v3.2.4 learned
            // TONE+0.4/WIDTH-12/PUSH+3.4) must NOT ghost into the new
            // build on insert: he saw old numbers on the new face.
            // Legacy = fresh zero/A/idle, re-LEARN anywhere in seconds.
            // Same-version saved LEARNED session still restores on B.
            if((int)state.getProperty("stateVersion",0)<335){
                const struct{const char* id;float v;} defs[]={
                  {"pocket",6.2f},{"punch",6.4f},{"weight",7.1f},{"color",4.5f},
                  {"push",5.2f},{"ceiling",-0.8f},{"preset",0},{"ab",0},
                  {"loudmatch",1},{"monitor",0},{"delivery",0},{"stempass",0},
                  {"tone",1.2f},{"width",112.0f},{"clip",2.8f},{"profile",0},
                  {"ceiloverride",0},{"taste",0.0f}};
                for(auto&d:defs) if(auto*par=apvts.getParameter(d.id))
                    par->setValueNotifyingHost(par->convertTo0to1(d.v));
                learnState.store(0); confidence.store(-1); learnGainDb.store(0);
                learnReady.store(false); learnApplyPending.store(false);
                learnStartPending.store(false); reportValid.store(false);
                reportPresetPick.store(-1);
                for(auto&u:knobUnlocked) u.store(false);
                learnTarget[0].store(6.2f);learnTarget[1].store(6.4f);
                learnTarget[2].store(7.1f);learnTarget[3].store(4.5f);
                learnTarget[4].store(5.2f);learnTarget[5].store(-0.8f);
                learnTarget[6].store(1.2f);learnTarget[7].store(112.0f);
                learnTarget[8].store(2.8f);
                return;
            }
            apvts.replaceState(state);
            int ls=(int)state.getProperty("learnState",0);
            learnState.store(ls==1?0:ls); // never restore stuck LISTENING
            // v3.1.4: a session saved mid-LISTEN must not come back
            // with B popped on by itself: interrupted listen = A.
            // (A saved LEARNED/B choice still restores as saved.)
            if(ls==1 && apvts.getRawParameterValue("ab")->load()>0.5f)
                if(auto*par=apvts.getParameter("ab")) par->setValueNotifyingHost(0.0f);
            learnReady.store(false); learnApplyPending.store(false); learnStartPending.store(false);
            confidence.store((float)state.getProperty("confidence",-1.0f));
            // Restore the LEARN-LOCK spot. Legacy session (saved before
            // targets were stored): adopt the saved knob positions as
            // the learned spot, so the lock never drags his saved
            // sound to factory defaults on reopen.
            const char* ids[9]={"pocket","punch","weight","color","push","ceiling","tone","width","clip"};
            for(int i=0;i<9;i++){
                auto key="learnTarget"+juce::String(i);
                if(state.hasProperty(key)) learnTarget[i].store((float)state.getProperty(key,learnTarget[i].load()));
                else if(learnState.load()==2) learnTarget[i].store(apvts.getRawParameterValue(ids[i])->load());
                knobUnlocked[i].store((bool)state.getProperty("knobUnlocked"+juce::String(i),false));
            }
            reportValid.store((bool)state.getProperty("reportValid",false));
            reportPresetPick.store((int)state.getProperty("reportPresetPick",-1));
            reportInLufs.store((float)state.getProperty("reportInLufs",-90.0f));
            reportLowR.store((float)state.getProperty("reportLowR",0.0f));
            reportMudR.store((float)state.getProperty("reportMudR",0.0f));
            reportHighR.store((float)state.getProperty("reportHighR",0.0f));
            reportSideR.store((float)state.getProperty("reportSideR",0.0f));
            reportPeak.store((float)state.getProperty("reportPeak",0.0f));
            learnGainDb.store((float)state.getProperty("learnGainDb",0.0f));
            trimInitGainDb=learnGainDb.load();
            reportAimDb.store((float)state.getProperty("reportAimDb",-12.0f));
            reportInIntDb.store((float)state.getProperty("reportInIntDb",-90.0f));
            learnDelivery.store((int)state.getProperty("learnDelivery",0)); }
    }
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){ return new FinalBossProcessor(); }
