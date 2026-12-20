#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// GUTTA PRO MIC DA POLISHER v1.0.9 - Gutta's exact face art
// (1311x736 JPG, embedded byte-for-byte as Source/FaceArt.jpg).
// paint() is a single drawImage of that art, no overlays.
// Controls are invisible hit areas over the pictured knob,
// LEARN, ZERO, A/B and preset box. DSP/gain untouched.
class ProMicEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit ProMicEditor(ProMicProcessor&);
    ~ProMicEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void setEditorShowingForTest(bool showing);
    void releaseEditorShowingForTest() { showingForTest = false; }
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    void resetWindowCountersForTest() { timerTicks = repaintReqCount = 0; }
private:
    void timerCallback() override;
    void handleShowingChanged(bool showing);
    ProMicProcessor& proc;
    juce::Image faceImage;
    juce::Slider knob;
    juce::TextButton learnBtn, zeroBtn, aBtn, bBtn, presetBtn;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> knobAtt;
    bool wasShowing = false;
    bool showingForTest = false;
    long long timerTicks = 0, repaintReqCount = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProMicEditor)
};
