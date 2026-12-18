#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "RescueDSP.h"
#include "License.h"
#include "ScNetCache.h"
#include <atomic>
#include <array>
#include <condition_variable>
#include <mutex>
#include <thread>

class BadTakeRescueProcessor : public juce::AudioProcessor,
                               private juce::AsyncUpdater, private juce::Timer {
public:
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
    scnetcache::StemCache stemCache; // v1.0.28 offline AI stems
    std::atomic<int64_t> hostPos{0};
    // editor-facing truthful state
    std::atomic<float> inLevel{0}, outLevel{0};
    std::atomic<int> learnState{0};
    std::atomic<float> learnProgress{0};
    std::atomic<bool> learnRequest{false};
    std::atomic<bool> zeroRequest{false}; // v1.0.37 ZERO button (message thread)
    void zeroAll(); // v1.0.37 ZERO law, message thread, never blocks
    // v1.0.31 truthful stems state for the face:
    // 0 idle, 1 rendering, 2 ready at playhead, 3 failed (model load)
    std::atomic<int> stemStateUi{0};
    std::atomic<float> stemProgressUi{0};
    std::atomic<bool> transportPlayingUi{true}; // v1.0.39 stems held on stop, never blank
    std::atomic<bool> learnRearmed{true}; // v1.0.39 duplicate LEARN never restarts stems
    std::atomic<bool> stemSoloCleanUi{false}; // v1.0.32 solo is on rendered cache right now
    std::atomic<int> producerAdvice{0}; // v1.0.35 bottom-line Producer advice code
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
    static rescue::Params presetParams(int i);
    static constexpr int numPresets = 4;
private:
    void handleAsyncUpdate() override; // LEARN result -> params, message thread only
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
    float cacheMix = 0.0f; float prevCache[6] = {}; // equal-power cache crossfade + held sample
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
    float soloGainC = 1.0f, soloGainV = 0.0f, soloGainB = 0.0f; // solo crossfade
    float superGain = 0.0f; int superStemCurrent = -1; // v1.0.37 six-stem solo fade
    float dryRing[2][2048] = {}; int dryRingPos = 0; // always primed
    int reportedLatency = -1; std::atomic<bool> stemLatencyOn{false};
    int preparedBlock = 0;
    void resetTransientState();
    void updateReportedLatency(bool stemsEngaged);
    void processChunk(juce::AudioBuffer<float>&, int64_t posOffset);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BadTakeRescueProcessor)
};
