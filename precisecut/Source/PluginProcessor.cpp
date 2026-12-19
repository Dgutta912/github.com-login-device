#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <cstdlib>
#include <cstdio>

namespace
{
float finiteOr (float v, float fallback)
{ return std::isfinite (v) ? v : fallback; }
float paramOr (std::atomic<float>* p, float fallback)
{ return p != nullptr ? finiteOr (p->load(), fallback) : fallback; }
// v1.0.15 HARSH -6.3 fault: fresh LEARN can never set HARSH -6.3
// (computeSet raw clamp [-5,+0.3], then 0.80 ears + 0.20 genre
// target blend bounds it to about [-4.3,+0.1] after 0.1 rounding),
// yet a stale stored signature restored unclamped snapped it back
// on repeat LEARN. These are the exact legitimate per-band bounds
// of a LEARNED set: raw clamp blended with every genre target,
// rounded to 0.1. Restored/replayed signatures are clamped to
// them; manual knob travel (-9..+9) is untouched.
float clampLearnedSet (int b, float v)
{
    static const float lo[7] = { -5.2f, -4.2f, -4.3f, -1.5f, -1.5f, -0.7f, -0.7f };
    static const float hi[7] = {  0.0f,  0.1f,  0.1f,  1.0f,  0.9f,  1.4f,  1.4f };
    int i = juce::jlimit (0, 6, b);
    return std::round (juce::jlimit (lo[i], hi[i], finiteOr (v, 0.0f)) * 10.0f) / 10.0f;
}
float clampLearnedBreathe (float v) // genre target 4/5/6, hot law floor 6
{ return std::round (juce::jlimit (4.0f, 6.0f, finiteOr (v, 4.0f)) * 10.0f) / 10.0f; }
// Soft ceiling at -1 dB: linear below the knee, never busts, no hard-clip buzz.
float softCeil (float x)
{
    const float ceil = 0.89125094f; // -1 dB
    float a = std::abs (x);
    if (a <= 0.75f) return x;
    float over = (a - 0.75f) / (ceil - 0.75f);
    float y = 0.75f + (ceil - 0.75f) * std::tanh (over);
    return x < 0.0f ? -y : y;
}
// BUNDLE HAND-TO-HAND (own plugins only, local, no audio leaves machine):
// Rescue publishes temp/gutta-bundle-handshake.json {v,ts,origRel[7],postRel[7]}
// after LEARN. Precise, hearing the Rescue-cooked song, matches postRel to its
// measured band shape; on a fresh (<6hr, v1.0.21) close match it computes LEARN from
// the ORIGINAL song shape, so chain numbers = solo supposed honestly (it knows
// what upstream did, not faking). No/stale/mismatched handshake = audio-only
// read exactly as before (solo/other-DAW safe). Multi-instance: last Rescue
// LEARN wins; fingerprint match guards wrong-song use.
struct BundleHand { bool ok = false; float origRel[7] {}; float postRel[7] {};
                    float maxDiff = 99.0f; float origCrest = -1.0f; };
bool bundleOrigDb (float db[7], BundleHand* hand = nullptr)
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory)
                 .getChildFile ("gutta-bundle-handshake.json");
    if (! f.existsAsFile()) return false;
    auto v = juce::JSON::parse (f.loadFileAsString());
    if (! v.isObject()) return false;
    double ts = (double) v.getProperty ("ts", 0.0);
    double now = juce::Time::currentTimeMillis() / 1000.0;
    // v1.0.21: 6hr freshness (was 600s - a ~19min gap between Rescue
    // LEARN and Precise LEARN silently dropped the handshake).
    // v1.0.22 fingerprint guard: corr >= 0.90, rms <= 1.8, maxDiff <= 3.2. Age alone
    // never lets a wrong song in.
    if (ts <= 0 || now - ts > 21600.0 || now - ts < -60.0) return false;
    auto* orig = v.getProperty ("origRel", {}).getArray();
    auto* post = v.getProperty ("postRel", {}).getArray();
    if (orig == nullptr || post == nullptr || orig->size() != 7 || post->size() != 7) return false;
    float sorted[7]; for (int b = 0; b < 7; ++b) sorted[b] = db[b];
    std::sort (sorted, sorted + 7); float mid = sorted[3];
    float maxDiff = 0;
    double sumSqDiff = 0.0, sumMeas = 0.0, sumPost = 0.0;
    for (int b = 0; b < 7; ++b) { sumMeas += db[b] - mid; sumPost += (double) (*post)[b]; }
    const double meanMeas = sumMeas / 7.0, meanPost = sumPost / 7.0;
    double cov = 0.0, varMeas = 0.0, varPost = 0.0;
    for (int b = 0; b < 7; ++b)
    {
        const double meas = db[b] - mid, postRel = (double) (*post)[b], diff = meas - postRel;
        maxDiff = juce::jmax (maxDiff, (float) std::abs (diff));
        sumSqDiff += diff * diff;
        cov += (meas - meanMeas) * (postRel - meanPost);
        varMeas += (meas - meanMeas) * (meas - meanMeas);
        varPost += (postRel - meanPost) * (postRel - meanPost);
    }
    const double rms = std::sqrt (sumSqDiff / 7.0);
    const double corr = (varMeas > 1.0e-9 && varPost > 1.0e-9) ? cov / std::sqrt (varMeas * varPost) : ((varMeas <= 1.0e-9 && varPost <= 1.0e-9) ? 1.0 : 0.0);
    if (hand != nullptr)
    {
        hand->maxDiff = maxDiff;
        for (int b = 0; b < 7; ++b)
        { hand->origRel[b] = (float) (*orig)[b]; hand->postRel[b] = (float) (*post)[b]; }
        // Linked crest: upstream (Rescue) may publish the ORIGINAL
        // song crest. Chain crest after Rescue dynamics is not the
        // song's crest (Bounce -12: 18.11 chain vs 15.98 solo), so
        // the hot-master gate must read the original when the set
        // hands it over. Absent = robust percentile fallback.
        if (v.hasProperty ("origCrest"))
        {
            float c = (float) (double) v.getProperty ("origCrest", -1.0);
            if (c > 3.0f && c < 40.0f) hand->origCrest = c;
        }
    }
    if (corr < 0.90 || rms > 1.8 || maxDiff > 3.2f) return false;
    for (int b = 0; b < 7; ++b) db[b] = mid + (float) (*orig)[b];
    if (hand != nullptr) hand->ok = true;
    return true;
}
// LINKED GENRE HAND-TO-HAND: Precise publishes its song read so Boss/Timer
// share ONE brain (Christmas fault: Precise R&B vs Boss RAP separate reads).
void publishGenreHand (int genre, float bpm, int keyRoot, bool minor, const float rel[7],
                       float crestDb = -1.0f, float sideR = -1.0f,
                       const gutta::TempoKey* tk = nullptr)
{
    // MERGED: merge-publish, preserve pressureOrig/origCrest/origRel.
    juce::DynamicObject* obj = nullptr;
    auto v = gutta_hs::loadForPublish (obj);
    obj->setProperty ("v", 1);
    obj->setProperty ("ts", juce::Time::currentTimeMillis() / 1000.0);
    obj->setProperty ("genre", genre == 1 ? "GUTTA RAP" : genre == 2 ? "GUTTA R&B" : "ALL GENRES");
    if (bpm > 20.0f) obj->setProperty ("bpm", bpm); // never clobber tempo read
    if (keyRoot >= 0) obj->setProperty ("keyRoot", keyRoot);
    if (keyRoot >= 0) { obj->setProperty ("minor", minor);
                        obj->setProperty ("keyMinor", minor); }
    obj->setProperty ("src", "PRECISE");
    obj->removeProperty ("bossTs"); obj->removeProperty ("boss"); obj->removeProperty ("fingerprint");
    juce::Array<juce::var> r; for (int b = 0; b < 7; ++b) r.add (rel[b]);
    obj->setProperty ("preciseRel", r);
    // Song crest as Precise heard it (pre-Precise/Pressure EQ, so
    // Boss mastered/dynamic class reads the song, not the chain's
    // RMS-cut crest inflation). Boss consumes when genre locks.
    if (crestDb > 3.0f && crestDb < 40.0f) obj->setProperty ("preciseCrest", crestDb);
    // Song side share as Precise heard it (pre-Precise/Pressure):
    // Boss wide-dynamic tone reads this, not chain-narrowed side
    // (Stay chain -12 sideR .238 vs solo .415 flipped tone).
    if (sideR >= 0.0f && sideR <= 1.0f) obj->setProperty ("preciseSideR", sideR);
    if (tk != nullptr && tk->valid) gutta_hs::setTempo (obj, *tk, "PRECISE");
    gutta_hs::save (v);
}
}

const char* GuttaPreciseCutProcessor::bandName (int b)
{ static const char* n[] = {"MUD","BOXY","HARSH","WARMTH","PUNCH","PRESENCE","AIR"}; return n[b]; }
const char* GuttaPreciseCutProcessor::bandId (int b)
{ static const char* n[] = {"mud","boxy","harsh","warmth","punch","presence","air"}; return n[b]; }
float GuttaPreciseCutProcessor::bandFreq (int b)
{ static const float f[] = {300.0f,800.0f,4500.0f,160.0f,90.0f,3000.0f,14000.0f}; return f[b]; } // v1.0.5 distinct homes: mud 300 / boxy 800 / harsh 4.5k / warmth 160 shelf
// v1.0.8: face numbers match the DSP homes above (Q widths in processBlock).
const char* GuttaPreciseCutProcessor::bandFreqLabel (int b)
{ static const char* n[] = {"300 Hz","800 Hz","4.5 kHz","160 Hz","90 Hz","3.0 kHz","14 kHz"}; return n[b]; }
const char* GuttaPreciseCutProcessor::bandRangeLabel (int b)
{ static const char* n[] = {"200-450 Hz","550-1.2 kHz","3.5-5.8 kHz","90-280 Hz","55-150 Hz","1.8-5.0 kHz","10 kHz up"}; return n[b]; }
float GuttaPreciseCutProcessor::bandRangeLow (int b)
{ static const float f[] = {200.0f,550.0f,3500.0f,90.0f,55.0f,1800.0f,10000.0f}; return f[b]; }
float GuttaPreciseCutProcessor::bandRangeHigh (int b)
{ static const float f[] = {450.0f,1200.0f,5800.0f,280.0f,150.0f,5000.0f,20000.0f}; return f[b]; }
const char* GuttaPreciseCutProcessor::presetName (int i)
{ static const char* n[] = {"AUTO","GUTTA RAP","GUTTA R&B","GUTTA ALL GENRES"}; return n[juce::jlimit(0,3,i)]; }

juce::AudioProcessorValueTreeState::ParameterLayout GuttaPreciseCutProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto knob = [&l] (const char* id, const char* name, float def)
    { l.add (std::make_unique<AudioParameterFloat> (ParameterID{id,1}, name,
        NormalisableRange<float> (-9.0f, 9.0f, 0.1f), def)); }; // BAM travel, clearly audible
    // LEARN order on the face too: cuts first, then seasoning.
    // Fresh insert: every knob at zero, nothing turned before LEARN.
    knob ("mud","MUD",0.0f); knob ("boxy","BOXY",0.0f); knob ("harsh","HARSH",0.0f);
    knob ("warmth","WARMTH",0.0f); knob ("punch","PUNCH",0.0f);
    knob ("presence","PRESENCE",0.0f); knob ("air","AIR",0.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID{"breathe",1},"BREATHE",
        NormalisableRange<float> (-10.0f,10.0f,0.1f), 0.0f)); // bipolar, 0 middle
    l.add (std::make_unique<AudioParameterFloat> (ParameterID{"output",1},"OUTPUT",
        NormalisableRange<float> (-9.0f,9.0f,0.1f), 0.0f)); // bipolar, 0 middle
    l.add (std::make_unique<AudioParameterChoice> (ParameterID{"preset",1},"PRESET",
        StringArray {"AUTO","GUTTA RAP","GUTTA R&B","GUTTA ALL GENRES"}, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"ab",1},"A/B (B=carved)", false)); // fresh = A original
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"learn",1},"LEARN", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"sc1on",1},"SC1 VOCAL ON", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"sc2on",1},"SC2 KICK ON", false));
    return l;
}

