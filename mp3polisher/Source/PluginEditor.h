#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// GUTTA MP3 POLISHER - Gutta exact art (1321x736), MP3/WAV marked
// in his knob, vocals-only. Exact-pixels fix (2026-12-20): his JPG
// byte-identical; paint = blits/clips/rotations of HIS pixels only
// (pointer sprite rotated, pictured ticks/meters/buttons brightened
// or dimmed inside their pictured spots, tight pretty red glow on
// his pointer/A) + live text only in his GAIN box (gain, or producer
// what+why on click). No drawn lines/boxes/knobs, no double knob.
// Opens ZERO: A red, PRO 0 pointer at zero, gain +0.0. Timer 15 Hz
// repaint-on-change only (glitch/CPU). DSP/brain untouched.
class Mp3PolisherEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit Mp3PolisherEditor(Mp3PolisherProcessor&);
    ~Mp3PolisherEditor() override { stopTimer(); }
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
        { return { x * getWidth() / 1321.0f, y * getHeight() / 736.0f,
                   w * getWidth() / 1321.0f, h * getHeight() / 736.0f }; }
    juce::Rectangle<float> dr(juce::Rectangle<float> r) const
        { return dr(r.getX(), r.getY(), r.getWidth(), r.getHeight()); }
    // 0 knob 1 LEARN 2 ZERO 3 A 4 B 5 preset 6 prev 7 next 8 power 9 gain/why
    int hitAt(juce::Point<float>) const;
    void setPro(float v);
    float pro() const { return proc.apvts.getRawParameterValue("pro")->load(); }
    Mp3PolisherProcessor& proc;
    juce::Image face, cleanFace, pointerImg, tickImg, meterInImg,
                meterOutImg, aRedImg, bBrightImg, learnImg, zeroImg,
                powerDimImg, presetImg;
    int pressed = -1;
    bool draggingKnob = false, showWhy = false;
    float dragStartY = 0, dragStartVal = 0;
    juce::String lastSig;
    long long timerTicks = 0, repaintReqs = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Mp3PolisherEditor)
};
