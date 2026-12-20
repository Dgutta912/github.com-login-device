#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// GUTTA BPM & Key Finder live face (2026-12-20): Gutta's artwork
// byte-identical, overlay ONLY live truth on pictured spots: BPM/key/
// Camelot inside the pictured digit boxes, live INPUT/OUTPUT meter
// segments, live waveform in its pictured box, LISTEN/TAP/LOCK/
// Auto Detect/power state lights on the pictured controls.
class BpmKeyEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BpmKeyEditor(BpmKeyProcessor&);
    ~BpmKeyEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&,
                        const juce::MouseWheelDetails&) override;
    void mouseMove(const juce::MouseEvent&) override;
    // Bench hooks.
    int regionAtForTest(juce::Point<int>) const;
    int repaintCountForTest() const { return repaintReqCount; }
    juce::String bpmTextForTest() const { return bpmText; }
    juce::String keyTextForTest() const { return keyText; }
    bool lockedForTest() const { return locked; }
private:
    void timerCallback() override;
    void requestRepaint();
    juce::String displaySignature();
    juce::Point<float> design(juce::Point<float>) const;
    void paintLive(juce::Graphics&);
    void finishLearn();
    void tapTempo();
    BpmKeyProcessor& proc;
    juce::Image face, scaledFace;
    juce::String bpmText { "--.-" }, keyText { "--" },
                 camelotText { "--" }, status { "Press LISTEN, play the song" };
    bool locked = false, hasRead = false;
    int pressedRegion = -1;
    double tapBpm = 0.0;
    juce::Array<double> tapTimesMs;
    std::thread worker;
    int repaintReqCount = 0, timerTicks = 0;
    juce::String lastSignature;
    float meterDbIn = -60.0f, meterDbOut = -60.0f; // decayed display
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BpmKeyEditor)
};
