#pragma once
#include "PluginProcessor.h"

class GuttaPreciseCutEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaPreciseCutEditor (GuttaPreciseCutProcessor&);
    ~GuttaPreciseCutEditor() override = default;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    GuttaPreciseCutProcessor& proc;
    juce::Slider knobs[GuttaPreciseCutProcessor::NumBands];
    juce::Slider breathe, output;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att[GuttaPreciseCutProcessor::NumBands];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attBreathe, attOutput;
    juce::ComboBox presetBox;
    juce::TextButton aBtn { "A" }, bBtn { "B" }, learnBtn { "LEARN" };
    juce::Rectangle<int> curveArea, teacherArea, titleArea;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPreciseCutEditor)
};
