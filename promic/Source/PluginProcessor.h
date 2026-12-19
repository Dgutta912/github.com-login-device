#pragma once
#include <JuceHeader.h>
#include "ProMicDSP.h"
#include <atomic>

class ProMicProcessor : public juce::AudioProcessor {
public:
    ProMicProcessor();
    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA PRO MIC"; }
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
    // LEARN state shared with editor (atomics only, no locks on audio thread)
    std::atomic<int> learnState{0}; // 0 idle/red, 1 armed-waiting, 2 learning, 3 learned/green
    std::atomic<float> learnProgress{0.0f};
    // Meter taps for the picture's input/output meters (display only,
    // audio path unchanged).
    std::atomic<float> inputPeakDb{-60.0f}, outputPeakDb{-60.0f};
    void armLearn();
    void zeroAll();
    promic::Correction correction() const { return corr; }
private:
    promic::Processor dsp;
    promic::Analyzer analyzer;
    promic::Correction corr = promic::defaultCorrection();
    double sampleRate = 48000;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProMicProcessor)
};
