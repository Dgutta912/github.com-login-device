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
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void toggleQuiz(); void answerQuiz (int picked);
    bool quizActive() const { return quizFace; }
    int quizAnswerState() const { return quizAnswered; }
    bool openLocked() const { return quizIdx >= 0 && quizAnswered < 0 && covered; }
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
    GuttaKitchenTimerProcessor& proc;
    juce::Slider knobs[GuttaKitchenTimerProcessor::NumKnobs];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        att[GuttaKitchenTimerProcessor::NumKnobs];
    juce::ComboBox presetBox;
    juce::TextButton aBtn { "A" }, bBtn { "B" }, learnBtn { "LEARN" }, openBtn { "OPEN" };
    juce::TextButton quizBtnA { "A" }, quizBtnB { "B" };
    bool quizFace = false; int quizIdx = -1, quizCorrect = 0;
    int quizAnswered = -1, quizPicked = -1;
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
