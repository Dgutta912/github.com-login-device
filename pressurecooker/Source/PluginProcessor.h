#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>

// GUTTA DA PRESSURE COOKER v1.0.1 - compression teacher, Class Is In Session.
// Dynamic LEARN sets all 8 knobs + teaches every compression rule with
// truthful numbers. Gain-match A/B (same loudness, louder ain't better),
// double-click a knob to take control, holds after LEARN, ceiling -1.
// Optional sidechain ear; click the pressure gauge to hear only the squeeze.
class GuttaPressureCookerProcessor : public juce::AudioProcessor
{
public:
    GuttaPressureCookerProcessor();
    ~GuttaPressureCookerProcessor() override = default;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA DA PRESSURE COOKER"; }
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
    enum Knob { Input=0, Threshold, Ratio, Attack, Release, Knee, Makeup, Mix, Taste, NumKnobs };
    static const char* knobId (int k);
    static const char* knobName (int k);
    void applyPreset (int index);
    static const char* presetName (int i);
    static constexpr int numPresets = 5; // AUTO VOCAL BEAT BASS MIX BUS

    enum class LearnState { Idle, Learning, Learned, NoSignal };
    std::atomic<int> learnState { (int) LearnState::Idle };
    std::atomic<float> learnProgress { 0.0f };
    std::atomic<float> inLevelDb { -60.0f }, outLevelDb { -60.0f };
    std::atomic<float> grDb { 0.0f };              // gain reduction, <= 0
    std::atomic<int> detectedSource { 1 };          // 1 VOCAL 2 BEAT 3 BASS 4 MIX BUS
    std::atomic<float> stageDb { 0.0f };            // GAIN STAGE first: peak to about -12
    std::atomic<float> learnPeakDb { -60.0f };
    juce::String teacherLine();
    void startLearn();
    void finishLearnNowForTest() { finishLearn(); }

private:
    void finishLearn();
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    double sr = 44100.0;
    float grSmoothDb = 0.0f;                        // smoothed gain reduction (positive amount)
    float inEnv = 0, outEnv = 0, grEnv = 0;
    float rmsIn = 0, rmsOut = 0, matchCompDb = 0;   // gain-match servo
    float lowState = 0;
    float autoPeakHoldDb = -60.0f, stageSmoothDb = 0.0f;
    int learnPresetAtStart = 0;
    bool learnWasOn = false;
    // LEARN TRUTH: song+preset signature, repeat = exact same numbers.
    struct LearnSig { bool valid=false; float peakDb=-60, stage=0, crest=0, lowRatio=0, transPerSec=0;
                      int src=1; float set[8] {}; juce::String teacher; };
    LearnSig sigs[5];
    double learnSignal = 0, learnTotal = 0, learnSumSq = 0, learnLowSq = 0;
    float learnPeak = 0, prevEnv = 0;
    long learnTransients = 0, learnZeroCross = 0; bool learnArmed = true;
    float prevSample = 0;
    juce::CriticalSection teacherLock;
    juce::String teacher { "GAIN STAGE first: peak sits about -12 before any squeeze. Hit LEARN, I set the pressure and teach every move." };
    std::atomic<float>* learnParam = nullptr;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPressureCookerProcessor)
};
