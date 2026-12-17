#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>

static float sane (float x) { return std::isfinite (x) ? x : 0.0f; }

const char* GuttaKitchenTimerProcessor::knobId (int k)
{ static const char* n[] = {"space","time","echo","wet","output"}; return n[k]; }
const char* GuttaKitchenTimerProcessor::knobName (int k)
{ static const char* n[] = {"SPACE","TIME","ECHO","WET","OUTPUT"}; return n[k]; }
const char* GuttaKitchenTimerProcessor::presetName (int i)
{ static const char* n[] = {"AUTO","VOCAL","HOOK","BEAT","HALL"}; return n[juce::jlimit(0,4,i)]; }
const char* GuttaKitchenTimerProcessor::timeName (int idx)
{ static const char* n[] = {"1/8","1/8.","1/4","1/4.","1/2"}; return n[juce::jlimit(0,4,idx)]; }
float GuttaKitchenTimerProcessor::timeBeats (int idx)
{ static const float b[] = {0.5f,0.75f,1.0f,1.5f,2.0f}; return b[juce::jlimit(0,4,idx)]; }
const char* GuttaKitchenTimerProcessor::knobRangeText (int k)
{ static const char* n[] = {"0-100%","1/8 to 1/2","0-70%","0-60%","-12 to +6 dB"};
  return n[juce::jlimit(0,4,k)]; }
const char* GuttaKitchenTimerProcessor::soloName (int mode)
{ static const char* n[] = {"OFF","SPACE reverb only","TIME one echo",
                            "ECHO repeats only","WET space only","OUTPUT dry only"};
  return n[juce::jlimit(0,5,mode)]; }
void GuttaKitchenTimerProcessor::soloTargets (int mode, float& dry, float& room,
                                              float& echo, float& fb) const
{
    // dry / room(reverb) / echo(delay) / feedback scale per solo job.
    dry = room = echo = fb = 1.0f;
    if      (mode == SoloSpace)  { echo = 0.0f; room = 2.4f; } // reverb only, lifted clear
    else if (mode == SoloTime)   { room = 0.0f; fb = 0.0f; }   // ONE echo: hear placement
    else if (mode == SoloEcho)   { room = 0.0f; }              // repeats only, as set
    else if (mode == SoloWet)    { dry = 0.0f; room = echo = 1.8f; } // space only, lifted clear
    else if (mode == SoloOutput) { room = 0.0f; echo = 0.0f; } // dry trim only
}
int GuttaKitchenTimerProcessor::soloMode() const
{ return pSolo ? juce::jlimit (0, 5, (int) std::round (pSolo->load())) : 0; }
void GuttaKitchenTimerProcessor::setSolo (int mode)
{
    mode = juce::jlimit (0, 5, mode);
    if (auto* par = apvts.getParameter ("solo"))
        par->setValueNotifyingHost (par->convertTo0to1 ((float) mode));
    if (mode != SoloNone) // solo lives on B; flip there so it is audible
        if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
}
void GuttaKitchenTimerProcessor::snapSoloGains()
{ soloTargets (soloMode(), smDryGain, smRoomGain, smEchoGain, smFbScale); }
void GuttaKitchenTimerProcessor::storeWhy (const float set[NumKnobs], int src,
    float trans, float crest, float bpmEst, float predelay, float decay,
    float duck, float stage, float peakDb)
{
    const juce::ScopedLock sl (teacherLock);
    for (int k = 0; k < NumKnobs; ++k) whySet[k] = set[k];
    whySrc = src; whyTrans = trans; whyCrest = crest; whyBpm = bpmEst;
    whyPredelay = predelay; whyDecay = decay; whyDuck = duck;
    whyStage = stage; whyPeak = peakDb; whyValid = true;
}
juce::String GuttaKitchenTimerProcessor::whyLine (int knob) const
{
    knob = juce::jlimit (0, NumKnobs - 1, knob);
    const juce::ScopedLock sl (teacherLock);
    if (! whyValid)
        return juce::String ("WHY ") + knobName (knob) + " (" + knobRangeText (knob)
             + "): hit LEARN first (full 25 seconds) and I teach from YOUR "
               "numbers, not a preset speech.";
    auto num = [] (float v, int dp = 0) { return juce::String (v, dp); };
    juce::String heard = juce::String (presetName (whySrc)) + ", "
        + (whyTrans > 3.5f ? "busy" : whyTrans < 1.2f ? "sparse" : "steady")
        + " (" + num (whyTrans, 1) + " hits/sec)";
    if (knob == Space)
        return "STEP " + juce::String (Space + 2) + "/7 WHY SPACE " + num (whySet[Space]) + "% (" + knobRangeText (Space)
            + "): I heard " + heard + ", so the room rings " + num (whyDecay, 1)
            + "s then gets out the way before your next line. Bigger SPACE = "
              "bigger/longer room, smaller = tighter and closer. Pre-delay "
            + juce::String ((int) std::round (whyPredelay)) + "ms is the gap first, so the word starts dry "
              "and upfront and the room blooms after it. Reverb is the room "
              "WASH around you, not repeats. Tap SPACE name = reverb only. NEXT: tap box, step 3 TIME.";
    if (knob == Time)
    {
        int ti = juce::jlimit (0, 4, (int) std::round (whySet[Time]));
        float ms = timeBeats (ti) * 60000.0f / juce::jmax (40.0f, whyBpm);
        return "STEP " + juce::String (Time + 2) + "/7 WHY TIME " + juce::String (timeName (ti)) + " (" + knobRangeText (Time)
            + ") = " + juce::String ((int) std::round (ms)) + "ms at " + num (whyBpm) + " BPM: the echo lands "
              "ON your grid, so it answers in the gaps instead of smearing the "
              "groove. Dotted 1/8 tucks between words (the classic), 1/4 answers "
              "after the line, 1/2 is wide and sparse. Delay is repeats you can "
              "COUNT, reverb is wash. Tap TIME name = one echo, hear placement. NEXT: tap box, step 4 ECHO.";
    }
    if (knob == Echo)
        return "STEP " + juce::String (Echo + 2) + "/7 WHY ECHO " + num (whySet[Echo]) + "% (" + knobRangeText (Echo)
            + "): feedback feeds the echo back into itself, " + num (whySet[Echo])
            + "% gives about 2-3 repeats then it dies clean. More ECHO = cave, "
              "words smear into each other; less = one slap and gone. Duck "
            + num (whyDuck, 1) + "dB dips the repeats under your voice and lets "
              "them bloom in the gaps. Tap ECHO name = repeats only, no room. NEXT: tap box, step 5 WET.";
    if (knob == Wet)
        return "STEP " + juce::String (Wet + 2) + "/7 WHY WET " + num (whySet[Wet]) + "% (" + knobRangeText (Wet)
            + "): WET is the balance, dry voice vs space. " + num (whySet[Wet])
            + "% keeps you upfront with the room/echo behind you; past ~35% the "
              "space starts singing lead. Wet is filtered (high-pass ~350Hz, "
              "low-pass ~7k) and ducked " + num (whyDuck, 1) + "dB, so no mud, "
              "no hiss. Words washing out? Pull WET down before SPACE. "
              "Tap WET name = space only, no dry. NEXT: tap box, step 6 OUTPUT.";
    return juce::String ("STEP 6/7 WHY OUTPUT ") + (whySet[Output] >= 0 ? "+" : "") + num (whySet[Output], 1)
        + "dB (" + knobRangeText (Output) + "): OUTPUT is YOUR trim, LEARN never "
          "touches it. Lesson #1 already happened: peak " + num (whyPeak, 1)
        + " staged " + (whyStage >= 0 ? "+" : "") + num (whyStage, 1)
        + " to about -12 before any space. A/B is loudness-matched and the "
          "ceiling holds -1, so OUTPUT is only the final push into Final Boss, "
          "never the fix for a hot input. Tap OUTPUT name = dry trim only. NEXT: tap box, step 7 reverb vs delay.";
}
juce::String GuttaKitchenTimerProcessor::reverbVsDelayLine() const
{
    const juce::ScopedLock sl (teacherLock);
    if (! whyValid)
        return "REVERB vs DELAY: reverb = the room wash around you (SPACE/WET), "
               "delay = countable repeats on tempo (TIME/ECHO). Hit LEARN and "
               "I show your exact split.";
    int ti = juce::jlimit (0, 4, (int) std::round (whySet[Time]));
    float ms = timeBeats (ti) * 60000.0f / juce::jmax (40.0f, whyBpm);
    return "REVERB vs DELAY: reverb (SPACE " + juce::String (whySet[Space], 0)
        + "%, decay " + juce::String (whyDecay, 1) + "s) is the room WASH, it "
          "glues you back into the beat. Delay (TIME " + juce::String (timeName (ti))
        + " = " + juce::String ((int) std::round (ms)) + "ms, ECHO " + juce::String (whySet[Echo], 0)
        + "%) is repeats you can COUNT, rhythm answering in the gaps. WET "
        + juce::String (whySet[Wet], 0) + "% sets how much of both, duck "
        + juce::String (whyDuck, 1) + "dB keeps you in front. Room glues, "
          "echo answers. Solo SPACE vs solo ECHO and hear the split.";
}

