#pragma once
#include "PluginProcessor.h"

// GUTTA MIXTAPE live face (2026-12-20): Gutta's artwork byte-identical,
// overlay ONLY live truth on the pictured spots: knob pointers + tick-ring
// arc lights on the pictured knobs, live numbers inside the pictured
// readout strip digit boxes, level segment on the pictured SAT curve.
// No repaint, no new controls. DSP/numbers untouched.
class GuttaHeatClipEditor : public juce::AudioProcessorEditor,
                            private juce::Timer
{
public:
    explicit GuttaHeatClipEditor (GuttaHeatClipProcessor&);
    ~GuttaHeatClipEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&,
                         const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;

    static constexpr int faceW = 1376, faceH = 731;
    static constexpr int defaultW = 760, defaultH = 404;
    static constexpr int minW = 680, minH = 361;
    static constexpr int maxW = faceW, maxH = faceH;

    // Bench hooks (read-only state, no behaviour change).
    int knobAtForTest (juce::Point<int>) const;
    int repaintCountForTest() const { return repaintReqCount; }
    int pressedKnobForTest() const { return pressedKnob; }

private:
    void timerCallback() override;
    void requestRepaint();
    juce::String displaySignature();
    juce::Point<float> design (juce::Point<float>) const;
    void paintLive (juce::Graphics&);

    GuttaHeatClipProcessor& proc;
    juce::Image face, scaledFace;
    int dragKnob = -1, pressedKnob = -1;
    float dragStartX = 0, dragStartY = 0, dragStartNorm = 0;
    int repaintReqCount = 0, timerTicks = 0;
    juce::String lastSignature;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipEditor)
};
