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

// SESSION SAME-SONG identity (100 NICCO fault, 2026-12-19): a sparse
// intro section and the full body of the SAME song measure as far
// apart as two different songs (rel RMS ~4.9, genre ALL->R&B, src
// BEAT->MIXBUS), so spectral signature alone cannot hold start
// numbers at the middle. Same instance + signature on file +
// playhead moved FORWARD in the same timeline (a song switch
// restarts/seeks back) + tempo family match within 1% (Nicco
// 113.999->113.582; Made family flip 98.684->148.026 = x1.5 exact)
// = same song, replay exact. ZERO/preset clears the session.
static bool sessionTempoMatch (float a, float b)
{
    if (! (a > 0.0f) || ! (b > 0.0f)) return false;
    double r = (double) b / (double) a;
    for (double t : { 0.5, 2.0/3.0, 0.75, 1.0, 4.0/3.0, 1.5, 2.0 })
        if (std::abs (r - t) / t <= 0.01) return true;
    return false;
}
static bool sessionPosMatch (double prevStart, double prevEnd, double curStart)
{
    return prevStart >= 0.0 && curStart > prevStart + 1.0
        && curStart >= prevEnd - 2.0 && curStart - prevEnd <= 1200.0;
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
// HANDSHAKE v2 + CANONICAL (SMART P0): Precise computes the identical
// canonical 25 signal-sec read solo that Rescue publishes in chain.
// Chain consumption only substitutes that same read, fingerprint
// present+match mandatory; absent/mismatch = solo measured read.
gutta_hs::Fingerprint fpOf (const gutta_canon::Read& r)
{
    gutta_hs::Fingerprint f;
    f.low = r.fpLow; f.high = r.fpHigh; f.mud = r.fpMud;
    f.side = r.fpSide; f.crest = r.fpCrest;
    f.present = r.valid && f.low >= 0 && f.high >= 0 && f.mud >= 0 && f.side >= 0
             && std::isfinite (f.crest);
    return f;
}
bool readFromGroup (const juce::var& g, gutta_canon::Read& out)
{
    if (! g.isObject()) return false;
    auto fp = gutta_hs::fpFrom (g);
    if (! fp.present) return false;
    auto* rel = g.getProperty ("origRel", {}).getArray();
    if (rel == nullptr) rel = g.getProperty ("rel", {}).getArray();
    if (rel == nullptr || rel->size() != 7) return false;
    gutta_canon::Read r;
    for (int b = 0; b < 7; ++b) r.rel[b] = (float) (double) (*rel)[b];
    r.crest = (float) (double) g.getProperty ("crestDyn", g.getProperty ("crest", 0.0));
    r.origCrest = (float) (double) g.getProperty ("origCrest", g.getProperty ("crest", 0.0));
    r.peakDb = (float) (double) g.getProperty ("peakDb", -60.0);
    r.rmsDb = (float) (double) g.getProperty ("rmsDb", -60.0);
    r.sideR = (float) (double) g.getProperty ("sideR", -1.0);
    r.lowRatio = (float) (double) g.getProperty ("lowRatio", 0.0);
    r.zcr = (float) (double) g.getProperty ("zcr", 0.0);
    r.zcrPerSec = (float) (double) g.getProperty ("zcrPerSec", 0.0);
    r.transPerSec = (float) (double) g.getProperty ("transPerSec", 0.0);
    r.detP95Staged = (float) (double) g.getProperty ("detP95Staged", -40.0);
    r.src = juce::jlimit (1, 4, (int) g.getProperty ("srcClass", 1));
    r.signalSec = (double) g.getProperty ("signalSec", 25.0);
    r.conf = (double) g.getProperty ("conf", 0.0);
    r.fpLow = (float) fp.low; r.fpHigh = (float) fp.high; r.fpMud = (float) fp.mud;
    r.fpSide = (float) fp.side; r.fpCrest = (float) fp.crest;
    r.valid = true;
    if (! gutta_canon::readFinite (r)) return false;
    out = r; return true;
}
// v1.0.25 LIVE 100 NICCO fault: Precise24 in chain landed Mud -0.1
// Boxy -3.8 Presence -0.3 Air -0.4 vs supposed -2.6/-4.2/-0.4/-0.2.
// Bench repro (post-Rescue input, handshake absent/mismatched):
// Mud -1.0 Boxy -3.8 Harsh -4.1 Warmth +0.8 Punch +0.8 Presence
// -0.3 Air -0.4 Breathe 5 - every number but Mud exact to live
// (stems-engaged output cuts Mud further). Root cause: when Rescue
// has ALREADY learned (B/stems live, song replayed from the top,
// or LEARNs mashed seconds apart so capture windows offset),
// Precise measures Rescue-processed audio. Rescue DeBox already
// cut the mud/boxy region, so the measured rel shape shifts
// (Nicco mud rel 3.22 -> 0.74, boxy 5.28 -> 3.57) and the tight
// fingerprint gate rejects Rescue's original-song read: fp mud
// share diff 0.0643 vs gate 0.06 - failed by 0.004. Fallback then
// solved numbers from the already-cut shape = drift, solo != chain.
// Fix: same-song identity adoption. Post-Rescue same song measured
// corr 0.971/0.977, rel RMS 1.77/0.89, max 2.51/1.30 (Nicco/Made);
// wrong songs corr ~0.0, RMS > 5.9. Gates below sit between, with
// side/crest fingerprint and tempo-family guards. Tight fpMatch
// still fast-paths the simultaneous-LEARN chain exactly as before.
bool sameSongIdentity (const gutta_canon::Read& meas,
                       const gutta_canon::Read& cand,
                       float ownBpm, bool ownBpmUnsure)
{
    double ma = 0, mb = 0, rmsD = 0; float maxDiff = 0;
    for (int b = 0; b < 7; ++b)
    { ma += cand.rel[b]; mb += meas.rel[b];
      double e = meas.rel[b] - cand.rel[b]; rmsD += e * e;
      maxDiff = std::max (maxDiff, std::abs (meas.rel[b] - cand.rel[b])); }
    ma /= 7; mb /= 7; rmsD = std::sqrt (rmsD / 7);
    double cov = 0, va = 0, vb = 0;
    for (int b = 0; b < 7; ++b)
    { cov += (cand.rel[b] - ma) * (meas.rel[b] - mb);
      va += (cand.rel[b] - ma) * (cand.rel[b] - ma);
      vb += (meas.rel[b] - mb) * (meas.rel[b] - mb); }
    double corr = (va > 0 && vb > 0) ? cov / std::sqrt (va * vb) : 0;
    if (! (corr >= 0.95 && rmsD <= 2.0 && maxDiff <= 3.0f)) return false;
    auto mf = fpOf (meas), cf = fpOf (cand);
    if (mf.present && cf.present)
    {
        if (std::abs (mf.side - cf.side) > 0.08) return false;
        if (std::abs (mf.crest - cf.crest) > 4.0) return false;
        if (std::abs (mf.low - cf.low) > 0.12) return false;
        if (std::abs (mf.high - cf.high) > 0.08) return false;
        if (std::abs (mf.mud - cf.mud) > 0.12) return false;
    }
    // Tempo guard: only a fresh RESCUE tempo publish vs a SURE own
    // tempo can veto; family ratios (half/double/1.5x) still match.
    if (ownBpm > 0.0f && ! ownBpmUnsure)
    {
        auto t = gutta_hs::readGroup ("tempo");
        if (t.isObject() && t.getProperty ("src", "").toString() == "RESCUE")
        {
            float tb = (float) (double) t.getProperty ("bpm", 0.0);
            if (tb > 0.0f && ! sessionTempoMatch (tb, ownBpm)) return false;
        }
    }
    return true;
}
bool consumeRescueCanon (const gutta_canon::Read& meas, gutta_canon::Read& out,
                         float ownBpm, bool ownBpmUnsure)
{
    auto g = gutta_hs::readGroup ("rescue");
    gutta_canon::Read r;
    if (! readFromGroup (g, r)) return false;
    // Tight same-window adoption: simultaneous LEARN chain, the
    // measured read is the original shape (rel RMS ~0 vs brother).
    double rmsD = 0;
    for (int b = 0; b < 7; ++b)
    { double e = meas.rel[b] - r.rel[b]; rmsD += e * e; }
    // fpMatch + rel RMS <= 0.10: same window. fpMatch + RMS >= 0.5:
    // measured shape substantially altered by upstream EQ (song
    // switch: old Rescue EQ on the new song, RMS 1.43 measured) -
    // brother original is the right read. Between (RMS 0.2-0.3):
    // offset-window brother read vs our near-original read - ours
    // is exact, his drifts a tenth, so do not adopt.
    double relRms = std::sqrt (rmsD / 7);
    if (gutta_hs::fpMatch (fpOf (meas), fpOf (r))
        && (relRms <= 0.10 || relRms >= 0.5)) { out = r; return true; }
    // Loose identity adoption only when the measured shape shows
    // Rescue's cut signature vs the candidate original (mud/boxy
    // already pulled down: Nicco -2.49/-1.71, Made -1.31/-1.05).
    // Without it, an offset-window brother read (Precise LEARN
    // first, Rescue 8 s later) would replace our own exact read
    // with his offset read and drift Mud the other way.
    if (! sameSongIdentity (meas, r, ownBpm, ownBpmUnsure)) return false;
    if (r.rel[0] - meas.rel[0] < 0.8f || r.rel[1] - meas.rel[1] < 0.5f)
        return false;
    out = r; return true;
}
int genreFromRel (const float rel[7], float& conf)
{
    // rel index: 0 mud 1 boxy 2 harsh 3 warmth 4 punch 5 presence 6 air
    float lowHit = rel[4] + rel[0], smooth = rel[3] - rel[2];
    bool rapDominant = rel[4] > 4.5f && rel[0] > 1.5f && rel[5] > -6.0f;
    bool slowRnB = rel[4] < 2.5f && rel[6] > -8.4f && rel[2] < 0.25f && rel[5] > -2.5f;
    bool brightRnB = rel[4] < -0.5f && rel[0] < 1.0f && rel[5] > 0.5f
                  && rel[6] > -5.0f && rel[2] < 2.5f;
    if (rapDominant) { conf = 0.92f; return 1; }
    if (slowRnB || brightRnB) { conf = 0.85f; return 2; }
    if (rel[3] > 5.5f && smooth > 2.0f && rel[2] < 1.0f) { conf = 0.75f; return 2; }
    if (lowHit > 3.0f && rel[5] > -2.0f) { conf = 0.72f; return 1; }
    if (smooth > 2.0f && rel[2] < 1.0f) { conf = 0.68f; return 2; }
    conf = 0.55f; return 3;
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
}

GuttaPreciseCutProcessor::~GuttaPreciseCutProcessor() { smartWorker.stop(); cancelPendingUpdate(); stopTimer(); }

// MERGED smart worker helpers (message thread post/poll/apply).
void GuttaPreciseCutProcessor::clearSmart()
{
    smartGen.fetch_add (1); smartWorker.cancel();
    smartBpm = 0; smartAltBpm = 0; smartDisplayBpm = 0; smartKeyRoot = -1;
    smartBpmUnsure = smartMemberUnsure = smartKeyUnsure = true;
    smartReady = false; smartWords.clear(); lastTk = {};
    tempoWaitPosted = false; tempoWaitDone = false;
    smartFeedStarted = false; smartFingerprintOk = false;
    lastSmartEstimateSec = -1.0;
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
    if (tk.valid && sessionValid
        && learnState.load() == (int) LearnState::Learned)
        sessionTempoBpm = tk.bpm; // final tempo anchors the session
    if (learnState.load() == (int) LearnState::Learned)
    {
        publishPreciseHand();
        const juce::ScopedLock sl (teacherLock);
        int cut = teacher.indexOf (" | SMART EAR");
        juce::String base = cut >= 0 ? teacher.substring (0, cut) : teacher;
        teacher = base + " | " + smartWords;
    }
}
void GuttaPreciseCutProcessor::retractOwnHand()
{
    gutta_hs::retractGroup ("precise");
    auto t = gutta_hs::readGroup ("tempo");
    if (t.isObject() && t.getProperty ("src", "").toString() == "PRECISE")
        gutta_hs::retractGroup ("tempo");
}
void GuttaPreciseCutProcessor::publishPreciseHand()
{
    if (! lastFinishRead.valid) return;
    auto* o = new juce::DynamicObject();
    auto fp = fpOf (lastFinishRead);
    if (fp.present) o->setProperty ("fp", gutta_hs::fpVar (fp));
    o->setProperty ("conf", lastFinishRead.conf);
    o->setProperty ("genre", detectedGenre.load() == 1 ? "GUTTA RAP"
                           : detectedGenre.load() == 2 ? "GUTTA R&B" : "ALL GENRES");
    o->setProperty ("genreConf", (double) genreConf.load());
    juce::Array<juce::var> rel; for (int b = 0; b < NumBands; ++b) rel.add (lastFinishRead.rel[b]);
    o->setProperty ("rel", rel);
    o->setProperty ("origRel", rel);
    o->setProperty ("crest", (double) lastFinishRead.crest);
    o->setProperty ("origCrest", (double) lastFinishRead.origCrest);
    o->setProperty ("crestDyn", (double) lastFinishRead.crest);
    o->setProperty ("sideR", (double) lastFinishRead.sideR);
    o->setProperty ("lowRatio", (double) lastFinishRead.lowRatio);
    o->setProperty ("zcr", (double) lastFinishRead.zcr);
    o->setProperty ("zcrPerSec", (double) lastFinishRead.zcrPerSec);
    o->setProperty ("transPerSec", (double) lastFinishRead.transPerSec);
    o->setProperty ("detP95Staged", (double) lastFinishRead.detP95Staged);
    o->setProperty ("peakDb", (double) lastFinishRead.peakDb);
    o->setProperty ("rmsDb", (double) lastFinishRead.rmsDb);
    o->setProperty ("srcClass", lastFinishRead.src);
    o->setProperty ("signalSec", lastFinishRead.signalSec);
    juce::Array<juce::var> nums; for (int b = 0; b < NumBands; ++b) nums.add (lastSet[b]);
    nums.add (lastBreathe);
    o->setProperty ("numbers", nums);
    gutta_hs::publishGroup ("precise", o);
    if (lastTk.valid) gutta_hs::setTempo (lastTk, "PRECISE", fp);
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
    tempoEar.prepare (sr); canon.prepare (sr); lastBlockEnd = INT64_MIN;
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
    finishWaiting = false; lateAdoptArmed = false; stopTimer(); retractOwnHand();
    detectedGenre = 3; genreConf = 0.0f; handshakeUsed = false;
    clearSmart(); sessionValid = false;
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
    sessionValid = false;
    for (int b = 0; b < NumBands; ++b) learnedRelDb[b] = 0.0f;
    solo = SoloNone;
    pendingFinish = pendingNoSignal = pendingProvisional = pendingStarted = false;
    finishWaiting = false; lateAdoptArmed = false; stopTimer(); retractOwnHand();
    detectedGenre = 3; genreConf = 0.0f; handshakeUsed = false;
    clearSmart();
    learnState = (int) LearnState::Idle;
    learnProgress = 0.0f;
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("ZERO: everything back zero/A/LEARN red waiting - hit LEARN, only LEARN sets the numbers. Gain stage stays (stage ")
            + juce::String (stageDb.load(), 1) + ", beat sits about -12), preset stays - no crazy jump.";
}

void GuttaPreciseCutProcessor::startLearn()
{
    // Message thread: arm only. The audio thread resets its own ears
    // on the next block - no lock, no alloc, no host notify there.
    learnPresetAtStart = juce::jlimit (0, 3, (int) paramOr (presetParam, 0.0f));
    solo = SoloNone; // LEARN hears the whole song, solo cleared, numbers clean
    pendingFinish = pendingNoSignal = pendingProvisional = pendingStarted = false;
    finishWaiting = false; lateAdoptArmed = false; stopTimer(); retractOwnHand();
    detectedGenre = 3; genreConf = 0.0f; handshakeUsed = false;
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
        teacher = "RELEARNING FROM ZERO on A... give me 25 seconds of signal - numbers build fresh from zero, B lands when I finish.";
        return;
    }
    // B goes LIVE at LEARN start (slow pop-free crossfade in process):
    // he hears the numbers glide and the sidechains carve WHILE it
    // learns, not only after. A stays one press away for compare.
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
    const juce::ScopedLock sl (teacherLock);
    teacher = "LEARNING on B... give me 25 seconds of signal - start or the middle hard part, not half the song. Sidechains carve live while I learn.";
}

