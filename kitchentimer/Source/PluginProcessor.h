#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <vector>
#include "SmartEarTempoKey.h"
#include "SmartAnalyzeWorker.h"
#include "BundleHandshake.h"
#include "CanonicalMeasure.h"

// GUTTA KITCHEN TIMER v1.0.1 - Gutta's idea, Muse design (2026-12-16).
// v1.0.1: WHY teaching tied to the learned numbers (tap OPEN, tap the
// box to walk SPACE/TIME/ECHO/WET/OUTPUT + reverb-vs-delay), SOLO each
// job (tap a knob name: SPACE=reverb only, TIME=one timed echo,
// ECHO=repeats only, WET=space only no dry, OUTPUT=dry trim only),
// quiz answer fades pending then pops back right/wrong + why, and
// numbers/ranges on every control. Face v6 geometry unchanged.
// Reverb + delay in ONE learning/teaching plugin, fifth in the set:
// Rescue -> Precise Cut -> Pressure Cooker -> KITCHEN TIMER -> Final Boss
// (space goes on after the squeeze, before the Boss seals it loud).
// Five sliding knobs only (face v6): SPACE (room size/decay), TIME
// (echo division, tempo-synced), ECHO (repeats/feedback), WET (how
// much space), OUTPUT (trim, his hand). Under the hood LEARN's
// sweet-spot finder sets duck, pre-delay, damping,
// wet high/low filters and the delay/reverb balance from the song's
// tempo and density. Fresh insert: zero/A/red, dry exact, no pop.
// Preset mash waits zero/A/red, only LEARN sets. LEARN turtle 25s minimum (start or middle hard part),
// repeat LEARN same song+preset = exact same numbers. A/B loudness-
// aware, gain-stage -12 lesson first, ceiling -1, owner no lock.
class GuttaKitchenTimerProcessor : public juce::AudioProcessor,
                                   private juce::AsyncUpdater, private juce::Timer
{
public:
    static constexpr const char* version = "1.0.7";
    GuttaKitchenTimerProcessor();
    ~GuttaKitchenTimerProcessor() override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA KITCHEN TIMER"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; } // reverb+echo tail rings out
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    enum Knob { Space=0, Time, Echo, Wet, Output, NumKnobs };
    static const char* knobId (int k);
    static const char* knobName (int k);
    static const char* timeName (int idx);          // 1/8, 1/8., 1/4, 1/4., 1/2
    static const char* knobRangeText (int k);       // range shown under every knob
    // SOLO each function (tap knob name on the face, tap again = off).
    enum Solo { SoloNone=0, SoloSpace, SoloTime, SoloEcho, SoloWet, SoloOutput };
    static const char* soloName (int mode);
    void setSolo (int mode);
    int soloMode() const;
    // Deeper WHY, tied to the exact learned numbers (not generic text).
    juce::String whyLine (int knob) const;
    juce::String reverbVsDelayLine() const;
    bool whyReady() const { return whyValid; }
    static float timeBeats (int idx);               // in quarter notes
    void applyPreset (int index);
    void zeroAll(); // ZERO law: zero/A/red, memory cleared
    static const char* presetName (int i);
    static constexpr int numPresets = 5; // AUTO VOCAL HOOK BEAT HALL
    static constexpr double learnSeconds = 25.0; // TIMER LAW: at least 25s signal, not half song

    enum class LearnState { Idle, Learning, Learned, NoSignal };
    std::atomic<int> learnState { (int) LearnState::Idle };
    std::atomic<float> learnProgress { 0.0f };
    std::atomic<float> inLevelDb { -60.0f }, outLevelDb { -60.0f };
    std::atomic<float> wetLevelDb { -60.0f };       // space level, truthful meter
    std::atomic<int> detectedSource { 1 };          // 1 VOCAL 2 HOOK 3 BEAT 4 HALL
    std::atomic<float> duckDb { 5.0f };            // sweet-spot duck under hood
    std::atomic<float> stageDb { 0.0f };            // GAIN STAGE first: peak to about -12
    std::atomic<float> learnPeakDb { -60.0f };
    std::atomic<float> bpm { 90.0f };               // shared V2 smart-ear read (host only if ears unsure)
    std::atomic<int> keyRoot { -1 }; std::atomic<bool> keyMinor { false };
    std::atomic<bool> bpmUnsure { true }, memberUnsure { true }, keyUnsure { true };
    std::atomic<int> smartDisplayBpm { 0 };
    std::atomic<bool> smartReady { false };
    gutta::SmartAnalyzeWorker smartWorker;
    juce::String smartEarWords; // message-thread V2 words, same read as words/knob/handshake
    std::atomic<float> predelayMs { 30.0f };        // under hood, shown in teacher box
    std::atomic<float> decaySec { 1.2f };           // under hood from SPACE
    juce::String teacherLine();
    void startLearn();
    void finishLearnNowForTest() { finishLearn(); }
    bool numbersGliding() const { return gliding.load(); }
    void resetAllForTest();

private:
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void startNumberGlide (const float target[NumKnobs]);
    std::atomic<bool> gliding { false };
    float glideFrom[NumKnobs] {}, glideTo[NumKnobs] {}; int glideStep = 0;
    double glideStartMs = 0;
    static constexpr int glideSteps = 40; // 1.6s gradual numbers, time-based
    void finishLearn();
    void resetLearnCounters();
    void snapSmoothToParams();
    double sr = 44100.0;
    bool preparedOnce = false;

    // --- DSP state (allocated in prepareToPlay only, never audio thread) ---
    struct Comb { std::vector<float> buf; int idx = 0; float lp = 0; };
    struct Allpass { std::vector<float> buf; int idx = 0; };
    Comb combs[2][8]; Allpass allpasses[2][4];
    std::vector<float> preBuf[2]; int preIdx = 0;       // pre-delay line
    std::vector<float> dlyBuf[2]; int dlyIdx = 0;       // stereo echo line
    float dlyLp[2] {0,0}, dlyHp[2] {0,0}, dlyHpIn[2] {0,0};
    float wetHp[2] {0,0}, wetHpIn[2] {0,0}, wetLp[2] {0,0};
    float duckEnv = 0, duckGain = 1.0f;
    float smSpace=0, smTime=0, smEcho=0, smWet=0, smOutput=0;
    // Solo gains glide (~30ms) so solo in/out never pops; DSP keeps
    // running underneath, tails stay natural when you unsolo.
    float smDryGain=1.0f, smRoomGain=1.0f, smEchoGain=1.0f, smFbScale=1.0f;
    void soloTargets (int mode, float& dry, float& room, float& echo, float& fb) const;
    void snapSoloGains();
    // Learned snapshot the WHY pages teach from.
    bool whyValid = false;
    float whySet[NumKnobs] {}; int whySrc = 1;
    float whyTrans=0, whyCrest=0, whyBpm=90, whyPredelay=30, whyDecay=0.65f;
    float whyDuck=5.0f, whyStage=0, whyPeak=-12.0f;
    void storeWhy (const float set[NumKnobs], int src, float trans, float crest,
                   float bpmEst, float predelay, float decay, float duck,
                   float stage, float peakDb);
    float smDelaySamples = 11025.0f;
    float stageSmoothDb = 0.0f, autoPeakHoldDb = -60.0f;
    float abFade = 0.0f;
    float inEnv = 0, outEnv = 0, wetEnv = 0;
    float rmsIn = 0, rmsOut = 0, matchCompDb = 0, matchGainLin = 1.0f;
    float lowState = 0, hostBpm = 0.0f;

    int learnPresetAtStart = 0;
    bool learnWasOn = false;
    std::atomic<bool> learnResetRequest { false };
    std::atomic<bool> pendingFinish { false };
    std::atomic<bool> pendingNoSignal { false };
    std::atomic<bool> pendingTeacherStart { false };
    struct LearnSig { bool valid=false; float peakDb=-60, stage=0, crest=0, lowRatio=0,
                      transPerSec=0, bpmEst=90, predelay=30;
                      int src=1; float set[NumKnobs] {}; juce::String teacher;
                      juce::String smart; int keyRoot=-1; bool keyMinor=false;
                      bool bpmUnsure=true, memberUnsure=true, keyUnsure=true; };
    LearnSig sigs[numPresets];
    double learnSignal = 0, learnTotal = 0, learnSumSq = 0, learnLowSq = 0;
    float learnPeak = 0;
    long learnTransients = 0;
    // Fixed-duration LEARN frames (512/44100 s), mono, relative
    // thresholds: numbers identical at any buffer/SR/staging.
    int frameLen = 512, frameFill = 0;
    double frPow = 0, frLowSq = 0; float frPeak = 0;
    float prevFrRms = 0, runMaxFrRms = 0; int framesSinceTrans = 99;
    gutta::SmartEarTempoKey tempoEar; // shared V3 ears, whole set
    std::atomic<int> smartGen { 0 };
    std::atomic<bool> smartFeedStarted { false };
    std::atomic<bool> learnFrozen { false };
    gutta::TempoKey lastTk;
    bool finishWaitingWorker = false;
    struct FinishSnap { double signal=0,sumSq=0,lowSq=0; float peak=0; long trans=0; int flavor=0; };
    FinishSnap finishSnap;
    int64_t lastPlayPos = INT64_MIN; bool wasStopped = false;
    void clearSmart(); bool pollSmart(); void finishLearnWithTk (gutta::TempoKey tk);
    juce::String buildTeacher (float peakDb, float stage, float bpmEst, int src,
        const float set[NumKnobs], float decay, float predelay, float delayMs,
        float duck, const juce::String& smart, int flavor) const;
    // SMART P0 v1.0.7 (face untouched): publish timer{}+tempo only,
    // never genre; preset/ZERO = zero memory + retract timer{}.
    void publishHandshake (int src, float bpmEst);
    void clearLearnMemory();
    float lastLowRatio = 0, lastCrest = 0, lastTrans = 0;
    // INTEGRATION (SMART P0): THE fingerprint is the trio
    // CanonicalMeasure.h maths (byte-identical copy here): 7-band
    // shares, fpLow fourth-root, fpHigh/fpMud shares, fpSide,
    // fpCrest origCrest. Timer feeds it read-only from its LEARN
    // capture and snapshots at freeze; timer{}/tempo publish that
    // fp and brother-tempo adoption matches on it in full (was a
    // lowRatio+crest partial whose low scale, 0.765 on Made, never
    // matched Precise canonical low 0.889). Timer numbers/face/DSP
    // untouched: lowRatio/crest still drive its own read as before.
    gutta_canon::Measure canonFp; // audio thread only
    std::atomic<float> canonFpLow{-1}, canonFpHigh{-1}, canonFpMud{-1},
                       canonFpSide{-1}, canonFpCrest{0};
    std::atomic<bool> canonFpPresent{false};
    gutta_hs::Fingerprint canonFingerprint() const {
        return { canonFpLow.load(), canonFpHigh.load(), canonFpMud.load(),
                 canonFpSide.load(), canonFpCrest.load(),
                 canonFpPresent.load() };
    }
    void snapshotCanonFp(); // audio thread, at LEARN freeze
    int lastBlockN = 0;
    mutable juce::CriticalSection teacherLock;
    juce::String teacher { "GAIN STAGE first: peak sits about -12 before any space. Hit LEARN from the start or the middle hard part, I clock a full 25 seconds." };
    std::atomic<float>* pSpace=nullptr; std::atomic<float>* pTime=nullptr;
    std::atomic<float>* pEcho=nullptr; std::atomic<float>* pWet=nullptr;
    std::atomic<float>* pOutput=nullptr; std::atomic<float>* pPreset=nullptr;
    std::atomic<float>* pAb=nullptr; std::atomic<float>* pLearn=nullptr;
    std::atomic<float>* pSolo=nullptr;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaKitchenTimerProcessor)
};
