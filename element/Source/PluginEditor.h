#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>

#include "PluginProcessor.h"

//==============================================================================
/** Element palette: deep space, molten gold, the family's gold tie. */
namespace ElementColours
{
    inline const juce::Colour background { 0xff07060e };
    inline const juce::Colour nebulaA    { 0xff1b1035 };
    inline const juce::Colour nebulaB    { 0xff0d1b2e };
    inline const juce::Colour panel      { 0xff12101c };
    inline const juce::Colour panelEdge  { 0xff3a3350 };
    inline const juce::Colour gold       { 0xfff2c14e };
    inline const juce::Colour goldDeep   { 0xffb8860b };
    inline const juce::Colour molten     { 0xffff7a1a };
    inline const juce::Colour red        { 0xffe01e26 };
    inline const juce::Colour black      { 0xff0a0a0c };
    inline const juce::Colour textMain   { 0xfff5f1e6 };
    inline const juce::Colour textDim    { 0xff9a9ab0 };
}

//==============================================================================
/** Look and feel for the artwork face. The approved design
    picture is the face; this L&F draws only the LIVE parts that sit on
    top of it:
      - the ELEMENT knob's rotating pointer + value arc + value pill
        (the molten core itself is the artwork),
      - the LOW / MID / HIGH fader thumbs with their values on them
        (the tracks and labels are the artwork),
      - the GOLDEN ELEMENT preset box: raised, gold-bordered, gold
        letters (house preset-box standard), over the printed box,
      - the COMPARE A / B plates: a gold highlight on the active side,
        a dark veil on the idle side (the letters are the artwork),
      - the BYPASS pill (a functional extra; the approved artwork has
        no bypass control printed on it),
      - the saucer LEARN button stays fully transparent: the saucer
        itself is the artwork, gold at rest / learning and RED AND
        BLACK once learned (separate approved learned face). */
class ElementLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    ElementLookAndFeel();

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
// NOTE (2026-12-03 v5 LUNA diagnosis): the live spectrum used to be a
// separate child component (ElementSpectrumPanel) carrying its own
// rotation transform, with its traces held in by a path clip inside
// that transformed child. In Gutta's LUNA the traces drew OUTSIDE
// their window - smooth lines sweeping across the lower face, at
// rest and at pause - while the same code rendered clean on the
// bench: a renderer-fragile construction, the same class that broke
// the Magic Mic preset box twice. The traces are now painted by
// ElementContent itself, in parent coordinates, interpolated
// between the printed glass's measured edge curves (inset, so no
// stroke can start outside it) with the glass outline as clip -
// the second line of defence. See drawSpectrum.

//==============================================================================
/** The GOLDEN ELEMENT preset box: a custom component, NOT a stock
    combo box. It sits exactly over the box printed in the artwork
    and paints the same piece: raised black box, ornate gold border,
    the current preset name centred in gold letters. Clicking opens
    a styled popup menu with the five GOLDEN ELEMENT presets (the
    family five, ELEMENT-BLUEPRINT S6). No dropdown arrow, no stock
    combo-box look anywhere. */
