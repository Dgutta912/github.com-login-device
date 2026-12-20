#pragma once
#include "PluginProcessor.h"
// Gutta canonical artwork face (2026-12-19, live-overlay fix
// 2026-12-20): paint() draws his exact JPG full-bounds first, then
// ONLY live overlays on the pictured spots (knob pointers/numbers,
// preset name, A/B lights, sample-rate/status, LEARN progress ring,
// before/after waveforms, pressed highlights). The JPG file itself
// is byte-identical; DSP/numbers untouched. Timer repaints only
// when a displayed value actually changed. No showing gate.
class BadTakeRescueEditor : public juce::AudioProcessorEditor,
                            private juce::Timer {
public:
    explicit BadTakeRescueEditor(BadTakeRescueProcessor&);
    ~BadTakeRescueEditor() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void resized() override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&,
                        const juce::MouseWheelDetails&) override;
    void mouseMove(const juce::MouseEvent&) override;
    // Bench/test hooks (no behaviour change in the host).
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long repaintReqCountForTest() const { return repaintReqs; }
    int pressedForTest() const { return pressed; }
private:
    void timerCallback() override;
    juce::String displaySignature() const;
    juce::Rectangle<float> scaled(float x, float y, float w, float h) const
        { return { x * getWidth(), y * getHeight(), w * getWidth(), h * getHeight() }; }
    // Design-space (1280x793, his JPG) -> component space.
    juce::Rectangle<float> dr(float x, float y, float w, float h) const
        { return { x * getWidth() / 1280.0f, y * getHeight() / 793.0f,
                   w * getWidth() / 1280.0f, h * getHeight() / 793.0f }; }
    juce::Rectangle<float> knobBounds(int i) const;
    juce::Rectangle<float> learnBounds() const { return scaled(0.452f, 0.455f, 0.096f, 0.155f); }
    juce::Rectangle<float> presetBounds() const { return scaled(0.169f, 0.146f, 0.302f, 0.061f); }
    juce::Rectangle<float> abBounds(bool b) const
        { return b ? scaled(0.580f, 0.146f, 0.066f, 0.061f)
                   : scaled(0.509f, 0.146f, 0.066f, 0.061f); }
    juce::Rectangle<float> waveBounds(bool after) const
        { return after ? scaled(0.509f, 0.668f, 0.411f, 0.177f)
                       : scaled(0.080f, 0.668f, 0.411f, 0.177f); }
    int hitAt(juce::Point<float>) const; // 0..3 knobs,4 learn,5 A,6 B,7 preset,8/9 waves,10 sideBEAT,11 sideVOCAL,12 ZERO,20..25 stem pills,-1 none
    void applyPresetPick(int idx);
    void setParam(const char* pid, float v);
    float getParam(const char* pid) const
        { return proc.apvts.getRawParameterValue(pid)->load(); }
    BadTakeRescueProcessor& proc;
    // His pixels only: clean/green/red/dim faces + his pointer,
    // waveform and meter sprites, all derived from his exact JPG.
    juce::Image face, cleanFace, greenFace, redFace, dimFace;
    juce::Image pointerImg[4], waveImg[2], meterImg[2];
    int dragKnob = -1; float dragStartY = 0, dragStartVal = 0;
    int pressed = -1;
    juce::String lastSig;
    long long timerTicks = 0, repaintReqs = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BadTakeRescueEditor)
};
