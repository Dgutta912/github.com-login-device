#pragma once
#include <JuceHeader.h>
#include "SmartEarTempoKey.h"
#include <atomic>
class BpmKeyProcessor : public juce::AudioProcessor {
public:
    BpmKeyProcessor();
    void prepareToPlay(double sr, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA BPM KEY FINDER"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    // LEARN only: arm capture, audio passes through untouched.
    void startLearn() { ear.resetForLearn(); learning.store(true); }
    void stopLearn() { learning.store(false); }
    bool isLearning() const { return learning.load(); }
    double captureSec() const { return ear.captureSec(); }
    gutta::TempoKey analyze() { return ear.analyze(); }
private:
    gutta::SmartEarTempoKey ear;
    std::atomic<bool> learning { false };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BpmKeyProcessor)
};