GuttaPreciseCutProcessor::GuttaPreciseCutProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
        .withInput  ("VOCAL SIDECHAIN", juce::AudioChannelSet::stereo(), false)
        .withInput  ("KICK SIDECHAIN",  juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "GUTTA_PRECISE_CUT", createLayout())
{
    smartWorker.start ([this] { triggerAsyncUpdate(); });
    for (int b = 0; b < NumBands; ++b)
    {
        bandLevelDb[b] = -60.0f; dynCutDb[b] = 0.0f; snapEnergy[b] = 0.0; learnedRelDb[b] = 0.0f;
        bandParam[b] = apvts.getRawParameterValue (bandId (b));
    }
    breatheParam = apvts.getRawParameterValue ("breathe");
    outputParam  = apvts.getRawParameterValue ("output");
    abParam      = apvts.getRawParameterValue ("ab");
    presetParam  = apvts.getRawParameterValue ("preset");
    sc1Param     = apvts.getRawParameterValue ("sc1on");
    sc2Param     = apvts.getRawParameterValue ("sc2on");
    learnParam   = apvts.getRawParameterValue ("learn");
    checkTryBinding();
}

GuttaPreciseCutProcessor::~GuttaPreciseCutProcessor() { smartWorker.stop(); cancelPendingUpdate(); }

// MERGED smart worker helpers (message thread post/poll/apply).
void GuttaPreciseCutProcessor::clearSmart()
{
    smartGen.fetch_add (1); smartWorker.cancel();
    smartBpm = 0; smartAltBpm = 0; smartDisplayBpm = 0; smartKeyRoot = -1;
    smartBpmUnsure = smartMemberUnsure = smartKeyUnsure = true;
    smartReady = false; smartWords.clear(); lastTk = {};
    smartFeedStarted = false; smartFingerprintOk = false;
}
void GuttaPreciseCutProcessor::postSmartAnalyze()
{
    smartWorker.post (tempoEar.snapshot(), tempoEar.decimatedRate(), smartGen.load(), 0);
}
bool GuttaPreciseCutProcessor::pollSmart()
{
    gutta::TempoKey tk; int gen = 0, tag = 0;
    if (! smartWorker.takeResult (tk, gen, tag)) return false;
    if (gen != smartGen.load()) return false; // ZERO/preset/new LEARN won
    applySmartTk (tk);
    return true;
}
void GuttaPreciseCutProcessor::applySmartTk (gutta::TempoKey tk)
{
    // Hand-to-hand agreement: adopt a sure upstream read exactly
    // when fingerprint-matched; conflict stays flagged, never faked.
    auto hs = gutta_hs::readTempo (smartFingerprintOk);
    tk = gutta::reconcileTempoKey (tk, hs, gutta_hs::nowSec(), "PRECISE");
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
    if (learnState.load() == (int) LearnState::Learned)
    {
        publishGenreHand (detectedGenre.load(), smartBpm.load(),
                          tk.keyRoot, tk.minor, lastGenreRel,
                          lastGenreCrest, lastGenreSideR, &tk);
        const juce::ScopedLock sl (teacherLock);
        int cut = teacher.indexOf (" | SMART EAR");
        juce::String base = cut >= 0 ? teacher.substring (0, cut) : teacher;
        teacher = base + " | " + smartWords;
    }
}
bool GuttaPreciseCutProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto mainIn = layouts.getMainInputChannelSet();
    auto mainOut = layouts.getMainOutputChannelSet();
    if (mainIn != mainOut) return false;
    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo()) return false;
    for (int i = 1; i < layouts.inputBuses.size(); ++i)
    {
        auto sc = layouts.inputBuses[i];
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void GuttaPreciseCutProcessor::syncAudioState()
{
    // Insert / restart / restore: state synced, no jumps, short fade-in.
    // Stage is NOT reset (no stale-stage jump, no restage cut).
    stageSmoothDb = finiteOr (stageDb.load(), 0.0f);
    mixSmooth = paramOr (abParam, 0.0f) > 0.5f ? 1.0f : 0.0f;
    breatheSmooth = paramOr (breatheParam, 0.0f);
    outputSmoothDb = paramOr (outputParam, 0.0f);
    compSmoothDb = 0.0f;
    warmthSmooth = juce::jmax (0.0f, paramOr (bandParam[Warmth], 0.0f));
    presSmooth   = juce::jmax (0.0f, paramOr (bandParam[Presence], 0.0f));
    airSmooth    = juce::jmax (0.0f, paramOr (bandParam[Air], 0.0f));
    for (int b = 0; b < NumBands; ++b)
    { dynSmooth[b] = 0.0f; dynTarget[b] = 0.0f; dynCutDb[b] = 0.0f; lastTargetGain[b] = 999.0f; }
    coeffSync = true;
    coeffCounter = 0;
    activeSolo = solo.load(); soloBlend = activeSolo >= 0 ? 1.0f : 0.0f;
    for (int b = 0; b < NumBands; ++b)
        dynBreatheSmooth[b] = dynSc1Smooth[b] = dynSc2Smooth[b] = 0.0f;
    presFast[0] = presFast[1] = presSlow[0] = presSlow[1] = 0.0f;
    sc1External = sc2External = false;
    drySqEnv = wetSqEnv = 0.0;
    makeupCorrDb = makeupCorrSmoothDb = 0.0f;
    makeupAcquired = false;
    fadeGain = 0.0f;
}

void GuttaPreciseCutProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    for (auto& ch : eq) for (auto& f : ch) f.reset();
    for (auto& ch : soloEq) for (auto& f : ch) f.reset();
    for (int b = 0; b < NumBands; ++b)
    {
        ears[b].reset(); setBandpass (ears[b], bandFreq (b), 0.9f);
        ears[b].snapToTarget(); earEnv[b] = 0; bandLevelDb[b] = -60.0f;
    }
    sc1Env = sc2Env = inEnv = outEnv = 0;
    sc1LevelDb = sc2LevelDb = inLevelDb = outLevelDb = -60.0f;
    tempoEar.prepare (sr); // preallocate capture off-audio (merged)
    syncAudioState();
    setLatencySamples (0);
}

void GuttaPreciseCutProcessor::releaseResources() { fadeGain = 0.0f; }

// Coefficient setters write TARGETS only; the audio thread lerps the
// live coefficients toward them per sample (no step, no zipper).
void GuttaPreciseCutProcessor::setPeak (Biquad& f, float freq, float q, float gainDb)
{
    gainDb = juce::jlimit (-18.0f, 6.0f, finiteOr (gainDb, 0.0f));
    float A = std::pow (10.0f, gainDb / 40.0f);
    float w = 2.0f * juce::MathConstants<float>::pi * freq / (float) sr;
    float alpha = std::sin (w) / (2.0f * q), cw = std::cos (w);
    float a0 = 1.0f + alpha / A;
    f.tb0 = (1.0f + alpha * A) / a0; f.tb1 = -2.0f * cw / a0; f.tb2 = (1.0f - alpha * A) / a0;
    f.ta1 = -2.0f * cw / a0;         f.ta2 = (1.0f - alpha / A) / a0;
}
void GuttaPreciseCutProcessor::setShelf (Biquad& f, float freq, float gainDb, bool high)
{
    gainDb = juce::jlimit (-18.0f, 6.0f, finiteOr (gainDb, 0.0f));
    float A = std::pow (10.0f, gainDb / 40.0f);
    float w = 2.0f * juce::MathConstants<float>::pi * freq / (float) sr;
    float alpha = std::sin (w) / 2.0f * std::sqrt (2.0f), cw = std::cos (w);
    float sq = 2.0f * std::sqrt (A) * alpha;
    if (high)
    {
        float a0 = (A + 1.0f) - (A - 1.0f) * cw + sq;
        f.tb0 = A * ((A + 1.0f) + (A - 1.0f) * cw + sq) / a0;
        f.tb1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw) / a0;
        f.tb2 = A * ((A + 1.0f) + (A - 1.0f) * cw - sq) / a0;
        f.ta1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw) / a0;
        f.ta2 = ((A + 1.0f) - (A - 1.0f) * cw - sq) / a0;
    }
    else
    {
        float a0 = (A + 1.0f) + (A - 1.0f) * cw + sq;
        f.tb0 = A * ((A + 1.0f) - (A - 1.0f) * cw + sq) / a0;
        f.tb1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw) / a0;
        f.tb2 = A * ((A + 1.0f) - (A - 1.0f) * cw - sq) / a0;
        f.ta1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw) / a0;
        f.ta2 = ((A + 1.0f) + (A - 1.0f) * cw - sq) / a0;
    }
}
void GuttaPreciseCutProcessor::setBandpass (Biquad& f, float freq, float q)
{
    float w = 2.0f * juce::MathConstants<float>::pi * freq / (float) sr;
    float alpha = std::sin (w) / (2.0f * q), cw = std::cos (w), a0 = 1.0f + alpha;
    f.tb0 = alpha / a0; f.tb1 = 0; f.tb2 = -alpha / a0;
    f.ta1 = -2.0f * cw / a0; f.ta2 = (1.0f - alpha) / a0;
}

void GuttaPreciseCutProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 3, index);
    // Choosing ANY preset (ALL GENRES included) lines every knob back
    // to ZERO, A/red waiting. LEARN then learns that preset for real.
    for (int b = 0; b < NumBands; ++b)
        if (auto* par = apvts.getParameter (bandId (b))) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
    if (auto* par = apvts.getParameter ("breathe")) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
    // OUTPUT is Gutta's trim: preset choice and LEARN never reset it.
    if (auto* par = apvts.getParameter ("preset")) par->setValueNotifyingHost (par->convertTo0to1 ((float) index));
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false;
    learnArm = false;
    relearnFromZero = false;
    solo = SoloNone; // solo is a listen tool, never part of a preset/learn
    pendingFinish = pendingNoSignal = pendingProvisional = pendingStarted = false;
    clearSmart();
    learnState = (int) LearnState::Idle;
    learnProgress = 0.0f;
    // Auto gain stage STAYS (never cleared): beat already sits right.
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("GAIN STAGED first: beat sits about -12 under the hood (stage ")
            + juce::String (stageDb.load(), 1) + ", makeup brings B back under the red) before any EQ move | "
            + presetName (index) + " waiting zero/A/red - hit LEARN, I cut first, then season.";
}

void GuttaPreciseCutProcessor::zeroAll()
{
    // ZERO law (Gutta 2026-12-16): one click back to everything
    // zero / A original / LEARN red waiting. Every knob, BREATHE and
    // OUTPUT to zero, SC1/SC2 off, solo cleared. Preset choice and
    // the auto gain stage STAY (no crazy jump, beat already sits
    // right). Old learned memory is CLEARED: LEARN after ZERO
    // relearns fresh from zero on A - no instant B, no old numbers
    // snapping back while it learns. Only LEARN
    // sets the numbers again. DSP smoothing (A/B crossfade, coeff
    // lerp, gain smoothing) makes the click pop-free.
    for (int b = 0; b < NumBands; ++b)
        if (auto* par = apvts.getParameter (bandId (b))) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
    if (auto* par = apvts.getParameter ("breathe")) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
    if (auto* par = apvts.getParameter ("output")) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("sc1on")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("sc2on")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false;
    learnArm = false;
    relearnFromZero = true;
    for (auto& s : sigs) s.valid = false; // old numbers gone, relearn fresh
    for (int b = 0; b < NumBands; ++b) learnedRelDb[b] = 0.0f;
    solo = SoloNone;
    pendingFinish = pendingNoSignal = pendingProvisional = pendingStarted = false;
    clearSmart();
    learnState = (int) LearnState::Idle;
    learnProgress = 0.0f;
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("ZERO: everything back zero/A/LEARN red waiting - hit LEARN, only LEARN sets the numbers. Gain stage stays (stage ")
            + juce::String (stageDb.load(), 1) + ", beat sits about -12), preset stays - no crazy jump.";
}

