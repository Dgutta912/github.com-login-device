#pragma once
#include "PluginProcessor.h"
#include <juce_dsp/juce_dsp.h>

class FinalBossEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit FinalBossEditor (FinalBossProcessor&);
    ~FinalBossEditor() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void resized() override;
    juce::Rectangle<int> screenRect() const { return screenBounds; }
    bool idleStill() const { return lastWasIdle; }

private:
    void timerCallback() override;
    void applyPreset (int idx);
    void startOrFinishLearn();
    void glideTo (std::array<float,6> target);
    juce::Rectangle<int> rel (float x, float y, float w, float h) const;

    FinalBossProcessor& proc;
    juce::Image faceplate, faceplateScaled;
    juce::dsp::FFT fft { 11 };
    std::array<float, FinalBossProcessor::fftSize * 2> fftData {};
    std::array<float, 64> bandDb {};
    bool bandsValid = false;
    std::array<std::array<float, 64>, 4> laneSm {};
    bool laneValid = false;

    struct Knob { juce::Slider slider; juce::Label name; };
    std::array<Knob, 6> knobs;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach[6];

    juce::ComboBox presetBox;
    juce::TextButton learnBtn { "LEARN" }, abBtn { "A" }, loudBtn { "LOUDNESS MATCH" };
    juce::Label learnStatus, modeBadge;
    juce::TextButton stemBtns[3], monitorBtns[5], deliveryBtns[2];
    juce::Label stemLabel, monitorLabel, deliveryLabel;
    juce::Rectangle<int> screenBounds, meterBounds, balanceBounds, topBounds;
    juce::int64 learnStartMs = 0;
    bool gliding = false;
    std::array<float,6> glideFrom {}, glideToVals {};
    juce::int64 glideStartMs = 0;
    float lastPeakShown = -90.0f;
    // meter display ballistics (peak hold + fall, standard meter behaviour)
    float dispPeakL = -90.0f, dispPeakR = -90.0f, dispLufsL = -70.0f, dispLufsR = -70.0f, dispGr = 0.0f;
    bool lastWasIdle = true;
    juce::String statusText { "READY/LISTEN" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FinalBossEditor)
};
