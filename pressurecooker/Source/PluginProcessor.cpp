#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <cstdlib>
#include <cstdio>

static float sane (float x) { return std::isfinite (x) ? x : 0.0f; }

const char* GuttaPressureCookerProcessor::knobId (int k)
{ static const char* n[] = {"input","threshold","ratio","attack","release","knee","makeup","mix","taste"}; return n[k]; }
const char* GuttaPressureCookerProcessor::knobName (int k)
{ static const char* n[] = {"INPUT","THRESHOLD","RATIO","ATTACK","RELEASE","KNEE","MAKEUP","MIX","TASTE"}; return n[k]; }
const char* GuttaPressureCookerProcessor::presetName (int i)
{ static const char* n[] = {"AUTO","VOCAL","BEAT","BASS","MIX BUS"}; return n[juce::jlimit(0,4,i)]; }
const char* GuttaPressureCookerProcessor::soloWhy (int mode)
{
    // What SOLO hears for each move. Threshold/ratio/attack/release/knee
    // cannot sound alone with everything else neutral (ratio 1:1 = no
    // squeeze at all), so those solos use a fixed reference squeeze and
    // only the soloed knob moves - that is the honest way to hear it.
    static const char* n[] = {
        "full cook - every move together",
        "INPUT alone: trim + gain stage, no squeeze",
        "THRESHOLD alone: where it grabs (reference squeeze, only the line moves)",
        "RATIO alone: how hard it squeezes (reference line, only the hardness moves)",
        "ATTACK alone: catch speed (reference squeeze, only the catch moves)",
        "RELEASE alone: let-go speed (reference squeeze, only the let-go moves)",
        "KNEE alone: soft/hard grab (reference squeeze, only the knee moves)",
        "MAKEUP alone: level brought back, no squeeze",
        "MIX alone: dry + cooked blend, turn MIX to hear the blend move",
        "TASTE alone: seasoning only, no squeeze" };
    return n[juce::jlimit (0, 9, mode)];
}

juce::String GuttaPressureCookerProcessor::smartEarLine()
{
    return smartWords.isEmpty() ? juce::String() : " | " + smartWords;
}
void GuttaPressureCookerProcessor::clearSmart()
{
    smartGen.fetch_add (1); smartWorker.cancel();
    smartBpm = 0; smartAltBpm = 0; smartDisplayBpm = 0; smartKeyRoot = -1;
    smartBpmUnsure = smartMemberUnsure = smartKeyUnsure = true;
    smartReady = false; smartWords.clear(); lastTk = {};
    smartFeedStarted = false; smartFingerprintOk = false;
}
void GuttaPressureCookerProcessor::postSmartAnalyze()
{
    smartWorker.post (tempoEar.snapshot(), tempoEar.decimatedRate(), smartGen.load(), 0);
}
bool GuttaPressureCookerProcessor::pollSmart()
{
    gutta::TempoKey tk; int gen = 0, tag = 0;
    if (! smartWorker.takeResult (tk, gen, tag)) return false;
    if (gen != smartGen.load()) return false;
    applySmartTk (tk);
    return true;
}
void GuttaPressureCookerProcessor::applySmartTk (gutta::TempoKey tk)
{
    auto hs = gutta_hs::readTempo (smartFingerprintOk);
    tk = gutta::reconcileTempoKey (tk, hs, gutta_hs::nowSec(), "PRESSURE");
    if (tk.source == 0 && tk.valid)
        tk.displayBpm = gutta::lockDisplayBpm (smartDisplayBpm.load(), tk.bpm);
    lastTk = tk;
    if (tk.valid)
    {
        smartBpm = tk.bpm; smartAltBpm = tk.altBpm; smartBpmConf = tk.bpmConf;
        smartDisplayBpm = tk.displayBpm;
        smartKeyRoot = tk.keyUnsure ? -1 : tk.keyRoot; smartKeyMinor = tk.minor;
        smartKeyCorr = tk.keyCorr; smartKeyMargin = tk.keyMargin;
    }
    smartBpmUnsure = tk.bpmUnsure; smartMemberUnsure = tk.memberUnsure;
    smartKeyUnsure = tk.keyUnsure;
    smartWords = juce::String (tk.words());
    smartReady = true;
    if (learnState.load() == (int) LearnState::Learned && tk.valid)
    {
        juce::DynamicObject* obj = nullptr;
        auto v = gutta_hs::loadForPublish (obj);
        gutta_hs::setTempo (obj, tk, "PRESSURE");
        // If Pressure published pressureOrig solo, refresh its bpm.
        if (obj->hasProperty ("pressureOrig"))
            if (auto* po = obj->getProperty ("pressureOrig").getDynamicObject())
                if (po->getProperty ("src").toString() == "PRESSURE")
                    po->setProperty ("bpm", tk.bpm);
        gutta_hs::save (v);
        const juce::ScopedLock sl (teacherLock);
        int cut = teacher.indexOf (" | SMART EAR");
        juce::String base = cut >= 0 ? teacher.substring (0, cut) : teacher;
        teacher = base + smartEarLine();
    }
}
juce::AudioProcessorValueTreeState::ParameterLayout GuttaPressureCookerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto add = [&l] (const char* id, const char* name, NormalisableRange<float> r, float def)
    { l.add (std::make_unique<AudioParameterFloat> (ParameterID{id,1}, name, r, def)); };
    add ("input",     "INPUT",     { -12.0f, 12.0f, 0.1f }, 0.0f); // fresh zero
    add ("threshold", "THRESHOLD", { -40.0f, 0.0f, 0.1f }, 0.0f);
    auto ratioRange = NormalisableRange<float> (1.0f, 20.0f, 0.1f);
    ratioRange.setSkewForCentre (4.0f);
    add ("ratio", "RATIO", ratioRange, 1.0f);
    auto atkRange = NormalisableRange<float> (0.1f, 100.0f, 0.1f);
    atkRange.setSkewForCentre (10.0f);
    add ("attack", "ATTACK", atkRange, 0.1f);
    auto relRange = NormalisableRange<float> (10.0f, 1000.0f, 1.0f);
    relRange.setSkewForCentre (120.0f);
    add ("release", "RELEASE", relRange, 10.0f);
    add ("knee",   "KNEE",   { 0.0f, 24.0f, 0.1f }, 0.0f);
    add ("makeup", "MAKEUP", { -6.0f, 18.0f, 0.1f }, 0.0f);
    add ("mix",    "MIX",    { 0.0f, 100.0f, 1.0f }, 0.0f);
    add ("taste",  "TASTE",  { 0.0f, 10.0f, 0.1f }, 0.0f); // starts zero, LEARN never touches it
    l.add (std::make_unique<AudioParameterChoice> (ParameterID{"preset",1}, "PRESET",
        StringArray {"AUTO","VOCAL","BEAT","BASS","MIX BUS"}, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"ab",1}, "A/B (B=cooked)", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"learn",1}, "LEARN", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"gainmatch",1}, "GAIN MATCH", true));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"delta",1}, "HEAR SQUEEZE", false));
    // SOLO each function alone (v1.0.5): OFF = full cook (fresh state).
    l.add (std::make_unique<AudioParameterChoice> (ParameterID{"solo",1}, "SOLO",
        StringArray {"OFF","INPUT","THRESHOLD","RATIO","ATTACK","RELEASE","KNEE","MAKEUP","MIX","TASTE"}, 0));
    return l;
}

GuttaPressureCookerProcessor::GuttaPressureCookerProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
        .withInput  ("SIDECHAIN", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "GUTTA_DA_PRESSURE_COOKER", createLayout())
{
    pInput = apvts.getRawParameterValue ("input");
    pThr = apvts.getRawParameterValue ("threshold");
    pRatio = apvts.getRawParameterValue ("ratio");
    pAttack = apvts.getRawParameterValue ("attack");
    pRelease = apvts.getRawParameterValue ("release");
    pKnee = apvts.getRawParameterValue ("knee");
    pMakeup = apvts.getRawParameterValue ("makeup");
    pMix = apvts.getRawParameterValue ("mix");
    pTaste = apvts.getRawParameterValue ("taste");
    pPreset = apvts.getRawParameterValue ("preset");
    pAb = apvts.getRawParameterValue ("ab");
    pLearn = apvts.getRawParameterValue ("learn");
    pGainMatch = apvts.getRawParameterValue ("gainmatch");
    pDelta = apvts.getRawParameterValue ("delta");
    pSolo = apvts.getRawParameterValue ("solo");
    snapSmoothToParams();
    smartWorker.start ([this] { triggerAsyncUpdate(); });
}
GuttaPressureCookerProcessor::~GuttaPressureCookerProcessor() { smartWorker.stop(); cancelPendingUpdate(); stopTimer(); }

