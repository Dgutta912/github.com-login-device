#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

static float sane (float x) { return std::isfinite (x) ? x : 0.0f; }

const char* GuttaPressureCookerProcessor::knobId (int k)
{ static const char* n[] = {"input","threshold","ratio","attack","release","knee","makeup","mix","taste"}; return n[k]; }
const char* GuttaPressureCookerProcessor::knobName (int k)
{ static const char* n[] = {"INPUT","THRESHOLD","RATIO","ATTACK","RELEASE","KNEE","MAKEUP","MIX","TASTE"}; return n[k]; }
const char* GuttaPressureCookerProcessor::presetName (int i)
{ static const char* n[] = {"AUTO","VOCAL","BEAT","BASS","MIX BUS"}; return n[juce::jlimit(0,4,i)]; }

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
    snapSmoothToParams();
}
GuttaPressureCookerProcessor::~GuttaPressureCookerProcessor() { cancelPendingUpdate(); stopTimer(); }

void GuttaPressureCookerProcessor::resetAllForTest()
{
    grSmoothDb = grStage1Db = detEnvSq = 0;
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
        preparedOnce = true;
    }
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
    learnWasOn = false;
    pendingFinish = false; pendingNoSignal = false; learnResetRequest = false;
    stopTimer(); gliding = false;
    learnState = (int) LearnState::Idle;
    learnProgress = 0.0f;
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("GAIN STAGE first: peak sits about -12 (stage ")
            + juce::String (stageDb.load(), 1) + ") before any squeeze | "
            + presetName (index) + " waiting zero/A/red - hit LEARN, I slow-cook at least 25 seconds.";
}

void GuttaPressureCookerProcessor::resetLearnCounters()
{
    learnSignal = learnTotal = learnSumSq = learnLowSq = 0;
    learnPeak = 0; prevEnv = 0; prevSample = 0;
    learnTransients = 0; learnZeroCross = 0; learnArmed = true;
    lowState = 0; // reset ears: leftover state was lying
    learnPresetAtStart = juce::jlimit (0, 4, (int) pPreset->load());
    learnProgress = 0.0f;
    learnState = (int) LearnState::Learning;
}

void GuttaPressureCookerProcessor::startLearn()
{
    // Message thread (editor). Counters reset on the audio thread at the
    // next block so we never race the ears mid-sample.
    pendingFinish = false; pendingNoSignal = false;
    stopTimer(); gliding = false;
    learnResetRequest = true;
    learnProgress = 0.0f;
    learnState = (int) LearnState::Learning;
    const juce::ScopedLock sl (teacherLock);
    teacher = "GAIN STAGE first, then SLOW COOKING... play at least 25 seconds, turtle pace, start or middle on the hard part, I'm reading the pressure.";
}

void GuttaPressureCookerProcessor::handleAsyncUpdate()
{
    // Message thread: all the allocating / host-notifying LEARN work
    // lives here, never on the audio thread (that was a dropout/cut).
    if (isNonRealtime()) return; // bounce freeze: pending stays, realtime retriggers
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
        teacher = "GAIN STAGE first, then SLOW COOKING... play at least 25 seconds, turtle pace, start or middle on the hard part, I'm reading the pressure.";
    }
}

