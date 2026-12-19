#include <climits>
#pragma once
#include "PluginProcessor.h"

// GUTTA KITCHEN TIMER face: same coordinated set as Precise Cut /
// Pressure Cooker - gray/black/red, crown + GUTTA, red script title,
// LEVELS IN/OUT, black Boss sliding knobs, plain LEARN box, covered
// PRODUCER IN THE ROOM, Class Is In Session centered, OPEN right.
// Kitchen timer dial in the middle: hand sweeps while LEARN clocks
// the song, DING when timed. Double-tap a slider to take control.
class GuttaKitchenTimerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaKitchenTimerEditor (GuttaKitchenTimerProcessor&);
    ~GuttaKitchenTimerEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    // v1.0.6 window law: hidden editor = no timer, no repaint, no popup.
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void setEditorShowingForTest (bool showing); // bench only; host never sets it
    void releaseEditorShowingForTest() { showingForTest = false; } // bench: hand back to real hooks
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    void resetWindowCountersForTest() { timerTicks = 0; resetRepaintCountersForTest(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void toggleQuiz(); void answerQuiz (int picked);
    bool quizActive() const { return quizFace; }
    // v1.0.5 CPU: repaint request counters (same test hooks Precise
    // Cut ships) so bench can prove dirty-rect rates, idle = 0.
    long long paintCountForTest() const { return paintCount; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    long long repaintReqAreaForTest() const { return repaintReqArea; }
    void resetRepaintCountersForTest() { paintCount = repaintReqCount = repaintReqArea = 0; }
    int quizAnswerState() const { return quizAnswered; }
    // Answer fades out pending, then pops back RIGHT/WRONG + why.
    // OPEN stays locked until the reveal lands.
    bool quizPendingForTest() const { return quizPending; }
    bool quizRevealedForTest() const { return quizRevealed; }
    float quizFadeForTest() const { return quizFade; }
    void quizTickForTest() { quizTick(); }
    bool openLocked() const { return quizIdx >= 0 && ! quizRevealed && covered; }
    void toggleSolo (int knob);
    int whyPageForTest() const { return whyPage; }
    void cycleWhyPageForTest() { cycleWhyPage(); }
    void snapbackTick();
    bool knobUnlockedForTest (int k) const { return unlocked[k]; }
    bool knobSnapsToMouseForTest (int k) const { return knobs[k].getSliderSnapsToMousePosition(); }
    double knobValueForTest (int k) const { return knobs[k].getValue(); }
    void setKnobForTest (int k, double v) { knobs[k].setValue (v, juce::sendNotificationSync); }
    void knobDragStartForTest (int k) { if (knobs[k].onDragStart) knobs[k].onDragStart(); }
    void knobDragEndForTest (int k) { if (knobs[k].onDragEnd) knobs[k].onDragEnd(); }
    void knobDoubleTapForTest (int k) { unlockKnob (k); }
private:
    void timerCallback() override;
    void handleShowingChanged (bool showing); // close-all window law
    bool wasShowing = false; // true only while actually on screen
    bool showingForTest = false; // bench only; host never sets it
    long long timerTicks = 0;
    // v1.0.5 CPU dirty-rect hashes, split by what each rect shows:
    // levels (meters + wet-lit arcs/bars), learn (dial + LEARN pill),
    // knobs (main panel readouts), face (learnState/preset = full).
    // Same quantization as v1.0.4, so same pixels, fewer redraws.
    long long lastFaceHash = LLONG_MIN, lastLevelHash = LLONG_MIN;
    long long lastLearnHash = LLONG_MIN, lastKnobHash = LLONG_MIN, lastWetHash = LLONG_MIN;
    long long paintCount = 0, repaintReqCount = 0, repaintReqArea = 0;
    void requestRepaint (juce::Rectangle<float> logical);
    void requestRepaint();
    void quizTick(); void cycleWhyPage(); void resetQuizFace();
    void applyQuizButtonBounds();
    GuttaKitchenTimerProcessor& proc;
    juce::Slider knobs[GuttaKitchenTimerProcessor::NumKnobs];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        att[GuttaKitchenTimerProcessor::NumKnobs];
    juce::ComboBox presetBox;
    juce::TextButton aBtn { "" }, bBtn { "" }, learnBtn { "" }, openBtn { "" }; // paint owns the letters, no double text
    juce::TextButton quizBtnA { "A" }, quizBtnB { "B" };
    bool quizFace = false; int quizIdx = -1, quizCorrect = 0;
    int quizAnswered = -1, quizPicked = -1;
    bool quizPending = false, quizRevealed = false;
    float quizFade = 1.0f; int quizRevealTicks = 0, quizPopTicks = 0;
    juce::Rectangle<int> quizBaseA, quizBaseB;
    int whyPage = 0; // 0 lesson, 1-5 WHY knob, 6 reverb vs delay
    juce::String quizQ, quizA;
    bool covered = true;
    int lastPreset = -1;
    void unlockKnob (int k);
    float learnedVal[GuttaKitchenTimerProcessor::NumKnobs] {};
    bool unlocked[GuttaKitchenTimerProcessor::NumKnobs] {};
    bool dragging[GuttaKitchenTimerProcessor::NumKnobs] {};
    int snapCountdown[GuttaKitchenTimerProcessor::NumKnobs] {};
    int lastLearnState = 0;
    struct Look;
    std::unique_ptr<Look> look;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaKitchenTimerEditor)
};
