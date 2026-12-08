#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

//==============================================================================
/** Simple clean look and feel: dark knobs with a gold pointer and
    value arc. No artwork - Gutta's order for this one: "it don't
    have to be that fancy, just need to work." */
class TwinClipLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    TwinClipLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
};

//==============================================================================
/** The LEARN crown: a simple gold crown drawn from a path, with
    LEARN written under it. Gold while idle, pulsing while learning,
    lit steady once learned. Clicking toggles the learn parameter
    through the APVTS route. */
class CrownButton final : public juce::Component
{
public:
    explicit CrownButton (TwinClipProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void setPulsePhase (float p) noexcept { pulse = p; }

private:
    TwinClipProcessor& proc;
    float pulse = 0.0f;
};

//==============================================================================
/** The preset box: raised dark plate, gold border, preset name in
    the middle. Click the left third for the previous preset, the
    rest for the next. */
class PresetBox final : public juce::Component
{
public:
    explicit PresetBox (TwinClipProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    TwinClipProcessor& proc;
};

//==============================================================================
class TwinClipContent final : public juce::Component,
                              private juce::Timer
{
public:
    explicit TwinClipContent (TwinClipProcessor& p);
    ~TwinClipContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    float scale() const noexcept { return (float) getWidth() / 900.0f; }
    juce::Rectangle<int> scaled (juce::Rectangle<int> designRect) const noexcept;

    TwinClipProcessor& proc;
    TwinClipLookAndFeel lookAndFeel;

    CrownButton crownButton;
    PresetBox presetBox;
    juce::Slider driveSlider, clip1Slider, clip2Slider, mixSlider, outputSlider;
    juce::Label driveLabel, clip1Label, clip2Label, mixLabel, outputLabel, ceilingLabel;
    juce::Label titleLabel, subLabel, statusLabel;
    juce::Label inLufsLabel, outLufsLabel, peakLabel, clipLabel;
    juce::TextButton abButton;
    juce::ToggleButton bypassButton;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAttachment> driveAttachment, clip1Attachment, clip2Attachment,
                                      mixAttachment, outputAttachment;
    std::unique_ptr<ButtonAttachment> bypassAttachment;

    int lastLearnStatus = -1;
    int lastPreset = -1;
    bool lastShowingB = false;
    int tick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TwinClipContent)
};

//==============================================================================
class TwinClipEditor final : public juce::AudioProcessorEditor
{
public:
    explicit TwinClipEditor (TwinClipProcessor& p);
    void paint (juce::Graphics&) override {}
    void resized() override;

private:
    TwinClipContent content;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TwinClipEditor)
};