void GuttaPreciseCutProcessor::startLearn()
{
    if (tryBlocked.load())
    {
        const juce::ScopedLock sl (teacherLock);
        teacher = "TRY COPY BLOCKED: this copy is bound to another Mac. Talk to Gutta.";
        return;
    }
    // Message thread: arm only. The audio thread resets its own ears
    // on the next block - no lock, no alloc, no host notify there.
    learnPresetAtStart = juce::jlimit (0, 3, (int) paramOr (presetParam, 0.0f));
    solo = SoloNone; // LEARN hears the whole song, solo cleared, numbers clean
    pendingFinish = pendingNoSignal = pendingProvisional = pendingStarted = false;
    clearSmart();
    learnProgress = 0.0f;
    learnState = (int) LearnState::Learning;
    learnArm = true;
    if (relearnFromZero.load())
    {
        // ZERO -> LEARN: relearn FROM ZERO. Knobs/breathe back to
        // zero and A stays live while it learns - B and the new
        // numbers only land when LEARN finishes. No old numbers.
        for (int b = 0; b < NumBands; ++b)
            if (auto* par = apvts.getParameter (bandId (b))) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
        if (auto* par = apvts.getParameter ("breathe")) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
        if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f);
        const juce::ScopedLock sl (teacherLock);
        teacher = "RELEARNING FROM ZERO on A... give me at least 40 seconds - numbers build fresh from zero, B lands when I finish.";
        return;
    }
    // B goes LIVE at LEARN start (slow pop-free crossfade in process):
    // he hears the numbers glide and the sidechains carve WHILE it
    // learns, not only after. A stays one press away for compare.
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
    const juce::ScopedLock sl (teacherLock);
    teacher = "LEARNING on B... give me at least 40 seconds - start or the middle hard part, not half the song. Sidechains carve live while I learn.";
}

void GuttaPreciseCutProcessor::snapshotLearn()
{
    for (int b = 0; b < NumBands; ++b)
        snapEnergy[b] = std::isfinite (learnEnergy[b]) ? learnEnergy[b] : 0.0;
    snapSignalSamples = learnSignalSamples;
    snapPeak = finiteOr (learnPeak, 0.0f); snapMonoEnergy = learnMonoEnergy; snapEnergySamples = learnEnergySamples;
    snapMidSq = learnMidSq; snapSideSq = learnSideSq;
    for (int i = 0; i < histBins; ++i) { snapHistPeak[i] = learnHistPeak[i]; snapHistRms[i] = learnHistRms[i]; }
    snapHistBlocks = learnHistBlocks;
}

void GuttaPreciseCutProcessor::finishLearnNowForTest()
{
    snapshotLearn();
    finishLearn();
}

void GuttaPreciseCutProcessor::computeSet (const float db[NumBands], int effGenre,
                                           float peakDb, float set[NumBands],
                                           float& breatheOut) const
{
    // v1.0.9 reference-profile deviations, not median-only: BOXY can
    // BE the median band (excess 0) and still need a real cut, and a
    // dark song's deficient PRESENCE/AIR must not earn a big boost.
    // Desired excess vs median per band; dev = excess - desired.
    float sorted[NumBands];
    for (int b = 0; b < NumBands; ++b) sorted[b] = db[b];
    std::sort (sorted, sorted + NumBands);
    float mid = sorted[NumBands / 2];
    auto excess = [&] (int b) { return db[b] - mid; };
    static const float desired[NumBands] = { 1.0f, -1.0f, -5.0f, 3.0f, 6.0f, -1.0f, -12.0f };
    auto dev = [&] (int b) { return excess (b) - desired[b]; };
    // Reference cuts tuned on the real Smoke That file (binary-
    // confirmed ear excess MUD +3.96 WARMTH +6.51 PUNCH +8.72):
    // base cuts sit a hair deeper so the real song lands the exact
    // target numbers MUD -3.3 WARMTH -1.1 PUNCH -0.7, same as the
    // Smoke-like fixture. Slopes/desired profile unchanged.
    set[Mud]   = juce::jlimit (-6.0f, 0.3f, -0.9f * juce::jmax (0.0f, dev (Mud))   - 0.91f - (effGenre == 2 ? 0.06f : 0.0f)); // R&B MUD margin: Game raw sat on -1.875 rounding edge, LUNA flipped -1.8
    set[Boxy]  = juce::jlimit (-5.0f, 0.3f, -0.8f * juce::jmax (0.0f, dev (Boxy))  - 0.9f);
    set[Harsh] = juce::jlimit (-5.0f, 0.3f, -0.8f * juce::jmax (0.0f, dev (Harsh)) - 0.9f);
    set[Warmth]   = juce::jlimit (-2.0f, 0.8f, -0.35f * dev (Warmth)   - 0.26f);
    set[Punch]    = juce::jlimit (-2.0f, 0.8f, -0.35f * dev (Punch)    - 0.25f);
    set[Presence] = juce::jlimit (-1.0f, 1.5f, -0.30f * dev (Presence));
    set[Air]      = juce::jlimit (-1.0f, 1.5f, -0.30f * dev (Air));
    static const float tgt[4][8] = {
        {0,0,0,0,0,0,0,0},
        {-2.0f,-1.2f,-1.0f,0.6f,1.4f,1.0f,0.8f,6.0f},
        {-1.2f,-0.8f,-1.6f,1.6f,0.7f,0.5f,0.6f,4.0f},
        {-1.5f,-1.0f,-0.8f,0.8f,1.0f,0.8f,0.7f,5.0f}};
    int eff = juce::jlimit (1, 3, effGenre);
    // Ears lead (0.80), genre target seasons (0.20) - targets must
    // not wash out what the ears heard.
    for (int b = 0; b < NumBands; ++b) set[b] = 0.80f * set[b] + 0.20f * tgt[eff][b];
    breatheOut = tgt[eff][7];
    // HOT-MASTER LAW: a song already mastered hot (crest <= 16.5 dB,
    // staging-invariant: gain-staging to -12 must not change numbers) gets
    // CUTS ONLY - no PRESENCE/AIR/WARMTH/PUNCH seasoning boost on a
    // burn, and BREATHE at least 6 so the dynamics carve for real.
    if (peakDb <= 16.5f)
    {
        set[Presence] = juce::jmin (set[Presence], 0.0f);
        set[Air]      = juce::jmin (set[Air], 0.0f);
        set[Warmth]   = juce::jmin (set[Warmth], 0.0f);
        set[Punch]    = juce::jmin (set[Punch], 0.0f);
        breatheOut    = juce::jmax (breatheOut, 6.0f);
    }
}

float GuttaPreciseCutProcessor::histPercentileDb (const long hist[histBins], double q) const
{
    if (snapHistBlocks <= 0) return -90.0f;
    double need = q * (double) snapHistBlocks;
    long acc = 0;
    for (int i = 0; i < histBins; ++i)
    {
        acc += hist[i];
        if (acc >= need) return -90.0f + (float) i * 0.5f + 0.25f; // bin centre
    }
    return 6.0f;
}
float GuttaPreciseCutProcessor::robustCrestDb (float rmsDb) const
{
    // chainfix3: hot-master gate crest. Absolute peak is one sample:
    // upstream Rescue transient boost at -12 staging inflated Bounce
    // crest 15.98 -> 18.11 and flipped the gate. The 99.5th-percentile
    // block peak (top ~0.2 s of blocks in a 40 s capture) reads the
    // song's real peak body, gain-invariant and upstream-robust.
    if (snapHistBlocks < 100) return 99.0f;
    return histPercentileDb (snapHistPeak, 0.995) - rmsDb;
}

float GuttaPreciseCutProcessor::gateCrestDb (const float dbIn[NumBands], float absCrestDb, float rmsDb) const
{
    // HOT-MASTER GATE CREST (chainfix3): the gate reads the SONG's
    // crest, not the chain's. Priority:
    // 1. Linked origCrest handed over by upstream (Rescue) when the
    //    bundle fingerprint matches -- exact original-song crest.
    // 2. Bundle-matched fallback (older upstream, no origCrest):
    //    Rescue transient boost inflates absolute crest at low
    //    staging (Bounce -12 chain 18.20 vs solo 16.01) while the
    //    robust p99.5 block-peak crest stays song-true (16.50).
    //    Robust crest alone cannot gate (Game dynamic R&B p99.5
    //    16.19, sparse peaks), so it must be confirmed by mastered
    //    low-end weight (PUNCH excess >= +2.5: Bounce +3.35, Game
    //    -0.97, Day 0.00, Stay -1.53) and absolute crest within
    //    upstream-inflation range (<=19; Rise dynamic chain 19.87
    //    stays un-hot). All features gain-invariant ratios.
    // 3. Solo: absolute crest exactly as before.
    float db[NumBands]; for (int b = 0; b < NumBands; ++b) db[b] = dbIn[b];
    BundleHand hand;
    if (! bundleOrigDb (db, &hand)) return absCrestDb;
    if (hand.origCrest > 0.0f) return hand.origCrest;
    float robust = robustCrestDb (rmsDb);
    if (robust < 90.0f && robust <= 16.75f && absCrestDb <= 19.0f
        && hand.origRel[Punch] >= 2.5f)
        return juce::jmin (robust, 16.5f); // bin-centre robust at the hot threshold
    return absCrestDb;
}

void GuttaPreciseCutProcessor::provisionalLearn()
{
    // Turtle LEARN, gradual numbers: while listening, the knobs glide
    // part-way toward what the ears hear so far. Final numbers at the
    // end are still exact (repeat LEARN = exact same numbers).
    if (learnState.load() != (int) LearnState::Learning) return;
    double signal = snapSignalSamples.load();
    if (signal < 1.5 * sr) return;
    float db[NumBands];
    for (int b = 0; b < NumBands; ++b)
    {
        double mean = snapEnergy[b].load() / juce::jmax (1.0, snapEnergySamples.load());
        db[b] = (float) (10.0 * std::log10 (juce::jmax (0.0, mean) + 1e-12));
        if (! std::isfinite (db[b])) return;
    }
    int key = learnPresetAtStart.load();
    float set[NumBands], breatheTgt = 0.0f;
    float peakDb = juce::Decibels::gainToDecibels (finiteOr (snapPeak.load(), 0.0f), -60.0f);
    double rms = std::sqrt (snapMonoEnergy.load() / juce::jmax (1.0, snapSignalSamples.load())); // v1.0.14 signal-only crest
    float rmsDb = juce::Decibels::gainToDecibels ((float) rms, -60.0f);
    float crestDb = gateCrestDb (db, peakDb - rmsDb, rmsDb); // same gate read as finish, no glide overshoot
    // v1.0.21: glide toward the SAME handshake-corrected original
    // shape finishLearn() uses. Before, gate crest saw the handshake
    // (inside gateCrestDb's copy) but computeSet got the raw
    // chain-measured shape, so knobs glided wrong all LEARN then
    // jumped at the finish. Crest first (it fingerprint-matches the
    // measured shape), then swap db to the original shape.
    bundleOrigDb (db);
    computeSet (db, detectedGenre.load(), crestDb, set, breatheTgt); // PRESET LAW: flavor only, numbers from song
    const float glide = 0.35f; // turtle steps, B live: no audible step/pop
    for (int b = 0; b < NumBands; ++b)
    {
        float cur = paramOr (bandParam[b], 0.0f);
        float next = std::round ((cur + glide * (set[b] - cur)) * 10.0f) / 10.0f;
        if (auto* par = apvts.getParameter (bandId (b)))
            par->setValueNotifyingHost (par->convertTo0to1 (next));
    }
    float curB = paramOr (breatheParam, 0.0f);
    float nextB = std::round ((curB + glide * (breatheTgt - curB)) * 10.0f) / 10.0f;
    if (auto* par = apvts.getParameter ("breathe"))
        par->setValueNotifyingHost (par->convertTo0to1 (nextB));
}

