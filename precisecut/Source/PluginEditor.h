#pragma once
#include "PluginProcessor.h"

// GUTTA PRECISE CUT v14 face (Gutta approved 2026-12-15 night):
// Final Boss gray/black/red bundle colors, letters down at crown level,
// dots-only 2078 EQ, black Boss sliding knobs (no yellow rings),
// LEVELS IN/OUT, covered PRODUCER IN THE ROOM box with
// "Class Is In Session" centered on the cover, OPEN stays bottom-right.
class GuttaPreciseCutEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaPreciseCutEditor (GuttaPreciseCutProcessor&);
    ~GuttaPreciseCutEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    GuttaPreciseCutProcessor& proc;
    juce::Slider knobs[GuttaPreciseCutProcessor::NumBands];
    juce::Slider breathe, output;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att[GuttaPreciseCutProcessor::NumBands];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attBreathe, attOutput;
    juce::ComboBox presetBox;
    juce::TextButton aBtn { "A" }, bBtn { "B" }, learnBtn { "LEARN" }, openBtn { "OPEN" };
    juce::TextButton quizBtnA { "A" }, quizBtnB { "B" };
    bool covered = true;      // producer box covered by default
    int quizIdx = -1;
    bool quizFace = false; // LEVELS flipped to questions         // teacher quiz, click LEVELS after LEARN
    juce::String quizQ, quizA, quizChoiceA, quizChoiceB;
    int quizCorrect = 0;      // 0 = A, 1 = B
    int quizAnswered = -1;    // -1 black/unanswered, 0 wrong/red, 1 right/green
    int quizPicked = -1;
    int lastPreset = -1;
    struct Look;
    std::unique_ptr<Look> look;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPreciseCutEditor)
};
