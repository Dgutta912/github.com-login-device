#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>

#include "PluginProcessor.h"

//==============================================================================
/** Brand palette: black and red dominate (his identity); gold is the
    royal tie across every preset scheme. Same palette as the family -
    the brand colours do not change. */
namespace MagicMicColours
{
    inline const juce::Colour background { 0xff0a0a0c };
    inline const juce::Colour panel      { 0xff141418 };
    inline const juce::Colour panelLight { 0xff1d1d23 };
    inline const juce::Colour panelEdge  { 0xff30303a };
    inline const juce::Colour gridLine   { 0xff232329 };
    inline const juce::Colour red        { 0xffe01e26 };
    inline const juce::Colour darkRed    { 0xff8f1218 };
    inline const juce::Colour gold       { 0xfff2c14e };
    inline const juce::Colour textMain   { 0xfff5f1e6 };
    inline const juce::Colour textDim    { 0xff9a9aa3 };
}

//==============================================================================
/** Family look and feel (house chassis): the artwork's own jeweled
    knob sprites (AssetData.h) with the gold pill number ALWAYS
    visible above, pill toggles, and the crown LEARN button - the
    jeweled crown asset extracted from the approved artwork, drawn
    over its stage plate with only its state ring painted around it.
    No vector-drawn crown or knob faces anywhere. */
class MagicMicLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    MagicMicLookAndFeel();

    // Crown LEARN button state (Gutta's crown standard): the editor's
    // timer keeps this in step with the processor's learn status - true
    // once a learn pass has been applied, which is when the gold crown
    // turns the colour of the current preset's microphone (red and
    // black on Trap King). Read by drawToggleButton for any button whose
    // component ID is "crownLearn".
    bool learnFinished = false;
    // The preset's accent colour (house Run #48 pattern): the LEARN
    // crown's centre jewel uses it while NOT learned (black-and-red
    // still wins once learned). Default gold = GUTTA Sweet Spot.
    juce::Colour presetAccent { 0xfff2c14e };
    // The current preset index (0-4), kept in step with presetAccent by
    // applyPresetVisuals: drawRotarySlider reads the mic scheme for it
    // so the knob gems take the preset colour too (blueprint: mic +
    // knobs + EQ change colour together). Default 0 = Sweet Spot.
    int presetIndex = 0;
    // Combo boxes (model / reverb preset / delay preset) get bold
    // 14 pt gold-on-black. The GUTTA preset picker is NOT a combo
    // box any more - it is the fully custom-painted MagicMicPresetBox
    // below (v5 fix: the ComboBox + drawComboBox path rendered as a
    // washed-out blank gold-white rectangle in Gutta's LUNA - see
    // MagicMicPresetBox).
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    // Popup menus match the preset box: dark face, gold serif.
    juce::Font getPopupMenuFont() override;
    // The A-B compare buttons (component ID "abButton") get the
    // family's gold outline over their face colour (gold when
    // selected, dark when not - TextButton resolves the colour from
    // the toggle state). Every other button keeps the stock V4
    // drawing.
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;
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
/** Live spectrum / EQ panel (bottom-LEFT of the face): the design's
    EQ look - a row of gold vertical spectrum bars whose heights
    follow one smooth curve interpolated from the processor's real
    IIR analysis bank (8 bands), with a glowing gold curve line drawn
    over the bars and peak-hold caps on the band centres. The accent
    follows the preset scheme, so the EQ always matches the mic in
    the window. */
class MagicMicSpectrumPanel final : public juce::Component
{
public:
    explicit MagicMicSpectrumPanel (MagicMicProcessor& p) : processor (p) {}
    void paint (juce::Graphics&) override;

    // The EQ follows the preset (house Run #48 pattern).
    void setPresetScheme (int presetIndex);

private:
    MagicMicProcessor& processor;
    juce::Colour presetAccent { 0xfff2c14e };
    float spectrumDisplay[8] {};
    float spectrumPeak[8] {};
};

