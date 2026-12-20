#pragma once
#include "PluginProcessor.h"
// Gutta canonical artwork face (2026-12-19): paint() draws ONLY his
// exact JPG full-bounds. No redraw/overlay/text. Invisible hit areas
// over pictured knobs / LEARN / A / B / preset. DSP untouched.
class BadTakeRescueEditor : public juce::AudioProcessorEditor {
public:
    explicit BadTakeRescueEditor(BadTakeRescueProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override {}
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { dragKnob = -1; }
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&,
                        const juce::MouseWheelDetails&) override;
private:
    juce::Rectangle<float> scaled(float x, float y, float w, float h) const
        { return { x * getWidth(), y * getHeight(), w * getWidth(), h * getHeight() }; }
    juce::Rectangle<float> knobBounds(int i) const;
    juce::Rectangle<float> learnBounds() const { return scaled(0.452f, 0.454f, 0.096f, 0.157f); }
    // Geometry measured off the pictured art (1280x793): preset box
    // x169-476/1000, A 511-578, B 583-650, y147-218/1000. The old
    // hits sat left of the art (A/B landed on the preset box).
    juce::Rectangle<float> presetBounds() const { return scaled(0.169f, 0.147f, 0.307f, 0.071f); }
    juce::Rectangle<float> abBounds(bool b) const
        { return b ? scaled(0.583f, 0.147f, 0.067f, 0.071f)
                   : scaled(0.511f, 0.147f, 0.067f, 0.071f); }
    // Pictured BEFORE/AFTER waveform displays double as A/B picks.
    juce::Rectangle<float> waveBounds(bool after) const
        { return after ? scaled(0.506f, 0.699f, 0.413f, 0.174f)
                       : scaled(0.081f, 0.700f, 0.412f, 0.173f); }
    void applyPresetPick(int idx);
    void setParam(const char* pid, float v);
    float getParam(const char* pid) const
        { return proc.apvts.getRawParameterValue(pid)->load(); }
    BadTakeRescueProcessor& proc;
    juce::Image face;
    int dragKnob = -1; float dragStartY = 0, dragStartVal = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BadTakeRescueEditor)
};