juce::AudioProcessorValueTreeState::ParameterLayout GuttaKitchenTimerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto add = [&l] (const char* id, const char* name, NormalisableRange<float> r, float def)
    { l.add (std::make_unique<AudioParameterFloat> (ParameterID{id,1}, name, r, def)); };
    // Fresh insert: every knob ZERO, A/red waiting. Only LEARN sets them.
    add ("space",  "SPACE",  { 0.0f, 100.0f, 1.0f }, 0.0f);  // room size / decay
    add ("time",   "TIME",   { 0.0f, 4.0f, 1.0f },   0.0f);  // echo division index
    add ("echo",   "ECHO",   { 0.0f, 70.0f, 1.0f },  0.0f);  // repeats / feedback %
    add ("wet",    "WET",    { 0.0f, 60.0f, 1.0f },  0.0f);  // how much space %
    add ("output", "OUTPUT", { -12.0f, 6.0f, 0.1f }, 0.0f); // trim, his hand, LEARN never touches
    l.add (std::make_unique<AudioParameterChoice> (ParameterID{"preset",1}, "PRESET",
        StringArray {"AUTO","VOCAL","HOOK","BEAT","HALL"}, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"ab",1}, "A/B (B=timed)", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"learn",1}, "LEARN", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID{"solo",1}, "SOLO",
        StringArray {"OFF","SPACE","TIME","ECHO","WET","OUTPUT"}, 0));
    return l;
}

GuttaKitchenTimerProcessor::GuttaKitchenTimerProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "GUTTA_KITCHEN_TIMER", createLayout())
{
    pSpace = apvts.getRawParameterValue ("space");
    pTime = apvts.getRawParameterValue ("time");
    pEcho = apvts.getRawParameterValue ("echo");
    pWet = apvts.getRawParameterValue ("wet");
    pOutput = apvts.getRawParameterValue ("output");
    pPreset = apvts.getRawParameterValue ("preset");
    pAb = apvts.getRawParameterValue ("ab");
    pLearn = apvts.getRawParameterValue ("learn");
    pSolo = apvts.getRawParameterValue ("solo");
    snapSmoothToParams();
}
GuttaKitchenTimerProcessor::~GuttaKitchenTimerProcessor() { cancelPendingUpdate(); stopTimer(); }

