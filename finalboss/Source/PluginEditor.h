#pragma once
#include "PluginProcessor.h"
// SIMPLE face: his picture Xeroxed, 6 visible controls + 5 knobs.
// profile pill / LEARN / A/B / FINISH drawer / MONITOR cycler / DELIVERY pill
class FinalBossEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit FinalBossEditor (FinalBossProcessor&);
    ~FinalBossEditor() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override; // close-all: host hides editor on song change
    void parentHierarchyChanged() override; // close-all: host attaches/detaches editor
    void setEditorShowingForTest (bool showing); // bench only; host never sets it
    void releaseEditorShowingForTest() { showingForTest = false; } // bench: hand back to real hooks
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    void resetWindowCountersForTest() { timerTicks = repaintReqCount = 0; }
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override {
        if (dragKnob>=0&&dragKnob<5) proc.knobReleased (dragKnob); // 3s double-click window
        proc.dragFaceKnob.store (-1); dragKnob = -1; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool isDrawerOpen() const { return drawerOpen; }
    bool isStandardsVisible() const { return standardsVisible; }
    // FINISH box rects in 1344x756 design coords (tests measure these).
    // Boss32 (Gutta placement): orange mash pops BOTH same time --
    // big red PRODUCER box directly in the EQ spot, same size as the
    // EQ plot (92,148,824x314); black PRO box in the right little
    // frame (meter frame). Mash orange again closes both.
    static juce::Rectangle<float> proBoxRect()      { return {952,145,286,318}; } // black, right little frame
    static juce::Rectangle<float> producerBoxRect() { return {92,148,824,314}; }  // red, EQ spot, EQ size
private:
    void timerCallback() override;
    void handleShowingChanged (bool showing); // close-all window law (MIXTAPE5/Timer)
    void requestRepaint() { if (! wasShowing) return; ++repaintReqCount; repaint(); }
    void requestRepaint (juce::Rectangle<int> r)
        { if (! wasShowing) return; ++repaintReqCount; repaint (r); }
    float sx (float x) const { return x * getWidth() / 1344.0f; }
    float sy (float y) const { return y * getHeight() / 756.0f; }
    juce::Rectangle<float> R (float x,float y,float w,float h) const
        { return { sx(x), sy(y), sx(w), sy(h) }; }
    FinalBossProcessor& proc;
    juce::Image face, scaledFace; // clean plate, cached at editor size: no full-face rescale per paint
    float dispTp = -90, dispLufs = -90, dispGr = 0; // meter peak-hold display
    bool drawerOpen = false;
    bool standardsVisible = false; int prevLearnState = 0; float prevAb = 0; int prevQc = -1; // card ONLY via FINISH press
    bool wasShowing = false; // close-all: true only while actually on screen
    bool showingForTest = false; // bench only; host never sets it
    long long timerTicks = 0, repaintReqCount = 0;
    int eqTick = 0, prevFlavor = -2, prevPreset = -2, prevMuteMask = -1; // were function statics: shared across instances/songs
    int dragKnob = -1; float dragStartY = 0, dragStartVal = 0;
    float prevKnobNorm[6] = {-1,-1,-1,-1,-1,-1};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FinalBossEditor)
};