void GuttaPreciseCutProcessor::snapshotLearn()
{
    canonSnap = canon.read();
    snapSignalSamples = canonSnap.signalSec * sr;
    snapPeak = juce::Decibels::decibelsToGain (canonSnap.peakDb);
    snapMonoEnergy = 0; snapEnergySamples = snapSignalSamples.load();
    snapMidSq = 0; snapSideSq = 0;
    for (int b = 0; b < NumBands; ++b) snapEnergy[b] = 0;
}
void GuttaPreciseCutProcessor::finishLearnNowForTest()
{
    snapshotLearn();
    finishRead = canonSnap; handshakeUsed = false;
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

float GuttaPreciseCutProcessor::gateCrestDb (const float*, float absCrestDb, float) const
{
    return canonSnap.valid ? canonSnap.origCrest : absCrestDb;
}
void GuttaPreciseCutProcessor::provisionalLearn()
{
    if (learnState.load() != (int) LearnState::Learning) return;
    // Provisional tempo estimate (mirror Rescue): session identity
    // at finish needs this capture's tempo, not the last song's.
    if (canonSnap.signalSec >= 15.0
        && (lastSmartEstimateSec < 0.0
            || canonSnap.signalSec - lastSmartEstimateSec >= 10.0))
    { lastSmartEstimateSec = canonSnap.signalSec; postSmartAnalyze(); }
    if (! canonSnap.valid && canonSnap.signalSec < 1.5) return;
    float db[NumBands]; for (int b = 0; b < NumBands; ++b) db[b] = canonSnap.rel[b];
    float gconf = 0; int genre = genreFromRel (canonSnap.rel, gconf);
    float set[NumBands], breatheTgt = 0.0f;
    computeSet (db, genre, canonSnap.origCrest, set, breatheTgt);
    const float glide = 0.35f;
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
    { pendingProvisional = false; pendingStarted = false; attemptFinish(); return; }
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
            teacher = "RELEARNING FROM ZERO on A... give me 25 seconds of signal - numbers build fresh from zero, B lands when I finish.";
        }
        else
        {
            // Host-automation LEARN: B live too (message thread notify).
            if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
            const juce::ScopedLock sl (teacherLock);
            teacher = "LEARNING on B... give me 25 seconds of signal - start or the middle hard part, not half the song. Sidechains carve live while I learn.";
        }
    }
    if (pendingProvisional.exchange (false)) provisionalLearn();
}

