#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include "SmartEarTempoKey.h"
#include "SmartAnalyzeWorker.h"
#include "BundleHandshake.h"
#include "CanonicalMeasure.h"

// GUTTA PRECISE CUT - simple learning EQ.
// Cut before boost, in order. Dynamics breathes. Two sidechains,
// bus inside the EQ: SC1 VOCAL carves space, SC2 KICK ducks mud.
// No sidechain hooked up? Internal band ears do the same job.
//
// v1.0.4 chain fixes: B is level-matched to A (gain-stage to about
// -12 under the hood before the EQ, makeup after it - teacher still
// says GAIN STAGED first), A/B crossfades, LEARN finishes on the
// message thread (AsyncUpdater - no lock/alloc/host-notify on the
// audio thread), BREATHE detector rescaled so it is clearly audible
// at staged level, stage glide + hysteresis (no pumping), insert /
// restart / restore fades with state sync, sidechain hysteresis,
// NaN guards, per-sample smoothing of every audible gain.
class GuttaPreciseCutProcessor : public juce::AudioProcessor,
                                 private juce::AsyncUpdater, private juce::Timer
{
public:
    static constexpr const char* version = "1.0.26";
    // v1.0.15: LEARN signature stamp. Signatures saved before
    // v1.0.15 (no stamp) are invalid on restore - a stale stored
    // set (e.g. HARSH -6.3, which fresh LEARN can never produce)
    // must never snap back on repeat LEARN.
    static constexpr int sigVersionCurrent = 1023; // v1.0.23 SMART P0: canonical 25 signal-sec read - older sigs must relearn, never replay old numbers
    GuttaPreciseCutProcessor();
    ~GuttaPreciseCutProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA PRECISE CUT"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Band order = LEARN order. Cuts first, boosts after.
    enum Band { Mud = 0, Boxy, Harsh, Warmth, Punch, Presence, Air, NumBands };
    static const char* bandName (int b);
    static const char* bandId (int b);
    static float bandFreq (int b);
    // v1.0.8 face numbers: freq + working range per band, matching DSP homes.
    static const char* bandFreqLabel (int b);
    static const char* bandRangeLabel (int b);
    static float bandRangeLow (int b);
    static float bandRangeHigh (int b);
    // v1.0.8 SOLO (like Final Boss): hear one band/function alone.
    // -1 none, 0..6 band, 7 BREATHE, 8 SC1, 9 SC2. Pop-free crossfade,
    // NEVER saved in state and never baked into learned numbers.
    enum Solo { SoloNone = -1, SoloBreathe = 7, SoloSc1 = 8, SoloSc2 = 9 };
    std::atomic<int> solo { SoloNone };
    void setSolo (int s) { solo = juce::jlimit (-1, 9, s); }
    std::atomic<float> learnedRelDb[NumBands]; // ears' heard excess vs middle, for WHY
    juce::StringArray whyLessons(); // message thread: deeper WHY, tied to learned values
    void applyPreset (int index);
    void zeroAll(); // ZERO law: everything zero/A/LEARN red waiting
    static const char* presetName (int i);
    static constexpr int numPresets = 4; // AUTO, GUTTA RAP, GUTTA R&B, GUTTA ALL GENRES

    enum class LearnState { Idle, Learning, Learned, NoSignal };
    std::atomic<int> learnState { (int) LearnState::Idle };
    std::atomic<float> learnProgress { 0.0f };
    std::atomic<float> bandLevelDb[NumBands];
    std::atomic<float> sc1LevelDb { -60.0f }, sc2LevelDb { -60.0f };
    std::atomic<float> inLevelDb { -60.0f }, outLevelDb { -60.0f };
    std::atomic<int> detectedGenre { 3 }; // 1 RAP, 2 R&B, 3 ALL/unknown until LEARN lands
    std::atomic<float> genreConf { 0.0f }; // sole genre publisher confidence
    std::atomic<bool> handshakeUsed { false }; // canonical read substituted from Rescue
    std::atomic<float> stageDb { 0.0f };       // AUTO gain stage under hood, beat sits about -12 before EQ
    std::atomic<float> autoPeakDb { -60.0f };  // raw peak auto-stage heard
    std::atomic<float> learnPeakDb { -60.0f }; std::atomic<float> learnCrestDb { 99.0f }; // raw peak LEARN heard
    std::atomic<int> editorCovered { 1 };      // producer box cover survives reopen
    std::atomic<float> dynCutDb[NumBands];
    std::atomic<float> makeupDb { 0.0f }; // level-match makeup correction, diagnostics
    // Smart ear tempo/key (bench): fed during LEARN, analyzed on
    // message thread at finish. Estimate + alt, never hidden.
    std::atomic<float> smartBpm { 0 }, smartAltBpm { 0 }, smartBpmConf { 0 };
    std::atomic<int> smartKeyRoot { -1 }; std::atomic<bool> smartKeyMinor { true };
    std::atomic<float> smartKeyCorr { 0 }, smartKeyMargin { 0 };
    // MERGED V3: display-locked BPM + unsure flags + worker words.
    std::atomic<int> smartDisplayBpm { 0 };
    std::atomic<bool> smartBpmUnsure { true }, smartMemberUnsure { true }, smartKeyUnsure { true };
    std::atomic<bool> smartReady { false };
    gutta::SmartAnalyzeWorker smartWorker;
    juce::String smartEarLine();
    juce::String teacherLine(); // message thread only
    void startLearn();          // message thread only: arms, audio thread consumes
    // test hooks
    void finishLearnNowForTest();

private:
    struct Biquad
    {
        float b0=1,b1=0,b2=0,a1=0,a2=0, x1=0,x2=0,y1=0,y2=0;
        float tb0=1,tb1=0,tb2=0,ta1=0,ta2=0; // coefficient targets, lerped per sample
        void reset() { x1=x2=y1=y2=0; }
        void snapToTarget() { b0=tb0; b1=tb1; b2=tb2; a1=ta1; a2=ta2; }
        void smoothTowardTarget (float k)
        {
            b0 += k * (tb0 - b0); b1 += k * (tb1 - b1); b2 += k * (tb2 - b2);
            a1 += k * (ta1 - a1); a2 += k * (ta2 - a2);
        }
        float process (float x)
        {
            if (! std::isfinite (x)) x = 0.0f;
            float y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2;
            x2=x1; x1=x; y2=y1; y1=y;
            if (! std::isfinite (y)) { reset(); return 0.0f; }
            if (std::abs (y) < 1.0e-18f) { y = 0.0f; y1 = 0.0f; }
            return y;
        }
    };
    void setPeak (Biquad& f, float freq, float q, float gainDb);
    void setShelf (Biquad& f, float freq, float gainDb, bool high);
    void setBandpass (Biquad& f, float freq, float q);
    void finishLearn();                 // message thread only
    void attemptFinish();               // wait-for-brother then finish
    void armLateAdopt();                // v1.0.26: brother publish may land after finish
    void pollLateAdopt();               // message thread timer poll, 12 s window
    void timerCallback() override;      // finish-wait poll only
    void publishPreciseHand();          // precise{} owner group + tempo
    void retractOwnHand();              // ZERO/preset/new LEARN tombstone
    void provisionalLearn();            // message thread only, gradual numbers
    void handleAsyncUpdate() override;  // message thread only
    void snapshotLearn();               // audio thread: atomics only
    void computeSet (const float db[NumBands], int effGenre, float peakDb,
                     float set[NumBands], float& breatheOut) const;
    static constexpr int histBins = 192;
    float histPercentileDb (const long hist[histBins], double q) const; // snapshot histogram
    float robustCrestDb (float rmsDb) const; // p99.5 block-peak crest, snapshot
    float gateCrestDb (const float db[NumBands], float absCrestDb, float rmsDb) const;
    void syncAudioState();              // prepare/restore: no jumps, fade in

    double sr = 44100.0;
    Biquad eq[2][NumBands];
    Biquad soloEq[2][NumBands]; // solo bank, always warm (no pop on solo)
    float soloBlend = 0.0f; int activeSolo = -1;
    float dynBreatheSmooth[NumBands] {}, dynSc1Smooth[NumBands] {}, dynSc2Smooth[NumBands] {};
    float dynBreatheTarget[NumBands] {}, dynSc1Target[NumBands] {}, dynSc2Target[NumBands] {};
    Biquad ears[NumBands];           // internal analysis (the bus inside)
    float earEnv[NumBands] {};
    float sc1Env = 0, sc2Env = 0, inEnv = 0, outEnv = 0;
    bool sc1External = false, sc2External = false; // hysteresis state
    float dynSmooth[NumBands] {}, dynTarget[NumBands] {};
    float lastTargetGain[NumBands] { 999,999,999,999,999,999,999 };
    bool coeffSync = true;
    int coeffCounter = 0;
    // Per-sample smoothed audible gains (no block steps, no zipper).
    float stageSmoothDb = 0.0f;
    float mixSmooth = 0.0f;          // 0 = A original, 1 = B carved
    float fadeGain = 0.0f;           // insert/restart/restore fade-in
    float breatheSmooth = 0.0f, outputSmoothDb = 0.0f, compSmoothDb = 0.0f;
    float warmthSmooth = 0.0f, presSmooth = 0.0f, airSmooth = 0.0f;
    float presFast[2] {}, presSlow[2] {};
    // Loudness-match servo: slow makeup correction so B sits level
    // with A even after deep cuts/BREATHE. OUTPUT trim stays on top.
    double drySqEnv = 0.0, wetSqEnv = 0.0;
    float makeupCorrDb = 0.0f, makeupCorrSmoothDb = 0.0f;
    bool makeupAcquired = false;
    // LEARN analysis: audio thread owns these; message thread only
    // ever reads the atomic snapshot taken when LEARN finishes.
    std::atomic<bool> learnWasOn { false };
    std::atomic<bool> learnArm { false };
    std::atomic<bool> relearnFromZero { false }; // ZERO pressed: next LEARN relearns from zero on A, no instant B/old numbers
    std::atomic<bool> pendingFinish { false }, pendingNoSignal { false };
    std::atomic<bool> pendingProvisional { false }, pendingStarted { false };
    double learnSignalSamples = 0, learnTotalSamples = 0;
    double learnEnergy[NumBands] {}; double learnMonoEnergy = 0; double learnEnergySamples = 0;
    double learnMidSq = 0, learnSideSq = 0; // song stereo identity, hand-to-hand to Boss
    float learnPeak = 0.0f;
    // chainfix3 bench: block peak/RMS dB histograms over the LEARN
    // programme window (0.5 dB bins, -90..+6). Percentile crest is
    // robust to a few upstream-boosted transients; absolute-peak
    // crest is not (Bounce -12 chain crest 18.11 vs solo 15.98).
    long learnHistPeak[histBins] {}; long learnHistRms[histBins] {}; long learnHistBlocks = 0;
    long snapHistPeak[histBins] {}; long snapHistRms[histBins] {}; long snapHistBlocks = 0;
    // MERGED canonical LEARN chunks: 512-sample accounting at any
    // host buffer (64..2048 numbers/hist/clock identical to 512).
    int chunkFill = 0; double chunkEnergy[NumBands] {};
    double chunkMono = 0, chunkMid = 0, chunkSide = 0;
    float chunkPeakMono = 0, chunkRawPeak = 0;
    double lastProvisionalSamples = 0;
    gutta::SmartEarTempoKey tempoEar;
    std::atomic<int> smartGen { 0 };
    std::atomic<bool> smartFeedStarted { false };
    gutta::TempoKey lastTk; juce::String smartWords;
    bool smartFingerprintOk = false;
    float lastGenreRel[NumBands] {}; float lastGenreCrest = -1, lastGenreSideR = -1;
    int64_t lastPlayPos = INT64_MIN; bool wasStopped = false;
    void clearSmart(); void postSmartAnalyze(); bool pollSmart(); void applySmartTk (gutta::TempoKey tk);
    std::atomic<double> snapEnergy[NumBands];
    std::atomic<double> snapSignalSamples { 0.0 };
    std::atomic<float> snapPeak { 0.0f }; std::atomic<double> snapMonoEnergy { 0.0 }; std::atomic<double> snapEnergySamples { 0.0 };
    std::atomic<double> snapMidSq { 0.0 }; std::atomic<double> snapSideSq { 0.0 };
    // LEARN TRUTH: song+preset signature. Repeat LEARN same song+preset
    // returns EXACT stored numbers/stage - no drift, no volume cut.
    struct LearnSig { bool valid=false; int sigVersion=0; float rel[NumBands]{}; float peakDb=-60;
        float set[NumBands]{}; float breathe=0, stage=0; int genre=3; float crestDb=99.0f; float sideR=-1.0f; float fpLow=-1,fpHigh=-1,fpMud=-1,fpSide=-1,fpCrest=0; juce::String teacher; };
    LearnSig sigs[numPresets];
    std::atomic<int> learnPresetAtStart { 0 };
    // Session same-song identity (see PluginProcessor.cpp): capture
    // start playhead (audio thread) + last learned session anchor
    // (message thread). ZERO/preset clears sessionValid.
    std::atomic<double> learnStartPosSec { -1.0 };
    bool sessionValid = false;
    double sessionStartSec = -1.0, sessionEndSec = -1.0;
    float sessionTempoBpm = 0.0f;
    gutta_canon::Read sessionRead; // song read behind the numbers
    bool tempoWaitPosted = false, tempoWaitDone = false;
    double tempoWaitDeadlineMs = 0.0;
    double lastSmartEstimateSec = -1.0;
    float autoPeakHoldDb = -60.0f;
    bool stageAcquired = false;      // first strong peak stages at once (makeup hides it)
    // Cached raw parameter pointers: no map lookup / String alloc on audio thread.
    std::atomic<float>* bandParam[NumBands] {};
    std::atomic<float>* breatheParam = nullptr, *outputParam = nullptr;
    std::atomic<float>* abParam = nullptr, *presetParam = nullptr;
    std::atomic<float>* sc1Param = nullptr, *sc2Param = nullptr;
    std::atomic<float>* learnParam = nullptr;
    gutta_canon::Measure canon;         // canonical 25 signal-sec read (audio thread)
    gutta_canon::Read canonSnap;        // snapshot at finish/provisional
    gutta_canon::Read finishRead;       // measured or handshake-substituted canonical
    gutta_canon::Read lastFinishRead;
    float lastSet[NumBands] {}; float lastBreathe = 0;
    bool finishWaiting = false; double finishDeadlineMs = 0;
    // v1.0.26 late adoption: if Rescue's publish lands after our
    // finish (LEARN pressed after ours, tempo wait, slow stems),
    // adopt the original-song read and re-finish exact - but only
    // within 12 s, only same-song identity, and never over knobs
    // the user has moved by hand since the finish.
    bool lateAdoptArmed = false; double lateAdoptDeadlineMs = 0;
    float lateAdoptSet[NumBands] {}; float lateAdoptBreathe = 0;
    int64_t lastBlockEnd = INT64_MIN;
    juce::CriticalSection teacherLock; // message thread only, never audio
    juce::String teacher { "PRODUCER IN THE ROOM: auto gain-stage first, beat sits about -12, then I cut, then I season." };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPreciseCutProcessor)
};
