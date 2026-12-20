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
// Live overlay (2026-12-20 fix): knob numbers, preset-box text,
// AUTO/OPEN words, producer line, LEARN state, BPM/key, A/B dim and
// pressed light all print live on their pictured spots - nothing
// pictured stays frozen. No wasShowing gate: timer + paint start
// in the constructor so captions/lights live in the AU editor the
// moment it exists. Scaled face cached in resized() (2017 Air:
// paint is a blit, never a full-JPG rescale); 15 Hz poll repaints
// only when a displayed value changed.
class GuttaSlicerAudioProcessorEditor final
    : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor&);
    ~GuttaSlicerAudioProcessorEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&,
                         const juce::MouseWheelDetails&) override;
    void mouseExit (const juce::MouseEvent&) override {}
    // Bench hooks. Showing state NEVER gates paint/timer any more;
    // these only record the call so old harness checks still link.
    void setEditorShowingForTest (bool showing);
    void releaseEditorShowingForTest() {}
    int pressedForTest() const { return pressedRegion; }
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    void resetWindowCountersForTest() { repaintReqCount = 0; }
    int regionAtForTest (juce::Point<int> pos) const { return regionAt (pos); }
    int captionBoxAtForTest (juce::Point<int> pos) const { return captionBoxAt (pos); }
private:
    void timerCallback() override;
    juce::String displaySignature();
    void requestRepaint();
    int regionAt (juce::Point<int>) const;
    juce::Rectangle<float> regionRect (int) const;
    juce::Rectangle<float> captionBoxRect (int slot) const; // slot 0..15
    int captionBoxAt (juce::Point<int>) const; // caption index or -1
    void applyKnobDrag (int region, float deltaPx);
    void resetKnob (int region);
    void paintCaptionLane (juce::Graphics&);
    void paintLights (juce::Graphics&);
    void paintLiveText (juce::Graphics&);
    GuttaSlicerAudioProcessor& processor;
    juce::Image face, scaledFace;
    juce::String lastSignature;
    long long repaintReqCount = 0, timerTicks = 0;
    int pressedRegion = -1;
    bool marking = false;
    double markStartSec = 0.0;
    int dragKnob = -1;
    float dragStartY = 0.0f;
    double dragStartValue = 0.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerAudioProcessorEditor)
};
