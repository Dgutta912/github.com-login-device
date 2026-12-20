#pragma once
#include "PluginProcessor.h"
// Gutta's exact artwork only. No Muse paint, no overlays.
class GuttaKitchenTimerEditor : public juce::AudioProcessorEditor
{
public:
    explicit GuttaKitchenTimerEditor (GuttaKitchenTimerProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override {}
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragKnob = -1; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
private:
    GuttaKitchenTimerProcessor& proc;
    juce::Image face;
    int dragKnob = -1;
    bool dragVertical = false;
    float dragStartX = 0, dragStartY = 0, dragStartNorm = 0;
    juce::Point<float> design (juce::Point<float> p) const
        { return { p.x * 1280.0f / (float) juce::jmax (1, getWidth()),
                   p.y * 800.0f / (float) juce::jmax (1, getHeight()) }; }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaKitchenTimerEditor)
};
