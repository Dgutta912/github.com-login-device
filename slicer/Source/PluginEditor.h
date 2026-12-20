#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
// GUTTA SLICER - Gutta's WORDS exact art IS the face (2026-12-20).
// Assets/GuttaSlicerFace.jpg (1586x992, sha256
// 8275335f0a1217a51969fcce9d9766641395f1456b11e8073e779a87af7b5e64)
// embedded byte-for-byte. Hands off his design, NO repaint except
// what he ordered: live caption words print inside the pictured
// word-box lane, and the pictured lights connect/light how they
// look (LEARN dot, A/B, IN/OUT meter lights, knob pointer lights,
// active-button glow). Everything else is his picture untouched.
// Every pictured control is a real invisible hit: preset box cycles
// AUTO/presets, A/B, LEARN, caption word boxes pick (double-click
// unlock), RATE/REPEATS/MIX/LENGTH/DECAY/OUTPUT knobs drag
// (double-tap resets pictured value, wheel turns), FREEZE /
// DOUBLE CHOP / CHOP / REVERSE / SOLO CHOP / AUTO / OPEN buttons.
// Baked values (1/8, 4, 65%, 250ms, 85%, +0.0, AUTO-VOCAL, producer
// line) do not repaint - exact-art tradeoff, flagged in REPORT.md.
class GuttaSlicerAudioProcessorEditor final
    : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor&);
    ~GuttaSlicerAudioProcessorEditor() override;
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
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    void resetWindowCountersForTest() { repaintReqCount = 0; }
    int regionAtForTest (juce::Point<int> pos) const { return regionAt (pos); }
    int captionBoxAtForTest (juce::Point<int> pos) const { return captionBoxAt (pos); }
private:
    void timerCallback() override;
    void handleShowingChanged (bool showing);
    int regionAt (juce::Point<int>) const;
    juce::Rectangle<float> regionRect (int) const;
    juce::Rectangle<float> captionBoxRect (int slot) const; // slot 0..15
    int captionBoxAt (juce::Point<int>) const; // caption index or -1
    void applyKnobDrag (int region, float deltaPx);
    void resetKnob (int region);
    void paintCaptionLane (juce::Graphics&);
    void paintLights (juce::Graphics&);
    GuttaSlicerAudioProcessor& processor;
    juce::Image face;
    bool wasShowing = false, showingForTest = false;
    long long repaintReqCount = 0, timerTicks = 0;
    int pressedRegion = -1;
    bool marking = false;
    double markStartSec = 0.0;
    int dragKnob = -1;
    float dragStartY = 0.0f;
    double dragStartValue = 0.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerAudioProcessorEditor)
};
