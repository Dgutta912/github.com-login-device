#pragma once
#include "PluginProcessor.h"
class FinalBossEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit FinalBossEditor (FinalBossProcessor&);
    ~FinalBossEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    FinalBossProcessor& proc;
    juce::Slider sliders[6]; juce::Label labels[6], title, status;
    juce::TextButton learnBtn{"LEARN"}, abBtn{"A/B ORIGINAL"};
    juce::ComboBox presetBox, monitorBox, deliveryBox, stemBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att[6];
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FinalBossEditor)
};
