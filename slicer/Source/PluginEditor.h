#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
// GUTTA SLICER - Gutta's silver exact art IS the face (2026-12-19).
// Assets/GuttaSlicerFace.jpg (1279x800, sha256
// e28d1859ab82cd5723de0d3bbbb5619d9f4d55108be0dcba5b89416368f8ee7e)
// embedded byte-for-byte, ONE drawImage, no overlays/old paint.
// Every pictured control is a real invisible hit: preset box cycles
// AUTO/presets, A/B, LEARN, waveform drag-mark (double-click unlock),
// RATE/REPEATS/MIX/LENGTH/DECAY/OUTPUT knobs drag (double-tap resets
// to the pictured value, wheel turns), FREEZE / DOUBLE CHOP / CHOP /
// REVERSE / SOLO CHOP / AUTO / OPEN buttons. Baked art values do not
// repaint - that is the exact-art tradeoff, flagged in REPORT.md.
// Caption DSP runs underneath unchanged; this face has no caption
// boxes pictured, so real words cannot show without painting over.
class GuttaSlicerAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor&);
    ~GuttaSlicerAudioProcessorEditor() override = default;
    void paint (juce::Graphics&) override;
    void resized() override {}
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&,
                         const juce::MouseWheelDetails&) override;
    void mouseExit (const juce::MouseEvent&) override {}
    void setEditorShowingForTest (bool showing);
    void releaseEditorShowingForTest() { showingForTest = false; }
    bool timerRunningForTest() const { return false; }
    long long timerTicksForTest() const { return 0; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    void resetWindowCountersForTest() { repaintReqCount = 0; }
    int regionAtForTest (juce::Point<int> pos) const { return regionAt (pos); }
private:
    void handleShowingChanged (bool showing);
    int regionAt (juce::Point<int>) const;
    juce::Rectangle<float> regionRect (int) const;
    void applyKnobDrag (int region, float deltaPx);
    void resetKnob (int region);
    GuttaSlicerAudioProcessor& processor;
    juce::Image face;
    bool wasShowing = false, showingForTest = false;
    long long repaintReqCount = 0;
    int pressedRegion = -1;
    bool marking = false;
    double markStartSec = 0.0;
    int dragKnob = -1;
    float dragStartY = 0.0f;
    double dragStartValue = 0.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerAudioProcessorEditor)
};
