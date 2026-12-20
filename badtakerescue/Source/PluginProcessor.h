#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "RescueDSP.h"
#include "License.h"
#include "ScNetCache.h"
#include "StemLatch.h"
#include "StemContinuity.h"
#include "SmartEarTempoKey.h"
#include "SmartAnalyzeWorker.h"
#include "BundleHandshake.h"
#include "CanonicalMeasure.h"
#include <atomic>
#include <array>
#include <condition_variable>
#include <mutex>
#include <thread>

class BadTakeRescueProcessor : public juce::AudioProcessor,
                               private juce::AsyncUpdater, private juce::Timer {
public:
    static constexpr const char* version = "1.0.50";
    BadTakeRescueProcessor();
    ~BadTakeRescueProcessor() override;
    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    rescue::Engine engine;
    rescue::MonitorSplit monitor; // stem split
    rescue::Engine engineBeat; // v1.0.14 beat stem own remembered settings
    rescue::Engine engineCombined; // v1.0.34 clean combined (v1.0.11 path) + LEARN analysis
    rescue::Engine engineSub; // v1.0.41 latched sub-stems hear the beat box (knob truth)
    gutta::SmartEarTempoKey smartEars; // merged shared V3 ears, whole set
    gutta::SmartAnalyzeWorker smartWorker;
    std::atomic<int> smartDisplayBpm{0};
    std::atomic<bool> smartBpmUnsure{true}, smartMemberUnsure{true}, smartKeyUnsure{true};
    std::atomic<bool> smartReady{false};
    scnetcache::StemCache stemCache; // v1.0.28 offline AI stems
    std::atomic<int64_t> hostPos{0};
    // editor-facing truthful state
    std::atomic<float> inLevel{0}, outLevel{0};
    std::atomic<int> learnState{0};
    std::atomic<float> learnProgress{0};
    std::atomic<bool> learnRequest{false};
    std::atomic<bool> zeroRequest{false}; // v1.0.37 ZERO button (message thread)
    void zeroAll(); // v1.0.37 ZERO law, message thread, never blocks
    void cancelLearnForPreset(); // preset pick: cancel LEARN/worker/tap, zero/A/red wait
    void normalizeLatch(); // canonical stem latch params (message thread)
    void invalidateStems(bool rearm); // song/SR/restore: old stems never sound
    // v1.0.31 truthful stems state for the face:
    // 0 idle, 1 rendering, 2 ready at playhead, 3 failed (model load)
    std::atomic<int> stemStateUi{0};
    std::atomic<float> stemProgressUi{0};
    std::atomic<int> stemEtaUi{-1}; // v1.0.47 ~seconds left, -1 unknown
    std::atomic<bool> transportPlayingUi{true}; // v1.0.39 stems held on stop, never blank
    // v1.0.46 LEARN armed truth: transport really playing+advancing
    // (audio thread writes, timer reads). Stem starter waits for it.
    std::atomic<bool> transportLiveProc{false};
    std::atomic<int> pendingStarterGen{-1}; // LEARN pushed stopped: stems start on play
    std::atomic<bool> learnRearmed{true}; // v1.0.39 duplicate LEARN never restarts stems
    std::atomic<bool> stemSoloCleanUi{false}; // v1.0.32 solo is on rendered cache right now
    std::atomic<int> producerAdvice{0}; // v1.0.35 bottom-line Producer advice code
    // v1.0.41 smart ears face truth: 0/-1 = unsure, never fake
    std::atomic<bool> smartArmed{false};
    std::atomic<float> bpmUi{0}, bpmScoreUi{0}, bpmMarginUi{0}, altBpmUi{0};
    std::atomic<int> keyRootUi{-1}; std::atomic<bool> keyMinorUi{false};
    juce::String smartEarWords;
    bool hsBpmUnsure=false, hsMemberUnsure=false, hsKeyUnsure=false; // message-thread V2 words (family/unsure), same read as handshake
    std::atomic<float> keyScoreUi{0}, keyMarginUi{0};
    std::array<std::atomic<float>, 160> waveIn{}, waveOut{};
    std::atomic<int> wavePos{0};
    int presetIndex = 0;
    // v1.0.9 machine lock (cousin-only): locked = dry pass, no LEARN.
    // DGUTTA_OWNER_UNLOCKED build (Gutta's own copy only, 2026-12-14):
    // no lock, no code, works on insert. Locked builds never define it.
#ifdef DGUTTA_OWNER_UNLOCKED
    std::atomic<bool> unlocked{true};
#else
    std::atomic<bool> unlocked{false};
#endif
    juce::String machineCodeText;
    bool tryUnlock(const juce::String& code); // message thread; persists per-machine
    void loadLicense();
    static const char* presetNames(int i);
    static constexpr int numPresets = 4;
private:
    void handleAsyncUpdate() override; // LEARN result -> params, message thread only
    void publishRescueHand(); // rescue{} canonical publish, message thread
    void retractOwnHand();
    void timerCallback() override; // v1.0.37 posts only; starter thread does the heavy start
    juce::String modelPath() const; // starter thread only (filesystem + copy)
    // v1.0.37 pinwheel fix: ONE background starter owns model
    // resolve/copy, worker stop/join and ~334MB cache allocation.
    // Message thread only posts a request and returns instantly.
    std::thread starterThread;
    std::mutex starterMutex; std::condition_variable starterCv;
    bool starterStop = false; bool starterHasJob = false;
    bool starterStopOnly = false; int64_t starterPos = 0;
    double starterSr = 44100.0; int starterGen = 0;
    void starterLoop(); void postStarter(bool stopOnly, int gen);
    std::atomic<int> learnGen{0};       // bumped by LEARN + ZERO
    std::atomic<int> activeLearnGen{0}; // gen of the running LEARN
    std::atomic<int> pendingGen{0};     // gen of finished LEARN awaiting params
    std::atomic<bool> zeroApply{false}; // audio thread resets engines
    std::atomic<bool> stemUiSuppressed{false}; // ZERO: face stems idle
    std::atomic<float> pendingClean{0}, pendingDebox{0}, pendingClear{0}, pendingLevel{0};
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    double waveAccumIn = 0, waveAccumOut = 0; long waveSamples = 0; int waveCount = 0;
    float wavePeakIn = 0, wavePeakOut = 0; double preparedSr = 0;
    juce::AudioBuffer<float> scratch, wordsBuf, beatBuf, dryBuf, rawBuf, altBuf;
    juce::AudioBuffer<float> wetBuf, inBuf; // v1.0.33 A/B crossfade pair
    juce::AudioBuffer<float> gainBuf; // per-sample latch gains C/V/B + raw/effective readable flags (ch3/ch4)
    std::atomic<bool> smartResetRequest{false}; // audio thread owns detector reset
    std::atomic<bool> smartFeedStarted{false};
    gutta::TempoKey lastTk;
    void clearSmart(); void postSmartAnalyze(int tag); bool pollSmart();
    void applySmartTk(gutta::TempoKey tk, bool isFinal);
    // Canonical 25 signal-sec read (SMART P0): same measurement
    // Precise/Pressure compute solo; published in rescue{} only.
    gutta_canon::Measure canon;
    gutta_canon::Read canonSnap, lastCanon;
    float lastNums[4] {}; bool lastNumsValid = false;
    // Session same-song identity (see PluginProcessor.cpp).
    std::atomic<double> learnStartPosSec{-1.0};
    bool sessionValid = false;
    double sessionStartSec = -1.0, sessionEndSec = -1.0;
    float sessionTempoBpm = 0.0f;
    bool sessionFinishWaiting = false;
    double sessionFinishDeadlineMs = 0.0;
    std::atomic<bool> canonResetRequest{false};
    bool smartFinalReady = false;
    int64_t lastPlayPos=INT64_MIN; bool wasStopped=false;
    int seenSongChangedGen=-1;
    double lastSmartEstimateSec = -1; float pendingBpm = 0; int pendingBpmCount = 0;
    int pendingKeyRoot = -2; bool pendingKeyMinor = false; int pendingKeyCount = 0; // message thread
    // v1.0.50 addendum stem continuity: latched selection gains,
    // freeze on stop, 60ms walk on genuine arrival/departure,
    // quarantine on invalidate. See StemContinuity.h.
    stemcont::Controller stemCont;
    std::atomic<int> stemContGen{0}; // bumped by invalidate/ZERO (any thread)
    std::atomic<int> stemContBlockedGen{-1}; // cache gen quarantined at that call
    int stemContSeenGen = 0;         // audio thread only
    bool wasPlaying = false;         // audio thread: transport start edge
    int64_t lastBlockPos = INT64_MIN; // v1.0.32 frozen-playhead (stopped) detection
    int64_t lastBlockEnd = INT64_MIN; // v1.0.33 seek/restart detection
    rescue::Biquad soloHp[2]; // v1.0.35 vocal-solo de-mud HP75 biquad (one-pole subtraction phase-smeared lows = dreamy)
    // v1.0.33 insert-pop fix state. Fresh A/zero is latency-
    // transparent (0 reported, dry bit-identical after a 10ms
    // insert fade); 1023 is reported only once stems engage, and
    // A then plays the same 1023-delayed dry so A/B stays aligned.
    float wetMix = 0.0f; bool wetMixInit = false; // A(0)<->B(1) equal-power
    float fadeIn = 0.0f; // insert/restore/restart fade 0->1
    std::atomic<bool> fadeRequest{true};
    // (solo/sub gains live in stemCont.g — latched, never snapped)
    float dryRing[2][2048] = {}; int dryRingPos = 0; // always primed
    int reportedLatency = -1; std::atomic<bool> stemLatencyOn{false};
    int preparedBlock = 0;
    void resetTransientState(bool hardStemReset = true);
    void updateReportedLatency(bool stemsEngaged);
    void processChunk(juce::AudioBuffer<float>&, int64_t posOffset);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BadTakeRescueProcessor)
};
