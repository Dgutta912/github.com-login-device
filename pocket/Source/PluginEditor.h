#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

//==============================================================================
/** GUTTA POCKET look and feel: dark metallic knobs with a coloured
    value arc (accent colour carried in the slider's properties),
    chunky slider thumbs, and the amber LISTEN button. Everything is
    drawn from code - the baked face carries furniture only. */
class PocketLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    PocketLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool shouldDrawButtonAsHighlighted,
                           bool shouldDrawButtonAsDown) override;
};

//==============================================================================
/** The live meter: grey beat bars, cyan vocal curve, amber carve
    fill - drawn only inside its own bounds (the plot box). */
class PocketMeter final : public juce::Component
{
public:
    explicit PocketMeter (PocketProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;

private:
    PocketProcessor& proc;
    float specAt (bool vocal, float freqHz) const noexcept;
    float duckAt (float freqHz) const noexcept;
};

//==============================================================================
/** The header sidechain selector: "Sidechain: BEAT BUS" plate.
    Clicking cycles the choice parameter. */
class PocketSidechainBox final : public juce::Component
{
public:
    explicit PocketSidechainBox (PocketProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    int currentIndex() const noexcept;

private:
    PocketProcessor& proc;
    int lastIndex = -1;
public:
    int pollIndex() noexcept
    {
        const int i = currentIndex();
        const bool changed = i != lastIndex;
        lastIndex = i;
        return changed ? i : -1;
    }
};

//==============================================================================
class PocketContent final : public juce::Component,
                            private juce::Timer
{
public:
    explicit PocketContent (PocketProcessor& p);
    ~PocketContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::Rectangle<int> scaled (juce::Rectangle<int> designRect) const noexcept;
    float scale() const noexcept { return (float) getWidth() / 1100.0f; }

    PocketProcessor& proc;
    PocketLookAndFeel lookAndFeel;
    juce::Image faceImage;

    PocketMeter meter;
    PocketSidechainBox sidechainBox;
    juce::Slider pocketSlider, carveSlider, glueSlider;
    juce::Slider airSlider, demudSlider, spaceSlider, focusSlider;
    juce::ToggleButton listenButton;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAttachment> pocketAttachment, carveAttachment, glueAttachment,
                                      airAttachment, demudAttachment, spaceAttachment,
                                      focusAttachment;
    std::unique_ptr<ButtonAttachment> listenAttachment;

    int lastLearnStatus = -1;
    float lastKnobShown[3] { -1.0f, -1.0f, -1.0f };
    float lastFocusShown = -1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PocketContent)
};

//==============================================================================
class PocketEditor final : public juce::AudioProcessorEditor
{
public:
    explicit PocketEditor (PocketProcessor& p);
    void paint (juce::Graphics&) override {}
    void resized() override;

private:
    PocketContent content;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PocketEditor)
};
