#pragma once
#include "PluginProcessor.h"

// GUTTA DA PRESSURE COOKER v7 face (Gutta approved 2026-12-15 night):
// identical coordinated set - Final Boss gray/black/red, crown + GUTTA,
// red script title seated off the A, IN-OUT curve + GR, pressure gauge
// SIMMER/SQUEEZE/COOK/SERVE with GAIN MATCH above it, LEVELS IN/OUT,
// 8 black Boss sliding knobs (no red circles), plain LEARN box,
// covered PRODUCER IN THE ROOM, Class Is In Session centered, OPEN right.
// Double-click a knob to take control after LEARN; drag alone snaps home.
class GuttaPressureCookerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaPressureCookerEditor (GuttaPressureCookerProcessor&);
    ~GuttaPressureCookerEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    // Compression quiz (LEVELS click after LEARN): red start, answer
    // A/B, wrong stays red + OPEN checks, right turns green + OPEN.
    void toggleQuiz(); void answerQuiz (int picked);
    bool quizActive() const { return quizFace; }
    int quizAnswerState() const { return quizAnswered; }
    bool openLocked() const { return quizIdx >= 0 && quizAnswered < 0 && covered; }
private:
    void timerCallback() override;
    GuttaPressureCookerProcessor& proc;
    juce::Slider knobs[GuttaPressureCookerProcessor::NumKnobs];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        att[GuttaPressureCookerProcessor::NumKnobs];
    juce::ComboBox presetBox;
    juce::TextButton aBtn { "A" }, bBtn { "B" }, learnBtn { "LEARN" }, openBtn { "OPEN" };
    juce::TextButton quizBtnA { "A" }, quizBtnB { "B" };
    bool quizFace = false; int quizIdx = -1, quizCorrect = 0;
    int quizAnswered = -1, quizPicked = -1; // -1 red/unanswered 0 wrong/red 1 right/green
    juce::String quizQ, quizA;
    bool covered = true;
    int lastPreset = -1;
    // LEARN-lock / double-click takeover
    float learnedVal[GuttaPressureCookerProcessor::NumKnobs] {};
    bool unlocked[GuttaPressureCookerProcessor::NumKnobs] {};
    int snapCountdown[GuttaPressureCookerProcessor::NumKnobs] {};
    int lastLearnState = 0;
    struct Look;
    std::unique_ptr<Look> look;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPressureCookerEditor)
};
