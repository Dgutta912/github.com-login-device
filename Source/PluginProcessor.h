#pragma once
#include <JuceHeader.h>
#include "Teach.h"

class OnlyFinalBossProcessor : public juce::AudioProcessor {
public:
    OnlyFinalBossProcessor();
    void prepareToPlay(double,int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA THE ONLY FINAL BOSS"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int,const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*,int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override {
        return apvts.getParameter("bypass"); }

    juce::AudioProcessorValueTreeState apvts;
    gutta::Params currentParams() const;
    void applyParams(const gutta::Params& p, bool preserveInTrim);
    std::atomic<float> inPeak{0}, outPeak{0}, grDb{0};
    // LEARN
    std::atomic<bool> learnArmed{false};
    gutta::LearnAnalyzer analyzer;
    std::vector<float> scratchIn, scratchOut; // preallocated, no audio-thread alloc
    double sampleRate=48000;
private:
    gutta::Engine engine;
    juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OnlyFinalBossProcessor)
};
