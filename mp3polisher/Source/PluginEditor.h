#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// Canonical face = Gutta's own supplied artwork (second reference,
// glass black/gold), embedded byte-for-byte as BinaryData and drawn
// untouched: no redraw, repaint, added controls or overlays.
// Invisible hit areas sit exactly over the artwork's knob / LEARN /
// ZERO / A / B so the pictured controls are the working controls.
class Mp3PolisherEditor : public juce::AudioProcessorEditor {
public:
    explicit Mp3PolisherEditor(Mp3PolisherProcessor&);
    ~Mp3PolisherEditor() override = default;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    Mp3PolisherProcessor& proc;
    juce::Image face;
    juce::Slider knob;
    juce::TextButton learnBtn, zeroBtn, aBtn, bBtn;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> knobAtt;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Mp3PolisherEditor)
};
