#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// Poster-face editor: Gutta's approved picture IS the faceplate, pasted in
// exactly as designed. No redrawn/procedural face. Only invisible live hit
// areas over the picture's own PRO knob / LEARN / ZERO / A-B, plus the
// necessary live overlays seated on the picture's own controls: rotating
// whole knob (cut from the picture, over a clean patch that erases the
// printed knob so nothing shows underneath), readout value, meters,
// LEARN state dot, and A/B active side.
class ProMicEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit ProMicEditor(ProMicProcessor&);
    ~ProMicEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    juce::Rectangle<float> rel(float x, float y, float w, float h) const;
    void drawMeter(juce::Graphics&, juce::Rectangle<float>, float levelDb) const;

    ProMicProcessor& proc;
    juce::Image faceplate;   // approved picture, cropped to the panel
    juce::Image knobWhole;   // whole knob cut from the same picture (alpha)
    juce::Image knobClean;   // patch erasing the printed knob underneath
    juce::Image polisherGlow; // neon mask: filled letters glow
    juce::Image polisherDim;  // neon mask: unfilled letters dim
    juce::Image polisherGlowLetters[8], polisherDimLetters[8];
    juce::Slider knob;       // invisible, seated over the picture's knob
    juce::TextButton learnBtn, zeroBtn, aBtn, bBtn; // invisible hit areas
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> knobAtt;
    float inDispDb = -60.0f, outDispDb = -60.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProMicEditor)
};
