#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
// GUTTA SLICER - Gutta's silver exact art IS the face (2026-12-19).
// Assets/GuttaSlicerFace.jpg (1279x800, sha256
// e28d1859ab82cd5723de0d3bbbb5619d9f4d55108be0dcba5b89416368f8ee7e)
// embedded byte-for-byte, ONE drawImage, no overlays/old paint.
// Invisible hits: A/B, LEARN, waveform drag-mark (double-click
// unlock), DOUBLE CHOP/CHOP/REVERSE buttons. Pictured preset box,
// 6 knobs, FREEZE/SOLO CHOP/AUTO/OPEN have no processor setters -
// decorative, flagged, not faked. Caption DSP untouched underneath.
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
    void mouseExit (const juce::MouseEvent&) override {}
    void setEditorShowingForTest (bool showing);
    void releaseEditorShowingForTest() { showingForTest = false; }
    bool timerRunningForTest() const { return false; }
    long long timerTicksForTest() const { return 0; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    void resetWindowCountersForTest() { repaintReqCount = 0; }
private:
    void handleShowingChanged (bool showing);
    int regionAt (juce::Point<int>) const;
    juce::Rectangle<float> regionRect (int) const;
    GuttaSlicerAudioProcessor& processor;
    juce::Image face;
    bool wasShowing = false, showingForTest = false;
    long long repaintReqCount = 0;
    int pressedRegion = -1;
    bool marking = false;
    double markStartSec = 0.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerAudioProcessorEditor)
};
