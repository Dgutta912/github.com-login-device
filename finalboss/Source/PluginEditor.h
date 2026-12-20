#pragma once
#include "PluginProcessor.h"
// Gutta's exact artwork only. No Muse paint, no overlays, DSP untouched.
class FinalBossEditor : public juce::AudioProcessorEditor
{
public:
    explicit FinalBossEditor (FinalBossProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override {}
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override
    { if (dragKnob >= 0 && dragKnob < 5) proc.knobReleased (dragKnob);
      proc.dragFaceKnob.store (-1); dragKnob = -1; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
private:
    FinalBossProcessor& proc;
    juce::Image face;
    int dragKnob = -1; float dragStartY = 0, dragStartNorm = 0;
    juce::Point<float> design (juce::Point<float> p) const
        { return { p.x * 1344.0f / (float) juce::jmax (1, getWidth()),
                   p.y * 756.0f / (float) juce::jmax (1, getHeight()) }; }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FinalBossEditor)
};
