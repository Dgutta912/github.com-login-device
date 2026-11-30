#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>

#include "PluginProcessor.h"

//==============================================================================
/** Brand palette: black and red dominate (his identity); silver/white is
    used only for text, pointers and meter fill contrast. */
namespace RadioReadyColours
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
class RadioReadyLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    RadioReadyLookAndFeel();

    // Crown LEARN button state (Gutta's crown standard): the editor's
    // timer keeps this in step with the processor's learn status - true
    // once a learn pass has been applied, which is when the gold crown
    // turns red and black. Read by drawToggleButton for any button whose
    // component ID is "crownLearn" (LEARN TRACK) or "crownListen"
    // (LISTEN) - both share the one crown drawing, so the band reads
    // LEARN on both; the LISTEN button's own text rides beside it.
    bool learnFinished = false;
    // BLUEPRINT §5: preset accent colour — the LEARN crown's centre
    // jewel uses this while NOT learned (black-and-red still wins once
    // learned). Set by the editor alongside learnFinished whenever the
    // preset changes (see applyPresetVisuals); passed into
    // crownlearn::drawCrownButton.
    juce::Colour presetAccent { 0xfff2c14e };
    juce::Font getComboBoxFont (juce::ComboBox& box) override;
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
/** Live EQ curve: the combined magnitude response of the Clean stage
    (35 Hz high-pass + 300 Hz mud cut) and the Air stage (4 kHz presence +
    10 kHz high shelf), computed from the exact coefficient factories the
    processor uses, with the effective (knob + Listen auto) values. */
class EqCurvePanel final : public juce::Component
{
public:
    explicit EqCurvePanel (RadioReadyProcessor& p) : processor (p) {}
    void paint (juce::Graphics&) override;
    // BLUEPRINT §5: preset colour scheme — the spectrum bars gradient
    // becomes accent (top) -> gold (bottom) and the EQ curve line
    // becomes the accent colour. Called by the editor on every preset
    // change (user pick, host-driven change, and on open).
    void setPresetScheme (int presetIndex);

private:
    RadioReadyProcessor& processor;
    juce::Colour presetAccent { 0xfff2c14e };
    // Live spectrum display state (Run #42): per-paint smoothed bar
    // heights and peak-hold caps. The levels themselves come from the
    // processor's real FFT of the input - never a canned animation.
    float spectrumDisplay[8] {};
    float spectrumPeak[8] {};
};

//==============================================================================
/** Stereo in/out peak meters. The output bars carry a shaded target zone
    from -3 dB up to the -1.0 dBFS ceiling (red ceiling line), peak-hold
    markers, a numeric output-peak readout and a gain-reduction bar. */
class MeterPanel final : public juce::Component
{
public:
    explicit MeterPanel (RadioReadyProcessor& p) : processor (p) {}
    void paint (juce::Graphics&) override;

private:
    RadioReadyProcessor& processor;
    float displayIn[2] { 0.0f, 0.0f };
    float displayOut[2] { 0.0f, 0.0f };
    float peakHoldOut[2] { 0.0f, 0.0f };
    float displayGr = 0.0f;
};

//==============================================================================
/** Pocket (vocal groove) activity readout with host tempo. */
class PocketPanel final : public juce::Component
{
public:
    explicit PocketPanel (RadioReadyProcessor& p) : processor (p) {}
    void paint (juce::Graphics&) override;

private:
    RadioReadyProcessor& processor;
    float displayActivity = 0.0f;
};