void GuttaPreciseCutProcessor::handleAsyncUpdate()
{
    // Message thread: every host notification / String / lock lives here.
    if (isNonRealtime()) return; // bounce freeze: no flip/publish mid-bounce
    pollSmart();
    if (pendingFinish.exchange (false))
    { pendingProvisional = false; pendingStarted = false; finishLearn(); return; }
    if (pendingNoSignal.exchange (false))
    {
        pendingProvisional = false; pendingStarted = false;
        learnState = (int) LearnState::NoSignal;
        if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f); // back to A waiting
        if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
        learnWasOn = false;
        const juce::ScopedLock sl (teacherLock);
        teacher = "NO SIGNAL - play the beat, then LEARN again.";
        return;
    }
    if (pendingStarted.exchange (false))
    {
        if (relearnFromZero.load())
        {
            // Host-automation LEARN after ZERO: same law - zero/A
            // while learning, B only at the finish.
            for (int b = 0; b < NumBands; ++b)
                if (auto* par = apvts.getParameter (bandId (b))) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
            if (auto* par = apvts.getParameter ("breathe")) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
            if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f);
            const juce::ScopedLock sl (teacherLock);
            teacher = "RELEARNING FROM ZERO on A... give me at least 40 seconds - numbers build fresh from zero, B lands when I finish.";
        }
        else
        {
            // Host-automation LEARN: B live too (message thread notify).
            if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
            const juce::ScopedLock sl (teacherLock);
            teacher = "LEARNING on B... give me at least 40 seconds - start or the middle hard part, not half the song. Sidechains carve live while I learn.";
        }
    }
    if (pendingProvisional.exchange (false)) provisionalLearn();
}

juce::String GuttaPreciseCutProcessor::smartEarLine()
{
    return smartWords; // V3 words: displayBpm + family + unsure truth
}
void GuttaPreciseCutProcessor::finishLearn()
{
    // Message thread only. Reads the atomic snapshot, never audio state.
    // v1.0.15: a provisional queued before the finish must never
    // glide the finished numbers afterwards (stale-provisional race).
    pendingProvisional = false;
    pendingStarted = false;
    postSmartAnalyze(); // worker; numbers land now, words/publish follow
    float db[NumBands], sorted[NumBands];
    double signal = snapSignalSamples.load();
    for (int b = 0; b < NumBands; ++b)
    {
        double mean = snapEnergy[b].load() / juce::jmax (1.0, snapEnergySamples.load());
        db[b] = (float) (10.0 * std::log10 (juce::jmax (0.0, mean) + 1e-12));
        if (! std::isfinite (db[b])) db[b] = -120.0f;
        sorted[b] = db[b];
    }
    std::sort (sorted, sorted + NumBands);
    float mid = sorted[NumBands / 2];
    float measRel[NumBands]; for (int b = 0; b < NumBands; ++b) measRel[b] = db[b] - mid;
    float measDb[NumBands]; for (int b = 0; b < NumBands; ++b) measDb[b] = db[b];
    BundleHand hand;
    bool bundleHand = bundleOrigDb (db, &hand); // chain: compute from original song shape
    smartFingerprintOk = bundleHand;
    if (bundleHand) { for (int b = 0; b < NumBands; ++b) sorted[b] = db[b];
        std::sort (sorted, sorted + NumBands); mid = sorted[NumBands / 2]; }
    float rel[NumBands]; for (int b = 0; b < NumBands; ++b) rel[b] = db[b] - mid;
    float peakDbNow = juce::Decibels::gainToDecibels (finiteOr (snapPeak.load(), 0.0f), -60.0f);
    int key = 0; // PRESET LAW: signature/numbers preset-independent; preset = flavor only
    // Repeat LEARN, same song + same preset: EXACT same numbers held.
    // No drift, no restage, no volume cut.
    if (sigs[key].valid && sigs[key].sigVersion == sigVersionCurrent)
    {
        // Defence in depth: even a current-stamp signature is
        // clamped to legitimate learned bounds before replay.
        for (int b = 0; b < NumBands; ++b)
            sigs[key].set[b] = clampLearnedSet (b, sigs[key].set[b]);
        sigs[key].breathe = clampLearnedBreathe (sigs[key].breathe);
        float maxDiff = 0;
        double sumSqDiff = 0.0;
        for (int b = 0; b < NumBands; ++b)
        {
            const double diff = (double) rel[b] - (double) sigs[key].rel[b];
            maxDiff = juce::jmax (maxDiff, (float) std::abs (diff));
            sumSqDiff += diff * diff;
        }
        const double rms = std::sqrt (sumSqDiff / (double) NumBands);
        if (maxDiff <= 2.2f && rms <= 1.2) // v1.0.22 signature guard: maxDiff <= 2.2, rms <= 1.2
        {
            for (int b = 0; b < NumBands; ++b)
                if (auto* par = apvts.getParameter (bandId (b)))
                    par->setValueNotifyingHost (par->convertTo0to1 (sigs[key].set[b]));
            if (auto* par = apvts.getParameter ("breathe"))
                par->setValueNotifyingHost (par->convertTo0to1 (sigs[key].breathe));
            stageDb = sigs[key].stage; learnPeakDb = sigs[key].peakDb;
            learnCrestDb = sigs[key].crestDb;
            for (int b = 0; b < NumBands; ++b) learnedRelDb[b] = sigs[key].rel[b];
            stageAcquired = true;
            detectedGenre = sigs[key].genre;
            // Repeat LEARN still hands genre/crest to the set:
            // Boss must never read a stale song's genre because
            // Precise replayed its signature instead of publishing.
            for (int b = 0; b < NumBands; ++b) lastGenreRel[b] = sigs[key].rel[b];
            lastGenreCrest = sigs[key].crestDb; lastGenreSideR = sigs[key].sideR;
            publishGenreHand (sigs[key].genre, smartBpm.load(), smartKeyRoot.load(),
                              smartKeyMinor.load(), sigs[key].rel, sigs[key].crestDb, sigs[key].sideR);
            if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
            if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
            learnWasOn = false; learnProgress = 1.0f; relearnFromZero = false;
            learnState = (int) LearnState::Learned;
            const juce::ScopedLock sl (teacherLock);
            teacher = sigs[key].teacher + " | LEARN AGAIN: same song, same numbers held.";
            return;
        }
    }
    // Smart ears read the genre/vibe through the dynamics.
    int genre;
    {
        auto excess = [&] (int b) { return db[b] - mid; };
        float lowHit = excess (Punch) + excess (Mud), smooth = excess (Warmth) - excess (Harsh);
        // RAP before R&B when punch+mud dominate, regardless of the
        // warmth bed (a hot rap master read R&B on warmth alone).
        // Presence guard is -6, not -4: Smoke That's middle section
        // (punch +4.88, mud +2.76, presence -4.65) is still rap -
        // buried words do not turn a punch/mud song into R&B.
        bool rapDominant = excess (Punch) > 4.5f && excess (Mud) > 1.5f
                        && excess (Presence) > -6.0f;
        // Slow R&B, light-low + bright sheen (Game On Me, like the
        // Final Boss fix): light kick (punch excess low), air sheen
        // present instead of buried dark, harsh not stabbing over
        // the middle, words up front. Its warmth sits AT the middle
        // (excess 0), so the old warmth/smooth rule never fired and
        // it read ALL GENRES. Checked before the smooth rule, after
        // rap-dominant: a heavy punch/mud song can never be stolen.
        // Balanced ALL material fails it (harsh over the middle,
        // sheen weaker) and still reads ALL GENRES.
        bool slowRnB = excess (Punch) < 2.5f && excess (Air) > -8.4f
                    && excess (Harsh) < 0.25f && excess (Presence) > -2.5f;
        // Rescue-brightened R&B (Stay after Bad Take Rescue v1.0.37
        // CLEAN+1.5/DE-BOX+2/CLEAR+0.9): Rescue lifts harsh/presence/
        // air and cuts mud/punch, so slowRnB's harsh guard fails and
        // it fell to ALL GENRES (BREATHE 5, WARMTH +0.8). Light low
        // end + words up front + sheen present is still R&B even when
        // harsh rides over the middle from the rescue. Balanced ALL
        // material has punch/mud near the middle, not under it.
        bool brightRnB = excess (Punch) < -0.5f && excess (Mud) < 1.0f
                    && excess (Presence) > 0.5f && excess (Air) > -5.0f
                    && excess (Harsh) < 2.5f;
        genre = rapDominant ? 1
              : (slowRnB || brightRnB) ? 2
              : (excess (Warmth) > 5.5f && smooth > 2.0f && excess (Harsh) < 1.0f) ? 2
              : (lowHit > 3.0f && excess (Presence) > -2.0f) ? 1
              : (smooth > 2.0f && excess (Harsh) < 1.0f) ? 2 : 3;
        detectedGenre = genre; // genre read separate from flavor preset; preset param stays his pick
    }
    float set[NumBands], breatheSet = 0.0f;
    double rmsF = std::sqrt (snapMonoEnergy.load() / juce::jmax (1.0, snapSignalSamples.load())); // v1.0.14 crest over signal only: silence-before-play must not un-hot a hot master
    float rmsDbF = juce::Decibels::gainToDecibels ((float) rmsF, -60.0f);
    float crestDbF = peakDbNow - rmsDbF;
    float gateCrest = gateCrestDb (measDb, crestDbF, rmsDbF); // song crest, not chain crest
    double midSideTot = snapMidSq.load() + snapSideSq.load();
    float songSideR = midSideTot > 0 ? (float) (snapSideSq.load() / midSideTot) : -1.0f;
    computeSet (db, genre, gateCrest, set, breatheSet); // PRESET LAW
    if (auto* par = apvts.getParameter ("breathe"))
        par->setValueNotifyingHost (par->convertTo0to1 (breatheSet));
    // Under-hood gain staging first: pull the raw peak to about -12
    // before the EQ works. Makeup after the EQ keeps B level with A,
    // so staging teaches headroom without a volume cut.
    float peakDb = peakDbNow;
    float stage = juce::jlimit (-18.0f, 18.0f, -12.0f - peakDb);
    stage = std::round (stage * 10.0f) / 10.0f;
    learnPeakDb = peakDb; learnCrestDb = crestDbF;
    stageDb = stage;
    stageAcquired = true;
    if (std::getenv ("GUTTA_TRACE")) { fprintf (stderr, "TRACE PRECISE genre=%d crest=%.2f peak=%.2f rel=", genre, crestDbF, peakDbNow);
        for (int b = 0; b < NumBands; ++b) fprintf (stderr, "%.3f ", rel[b]);
        fprintf (stderr, "rawSet="); for (int b = 0; b < NumBands; ++b) fprintf (stderr, "%.4f ", set[b]);
        fprintf (stderr, "breathe=%.2f bundle=%d gateCrest=%.2f sideR=%.3f maxDiff=%.3f origCrest=%.2f measRel=", breatheSet, (int) bundleHand, gateCrest, songSideR, hand.maxDiff, hand.origCrest);
        for (int b = 0; b < NumBands; ++b) fprintf (stderr, "%.3f ", measRel[b]);
        fprintf (stderr, "pkCrest p90=%.2f p95=%.2f p99=%.2f p995=%.2f rmsCrest p50=%.2f p90=%.2f p95=%.2f p99=%.2f histBlk=%ld\n",
            histPercentileDb (snapHistPeak, 0.90) - rmsDbF, histPercentileDb (snapHistPeak, 0.95) - rmsDbF,
            histPercentileDb (snapHistPeak, 0.99) - rmsDbF, histPercentileDb (snapHistPeak, 0.995) - rmsDbF,
            histPercentileDb (snapHistRms, 0.50) - rmsDbF, histPercentileDb (snapHistRms, 0.90) - rmsDbF,
            histPercentileDb (snapHistRms, 0.95) - rmsDbF, histPercentileDb (snapHistRms, 0.99) - rmsDbF,
            snapHistBlocks); }
    juce::String line = "GAIN STAGED: peak " + juce::String (peakDb, 1)
        + " pulled " + (stage >= 0 ? "+" : "") + juce::String (stage, 1)
        + " to about -12 before EQ, makeup brings B back under the red | CUT FIRST: ";
    for (int b = 0; b < NumBands; ++b)
    {
        set[b] = std::round (set[b] * 10.0f) / 10.0f;
        if (set[b] == 0.0f) set[b] = 0.0f; // never teach -0.0
        if (auto* par = apvts.getParameter (bandId (b)))
            par->setValueNotifyingHost (par->convertTo0to1 (set[b]));
        line += juce::String (bandName (b)) + " " + (set[b] >= 0 ? "+" : "") + juce::String (set[b], 1)
              + (b < NumBands - 1 ? "  " : " - delicious.");
    }
    if (gateCrest <= 16.5f)
        line += " | HOT MASTER LAW: hot master, no presence/air boost, cut first - "
                "PRESENCE/AIR/WARMTH/PUNCH held at zero or under, BREATHE 6+ carves. "
                "Seasoning a burn makes it worse; cuts make room.";
    if (bundleHand) line += " | HAND TO HAND: Rescue told me the original song shape, numbers sit solo-right in the chain.";
    line += " | 6 RULES: 1 cut before boost 2 cut narrow, boost wide "
            "3 small moves win 4 fix mud/boxy/harsh first "
            "5 season last, taste it 6 A/B it, trust your ear.";
    for (int b = 0; b < NumBands; ++b) learnedRelDb[b] = rel[b];
    if (smartBpm.load() > 0) line += " | " + smartEarLine();
    line += " | STEP-BY-STEP: tap the producer box - each step says what I did, why right then, and the next step. No why saved for the end.";
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false;
    learnProgress = 1.0f;
    relearnFromZero = false;
    learnState = (int) LearnState::Learned;
    {
        LearnSig s; s.valid = true; s.sigVersion = sigVersionCurrent;
        s.peakDb = peakDb; s.stage = stage;
        s.genre = genre; s.teacher = line; s.breathe = breatheSet; s.crestDb = gateCrest; s.sideR = songSideR;
        for (int b = 0; b < NumBands; ++b) { s.rel[b] = rel[b]; s.set[b] = clampLearnedSet (b, set[b]); }
        s.breathe = clampLearnedBreathe (s.breathe);
        sigs[0] = s; // one song signature, every flavor
    }
    for (int b = 0; b < NumBands; ++b) lastGenreRel[b] = rel[b];
    lastGenreCrest = gateCrest; lastGenreSideR = songSideR;
    publishGenreHand (genre, smartBpm.load(), smartKeyRoot.load(), smartKeyMinor.load(), rel, gateCrest, songSideR);
    const juce::ScopedLock sl (teacherLock);
    teacher = line;
}