void GuttaPressureCookerProcessor::resetAllForTest()
{
    grSmoothDb = grStage1Db = detEnvSq = detEnvSqSolo = 0;
    for (int m = 0; m < 10; ++m) soloGrDb[m] = soloGrStage1Db[m] = 0;
    soloCur = soloPrev = soloMode(); soloCross = 1.0f;
    soloAmt = soloCur != 0 ? 1.0f : 0.0f;
    rmsIn = rmsOut = matchCompDb = 0; lowState = 0;
    autoPeakHoldDb = -60.0f; stageDb = 0.0f; stageSmoothDb = 0.0f;
    inEnv = outEnv = grEnv = 0;
    snapSmoothToParams();
    abFade = pAb->load() > 0.5f ? 1.0f : 0.0f;
    deltaFade = pDelta->load() > 0.5f ? 1.0f : 0.0f;
}
void GuttaPressureCookerProcessor::snapSmoothToParams()
{
    smInput = pInput->load(); smThr = pThr->load(); smRatio = pRatio->load();
    smAttack = pAttack->load(); smRelease = pRelease->load(); smKnee = pKnee->load();
    smMakeup = pMakeup->load(); smMix = pMix->load();
    inGainLin = juce::Decibels::decibelsToGain (smInput + stageSmoothDb);
    stageGainLin = juce::Decibels::decibelsToGain (stageSmoothDb);
    makeupGainLin = juce::Decibels::decibelsToGain (smMakeup);
    matchGainLin = juce::Decibels::decibelsToGain (matchCompDb);
}

bool GuttaPressureCookerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto mainIn = layouts.getMainInputChannelSet();
    auto mainOut = layouts.getMainOutputChannelSet();
    if (mainIn != mainOut) return false;
    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo()) return false;
    if (layouts.inputBuses.size() > 1)
    {
        auto sc = layouts.inputBuses[1];
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void GuttaPressureCookerProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate > 0 ? sampleRate : 44100.0;
    // RESTART STABILITY (v1.0.2): do NOT reset the squeeze, detector,
    // gain-match or A/B fade on restart - resetting them was the volume
    // swell / cut-in-out on every stop-start. They are all in dB or
    // unitless, so they stay truthful across sample rates too.
    if (! preparedOnce)
    {
        snapSmoothToParams();
        abFade = pAb->load() > 0.5f ? 1.0f : 0.0f;
        deltaFade = pDelta->load() > 0.5f ? 1.0f : 0.0f;
        soloCur = soloPrev = soloMode(); soloCross = 1.0f;
        soloAmt = soloCur != 0 ? 1.0f : 0.0f;
        preparedOnce = true;
    }
    tempoEar.prepare (sr);
    stageSmoothDb = stageDb.load(); // snap in the silence gap, no swell after restart
    inEnv = outEnv = grEnv = 0;     // meters only
    learnWasOn = false;             // LEARN param still on = clean re-listen
    if (learnState.load() == (int) LearnState::Learning)
        learnResetRequest = true;   // mid-LEARN restart: ears start clean
    setLatencySamples (0);
}
void GuttaPressureCookerProcessor::releaseResources()
{
    learnWasOn = false;
}

void GuttaPressureCookerProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 4, index);
    // Choosing ANY preset (same one mashed too) lines knobs to ZERO,
    // A/red waiting. Only LEARN sets them. TASTE is his, never touched.
    static const float zero[8] = {0,0,1,0.1f,10,0,0,0};
    for (int k = 0; k < NumKnobs - 1; ++k)
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (zero[k]));
    if (auto* par = apvts.getParameter ("preset"))
        par->setValueNotifyingHost (par->convertTo0to1 ((float) index));
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("delta")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("solo")) par->setValueNotifyingHost (0.0f); // preset waits full, zero/A/red
    learnWasOn = false;
    pendingFinish = false; pendingNoSignal = false; learnResetRequest = false; clearSmart();
    stopTimer(); gliding = false;
    learnState = (int) LearnState::Idle;
    learnProgress = 0.0f;
    pressureMarkFrac = 0.0f; pressureMarkLocked = false; markSettleSamples = 0; handshakeUsed = false;
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("GAIN STAGE first: peak sits about -12 (stage ")
            + juce::String (stageDb.load(), 1) + ") before any squeeze | "
            + presetName (index) + " waiting zero/A/red - hit LEARN, I slow-cook at least 40 seconds.";
}

void GuttaPressureCookerProcessor::zeroAll()
{
    // ZERO law: A/red/all zero INCLUDING TASTE, learned memory cleared,
    // stays zero. LEARN after ZERO is fresh - no instant B/old numbers.
    static const float zero[9] = {0,0,1,0.1f,10,0,0,0,0};
    for (int k = 0; k < NumKnobs; ++k)
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (zero[k]));
    for (const char* id : {"ab","learn","delta","solo"})
        if (auto* par = apvts.getParameter (id)) par->setValueNotifyingHost (0.0f);
    for (auto& s : sigs) s = LearnSig {};
    learnWasOn = false;
    pendingFinish = false; pendingNoSignal = false; learnResetRequest = false; clearSmart();
    stopTimer(); gliding = false;
    learnState = (int) LearnState::Idle;
    learnProgress = 0.0f;
    pressureMarkFrac = 0.0f; pressureMarkLocked = false; markSettleSamples = 0; handshakeUsed = false;
    const juce::ScopedLock sl (teacherLock);
    teacher = "ZERO: A original, LEARN red, every knob zero including TASTE, learned memory cleared. Hit LEARN to slow-cook fresh.";
}

void GuttaPressureCookerProcessor::resetLearnCounters()
{
    learnSignal = learnTotal = learnSumSq = learnLowSq = 0;
    learnPeak = 0; prevEnv = 0; prevSample = 0;
    learnTransients = 0; learnZeroCross = 0; learnArmed = true;
    learnDetEnvSq = 0;
    for (auto& b : detHist) b = 0;
    lowState = 0; lowStateR = 0; // reset ears: leftover state was lying
    tempoEar.resetForLearn(); smartFeedStarted = false; learnFrozen = false;
    learnPresetAtStart = juce::jlimit (0, 4, (int) pPreset->load());
    learnProgress = 0.0f;
    learnState = (int) LearnState::Learning;
}

void GuttaPressureCookerProcessor::startLearn()
{
    // Message thread (editor). Counters reset on the audio thread at the
    // next block so we never race the ears mid-sample.
    pendingFinish = false; pendingNoSignal = false;
    clearSmart();
    stopTimer(); gliding = false;
    learnResetRequest = true;
    learnProgress = 0.0f;
    pressureMarkFrac = 0.0f; pressureMarkLocked = false; markSettleSamples = 0; // new cook, new mark
    learnState = (int) LearnState::Learning;
    const juce::ScopedLock sl (teacherLock);
    teacher = "GAIN STAGE first, then SLOW COOKING... play at least 40 seconds, turtle pace, start or middle on the hard part, I'm reading the pressure.";
}

void GuttaPressureCookerProcessor::handleAsyncUpdate()
{
    // Message thread: all the allocating / host-notifying LEARN work
    // lives here, never on the audio thread (that was a dropout/cut).
    if (isNonRealtime()) return; // bounce freeze: pending stays, realtime retriggers
    pollSmart();
    if (pendingFinish.exchange (false)) { finishLearn(); return; }
    if (pendingNoSignal.exchange (false))
    {
        learnState = (int) LearnState::NoSignal;
        if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
        learnWasOn = false;
        const juce::ScopedLock sl (teacherLock);
        teacher = "NO SIGNAL - play the track, then LEARN again.";
        return;
    }
    if (pendingTeacherStart.exchange (false)
        && learnState.load() == (int) LearnState::Learning)
    {
        const juce::ScopedLock sl (teacherLock);
        teacher = "GAIN STAGE first, then SLOW COOKING... play at least 40 seconds, turtle pace, start or middle on the hard part, I'm reading the pressure.";
    }
}


