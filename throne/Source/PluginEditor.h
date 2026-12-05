#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>

#include "PluginProcessor.h"

//==============================================================================
/** Throne palette: throne-room black, gold, red velvet. */
namespace ThroneColours
{
    inline const juce::Colour background { 0xff0a0806 };
    inline const juce::Colour panel      { 0xff12100c };
    inline const juce::Colour gold       { 0xfff2c14e };
    inline const juce::Colour goldDeep   { 0xffb8860b };
    inline const juce::Colour goldBright { 0xffffd977 };
    inline const juce::Colour red        { 0xffe01e26 };
    inline const juce::Colour velvet     { 0xff7a1020 };
    inline const juce::Colour textMain   { 0xfff5f1e6 };
    inline const juce::Colour textDim    { 0xff9a9a90 };
}

//==============================================================================
/** Look and feel for the artwork face. The approved design picture
    is the face; this L&F draws only the LIVE parts that sit on top
    of it:
      - the knobs' rotating pointers + value arcs (the gold discs
        are drawn as live jeweled knobs over the printed ones, so
        the pointer can turn), with the numeric value in a pill
        covering the printed number box (numbers ALWAYS visible),
      - the COMPARE A / B plates: a bright gold highlight on the
        active side, a dark veil on the idle side (the letters are
        the artwork),
      - the crown LEARN button stays transparent: the crown itself
        is the artwork; a soft gold aura shows while LEARNing,
      - the BYPASS pill (a functional extra; the approved artwork
        has no bypass control printed on it). */
class ThroneLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    ThroneLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool shouldDrawButtonAsHighlighted,
                           bool shouldDrawButtonAsDown) override;
};

//==============================================================================
/** The preset box: a custom component, NOT a stock combo box.
    Fix round 5: it sits INSIDE the opening of the panel printed
    in the artwork - a plain chamfered dark patch with NO border
    and NO shadow of its own, so the artwork's printed gold
    pinstripe is the one and only border (round 4's raised slab
    with its own double border, laid over the panel perimeter,
    read as pasted on top - his annotated round-4 render). The
    preset name comes from the BAKED TEXT IMAGES
    (PresetTextData.h), drawn from each image's glyph bounding
    box - the Magic Mic v5/v6 lesson: preset words are drawn with
    drawImage, never with live text after a gold stroke (the
    stroke poisons the graphics state and the words vanish in a
    real DAW). Clicking opens a styled popup menu with the five
    presets. */
class ThronePresetBox final : public juce::Component
{
public:
    void setCurrentIndex (int idx)
    {
        if (idx != currentIndex) { currentIndex = idx; repaint(); }
    }
    int getCurrentIndex() const noexcept { return currentIndex; }

    std::function<void (int)> onSelect;

    // The baked preset-word images (owned by ThroneContent); paint
    // draws the current preset's words from these, never live text.
    const juce::Image* ownerImages = nullptr;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { hovered = true;  repaint(); }
    void mouseExit  (const juce::MouseEvent&) override { hovered = false; repaint(); }

private:
    // Glyph bounding box (alpha > 40) of each baked text image,
    // computed once - paint draws glyphs-only, scaled to the
    // patch, the print's own layout (fix round 5).
    juce::Rectangle<int> glyphSrc (const juce::Image&, int idx);

    int currentIndex = 0;
    bool hovered = false;
    juce::Rectangle<int> glyphCache[5];
    bool glyphCached[5] = {};
};

//==============================================================================
/** Design-size content: the Throne face at the fixed design size
    (1200 x 600, the approved artwork's 2:1). It never resizes
    itself; the editor below hosts it under an AffineTransform scale
    (house chassis pattern), so mouse handling works through the
    transform.

    FACE: the approved design artwork is baked in (FaceData.h) and
    drawn untouched - never repainted, never re-saved. Live overlays
    drawn on the artwork: the POCKET digital readout over the
    printed display (value + POCKET % + live carve depth), the EQ
    analyzer traces inside the printed glass (bottom-left -
    rasterised offscreen and blitted into the glass rectangle, so
    they cannot leave it on any renderer; fix round 2), the LEARN
    status plate on the throne seat, the crown state ring around
    the LEARN crown (fix round 2), and the COMPARE status line
    under the A / B plates naming the active side. */
class ThroneContent final : public juce::Component,
                            private juce::Timer
{
public:
    static constexpr int designWidth = 1200;
    static constexpr int designHeight = 600;

    explicit ThroneContent (ThroneProcessor&);
    ~ThroneContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void selectAB (int index);
    void refreshABStatusText();
    void drawSpectrum (juce::Graphics&);
    void renderSpectrumImage();
    void drawPocketReadout (juce::Graphics&);

    ThroneProcessor& processor;
    ThroneLookAndFeel lookAndFeel;

    juce::Image faceRest;
    juce::Image presetTextImages[5];

    juce::Slider pocketSlider, knockSlider, glueSlider,
                 spaceSlider, airSlider, rideSlider;

    ThronePresetBox presetBox;
    int lastAppliedPreset = 0;

    juce::ToggleButton abButtonA { "A" }, abButtonB { "B" };
    int lastAppliedAB = 0;
    juce::String abStatusText;

    juce::ToggleButton bypassButton { "BYPASS" };

    // Learn: crown toggle (top centre, transparent - the crown is
    // the artwork; its state is the status plate + aura).
    juce::ToggleButton learnButton;
    juce::String learnStatusText;
    int lastLearnStatus = 0;
    float learnPulse = 0.0f;

    // Live spectrum smoothing (painted by drawSpectrum in paint()).
    // Fix round 1: the peak-hold trace is gone - one gold trace
    // plus its slow echo, like the design's printed curve.
    // Fix round 2: the traces are rasterised into this offscreen
    // image (software renderer) and BLITTED into the printed glass
    // by drawSpectrum - a blit cannot paint outside its destination
    // rectangle on any host renderer, so containment no longer
    // depends on path clipping (which the Mac host renderer did
    // not honour for the stroked echo trace - see fix-round2).
    float spectrumDisplay[8] {};
    float spectrumSlow[8] {};
    bool spectrumInit = false;
    juce::Image spectrumImage;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<SliderAttachment> pocketAttachment, knockAttachment,
        glueAttachment, spaceAttachment, airAttachment, rideAttachment;
    std::unique_ptr<ButtonAttachment> bypassAttachment;
    std::unique_ptr<ButtonAttachment> learnAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThroneContent)
};

//==============================================================================
/** Resizable editor shell (house chassis): hosts the design-size
    content scaled with an AffineTransform. Resize limits are
    50%-150% of design size, with the aspect ratio locked.

    Fix round 2 (his picture-frame call): the content is drawn
    shrunk by frameShrink and centred on a near-black mat, so the
    whole design - crown at the top, status line at the bottom -
    sits INSIDE the window with breathing room at every host size,
    like a picture in its frame. Pure draw-time scaling: the
    artwork file and every design coordinate are untouched, and
    all overlays shrink together with the face they sit on. */
class ThroneEditor final : public juce::AudioProcessorEditor
{
public:
    static constexpr float frameShrink = 0.94f;

    // Fix round 7: the picture hangs with more air above it than
    // below - the vertical slack is split topBias / (1 - topBias)
    // instead of evenly - so the top of the picture (the frame's
    // crest and the LEARN crown below it) sits deep inside the
    // window, never near its edge. The harness's designToSnap
    // mirrors this split exactly.
    static constexpr float topBias = 0.62f;

    explicit ThroneEditor (ThroneProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ThroneContent content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThroneEditor)
};