juce::StringArray GuttaPreciseCutProcessor::whyLessons()
{
    // Deeper WHY for every move, tied to the learned numbers on the
    // knobs right now + what the ears heard. Message thread only.
    auto val = [this] (int b) { return paramOr (bandParam[b], 0.0f); };
    auto sgn = [] (float v) { return (v >= 0 ? "+" : "") + juce::String (v, 1); };
    auto heard = [this] (int b)
    { float r = learnedRelDb[b].load();
      return juce::String ("ears heard it ") + (r >= 0 ? "+" : "") + juce::String (r, 1)
           + " dB vs the middle"; };
    float br = paramOr (breatheParam, 0.0f);
    bool sc1 = paramOr (sc1Param, 0.0f) > 0.5f, sc2 = paramOr (sc2Param, 0.0f) > 0.5f;
    juce::StringArray L;
    bool hotMaster = learnCrestDb.load() <= 16.5f;
    L.add ("GAIN-STAGE WHY: peak " + juce::String (learnPeakDb.load(), 1) + " staged "
        + sgn (stageDb.load()) + " to about -12 before EQ - headroom so cuts/boosts work clean and never clip; makeup brings B back under the red so louder never fools your ear."
        + (hotMaster ? " HOT MASTER LAW: hot master, no presence/air boost, cut first - this song came in already mastered hot, so PRESENCE/AIR/WARMTH/PUNCH stay at zero or under and BREATHE sits 6+; seasoning a burn makes it worse." : ""));
    L.add ("MUD WHY " + sgn (val (Mud)) + " at 300 Hz (200-450): " + heard (Mud)
        + ". Mud piles over the kick and the words, so I cut it narrow FIRST - the song clears up without thinning the bass base under it (PUNCH 90 stays).");
    L.add ("BOXY WHY " + sgn (val (Boxy)) + " at 800 Hz (550-1.2 kHz): " + heard (Boxy)
        + ". Boxy is cardboard/room honk sitting where the voice lives - cutting it opens the vocal pocket instead of turning the vocal up into the honk.");
    L.add ("HARSH WHY " + sgn (val (Harsh)) + " at 4.5 kHz (3.5-5.8 kHz): " + heard (Harsh)
        + ". Harsh is the stab that tires ears fast - tame it before seasoning so PRESENCE and AIR can shine without pain.");
    L.add ("WARMTH WHY " + sgn (val (Warmth)) + " at 160 Hz (90-280): " + heard (Warmth)
        + ". Warmth is body and glow, seasoned AFTER the cuts - a small lift fattens the low-mids; too much turns back into mud, so it stays small."
        + (hotMaster ? " Hot master: no warmth boost, cut first." : ""));
    L.add ("PUNCH WHY " + sgn (val (Punch)) + " at 90 Hz (55-150): " + heard (Punch)
        + ". Punch is kick weight and hit - lifted last, wide and small, because the mud above it is already out of its way."
        + (hotMaster ? " Hot master: no punch boost, cut first." : ""));
    L.add ("PRESENCE WHY " + sgn (val (Presence)) + " at 3.0 kHz (1.8-5.0 kHz): " + heard (Presence)
        + ". Presence puts words up front so they read clear - it only works because BOXY and HARSH stopped crowding it first."
        + (hotMaster ? " Hot master, no presence boost, cut first - zero here is the right number, not a miss." : ""));
    L.add ("AIR WHY " + sgn (val (Air)) + " at 14 kHz shelf (10 kHz up): " + heard (Air)
        + ". Air is shine and breath on top, seasoned dead last - with HARSH tamed it sparkles clean instead of hissing."
        + (hotMaster ? " Hot master, no air boost, cut first - zero here is the right number, not a miss." : ""));
    L.add ("BREATHE WHY " + sgn (br) + ": dynamics, not a fixed scoop - when MUD/BOXY/HARSH get hot in the moment BREATHE cuts deeper, then lets go, so the song breathes instead of sitting carved flat. 0 = off, + = more movement, - = calms/fills back.");
    L.add (juce::String ("SC1 VOCAL WHY ") + (sc1 ? "ON" : "OFF")
        + ": when the vocal hits (sidechain, or the internal PRESENCE ear if nothing is hooked up) it carves PRESENCE and BOXY for that moment so words sit in the beat, then the beat comes back between lines. Works during LEARN and after, no toggling.");
    L.add (juce::String ("SC2 KICK WHY ") + (sc2 ? "ON" : "OFF")
        + ": when the kick hits (sidechain, or the internal PUNCH ear) it ducks MUD and PUNCH for that moment so kick and bass take turns instead of piling up and pumping the whole song.");
    L.add ("RULES WHY: 1 cut before boost 2 cut narrow, boost wide 3 small moves win 4 fix mud/boxy/harsh first 5 season last, taste it 6 A/B it, trust your ear. SOLO any band to hear it alone - solo never changes the learned numbers.");
    // Step-by-step format (Gutta 2026-12-16): what + why right then,
    // then the next step - never why saved for the end.
    juce::StringArray steps;
    for (int i = 0; i < L.size(); ++i)
        steps.add ("STEP " + juce::String (i + 1) + "/" + juce::String (L.size()) + " " + L[i]
            + (i + 1 < L.size() ? " NEXT: tap box for step " + juce::String (i + 2) + "."
                                : " NEXT: A/B it, trust your ear, then Pressure Cooker."));
    return steps;
}

juce::String GuttaPreciseCutProcessor::teacherLine()
{
    const juce::ScopedLock sl (teacherLock);
    return teacher;
}

void GuttaPreciseCutProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Audio thread law: no alloc, no lock, no String, no host notify.
    // Atomics + cached raw parameter pointers only. LEARN finish and
    // every parameter write happen on the message thread (AsyncUpdater).
    juce::ScopedNoDenormals noDenormals;
    auto mainBus = getBusBuffer (buffer, true, 0);
    const int n = mainBus.getNumSamples();
    const int chs = juce::jmin (2, mainBus.getNumChannels());
    if (n == 0 || chs == 0) return;
    if (tryBlocked.load()) return; // try copy on wrong Mac: original passes, no carve

    const bool offline = isNonRealtime();
    bool learnOn = paramOr (learnParam, 0.0f) > 0.5f && ! offline; // bounce freeze
    if (learnOn && ! learnWasOn.load()
        && learnState.load() != (int) LearnState::Learning)
    {
        // Host automation pressed LEARN: arm here, teacher via async.
        learnPresetAtStart = juce::jlimit (0, 3, (int) paramOr (presetParam, 0.0f));
        learnProgress = 0.0f;
        learnState = (int) LearnState::Learning;
        learnArm = true;
        // v1.0.15: new LEARN - no stale provisional/finish from the
        // last LEARN may fire into this one.
        pendingProvisional = false; pendingFinish = false; pendingNoSignal = false;
        pendingStarted = true;
        triggerAsyncUpdate();
    }
    learnWasOn = learnOn;
    if (learnArm.exchange (false))
    {
        learnSignalSamples = learnTotalSamples = 0;
        learnPeak = 0.0f; learnMonoEnergy = 0; learnEnergySamples = 0; learnMidSq = learnSideSq = 0;
        for (int i = 0; i < histBins; ++i) learnHistPeak[i] = learnHistRms[i] = 0;
        learnHistBlocks = 0;
        lastProvisionalSamples = 0;
        for (int b = 0; b < NumBands; ++b)
        { learnEnergy[b] = 0; ears[b].reset(); earEnv[b] = 0; }
        tempoEar.resetForLearn(); smartFeedStarted = false;
        chunkFill = 0; chunkMono = chunkMid = chunkSide = 0;
        chunkPeakMono = chunkRawPeak = 0;
        for (int b = 0; b < NumBands; ++b) chunkEnergy[b] = 0;
    }
    // Stop -> restart song -> play mid-LEARN = recapture fresh
    // (merged learn-restart law; continuous loop never resets).
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            int64_t p = pos->getTimeInSamples().orFallback (INT64_MIN);
            if (! pos->getIsPlaying()) wasStopped = true;
            else {
                if (wasStopped && learnState.load() == (int) LearnState::Learning
                    && lastPlayPos != INT64_MIN && p < lastPlayPos - (int64_t) (2.0 * sr))
                    learnArm = true;
                wasStopped = false;
            }
            if (p != INT64_MIN) lastPlayPos = p;
        }
    const bool learning = learnState.load() == (int) LearnState::Learning
                       && ! pendingFinish.load() && ! pendingNoSignal.load()
                       && ! offline;

    // Sidechain bus pointers (enabled buses only; silence = internal ears).
    const float* scPtr[2][2] = {};
    int scChs[2] = { 0, 0 };
    for (int bus = 1; bus <= 2; ++bus)
    {
        if (getBusCount (true) > bus && getBus (true, bus)->isEnabled())
        {
            auto sc = getBusBuffer (buffer, true, bus);
            scChs[bus - 1] = juce::jmin (2, sc.getNumChannels());
            for (int c = 0; c < scChs[bus - 1]; ++c)
                scPtr[bus - 1][c] = sc.getReadPointer (c);
        }
    }

    // Per-sample coefficients.
    const float atkK  = 1.0f - std::exp (-1.0f / (0.010f * (float) sr));
    const float relK  = 1.0f - std::exp (-1.0f / (0.180f * (float) sr));
    const float fadeK = 1.0f - std::exp (-1.0f / (0.008f * (float) sr));
    const float mixK  = 1.0f - std::exp (-1.0f / (0.090f * (float) sr)); // A/B + LEARN flip: 90ms crossfade, no pop (was 18ms, small pop in LUNA)
    const float gainK = 1.0f - std::exp (-1.0f / (0.060f * (float) sr));
    const float stageK = 1.0f - std::exp (-1.0f / (0.250f * (float) sr));
    const float coeffK = 1.0f - std::exp (-1.0f / (0.020f * (float) sr));
    const float dynAtkK = 1.0f - std::exp (-1.0f / (0.030f * (float) sr));
    const float dynRelK = 1.0f - std::exp (-1.0f / (0.180f * (float) sr));

    // Smart-ear feed: first programme block starts the shared
    // 25 programme-second tempo/key window (words law, unchanged);
    // the band LEARN window below is 40 signal-seconds (v1.0.21).
    if (learning)
    {
        float pk = 0;
        for (int cc = 0; cc < chs; ++cc)
            pk = juce::jmax (pk, finiteOr (mainBus.getMagnitude (cc, 0, n), 0.0f));
        if (pk > 1.0e-6f) smartFeedStarted = true;
        if (smartFeedStarted.load())
            tempoEar.feedBlock (mainBus.getReadPointer (0),
                                chs > 1 ? mainBus.getReadPointer (1) : nullptr, n);
    }
    // ---- Ears pass: mono sum, band envelopes, SC envelopes, LEARN ----
    double blockEnergy[NumBands] {}; double blockMonoEnergy = 0;
    double blockMidSq = 0, blockSideSq = 0;
    float blockPeak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        float mono = 0.0f;
        for (int c = 0; c < chs; ++c)
            mono += finiteOr (mainBus.getSample (c, i), 0.0f);
        mono /= (float) chs;
        if (chs >= 2)
        {
            float side = 0.5f * (finiteOr (mainBus.getSample (0, i), 0.0f)
                               - finiteOr (mainBus.getSample (1, i), 0.0f));
            blockMidSq += (double) mono * mono; blockSideSq += (double) side * side;
        }
        blockPeak = juce::jmax (blockPeak, std::abs (mono)); blockMonoEnergy += (double) mono * mono;
        float bandY[NumBands];
        for (int b = 0; b < NumBands; ++b)
        {
            float y = ears[b].process (mono);
            bandY[b] = y;
            blockEnergy[b] += (double) y * y;
            float a = std::abs (y);
            earEnv[b] += (a > earEnv[b] ? atkK : relK) * (a - earEnv[b]);
            if (! std::isfinite (earEnv[b])) earEnv[b] = 0.0f;
        }
        if (learning && ! pendingFinish.load())
        {
            float rawS = 0;
            for (int cc = 0; cc < chs; ++cc)
                rawS = juce::jmax (rawS, std::abs (finiteOr (mainBus.getSample (cc, i), 0.0f)));
            for (int b = 0; b < NumBands; ++b) chunkEnergy[b] += (double) bandY[b] * bandY[b];
            chunkMono += (double) mono * mono;
            if (chs >= 2)
            {
                float side = 0.5f * (finiteOr (mainBus.getSample (0, i), 0.0f)
                                   - finiteOr (mainBus.getSample (1, i), 0.0f));
                chunkMid += (double) mono * mono; chunkSide += (double) side * side;
            }
            chunkPeakMono = juce::jmax (chunkPeakMono, std::abs (mono));
            chunkRawPeak = juce::jmax (chunkRawPeak, rawS);
            if (++chunkFill >= 512)
            {
                // Commit one canonical chunk: clock/hist/energy.
                learnPeak = juce::jmax (learnPeak, chunkRawPeak);
                const float progFloor = 1.0e-6f;
                const float sigGate = juce::jmax (progFloor, learnPeak * 3.1623e-5f);
                if (learnSignalSamples > 0 || chunkPeakMono > progFloor)
                    learnTotalSamples += 512;
                for (int b = 0; b < NumBands; ++b) { learnEnergy[b] += chunkEnergy[b]; chunkEnergy[b] = 0; }
                learnMonoEnergy += chunkMono; learnEnergySamples += 512;
                learnMidSq += chunkMid; learnSideSq += chunkSide;
                if (chunkPeakMono > sigGate) learnSignalSamples += 512;
                if (learnTotalSamples > 0)
                {
                    auto histBin = [] (float db) {
                        return juce::jlimit (0, histBins - 1, (int) std::floor ((db + 90.0f) * 2.0f)); };
                    float blkPeakDb = juce::Decibels::gainToDecibels (chunkRawPeak, -90.0f);
                    float blkRmsDb = (float) (10.0 * std::log10 (chunkMono / 512.0 + 1e-18));
                    learnHistPeak[histBin (blkPeakDb)]++;
                    learnHistRms[histBin (blkRmsDb)]++;
                    learnHistBlocks++;
                }
                chunkFill = 0; chunkMono = chunkMid = chunkSide = 0;
                chunkPeakMono = chunkRawPeak = 0;
                // v1.0.21: 40 signal-seconds (was 25 - too short,
                // numbers landed before the song showed itself).
                learnProgress = (float) juce::jlimit (0.0, 1.0, learnSignalSamples / (40.0 * sr));
                if (learnSignalSamples >= 40.0 * sr && learnPeak > 0.00003f)
                {
                    snapshotLearn();
                    pendingFinish = true;
                    triggerAsyncUpdate();
                }
                else if (learnTotalSamples >= 120.0 * sr) // no-signal timeout scaled with 40s window (was 75)
                {
                    pendingNoSignal = true;
                    triggerAsyncUpdate();
                }
                else if (learnSignalSamples - lastProvisionalSamples >= 1.0 * sr
                         && learnSignalSamples >= 1.5 * sr)
                {
                    lastProvisionalSamples = learnSignalSamples;
                    snapshotLearn();
                    pendingProvisional = true;
                    triggerAsyncUpdate();
                }
            }
        }
        for (int bus = 0; bus < 2; ++bus)
        {
            float a = 0.0f;
            for (int c = 0; c < scChs[bus]; ++c)
                a = juce::jmax (a, std::abs (finiteOr (scPtr[bus][c][i], 0.0f)));
            float& env = bus == 0 ? sc1Env : sc2Env;
            env += (a > env ? atkK : relK) * (a - env);
            if (! std::isfinite (env)) env = 0.0f;
        }
        inEnv += (std::abs (mono) > inEnv ? atkK : relK) * (std::abs (mono) - inEnv);
        if (! std::isfinite (inEnv)) inEnv = 0.0f;
    }
    for (int b = 0; b < NumBands; ++b)
        bandLevelDb[b] = juce::Decibels::gainToDecibels (earEnv[b] * 0.7071f, -60.0f);
    sc1LevelDb = juce::Decibels::gainToDecibels (sc1Env, -60.0f);
    sc2LevelDb = juce::Decibels::gainToDecibels (sc2Env, -60.0f);
    inLevelDb  = juce::Decibels::gainToDecibels (inEnv, -60.0f);

    float rawPeak = 0.0f;
    for (int c = 0; c < chs; ++c)
        rawPeak = juce::jmax (rawPeak, finiteOr (mainBus.getMagnitude (c, 0, n), 0.0f));

    // LEARN accounting lives in canonical chunks above.
    // ---- AUTO GAIN-STAGE: glide + hysteresis, never pumping ----
    // First strong peak stages at once (makeup hides the move, B stays
    // level with A). After that the stage only moves when the target
    // is well away from it, and then slowly: hotter song eases down,
    // quieter song creeps up. Within a song it holds still.
    if (rawPeak > 0.003f && learnState.load() != (int) LearnState::Learned)
    {
        float peakDb = juce::Decibels::gainToDecibels (rawPeak, -60.0f);
        float decay = 0.2f * (float) n / (float) sr; // slow peak-hold decay
        autoPeakHoldDb = juce::jmax (peakDb, autoPeakHoldDb - decay);
        autoPeakDb = autoPeakHoldDb;
        float target = juce::jlimit (-18.0f, 18.0f, -12.0f - autoPeakHoldDb);
        target = std::round (target * 10.0f) / 10.0f;
        float cur = finiteOr (stageDb.load(), 0.0f);
        if (! stageAcquired)
        {
            stageDb = target;
            stageAcquired = true;
        }
        else if (target < cur - 1.5f)      // clearly hotter: ease down
        {
            float step = 2.0f * (float) n / (float) sr;
            stageDb = std::round (juce::jmax (target, cur - step) * 10.0f) / 10.0f;
        }
        else if (target > cur + 3.0f)      // clearly quieter: creep up
        {
            float step = 0.25f * (float) n / (float) sr;
            stageDb = std::round (juce::jmin (target, cur + step) * 10.0f) / 10.0f;
        }
    }

    // ---- Dynamics targets (BREATHE + sidechains) ----
    const float stageNow = finiteOr (stageDb.load(), 0.0f);
    float breatheRaw = juce::jlimit (-1.0f, 1.0f, paramOr (breatheParam, 0.0f) / 10.0f);
    // Bipolar: + breathes/carves, 0 middle off, - calms/fills back.
    float breathe = (breatheRaw >= 0 ? 1.0f : -1.0f)
                    * std::pow (std::abs (breatheRaw), 0.6f);
    // Detector reads the STAGED band level, rescaled for real mixes:
    // staged band at -48 dB = asleep, -40 = half awake, -32 = full.
    // (v1.0.9: +48/16 - the +40 scale slept on staged hot masters,
    // BREATHE barely carved. Now it wakes on the staged signal.)
    auto hot = [&] (int b)
    {
        float staged = finiteOr (bandLevelDb[b].load(), -60.0f) + stageNow;
        return juce::jlimit (0.0f, 1.0f, (staged + 48.0f) / 16.0f);
    };
    float dyn[NumBands] {};
    float dynBr[NumBands] {}, dynS1[NumBands] {}, dynS2[NumBands] {};
    dynBr[Mud]   = -7.0f * breathe * hot (Mud);
    dynBr[Boxy]  = -6.0f * breathe * hot (Boxy);
    dynBr[Harsh] = -7.5f * breathe * hot (Harsh);
    for (int b = 0; b < NumBands; ++b) dyn[b] = dynBr[b];
    // SC buttons: mash SC1/SC2, they light up and WORK even at BREATHE 0.
    // Hysteresis: external bus takes over above -42 dB and hands back
    // to the internal ears below -52 dB - no flip-flopping at the edge.
    if (sc1LevelDb.load() > -42.0f) sc1External = true;
    else if (sc1LevelDb.load() < -52.0f) sc1External = false;
    if (sc2LevelDb.load() > -42.0f) sc2External = true;
    else if (sc2LevelDb.load() < -52.0f) sc2External = false;
    bool sc1On = paramOr (sc1Param, 0.0f) > 0.5f || solo.load() == SoloSc1; // soloing SC hears it
    bool sc2On = paramOr (sc2Param, 0.0f) > 0.5f || solo.load() == SoloSc2;
    float vocalDb = sc1External ? sc1LevelDb.load()
                                : finiteOr (bandLevelDb[Presence].load(), -60.0f) + stageNow;
    float kickDb  = sc2External ? sc2LevelDb.load()
                                : finiteOr (bandLevelDb[Punch].load(), -60.0f) + stageNow;
    // v1.0.9 SC detectors +44/24 (was +36): wake on staged signal,
    // internal ears carve for real, not a token dip.
    float vocal = sc1On ? juce::jlimit (0.0f, 1.0f, (vocalDb + 44.0f) / 24.0f) : 0.0f;
    float kick  = sc2On ? juce::jlimit (0.0f, 1.0f, (kickDb + 44.0f) / 24.0f) : 0.0f;
    float scDepth = 0.75f + 0.25f * std::abs (breathe); // never dead at BREATHE 0
    dynS1[Presence] = -6.5f * scDepth * vocal;  // clearly audible carve (Gutta 2026-12-16: cant tell working)
    dynS1[Boxy]     = -3.8f * scDepth * vocal;
    dynS2[Mud]      = -5.0f * scDepth * kick;
    dynS2[Punch]    = -3.5f * scDepth * kick;
    static const float dynFloor[NumBands] = { -8.0f, -7.0f, -8.0f, -4.0f, -5.0f, -6.0f, -4.0f };
    for (int b = 0; b < NumBands; ++b)
    {
        dyn[b] += dynS1[b] + dynS2[b];
        dynTarget[b] = juce::jlimit (dynFloor[b], 4.5f, finiteOr (dyn[b], 0.0f));
        dynBreatheTarget[b] = juce::jlimit (dynFloor[b], 4.5f, finiteOr (dynBr[b], 0.0f));
        dynSc1Target[b] = finiteOr (dynS1[b], 0.0f);
        dynSc2Target[b] = finiteOr (dynS2[b], 0.0f);
    }

    const bool carved = paramOr (abParam, 0.0f) > 0.5f;
    const float mixTarget = carved ? 1.0f : 0.0f;
    const float outputTargetDb = juce::jlimit (-9.0f, 9.0f, paramOr (outputParam, 0.0f));
    const float warmthTarget = juce::jmax (0.0f, paramOr (bandParam[Warmth], 0.0f));
    const float presTarget   = juce::jmax (0.0f, paramOr (bandParam[Presence], 0.0f));
    const float airTarget    = juce::jmax (0.0f, paramOr (bandParam[Air], 0.0f));
    float knob[NumBands];
    for (int b = 0; b < NumBands; ++b)
        knob[b] = juce::jlimit (-9.0f, 9.0f, paramOr (bandParam[b], 0.0f));

    // ---- Audio pass: B always runs (filters stay warm), A/B crossfades ----
    float outPeak = 0.0f;
    double drySqSum = 0.0, wetSqSum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        // Per-sample smoothing of every audible gain.
        fadeGain += fadeK * (1.0f - fadeGain);
        if (fadeGain > 0.9999f) fadeGain = 1.0f;
        mixSmooth += mixK * (mixTarget - mixSmooth);
        if (std::abs (mixSmooth - mixTarget) < 0.0001f) mixSmooth = mixTarget;
        stageSmoothDb += stageK * (stageNow - stageSmoothDb);
        makeupCorrSmoothDb += gainK * (makeupCorrDb - makeupCorrSmoothDb);
        if (std::abs (stageSmoothDb - stageNow) < 0.001f) stageSmoothDb = stageNow;
        outputSmoothDb += gainK * (outputTargetDb - outputSmoothDb);
        warmthSmooth += gainK * (warmthTarget - warmthSmooth);
        presSmooth   += gainK * (presTarget - presSmooth);
        airSmooth    += gainK * (airTarget - airSmooth);
        breatheSmooth += gainK * (breathe - breatheSmooth);
        // Instant per-band loudness comp: character changes, volume
        // does not jump. The slow servo then holds B level with A.
        float compTargetDb = juce::jlimit (-4.0f, 4.0f,
            -0.16f * knob[Mud] - 0.12f * knob[Boxy] - 0.10f * knob[Harsh]
            - 0.20f * warmthSmooth - 0.25f * presSmooth - 0.25f * airSmooth);
        compSmoothDb += gainK * (compTargetDb - compSmoothDb);
        for (int b = 0; b < NumBands; ++b)
        {
            float k = dynTarget[b] < dynSmooth[b] ? dynAtkK : dynRelK;
            dynSmooth[b] += k * (dynTarget[b] - dynSmooth[b]);
            if (! std::isfinite (dynSmooth[b])) dynSmooth[b] = 0.0f;
            dynBreatheSmooth[b] += k * (dynBreatheTarget[b] - dynBreatheSmooth[b]);
            dynSc1Smooth[b]     += k * (dynSc1Target[b] - dynSc1Smooth[b]);
            dynSc2Smooth[b]     += k * (dynSc2Target[b] - dynSc2Smooth[b]);
            if (! std::isfinite (dynBreatheSmooth[b])) dynBreatheSmooth[b] = 0.0f;
            if (! std::isfinite (dynSc1Smooth[b])) dynSc1Smooth[b] = 0.0f;
            if (! std::isfinite (dynSc2Smooth[b])) dynSc2Smooth[b] = 0.0f;
        }
        // SOLO crossfade: dip to clear, switch, rise - never a pop.
        {
            int req = juce::jlimit (-1, 9, solo.load());
            if (req != activeSolo)
            {
                soloBlend += mixK * (0.0f - soloBlend);
                if (soloBlend < 0.01f) { soloBlend = 0.0f; activeSolo = req; }
            }
            else
            {
                float tgt = req >= 0 ? 1.0f : 0.0f;
                soloBlend += mixK * (tgt - soloBlend);
                if (std::abs (soloBlend - tgt) < 0.0001f) soloBlend = tgt;
            }
        }
        // Coefficient targets refreshed every 32 samples; live
        // coefficients lerp toward them every sample.
        if (coeffSync || ++coeffCounter >= 32)
        {
            coeffCounter = 0;
            for (int b = 0; b < NumBands; ++b)
            {
                // v1.0.5 distinct character: cuts bite deeper at their
                // own home, boosts of a cut band stay gentle. LEARN
                // numbers stay subtle, manual moves are noticeable.
                float k = knob[b];
                if (b == Mud)         k *= (k < 0.0f ? 1.35f : 0.8f);
                else if (b == Boxy)   k *= (k < 0.0f ? 1.25f : 0.8f);
                else if (b == Harsh)  k *= (k < 0.0f ? 1.30f : 0.7f);
                else if (b == Warmth) k *= 1.35f; // body peak + harmonic glow
                float gain = k + dynSmooth[b];
                { int fl = juce::jlimit (0, 3, (int) paramOr (presetParam, 0.0f));
                  // PRESET FLAVOR ONLY (knobs/numbers untouched): RAP punch/presence bite,
                  // R&B warmth/air sheen, ALL GENRES neutral.
                  if (fl == 1 && b == Punch) gain += 0.3f;
                  if (fl == 1 && b == Presence) gain += 0.2f;
                  if (fl == 2 && b == Warmth) gain += 0.3f;
                  if (fl == 2 && b == Air) gain += 0.2f; }
                if (b == Harsh) gain -= 0.85f * airSmooth;
                // v1.0.9 AIR shelf is honest 1.0x (was 1.5x hidden boost): knob number = shelf number.
                if (coeffSync || std::abs (gain - lastTargetGain[b]) > 0.005f)
                {
                    lastTargetGain[b] = gain;
                    for (int c = 0; c < 2; ++c)
                    {
                        if (b == Warmth)      setPeak  (eq[c][b], bandFreq (b), 0.9f, gain); // body peak, distinct from mud 300
                        else if (b == Air)    setShelf (eq[c][b], bandFreq (b), gain, true);
                        else                  setPeak  (eq[c][b], bandFreq (b), b == Punch ? 0.8f : b == Mud ? 2.0f : b == Boxy ? 1.8f : b == Harsh ? 2.8f : 1.1f, gain);
                        if (coeffSync) eq[c][b].snapToTarget();
                    }
                }
            }
            // Solo bank: band solo = bandpass at the band's DSP home;
            // function solo = only that function's dynamic cuts.
            for (int b = 0; b < NumBands; ++b)
                for (int c = 0; c < 2; ++c)
                {
                    if (activeSolo >= 0 && activeSolo < NumBands)
                        setBandpass (soloEq[c][b], bandFreq (b),
                                     b == Punch ? 0.8f : b == Warmth ? 0.9f : b == Mud ? 2.0f
                                     : b == Boxy ? 1.8f : b == Harsh ? 2.8f : b == Air ? 0.7f : 1.1f);
                    else
                    {
                        float g = activeSolo == SoloBreathe ? dynBreatheSmooth[b]
                                : activeSolo == SoloSc1 ? dynSc1Smooth[b]
                                : activeSolo == SoloSc2 ? dynSc2Smooth[b] : 0.0f;
                        if (b == Air) setShelf (soloEq[c][b], bandFreq (b), g, true);
                        else setPeak (soloEq[c][b], bandFreq (b),
                                      b == Punch ? 0.8f : b == Warmth ? 0.9f : b == Mud ? 2.0f
                                      : b == Boxy ? 1.8f : b == Harsh ? 2.8f : 1.1f, g);
                    }
                    if (coeffSync) soloEq[c][b].snapToTarget();
                }
            coeffSync = false;
        }
        for (int c = 0; c < 2; ++c)
            for (int b = 0; b < NumBands; ++b)
            { eq[c][b].smoothTowardTarget (coeffK); soloEq[c][b].smoothTowardTarget (coeffK); }

        // Stage down to about -12 before EQ. Makeup after EQ brings B
        // back up UNDER THE RED, never all the way back to a hot MP3's
        // 0 dB: total makeup (before his OUTPUT hand) is capped 3 dB
        // below full restore, so a 0 dB MP3 peaks about -3 out, not red.
        // (Gutta live 2026-12-16: MP3 at 0, EQ jumping red on out -
        // full makeup + servo was undoing the gain stage.)
        float stageGain = juce::Decibels::decibelsToGain (stageSmoothDb);
        float makeupCapDb = 9.0f; // staged peak -12 + 9 makeup = about -3 out, under red
        float servoMakeupDb = juce::jmin (-stageSmoothDb - 0.3f + compSmoothDb, makeupCapDb);
        float servoMakeupGain = juce::Decibels::decibelsToGain (servoMakeupDb);
        float makeupGain = juce::Decibels::decibelsToGain (
            juce::jmin (servoMakeupDb + makeupCorrSmoothDb, makeupCapDb) + outputSmoothDb);

        for (int c = 0; c < chs; ++c)
        {
            float dry = finiteOr (mainBus.getSample (c, i), 0.0f);
            float x = dry * stageGain;
            for (int b = 0; b < NumBands; ++b) x = eq[c][b].process (x);
            if (warmthSmooth > 0.01f) // harmonic warmth glow, level-neutral
            {
                // Normalised at the staged working level (0.2): the
                // glow adds harmonics/crest change, not loudness.
                float drive = 1.0f + warmthSmooth * 0.90f;
                float sat = std::tanh (x * drive) / std::tanh (drive * 0.25f) * 0.25f;
                float mix = juce::jmin (0.75f, warmthSmooth * 0.12f);
                x = x * (1.0f - mix) + sat * mix;
            }
            if (presSmooth > 0.01f) // up-front pop: fast-vs-slow transient lift
            {
                float a = std::abs (x);
                presFast[c] += 0.35f * (a - presFast[c]);
                presSlow[c] += 0.004f * (a - presSlow[c]);
                if (! std::isfinite (presFast[c])) presFast[c] = 0.0f;
                if (! std::isfinite (presSlow[c])) presSlow[c] = 0.0f;
                float pop = juce::jlimit (0.0f, 1.0f, (presFast[c] - presSlow[c]) * 3.0f);
                x *= 1.0f + presSmooth * 0.16f * pop;
            }
            float wetNominal = finiteOr (x * servoMakeupGain, 0.0f);
            drySqSum += (double) dry * dry;
            wetSqSum += (double) wetNominal * wetNominal;
            // Solo path always runs warm; blended in pop-free. Band
            // solo hears that band's home alone (+6 dB so it reads);
            // function solo hears only that function's moves. Solo
            // never touches knobs/learned numbers/servo.
            float staged = dry * stageGain;
            float soloOut = 0.0f;
            if (activeSolo >= 0 && activeSolo < NumBands)
            {
                for (int b = 0; b < NumBands; ++b)
                { float y = soloEq[c][b].process (staged); if (b == activeSolo) soloOut = y * 2.0f; }
            }
            else
            {
                float sx = staged;
                for (int b = 0; b < NumBands; ++b) sx = soloEq[c][b].process (sx);
                soloOut = sx;
            }
            float wetPre = finiteOr (x * makeupGain, 0.0f);
            // Solo makeup excludes the servo correction (which would
            // undo the very carve being soloed); OUTPUT trim still rides.
            float soloPre = finiteOr (soloOut * servoMakeupGain
                * juce::Decibels::decibelsToGain (outputSmoothDb), 0.0f);
            x = softCeil (wetPre * (1.0f - soloBlend) + soloPre * soloBlend); // ceiling -1, never busts
            float y = (dry * (1.0f - mixSmooth) + x * mixSmooth) * fadeGain;
            if (! std::isfinite (y)) y = 0.0f;
            mainBus.setSample (c, i, y);
            outPeak = juce::jmax (outPeak, std::abs (y));
        }
    }
    {
        double denom = (double) juce::jmax (1, n * chs);
        double dryMean = drySqSum / denom, wetMean = wetSqSum / denom;
        if (std::isfinite (dryMean) && std::isfinite (wetMean))
        {
            float envK = 1.0f - std::exp (-(float) n / (0.200f * (float) sr));
            if (drySqEnv <= 0.0 && wetSqEnv <= 0.0) { drySqEnv = dryMean; wetSqEnv = wetMean; }
            else
            {
                drySqEnv += envK * (dryMean - drySqEnv);
                wetSqEnv += envK * (wetMean - wetSqEnv);
            }
            double dryRms = std::sqrt (juce::jmax (0.0, drySqEnv));
            double wetRms = std::sqrt (juce::jmax (0.0, wetSqEnv));
            if (dryRms > 0.003 && wetRms > 0.0005)
            {
                float target = juce::jlimit (-5.0f, 7.0f,
                    (float) (20.0 * std::log10 (dryRms / wetRms)));
                if (! makeupAcquired)
                {
                    makeupCorrDb = target; // first acquire; smooth gain hides it
                    makeupAcquired = true;
                }
                else
                {
                    // Exponential tracking (tau ~0.35s): level-matches
                    // phrases, never rides the beat / undoes BREATHE.
                    float k = 1.0f - std::exp (-(float) n / (0.350f * (float) sr));
                    makeupCorrDb += k * (target - makeupCorrDb);
                }
            }
        }
    }
    makeupDb = makeupCorrSmoothDb;
    for (int b = 0; b < NumBands; ++b) dynCutDb[b] = dynSmooth[b];
    outEnv += (outPeak > outEnv ? 0.5f : 0.05f) * (outPeak - outEnv);
    if (! std::isfinite (outEnv)) outEnv = 0.0f;
    outLevelDb = juce::Decibels::gainToDecibels (outEnv, -60.0f);
}

void GuttaPreciseCutProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    int ls = learnState.load(); // mid-LEARN save resumes armed WAITING
    state.setProperty ("learnState", ls, nullptr);
    state.setProperty ("teacher", teacherLine(), nullptr);
    state.setProperty ("detectedGenre", detectedGenre.load(), nullptr);
    state.setProperty ("stageDb", stageDb.load(), nullptr);
    state.setProperty ("learnPeakDb", learnPeakDb.load(), nullptr);
    state.setProperty ("editorCovered", editorCovered.load(), nullptr);
    for (int b = 0; b < NumBands; ++b)
        state.setProperty ("rel" + juce::String (b), learnedRelDb[b].load(), nullptr);
    // SOLO deliberately NOT saved: it is a listen tool, not learned state.
    // v1.0.15 signature stamp: pre-v1.0.15 state has no stamp and
    // its signatures are invalidated on restore (see setState).
    state.setProperty ("sigVersion", sigVersionCurrent, nullptr);
    for (int k = 0; k < numPresets; ++k)
        if (sigs[k].valid && sigs[k].sigVersion == sigVersionCurrent)
    {
        juce::String s = juce::String (sigs[k].peakDb, 3) + "," + juce::String (sigs[k].stage, 3)
            + "," + juce::String (sigs[k].breathe, 3) + "," + juce::String (sigs[k].genre);
        for (int b = 0; b < NumBands; ++b) s += "," + juce::String (sigs[k].rel[b], 3);
        for (int b = 0; b < NumBands; ++b) s += "," + juce::String (sigs[k].set[b], 3);
        state.setProperty ("sig" + juce::String (k), s + "\n" + sigs[k].teacher, nullptr);
    }
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}
void GuttaPreciseCutProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (state.isValid())
        {
            apvts.replaceState (state);
            int ls = (int) state.getProperty ("learnState", (int) LearnState::Idle);
            learnState = juce::jlimit (0, 3, ls);
            if (ls == (int) LearnState::Learning)
            { clearSmart(); learnArm = true; pendingFinish = pendingNoSignal = false; }
            learnProgress = ls == (int) LearnState::Learned ? 1.0f : 0.0f;
            detectedGenre = juce::jlimit (1, 3, (int) state.getProperty ("detectedGenre", 1));
            stageDb = juce::jlimit (-18.0f, 18.0f,
                        finiteOr ((float) state.getProperty ("stageDb", 0.0), 0.0f));
            stageAcquired = learnState.load() == (int) LearnState::Learned
                         || std::abs (stageDb.load()) > 0.001f;
            autoPeakHoldDb = -60.0f;
            learnPeakDb = finiteOr ((float) state.getProperty ("learnPeakDb", -60.0), -60.0f);
            editorCovered = (int) state.getProperty ("editorCovered", 1);
            solo = SoloNone; // restore always comes back unsoloed, clear
            for (int b = 0; b < NumBands; ++b)
                learnedRelDb[b] = finiteOr ((float) state.getProperty ("rel" + juce::String (b), 0.0), 0.0f);
            // v1.0.15: signatures never carry over a restore, and
            // pre-v1.0.15 (unstamped) signatures are invalid - the
            // next LEARN relearns fresh instead of snapping stale
            // numbers (HARSH -6.3) back. Knob params still restore
            // as saved (manual moves are the user's hand).
            for (auto& s : sigs) s = LearnSig {};
            const bool sigStampOk =
                (int) state.getProperty ("sigVersion", 0) == sigVersionCurrent;
            for (int k = 0; k < numPresets; ++k)
            {
                if (! sigStampOk) break;
                auto raw = state.getProperty ("sig" + juce::String (k), "").toString();
                if (raw.isEmpty()) continue;
                auto parts = juce::StringArray::fromTokens (raw.upToFirstOccurrenceOf ("\n", false, false), ",", "");
                if (parts.size() < 4 + 2 * NumBands) continue;
                LearnSig s; s.valid = true; s.sigVersion = sigVersionCurrent;
                s.peakDb = finiteOr (parts[0].getFloatValue(), -60.0f);
                s.stage = juce::jlimit (-18.0f, 18.0f, finiteOr (parts[1].getFloatValue(), 0.0f));
                s.breathe = clampLearnedBreathe (parts[2].getFloatValue());
                s.genre = juce::jlimit (1, 3, parts[3].getIntValue());
                for (int b = 0; b < NumBands; ++b) s.rel[b] = finiteOr (parts[4 + b].getFloatValue(), 0.0f);
                for (int b = 0; b < NumBands; ++b)
                    s.set[b] = clampLearnedSet (b, parts[4 + NumBands + b].getFloatValue());
                s.teacher = raw.fromFirstOccurrenceOf ("\n", false, false);
                sigs[k] = s;
            }
            learnWasOn = paramOr (learnParam, 0.0f) > 0.5f;
            learnArm = false;
            pendingFinish = pendingNoSignal = pendingProvisional = pendingStarted = false;
            {
                const juce::ScopedLock sl (teacherLock);
                teacher = state.getProperty ("teacher", teacher).toString();
            }
            syncAudioState(); // restore fade + state sync, no jump
        }
    }
}
bool GuttaPreciseCutProcessor::isTryCopy()
{
#ifdef GUTTA_TRY_COPY
    return true;
#else
    return false;
#endif
}

