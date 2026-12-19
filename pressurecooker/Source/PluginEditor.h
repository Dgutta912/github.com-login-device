#pragma once
#include "PluginProcessor.h"

// GUTTA DA PRESSURE COOKER v1.0.6 on the v7 face (approved 2026-12-15):
// + SOLO pill under every knob, value+unit+range labels, quiz answer
// fades out while pending / pops back with why, WHY producer page.
// identical coordinated set - Final Boss gray/black/red, crown + GUTTA,
// red script title seated off the A, IN-OUT curve + GR, pressure gauge
// SIMMER/SQUEEZE/COOK/SERVE with GAIN MATCH above it, LEVELS IN/OUT,
// 8 black Boss sliding knobs (no red circles), plain LEARN box,
// covered PRODUCER IN THE ROOM, Class Is In Session centered, OPEN right.
// Double-click a knob to take control after LEARN; drag alone snaps home.
class GuttaPressureCookerEditor : public juce::AudioProcessorEditor, private juce::Timer
// (Component already is a MouseListener: knob double-taps land here.)
{
public:
    explicit GuttaPressureCookerEditor (GuttaPressureCookerProcessor&);
    ~GuttaPressureCookerEditor() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override; // close-all: host hides editor on song change
    void parentHierarchyChanged() override; // close-all: host attaches/detaches editor
    void setEditorShowingForTest (bool showing); // bench only; host never sets it
    void releaseEditorShowingForTest() { showingForTest = false; } // bench: hand back to real hooks
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    void resetWindowCountersForTest() { timerTicks = 0; resetRepaintCountersForTest(); }
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    // Compression quiz (LEVELS click after LEARN): red start, answer
    // A/B, wrong stays red + OPEN checks, right turns green + OPEN.
    void toggleQuiz(); void answerQuiz (int picked);
    void toggleProducerForTest() { if (! openLocked() && proc.learnState.load() == 2) { covered = ! covered; refreshFace(); } }
    void refreshFace(); // sync child state + full repaint (clicks only)
    bool quizActive() const { return quizFace; }
    int quizAnswerState() const { return quizAnswered; }
    bool openLocked() const { return quizIdx >= 0 && quizAnswered < 0 && covered; }
    // Quiz fade (v1.0.5): the knob/answer the question asks about fades
    // out while pending (no reading it off the face), pops back after.
    int quizFadeKnobForTest() const { return quizFadeKnob; }
    float quizFadeAlphaForTest() const { return quizFade; }
    float knobAlphaForTest (int k) const { return knobs[k].getAlpha(); }
    bool knobEnabledForTest (int k) const { return knobs[k].isEnabled(); }
    juce::String quizAnswerForTest() const { return quizA; }
    // SOLO each function (v1.0.5): click SOLO under a knob, click again = full.
    void toggleSolo (int k);
    void pressZeroForTest() { if (zeroBtn.onClick) zeroBtn.onClick(); }
    int soloKnobForTest() const { return proc.soloMode() - 1; } // -1 = full
    // Knob takeover (v1.0.2): click never jumps, drag never fights the
    // LEARN-lock, double-tap unlocks and the spot holds.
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
    void syncChildState();   // ALL child mutation lives here, never paint()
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
    juce::Rectangle<int> rect840 (int x, int y, int w, int h) const;
    long long paintCount = 0, paintClipArea = 0, repaintReqCount = 0, repaintReqArea = 0;
    bool wasShowing = false; // close-all: true only while actually on screen
    bool showingForTest = false; // bench only; host never sets it
    long long timerTicks = 0;
    void handleShowingChanged (bool showing); // close-all window law (MIXTAPE5/Timer)
    void requestRepaint (juce::Rectangle<int> r) { if (! wasShowing) return; ++repaintReqCount; repaintReqArea += (long long) r.getWidth() * r.getHeight(); repaint (r); }
    void requestFullRepaint() { requestRepaint (getLocalBounds()); }
    GuttaPressureCookerProcessor& proc;
    juce::Slider knobs[GuttaPressureCookerProcessor::NumKnobs];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        att[GuttaPressureCookerProcessor::NumKnobs];
    juce::ComboBox presetBox;
    juce::TextButton aBtn { "A" }, bBtn { "B" }, learnBtn { "LEARN" }, openBtn { "OPEN" }, zeroBtn { "ZERO" };
    juce::TextButton quizBtnA { "A" }, quizBtnB { "B" };
    bool quizFace = false; int quizIdx = -1, quizCorrect = 0;
    int quizAnswered = -1, quizPicked = -1; // -1 red/unanswered 0 wrong/red 1 right/green
    int quizFadeKnob = -1; // knob index faded while pending, -2 = GR pill, -1 none
    float quizFade = 1.0f; // 1 visible .. 0.08 faded out
    juce::String quizQ, quizA;
    bool covered = true;
    int lastPreset = -1;
    // LEARN-lock / double-click takeover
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
