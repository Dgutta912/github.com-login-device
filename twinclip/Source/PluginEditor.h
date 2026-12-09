#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

//==============================================================================
/** Poster-face look and feel: jeweled gold rotary knobs drawn live
    over the clean plate's empty seats (big CLIP knobs get the gem
    ring, the small bottom knobs a plain gold ring). The value arc
    burns clip-heat orange. */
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

    // The preset box is a REAL ComboBox (fix round 4, method
    // change ordered by Gutta: "try different stuff"). These
    // overrides dress it as the approved gold plaque - warm-black
    // body, double gold border, PRESET caption, gold name - but
    // it is a standard control in its own bounds, so it can
    // never paint over a neighbouring label again.
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
};

//==============================================================================
/** The LEARN crown: the printed jeweled crown on the plate IS the
    button. This component is transparent and only paints the state
    glow over it - a soft gold halo while idle-learned, pulsing while
    learning. Clicking toggles the learn parameter through the APVTS
    route, exactly like the old drawn crown did. */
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
/** The preset box: a real juce::ComboBox (fix round 4 method
    change), dressed by TwinClipLookAndFeel as the approved gold
    plaque and seated at design x 364..596, y 562..613 - its own
    bounds, clear under the printed DRIVE / MIX / OUTPUT labels
    (glyphs at design y 548..556) and over the plate's unfinished
    printed box. Selecting an item applies the preset through
    the processor; the editor's timer keeps the selection in
    sync when a preset changes any other way (state restore). */

//==============================================================================
/** BYPASS plate: transparent over the printed plate; paints a hot
    edge glow while bypass is engaged. Toggles the bypass parameter
    through the APVTS route. */
class BypassPlate final : public juce::Component
{
public:
    explicit BypassPlate (TwinClipProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool isOn() const;

private:
    TwinClipProcessor& proc;
};

//==============================================================================
/** A-B plate: transparent over the printed plate; a gold edge glow
    plus a lit A / B marker shows which snapshot is live. */
class ABPlate final : public juce::Component
{
public:
    explicit ABPlate (TwinClipProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    TwinClipProcessor& proc;
};

//==============================================================================
/** One segmented meter for the right rail (LUFS or TRUE PEAK),
    drawn live inside the plate's cleaned meter window. */
class MeterBar final : public juce::Component
{
public:
    enum class Kind { lufs, peak };
    MeterBar (TwinClipProcessor& p, Kind k) : proc (p), kind (k) {}
    void paint (juce::Graphics&) override;

private:
    TwinClipProcessor& proc;
    Kind kind;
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
    float scale() const noexcept { return (float) getWidth() / 960.0f; }
    juce::Rectangle<int> scaled (juce::Rectangle<int> designRect) const noexcept;

    TwinClipProcessor& proc;
    TwinClipLookAndFeel lookAndFeel;
    juce::Image faceImage;

    CrownButton crownButton;
    juce::ComboBox presetCombo;
    BypassPlate bypassPlate;
    ABPlate abPlate;
    MeterBar lufsMeter, peakMeter;
    juce::Slider driveSlider, clip1Slider, clip2Slider, mixSlider, outputSlider;
    juce::Label driveValue, clip1Value, clip2Value, mixValue, outputValue;
    juce::Label clip1Name, clip2Name, clip1Sub, clip2Sub;
    juce::Label statusLabel;
    juce::Label inLufsLabel, outLufsLabel, peakLabel, clipLabel;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SliderAttachment> driveAttachment, clip1Attachment, clip2Attachment,
                                      mixAttachment, outputAttachment;

    int lastLearnStatus = -1;
    int lastPreset = -1;
    bool lastShowingB = false;
    bool lastBypass = false;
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
