#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// Poster-face editor: Gutta's approved picture IS the faceplate, pasted in
// exactly as designed. No redrawn/procedural face. Only invisible live hit
// areas over the picture's own PRO knob / LEARN / ZERO / A-B, plus the
// necessary live overlays seated on the picture's own controls: short
// tick, Polisher letters, readout value, meters, LEARN state dot, and
// A/B active side. v1.0.7 SMART P0, same face. CPU law: faceplate pre-scaled once in
// resized(), dirty-rect repaint only (idle = zero repaints), ~15Hz
// meter poll, opaque. Same face, same pixels, same DSP.
class ProMicEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit ProMicEditor(ProMicProcessor&);
    ~ProMicEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void setEditorShowingForTest(bool showing);
    void releaseEditorShowingForTest() { showingForTest = false; } // bench: hand back to real hooks
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    void resetWindowCountersForTest() { timerTicks = repaintReqCount = 0; }
private:
    void timerCallback() override;
    void handleShowingChanged(bool showing);
    juce::Rectangle<float> rel(float x, float y, float w, float h) const;
    void drawMeter(juce::Graphics&, juce::Rectangle<float>, float levelDb) const;
    juce::Rectangle<float> meterRect(bool output) const;
    juce::Rectangle<float> readoutRect() const;
    juce::Rectangle<float> lettersRect() const;
    juce::Rectangle<float> tickRect() const;
    juce::Rectangle<float> dotRect() const;
    juce::Rectangle<float> abRect() const;
    void repaintRect(juce::Rectangle<float>);
    void repaintLive();
    int litSegments(float levelDb) const;

    ProMicProcessor& proc;
    juce::Image faceplate;   // approved picture, cropped to the panel
    juce::Image scaledFace;  // faceplate pre-scaled to window size (resized)
    juce::Image polisherGlow; // neon mask: filled letters glow
    juce::Image polisherDim;  // neon mask: unfilled letters dim
    juce::Image polisherGlowLetters[8], polisherDimLetters[8];
    juce::Slider knob;       // invisible, seated over the picture's knob
    juce::TextButton learnBtn, zeroBtn, aBtn, bBtn; // invisible hit areas
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> knobAtt;
    float inDispDb = -60.0f, outDispDb = -60.0f;
    // Last-painted live state: timer repaints a rect only when its
    // pixels would actually change.
    float lastPro = -999.0f, lastProg = -1.0f, lastReadout = -999.0f;
    int lastLearn = -1, lastInSegs = -1, lastOutSegs = -1, lastHover = -1;
    bool lastB = false, abKnown = false;
    bool wasShowing = false;
    long long timerTicks = 0, repaintReqCount = 0;
    bool showingForTest = false; // bench only; host never sets it
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProMicEditor)
};