void GuttaKitchenTimerProcessor::snapSmoothToParams()
{
    smSpace = pSpace->load(); smTime = pTime->load(); smEcho = pEcho->load();
    smWet = pWet->load(); smOutput = pOutput->load();
    float beatSec = 60.0f / juce::jlimit (40.0f, 240.0f, bpm.load());
    smDelaySamples = timeBeats ((int) std::round (smTime)) * beatSec * (float) sr;
}
void GuttaKitchenTimerProcessor::resetAllForTest()
{
    for (auto& row : combs) for (auto& c : row) { std::fill (c.buf.begin(), c.buf.end(), 0.0f); c.lp = 0; }
    for (auto& row : allpasses) for (auto& a : row) std::fill (a.buf.begin(), a.buf.end(), 0.0f);
    for (int c = 0; c < 2; ++c)
    {
        std::fill (preBuf[c].begin(), preBuf[c].end(), 0.0f);
        std::fill (dlyBuf[c].begin(), dlyBuf[c].end(), 0.0f);
        dlyLp[c]=dlyHp[c]=dlyHpIn[c]=wetHp[c]=wetHpIn[c]=wetLp[c]=0;
    }
    duckEnv = 0; duckGain = 1.0f; rmsIn = rmsOut = matchCompDb = 0; matchGainLin = 1.0f;
    autoPeakHoldDb = -60.0f; stageDb = 0.0f; stageSmoothDb = 0.0f;
    inEnv = outEnv = wetEnv = 0; lowState = 0;
    snapSoloGains();
    snapSmoothToParams();
    abFade = pAb->load() > 0.5f ? 1.0f : 0.0f;
}

bool GuttaKitchenTimerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void GuttaKitchenTimerProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate > 0 ? sampleRate : 44100.0;
    // Freeverb-style room: 8 combs + 4 allpasses per ear, lengths scaled
    // to the sample rate, right ear offset for width. Allocated HERE only.
    static const int combLen[8]  = {1116,1188,1277,1356,1422,1491,1557,1617};
    static const int apLen[4]    = {556,441,341,225};
    double scale = sr / 44100.0;
    for (int c = 0; c < 2; ++c)
    {
        for (int i = 0; i < 8; ++i)
        {
            int len = juce::jmax (16, (int) std::round ((combLen[i] + (c ? 23 : 0)) * scale));
            if ((int) combs[c][i].buf.size() != len) { combs[c][i].buf.assign ((size_t) len, 0.0f); combs[c][i].idx = 0; combs[c][i].lp = 0; }
        }
        for (int i = 0; i < 4; ++i)
        {
            int len = juce::jmax (8, (int) std::round ((apLen[i] + (c ? 23 : 0)) * scale));
            if ((int) allpasses[c][i].buf.size() != len) { allpasses[c][i].buf.assign ((size_t) len, 0.0f); allpasses[c][i].idx = 0; }
        }
        int preLen = (int) (0.25 * sr) + 8;
        if ((int) preBuf[c].size() != preLen) { preBuf[c].assign ((size_t) preLen, 0.0f); }
        int dlyLen = (int) (4.0 * sr) + 8; // 1/2 note even at 40 BPM fits
        if ((int) dlyBuf[c].size() != dlyLen) { dlyBuf[c].assign ((size_t) dlyLen, 0.0f); }
    }
    if (! preparedOnce)
    {
        snapSmoothToParams();
        abFade = pAb->load() > 0.5f ? 1.0f : 0.0f;
        preparedOnce = true;
    }
    stageSmoothDb = stageDb.load(); // snap in the silence gap, no swell
    inEnv = outEnv = wetEnv = 0;
    learnWasOn = false;
    if (learnState.load() == (int) LearnState::Learning) learnResetRequest = true;
    setLatencySamples (0);
}
void GuttaKitchenTimerProcessor::releaseResources() { learnWasOn = false; }

void GuttaKitchenTimerProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 4, index);
    // Mash ANY preset (same one too): knobs ZERO, A/red waiting.
    // Only LEARN sets the timer.
    for (int k = 0; k < NumKnobs; ++k)
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
    if (auto* par = apvts.getParameter ("preset"))
        par->setValueNotifyingHost (par->convertTo0to1 ((float) index));
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("solo")) par->setValueNotifyingHost (0.0f);
    { const juce::ScopedLock sl (teacherLock); whyValid = false; }
    learnWasOn = false;
    pendingFinish = false; pendingNoSignal = false; learnResetRequest = false;
    stopTimer(); gliding = false;
    learnState = (int) LearnState::Idle;
    learnProgress = 0.0f;
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("GAIN STAGE first: peak sits about -12 (stage ")
            + juce::String (stageDb.load(), 1) + ") before any space | "
            + presetName (index) + " waiting zero/A/red - hit LEARN, I clock a full 25 seconds.";
}

void GuttaKitchenTimerProcessor::resetLearnCounters()
{
    learnSignal = learnTotal = learnSumSq = learnLowSq = 0;
    learnPeak = 0; prevEnv = 0; learnTransients = 0; learnArmed = true;
    onsetCount = 0; learnSamplePos = 0; lowState = 0;
    learnPresetAtStart = juce::jlimit (0, 4, (int) pPreset->load());
    learnProgress = 0.0f;
    learnState = (int) LearnState::Learning;
}
void GuttaKitchenTimerProcessor::startLearn()
{
    if (auto* par = apvts.getParameter ("solo")) par->setValueNotifyingHost (0.0f);
    pendingFinish = false; pendingNoSignal = false;
    stopTimer(); gliding = false;
    learnResetRequest = true;
    learnProgress = 0.0f;
    learnState = (int) LearnState::Learning;
    const juce::ScopedLock sl (teacherLock);
    teacher = "GAIN STAGE first, then TIMING... play it a full 25 seconds from the start or the middle hard part, turtle pace, I'm clocking your song.";
}
void GuttaKitchenTimerProcessor::handleAsyncUpdate()
{
    if (isNonRealtime()) return; // bounce freeze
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
        teacher = "GAIN STAGE first, then TIMING... play it a full 25 seconds from the start or the middle hard part, turtle pace, I'm clocking your song.";
    }
}