juce::String GuttaPreciseCutProcessor::smartEarLine()
{
    return smartWords; // V3 words: displayBpm + family + unsure truth
}
void GuttaPreciseCutProcessor::timerCallback()
{
    if (finishWaiting) attemptFinish();
    else if (lateAdoptArmed) pollLateAdopt();
    else stopTimer();
}
void GuttaPreciseCutProcessor::armLateAdopt()
{
    // Already handshake-exact: nothing to adopt. Otherwise poll
    // for a brother publish for 12 s after the finish.
    if (handshakeUsed.load()) { lateAdoptArmed = false; return; }
    for (int b = 0; b < NumBands; ++b) lateAdoptSet[b] = lastSet[b];
    lateAdoptBreathe = lastBreathe;
    lateAdoptDeadlineMs = juce::Time::getMillisecondCounterHiRes() + 12000.0;
    lateAdoptArmed = true;
    startTimer (250);
}
void GuttaPreciseCutProcessor::pollLateAdopt()
{
    bool moved = std::abs (paramOr (breatheParam, 0.0f) - lateAdoptBreathe) > 0.051f;
    for (int b = 0; b < NumBands && ! moved; ++b)
        moved = std::abs (paramOr (bandParam[b], 0.0f) - lateAdoptSet[b]) > 0.051f;
    if (moved || learnState.load() != (int) LearnState::Learned
        || juce::Time::getMillisecondCounterHiRes() > lateAdoptDeadlineMs)
    { lateAdoptArmed = false; stopTimer(); return; }
    gutta_canon::Read sub;
    if (! consumeRescueCanon (canonSnap, sub, smartBpm.load(),
                              smartBpmUnsure.load()))
        return; // brother not published yet / not this song: keep polling
    // Late adoption only over a measured shape that shows
    // Rescue's cut signature; an offset-window brother read must
    // never replace an already-exact own read (Precise-first).
    if (sub.rel[0] - canonSnap.rel[0] < 0.8f
        || sub.rel[1] - canonSnap.rel[1] < 0.5f)
    { lateAdoptArmed = false; stopTimer(); return; }
    double rmsD = 0;
    for (int b = 0; b < NumBands; ++b)
    { double e = sub.rel[b] - lastFinishRead.rel[b]; rmsD += e * e; }
    lateAdoptArmed = false; stopTimer();
    if (std::sqrt (rmsD / NumBands) <= 0.01) return; // already exact
    finishRead = sub; handshakeUsed = true; smartFingerprintOk = true;
    finishLearn(); // re-finish from the original-song read, exact
}
void GuttaPreciseCutProcessor::attemptFinish()
{
    if (pollSmart() && tempoWaitPosted) tempoWaitDone = true;
    // Chain coherence: all three finish the canonical window at the
    // same song point, so a brother's publish may land a beat after
    // ours. Wait briefly for a fingerprint-matched Rescue read;
    // absent/mismatch after the wait = solo measured read, exact.
    gutta_canon::Read sub;
    if (consumeRescueCanon (canonSnap, sub, smartBpm.load(), smartBpmUnsure.load()))
    {
        finishRead = sub; handshakeUsed = true; smartFingerprintOk = true;
        finishWaiting = false; stopTimer(); finishLearn(); return;
    }
    // Knobs/stems moved between LEARNs: measured input may be a
    // stem solo whose shape cannot fingerprint-match the song.
    // If our signature recognises the handshake read as the same
    // song we already learned, replay those exact numbers.
    if (sigs[0].valid && sigs[0].sigVersion == sigVersionCurrent)
    {
        gutta_canon::Read hr;
        if (readFromGroup (gutta_hs::readGroup ("rescue"), hr))
        {
            double rmsD = 0; float maxDiff = 0;
            for (int b = 0; b < NumBands; ++b)
            { double e = hr.rel[b] - sigs[0].rel[b]; rmsD += e * e;
              maxDiff = juce::jmax (maxDiff, std::abs (hr.rel[b] - sigs[0].rel[b])); }
            rmsD = std::sqrt (rmsD / NumBands);
            if (rmsD <= 0.35 && maxDiff <= 0.6f
                && std::abs (sigs[0].fpLow - hr.fpLow) <= 0.03f)
            {
                finishRead = hr; handshakeUsed = true; smartFingerprintOk = true;
                finishWaiting = false; stopTimer(); finishLearn(); return;
            }
        }
    }
    // Session candidate with no SURE tempo yet: provisional tempo
    // can family-match a wrong song (Daija provisional 76 unsure =
    // Nicco 114 x 2/3). Wait for the final full-capture tempo
    // (max 3 s) before identity decides.
    if (! tempoWaitDone && sigs[0].valid && sessionValid
        && sessionPosMatch (sessionStartSec, sessionEndSec,
                            learnStartPosSec.load())
        && (smartBpm.load() <= 0.0f || smartBpmUnsure.load()))
    {
        double tnow = juce::Time::getMillisecondCounterHiRes();
        if (! tempoWaitPosted)
        {
            tempoWaitPosted = true;
            tempoWaitDeadlineMs = tnow + 3000.0;
            postSmartAnalyze();
            finishWaiting = true; startTimer (50);
            return;
        }
        if (tnow < tempoWaitDeadlineMs) return;
        tempoWaitDone = true; // deadline: decide on best tempo held
    }
    double now = juce::Time::getMillisecondCounterHiRes();
    if (! finishWaiting) { finishWaiting = true; finishDeadlineMs = now + 900.0; startTimer (50); return; }
    if (now < finishDeadlineMs) return;
    finishRead = canonSnap; handshakeUsed = false; smartFingerprintOk = false;
    finishWaiting = false; stopTimer(); finishLearn();
}
void GuttaPreciseCutProcessor::finishLearn()
{
    pendingProvisional = false;
    pendingStarted = false;
    postSmartAnalyze();
    const gutta_canon::Read& rd = finishRead.valid ? finishRead : canonSnap;
    float db[NumBands], rel[NumBands];
    for (int b = 0; b < NumBands; ++b) { db[b] = rd.rel[b]; rel[b] = rd.rel[b]; }
    float peakDbNow = rd.peakDb;
    int key = 0;
    // Tight signature: fingerprint match + rel within 0.35 dB, else
    // recompute exact. Replay exact or recompute exact, never a tenth.
    if (sigs[key].valid && sigs[key].sigVersion == sigVersionCurrent)
    {
        for (int b = 0; b < NumBands; ++b)
            sigs[key].set[b] = clampLearnedSet (b, sigs[key].set[b]);
        sigs[key].breathe = clampLearnedBreathe (sigs[key].breathe);
        gutta_hs::Fingerprint sf; sf.low = sigs[key].fpLow; sf.high = sigs[key].fpHigh;
        sf.mud = sigs[key].fpMud; sf.side = sigs[key].fpSide; sf.crest = sigs[key].fpCrest;
        sf.present = sf.low >= 0 && sf.high >= 0 && sf.mud >= 0 && sf.side >= 0;
        float maxDiff = 0; double rmsD = 0, ma = 0, mb = 0;
        for (int b = 0; b < NumBands; ++b)
        { maxDiff = juce::jmax (maxDiff, std::abs (rel[b] - sigs[key].rel[b]));
          double e = rel[b] - sigs[key].rel[b]; rmsD += e * e; ma += sigs[key].rel[b]; mb += rel[b]; }
        rmsD = std::sqrt (rmsD / NumBands); ma /= NumBands; mb /= NumBands;
        double cov = 0, va = 0, vb = 0;
        for (int b = 0; b < NumBands; ++b)
        { cov += (sigs[key].rel[b] - ma) * (rel[b] - mb);
          va += (sigs[key].rel[b] - ma) * (sigs[key].rel[b] - ma);
          vb += (rel[b] - mb) * (rel[b] - mb); }
        double corr = (va > 0 && vb > 0) ? cov / std::sqrt (va * vb) : 0;
        // Same-song section identity: Mud/Boxy rel shifts ~0.6 dB
        // start->middle (the live tenth), so replay must recognise
        // the same song across sections. Measured separation: Made
        // mid60/mid90 fpLow diff .054/.077, rel RMS .78/1.07, corr
        // .996/.992; wrong songs fpLow/side/crest diffs far larger,
        // rel RMS >5. Tight enough to reject wrong song, loose
        // enough to hold the same song exact.
        auto rf = fpOf (rd);
        // v1.0.25: gates widened to the measured post-Rescue shift
        // (Nicco rel RMS 1.77 max 2.51 fp mud diff 0.064; Made RMS
        // 0.89 max 1.30) so a repeat LEARN on Rescue-processed
        // input - song replayed from the top, session playhead
        // guard cannot fire - still replays the exact stored set.
        // Wrong songs: corr ~0, RMS > 5.9, still rejected.
        bool sameSong = sf.present && rf.present
            && std::abs (sf.low - rf.low) <= 0.12 && std::abs (sf.high - rf.high) <= 0.08
            && std::abs (sf.mud - rf.mud) <= 0.12 && std::abs (sf.side - rf.side) <= 0.08
            && std::abs (sf.crest - rf.crest) <= 4.0
            && corr >= 0.95 && rmsD <= 2.0 && maxDiff <= 3.0f;
        // Handshake-adopted original read beats a stored set that
        // was itself learned from drifted post-Rescue shape: only
        // replay the signature if it already matches this read
        // tight, else recompute exact from the adopted read.
        if (handshakeUsed.load() && ! (rmsD <= 0.35 && maxDiff <= 0.6f))
            sameSong = false;
        // Session identity: intro-vs-body sections of one song can
        // fail every spectral term above (100 NICCO). Forward
        // playhead + tempo family + signature on file = same song.
        if (! sameSong && ! handshakeUsed.load() && sessionValid
            && sessionPosMatch (sessionStartSec, sessionEndSec,
                                learnStartPosSec.load())
            && sessionTempoMatch (sessionTempoBpm, smartBpm.load()))
            sameSong = true;
        if (sameSong)
        {
            for (int b = 0; b < NumBands; ++b)
                if (auto* par = apvts.getParameter (bandId (b)))
                    par->setValueNotifyingHost (par->convertTo0to1 (sigs[key].set[b]));
            if (auto* par = apvts.getParameter ("breathe"))
                par->setValueNotifyingHost (par->convertTo0to1 (sigs[key].breathe));
            sessionValid = true;
            if (sessionStartSec < 0.0) sessionStartSec = learnStartPosSec.load();
            sessionEndSec = std::max (sessionEndSec,
                lastBlockEnd == INT64_MIN ? sessionEndSec
                                          : (double) lastBlockEnd / sr);
            if (smartBpm.load() > 0.0f) sessionTempoBpm = smartBpm.load();
            stageDb = sigs[key].stage; learnPeakDb = sigs[key].peakDb;
            learnCrestDb = sigs[key].crestDb;
            for (int b = 0; b < NumBands; ++b) { learnedRelDb[b] = sigs[key].rel[b]; lastSet[b] = sigs[key].set[b]; }
            lastBreathe = sigs[key].breathe;
            lastFinishRead = sessionRead.valid ? sessionRead : rd;
            stageAcquired = true;
            detectedGenre = sigs[key].genre;
            float gc = 0; genreFromRel (sigs[key].rel, gc); genreConf = gc;
            publishPreciseHand();
            if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
            if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
            learnWasOn = false; learnProgress = 1.0f; relearnFromZero = false;
            learnState = (int) LearnState::Learned;
            const juce::ScopedLock sl (teacherLock);
            teacher = sigs[key].teacher + " | LEARN AGAIN: same song, same numbers held.";
            armLateAdopt();
            return;
        }
    }
    float gconf = 0;
    int genre = genreFromRel (rel, gconf);
    detectedGenre = genre; genreConf = gconf;
    float set[NumBands], breatheSet = 0.0f;
    float gateCrest = rd.origCrest;
    float songSideR = rd.sideR;
    computeSet (db, genre, gateCrest, set, breatheSet);
    if (auto* par = apvts.getParameter ("breathe"))
        par->setValueNotifyingHost (par->convertTo0to1 (breatheSet));
    float peakDb = peakDbNow;
    float stage = std::round (juce::jlimit (-18.0f, 18.0f, -12.0f - peakDb) * 10.0f) / 10.0f;
    learnPeakDb = peakDb; learnCrestDb = gateCrest;
    stageDb = stage;
    stageAcquired = true;
    juce::String line = "GAIN STAGED: peak " + juce::String (peakDb, 1)
        + " pulled " + (stage >= 0 ? "+" : "") + juce::String (stage, 1)
        + " to about -12 before EQ, makeup brings B back under the red | CUT FIRST: ";
    for (int b = 0; b < NumBands; ++b)
    {
        set[b] = std::round (set[b] * 10.0f) / 10.0f;
        if (set[b] == 0.0f) set[b] = 0.0f;
        if (auto* par = apvts.getParameter (bandId (b)))
            par->setValueNotifyingHost (par->convertTo0to1 (set[b]));
        line += juce::String (bandName (b)) + " " + (set[b] >= 0 ? "+" : "") + juce::String (set[b], 1)
              + (b < NumBands - 1 ? "  " : " - delicious.");
    }
    if (gateCrest <= 16.5f)
        line += " | HOT MASTER LAW: hot master, no presence/air boost, cut first - "
                "PRESENCE/AIR/WARMTH/PUNCH held at zero or under, BREATHE 6+ carves. "
                "Seasoning a burn makes it worse; cuts make room.";
    if (handshakeUsed.load()) line += " | HAND TO HAND: Rescue told me the original song shape, numbers sit solo-right in the chain.";
    line += " | 6 RULES: 1 cut before boost 2 cut narrow, boost wide "
            "3 small moves win 4 fix mud/boxy/harsh first "
            "5 season last, taste it 6 A/B it, trust your ear.";
    for (int b = 0; b < NumBands; ++b) { learnedRelDb[b] = rel[b]; lastSet[b] = set[b]; }
    lastBreathe = breatheSet; lastFinishRead = rd;
    if (smartBpm.load() > 0) line += " | " + smartEarLine();
    line += " | STEP-BY-STEP: tap the producer box - each step says what I did, why right then, and the next step. No why saved for the end.";
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false;
    learnProgress = 1.0f;
    relearnFromZero = false;
    learnState = (int) LearnState::Learned;
    {
        LearnSig sg; sg.valid = true; sg.sigVersion = sigVersionCurrent;
        sg.peakDb = peakDb; sg.stage = stage;
        sg.genre = genre; sg.teacher = line; sg.breathe = breatheSet;
        sg.crestDb = gateCrest; sg.sideR = songSideR;
        sg.fpLow = rd.fpLow; sg.fpHigh = rd.fpHigh; sg.fpMud = rd.fpMud;
        sg.fpSide = rd.fpSide; sg.fpCrest = rd.fpCrest;
        for (int b = 0; b < NumBands; ++b) { sg.rel[b] = rel[b]; sg.set[b] = clampLearnedSet (b, set[b]); }
        sg.breathe = clampLearnedBreathe (sg.breathe);
        sigs[0] = sg;
    }
    // Anchor the session: this learn's timeline + tempo.
    sessionValid = true;
    sessionStartSec = learnStartPosSec.load();
    sessionEndSec = lastBlockEnd == INT64_MIN ? sessionStartSec
                                              : (double) lastBlockEnd / sr;
    sessionTempoBpm = smartBpm.load();
    sessionRead = rd;
    publishPreciseHand();
    armLateAdopt();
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

    const bool offline = isNonRealtime();
    bool learnOn = paramOr (learnParam, 0.0f) > 0.5f; // offline bounce capture allowed, flip deferred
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
    // TRANSPORT LEARN law: arm on press, capture ONLY while playhead
    // playing+advancing (offline bounce allowed); no playhead = not
    // playing. Any discontinuity >0.5s either direction (seek/loop/
    // song-switch) resets capture cleanly. Stopped+audio = progress 0.
    bool playing = offline, advancing = offline;
    int64_t posSamp = INT64_MIN;
    if (! offline)
    {
        playing = false; advancing = false;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                playing = pos->getIsPlaying();
                if (pos->getTimeInSamples()) posSamp = *pos->getTimeInSamples();
                else if (pos->getTimeInSeconds()) posSamp = (int64_t) (*pos->getTimeInSeconds() * sr);
            }
        if (playing && posSamp != INT64_MIN)
        {
            advancing = lastBlockEnd == INT64_MIN || posSamp != lastBlockEnd - n;
            if (learnState.load() == (int) LearnState::Learning
                && lastBlockEnd != INT64_MIN
                && std::llabs (posSamp - lastBlockEnd) > (int64_t) (0.5 * sr))
                learnArm = true; // discontinuity: recapture clean
        }
        if (posSamp != INT64_MIN) lastBlockEnd = posSamp + n;
    }
    const bool captureLive = playing && advancing;
    if ((pendingFinish.load() || pendingNoSignal.load()) && ! offline)
        triggerAsyncUpdate();
    if (learnArm.exchange (false))
    {
        learnStartPosSec = posSamp != INT64_MIN ? (double) posSamp / sr : -1.0;
        canon.reset(); learnProgress = 0.0f;
        learnSignalSamples = learnTotalSamples = 0;
        lastProvisionalSamples = 0;
        for (int b = 0; b < NumBands; ++b) { ears[b].reset(); earEnv[b] = 0; }
        tempoEar.resetForLearn(); smartFeedStarted = false;
    }
    const bool learning = learnState.load() == (int) LearnState::Learning
                       && ! pendingFinish.load() && ! pendingNoSignal.load()
                       && captureLive;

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

    // Smart-ear + canonical feed: only while transport truly plays.
    if (learning)
    {
        float pk = 0;
        for (int cc = 0; cc < chs; ++cc)
            pk = juce::jmax (pk, finiteOr (mainBus.getMagnitude (cc, 0, n), 0.0f));
        if (pk > 1.0e-6f) smartFeedStarted = true;
        if (smartFeedStarted.load())
            tempoEar.feedBlock (mainBus.getReadPointer (0),
                                chs > 1 ? mainBus.getReadPointer (1) : nullptr, n);
        bool canonDone = canon.feed (mainBus.getReadPointer (0),
                                     chs > 1 ? mainBus.getReadPointer (1) : nullptr, n);
        learnProgress = (float) canon.progress();
        if (canonDone)
        {
            snapshotLearn();
            pendingFinish = true;
            triggerAsyncUpdate();
        }
        else if (canon.attemptSec() >= 90.0 && canon.signalSec() < 1.0)
        {
            pendingNoSignal = true;
            triggerAsyncUpdate();
        }
        else if (canon.signalSec() >= 1.5
                 && canon.signalSec() * sr - lastProvisionalSamples >= 1.0 * sr)
        {
            lastProvisionalSamples = canon.signalSec() * sr;
            snapshotLearn();
            pendingProvisional = true;
            triggerAsyncUpdate();
        }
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
    state.setProperty ("genreConf", genreConf.load(), nullptr);
    state.setProperty ("stageDb", stageDb.load(), nullptr);
    state.setProperty ("learnPeakDb", learnPeakDb.load(), nullptr);
    state.setProperty ("editorCovered", editorCovered.load(), nullptr);
    for (int b = 0; b < NumBands; ++b)
        state.setProperty ("rel" + juce::String (b), learnedRelDb[b].load(), nullptr);
    // SOLO deliberately NOT saved: it is a listen tool, not learned state.
    // v1.0.15 signature stamp: pre-v1.0.15 state has no stamp and
    // its signatures are invalidated on restore (see setState).
    state.setProperty ("sigVersion", sigVersionCurrent, nullptr);
    state.setProperty ("sessionValid", sessionValid, nullptr);
    state.setProperty ("sessionStartSec", sessionStartSec, nullptr);
    state.setProperty ("sessionEndSec", sessionEndSec, nullptr);
    state.setProperty ("sessionTempoBpm", sessionTempoBpm, nullptr);
    for (int k = 0; k < numPresets; ++k)
        if (sigs[k].valid && sigs[k].sigVersion == sigVersionCurrent)
    {
        juce::String s = juce::String (sigs[k].peakDb, 3) + "," + juce::String (sigs[k].stage, 3)
            + "," + juce::String (sigs[k].breathe, 3) + "," + juce::String (sigs[k].genre);
        for (int b = 0; b < NumBands; ++b) s += "," + juce::String (sigs[k].rel[b], 3);
        for (int b = 0; b < NumBands; ++b) s += "," + juce::String (sigs[k].set[b], 3);
        s += "," + juce::String (sigs[k].fpLow,5) + "," + juce::String (sigs[k].fpHigh,5)
           + "," + juce::String (sigs[k].fpMud,5) + "," + juce::String (sigs[k].fpSide,5)
           + "," + juce::String (sigs[k].fpCrest,4) + "," + juce::String (sigs[k].crestDb,4)
           + "," + juce::String (sigs[k].sideR,5);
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
            if (ls == (int) LearnState::Learning) ls = (int) LearnState::Idle; // mid-LEARN restore = Idle, never mixed window
            learnState = juce::jlimit (0, 3, ls);
            genreConf = juce::jlimit (0.0f, 1.0f, finiteOr ((float) state.getProperty ("genreConf", 0.0), 0.0f));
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
                if (parts.size() >= 4 + 2 * NumBands + 7)
                {
                    int o = 4 + 2 * NumBands;
                    s.fpLow = juce::jlimit (-1.0f, 1.0f, finiteOr (parts[o].getFloatValue(), -1.0f));
                    s.fpHigh = juce::jlimit (-1.0f, 1.0f, finiteOr (parts[o+1].getFloatValue(), -1.0f));
                    s.fpMud = juce::jlimit (-1.0f, 1.0f, finiteOr (parts[o+2].getFloatValue(), -1.0f));
                    s.fpSide = juce::jlimit (-1.0f, 1.0f, finiteOr (parts[o+3].getFloatValue(), -1.0f));
                    s.fpCrest = juce::jlimit (0.0f, 45.0f, finiteOr (parts[o+4].getFloatValue(), 0.0f));
                    s.crestDb = juce::jlimit (0.0f, 45.0f, finiteOr (parts[o+5].getFloatValue(), 99.0f));
                    s.sideR = juce::jlimit (-1.0f, 1.0f, finiteOr (parts[o+6].getFloatValue(), -1.0f));
                }
                s.teacher = raw.fromFirstOccurrenceOf ("\n", false, false);
                sigs[k] = s;
            }
            sessionValid = (bool) state.getProperty ("sessionValid", false)
                        && sigs[0].valid;
            sessionStartSec = juce::jlimit<double> (-1.0, 86400.0,
                finiteOr ((float) state.getProperty ("sessionStartSec", -1.0), -1.0f));
            sessionEndSec = juce::jlimit<double> (-1.0, 86400.0,
                finiteOr ((float) state.getProperty ("sessionEndSec", -1.0), -1.0f));
            sessionTempoBpm = juce::jlimit (0.0f, 300.0f,
                finiteOr ((float) state.getProperty ("sessionTempoBpm", 0.0), 0.0f));
            if (! (sessionTempoBpm > 0.0f)) sessionValid = false;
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

juce::AudioProcessorEditor* GuttaPreciseCutProcessor::createEditor()
{ return new GuttaPreciseCutEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{ return new GuttaPreciseCutProcessor(); }
