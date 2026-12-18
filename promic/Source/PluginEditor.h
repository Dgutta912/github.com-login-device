#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class ProMicEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit ProMicEditor(ProMicProcessor&);
    ~ProMicEditor() override = default;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override { repaint(); }
    ProMicProcessor& proc;
    juce::Slider knob;
    juce::TextButton learnBtn{"LEARN"}, zeroBtn{"ZERO"}, abBtn{"B"};
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> knobAtt;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProMicEditor)
};
