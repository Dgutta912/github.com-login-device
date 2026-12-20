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
private:
    juce::Rectangle<float> scaled(float x, float y, float w, float h) const
        { return { x * getWidth(), y * getHeight(), w * getWidth(), h * getHeight() }; }
    juce::Rectangle<float> knobBounds(int i) const;
    juce::Rectangle<float> learnBounds() const { return scaled(0.453f, 0.453f, 0.094f, 0.151f); }
    juce::Rectangle<float> presetBounds() const { return scaled(0.125f, 0.132f, 0.238f, 0.057f); }
    juce::Rectangle<float> abBounds(bool b) const
        { return b ? scaled(0.478f, 0.132f, 0.044f, 0.057f)
                   : scaled(0.428f, 0.132f, 0.044f, 0.057f); }
    void setParam(const char* pid, float v);
    float getParam(const char* pid) const
        { return proc.apvts.getRawParameterValue(pid)->load(); }
    BadTakeRescueProcessor& proc;
    juce::Image face;
    int dragKnob = -1; float dragStartY = 0, dragStartVal = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BadTakeRescueEditor)
};
