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
    void visibilityChanged() override; // host hides editor on song change: stop poll/popups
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
    // v3.2.5 (Gutta LUNA): black Pro box was too big, red producer box
    // a little too small -> both moved toward each other, inside frame.
    static juce::Rectangle<float> proBoxRect()      { return {952,145,286,318}; }
    static juce::Rectangle<float> producerBoxRect() { return {953,162,284,304}; }
private:
    void timerCallback() override;
    float sx (float x) const { return x * getWidth() / 1344.0f; }
    float sy (float y) const { return y * getHeight() / 756.0f; }
    juce::Rectangle<float> R (float x,float y,float w,float h) const
        { return { sx(x), sy(y), sx(w), sy(h) }; }
    FinalBossProcessor& proc;
    juce::Image face, scaledFace; // clean plate, cached at editor size: no full-face rescale per paint
    float dispTp = -90, dispLufs = -90, dispGr = 0; // meter peak-hold display
    bool drawerOpen = false;
    bool standardsVisible = false; int prevLearnState = 0; float prevAb = 0; int prevQc = -1; // card ONLY via FINISH press
    bool everShown = false; // bench editors never show: gates below stay inert there
    int eqTick = 0, prevFlavor = -2, prevPreset = -2, prevMuteMask = -1; // were function statics: shared across instances/songs
    int dragKnob = -1; float dragStartY = 0, dragStartVal = 0;
    float prevKnobNorm[6] = {-1,-1,-1,-1,-1,-1};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FinalBossEditor)
};
