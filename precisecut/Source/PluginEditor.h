#pragma once
#include "PluginProcessor.h"
// GUTTA PRECISE CUT - Gutta's exact art IS the face (2026-12-19).
// Assets/FaceArt.jpg (1280x800, sha256
// 94cfbe2bd8f0a216b7425d68859a5a22ca6d8c7c773974d1f72555a18fe587ff)
// embedded byte-for-byte, ONE drawImage, no overlays/old paint.
// Invisible hits only over pictured preset/A/B/ZERO/LEARN, SC solos,
// 7 knobs + solos, Breathe/Output sliders, OPEN. DSP untouched.
class GuttaPreciseCutEditor : public juce::AudioProcessorEditor
{
public:
    explicit GuttaPreciseCutEditor (GuttaPreciseCutProcessor&);
    ~GuttaPreciseCutEditor() override = default;
    void paint (juce::Graphics&) override;
    void resized() override {}
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void setEditorShowingForTest (bool showing);
    void releaseEditorShowingForTest() { showingForTest = false; }
    bool timerRunningForTest() const { return false; }
    long long timerTicksForTest() const { return 0; }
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
private:
    void handleShowingChanged (bool showing);
    int regionAt (juce::Point<int>) const;
    juce::Rectangle<float> regionRect (int) const;
    void setParam (const char* id, float v);
    float getParam (const char* id) const;
    GuttaPreciseCutProcessor& proc;
    juce::Image face;
    bool wasShowing = false, showingForTest = false;
    long long paintCount = 0, paintClipArea = 0, repaintReqCount = 0, repaintReqArea = 0;
    int pressedRegion = -1, dragRegion = -1;
    float dragStartY = 0.0f, dragStartVal = 0.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPreciseCutEditor)
};