//==============================================================================
/** The GUTTA preset box (bottom centre): a fully custom-painted
    component, NOT a stock ComboBox (the Element pass-3 pattern).

    WHY (v5 fix, Gutta's LUNA photo 2026-12-03): the v4 box was a
    juce::ComboBox with componentID "presetBox", a custom
    LookAndFeel::drawComboBox painting the ornate black face, and the
    combo's internal Label child made transparent so it would not
    double-print. In our offscreen harness that rendered perfectly -
    but in his real LUNA session (a RESTORED session state) the same
    box painted as a washed-out WHITE/YELLOW BLANK rectangle: the
    crown at its top centre showed, so drawComboBox started, but the
    black face and the gold script never appeared. A stock ComboBox
    has too many state-dependent paint paths (its internal Label
    child painting the text with the box's background colour, focus /
    state-restore repaints, host scaling) for a fully custom face to
    survive every host state. This component has exactly ONE paint
    path, driven only by currentIndex: the ornate near-black box, a
    small gold crown on top, "GUTTA" in gold serif caps, the preset
    name in big elegant gold script - identical in every state
    (fresh, restored, any preset, any size). Clicking opens a
    PopupMenu with the five blueprint preset names; the selection
    drives the SAME "preset" APVTS parameter through the gesture
    route a host uses, with the same single-apply guard as before. */
class MagicMicPresetBox final : public juce::Component
{
public:
    void setCurrentIndex (int idx)
    {
        const int clamped = juce::jlimit (0, 4, idx);
        if (clamped != currentIndex) { currentIndex = clamped; repaint(); }
    }
    int getCurrentIndex() const noexcept { return currentIndex; }

    std::function<void (int)> onSelect;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { hovered = true;  repaint(); }
    void mouseExit  (const juce::MouseEvent&) override { hovered = false; repaint(); }

private:
    int currentIndex = 0;
    bool hovered = false;
};

//==============================================================================
/** Design-size content: the approved framed royal face at the fixed
    design size (1200 x 800 - the exact aspect of Gutta's approved
    face artwork, which is painted as the background; the real controls
    overlay it). It never resizes itself; the editor below hosts it
    under an AffineTransform scale (house chassis pattern), so the
    look at design size is the approved design and mouse handling
    works through the transform. */
