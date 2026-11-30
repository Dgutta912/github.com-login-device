#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>

#include "PluginProcessor.h"

//==============================================================================
/** Brand palette: black and red dominate (his identity); silver/white is
    used only for text, pointers and meter fill contrast. Same palette as
    the Gutta Radio Ready v2 face - the brand colours do not change. */
namespace ElementColours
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
}

//==============================================================================
/** Premium black/red look: metallic knobs with red value arcs and a
    tick ring, slim red linear faders, and pill toggle buttons. */
class ElementLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    ElementLookAndFeel();

    // Crown LEARN button state (Gutta's crown standard): the editor's
    // timer keeps this in step with the processor's learn status - true
    // once a learn pass has been applied, which is when the gold crown
    // turns red and black. Read by drawToggleButton for any button whose
    // component ID is "crownLearn".
    bool learnFinished = false;
    // Run #48 fix (BLUEPRINT §10 item 8): the preset's accent colour,
    // set by the editor alongside learnFinished. The LEARN crown's
    // centre jewel uses it while NOT learned (black-and-red still wins
    // once learned). Default gold = GUTTA Sweet Spot.
    juce::Colour presetAccent { 0xfff2c14e };
    // Run #48 fix: preset box pops — bold 13-14 pt gold text. The
    // ComboBox font comes from the LookAndFeel, so it is set here
    // (applies to the preset box and the A-B box alike).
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
/** Live EQ curve: combined magnitude response of the 3-band pre-EQ and
    the ELEMENT-scaled character curve, computed from the exact
    coefficient factories the processor uses. */
class ElementEqCurvePanel final : public juce::Component
{
public:
    explicit ElementEqCurvePanel (GuttaElementProcessor& p) : processor (p) {}
    void paint (juce::Graphics&) override;

    // Run #48 fix (BLUEPRINT §10 item 8): the EQ follows the preset.
    // The spectrum bars gradient becomes accent(top) -> gold(bottom)
    // and the EQ curve line becomes the accent colour. Called by the
    // editor on every preset change (picker + host-driven sync).
    void setPresetScheme (int presetIndex);

private:
    GuttaElementProcessor& processor;

    // Preset accent colour (default gold = GUTTA Sweet Spot).
    juce::Colour presetAccent { 0xfff2c14e };

    // Run #45: live spectrum display state, per instance. Used to be
    // file-scope globals in PluginEditor.cpp (the header was not in
    // the upload set); two open Element windows shared one set of bars.
    float spectrumDisplay[8] {};
    float spectrumPeak[8] {};
};

//==============================================================================
/** Stereo in/out peak meters. The input bars carry a marked target zone
    (-18 to -9 dBFS - feed it in that pocket); the output bars carry the
    target zone from -3 dB up to the -1.0 dBFS ceiling (red ceiling
    line). Below: per-band multiband GR bars (LOW / MID / HIGH) and the
    limiter GR readout. */
class ElementMeterPanel final : public juce::Component
{
public:
    explicit ElementMeterPanel (GuttaElementProcessor& p) : processor (p) {}
    void paint (juce::Graphics&) override;

private:
    GuttaElementProcessor& processor;
    float displayIn[2] { 0.0f, 0.0f };
    float displayOut[2] { 0.0f, 0.0f };
    float peakHoldOut[2] { 0.0f, 0.0f };
    float displayBandGr[3] { 0.0f, 0.0f, 0.0f };
    float displayLimiterGr = 0.0f;
};

//==============================================================================
/** Design-size content: the approved face, laid out and painted at the
    fixed design size (720 x 988). It never resizes itself; the editor
    below hosts it under an AffineTransform scale, so the look at design
    size is byte-for-byte the approved design and mouse handling works
    through the transform (JUCE maps events through component transforms). */
