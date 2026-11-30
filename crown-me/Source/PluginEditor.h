#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>

#include "PluginProcessor.h"

//==============================================================================
/** Brand palette: black and red dominate (his identity); gold is the
    royal accent. Same palette family as the other DGUTTA plugins - the
    brand colours do not change. */
namespace CrownMeColours
{
    inline const juce::Colour background { 0xff0a0a0c };
    inline const juce::Colour panel      { 0xff141418 };
    inline const juce::Colour panelLight { 0xff1d1d23 };
    inline const juce::Colour panelEdge  { 0xff30303a };
    inline const juce::Colour gridLine   { 0xff232329 };
    inline const juce::Colour red        { 0xffe01e26 };
    inline const juce::Colour darkRed    { 0xff8f1218 };
    inline const juce::Colour textMain   { 0xfff5f1e6 };
    inline const juce::Colour textDim    { 0xff9a9aa3 };
    inline const juce::Colour gold       { 0xfff2c14e };
}

//==============================================================================
/** Jeweled rotary knobs with the gold pill number ALWAYS visible above
    each knob (chassis LookAndFeel, copied from Gutta Element Run 48),
    slim linear sliders, pill toggles, and the crown LEARN button drawn
    by the shared crownlearn namespace for any toggle whose component
    ID is "crownLearn". */
class CrownMeLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    CrownMeLookAndFeel();

    // Crown LEARN state: true once a learn pass has been applied, which
    // is when the gold crown turns red and black.
    bool learnFinished = false;
    // The preset's accent colour: the LEARN crown's centre jewel uses
    // it while NOT learned (black-and-red still wins once learned).
    juce::Colour presetAccent { 0xfff2c14e };
    // Preset box pops: bold 14 pt gold text (chassis pattern).
    juce::Font getComboBoxFont (juce::ComboBox&) override;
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
/** Bottom-left live spectrum / EQ panel: 8 glowing bars from the
    processor's IIR analysis bank (accent -> gold gradient, preset
    scheme), a smooth gold EQ curve from the static-knob coefficient
    factories, plus IN / OUT peak and limiter / glue GR readouts. */
class CrownMeEqPanel final : public juce::Component
{
public:
    explicit CrownMeEqPanel (CrownMeProcessor& p) : processor (p) {}
    void paint (juce::Graphics&) override;

    // The spectrum accent + curve follow the preset scheme.
    void setPresetScheme (int presetIndex);

private:
    CrownMeProcessor& processor;
    juce::Colour presetAccent { 0xfff2c14e };
    float spectrumDisplay[8] {};
    float spectrumPeak[8] {};
    float displayIn = 0.0f, displayOut = 0.0f;
};

//==============================================================================
/** Design-size content: the framed royal face at 960 x 880. It never
    resizes itself; the editor shell hosts it under an AffineTransform
    scale (chassis pattern). */
class CrownMeContent final : public juce::Component,
                             private juce::Timer
{
public:
    static constexpr int designWidth = 960;
    static constexpr int designHeight = 880;

    explicit CrownMeContent (CrownMeProcessor&);
    ~CrownMeContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void applyPresetVisuals (int presetIndex);

    CrownMeProcessor& processor;
    CrownMeLookAndFeel lookAndFeel;

    // ONE row of 12 knobs.
    juce::Slider inputSlider, cleanSlider, pocketSlider, vocalSlider,
                 elementSlider, glueSlider, airSlider, widthSlider,
                 characterSlider, rideSlider, limitSlider, outputSlider;
    juce::Label inputLabel, cleanLabel, pocketLabel, vocalLabel,
                elementLabel, glueLabel, airLabel, widthLabel,
                characterLabel, rideLabel, limitLabel, outputLabel;
    // Exact two-word down/up sublabels in small gold (blueprint rule).
    juce::Label inputSubLabel, cleanSubLabel, pocketSubLabel, vocalSubLabel,
                elementSubLabel, glueSubLabel, airSubLabel, widthSubLabel,
                characterSubLabel, rideSubLabel, limitSubLabel, outputSubLabel;

    CrownMeEqPanel eqPanel;

    // Bottom row: preset centre (popping gold box), A-B centre-right,
    // crown LEARN bottom-right with its status label.
    juce::ComboBox presetBox;
    juce::Label presetLabel;
    int lastAppliedPreset = 0;

    juce::ComboBox abBox;
    juce::Label abLabel;
    int lastAppliedAB = 0;

    juce::ToggleButton learnButton { "LEARN" };
    juce::Label learnLabel;
    juce::String lastLearnText;

    juce::ToggleButton bypassButton { "BYPASS" };

    int lastLearnStatus = 0;
    double learnPopUntilMs = 0.0;
    bool learnPopActive = false;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<SliderAttachment> inputAttachment, cleanAttachment,
        pocketAttachment, vocalAttachment, elementAttachment, glueAttachment,
        airAttachment, widthAttachment, characterAttachment, rideAttachment,
        limitAttachment, outputAttachment;
    std::unique_ptr<ButtonAttachment> learnAttachment, bypassAttachment;
    std::unique_ptr<ComboBoxAttachment> presetAttachment, abAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrownMeContent)
};

//==============================================================================
/** Resizable editor shell (chassis pattern): design-size content scaled
    with an AffineTransform, 50%-150% of design size, aspect locked.
    Default scale ~0.72 (691 x 634) fits a 1280 x 800 screen. */
class CrownMeEditor final : public juce::AudioProcessorEditor
{
public:
    explicit CrownMeEditor (CrownMeProcessor&);

    void resized() override;

private:
    CrownMeContent content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrownMeEditor)
};