#ifdef GUTTA_TRY_TEST_HOOKS
namespace { juce::String testMachineId; juce::File testBindFile; }
void GuttaPreciseCutProcessor::setTryMachineIdForTest (const juce::String& id) { testMachineId = id; }
void GuttaPreciseCutProcessor::setTryBindFileForTest (const juce::File& f) { testBindFile = f; }
void GuttaPreciseCutProcessor::refreshTryBindingForTest() { checkTryBinding(); }
#endif

void GuttaPreciseCutProcessor::checkTryBinding()
{
#ifndef GUTTA_TRY_COPY
    tryBlocked = false; // owner copy: no lock, no block, ever
#else
    // First-machine binding, no password: first Mac that runs this
    // try copy binds it; a copied file on another Mac is blocked.
    // Honest limit: deleting the bind file on a new Mac rebinds it,
    // and the whole first Mac (bind file included) still runs it.
    juce::String machine;
    juce::File bindFile;
#ifdef GUTTA_TRY_TEST_HOOKS
    machine = testMachineId;
    bindFile = testBindFile;
#endif
    if (machine.isEmpty())
        machine = juce::SystemStats::getUniqueDeviceID();
    if (bindFile == juce::File())
        bindFile = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                       .getChildFile ("DGUTTA912/GUTTA PRECISE CUT/try-bind.txt");
    // FNV-1a fingerprint (binding check, not a security vault).
    juce::uint64 hash = 1469598103934665603ULL;
    auto salted = ("DGUTTA912-PRECISE-TRY-JAVONTA|" + machine).toStdString();
    for (char c : salted)
    { hash ^= (juce::uint8) c; hash *= 1099511628211ULL; }
    juce::String fingerprint = juce::String::toHexString ((juce::int64) hash);
    if (bindFile.existsAsFile())
    {
        tryBlocked = bindFile.loadFileAsString().trim() != fingerprint;
    }
    else
    {
        bindFile.getParentDirectory().createDirectory();
        tryBlocked = ! bindFile.replaceWithText (fingerprint);
    }
#endif
}

juce::AudioProcessorEditor* GuttaPreciseCutProcessor::createEditor()
{ return new GuttaPreciseCutEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{ return new GuttaPreciseCutProcessor(); }