void GuttaPressureCookerProcessor::finishLearn()
{
    double n = juce::jmax (1.0, learnSignal);
    float rmsDb  = (float) (10.0 * std::log10 (learnSumSq / n + 1e-12));
    float peakDb = juce::Decibels::gainToDecibels (learnPeak, -60.0f);
    float crest  = peakDb - rmsDb;
    float lowRatio = (float) (learnLowSq / juce::jmax (1e-12, learnSumSq));
    float transPerSec = (float) (learnTransients / juce::jmax (0.1, n / sr));

    // Smart ears: what is this?
    int src = 1; // VOCAL
    if (lowRatio > 0.55f) src = 3;                              // BASS
    else if (crest > 12.0f || transPerSec > 4.0f) src = 2;      // BEAT
    else if (rmsDb > -13.0f && crest < 7.0f) src = 4;          // MIX BUS
    if (learnPresetAtStart != 0) src = learnPresetAtStart; // chosen preset learned for real
    detectedSource = src;
    // Repeat LEARN same song+preset: exact same numbers, no restage.
    {
        auto& s = sigs[learnPresetAtStart];
        if (s.valid && std::abs (crest - s.crest) <= 6.0f
            && std::abs (lowRatio - s.lowRatio) <= 0.30f
            && std::abs (transPerSec - s.transPerSec) <= 8.0f
            && std::abs (peakDb - s.peakDb) <= 6.0f)
        {
            startNumberGlide (s.set); // numbers count gradual, land exact same
            stageDb = s.stage; learnPeakDb = s.peakDb; detectedSource = s.src;
            if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
            if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
            learnWasOn = false; learnProgress = 1.0f;
            learnState = (int) LearnState::Learned;
            const juce::ScopedLock sl (teacherLock);
            teacher = s.teacher + " | LEARN AGAIN: same song, same numbers held.";
            return;
        }
    }
    // 1 GAIN STAGE first (top lesson): peak to about -12 under the hood.
    float stage = std::round (juce::jlimit (-18.0f, 6.0f, -12.0f - peakDb) * 10.0f) / 10.0f;
    stageDb = stage; learnPeakDb = peakDb;
    float input = 0.0f; // INPUT knob = your trim after staging
    // SLOW COOK numbers (v1.0.2): gentler than v1.0.1 everywhere it
    // grabbed too fast - threshold sits higher, ratio lower, attack
    // slower so the punch breathes, release longer so no pumping,
    // knee softer, makeup capped so it never overcooks.
    // 2 threshold where it grabs: at the staged body, not buried under it.
    float thr = juce::jlimit (-32.0f, -8.0f, rmsDb + stage + 1.0f);
    // 3 ratio how hard, by how wild the peaks are.
    float ratio = src == 4 ? 2.0f : src == 3 ? 3.0f : crest > 14.0f ? 3.5f : 2.5f;
    // 4/5 attack lets punch through, release in time with the song.
    float attack  = src == 2 ? 50.0f : src == 3 ? 45.0f : src == 4 ? 50.0f : 35.0f;
    // v1.0.3 TIMER FIX: learned RELEASE capped at 220ms for every source.
    // 340ms (his LUNA bass read) held the squeeze too long / too slow to
    // let go between words and hits; 220 lets go in time, no pumping.
    // The RELEASE knob itself still goes to 1000ms by hand - cap is LEARN only.
    float release = juce::jmin (220.0f, src == 3 ? 340.0f : src == 4 ? 300.0f
                  : juce::jlimit (180.0f, 420.0f, 320.0f - transPerSec * 14.0f));
    float knee = src == 2 ? 10.0f : src == 3 ? 14.0f : src == 4 ? 20.0f : 16.0f;
    // 7 makeup brings back about what the squeeze took (2-4 dB cooking).
    float estGr = juce::jlimit (0.0f, 5.0f,
        (peakDb + stage - thr) * (1.0f - 1.0f / ratio) * 0.45f);
    float makeup = std::round (juce::jmin (estGr, 4.5f) * 10.0f) / 10.0f;
    float mix = 100.0f; // v1.0.3: learned MIX always 100, never 90/80/65 - full cook, parallel is his hand

    float set[NumKnobs - 1] = { input, thr, ratio, attack, release, knee, makeup, mix }; // TASTE untouched by LEARN
    for (int k = 0; k < NumKnobs - 1; ++k)
        set[k] = std::round (set[k] * 10.0f) / 10.0f;
    set[3] = std::round (set[3]); set[4] = std::round (set[4]);
    set[7] = std::round (set[7]); // integer knobs: teacher numbers = knob numbers exact
    startNumberGlide (set); // gradual numbers, turtle landing
    auto fmt = [] (float v, int dec = 1)
    { return (v >= 0 ? "+" : "") + juce::String (v, dec); };
    juce::String line =
        "GAIN STAGED: peak " + juce::String (peakDb, 1) + " pulled "
        + fmt (stage) + " to about -12 first | SLOW COOKED 25 seconds, I HEARD "
        + juce::String (presetName (src)) + ": INPUT " + fmt (set[0])
        + " THRESHOLD " + juce::String (set[1], 0) + " RATIO " + juce::String (set[2], 1) + ":1"
        + " ATTACK " + juce::String (set[3], 0) + "ms RELEASE " + juce::String (set[4], 0) + "ms"
        + " KNEE " + juce::String (set[5] >= 10 ? "SOFT" : set[5] >= 3 ? "MED" : "HARD")
        + " MAKEUP " + fmt (set[6]) + " MIX " + juce::String (set[7], 0) + "%"
        + " - gentle squeeze about " + juce::String (estGr, 1) + "dB, slow attack so it never grabs. "
        "RULES: 1 GAIN STAGE first, peak about -12 2 threshold = where it grabs 3 ratio = how hard it squeezes "
        "4 attack lets the punch through 5 release in time with the song, no pumping "
        "6 knee soft = smooth, hard = obvious 7 makeup brings it back "
        "8 mix = parallel squeeze 9 gain-match A/B same loudness, louder ain't better "
        "10 2-4dB of squeeze is cooking, way more is overcooked. "
        "TASTE starts at zero and stays yours - LEARN never touches it. "
        "Double-click any knob to take control.";
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false;
    learnProgress = 1.0f;
    learnState = (int) LearnState::Learned;
    {
        LearnSig s; s.valid = true; s.peakDb = peakDb; s.stage = stage;
        s.crest = crest; s.lowRatio = lowRatio; s.transPerSec = transPerSec;
        s.src = src; s.teacher = line;
        for (int k = 0; k < NumKnobs - 1; ++k) s.set[k] = set[k];
        sigs[learnPresetAtStart] = s;
        if (learnPresetAtStart == 0) sigs[src] = s;
    }
    const juce::ScopedLock sl (teacherLock);
    teacher = line;
}

