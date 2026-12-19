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
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void visibilityChanged() override;       // close-all: host hid/showed us
    void parentHierarchyChanged() override;  // close-all: host attached/detached us
    void setEditorShowingForTest (bool showing); // bench only; host never sets it
    void releaseEditorShowingForTest() { showingForTest = false; } // bench: hand back to real hooks
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    void resetWindowCountersForTest() { timerTicks = 0; resetRepaintCountersForTest(); }
    float producerScrollOffset() const { return producerScroll; }
    bool producerManualHold() const { return producerManual; }
    static constexpr float producerFontHeight() { return 15.5f; }
    void scrollProducerBy (float delta);
    // test hooks: quiz answer fades pending (alpha 0, no text), pops back answered
    float quizRevealAlpha() const { return quizAnswered >= 0 ? quizReveal : 0.0f; }
    juce::String quizExplanationText() const { return quizAnswered >= 0 ? quizA : juce::String(); }
    int whyLessonIndex() const { return whyIdx; }
    // Bench repaint proof (message thread only): paint() calls + clip
    // area, and repaint requests issued by timer/refresh + their area.
    long long paintCountForTest() const { return paintCount; }
    long long paintClipAreaForTest() const { return paintClipArea; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    long long repaintReqAreaForTest() const { return repaintReqArea; }
    void resetRepaintCountersForTest() { paintCount = paintClipArea = repaintReqCount = repaintReqArea = 0; }
private:
    void timerCallback() override;
    void handleShowingChanged (bool showing); // close-all window law
    bool wasShowing = false; // true only while actually on screen
    bool showingForTest = false; // bench only; host never sets it
    long long timerTicks = 0;
    void syncChildState();   // ALL child mutation lives here, never paint()
    void refreshFace();      // sync + full repaint (clicks only)
    struct FaceState {
        int ab = -1, ls = -1, progressPct = -1, solo = -99, sc1 = -1, sc2 = -1;
        bool covered = true, quizFace = false, tryBlocked = false;
        int quizIdx = -2, quizAnswered = -2, quizPicked = -2, whyIdx = -1;
        int quizRevealQ = -1, scrollQ = -1, inQ = 0, outQ = 0;
        int bandQ[7] = {}, dynQ[7] = {};
        float params[9] = {};
    };
    FaceState makeFaceState() const;
    FaceState lastFace; bool faceValid = false; int lastWidth = 0;
    int lastLearnTextState = -1, lastLearnTextPct = -1;
    juce::Rectangle<int> rect840 (int x, int y, int w, int h) const;
    long long paintCount = 0, paintClipArea = 0, repaintReqCount = 0, repaintReqArea = 0;
    void requestRepaint (juce::Rectangle<int> r) { if (! wasShowing) return; ++repaintReqCount; repaintReqArea += (long long) r.getWidth() * r.getHeight(); repaint (r); }
    void requestFullRepaint() { requestRepaint (getLocalBounds()); }
    GuttaPreciseCutProcessor& proc;
    juce::Slider knobs[GuttaPreciseCutProcessor::NumBands];
    juce::Slider breathe, output;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att[GuttaPreciseCutProcessor::NumBands];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attBreathe, attOutput;
    juce::ComboBox presetBox;
    juce::TextButton aBtn { "A" }, bBtn { "B" }, zeroBtn { "ZERO" }, learnBtn { "LEARN" }, openBtn { "OPEN" };
    juce::TextButton quizBtnA { "A" }, quizBtnB { "B" };
    juce::TextButton producerUpBtn { "^" }, producerDownBtn { "v" };
    juce::TextButton soloBtns[GuttaPreciseCutProcessor::NumBands];
    juce::TextButton breatheSoloBtn { "S" }, sc1SoloBtn { "S" }, sc2SoloBtn { "S" };
    int whyIdx = 0; int whyTick = 0; float quizReveal = 0.0f;
    float producerScroll = 0.0f;
    bool producerManual = false;
    bool producerDragging = false, producerDragMoved = false;
    float producerDragStartY = 0.0f, producerDragStartScroll = 0.0f;
    juce::String producerPageText();
    float producerTextHeight();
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
