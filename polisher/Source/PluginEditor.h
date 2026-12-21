#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// GUTTA PRO MIC DA POLISHER v1.0.10 - Gutta exact art (1311x736),
// byte-identical. Exact-pixels (2026-12-20, mirrors MP3 Polisher):
// paint = blits/clips/rotations of HIS pixels only (pointer sprite
// rotated, pictured ticks/meters/buttons bright/dim in pictured
// spots, tight pretty red glow) + live text only in his GAIN box
// (gain, or producer what+why on click). No drawn lines/boxes/
// knobs, no double knob. Opens ZERO: A red, PRO 0, +0.0 dB.
// Timer 30 Hz repaint-on-change. DSP/brain untouched.
class ProMicEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit ProMicEditor(ProMicProcessor&);
    ~ProMicEditor() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void resized() override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&,
                        const juce::MouseWheelDetails&) override;
    void mouseMove(const juce::MouseEvent&) override;
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long repaintReqCountForTest() const { return repaintReqs; }
    int pressedForTest() const { return pressed; }
    bool whyForTest() const { return showWhy; }
    void resetWindowCountersForTest() { timerTicks = repaintReqs = 0; }
private:
    void timerCallback() override;
    juce::String displaySignature() const;
    juce::Rectangle<float> dr(float x, float y, float w, float h) const
        { return { x * getWidth() / 1311.0f, y * getHeight() / 736.0f,
                   w * getWidth() / 1311.0f, h * getHeight() / 736.0f }; }
    juce::Rectangle<float> dr(juce::Rectangle<float> r) const
        { return dr(r.getX(), r.getY(), r.getWidth(), r.getHeight()); }
    // 0 knob 1 LEARN 2 ZERO 3 A 4 B 5 preset 6 prev 7 next 8 power 9 gain/why
    int hitAt(juce::Point<float>) const;
    void setPro(float v);
    void setSideB(bool b);
    float pro() const { return proc.apvts.getRawParameterValue("pro")->load(); }
    ProMicProcessor& proc;
    juce::Image face, cleanFace, pointerImg, tickImg, meterInImg,
                meterOutImg, aRedImg, bBrightImg, learnImg, zeroImg,
                powerDimImg, presetImg;
    int pressed = -1;
    bool draggingKnob = false, showWhy = false;
    float dragStartY = 0, dragStartVal = 0;
    juce::String lastSig;
    long long timerTicks = 0, repaintReqs = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProMicEditor)
};
