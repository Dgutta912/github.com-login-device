#pragma once
#include "PluginProcessor.h"
// Gutta's exact artwork IS the face (1280x800, FaceArt.jpg embedded
// byte-for-byte, never repainted). Overlay ONLY the live truth on the
// pictured spots he ordered connected: slider thumbs + knob pointer
// lights + value numbers, SPACE rings, stopwatch hand, DELAY bar +
// division/ms, IN/OUT meter lights, A/B + LEARN lights/progress,
// preset name, version, solo mark, producer lesson (OPEN). Every
// pictured control is real: drag / wheel / click / double-tap.
// Repaint-on-change: a 15 Hz poll repaints ONLY when a displayed
// value actually changed (meters quantized to segments), so the
// 2017 Air is not repainting a frozen face. No showing gate: the
// timer starts in the constructor, so lights/numbers are live the
// moment the AU/VST3 editor exists. Scaled face is cached in
// resized() - paint never rescales the JPG.
class GuttaKitchenTimerEditor : public juce::AudioProcessorEditor,
                                private juce::Timer
{
public:
    explicit GuttaKitchenTimerEditor (GuttaKitchenTimerProcessor&);
    ~GuttaKitchenTimerEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&,
                         const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;
    // Bench hooks (harness only).
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    int regionAtForTest (juce::Point<int> pos) const;
    bool lessonOpenForTest() const { return lessonOpen; }
    int lessonStepForTest() const { return lessonStep; }
    int pressedForTest() const { return pressedRegion; }
private:
    void timerCallback() override;
    juce::String displaySignature();
    void requestRepaint();
    void paintLive (juce::Graphics&);
    GuttaKitchenTimerProcessor& proc;
    juce::Image face, scaledFace;
    int dragKnob = -1;
    bool dragVertical = false;
    float dragStartX = 0, dragStartY = 0, dragStartNorm = 0;
    int pressedRegion = -1;   // pictured control under the finger
    bool lessonOpen = false;  // OPEN pictured button
    int lessonStep = 0;       // 0 teacher, 1..5 why knob, 6 reverb-vs-delay
    long long repaintReqCount = 0, timerTicks = 0;
    juce::String lastSignature;
    juce::Point<float> design (juce::Point<float> p) const
        { return { p.x * 1280.0f / (float) juce::jmax (1, getWidth()),
                   p.y * 800.0f / (float) juce::jmax (1, getHeight()) }; }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaKitchenTimerEditor)
};
