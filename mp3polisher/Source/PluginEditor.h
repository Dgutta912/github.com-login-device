#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// GUTTA MP3 POLISHER - Gutta exact art (1321x736).
// Live-overlay fix (2026-12-20): his JPG drawn first, file
// byte-identical; overlays ONLY on pictured spots: knob pointer,
// gain readout, LEARN/ZERO/A-B lights, preset name + arrows,
// power, INPUT/OUTPUT meters, pressed highlights. Timer 30 Hz
// repaint-on-change only. No showing gate. DSP untouched.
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
    void resetWindowCountersForTest() { timerTicks = repaintReqs = 0; }
private:
    void timerCallback() override;
    juce::String displaySignature() const;
    // Design space = his JPG (1321x736) -> component space.
    juce::Rectangle<float> dr(float x, float y, float w, float h) const
        { return { x * getWidth() / 1321.0f, y * getHeight() / 736.0f,
                   w * getWidth() / 1321.0f, h * getHeight() / 736.0f }; }
    juce::Rectangle<float> dr(juce::Rectangle<float> r) const
        { return dr(r.getX(), r.getY(), r.getWidth(), r.getHeight()); }
    int hitAt(juce::Point<float>) const; // 0 knob 1 LEARN 2 ZERO 3 A 4 B 5 preset 6 prev 7 next 8 power
    void setPro(float v);
    float pro() const { return proc.apvts.getRawParameterValue("pro")->load(); }
    Mp3PolisherProcessor& proc;
    juce::Image face;
    int pressed = -1;
    bool draggingKnob = false;
    float dragStartY = 0, dragStartVal = 0;
    juce::String lastSig;
    long long timerTicks = 0, repaintReqs = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Mp3PolisherEditor)
};
