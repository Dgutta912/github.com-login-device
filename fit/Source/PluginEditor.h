#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

//==============================================================================
/** Simple clean look and feel: dark knobs with a gold pointer and
    value arc. No artwork - the family rule for the workshop builds:
    "it don't have to be that fancy, just need to work." */
class FitLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    FitLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;
};

//==============================================================================
/** The LEARN crown: a simple gold crown drawn from a path, INSIDE
    the frame, fully visible, with LEARN written under it. Gold while
    idle, pulsing while learning, lit steady once learned. Clicking
    toggles the learn parameter through the APVTS route. */
class CrownButton final : public juce::Component
{
public:
    explicit CrownButton (FitProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void setPulsePhase (float p) noexcept { pulse = p; }

private:
    FitProcessor& proc;
    float pulse = 0.0f;
};

//==============================================================================
/** The live display: grey BEAT band levels, gold VOCAL band levels,
    and the resulting EQ curve (the four biquads' combined response
    at the current effective gains), like the design poster. */
class SpectrumView final : public juce::Component
{
public:
    explicit SpectrumView (FitProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;

private:
    FitProcessor& proc;
};

//==============================================================================
/** The preset box: raised dark plate, gold border, preset name in
    the middle. Click the left third for the previous preset, the
    rest for the next. */
class PresetBox final : public juce::Component
{
public:
    explicit PresetBox (FitProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    FitProcessor& proc;
};

//==============================================================================
class FitContent final : public juce::Component,
                         private juce::Timer
{
public:
    explicit FitContent (FitProcessor& p);
    ~FitContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    float scale() const noexcept { return (float) getWidth() / 960.0f; }
    juce::Rectangle<int> scaled (juce::Rectangle<int> designRect) const noexcept;

    FitProcessor& proc;
    FitLookAndFeel lookAndFeel;

    CrownButton crownButton;
    PresetBox presetBox;
    SpectrumView spectrum;
    juce::Slider lowSlider, lowmidSlider, presenceSlider, airSlider, fitSlider;
    juce::Label lowLabel, lowmidLabel, presenceLabel, airLabel, fitLabel;
    juce::Label titleLabel, subLabel, statusLabel, hintLabel;
    juce::Label beatLabel, vocalLabel, outLabel, trimLabel;
    juce::TextButton abButton;
    juce::ToggleButton bypassButton;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAttachment> lowAttachment, lowmidAttachment, presenceAttachment,
                                      airAttachment, fitAttachment;
    std::unique_ptr<ButtonAttachment> bypassAttachment;

    int lastLearnStatus = -1;
    int lastPreset = -1;
    bool lastShowingB = false;
    int tick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FitContent)
};

//==============================================================================
class FitEditor final : public juce::AudioProcessorEditor
{
public:
    explicit FitEditor (FitProcessor& p);
    void paint (juce::Graphics&) override {}
    void resized() override;

private:
    FitContent content;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FitEditor)
};