// WHY EACH MOVE (v1.0.5): not just what changed - why, tied to the
// learned numbers and the range each knob lives in. No EQ here, so
// every number carries its unit + range instead.
static juce::String buildTeacherLine (const float set[8], float peakDb, float stage,
                                      int src, float crest, float estGr)
{
    auto fmt = [] (float v, int dec = 1)
    { return (v >= 0 ? "+" : "") + juce::String (v, dec); };
    auto kneeWord = set[5] >= 10 ? "SOFT" : set[5] >= 3 ? "MED" : "HARD";
    juce::String line =
        "SLOW COOKED 40 seconds, I HEARD "
        + juce::String (GuttaPressureCookerProcessor::presetName (src))
        + " - gentle squeeze about " + juce::String (estGr, 1) + " dB. Step by step, what + why right then: "
        "STEP 1 GAIN STAGED: peak " + juce::String (peakDb, 1) + " dB pulled "
        + fmt (stage) + " dB to about -12 first. GAIN STAGE why: peak " + juce::String (peakDb, 1) + " dB was "
        + (peakDb > -9.0f ? "too hot, it would slam the squeeze and lie about loudness"
           : peakDb < -18.0f ? "too quiet, the squeeze would barely reach it" : "close, it just needed lining up")
        + ", so stage " + fmt (stage) + " dB puts the peak about -12 before anything squeezes - same starting line every song. "
        "NEXT STEP 2 INPUT " + fmt (set[0]) + " dB (range -12 to +12 dB) why: left at zero because gain stage already set the level; extra trim here would push it back into the squeeze or starve it. Your trim, your hand. "
        "NEXT STEP 3 THRESHOLD " + juce::String (set[1], 1) + " dB (range -40 to 0 dB) why: threshold = where it grabs. The line sits at the staged body (about "
        + juce::String (set[1] - 1.0f, 1) + " dB), so the loud body over the line gets caught and the quiet tails under it pass clean. Buried lower it would squash everything; higher it would miss the body. "
        "NEXT STEP 4 RATIO " + juce::String (set[2], 1) + ":1 (range 1:1 to 20:1) why: ratio = how hard it squeezes. Peaks ran "
        + juce::String (crest, 1) + " dB over the body ("
        + (crest > 14.0f ? "wild" : crest > 9.0f ? "lively" : "steady")
        + "), so for every " + juce::String (set[2], 1) + " dB over the line only 1 dB gets past - "
        + (set[2] >= 3.0f ? "firm enough to tame those peaks" : "gentle, it only levels, never flattens") + ". "
        "NEXT STEP 5 ATTACK " + juce::String (set[3], 0) + "ms (range 0.1 to 100ms) why: attack is catch speed. It waits "
        + juce::String (set[3], 0) + "ms so the punch/front of the sound gets through before the squeeze closes; faster would flatten the hit, slower would let peaks overshoot. "
        "NEXT STEP 6 RELEASE " + juce::String (set[4], 0) + "ms (range 10 to 1000ms, LEARN cap 220ms) why: release is let-go speed. "
        + juce::String (set[4], 0) + "ms lets go in time between words and hits"
        + (set[4] >= 220.0f ? " - it hit the 220 cap, any slower holds the squeeze too long and pumps" : ", no pumping, no holding on too long") + ". "
        "NEXT STEP 7 KNEE " + kneeWord + " " + juce::String (set[5], 0) + " dB (range 0 to 24 dB) why: the grab eases in over "
        + juce::String (set[5], 0) + " dB around the threshold (about "
        + juce::String (set[1] - set[5] * 0.5f, 0) + " to " + juce::String (set[1] + set[5] * 0.5f, 0)
        + " dB) instead of switching on hard, so you hear smooth, not obvious. "
        "NEXT STEP 8 MAKEUP " + fmt (set[6]) + " dB (range -6 to +18 dB) why: it brings back about the "
        + juce::String (estGr, 1) + " dB the squeeze took, no more - makeup is not a loudness cheat, gain-match keeps A/B the same loudness so your ear judges the squeeze. "
        "NEXT STEP 9 MIX " + juce::String (set[7], 0) + "% (range 0 to 100%) why: full cooked, so you hear the whole lesson; blending dry back in (parallel) is your hand after, double-tap MIX to taste it. "
        "NEXT STEP 10 RULES: gain stage -12 first, threshold grabs, ratio squeezes, attack punch, "
        "release no pumping, knee smooth, makeup back, mix parallel, gain-match honest A/B, "
        "2-4dB cooking, way more overcooked. "
        "SOLO under any knob hears that move alone. "
        "TASTE starts at zero and stays yours - LEARN never touches it. "
        "Double-click any knob to take control.";
    return line;
}

// BUNDLE HAND-TO-HAND pressureOrig (v1.0.11 bench, own plugins only,
// local temp file, no audio leaves machine): the ORIGINAL song's
// dynamics, published by whoever hears the song first (Rescue in the
// chain - integrator publishes these same fields from its capture -
// or Pressure itself solo/first). Pressure downstream, hearing the
// Rescue/Precise-cooked waveform, computes the lesson from the
// original dynamics so chain numbers = solo numbers honestly (same
// law as Precise origRel, Boss genre). Fresh <6h (v1.0.14 session window) + fingerprint
// (crest/low/zcr/bpm, all gain-invariant) guards wrong-song/stale use.
// Absent/stale/mismatched = audio-only read exactly as before.
static juce::File pressureHandshakeFile()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory)
               .getChildFile ("gutta-bundle-handshake.json");
}
static bool dynFingerprintMatch (float crestA, float lowA, float zcrA, float bpmA,
                                 float crestB, float lowB, float zcrB, float bpmB)
{
    if (std::abs (crestA - crestB) > 3.5f) return false;
    if (std::abs (lowA - lowB) > 0.20f) return false;
    if (zcrA > 0.001f && zcrB > 0.001f
        && std::abs (std::log (zcrA / zcrB)) > 0.45f) return false;
    if (bpmA > 20.0f && bpmB > 20.0f && std::abs (bpmA - bpmB) > 3.0f
        && std::abs (bpmA - 2.0f * bpmB) > 3.0f
        && std::abs (2.0f * bpmA - bpmB) > 3.0f) return false;
    return true;
}
GuttaPressureCookerProcessor::OrigDyn
GuttaPressureCookerProcessor::consumePressureOrig (float crest, float lowRatio,
                                                   float zcr, float bpm)
{
    OrigDyn o;
    auto f = pressureHandshakeFile();
    if (! f.existsAsFile()) return o;
    auto v = juce::JSON::parse (f.loadFileAsString());
    if (! v.isObject()) return o;
    double now = juce::Time::currentTimeMillis() / 1000.0;
    double ts = (double) v.getProperty ("pressureTs", 0.0);
    if (ts <= 0 || now - ts > 21600.0 /* v1.0.14 6h */ || now - ts < -60.0) return o;
    auto* po = v.getProperty ("pressureOrig", {}).getDynamicObject();
    if (po == nullptr) return o;
    o.crest = sane ((float) (double) po->getProperty ("crest"));
    o.lowRatio = sane ((float) (double) po->getProperty ("lowRatio"));
    o.zcr = sane ((float) (double) po->getProperty ("zcr"));
    o.transPerSec = sane ((float) (double) po->getProperty ("transPerSec"));
    o.detP95Staged = sane ((float) (double) po->getProperty ("detP95Staged"));
    o.peakDb = sane ((float) (double) po->getProperty ("peakDb"));
    o.rmsDb = sane ((float) (double) po->getProperty ("rmsDb"));
    o.bpm = sane ((float) (double) po->getProperty ("bpm"));
    o.src = juce::jlimit (1, 4, (int) po->getProperty ("src"));
    if (o.crest < 1.0f || o.crest > 40.0f) return OrigDyn {};
    if (! dynFingerprintMatch (crest, lowRatio, zcr, bpm,
                               o.crest, o.lowRatio, o.zcr, o.bpm))
        return OrigDyn {};
    o.valid = true;
    return o;
}
void GuttaPressureCookerProcessor::publishPressureOrig (const OrigDyn& o)
{
    // Only publish as ORIGINAL when no upstream cooked-song read is in
    // the file: chain audio published as "original" would poison the
    // set. Solo/first (absent/stale file, no origRel/preciseRel) only.
    auto f = pressureHandshakeFile();
    juce::var v;
    if (f.existsAsFile()) v = juce::JSON::parse (f.loadFileAsString());
    auto* obj = v.isObject() ? v.getDynamicObject() : nullptr;
    double now = juce::Time::currentTimeMillis() / 1000.0;
    if (obj != nullptr)
    {
        double ts = obj->hasProperty ("ts") ? (double) obj->getProperty ("ts") : 0.0;
        bool fresh = ts > 0 && now - ts <= 21600.0 /* v1.0.14 6h */ && now - ts >= -60.0;
        if (fresh && (obj->hasProperty ("origRel") || obj->hasProperty ("preciseRel")))
            return; // upstream already cooked this song; not ours to call original
    }
    else
    {
        v = juce::var (new juce::DynamicObject());
        obj = v.getDynamicObject();
        obj->setProperty ("v", 1);
        obj->setProperty ("ts", now);
        obj->setProperty ("genre", "UNKNOWN"); // Pressure reads no genre; never fake one
        obj->setProperty ("src", "PRESSURE");
    }
    auto* po = new juce::DynamicObject();
    po->setProperty ("crest", (double) o.crest);
    po->setProperty ("lowRatio", (double) o.lowRatio);
    po->setProperty ("zcr", (double) o.zcr);
    po->setProperty ("transPerSec", (double) o.transPerSec);
    po->setProperty ("detP95Staged", (double) o.detP95Staged);
    po->setProperty ("peakDb", (double) o.peakDb);
    po->setProperty ("rmsDb", (double) o.rmsDb);
    po->setProperty ("bpm", (double) o.bpm);
    po->setProperty ("src", o.src);
    obj->setProperty ("pressureOrig", juce::var (po));
    obj->setProperty ("pressureTs", now);
    f.replaceWithText (juce::JSON::toString (v));
}

