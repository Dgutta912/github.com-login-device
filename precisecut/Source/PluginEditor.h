#pragma once
#include "PluginProcessor.h"
// GUTTA PRECISE CUT - Gutta's exact art IS the face (2026-12-19,
// live-overlay fix 2026-12-20). Assets/FaceArt.jpg (1280x800,
// sha256 94cfbe2bd8f0a216b7425d68859a5a22ca6d8c7c773974d1f72555a18fe587ff)
// embedded byte-for-byte and drawn first; overlays ONLY on pictured
// spots: knob pointers/numbers, EQ curve + red-dot lights, LEVELS
// meters/LED, preset/A/B/ZERO/LEARN, SC pills/solos, band solos,
// Breathe/Output thumbs+numbers, COVERED/OPEN, version, pressed
// highlights. Timer repaints only on displayed change. The old
// showing paint gate is REMOVED (it could blank the face).
// DSP/numbers untouched.
class GuttaPreciseCutEditor : public juce::AudioProcessorEditor,
                              private juce::Timer
{
public:
    explicit GuttaPreciseCutEditor (GuttaPreciseCutProcessor&);
    ~GuttaPreciseCutEditor() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void resized() override { repaint(); }
    void visibilityChanged() override { repaint(); }
    void parentHierarchyChanged() override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    // Bench/test hooks: showing flag no longer gates paint/timer.
    void setEditorShowingForTest (bool) { repaint(); }
    void releaseEditorShowingForTest() {}
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long paintCountForTest() const { return paintCount; }
    long long paintClipAreaForTest() const { return paintClipArea; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    long long repaintReqAreaForTest() const { return repaintReqArea; }
    void resetRepaintCountersForTest() { paintCount = paintClipArea = repaintReqCount = repaintReqArea = 0; }
    void resetWindowCountersForTest() { resetRepaintCountersForTest(); }
    float producerScrollOffset() const { return 0.0f; }
    bool producerManualHold() const { return false; }
    static constexpr float producerFontHeight() { return 15.5f; }
    void scrollProducerBy (float) {}
    float quizRevealAlpha() const { return 0.0f; }
    juce::String quizExplanationText() const { return {}; }
    int whyLessonIndex() const { return 0; }
    int pressedForTest() const { return pressedRegion; }
private:
    void timerCallback() override;
    juce::String displaySignature() const;
    int regionAt (juce::Point<int>) const;
    juce::Rectangle<float> regionRect (int) const;
    juce::Rectangle<float> dr (float x, float y, float w, float h) const
        { return { x * getWidth() / 1280.0f, y * getHeight() / 800.0f,
                   w * getWidth() / 1280.0f, h * getHeight() / 800.0f }; }
    void setParam (const char* id, float v);
    float getParam (const char* id) const;
    GuttaPreciseCutProcessor& proc;
    juce::Image face;
    long long paintCount = 0, paintClipArea = 0, repaintReqCount = 0, repaintReqArea = 0;
    long long timerTicks = 0;
    juce::String lastSig;
    int pressedRegion = -1, dragRegion = -1;
    float dragStartY = 0.0f, dragStartVal = 0.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPreciseCutEditor)
};
