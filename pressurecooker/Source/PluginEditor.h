#pragma once
#include "PluginProcessor.h"

// GUTTA DA PRESSURE COOKER - Gutta's exact face art (1280x800 JPG,
// embedded byte-for-byte as Source/FaceArt.jpg via BinaryData).
// paint() is a SINGLE drawImage of that art, no overlays, no drawn
// text/knobs/meters/curve. All controls are invisible hit areas laid
// over the baked art: preset, A/B, ZERO, LEARN, 9 knobs, SOLO under
// each knob, GAIN MATCH, pressure gauge (delta), OPEN.
// DSP / LEARN numbers untouched - editor + CMake only.
class GuttaPressureCookerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaPressureCookerEditor (GuttaPressureCookerProcessor&);
    ~GuttaPressureCookerEditor() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void setEditorShowingForTest (bool showing);
    void releaseEditorShowingForTest() { showingForTest = false; }
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    void resetWindowCountersForTest() { timerTicks = 0; resetRepaintCountersForTest(); }
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void toggleQuiz(); void answerQuiz (int picked);
    void toggleProducerForTest() { if (! openLocked() && proc.learnState.load() == 2) { covered = ! covered; refreshFace(); } }
    void refreshFace();
    bool quizActive() const { return quizFace; }
    int quizAnswerState() const { return quizAnswered; }
    bool openLocked() const { return quizIdx >= 0 && quizAnswered < 0 && covered; }
    int quizFadeKnobForTest() const { return quizFadeKnob; }
    float quizFadeAlphaForTest() const { return quizFade; }
    float knobAlphaForTest (int k) const { return knobs[k].getAlpha(); }
    bool knobEnabledForTest (int k) const { return knobs[k].isEnabled(); }
    juce::String quizAnswerForTest() const { return quizA; }
    void toggleSolo (int k);
    void pressZeroForTest() { if (zeroBtn.onClick) zeroBtn.onClick(); }
    int soloKnobForTest() const { return proc.soloMode() - 1; }
    void snapbackTick();
    bool knobUnlockedForTest (int k) const { return unlocked[k]; }
    bool knobSnapsToMouseForTest (int k) const { return knobs[k].getSliderSnapsToMousePosition(); }
    double knobValueForTest (int k) const { return knobs[k].getValue(); }
    juce::String knobTextForTest (int k) { return knobs[k].getTextFromValue (knobs[k].getValue()); }
    void setKnobForTest (int k, double v) { knobs[k].setValue (v, juce::sendNotificationSync); }
    void knobDragStartForTest (int k) { if (knobs[k].onDragStart) knobs[k].onDragStart(); }
    void knobDragEndForTest (int k) { if (knobs[k].onDragEnd) knobs[k].onDragEnd(); }
    void knobDoubleTapForTest (int k) { unlockKnob (k); }
    long long paintCountForTest() const { return paintCount; }
    long long paintClipAreaForTest() const { return paintClipArea; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    long long repaintReqAreaForTest() const { return repaintReqArea; }
    void resetRepaintCountersForTest() { paintCount = paintClipArea = repaintReqCount = repaintReqArea = 0; }
private:
    void timerCallback() override;
    void syncChildState();
    struct FaceState {
        int ab = -1, ls = -1, progressPct = -1, solo = -1;
        bool covered = true, quizFace = false, gainmatch = false, delta = false;
        int quizIdx = -2, quizAnswered = -2, quizPicked = -2, quizFadeQ = -1;
        int grQ = 0, markQ = 0, pressureState = -1, inQ = 0, outQ = 0;
        size_t smartAnalyzed = 0;
        float params[9] = {};
    };
    FaceState makeFaceState() const;
    FaceState lastFace; bool faceValid = false; int lastWidth = 0;
    int lastLearnTextState = -1, lastLearnTextPct = -1;
    long long paintCount = 0, paintClipArea = 0, repaintReqCount = 0, repaintReqArea = 0;
    bool wasShowing = false;
    bool showingForTest = false;
    long long timerTicks = 0;
    void handleShowingChanged (bool showing);
    void requestRepaint (juce::Rectangle<int> r) { if (! wasShowing) return; ++repaintReqCount; repaintReqArea += (long long) r.getWidth() * r.getHeight(); repaint (r); }
    void requestFullRepaint() { requestRepaint (getLocalBounds()); }
    GuttaPressureCookerProcessor& proc;
    juce::Image faceImage; // Gutta's exact art, decoded once
    juce::Slider knobs[GuttaPressureCookerProcessor::NumKnobs];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        att[GuttaPressureCookerProcessor::NumKnobs];
    juce::ComboBox presetBox;
    juce::TextButton aBtn { "A" }, bBtn { "B" }, learnBtn { "LEARN" }, openBtn { "OPEN" }, zeroBtn { "ZERO" };
    juce::TextButton quizBtnA { "A" }, quizBtnB { "B" };
    bool quizFace = false; int quizIdx = -1, quizCorrect = 0;
    int quizAnswered = -1, quizPicked = -1;
    int quizFadeKnob = -1;
    float quizFade = 1.0f;
    juce::String quizQ, quizA;
    bool covered = true;
    int lastPreset = -1;
    void unlockKnob (int k);
    float learnedVal[GuttaPressureCookerProcessor::NumKnobs] {};
    bool unlocked[GuttaPressureCookerProcessor::NumKnobs] {};
    bool dragging[GuttaPressureCookerProcessor::NumKnobs] {};
    int snapCountdown[GuttaPressureCookerProcessor::NumKnobs] {};
    int lastLearnState = 0;
    struct Look;
    std::unique_ptr<Look> look;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPressureCookerEditor)
};