class GuttaElementContent final : public juce::Component,
                                  private juce::Timer
{
public:
    static constexpr int designWidth = 720;
    static constexpr int designHeight = 988;

    explicit GuttaElementContent (GuttaElementProcessor&);
    ~GuttaElementContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    GuttaElementProcessor& processor;
    ElementLookAndFeel lookAndFeel;

    juce::Slider elementSlider;
    juce::Slider lowSlider, midSlider, highSlider, limiterSlider;
    juce::Slider inputSlider, outputSlider;
    juce::Slider rideSlider, characterSlider; // Run #48: "the sauce" knobs
    juce::Label elementLabel, lowLabel, midLabel, highLabel, limiterLabel;
    juce::Label inputLabel, outputLabel;
    juce::Label rideLabel, characterLabel; // Run #48
    // Run #48 fix (BLUEPRINT §2/§10 item 2): little two-word down/up
    // sublabel under EVERY rotary knob, in small gold letters.
    juce::Label elementSubLabel, lowSubLabel, midSubLabel, highSubLabel,
                limiterSubLabel, inputSubLabel, outputSubLabel,
                rideSubLabel, characterSubLabel;
    juce::ToggleButton dynamicsButton { "DYNAMICS" };
    juce::ToggleButton bypassButton { "BYPASS" };

    // Run #47: GUTTA preset picker, in the PRESET strip at the BOTTOM
    // of the window (y860-896, gold-on-black, pops with a gold glow —
    // BLUEPRINT §10 items 3/4). It used to sit top-left; it was moved
    // down when the design grew 948 -> 988 so the footer strip could
    // shift down 40 px. lastAppliedPreset guards the onChange handler:
    // the attachment restoring the saved preset when the window
    // reopens must NOT re-apply the preset over knobs the user has
    // tweaked since - only a genuine new pick calls applyPreset.
    juce::ComboBox presetBox;
    juce::Label presetLabel;
    int lastAppliedPreset = 0;

    // Run #48 fix (BLUEPRINT §10 item 8): applies the preset's visual
    // scheme — EQ spectrum/curve accent, LEARN crown centre jewel,
    // header crown tint — without touching any parameter. Called from
    // the picker onChange and from the timerCallback host-driven sync.
    void applyPresetVisuals (int presetIndex);

    // Run #48: A-B compare box, in the PRESET strip at the BOTTOM
    // (y860-896), centre-right next to the preset box — BLUEPRINT §10
    // item 3 bottom row. lastAppliedAB guards the onChange handler the
    // same way lastAppliedPreset does: the attachment restoring the
    // saved A-B choice on window reopen must not re-apply anything.
    juce::ComboBox abBox;
    juce::Label abLabel;
    int lastAppliedAB = 0;

    // Learn (crown standard): crown toggle + live status line.
    juce::ToggleButton learnButton { "LEARN" };
    juce::Label learnLabel;
    juce::String lastLearnText;

    // Run #45: LEARN FINISHED pop state, per instance. Used to be
    // file-scope globals in PluginEditor.cpp (the header was not in
    // the upload set); two open Element windows shared one pop timer.
    int lastLearnStatus = 0;
    double learnPopUntilMs = 0.0;
    bool learnPopActive = false;

    ElementEqCurvePanel eqPanel;
    ElementMeterPanel meterPanel;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<SliderAttachment> elementAttachment, lowAttachment,
        midAttachment, highAttachment, limiterAttachment,
        inputAttachment, outputAttachment;
    std::unique_ptr<SliderAttachment> rideAttachment, characterAttachment; // Run #48
    std::unique_ptr<ButtonAttachment> dynamicsAttachment, bypassAttachment;
    std::unique_ptr<ButtonAttachment> learnAttachment;
    std::unique_ptr<ComboBoxAttachment> presetAttachment;
    std::unique_ptr<ComboBoxAttachment> abAttachment; // Run #48

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaElementContent)
};

//==============================================================================
/** Resizable editor shell. Hosts the design-size content scaled with an
    AffineTransform. Default size fits a 13-inch MacBook Air screen
    (1280 x 800): scale ~0.78, i.e. 562 x 771. Resize limits are
    50%-150% of design size, with the aspect ratio locked to the design
    so the approved layout is never distorted. */
class GuttaElementEditor final : public juce::AudioProcessorEditor
{
public:
    explicit GuttaElementEditor (GuttaElementProcessor&);

    void resized() override;

private:
    GuttaElementContent content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaElementEditor)
};