void GuttaKitchenTimerProcessor::finishLearn()
{
    double n = juce::jmax (1.0, learnSignal);
    float rmsDb  = (float) (10.0 * std::log10 (learnSumSq / n + 1e-12));
    float peakDb = juce::Decibels::gainToDecibels (learnPeak, -60.0f);
    float crest  = peakDb - rmsDb;
    float lowRatio = (float) (learnLowSq / juce::jmax (1e-12, learnSumSq));
    float transPerSec = (float) (learnTransients / juce::jmax (0.1, n / sr));

    // Tempo: host clock wins; else median onset gap folded into 70-160.
    float bpmEst = hostBpm > 20.0f ? hostBpm : 90.0f;
    if (hostBpm <= 20.0f && onsetCount >= 4)
    {
        double gaps[95]; int g = 0;
        for (int i = 1; i < onsetCount; ++i)
        {
            double gapSec = (double) (onsetAt[i] - onsetAt[i-1]) / sr;
            if (gapSec > 0.18 && gapSec < 2.0) gaps[g++] = gapSec;
        }
        if (g >= 3)
        {
            std::sort (gaps, gaps + g);
            double med = gaps[g / 2];
            double b = 60.0 / med;
            while (b < 70.0) b *= 2.0;
            while (b > 160.0) b /= 2.0;
            bpmEst = (float) b;
        }
    }
    bpmEst = std::round (juce::jlimit (60.0f, 180.0f, bpmEst));

    // Smart ears: what kind of song is this?
    int src = 1; // VOCAL: words upfront, classic dotted echo
    if (lowRatio > 0.55f && crest > 10.0f) src = 3;                    // BEAT
    else if (transPerSec < 1.2f && crest < 9.0f) src = 4;              // HALL: space to breathe
    else if (rmsDb > -13.0f && crest < 7.5f) src = 2;                  // HOOK: full + loud
    if (learnPresetAtStart != 0) src = learnPresetAtStart;
    detectedSource = src;

    // Repeat LEARN same song+preset: exact same numbers, no restage.
    {
        auto& s = sigs[learnPresetAtStart];
        if (s.valid && std::abs (crest - s.crest) <= 6.0f
            && std::abs (lowRatio - s.lowRatio) <= 0.30f
            && std::abs (transPerSec - s.transPerSec) <= 8.0f
            && std::abs (peakDb - s.peakDb) <= 6.0f)
        {
            startNumberGlide (s.set);
            storeWhy (s.set, s.src, s.transPerSec, s.crest, s.bpmEst, s.predelay,
                      0.35f * std::pow (10.0f, s.set[Space] / 100.0f),
                      s.src == 3 ? 6.0f : s.src == 4 ? 4.0f : 5.0f, s.stage, s.peakDb);
            stageDb = s.stage; learnPeakDb = s.peakDb; detectedSource = s.src;
            bpm = s.bpmEst; predelayMs = s.predelay; duckDb = s.src == 3 ? 6.0f : s.src == 4 ? 4.0f : 5.0f;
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
    stageDb = stage; learnPeakDb = peakDb; bpm = bpmEst;

    // Pro recipe, timed to the song (research 2026-12-16):
    // pre-delay = a 1/64 note (20-80ms) keeps words upfront; decay ends
    // before the next line (rap 0.6-1.2s, plate 1.2-2s, R&B longer);
    // echo dotted-1/8 classic, feedback 15-30% = 2-3 repeats; wet
    // high-passed ~350Hz + low-passed ~7k so space never muddies;
    // duck 4-6dB so the voice stays in front, space blooms in gaps.
    float beatMs = 60000.0f / bpmEst;
    float predelay = juce::jlimit (20.0f, 80.0f, beatMs / 16.0f);
    predelayMs = std::round (predelay);
    float space, echo, duck, wet; int timeIdx;
    if (src == 1)      { space = 35; timeIdx = 2; echo = 28; duck = 5.0f; wet = 18; } // VOCAL v6 sweet spot
    else if (src == 2) { space = 46; timeIdx = 1; echo = 30; duck = 5.0f; wet = 22; } // HOOK
    else if (src == 3) { space = 26; timeIdx = 1; echo = 20; duck = 6.0f; wet = 14; } // BEAT
    else               { space = 62; timeIdx = 2; echo = 26; duck = 4.0f; wet = 26; } // HALL
    // Busy songs get a shorter room so tails never smear the next line.
    if (transPerSec > 3.5f) space = juce::jmax (18.0f, space - 8.0f); // sweet-spot finder: busy = shorter room
    if (transPerSec < 1.2f) space = juce::jmin (70.0f, space + 8.0f);
    float decay = 0.35f * std::pow (10.0f, space / 100.0f); // SPACE map, see DSP
    decaySec = decay;
    float delayMs = timeBeats (timeIdx) * beatMs;

    duckDb = duck; // sweet-spot duck under hood, creative control stays his
    float set[NumKnobs] = { space, (float) timeIdx, echo, wet, pOutput->load() }; // OUTPUT his, untouched
    storeWhy (set, src, transPerSec, crest, bpmEst, predelayMs.load(), decay,
              duck, stage, peakDb);
    startNumberGlide (set);
    auto fmt = [] (float v) { return (v >= 0 ? "+" : "") + juce::String (v, 1); };
    juce::String line =
        "GAIN STAGED: peak " + juce::String (peakDb, 1) + " pulled " + fmt (stage)
        + " to about -12 first | TIMED 25 seconds at " + juce::String (bpmEst, 0)
        + " BPM, I HEARD " + juce::String (presetName (src)) + ": SPACE "
        + juce::String (set[0], 0) + "% (decay " + juce::String (decay, 1)
        + "s, pre-delay " + juce::String (predelayMs.load(), 0) + "ms) TIME "
        + juce::String (timeName (timeIdx)) + " (" + juce::String (delayMs, 0)
        + "ms) ECHO " + juce::String (set[2], 0) + "% WET "
        + juce::String (set[3], 0) + "% DUCK " + juce::String (duck, 1) + "dB under hood. "
        "RULES: 1 GAIN STAGE first, peak about -12 2 pre-delay = gap before the room, keeps words upfront "
        "3 decay/size = how long the room rings, done before the next line "
        "4 damping + filters keep the tail dark and clean, no mud, no hiss "
        "5 delay time syncs to tempo, dotted 1/8 is the classic "
        "6 feedback/ECHO = how many echoes, 2-3 is cooking "
        "7 DUCK dips the space under your voice, blooms in the gaps "
        "8 WET = how much space, a little goes far. OUTPUT trim stays yours. "
        "Chain: Timer after Pressure Cooker, Final Boss last seals it. "
        "Double-tap any slider to take control. WHY: tap OPEN, then tap "
        "this box to walk SPACE/TIME/ECHO/WET/OUTPUT + reverb-vs-delay. "
        "Tap a knob NAME to SOLO that one job, tap again off.";
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false; learnProgress = 1.0f;
    learnState = (int) LearnState::Learned;
    {
        LearnSig s; s.valid = true; s.peakDb = peakDb; s.stage = stage;
        s.crest = crest; s.lowRatio = lowRatio; s.transPerSec = transPerSec;
        s.bpmEst = bpmEst; s.predelay = predelayMs.load(); s.src = src; s.teacher = line;
        for (int k = 0; k < NumKnobs; ++k) s.set[k] = set[k];
        sigs[learnPresetAtStart] = s;
        if (learnPresetAtStart == 0) sigs[src] = s;
    }
    const juce::ScopedLock sl (teacherLock);
    teacher = line;
}

void GuttaKitchenTimerProcessor::startNumberGlide (const float target[NumKnobs])
{
    for (int k = 0; k < NumKnobs; ++k)
    {
        glideFrom[k] = apvts.getRawParameterValue (knobId (k))->load();
        glideTo[k] = target[k];
    }
    glideStep = 0; gliding = true;
    glideStartMs = juce::Time::getMillisecondCounterHiRes();
    startTimer (40);
}
void GuttaKitchenTimerProcessor::timerCallback()
{
    // Time-based, not callback-count: if the GUI thread is busy (other
    // plugins in the chain), delayed/coalesced callbacks still land the
    // numbers on schedule instead of leaving them half-glided.
    double elapsedMs = juce::Time::getMillisecondCounterHiRes() - glideStartMs;
    glideStep = juce::jlimit (0, glideSteps, (int) (elapsedMs / 40.0) + 1);
    float t = (float) glideStep / (float) glideSteps;
    float e = t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
    for (int k = 0; k < NumKnobs; ++k)
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (
                glideFrom[k] + (glideTo[k] - glideFrom[k]) * e));
    if (glideStep >= glideSteps) { stopTimer(); gliding = false; }
}
juce::String GuttaKitchenTimerProcessor::teacherLine()
{ const juce::ScopedLock sl (teacherLock); return teacher; }

void GuttaKitchenTimerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int chs = juce::jmin (2, buffer.getNumChannels());
    if (n == 0 || chs == 0) return;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm()) { hostBpm = (float) *b; if (learnState.load() != (int) LearnState::Learning) bpm = hostBpm; }

    bool learnOn = pLearn->load() > 0.5f && ! isNonRealtime(); // bounce freeze
    if (learnResetRequest.exchange (false)) resetLearnCounters();
    else if (learnOn && ! learnWasOn)
    {
        resetLearnCounters();
        pendingTeacherStart = true;
        triggerAsyncUpdate();
    }
    learnWasOn = learnOn;
    if ((pendingFinish.load() || pendingNoSignal.load()) && ! isNonRealtime())
        triggerAsyncUpdate();
    bool learning = learnState.load() == (int) LearnState::Learning
                    && ! pendingFinish.load() && ! pendingNoSignal.load();

    const float tgtSpace = sane (pSpace->load()), tgtTime = sane (pTime->load());
    const float tgtEcho = sane (pEcho->load()), tgtWet = sane (pWet->load());
    const float tgtOutput = sane (pOutput->load());
    const bool timed = pAb->load() > 0.5f;
    const float smCoef = 1.0f - std::exp (-1.0f / (0.040f * (float) sr));
    const int solo = soloMode();
    float tgtDryGain, tgtRoomGain, tgtEchoGain, tgtFbScale;
    soloTargets (solo, tgtDryGain, tgtRoomGain, tgtEchoGain, tgtFbScale);
    const float soloCoef = 1.0f - std::exp (-1.0f / (0.030f * (float) sr)); // glide, no pop
    const float abCoef = 1.0f - std::exp (-1.0f / (0.25f * (float) sr)); // A/B fade, no pop
    const float ceil = juce::Decibels::decibelsToGain (-1.0f);

    // AUTO GAIN-STAGE when put in: peak hold -> about -12, B only, slow.
    if (learnState.load() != (int) LearnState::Learned)
    {
        float rawPeak = 0;
        for (int c = 0; c < chs; ++c) rawPeak = juce::jmax (rawPeak, buffer.getMagnitude (c, 0, n));
        if (std::isfinite (rawPeak) && rawPeak > 0.003f)
        {
            float peakDb = juce::Decibels::gainToDecibels (rawPeak, -60.0f);
            autoPeakHoldDb = juce::jmax (peakDb, autoPeakHoldDb - 0.05f * (float) n / (float) sr);
            float candidate = std::round (juce::jlimit (-18.0f, 6.0f, -12.0f - autoPeakHoldDb) * 10.0f) / 10.0f;
            if (std::abs (candidate - stageDb.load()) > 0.5f) stageDb = candidate;
        }
    }
    {
        float c = 1.0f - std::exp (-(float) n / (0.9f * (float) sr));
        float step = c * (stageDb.load() - stageSmoothDb);
        float maxStep = (step < 0 ? 6.0f : 3.0f) * (float) n / (float) sr;
        stageSmoothDb = sane (stageSmoothDb + juce::jlimit (-maxStep, maxStep, step));
    }
    const float stageGain = juce::Decibels::decibelsToGain (stageSmoothDb);
    const float matchTgt = juce::Decibels::decibelsToGain (matchCompDb);
    const float matchCoef = 1.0f - std::exp (-1.0f / (0.030f * (float) sr));

    // Under-hood recipe from SPACE (block rate, smoothed per sample below):
    // decay 0.4s..3.2s, damping darker as room grows, pre-delay from LEARN
    // (or 30ms by hand), wet HP 350Hz / LP ~7k, echo HP 250 / LP 5.5k.
    float space01 = juce::jlimit (0.0f, 1.0f, smSpace / 100.0f);
    float decay = 0.35f * std::pow (10.0f, space01);
    decaySec = decay;
    float damp = 0.25f + 0.45f * space01;                 // comb lowpass amount
    float preMs = learnState.load() == (int) LearnState::Learned ? predelayMs.load() : 30.0f;
    int preSamples = juce::jlimit (1, (int) preBuf[0].size() - 2, (int) (preMs * 0.001f * (float) sr));
    float beatSec = 60.0f / juce::jlimit (40.0f, 240.0f, bpm.load());
    float delayTgt = timeBeats ((int) std::round (tgtTime)) * beatSec * (float) sr;
    delayTgt = juce::jlimit (64.0f, (float) dlyBuf[0].size() - 4.0f, delayTgt);
    auto onePole = [this] (float hz) { return 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * hz / (float) sr); };
    const float wetHpA = onePole (350.0f), wetLpA = onePole (7000.0f);
    const float dlyHpA = onePole (250.0f), dlyLpA = onePole (5500.0f);
    const float duckAtk = 1.0f - std::exp (-1.0f / (0.005f * (float) sr));
    const float duckRel = 1.0f - std::exp (-1.0f / (0.250f * (float) sr)); // blooms in gaps
    const float envAtk = 1.0f - std::exp (-1.0f / (0.003f * (float) sr));
    const float envRel = 1.0f - std::exp (-1.0f / (0.120f * (float) sr));

    float blockPeakIn = 0, blockPeakOut = 0, blockPeakWet = 0;
    double sumIn = 0, sumOut = 0;

    for (int i = 0; i < n; ++i)
    {
        smSpace += smCoef * (tgtSpace - smSpace);
        smTime += smCoef * (tgtTime - smTime);
        smEcho += smCoef * (tgtEcho - smEcho);
        smWet += smCoef * (tgtWet - smWet);
        smOutput += smCoef * (tgtOutput - smOutput);
        // Echo time glides (tape-style) instead of jumping: no click.
        smDelaySamples += 0.0008f * (delayTgt - smDelaySamples);
        smDryGain += soloCoef * (tgtDryGain - smDryGain);
        smRoomGain += soloCoef * (tgtRoomGain - smRoomGain);
        smEchoGain += soloCoef * (tgtEchoGain - smEchoGain);
        smFbScale += soloCoef * (tgtFbScale - smFbScale);
        matchGainLin += matchCoef * (matchTgt - matchGainLin);
        abFade += abCoef * ((timed ? 1.0f : 0.0f) - abFade);
        if (abFade < 0.0005f && ! timed) abFade = 0.0f;
        if (abFade > 0.9995f && timed) abFade = 1.0f;

        float orig[2] = {0,0}, dry[2] = {0,0};
        for (int c = 0; c < chs; ++c)
        {
            orig[c] = sane (buffer.getSample (c, i)); // NaN upstream can never kill the Timer
            dry[c] = orig[c] * stageGain;
        }
        if (chs == 1) { orig[1] = orig[0]; dry[1] = dry[0]; }
        blockPeakIn = juce::jmax (blockPeakIn, std::abs (orig[0]));

        if (learning)
        {
            float raw = orig[0];
            ++learnSamplePos;
            if (std::abs (raw) > 0.003f || learnSignal > 0)
            {
                learnSignal += 1;
                learnSumSq += (double) raw * raw;
                float a = onePole (200.0f);
                lowState += a * (raw - lowState);
                learnLowSq += (double) lowState * lowState;
                learnPeak = juce::jmax (learnPeak, std::abs (raw));
                float env = std::abs (raw);
                prevEnv += 0.02f * (env - prevEnv);
                if (learnArmed && prevEnv > 0.25f)
                {
                    ++learnTransients; learnArmed = false;
                    if (onsetCount < 96) onsetAt[onsetCount++] = learnSamplePos;
                }
                else if (! learnArmed && prevEnv < 0.12f) learnArmed = true;
            }
        }

        // DUCK detector hears the dry voice; wet dips, then blooms back.
        float det = juce::jmax (std::abs (dry[0]), std::abs (dry[1]));
        duckEnv += (det > duckEnv ? envAtk : envRel) * (det - duckEnv);
        float duckAmt = juce::jlimit (0.0f, 1.0f, (duckEnv - 0.03f) / 0.20f);
        float duckTgtGain = juce::Decibels::decibelsToGain (-duckDb.load() * duckAmt);
        duckGain += (duckTgtGain < duckGain ? duckAtk : duckRel) * (duckTgtGain - duckGain);
        if (! std::isfinite (duckGain)) duckGain = 1.0f;

        float mix01 = juce::jlimit (0.0f, 0.60f, smWet / 100.0f);
        float repeat01 = juce::jlimit (0.0f, 0.68f, smEcho / 100.0f) * smFbScale;
        float wet[2] = {0,0};

        for (int c = 0; c < 2; ++c)
        {
            // --- REVERB: pre-delay -> filtered combs -> allpasses ---
            auto& pb = preBuf[c];
            pb[(size_t) preIdx] = dry[c];
            float pre = pb[(size_t) ((preIdx - preSamples + (int) pb.size()) % (int) pb.size())];
            float roomIn = pre * 0.30f;
            float room = 0;
            for (int k = 0; k < 8; ++k)
            {
                auto& comb = combs[c][k];
                float out = comb.buf[(size_t) comb.idx];
                comb.lp += (1.0f - damp) * (out - comb.lp);       // damping: highs die first
                float g = std::exp (-6.9078f * (float) comb.buf.size() / (decay * (float) sr));
                comb.buf[(size_t) comb.idx] = sane (roomIn + comb.lp * juce::jmin (0.96f, g));
                comb.idx = (comb.idx + 1) % (int) comb.buf.size();
                room += out;
            }
            room *= 0.125f;
            for (int k = 0; k < 4; ++k)
            {
                auto& ap = allpasses[c][k];
                float bufOut = ap.buf[(size_t) ap.idx];
                float in = room;
                ap.buf[(size_t) ap.idx] = sane (in + bufOut * 0.5f);
                room = bufOut - in * 0.5f;
                ap.idx = (ap.idx + 1) % (int) ap.buf.size();
            }

            // --- DELAY: tempo echo, filtered feedback, ping-pong lean ---
            auto& db = dlyBuf[c];
            float readPos = (float) dlyIdx - smDelaySamples;
            while (readPos < 0) readPos += (float) db.size();
            int r0 = (int) readPos % (int) db.size();
            int r1 = (r0 + 1) % (int) db.size();
            float frac = readPos - std::floor (readPos);
            float echo = db[(size_t) r0] * (1.0f - frac) + db[(size_t) r1] * frac;
            wet[c] = room * (0.15f + 1.65f * space01) * smRoomGain
                   + echo * 0.75f * smEchoGain; // solo splits room vs echo clean

            // Wet filters: space stays clean, never mud, never hiss.
            wetHp[c] += wetHpA * (wet[c] - wetHp[c]);
            float hpOut = wet[c] - wetHp[c]; wetHpIn[c] = wet[c];
            wetLp[c] += wetLpA * (hpOut - wetLp[c]);
            wet[c] = sane (wetLp[c]);

            // Echo feedback path filtered darker each repeat.
            dlyHp[c] += dlyHpA * (echo - dlyHp[c]);
            float fbHp = echo - dlyHp[c]; dlyHpIn[c] = echo;
            dlyLp[c] += dlyLpA * (fbHp - dlyLp[c]);
            float cross = 0.0f; // filled below after both ears read
            (void) cross;
            db[(size_t) dlyIdx] = sane (dry[c] * 0.85f + dlyLp[c] * repeat01);
        }
        // Ping-pong kiss: a little of each echo crosses to the other ear.
        {
            float l = dlyBuf[0][(size_t) dlyIdx], r = dlyBuf[1][(size_t) dlyIdx];
            dlyBuf[0][(size_t) dlyIdx] = sane (l + r * repeat01 * 0.18f);
            dlyBuf[1][(size_t) dlyIdx] = sane (r + l * repeat01 * 0.18f);
        }
        preIdx = (preIdx + 1) % (int) preBuf[0].size();
        dlyIdx = (dlyIdx + 1) % (int) dlyBuf[0].size();

        for (int c = 0; c < chs; ++c)
        {
            float spaced = dry[c] * smDryGain + wet[c] * mix01 * 2.2f * duckGain;
            spaced *= matchGainLin * juce::Decibels::decibelsToGain (smOutput); // loudness-aware A/B + his trim
            float a = std::abs (spaced);
            if (a > 0.7f)
                spaced = std::copysign (0.7f + (ceil - 0.7f) * std::tanh ((a - 0.7f) / (ceil - 0.7f)), spaced);
            float out = abFade <= 0.0f ? orig[c]
                      : abFade >= 1.0f ? spaced
                      : orig[c] * (1.0f - abFade) + spaced * abFade;
            buffer.setSample (c, i, juce::jlimit (-ceil, ceil, sane (out)));
            blockPeakOut = juce::jmax (blockPeakOut, std::abs (buffer.getSample (c, i)));
            blockPeakWet = juce::jmax (blockPeakWet, std::abs (wet[c] * mix01 * duckGain));
        }
        sumIn += (double) orig[0] * orig[0];
        float o0 = buffer.getSample (0, i);
        sumOut += (double) o0 * o0;
    }

    if (learning)
    {
        learnTotal += n;
        learnProgress = (float) juce::jlimit (0.0, 1.0, learnSignal / (learnSeconds * sr));
        if (learnSignal >= learnSeconds * sr) { pendingFinish = true; triggerAsyncUpdate(); }
        else if ((learnSignal < 0.5 * sr && learnTotal >= 25.0 * sr) || learnTotal >= 60.0 * sr)
        {
            if (learnSignal >= 5.0 * sr) pendingFinish = true; else pendingNoSignal = true;
            triggerAsyncUpdate();
        }
    }

    // Loudness-aware servo: B rides at A's loudness, slow + rate-limited.
    {
        float blockRmsIn = std::sqrt ((float) (sumIn / n));
        float blockRmsOut = std::sqrt ((float) (sumOut / n));
        float c = 1.0f - std::exp (-(float) n / (1.2f * (float) sr));
        rmsIn = sane (rmsIn + c * (blockRmsIn - rmsIn));
        rmsOut = sane (rmsOut + c * (blockRmsOut - rmsOut));
        float target = 0.0f;
        if (solo == SoloNone && abFade > 0.5f && rmsIn > 0.003f && rmsOut > 0.003f)
            target = juce::jlimit (-9.0f, 9.0f,
                juce::Decibels::gainToDecibels (rmsIn, -60.0f)
              - juce::Decibels::gainToDecibels (rmsOut, -60.0f) + matchCompDb);
        if (std::abs (target - matchCompDb) > 0.25f)
        {
            float cs = 1.0f - std::exp (-(float) n / (2.5f * (float) sr));
            float step = cs * (target - matchCompDb);
            float maxStep = 1.0f * (float) n / (float) sr;
            matchCompDb = sane (matchCompDb + juce::jlimit (-maxStep, maxStep, step));
        }
    }

    float atk = 1.0f - std::exp (-(float) n / (0.010f * (float) sr));
    float rel = 1.0f - std::exp (-(float) n / (0.180f * (float) sr));
    inEnv += (blockPeakIn > inEnv ? atk : rel) * (blockPeakIn - inEnv);
    outEnv += (blockPeakOut > outEnv ? atk : rel) * (blockPeakOut - outEnv);
    wetEnv += (blockPeakWet > wetEnv ? atk : rel) * (blockPeakWet - wetEnv);
    inLevelDb = juce::Decibels::gainToDecibels (inEnv, -60.0f);
    outLevelDb = juce::Decibels::gainToDecibels (outEnv, -60.0f);
    wetLevelDb = juce::Decibels::gainToDecibels (wetEnv, -60.0f);
}

void GuttaKitchenTimerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    int ls = learnState.load();
    state.setProperty ("learnState", ls == (int) LearnState::Learning
                       ? (int) LearnState::Idle : ls, nullptr);
    state.setProperty ("teacher", teacherLine(), nullptr);
    state.setProperty ("detectedSource", detectedSource.load(), nullptr);
    state.setProperty ("stageDb", stageDb.load(), nullptr);
    state.setProperty ("learnPeakDb", learnPeakDb.load(), nullptr);
    state.setProperty ("bpm", bpm.load(), nullptr);
    state.setProperty ("predelayMs", predelayMs.load(), nullptr);
    state.setProperty ("duckDb", duckDb.load(), nullptr);
    state.setProperty ("sigVer", 1, nullptr);
    {
        const juce::ScopedLock sl (teacherLock);
        if (whyValid)
        {
            juce::String w = juce::String (whySrc);
            for (int k = 0; k < NumKnobs; ++k) w += "," + juce::String (whySet[k], 3);
            w += "," + juce::String (whyTrans,3) + "," + juce::String (whyCrest,3)
               + "," + juce::String (whyBpm,1) + "," + juce::String (whyPredelay,1)
               + "," + juce::String (whyDecay,3) + "," + juce::String (whyDuck,2)
               + "," + juce::String (whyStage,2) + "," + juce::String (whyPeak,2);
            state.setProperty ("why", w, nullptr);
        }
    }
    for (int k = 0; k < numPresets; ++k) if (sigs[k].valid)
    {
        juce::String s = juce::String (sigs[k].peakDb,3)+","+juce::String (sigs[k].stage,3)
            +","+juce::String (sigs[k].crest,3)+","+juce::String (sigs[k].lowRatio,3)
            +","+juce::String (sigs[k].transPerSec,3)+","+juce::String (sigs[k].src)
            +","+juce::String (sigs[k].bpmEst,1)+","+juce::String (sigs[k].predelay,1);
        for (int i = 0; i < NumKnobs; ++i) s += "," + juce::String (sigs[k].set[i],3);
        state.setProperty ("sig"+juce::String (k), s + "\n" + sigs[k].teacher, nullptr);
    }
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}
void GuttaKitchenTimerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (state.isValid())
        {
            apvts.replaceState (state);
            int ls = (int) state.getProperty ("learnState", (int) LearnState::Idle);
            if (ls == (int) LearnState::Learning) ls = (int) LearnState::Idle;
            learnState = juce::jlimit (0, 3, ls);
            detectedSource = juce::jlimit (1, 4, (int) state.getProperty ("detectedSource", 1));
            stageDb = juce::jlimit (-18.0f, 6.0f, sane ((float) state.getProperty ("stageDb", 0.0)));
            stageSmoothDb = stageDb.load();
            learnPeakDb = juce::jlimit (-60.0f, 0.0f, sane ((float) state.getProperty ("learnPeakDb", -60.0)));
            bpm = juce::jlimit (40.0f, 240.0f, sane ((float) state.getProperty ("bpm", 90.0)));
            predelayMs = juce::jlimit (0.0f, 120.0f, sane ((float) state.getProperty ("predelayMs", 30.0)));
            duckDb = juce::jlimit (0.0f, 12.0f, sane ((float) state.getProperty ("duckDb", 5.0)));
            bool sigOk = (int) state.getProperty ("sigVer", 0) == 1;
            for (int k = 0; k < numPresets; ++k)
            {
                sigs[k] = LearnSig {};
                if (! sigOk) continue;
                auto raw = state.getProperty ("sig"+juce::String (k), "").toString();
                if (raw.isEmpty()) continue;
                auto parts = juce::StringArray::fromTokens (raw.upToFirstOccurrenceOf ("\n",false,false), ",", "");
                if (parts.size() < 13) continue;
                LearnSig s; s.valid=true; s.peakDb=parts[0].getFloatValue();
                s.stage=juce::jlimit (-18.0f, 6.0f, parts[1].getFloatValue());
                s.crest=parts[2].getFloatValue(); s.lowRatio=parts[3].getFloatValue();
                s.transPerSec=parts[4].getFloatValue();
                s.src=juce::jlimit (1, 4, parts[5].getIntValue());
                s.bpmEst=parts[6].getFloatValue(); s.predelay=parts[7].getFloatValue();
                for (int i=0;i<NumKnobs;++i) s.set[i]=parts[8+i].getFloatValue();
                s.teacher = raw.fromFirstOccurrenceOf ("\n",false,false);
                sigs[k]=s;
            }
            {
                const juce::ScopedLock sl (teacherLock);
                whyValid = false;
                auto parts = juce::StringArray::fromTokens (
                    state.getProperty ("why", "").toString(), ",", "");
                if (parts.size() >= 14)
                {
                    whySrc = juce::jlimit (1, 4, parts[0].getIntValue());
                    for (int k = 0; k < NumKnobs; ++k) whySet[k] = parts[1+k].getFloatValue();
                    whyTrans = parts[6].getFloatValue(); whyCrest = parts[7].getFloatValue();
                    whyBpm = parts[8].getFloatValue(); whyPredelay = parts[9].getFloatValue();
                    whyDecay = parts[10].getFloatValue(); whyDuck = parts[11].getFloatValue();
                    whyStage = parts[12].getFloatValue(); whyPeak = parts[13].getFloatValue();
                    whyValid = true;
                }
            }
            snapSmoothToParams();
            snapSoloGains();
            abFade = pAb->load() > 0.5f ? 1.0f : 0.0f;
            pendingFinish = false; pendingNoSignal = false; learnResetRequest = false;
            stopTimer(); gliding = false;
            const juce::ScopedLock sl (teacherLock);
            teacher = state.getProperty ("teacher", teacher).toString();
        }
    }
}
juce::AudioProcessorEditor* GuttaKitchenTimerProcessor::createEditor()
{ return new GuttaKitchenTimerEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{ return new GuttaKitchenTimerProcessor(); }