void GuttaPressureCookerProcessor::startNumberGlide (const float target[8])
{
    // Message thread only. Knob numbers count gradual to the lesson
    // over 1.6s ease-in-out, landing exact. TASTE never in the glide.
    for (int k = 0; k < NumKnobs - 1; ++k)
    {
        glideFrom[k] = apvts.getRawParameterValue (knobId (k))->load();
        glideTo[k] = target[k];
    }
    glideStep = 0;
    gliding = true;
    startTimer (40);
}
void GuttaPressureCookerProcessor::timerCallback()
{
    float t = (float) ++glideStep / (float) glideSteps;
    float e = t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t); // smoothstep
    for (int k = 0; k < NumKnobs - 1; ++k)
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (
                glideFrom[k] + (glideTo[k] - glideFrom[k]) * e));
    if (glideStep >= glideSteps) { stopTimer(); gliding = false; }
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
    bool learnOn = pLearn->load() > 0.5f && ! isNonRealtime();
    if (learnResetRequest.exchange (false)) resetLearnCounters();
    else if (learnOn && ! learnWasOn)
    {
        resetLearnCounters();
        pendingTeacherStart = true;
        triggerAsyncUpdate(); // teacher text on message thread, no lock here
    }
    learnWasOn = learnOn;
    if ((pendingFinish.load() || pendingNoSignal.load()) && ! isNonRealtime())
        triggerAsyncUpdate();
    bool learning = learnState.load() == (int) LearnState::Learning
                    && ! pendingFinish.load() && ! pendingNoSignal.load();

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
            float candidate = std::round (juce::jlimit (-18.0f, 6.0f, -12.0f - autoPeakHoldDb) * 10.0f) / 10.0f;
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
        const float thr = smThr;
        const float ratio = juce::jmax (1.0f, smRatio);
        const float attackMs = juce::jmax (0.1f, smAttack);
        const float releaseMs = juce::jmax (10.0f, smRelease);
        const float knee = smKnee;
        const float mixAmt = juce::jlimit (0.0f, 1.0f, smMix / 100.0f);
        float dry[2] = {0, 0}, orig[2] = {0, 0}, det = 0;
        for (int c = 0; c < chs; ++c)
        {
            orig[c] = sane (mainBus.getSample (c, i)); // NaN from upstream can never kill the Cooker
            dry[c] = orig[c] * inGainLin;
            float d = scChs > 0 ? sane (scData[juce::jmin (c, scChs - 1)][i]) * inGainLin : dry[c];
            det = juce::jmax (det, std::abs (d)); // stereo-linked
        }
        float mono = orig[0]; // gain-match vs A original
        blockPeakIn = juce::jmax (blockPeakIn, std::abs (orig[0]));

        if (learning)
        {
            float raw = orig[0];
            if (std::abs (raw) > 0.003f || learnSignal > 0)
            {
                learnSignal += 1;
                learnSumSq += (double) raw * raw;
                float a = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 200.0f / (float) sr);
                lowState += a * (raw - lowState);
                learnLowSq += (double) lowState * lowState;
                learnPeak = juce::jmax (learnPeak, std::abs (raw));
                float env = std::abs (raw);
                // Hysteresis transient count (v1.0.0 read ~700/sec, lying).
                prevEnv += 0.02f * (env - prevEnv);
                if (learnArmed && prevEnv > 0.25f) { ++learnTransients; learnArmed = false; }
                else if (! learnArmed && prevEnv < 0.12f) learnArmed = true;
                if ((raw >= 0) != (prevSample >= 0)) ++learnZeroCross;
                prevSample = raw;
            }
        }

        // Smoothed detector: hears the body of the sound, not every
        // waveform wiggle, so gain reduction stops rippling/pumping.
        float detSq = det * det;
        detEnvSq += (detSq > detEnvSq ? detAtk : detRel) * (detSq - detEnvSq);
        if (! std::isfinite (detEnvSq) || detEnvSq < 1e-12f) detEnvSq = 0;
        float detDb = juce::Decibels::gainToDecibels (std::sqrt (detEnvSq), -80.0f);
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

        float compGain = juce::Decibels::decibelsToGain (-grSmoothDb) * makeupGainLin;
        float matchGain = matchGainLin;
        for (int c = 0; c < chs; ++c)
        {
            float wet = dry[c] * compGain;
            if (taste > 0.001f) // warm seasoning, gentle saturation
                wet = std::tanh (wet * (1.0f + taste * 1.6f)) / (1.0f + taste * 0.55f);
            float cookedOut = dry[c] * (1.0f - mixAmt) + wet * mixAmt;
            if (deltaFade > 0.0f) // hear only what's squeezed, faded in/out
                cookedOut = cookedOut * (1.0f - deltaFade) + (dry[c] - wet) * deltaFade;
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
        learnTotal += n;
        learnProgress = (float) juce::jlimit (0.0, 1.0, learnSignal / (learnSeconds * sr));
        if (learnSignal >= learnSeconds * sr)
        {
            pendingFinish = true;
            triggerAsyncUpdate(); // finish on message thread, no audio-thread alloc/lock
        }
        else if (learnSignal < 0.5 * sr && learnTotal >= 30.0 * sr)
        {
            // NO SIGNAL only after a longer 30s wait; with signal it
            // always cooks the full 25s, never finishes early.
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
        if (gainMatch && abFade > 0.5f && deltaFade < 0.5f && rmsIn > 0.003f && rmsOut > 0.003f)
            target = juce::jlimit (-9.0f, 9.0f,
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
    grEnv += (grSmoothDb > grEnv ? atk : rel) * (grSmoothDb - grEnv);
    inLevelDb = juce::Decibels::gainToDecibels (inEnv, -60.0f);
    outLevelDb = juce::Decibels::gainToDecibels (outEnv, -60.0f);
    grDb = -grEnv;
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
    state.setProperty ("sigVer", 4, nullptr); // v1.0.4 signatures only (25s/220cap/MIX100)
    for (int k = 0; k < numPresets; ++k) if (sigs[k].valid)
    {
        juce::String s = juce::String (sigs[k].peakDb,3)+","+juce::String (sigs[k].stage,3)
            +","+juce::String (sigs[k].crest,3)+","+juce::String (sigs[k].lowRatio,3)
            +","+juce::String (sigs[k].transPerSec,3)+","+juce::String (sigs[k].src);
        for (int i = 0; i < 8; ++i) s += "," + juce::String (sigs[k].set[i],3);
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
            stageDb = juce::jlimit (-18.0f, 6.0f, sane ((float) state.getProperty ("stageDb", 0.0)));
            stageSmoothDb = stageDb.load();
            learnPeakDb = juce::jlimit (-60.0f, 0.0f, sane ((float) state.getProperty ("learnPeakDb", -60.0)));
            // Old signatures carry old numbers/timer (v1.0.3: 12s; v1.0.2: 8s, RELEASE 340, MIX 90):
            // drop them so the next LEARN turtle-cooks fresh, never holds stale.
            bool sigOk = (int) state.getProperty ("sigVer", 0) == 4;
            for (int k = 0; k < numPresets; ++k)
            {
                sigs[k] = LearnSig {};
                if (! sigOk) continue;
                auto raw = state.getProperty ("sig"+juce::String (k), "").toString();
                if (raw.isEmpty()) continue;
                auto parts = juce::StringArray::fromTokens (raw.upToFirstOccurrenceOf ("\n",false,false), ",", "");
                if (parts.size() < 14) continue;
                LearnSig s; s.valid=true; s.peakDb=parts[0].getFloatValue();
                s.stage=juce::jlimit (-18.0f, 6.0f, parts[1].getFloatValue());
                s.crest=parts[2].getFloatValue();
                s.lowRatio=parts[3].getFloatValue(); s.transPerSec=parts[4].getFloatValue();
                s.src=juce::jlimit (1, 4, parts[5].getIntValue());
                for (int i=0;i<8;++i) s.set[i]=parts[6+i].getFloatValue();
                s.teacher = raw.fromFirstOccurrenceOf ("\n",false,false);
                sigs[k]=s;
            }
            snapSmoothToParams();
            abFade = pAb->load() > 0.5f ? 1.0f : 0.0f;
            deltaFade = pDelta->load() > 0.5f ? 1.0f : 0.0f;
            pendingFinish = false; pendingNoSignal = false; learnResetRequest = false;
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
