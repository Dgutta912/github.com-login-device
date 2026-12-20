#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
// GUTTA SLICER v1.0.13 - ACTUAL DESIGN ONLY (Gutta law 2026-12-19).
// The approved picture itself is the face (poster base, embedded in
// ApprovedFace.h). No code-drawn face. Live controls sit over the
// design's own boxes/buttons; dynamic overlays only where live truth
// must show (BPM/key, counts, LEARN/A/B state, locks, suggestion,
// selected/mode/out, version). Clean paint: fillAll first, poster,
// then overlays. Change-only repaint, hidden = no timer, no paint.
class GuttaSlicerAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor&);
    ~GuttaSlicerAudioProcessorEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void setEditorShowingForTest (bool showing);
    void releaseEditorShowingForTest() { showingForTest = false; }
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    void resetWindowCountersForTest() { timerTicks = repaintReqCount = 0; }
private:
    void timerCallback() override;
    void handleShowingChanged (bool showing);
    void requestRepaint() { if (! wasShowing) return; ++repaintReqCount; repaint(); }
    bool wasShowing = false, showingForTest = false;
    long long timerTicks = 0, repaintReqCount = 0;
    void refreshState();
    void showPresetDrawer (bool shouldShow);
    int regionAt (juce::Point<int>) const;
    juce::Rectangle<float> regionRect (int region) const;
    GuttaSlicerAudioProcessor& processor;
    juce::Image poster;
    std::unique_ptr<juce::Component> presetOverlay;
    juce::String lastSignature;
    int hoverRegion = -1, pressedRegion = -1, dragCell = -1; bool stagedManual = false;
    juce::int64 popStartMs = 0; int popCell = -1; // preset tag pops into the word box
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerAudioProcessorEditor)
};