void GuttaPressureCookerProcessor::finishLearn()
{
    double n = juce::jmax (1.0, learnSignal);
    float rmsDb  = (float) (10.0 * std::log10 (learnSumSq / n + 1e-12));
    float peakDb = juce::Decibels::gainToDecibels (learnPeak, -60.0f);
    float crest  = peakDb - rmsDb;
    float lowRatio = (float) (learnLowSq / juce::jmax (1e-12, learnSumSq));
    float transPerSec = (float) (learnTransients / juce::jmax (0.1, n / sr));

    // Smart ears: what is this? v1.0.6 HOT FULL-MIX LAW FIRST: a hot,
    // low-heavy finished song (Smoke That: peak 0, crest 15, low 0.61)
    // is a MIX BUS, never BASS - bass-only is quieter-crest/low alone.
    int src = 1; // VOCAL
    // v1.0.7 DYNAMIC FULL-MIX LAW: cooked chain (Rescue+Precise in
    // front) Stay intro crest ~21, low ~0.30, broadband vocal
    // (zero-cross rate high), few transients - a full mix breathing,
    // NOT a beat. Beat alone is low/narrowband (low zcr). Anchor
    // before BEAT so chain order never throws the read off.
    float zcr = (float) (learnZeroCross / juce::jmax (1.0, n));
    learnCrestDb = crest; learnLowRatio = lowRatio;
    learnZcr = zcr; learnTransPerSec = transPerSec;
    // v1.0.8 bench GAIN-INVARIANT MIX BUS LAW: old gate needed
    // peak>=-6, so Smoke at -6/-12 staging (or behind Precise,
    // peak -2.7 crest>17 low>0.55) read BASS with BASS numbers.
    // Song TYPE must not change with the fader: crest/low/zcr/
    // transients only, all gain-invariant. Broadband (zcr) full
    // mix vs narrowband bass-only (zcr near zero, crest ~3).
    // v1.0.10 bench CHAIN BASS-FLIP LAW: behind Rescue>Precise the
    // low share rises (Bounce .54->.72, Rise .75->.80) and crest
    // crosses cliff gates, but zcr stays broadband (.045-.098).
    // True bass-only zcr ~.002-.0045. Broadband+low-heavy = full
    // mix, never BASS; transients don't separate mix from bass.
    bool dynamicFullMix = crest > 16.0f && crest <= 26.0f
                       && lowRatio >= 0.12f && lowRatio <= 0.88f
                       && zcr > 0.006f;
    bool steadyFullMix = crest >= 7.0f && crest <= 17.0f
                       && lowRatio > 0.40f && zcr > 0.006f;
    bool broadbandLowMix = zcr > 0.02f && crest >= 7.0f && lowRatio > 0.55f;
    if (dynamicFullMix || steadyFullMix || broadbandLowMix) src = 4; // MIX BUS
    else if (lowRatio > 0.55f) src = 3;                              // BASS
    else if (crest > 12.0f || transPerSec > 4.0f) src = 2;      // BEAT
    else if (crest < 7.0f && lowRatio > 0.25f && zcr > 0.006f) src = 4; // steady MIX BUS, gain-invariant
    // PRESET LAW: flavor only; source/numbers always read from song, preset never overrides
    detectedSource = src;
    postSmartAnalyze(); // worker V3; bpm fingerprint term optional (0 = skip)
    // Repeat LEARN same song: exact same numbers. v1.0.11 fingerprint
    // is gain/chain-invariant (crest/low/zcr/bpm): solo->chain and
    // 0/-12 staging hold the set; peak term dropped (peak moves with
    // gain and upstream EQ - that was the makeup/thr variance).
    // Stage always re-read from the audio actually in front of us.
    {
        auto& s = sigs[0]; // one song signature, every flavor
        if (s.valid && dynFingerprintMatch (crest, lowRatio, zcr, smartBpm.load(),
                                            s.crest, s.lowRatio, s.zcr, s.bpm))
        {
            float stageNow = std::round (juce::jlimit (-18.0f, 18.0f, -12.0f - peakDb) * 10.0f) / 10.0f;
            learnedEstGr = juce::jmax (0.0f, s.set[6]);
            handshakeUsed = false;
            startNumberGlide (s.set); // numbers count gradual, land exact same
            stageDb = stageNow; learnPeakDb = peakDb; detectedSource = s.src;
            if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
            if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
            learnWasOn = false; learnProgress = 1.0f;
            learnState = (int) LearnState::Learned;
            if (auto* par = apvts.getParameter ("solo")) par->setValueNotifyingHost (0.0f);
            const juce::ScopedLock sl (teacherLock);
            teacher = buildTeacherLine (s.set, peakDb, stageNow, s.src, s.crest,
                                        juce::jmax (0.0f, s.set[6]))
                    + smartEarLine()
                    + " | LEARN AGAIN: same song, same numbers held.";
            return;
        }
    }
    // Hand-to-hand: original-song dynamics from the set, if fresh and
    // fingerprint-matched. Lesson features (crest/det/trans/src) then
    // read the ORIGINAL song; gain stage still reads the chain audio.
    OrigDyn orig = consumePressureOrig (crest, lowRatio, zcr, smartBpm.load());
    smartFingerprintOk = orig.valid;
    handshakeUsed = orig.valid;
    const float crestL = orig.valid ? orig.crest : crest;
    const float transL = orig.valid ? orig.transPerSec : transPerSec;
    if (orig.valid) { src = orig.src; detectedSource = src; }
    // 1 GAIN STAGE first (top lesson): peak to about -12 under the hood.
    float stage = std::round (juce::jlimit (-18.0f, 18.0f, -12.0f - peakDb) * 10.0f) / 10.0f;
    stageDb = stage; learnPeakDb = peakDb;
    float input = 0.0f; // INPUT knob = your trim after staging
    // SLOW COOK numbers (v1.0.2): gentler than v1.0.1 everywhere it
    // grabbed too fast - threshold sits higher, ratio lower, attack
    // slower so the punch breathes, release longer so no pumping,
    // knee softer, makeup capped so it never overcooks.
    // Detector histogram -> staged percentiles (v1.0.6 truthful ears).
    auto detPctl = [this, stage] (float q) -> float
    {
        // v1.0.11: interpolate inside the 0.5 dB bin. Bin-edge return
        // made detP95 hop 0.5 dB on tiny upstream/gain shifts, and
        // makeup (0.40 x det overshoot) hopped 0.2 with it.
        long total = 0; for (auto b : detHist) total += b;
        if (total == 0) return -40.0f;
        double want = q * (double) total; long acc = 0;
        for (int i = 0; i < 161; ++i)
        {
            if (acc + detHist[i] >= want)
            {
                double frac = detHist[i] > 0
                    ? juce::jlimit (0.0, 1.0, (want - (double) acc) / (double) detHist[i])
                    : 0.0;
                return -80.0f + 0.5f * (float) i - 0.25f + 0.5f * (float) frac + stage;
            }
            acc += detHist[i];
        }
        return stage;
    };
    float detP95 = orig.valid ? orig.detP95Staged : detPctl (0.95f);
    learnDetP95Staged = detP95;
    // 2 threshold where it grabs: MIX BUS line sits 7 dB under the
    // staged peak (only the loudest glue gets caught, Smoke -19);
    // others at the staged body, not buried under it.
    // Dynamic full mix (crest>17) sits 1dB deeper: Stay -20, Smoke -19.
    float mixDrop = 7.0f + juce::jlimit (0.0f, 1.0f, (crestL - 17.0f) / 4.0f);
    // With hand-to-hand original dynamics the line sits under the
    // ORIGINAL staged peak (peak + rounded stage, exactly as solo
    // computed it - Rise thr -19.7, not -19.6 from a nominal -12).
    float origStage = std::round (juce::jlimit (-18.0f, 18.0f, -12.0f - orig.peakDb) * 10.0f) / 10.0f;
    float stagedPeakL = orig.valid ? orig.peakDb + origStage : peakDb + stage;
    float stagedRmsL = orig.valid ? orig.rmsDb + origStage
                                  : rmsDb + stage;
    float thr = src == 4 ? juce::jlimit (-32.0f, -8.0f, stagedPeakL - mixDrop)
                         : juce::jlimit (-32.0f, -8.0f, stagedRmsL + 1.0f);
    // 3 ratio how hard, by how wild the peaks are.
    float ratio = src == 4 ? 2.0f : src == 3 ? 3.0f : crestL > 14.0f ? 3.5f : 2.5f;
    // 4/5 attack lets punch through, release in time with the song.
    float attack  = src == 2 ? 50.0f : src == 3 ? 45.0f : src == 4 ? 45.0f : 35.0f; // MIX 45: punch breathes
    // v1.0.3 TIMER FIX: learned RELEASE capped at 220ms for every source.
    // 340ms (his LUNA bass read) held the squeeze too long / too slow to
    // let go between words and hits; 220 lets go in time, no pumping.
    // The RELEASE knob itself still goes to 1000ms by hand - cap is LEARN only.
    float release = src == 4 ? 200.0f // MIX BUS deliberate 200, lets go between hits
                  : juce::jmin (220.0f, src == 3 ? 340.0f
                  : juce::jlimit (180.0f, 420.0f, 320.0f - transL * 14.0f));
    float knee = src == 2 ? 10.0f : src == 3 ? 14.0f : src == 4 ? 18.0f : 16.0f;
    // 7 makeup brings back about what the squeeze took. MIX BUS from
    // the measured detector: half the p95 overshoot (Smoke +1.2),
    // capped +2 so a finished master never gets cooked twice.
    // Dynamic mix detector sits under thr (quiet intro) yet glue
    // still takes ~1.5: crest floor, det law wins when hotter (Smoke).
    // 0.38 (was 0.40 on bin-edge detP95): recalibrated for the
    // interpolated percentile so solo supposed sets hold exact
    // (Smoke +1.2, Christmas +1.0) while bin hops are gone.
    float estGr = src == 4 ? juce::jlimit (0.0f, 2.0f, juce::jmax (
                        0.38f * juce::jmax (0.0f, detP95 - thr),
                        0.215f * juce::jmax (0.0f, crestL - 14.0f)))
                  : juce::jlimit (0.0f, 5.0f,
                        (stagedPeakL - thr) * (1.0f - 1.0f / ratio) * 0.45f);
    float makeup = std::round (juce::jmin (estGr, src == 4 ? 2.0f : 4.5f) * 10.0f) / 10.0f;
    float mix = 100.0f; // v1.0.3: learned MIX always 100, never 90/80/65 - full cook, parallel is his hand

    if (std::getenv ("GUTTA_TRACE")) fprintf (stderr, "TRACE PRESSURE src=%d crest=%.2f crestL=%.2f hs=%d peak=%.2f rms=%.2f low=%.3f zcr=%.4f trans=%.2f detP95=%.2f thr=%.3f estGr=%.4f makeup=%.2f\n", src, crest, crestL, (int) orig.valid, peakDb, rmsDb, lowRatio, zcr, transPerSec, detP95, thr, estGr, makeup);
    float set[NumKnobs - 1] = { input, thr, ratio, attack, release, knee, makeup, mix }; // TASTE untouched by LEARN
    for (int k = 0; k < NumKnobs - 1; ++k)
        set[k] = std::round (set[k] * 10.0f) / 10.0f;
    set[3] = std::round (set[3]); set[4] = std::round (set[4]);
    set[7] = std::round (set[7]); // integer knobs: teacher numbers = knob numbers exact
    startNumberGlide (set); // gradual numbers, turtle landing
    learnedEstGr = estGr;
    juce::String line = buildTeacherLine (set, peakDb, stage, src, crestL, estGr) + smartEarLine()
        + (orig.valid ? " | HAND TO HAND: the set told me the original song dynamics, numbers sit solo-right in the chain." : "");
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("solo")) par->setValueNotifyingHost (0.0f); // lesson heard full
    learnWasOn = false;
    learnProgress = 1.0f;
    learnState = (int) LearnState::Learned;
    {
        // Signature stores the LESSON (original) dynamics so a repeat
        // LEARN in chain/at another gain fingerprint-matches the set.
        LearnSig s; s.valid = true; s.peakDb = peakDb; s.stage = stage;
        s.crest = crestL; s.lowRatio = orig.valid ? orig.lowRatio : lowRatio;
        s.transPerSec = transL; s.zcr = orig.valid ? orig.zcr : zcr;
        s.bpm = orig.valid && orig.bpm > 20.0f ? orig.bpm : smartBpm.load();
        s.src = src; s.teacher = line;
        for (int k = 0; k < NumKnobs - 1; ++k) s.set[k] = set[k];
        sigs[0] = s;
    }
    if (! orig.valid)
    {
        // Heard the song ourselves: hand the original dynamics to the
        // set (publish guards against calling chain audio original).
        OrigDyn o; o.valid = true; o.crest = crest; o.lowRatio = lowRatio;
        o.zcr = zcr; o.transPerSec = transPerSec; o.detP95Staged = detP95;
        o.peakDb = peakDb; o.rmsDb = rmsDb; o.bpm = smartBpm.load(); o.src = src;
        publishPressureOrig (o);
    }
    const juce::ScopedLock sl (teacherLock);
    teacher = line;
}