class ElementPresetBox final : public juce::Component
{
public:
    void setCurrentIndex (int idx)
    {
        if (idx != currentIndex) { currentIndex = idx; repaint(); }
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
/** Design-size content: the Element face at the fixed design size
    (1200 x 800). It never resizes itself; the editor below hosts it
    under an AffineTransform scale (house chassis pattern), so mouse
    handling works through the transform.

    FACE: the approved design artwork is baked in (FaceData.h).
    Three full-face variants of the SAME approved picture:
      rest    - gold UFO, calm nebula (the approved design),
      warp    - the rest face under a radial zoom-blur: the
                time-travel warp shown while LEARN is running,
      learned - the rest face with ONLY the UFO saucer swapped to the
                red/black saucer from the approved learned-state
                artwork; the rest of the frame is pixel-identical, so
                LEARN changes the saucer and nothing else.
    Live overlays drawn on the artwork: the curved GR and OUT meters
    (segment paths measured from the artwork's own meter bands), the
    -1 CEILING tick on OUT, and the LEARN status plate under the
    saucer. Everything else live is a control (see ElementLookAndFeel).

    The LEARN state machine is the processor's: status 1 (learning)
    draws the nebula-only streak layer (faceStreaks) at fixed
    geometry, clipped inside the nebula oval, over the STATIC rest
    face - gold saucer crisp, frame/knob/controls pixel-still, per
    the approved animation; status 2 (learned)
    shows the learned face - red and black saucer - and it stays
    that way (persisted state). */
class ElementContent final : public juce::Component,
                             private juce::Timer
{
public:
    static constexpr int designWidth = 1200;
    static constexpr int designHeight = 800;

    explicit ElementContent (ElementProcessor&);
    ~ElementContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void selectAB (int index);

    // Curved meter overlay along the artwork's printed meter band.
    // anchors are the band-centre path, top to bottom, in design
    // coordinates, measured from the approved artwork.
    void drawArcMeter (juce::Graphics&, const juce::Point<float>* anchors, int numAnchors,
                       float norm, bool isGr);
    static juce::Point<float> arcPoint (const juce::Point<float>* anchors, int numAnchors,
                                        float t, juce::Point<float>& tangentOut);

    ElementProcessor& processor;
    ElementLookAndFeel lookAndFeel;

    juce::Image faceRest, faceWarp, faceLearned;
    // The LEARN warp, reduced to ONLY the nebula layer: faceWarp with
    // the frame, knob disc, jewels, title and the whole bottom
    // control band masked transparent (built once in the
    // constructor; the mask edge is eroded + feathered, round-2).
    // During LEARN this layer is drawn over the static rest face
    // with FIXED geometry, clipped to 0.97x the nebula oval - the
    // old breathing scale swept the mask edge across the gold
    // moulding ("warp jumps into the gold", round2/DIAGNOSIS.md) -
    // so the background warps like the approved animation while
    // everything else - frame, molten knob, jewels, sliders,
    // preset box, saucer - stays pixel-still, exactly as the
    // design law requires.
    juce::Image faceStreaks;

    juce::Slider elementSlider, lowSlider, midSlider, highSlider;

    ElementPresetBox presetBox;
    int lastAppliedPreset = 0;

    juce::ToggleButton abButtonA { "A" }, abButtonB { "B" };
    int lastAppliedAB = 0;
    // Round-2: a status line under the COMPARE plates naming the
    // active side in words ("COMPARE: A - YOUR SOUND" / "B -
    // LEARNED" / "B - PRESET"), so the active side is unmissable
    // (the old 30%-alpha wash was too easy to miss - DIAGNOSIS.md).
    juce::String abStatusText;
    void refreshABStatusText();

    juce::ToggleButton bypassButton { "BYPASS" };

    // Learn: saucer toggle (bottom-RIGHT, transparent - the saucer is
    // the artwork; its colour is the learn state).
    juce::ToggleButton learnButton;
    juce::String learnStatusText;
    int lastLearnStatus = 0;

    // Live spectrum smoothing (painted by drawSpectrum in paint()).
    float spectrumDisplay[8] {};
    float spectrumPeak[8] {};
    float spectrumSlow[8] {};
    bool spectrumInit = false;
    void drawSpectrum (juce::Graphics&);

    // Meter smoothing for paint.
    float grDisplayDb = 0.0f;
    float outDisplayDb = -70.0f;
    float warpPhase = 0.0f;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<SliderAttachment> elementAttachment, lowAttachment,
        midAttachment, highAttachment;
    std::unique_ptr<ButtonAttachment> bypassAttachment;
    std::unique_ptr<ButtonAttachment> learnAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElementContent)
};

//==============================================================================
/** Resizable editor shell (house chassis): hosts the design-size
    content scaled with an AffineTransform. Resize limits are
    50%-150% of design size, with the aspect ratio locked. */
class ElementEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ElementEditor (ElementProcessor&);

    void resized() override;

private:
    ElementContent content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElementEditor)
};
