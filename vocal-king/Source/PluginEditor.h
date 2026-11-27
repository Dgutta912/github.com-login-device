#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

//==============================================================================
class VocalReadyEditor : public juce::AudioProcessorEditor,
                         private juce::Timer
{
public:
    explicit VocalReadyEditor (VocalReadyProcessor& processor);
    ~VocalReadyEditor() override = default;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    static juce::String midiToName (float midi);

    VocalReadyProcessor& proc;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    Knob cleanupKnob, tuneKnob, retuneKnob, toneKnob, dynKnob, spaceKnob, outputKnob;

    juce::ComboBox keyBox, scaleBox;
    juce::Label keyLabel, scaleLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyAttachment, scaleAttachment;

    juce::ToggleButton autoButton { "AUTO MIX" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoAttachment;

    juce::Label readout;

    void setupKnob (Knob& knob, const juce::String& paramId, const juce::String& text);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalReadyEditor)
};
