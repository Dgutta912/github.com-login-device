#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "RescueDSP.h"
#include "License.h"
#include "ScNetCache.h"
#include <atomic>
#include <array>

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
    scnetcache::StemCache stemCache; // v1.0.28 offline AI stems
    std::atomic<int64_t> hostPos{0};
    // editor-facing truthful state
    std::atomic<float> inLevel{0}, outLevel{0};
    std::atomic<int> learnState{0};
    std::atomic<float> learnProgress{0};
    std::atomic<bool> learnRequest{false};
    // v1.0.31 truthful stems state for the face:
    // 0 idle, 1 rendering, 2 ready at playhead, 3 failed (model load)
    std::atomic<int> stemStateUi{0};
    std::atomic<float> stemProgressUi{0};
    std::atomic<bool> stemSoloCleanUi{false}; // v1.0.32 solo is on rendered cache right now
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
    void timerCallback() override; // v1.0.28 LEARN start (alloc/thread) message thread
    juce::String modelPath() const;
    std::atomic<float> pendingClean{0}, pendingDebox{0}, pendingClear{0}, pendingLevel{0};
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    double waveAccumIn = 0, waveAccumOut = 0; long waveSamples = 0; int waveCount = 0;
    float wavePeakIn = 0, wavePeakOut = 0; double preparedSr = 0;
    juce::AudioBuffer<float> scratch, wordsBuf, beatBuf, dryBuf, rawBuf, altBuf; float cacheMix = 0.0f; float prevCache[6] = {}; // equal-power cache crossfade + held sample
    int64_t lastBlockPos = INT64_MIN; // v1.0.32 frozen-playhead (stopped) detection
    float soloHpState[2] = {0,0}; // v1.0.32 vocal-solo de-mud HP75 state
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BadTakeRescueProcessor)
};