void GuttaPressureCookerProcessor::startNumberGlide (const float target[8])
{
    // Message thread only. Knob numbers count gradual to the lesson
    // over 1.6s ease-in-out, landing exact. TASTE never in the glide.
    // EVERY LEARN animates the red line/knobs from the zero waiting
    // positions, repeat LEARN included - gliding from current (=target
    // on a repeat) meant the line lit once then never moved again.
    static const float zero[8] = {0,0,1,0.1f,10,0,0,0};
    for (int k = 0; k < NumKnobs - 1; ++k)
    {
        glideFrom[k] = zero[k];
        glideTo[k] = target[k];
        learnedTarget[k] = target[k]; // exact home for editor snapback
    learnedTargetValid = true;
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (zero[k]));
    }
    glideStep = 0; glideStartMs = juce::Time::getMillisecondCounterHiRes();
    gliding = true;
    startTimer (40);
}
void GuttaPressureCookerProcessor::timerCallback()
{
    ++glideStep;
    // v1.0.10 bench EXACT LANDING under load: glide by elapsed
    // time, not callback count. Slow CPU/LUNA coalesced 40ms
    // ticks and knobs held undershoot (Stay solo thr-19.7
    // atk44.3 rel197 knee17.7 mix98; live Day all under).
    float t = (float) juce::jlimit (0.0, 1.0,
        (juce::Time::getMillisecondCounterHiRes() - glideStartMs) / 1600.0);
    float e = t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t); // smoothstep
    for (int k = 0; k < NumKnobs - 1; ++k)
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (
                glideFrom[k] + (glideTo[k] - glideFrom[k]) * e));
    if (t >= 1.0f)
    {
        // Land EXACT on the taught numbers, then red mark settles
        // for 2s of play and locks where it settled.
        for (int k = 0; k < NumKnobs - 1; ++k)
            if (auto* par = apvts.getParameter (knobId (k)))
                par->setValueNotifyingHost (par->convertTo0to1 (glideTo[k]));
        stopTimer(); gliding = false;
        pressureMarkLocked = false;
        // Red line is IN from the lesson itself (est. squeeze),
        // live settle can only raise it to where it truly lands.
        pressureMarkFrac = juce::jmax (pressureMarkFrac.load(),
            juce::jlimit (0.0f, 1.0f, learnedEstGr.load() / 12.0f));
        markSettleSamples = (long) (4.0 * sr); // programme samples only
    }
}

juce::String GuttaPressureCookerProcessor::teacherLine()
{
    const juce::ScopedLock sl (teacherLock);
    return teacher;
}

void GuttaPressureCookerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    auto mainBus = getBusBuffer (buffer, true, 0);
    const int n = mainBus.getNumSamples();
    const int chs = juce::jmin (2, mainBus.getNumChannels());
    if (n == 0 || chs == 0) return;

    // Bounce freeze: offline render never flips LEARN mid-bounce.
    const bool offline = isNonRealtime();
    bool learnOn = pLearn->load() > 0.5f && ! offline;
    if (! offline && learnResetRequest.exchange (false)) resetLearnCounters();
    else if (learnOn && ! learnWasOn)
    {
        resetLearnCounters();
        pendingTeacherStart = true;
        triggerAsyncUpdate(); // teacher text on message thread, no lock here
    }
    learnWasOn = learnOn;
    if ((pendingFinish.load() || pendingNoSignal.load()) && ! isNonRealtime())
        triggerAsyncUpdate();
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            int64_t p = pos->getTimeInSamples().orFallback (INT64_MIN);
            if (! pos->getIsPlaying()) wasStopped = true;
            else {
                if (wasStopped && learnState.load() == (int) LearnState::Learning
                    && lastPlayPos != INT64_MIN && p < lastPlayPos - (int64_t) (2.0 * sr))
                    learnResetRequest = true;
                wasStopped = false;
            }
            if (p != INT64_MIN) lastPlayPos = p;
        }
    bool learning = learnState.load() == (int) LearnState::Learning
                    && ! pendingFinish.load() && ! pendingNoSignal.load()
                    && ! learnFrozen.load() && ! offline;
    if (learning)
    {
        float pk = 0;
        for (int cc = 0; cc < chs; ++cc)
            pk = juce::jmax (pk, std::abs (sane (mainBus.getMagnitude (cc, 0, n))));
        if (pk > 1.0e-6f) smartFeedStarted = true;
        if (smartFeedStarted.load())
            tempoEar.feedBlock (mainBus.getReadPointer (0),
                                chs > 1 ? mainBus.getReadPointer (1) : nullptr, n);
    }

    // Detector source: sidechain ear if hooked up, else the track itself.
    const float* scData[2] = { nullptr, nullptr };
    int scChs = 0;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        scChs = juce::jmin (2, sc.getNumChannels());
        for (int c = 0; c < scChs; ++c) scData[c] = sc.getReadPointer (c);
    }

    // Parameter targets: every knob/LEARN change glides PER SAMPLE
    // (~40ms) inside the loop - block-step gain changes were pops.
    const float tgtInput = sane (pInput->load()), tgtThr = sane (pThr->load());
    const float tgtRatio = sane (pRatio->load()), tgtAttack = sane (pAttack->load());
    const float tgtRelease = sane (pRelease->load()), tgtKnee = sane (pKnee->load());
    const float tgtMakeup = sane (pMakeup->load()), tgtMix = sane (pMix->load());
    const float smCoef = 1.0f - std::exp (-1.0f / (0.040f * (float) sr));
    const float gainCoef = 1.0f - std::exp (-1.0f / (0.030f * (float) sr));
    const float taste = sane (pTaste->load()) / 10.0f; // 0 = clean, his hand only
    const bool cooked = pAb->load() > 0.5f;
    const bool gainMatch = pGainMatch->load() > 0.5f;
    const bool delta = pDelta->load() > 0.5f;
    // SOLO switch (v1.0.5): crossfade prev->cur over ~80ms, incoming
    // GR inherits outgoing GR - switching solo can never pop/cut.
    const int soloTarget = soloMode();
    if (soloTarget != soloCur)
    {
        soloPrev = soloCur; soloCur = soloTarget; soloCross = 0.0f;
        if (soloCur != 0)
        {
            soloGrDb[soloCur] = soloPrev == 0 ? grSmoothDb : soloGrDb[soloPrev];
            soloGrStage1Db[soloCur] = soloPrev == 0 ? grStage1Db : soloGrStage1Db[soloPrev];
        }
    }
    // AUTO GAIN-STAGE when put in: peak hold -> about -12, B only.
    // After LEARN the learned stage holds exact. A untouched.
    // SLOW (v1.0.2): peak hold barely decays, stage target only moves
    // in half-dB steps, and the stage itself glides rate-limited -
    // a new loud peak can no longer yank the whole track down (cut).
    if (learnState.load() != (int) LearnState::Learned)
    {
        float rawPeak = 0;
        for (int c = 0; c < chs; ++c) rawPeak = juce::jmax (rawPeak, mainBus.getMagnitude (c, 0, n));
        if (std::isfinite (rawPeak) && rawPeak > 0.003f)
        {
            float peakDb = juce::Decibels::gainToDecibels (rawPeak, -60.0f);
            autoPeakHoldDb = juce::jmax (peakDb, autoPeakHoldDb - 0.05f * (float) n / (float) sr);
            float candidate = std::round (juce::jlimit (-18.0f, 18.0f, -12.0f - autoPeakHoldDb) * 10.0f) / 10.0f;
            if (std::abs (candidate - stageDb.load()) > 0.5f)
                stageDb = candidate;
        }
    }
    {
        float c = 1.0f - std::exp (-(float) n / (0.9f * (float) sr));
        float step = c * (stageDb.load() - stageSmoothDb);
        float maxStep = (step < 0 ? 6.0f : 3.0f) * (float) n / (float) sr; // dB/sec cap
        stageSmoothDb = sane (stageSmoothDb + juce::jlimit (-maxStep, maxStep, step));
    }
    const float inGainTgt = juce::Decibels::decibelsToGain (tgtInput + stageSmoothDb);
    const float makeupGainTgt = juce::Decibels::decibelsToGain (tgtMakeup);
    const float matchGainTgt = juce::Decibels::decibelsToGain (matchCompDb);
    const float stageGainTgt = juce::Decibels::decibelsToGain (stageSmoothDb);
    const float soloCoef = 1.0f - std::exp (-1.0f / (0.08f * (float) sr)); // solo crossfade
    const float ceil = juce::Decibels::decibelsToGain (-1.0f);
    const float detAtk = 1.0f - std::exp (-1.0f / (0.008f * (float) sr));  // detector ear
    const float detRel = 1.0f - std::exp (-1.0f / (0.040f * (float) sr));
    const float abCoef = 1.0f - std::exp (-1.0f / (0.25f * (float) sr));   // A/B fade
    const float deltaCoef = 1.0f - std::exp (-1.0f / (0.05f * (float) sr));
    float blockPeakIn = 0, blockPeakOut = 0;
    double sumIn = 0, sumOut = 0;

    for (int i = 0; i < n; ++i)
    {
        smInput += smCoef * (tgtInput - smInput);
        smThr += smCoef * (tgtThr - smThr);
        smRatio += smCoef * (tgtRatio - smRatio);
        smAttack += smCoef * (tgtAttack - smAttack);
        smRelease += smCoef * (tgtRelease - smRelease);
        smKnee += smCoef * (tgtKnee - smKnee);
        smMakeup += smCoef * (tgtMakeup - smMakeup);
        smMix += smCoef * (tgtMix - smMix);
        inGainLin += gainCoef * (inGainTgt - inGainLin);
        makeupGainLin += gainCoef * (makeupGainTgt - makeupGainLin);
        matchGainLin += gainCoef * (matchGainTgt - matchGainLin);
        stageGainLin += gainCoef * (stageGainTgt - stageGainLin);
        soloCross += soloCoef * (1.0f - soloCross);
        if (soloCross > 0.9995f) soloCross = 1.0f;
        soloAmt += soloCoef * ((soloCur != 0 ? 1.0f : 0.0f) - soloAmt);
        if (soloAmt < 0.0005f && soloCur == 0) soloAmt = 0.0f;
        if (soloAmt > 0.9995f && soloCur != 0) soloAmt = 1.0f;
        const float thr = smThr;
        const float ratio = juce::jmax (1.0f, smRatio);
        const float attackMs = juce::jmax (0.1f, smAttack);
        const float releaseMs = juce::jmax (10.0f, smRelease);
        const float knee = smKnee;
        const float mixAmt = juce::jlimit (0.0f, 1.0f, smMix / 100.0f);
        float dry[2] = {0, 0}, orig[2] = {0, 0}, det = 0, detSolo = 0;
        for (int c = 0; c < chs; ++c)
        {
            orig[c] = sane (mainBus.getSample (c, i)); // NaN from upstream can never kill the Cooker
            dry[c] = orig[c] * inGainLin;
            float d = scChs > 0 ? sane (scData[juce::jmin (c, scChs - 1)][i]) * inGainLin : dry[c];
            det = juce::jmax (det, std::abs (d)); // stereo-linked
            float ds = scChs > 0 ? sane (scData[juce::jmin (c, scChs - 1)][i]) * stageGainLin
                                 : orig[c] * stageGainLin; // solo baseline: staged, no INPUT trim
            detSolo = juce::jmax (detSolo, std::abs (ds));
        }
        float mono = orig[0]; // gain-match vs A original
        blockPeakIn = juce::jmax (blockPeakIn, std::abs (orig[0]));

        if (learning)
        {
            // v1.0.6 stereo ears: both channels, gain-invariant
            // transients, raw detector histogram for truthful numbers.
            float rawL = orig[0], rawR = chs > 1 ? orig[1] : orig[0];
            float rawMax = juce::jmax (std::abs (rawL), std::abs (rawR));
            if (rawMax > 0.003f || learnSignal > 0)
            {
                learnSignal += 1;
                learnSumSq += 0.5 * ((double) rawL * rawL + (double) rawR * rawR);
                float a = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 200.0f / (float) sr);
                lowState += a * (rawL - lowState);
                lowStateR += a * (rawR - lowStateR);
                learnLowSq += 0.5 * ((double) lowState * lowState
                                   + (double) lowStateR * lowStateR);
                learnPeak = juce::jmax (learnPeak, rawMax);
                float detSqL = rawMax * rawMax;
                learnDetEnvSq += (detSqL > learnDetEnvSq ? detAtk : detRel)
                               * (detSqL - learnDetEnvSq);
                if (! std::isfinite (learnDetEnvSq) || learnDetEnvSq < 1e-12f) learnDetEnvSq = 0;
                float detDbL = juce::Decibels::gainToDecibels (std::sqrt (learnDetEnvSq), -80.0f);
                int bin = juce::jlimit (0, 160, (int) std::round ((detDbL + 80.0f) * 2.0f));
                ++detHist[bin];
                // Transient count relative to running peak: same count
                // loud or quiet (absolute thresholds lied with gain).
                prevEnv += 0.02f * (rawMax - prevEnv);
                float armHi = 0.45f * learnPeak, armLo = 0.22f * learnPeak;
                if (learnArmed && prevEnv > armHi) { ++learnTransients; learnArmed = false; }
                else if (! learnArmed && prevEnv < armLo) learnArmed = true;
                if ((rawL >= 0) != (prevSample >= 0)) ++learnZeroCross;
                prevSample = rawL;
            }
        }

        // Smoothed detector: hears the body of the sound, not every
        // waveform wiggle, so gain reduction stops rippling/pumping.
        float detSq = det * det;
        detEnvSq += (detSq > detEnvSq ? detAtk : detRel) * (detSq - detEnvSq);
        if (! std::isfinite (detEnvSq) || detEnvSq < 1e-12f) detEnvSq = 0;
        float detDb = juce::Decibels::gainToDecibels (std::sqrt (detEnvSq), -80.0f);
        float detSoloSq = detSolo * detSolo;
        detEnvSqSolo += (detSoloSq > detEnvSqSolo ? detAtk : detRel) * (detSoloSq - detEnvSqSolo);
        if (! std::isfinite (detEnvSqSolo) || detEnvSqSolo < 1e-12f) detEnvSqSolo = 0;
        float detDbSolo = juce::Decibels::gainToDecibels (std::sqrt (detEnvSqSolo), -80.0f);
        // Static curve with soft knee -> target gain reduction (dB, positive).
        float over = detDb - thr;
        float targetGr;
        if (knee > 0.1f && over > -knee * 0.5f && over < knee * 0.5f)
        {
            float t = over + knee * 0.5f;
            targetGr = (1.0f - 1.0f / ratio) * (t * t) / (2.0f * knee);
        }
        else
            targetGr = over > 0.0f ? over * (1.0f - 1.0f / ratio) : 0.0f;
        targetGr = juce::jlimit (0.0f, 30.0f, targetGr);

        // Program-dependent release, flattened (v1.0.2): deep squeeze
        // no longer lets go fast enough to pump. Release knob is boss.
        float relMs = releaseMs * (0.9f + 0.3f * std::exp (-grSmoothDb / 8.0f));
        // Two cascaded one-poles (tau split): GR slope ramps up from
        // zero and back down smooth - a single pole kinked = pop.
        float atkCoef = 1.0f - std::exp (-1.0f / (0.0006f * attackMs * (float) sr));
        float relCoef = 1.0f - std::exp (-1.0f / (0.0006f * relMs * (float) sr));
        grStage1Db += (targetGr > grStage1Db ? atkCoef : relCoef) * (targetGr - grStage1Db);
        grSmoothDb += (grStage1Db > grSmoothDb ? atkCoef : relCoef) * (grStage1Db - grSmoothDb);
        if (! std::isfinite (grStage1Db) || grStage1Db < 1e-7f) grStage1Db = 0;
        if (! std::isfinite (grSmoothDb) || grSmoothDb < 1e-7f) grSmoothDb = 0;

        abFade += abCoef * ((cooked ? 1.0f : 0.0f) - abFade);
        if (abFade < 0.0005f) abFade = cooked ? abFade : 0.0f;
        if (abFade > 0.9995f) abFade = cooked ? 1.0f : abFade;
        deltaFade += deltaCoef * ((delta ? 1.0f : 0.0f) - deltaFade);
        if (deltaFade < 0.0005f && ! delta) deltaFade = 0.0f;
        if (deltaFade > 0.9995f && delta) deltaFade = 1.0f;

        // ---- SOLO render (v1.0.5) ----
        // One config per mode. Full (0) is the exact v1.0.4 path.
        // Comp solos that cannot sound alone use a fixed reference
        // squeeze (thr -18 / ratio 4 / atk 10 / rel 120 / knee 6) and
        // only the soloed knob moves - see soloWhy().
        struct SoloCfg { float thr, ratio, attack, release, knee, mixAmt, tasteAmt;
                         bool stageOnly, noComp, useMakeup; };
        auto cfgFor = [&] (int mode) -> SoloCfg
        {
            SoloCfg c { -18.0f, 4.0f, 10.0f, 120.0f, 6.0f, 1.0f, 0.0f, true, false, false };
            switch (mode)
            {
                case 0: c = { thr, ratio, attackMs, releaseMs, knee, mixAmt, taste, false, false, true }; break;
                case 1: c.stageOnly = false; c.noComp = true; break;              // INPUT
                case 2: c.thr = thr; break;                                       // THRESHOLD
                case 3: c.ratio = ratio; break;                                   // RATIO
                case 4: c.attack = attackMs; break;                               // ATTACK
                case 5: c.release = releaseMs; break;                             // RELEASE
                case 6: c.knee = knee; break;                                     // KNEE
                case 7: c.noComp = true; c.useMakeup = true; break;               // MAKEUP
                case 8: c = { thr, ratio, attackMs, releaseMs, knee, mixAmt, 0.0f, true, false, true }; break; // MIX
                case 9: c.noComp = true; c.tasteAmt = taste; break;               // TASTE
                default: break;
            }
            return c;
        };
        auto updateSoloGr = [&] (int mode, const SoloCfg& c)
        {
            if (mode == 0 || c.noComp) return;
            float overS = detDbSolo - c.thr;
            float target;
            if (c.knee > 0.1f && overS > -c.knee * 0.5f && overS < c.knee * 0.5f)
            { float tt = overS + c.knee * 0.5f; target = (1.0f - 1.0f / c.ratio) * tt * tt / (2.0f * c.knee); }
            else target = overS > 0.0f ? overS * (1.0f - 1.0f / c.ratio) : 0.0f;
            target = juce::jlimit (0.0f, 30.0f, target);
            float relMsS = c.release * (0.9f + 0.3f * std::exp (-soloGrDb[mode] / 8.0f));
            float aC = 1.0f - std::exp (-1.0f / (0.0006f * juce::jmax (0.1f, c.attack) * (float) sr));
            float rC = 1.0f - std::exp (-1.0f / (0.0006f * juce::jmax (10.0f, relMsS) * (float) sr));
            soloGrStage1Db[mode] += (target > soloGrStage1Db[mode] ? aC : rC) * (target - soloGrStage1Db[mode]);
            soloGrDb[mode] += (soloGrStage1Db[mode] > soloGrDb[mode] ? aC : rC) * (soloGrStage1Db[mode] - soloGrDb[mode]);
            if (! std::isfinite (soloGrStage1Db[mode]) || soloGrStage1Db[mode] < 1e-7f) soloGrStage1Db[mode] = 0;
            if (! std::isfinite (soloGrDb[mode]) || soloGrDb[mode] < 1e-7f) soloGrDb[mode] = 0;
        };
        SoloCfg cfgCur = cfgFor (soloCur), cfgPrev = cfgFor (soloPrev);
        updateSoloGr (soloCur, cfgCur);
        if (soloCross < 1.0f && soloPrev != soloCur) updateSoloGr (soloPrev, cfgPrev);
        auto renderMode = [&] (int mode, const SoloCfg& c, int ch) -> float
        {
            float dryS = c.stageOnly ? orig[ch] * stageGainLin : dry[ch];
            float gr = mode == 0 ? grSmoothDb : soloGrDb[mode];
            // MAX-SQUEEZE CUTOUT FIX: raw GR caps at 30 dB, which at
            // thr -40 / ratio 20 buried the track = audio cut out.
            // Applied squeeze soft-caps: exact under 10 dB (learned
            // numbers/sound untouched), eases to a 15 dB ceiling so
            // even mad squeeze stays audible, never silent.
            // v1.0.8 bench: cap 12 not 15 - mad squeeze buried
            // quiet parts to near-silence (cut out). Still exact
            // under 10, learned sound untouched.
            float grApplied = gr <= 10.0f ? gr
                : 10.0f + 2.0f * (1.0f - std::exp (-(gr - 10.0f) / 2.0f));
            float compGain = c.noComp ? 1.0f : juce::Decibels::decibelsToGain (-grApplied);
            if (c.useMakeup) compGain *= makeupGainLin;
            float wet = dryS * compGain;
            if (c.tasteAmt > 0.001f || pPreset->load() > 0.5f) // taste + preset flavor saturation
                { int fl = juce::jlimit (0, 4, (int) pPreset->load());
                  float flav = fl == 1 ? 0.04f : fl == 2 ? 0.08f : fl == 3 ? 0.12f : fl == 4 ? 0.06f : 0.0f;
                  // PRESET FLAVOR ONLY: saturation amount, knobs/numbers untouched
                  wet = std::tanh (wet * (1.0f + c.tasteAmt * 1.6f + flav)) / (1.0f + c.tasteAmt * 0.55f + flav * 0.35f); }
            float outS = dryS * (1.0f - c.mixAmt) + wet * c.mixAmt;
            if (deltaFade > 0.0f) // hear only what's squeezed, faded in/out
                outS = outS * (1.0f - deltaFade) + (dryS - wet) * deltaFade;
            return outS;
        };
        // Gain-match rides out under solo so the soloed move's own
        // level change stays audible (makeup/input solos teach level).
        float matchGain = 1.0f + (matchGainLin - 1.0f) * (1.0f - soloAmt);
        for (int c = 0; c < chs; ++c)
        {
            float cookedOut = renderMode (soloCur, cfgCur, c);
            if (soloCross < 1.0f && soloPrev != soloCur)
                cookedOut = renderMode (soloPrev, cfgPrev, c) * (1.0f - soloCross)
                          + cookedOut * soloCross;
            cookedOut *= matchGain;
            // Ceiling -1, soft shoulder, never busts.
            float a = std::abs (cookedOut);
            if (a > 0.7f)
                cookedOut = std::copysign (0.7f + (ceil - 0.7f) * std::tanh ((a - 0.7f) / (ceil - 0.7f)), cookedOut);
            // A = original untouched; B fades in slow, never a hard cut.
            float out = abFade <= 0.0f ? orig[c]
                      : abFade >= 1.0f ? cookedOut
                      : orig[c] * (1.0f - abFade) + cookedOut * abFade;
            mainBus.setSample (c, i, juce::jlimit (-ceil, ceil, sane (out)));
            blockPeakOut = juce::jmax (blockPeakOut, std::abs (mainBus.getSample (c, i)));
        }
        sumIn += (double) mono * mono;
        float o0 = mainBus.getSample (0, i);
        sumOut += (double) o0 * o0;
    }

    if (learning)
    {
        if (learnSignal > 0) learnTotal += n; // wait-for-play: silence-arm never times out
        learnProgress = (float) juce::jlimit (0.0, 1.0, learnSignal / (learnSeconds * sr));
        if (learnSignal >= learnSeconds * sr)
        {
            learnFrozen = true;
            pendingFinish = true;
            triggerAsyncUpdate(); // finish on message thread, no audio-thread alloc/lock
        }
        else if (learnSignal < 0.5 * sr && learnTotal >= 120.0 * sr)
        {
            // NO SIGNAL only after a longer 120s wait (scaled 3x the
            // 40s LEARN, was 75s at 25s); with signal it always
            // cooks the full 40 signal-seconds, never finishes early.
            pendingNoSignal = true;
            triggerAsyncUpdate();
        }
    }

    // Gain-match servo: B rides at A's loudness so the ear judges squeeze,
    // not volume. SLOW (v1.0.2): long ears, rate-limited, deadband -
    // it can no longer swell or pump, and it survives restart.
    {
        float blockRmsIn = std::sqrt ((float) (sumIn / n));
        float blockRmsOut = std::sqrt ((float) (sumOut / n));
        float c = 1.0f - std::exp (-(float) n / (1.2f * (float) sr));
        rmsIn = sane (rmsIn + c * (blockRmsIn - rmsIn));
        rmsOut = sane (rmsOut + c * (blockRmsOut - rmsOut));
        float target = 0.0f;
        // v1.0.6: match keeps B at A's loudness (no volume cut) but
        // never undoes the gain stage into the ceiling - B peak stays
        // at or under about -1.2, soft ceiling -1 behind it.
        float matchCap = juce::jlimit (0.0f, 9.0f,
            -1.2f - (autoPeakHoldDb + stageSmoothDb + smMakeup + smInput));
        if (gainMatch && abFade > 0.5f && deltaFade < 0.5f && soloAmt < 0.5f && rmsIn > 0.003f && rmsOut > 0.003f)
            target = juce::jlimit (-9.0f, matchCap,
                juce::Decibels::gainToDecibels (rmsIn, -60.0f)
              - juce::Decibels::gainToDecibels (rmsOut, -60.0f) + matchCompDb);
        if (std::abs (target - matchCompDb) > 0.25f)
        {
            float cs = 1.0f - std::exp (-(float) n / (2.5f * (float) sr));
            float step = cs * (target - matchCompDb);
            float maxStep = 1.0f * (float) n / (float) sr; // 1 dB/sec max
            matchCompDb = sane (matchCompDb + juce::jlimit (-maxStep, maxStep, step));
        }
    }

    float atk = 1.0f - std::exp (-(float) n / (0.010f * (float) sr));
    float rel = 1.0f - std::exp (-(float) n / (0.180f * (float) sr));
    inEnv += (blockPeakIn > inEnv ? atk : rel) * (blockPeakIn - inEnv);
    outEnv += (blockPeakOut > outEnv ? atk : rel) * (blockPeakOut - outEnv);
    float grRaw = soloCur != 0 ? soloGrDb[soloCur] : grSmoothDb; // gauge shows solo squeeze too
    float grShown = grRaw <= 10.0f ? grRaw
        : 10.0f + 2.0f * (1.0f - std::exp (-(grRaw - 10.0f) / 2.0f)); // applied, matches ears
    grEnv += (grShown > grEnv ? atk : rel) * (grShown - grEnv);
    inLevelDb = juce::Decibels::gainToDecibels (inEnv, -60.0f);
    outLevelDb = juce::Decibels::gainToDecibels (outEnv, -60.0f);
    grDb = -grEnv;
    // Red mark: peak-holds ONLY while gliding/settling, then locks
    // where it settled. Hand/needle (grDb) keeps moving/returning.
    if (! learning && ! pressureMarkLocked.load()
        && (gliding.load() || markSettleSamples.load() > 0
            || learnState.load() != (int) LearnState::Learned))
    {
        pressureMarkFrac = juce::jmax (pressureMarkFrac.load(),
            juce::jlimit (0.0f, 1.0f, grEnv / 12.0f));
        if (! gliding.load() && markSettleSamples.load() > 0 && blockPeakIn > 0.003f)
        {
            long left = markSettleSamples.load() - n;
            markSettleSamples = left;
            if (left <= 0) pressureMarkLocked = true; // settled: stays
        }
    }
    pressureState = grEnv < 0.3f ? 0 : grEnv < 3.0f ? 1
                  : grEnv < 8.0f ? 2 : 3; // SERVE/SIMMER/SQUEEZE/COOK
}

void GuttaPressureCookerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    int ls = learnState.load();
    // Never save a mid-LEARN state: restored, it would sit "learning"
    // with empty ears. Learned/idle restore exactly.
    state.setProperty ("learnState", ls == (int) LearnState::Learning
                       ? (int) LearnState::Idle : ls, nullptr);
    state.setProperty ("teacher", teacherLine(), nullptr);
    state.setProperty ("detectedSource", detectedSource.load(), nullptr);
    state.setProperty ("stageDb", stageDb.load(), nullptr);
    state.setProperty ("learnPeakDb", learnPeakDb.load(), nullptr);
    state.setProperty ("pressureMark", pressureMarkFrac.load(), nullptr); // red mark survives reopen
    state.setProperty ("pressureMarkLocked", pressureMarkLocked.load(), nullptr);
    state.setProperty ("smartBpm", smartBpm.load(), nullptr);
    state.setProperty ("smartAltBpm", smartAltBpm.load(), nullptr);
    state.setProperty ("smartKeyRoot", smartKeyRoot.load(), nullptr);
    state.setProperty ("smartKeyMinor", smartKeyMinor.load(), nullptr);
    state.setProperty ("sigVer", 11, nullptr); // merged bench; older sigs dropped, relearn fresh
    for (int k = 0; k < numPresets; ++k) if (sigs[k].valid)
    {
        juce::String s = juce::String (sigs[k].peakDb,3)+","+juce::String (sigs[k].stage,3)
            +","+juce::String (sigs[k].crest,3)+","+juce::String (sigs[k].lowRatio,3)
            +","+juce::String (sigs[k].transPerSec,3)+","+juce::String (sigs[k].src);
        for (int i = 0; i < 8; ++i) s += "," + juce::String (sigs[k].set[i],3);
        s += "," + juce::String (sigs[k].zcr,5) + "," + juce::String (sigs[k].bpm,2);
        state.setProperty ("sig"+juce::String (k), s + "\n" + sigs[k].teacher, nullptr);
    }
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}
void GuttaPressureCookerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (state.isValid())
        {
            apvts.replaceState (state);
            int ls = (int) state.getProperty ("learnState", (int) LearnState::Idle);
            if (ls == (int) LearnState::Learning) ls = (int) LearnState::Idle; // no stuck LEARN on restart
            learnState = juce::jlimit (0, 3, ls);
            detectedSource = juce::jlimit (1, 4, (int) state.getProperty ("detectedSource", 1));
            stageDb = juce::jlimit (-18.0f, 18.0f, sane ((float) state.getProperty ("stageDb", 0.0)));
            stageSmoothDb = stageDb.load();
            learnPeakDb = juce::jlimit (-60.0f, 0.0f, sane ((float) state.getProperty ("learnPeakDb", -60.0)));
            pressureMarkFrac = juce::jlimit (0.0f, 1.0f, sane ((float) state.getProperty ("pressureMark", 0.0)));
            pressureMarkLocked = (bool) state.getProperty ("pressureMarkLocked", false);
            smartBpm = sane ((float) state.getProperty ("smartBpm", 0.0));
            smartAltBpm = sane ((float) state.getProperty ("smartAltBpm", 0.0));
            smartKeyRoot = juce::jlimit (-1, 11, (int) state.getProperty ("smartKeyRoot", -1));
            smartKeyMinor = (bool) state.getProperty ("smartKeyMinor", true);
            // Old signatures carry old numbers/timer (v1.0.3: 12s; v1.0.2: 8s, RELEASE 340, MIX 90):
            // drop them so the next LEARN turtle-cooks fresh, never holds stale.
            int sigVer = (int) state.getProperty ("sigVer", 0);
            bool sigOk = sigVer == 11; // older sigs lack invariant fingerprint - drop, relearn fresh
            for (int k = 0; k < numPresets; ++k)
            {
                sigs[k] = LearnSig {};
                if (! sigOk) continue;
                auto raw = state.getProperty ("sig"+juce::String (k), "").toString();
                if (raw.isEmpty()) continue;
                auto parts = juce::StringArray::fromTokens (raw.upToFirstOccurrenceOf ("\n",false,false), ",", "");
                if (parts.size() < 16) continue;
                LearnSig s; s.valid=true; s.peakDb=parts[0].getFloatValue();
                s.stage=juce::jlimit (-18.0f, 18.0f, parts[1].getFloatValue());
                s.crest=parts[2].getFloatValue();
                s.lowRatio=parts[3].getFloatValue(); s.transPerSec=parts[4].getFloatValue();
                s.src=juce::jlimit (1, 4, parts[5].getIntValue());
                for (int i=0;i<8;++i) s.set[i]=parts[6+i].getFloatValue();
                s.zcr=parts[14].getFloatValue(); s.bpm=parts[15].getFloatValue();
                s.teacher = raw.fromFirstOccurrenceOf ("\n",false,false);
                sigs[k]=s;
            }
            snapSmoothToParams();
            abFade = pAb->load() > 0.5f ? 1.0f : 0.0f;
            deltaFade = pDelta->load() > 0.5f ? 1.0f : 0.0f;
            soloCur = soloPrev = soloMode(); soloCross = 1.0f;
            soloAmt = soloCur != 0 ? 1.0f : 0.0f;
            pendingFinish = false; pendingNoSignal = false; learnResetRequest = false; clearSmart();
            stopTimer(); gliding = false;
            const juce::ScopedLock sl (teacherLock);
            teacher = state.getProperty ("teacher", teacher).toString();
        }
    }
}
juce::AudioProcessorEditor* GuttaPressureCookerProcessor::createEditor()
{ return new GuttaPressureCookerEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{ return new GuttaPressureCookerProcessor(); }
