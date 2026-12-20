#pragma once
#include "PluginProcessor.h"

// GUTTA MIXTAPE exact picture (2026-12-20): Gutta's artwork
// byte-identical, HIS PIXELS ONLY. No drawn lines/boxes/knobs over
// his art: his pictured red pointers extracted + rotated, baked
// pointers/readouts erased with his own neighbouring pixels, his
// red ticks/notes/SAT pixels brightened inside their pictured
// areas, live numbers only inside his readout strip. Factory
// ready-go DRIVE 0.0 / WARMTH -4.0 / OUT 0.0. DSP untouched.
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
    juce::Image face, cleanFace, redFace, satImg;
    juce::Image pointerImg[3], tickImg[3];
    int dragKnob = -1, pressedKnob = -1;
    float dragStartX = 0, dragStartY = 0, dragStartNorm = 0;
    int repaintReqCount = 0, timerTicks = 0;
    juce::String lastSignature;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipEditor)
};