class MagicMicContent final : public juce::Component,
                              private juce::Timer
{
public:
    static constexpr int designWidth = 1200;
    static constexpr int designHeight = 800;

    explicit MagicMicContent (MagicMicProcessor&);
    ~MagicMicContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    // Applies the preset's visual scheme - spectrum accent, LEARN crown
    // centre jewel, knob gems - without touching any parameter. The mic in the
    // window is drawn in paint() straight from the preset parameter, so
    // it can never drift from the picker.
    void applyPresetVisuals (int presetIndex);

    // A3 guard (diagnosis follow-up): snapshotKnobState records every
    // parameter applyPreset writes; knobStateChangedSinceSnapshot
    // reports whether any of them moved since the last timer tick. A
    // state restore landing AFTER this editor was created changes the
    // preset parameter AND those parameters in the same instant, while
    // a genuine host preset change moves the preset parameter alone -
    // timerCallback uses the difference so a late restore updates the
    // preset box display without factory values being re-applied over
    // the restored knobs.
    void snapshotKnobState();
    bool knobStateChangedSinceSnapshot() const;

    // A-B compare buttons: updateABButtons keeps the two toggles'
    // pressed state in step with the given index (0 = A, 1 = B); the
    // gold/dark colouring follows from the toggle state via the
    // colours set in the constructor. selectAB is the click path: it
    // sets the "ab" parameter with gesture semantics, then runs the
    // guarded applyAB exactly as the old ComboBox onChange did.
    void updateABButtons (int index);
    void selectAB (int index);

    MagicMicProcessor& processor;
    MagicMicLookAndFeel lookAndFeel;

    // The five approved preset faces (base64 artwork in FaceData.h):
    // faceImages[preset] is painted full-bleed behind the controls, so
    // the shipped face IS Gutta's approved design - gold frame, crown
    // on top, big mic, printed knob row / EQ / preset box / crown -
    // with the real controls overlaid on the matching printed parts.
    juce::Image faceImages[5];

    // ONE row of 12 knobs, blueprint order.
    juce::Slider driveSlider, bodySlider, airSlider, deessSlider,
                 inputSlider, outputSlider, mixSlider, reverbSlider,
                 delaySlider, characterSlider, rideSlider, memorySlider;
    juce::Label driveLabel, bodyLabel, airLabel, deessLabel,
                inputLabel, outputLabel, mixLabel, reverbLabel,
                delayLabel, characterLabel, rideLabel, memoryLabel;
    // Little two-word down/up sublabel under EVERY knob, small gold.
    juce::Label driveSubLabel, bodySubLabel, airSubLabel, deessSubLabel,
                inputSubLabel, outputSubLabel, mixSubLabel, reverbSubLabel,
                delaySubLabel, characterSubLabel, rideSubLabel, memorySubLabel;

    // MIC + SPACE strip: model / reverb preset / delay preset combos.
    juce::ComboBox modelBox, reverbPresetBox, delayPresetBox;
    juce::Label modelStripLabel, reverbStripLabel, delayStripLabel;
    // Model name label under the mic window.
    juce::Label modelLabel;

    juce::ToggleButton bypassButton { "BYPASS" };

    // GUTTA preset picker in the popping gold box (bottom centre) and
    // the A-B compare buttons (bottom centre-right, two toggles in a
    // radio group per the approved design). The guards keep a reopen
    // restore from re-applying a saved choice over knobs the user has
    // tweaked since (house pattern).
    MagicMicPresetBox presetBox;
    int lastAppliedPreset = 0;

    // A3 guard state: the snapshot described at snapshotKnobState().
    // 13 = the 11 parameters applyPreset sets plus its reverb/delay
    // preset picks (VOICE MEMORY is never written by presets).
    static constexpr int numGuardedParams = 13;
    float guardedParamSnapshot[numGuardedParams] = {};
    bool guardedSnapshotValid = false;

    juce::TextButton abButtonA { "A" }, abButtonB { "B" };
    juce::Label abLabel;
    int lastAppliedAB = 0;

    // Learn: crown toggle (bottom-RIGHT) + status label under it.
    juce::ToggleButton learnButton { "LEARN" };
    juce::Label learnLabel;
    juce::String lastLearnText;

    // LEARN FINISHED pop state, per instance (house pattern).
    int lastLearnStatus = 0;
    double learnPopUntilMs = 0.0;
    bool learnPopActive = false;

    MagicMicSpectrumPanel spectrumPanel;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<SliderAttachment> driveAttachment, bodyAttachment,
        airAttachment, deessAttachment, inputAttachment, outputAttachment,
        mixAttachment, reverbAttachment, delayAttachment, characterAttachment,
        rideAttachment, memoryAttachment;
    std::unique_ptr<ButtonAttachment> bypassAttachment;
    std::unique_ptr<ButtonAttachment> learnAttachment;
    std::unique_ptr<ComboBoxAttachment> modelAttachment, reverbPresetAttachment,
        delayPresetAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MagicMicContent)
};

//==============================================================================
/** Resizable editor shell (house chassis): hosts the design-size
    content scaled with an AffineTransform. Default size fits a
    1280 x 800 screen; resize limits are 50%-150% of design size, with
    the aspect ratio locked to the design. */
class MagicMicEditor final : public juce::AudioProcessorEditor
{
public:
    explicit MagicMicEditor (MagicMicProcessor&);

    void resized() override;

private:
    MagicMicContent content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MagicMicEditor)
};
