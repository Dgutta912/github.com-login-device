#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

//==============================================================================
/** Poster-face look and feel: black jeweled knobs (red gem ring,
    gold pointer, gold value arc; the FIT knob runs bigger with a
    red glow and red arc), plate-style BYPASS toggle and A-B button
    drawn over the poster's empty plates. */
class FitLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    FitLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool shouldDrawButtonAsHighlighted,
                           bool shouldDrawButtonAsDown) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&,
                               const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&,
                         bool shouldDrawButtonAsHighlighted,
                         bool shouldDrawButtonAsDown) override;
    // Fix round 3 (edge audit): JUCE's stock corner grip paints
    // grey diagonal stripes over the poster's bottom-right corner.
    // The grip component stays alive and draggable - it just
    // paints nothing, so the corner of the face stays clean.
    void drawCornerResizer (juce::Graphics&, int, int, bool, bool) override {}
};

//==============================================================================
/** The LEARN crown: the crown itself is printed on the face plate,
    INSIDE the frame, fully visible. This is a transparent click
    layer over it (the Throne pattern) that only paints the LEARN
    state as a glow - pulsing gold while learning, steady red-gold
    once learned, dim red when LEARN aborted. Clicking toggles the
    learn parameter through the APVTS route. */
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
/** The live display, drawn over the poster's spectrum window:
    BEAT and VOCAL as smooth FILLED spectrum shapes (Pocket /
    Phil Speiser standard - fix round 2), the EQ carve as one
    smooth gold curve with a translucent fill under it, a glow,
    and round node handles at the band centres, plus the live
    BEAT / VOCAL / OUT / TRIM readouts along the bottom. A
    functional surface, not decoration - it reads the processor's
    measured spectrum every repaint. */
class SpectrumView final : public juce::Component
{
public:
    explicit SpectrumView (FitProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;

private:
    FitProcessor& proc;
};

//==============================================================================
/** The preset box: drawn over the poster's red-glowing preset
    plate - translucent dark fill, red glow border, preset name in
    gold. Click the left third for the previous preset, the rest
    for the next. */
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
    juce::Image faceImage;

    CrownButton crownButton;
    PresetBox presetBox;
    SpectrumView spectrum;
    juce::Slider lowSlider, lowmidSlider, presenceSlider, airSlider, fitSlider;
    juce::Label statusLabel, hintLabel;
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
    ~FitEditor() override;
    void paint (juce::Graphics&) override {}
    void resized() override;

private:
    // The editor-level look and feel exists for ONE reason (fix
    // round 3): the bottom-right corner resizer is a child of the
    // EDITOR, not of FitContent, so it paints with the editor's
    // look and feel. Setting FitLookAndFeel here is what makes
    // the invisible-grip rule in drawCornerResizer reach it.
    FitLookAndFeel lookAndFeel;
    FitContent content;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FitEditor)
};