//==============================================================================
class RadioReadyEditor final : public juce::AudioProcessorEditor,
                               private juce::Timer
{
public:
    // Approved design size. The whole UI is laid out and painted at this
    // size inside a content component; the editor window itself is
    // resizable and simply scales that content (see resized()), so the
    // approved look is pixel-identical at design size at any scale.
    // Run #29: near-square, Element-like shape (was a long wide rectangle).
    static constexpr int designWidth = 800;
    static constexpr int designHeight = 860;

    explicit RadioReadyEditor (RadioReadyProcessor&);
    ~RadioReadyEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Called by the scaled content component (its paint / resized run in
    // unscaled design coordinates).
    void paintContent (juce::Graphics&);
    void layoutContent();

private:
    void timerCallback() override;

    // BLUEPRINT §5: apply the preset colour scheme to the whole face —
    // EQ panel spectrum/curve (EqCurvePanel::setPresetScheme) and the
    // LEARN crown centre jewel (lookAndFeel.presetAccent). The gold
    // frame stays gold. Called from presetBox.onChange, from the
    // timerCallback host-driven sync, and once on open.
    void applyPresetVisuals (int presetIndex);

    // Design-size content holder: every control lives inside this
    // component at design coordinates, and the editor applies an
    // AffineTransform scale to it. JUCE maps mouse events back through
    // component transforms, so all controls stay fully interactive.
    struct ContentComponent final : public juce::Component
    {
        RadioReadyEditor* owner = nullptr;
        void paint (juce::Graphics& g) override;
        void resized() override;
    };

    RadioReadyProcessor& processor;
    RadioReadyLookAndFeel lookAndFeel;
    ContentComponent content;

    juce::Slider cleanSlider, punchSlider, airSlider, pocketSlider, loudSlider;
    juce::Slider inputSlider, outputSlider;
    juce::Label cleanLabel, punchLabel, airLabel, pocketLabel, loudLabel;
    juce::Label inputLabel, outputLabel;
    // BLUEPRINT §2: little two-word down/up sublabel under EVERY knob
    // and EVERY trim slider (small gold letters). Created in
    // setupKnob / setupTrim, laid out in layoutContent().
    juce::Label cleanSubLabel, punchSubLabel, airSubLabel, pocketSubLabel, loudSubLabel;
    juce::Label inputSubLabel, outputSubLabel;
    juce::ToggleButton bypassButton { "BYPASS" };

    // Run #48: Gain Ride + Character trims, and the A-B button.
    // ride/character are plain slider attachments. abButton has NO
    // attachment (ab is a Choice parameter, not a bool) - its onClick
    // flips the "ab" parameter and calls processor.applyAB, and the
    // editor timer keeps its toggle state and text in step with the
    // parameter (see PluginEditor.cpp), including after reload.
    juce::Slider rideSlider, characterSlider;
    juce::Label rideLabel, characterLabel;
    juce::Label rideSubLabel, characterSubLabel;
    juce::ToggleButton abButton { "A/B: A" };

    // Listen (Auto) mode controls
    juce::ToggleButton listenButton { "LISTEN - AUTO" };
    juce::Label listenIndicator;
    juce::Label readoutLabel;
    juce::String lastReadoutText;

    // Learn Track controls: arm toggle, loudness target selector, status.
    juce::ToggleButton learnButton { "LEARN TRACK" };
    juce::ComboBox learnTargetBox;
    juce::Label learnTargetLabel;
    juce::Label learnLabel;
    juce::String lastLearnText;

    // Run #47: GUTTA preset picker (bottom LEARN row, gold-on-black,
    // pops with a gold glow halo — see paintContent). lastAppliedPreset
    // guards the onChange handler: the attachment restores the saved
    // preset when the window reopens, and that restore must NOT
    // re-apply the preset over knobs the user has tweaked since - only
    // a genuine new pick calls applyPreset. The timerCallback also
    // watches the `preset` parameter itself, so host-driven preset
    // changes apply too (see applyPresetVisuals).
    juce::ComboBox presetBox;
    juce::Label presetLabel;
    int lastAppliedPreset = 0;

    // Run #33: LEARN progress pop. lastLearnStatus tracks the flip
    // 1 -> 2; learnFinishedPopUntilMs is when the "LEARNED! FINISHED"
    // banner stops showing (3 s after the pass lands).
    int lastLearnStatus = 0;
    double learnFinishedPopUntilMs = 0.0;
    bool learnPopActive = false;

    EqCurvePanel eqPanel;
    MeterPanel meterPanel;
    PocketPanel pocketPanel;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<SliderAttachment> cleanAttachment, punchAttachment,
        airAttachment, pocketAttachment, loudAttachment,
        inputAttachment, outputAttachment;
    // Run #48: Gain Ride + Character attachments (abButton has none -
    // see the abButton comment above).
    std::unique_ptr<SliderAttachment> rideAttachment, characterAttachment;
    std::unique_ptr<ButtonAttachment> bypassAttachment;
    std::unique_ptr<ButtonAttachment> listenAttachment;
    std::unique_ptr<ButtonAttachment> learnAttachment;
    std::unique_ptr<ComboBoxAttachment> learnTargetAttachment;
    std::unique_ptr<ComboBoxAttachment> presetAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RadioReadyEditor)
};
