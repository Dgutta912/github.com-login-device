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
/** Look and feel for the v2 face. The baked artwork (the ChatGPT-
    reference composition Gutta chose 2026-12-05) carries the
    wordmarks, throne, lions, labels and frame; this L&F draws only
    the LIVE parts on the face-v2 box map (face-v2/LAYOUT-SPEC.md):
      - the knob discs + pointers + value arcs (the art's knob
        seats are EMPTY; the five mini discs sit inside the art's
        jeweled rings, which stay visible as their bezels; POCKET
        gets a live jeweled trim ring on the throne cushion),
      - the A / B circles (gold fill on the active side, dark veil
        on the idle side, the letter drawn live and centred),
      - the BYPASS jewel (a red gem, bright while bypassed),
      - the crown LEARN button stays transparent: the crown itself
        is the artwork; a soft gold aura shows while LEARNing.
    The knobs' numeric values are NOT drawn here - the content
    paints them into the spec number boxes above each knob, so a
    value change repaints only that small box (bug-hunt F2). */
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
    It sits exactly on the spec box (face-v2/LAYOUT-SPEC.md S3):
    a chamfered dark patch with the preset name from the BAKED
    TEXT IMAGES (PresetTextData.h), drawn from each image's glyph
    bounding box - the Magic Mic v5/v6 lesson: preset words are
    drawn with drawImage, never with live text after a gold stroke
    (the stroke poisons the graphics state and the words vanish in
    a real DAW). A small gold dropdown triangle is drawn at the
    right (spec: the arrow is the component's, not the art's).
    Clicking opens a styled popup menu with the five presets; the
    popup callback goes through a SafePointer (bug-hunt F6). */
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
    // computed once - paint draws glyphs-only, scaled to the patch.
    juce::Rectangle<int> glyphSrc (const juce::Image&, int idx);

    int currentIndex = 0;
    bool hovered = false;
    juce::Rectangle<int> glyphCache[5];
    bool glyphCached[5] = {};
};

//==============================================================================
/** Design-size content: the Throne v2 face at the fixed design
    size 2240 x 1120 (face-v2/LAYOUT-SPEC.md). It never resizes
    itself; the editor below hosts it under an AffineTransform
    scale (house chassis pattern), so mouse handling works through
    the transform. The old build's frameShrink / topBias draw-time
    hacks are RETIRED - the spec frame is drawn inside the grid
    and the content fills the window edge to edge.

    PAINT ARCHITECTURE (bug-hunt F2 - the editor was the CPU hog:
    an unconditional 30 Hz full-face repaint at ~11.75 ms per
    paint at his window size, ~35% of a core on his 2017 Air):
      - Everything static (the baked face, the code-drawn plates,
        frames, mattes and captions from spec S6 layer 2) is
        rendered ONCE into staticImage and blitted. A blit of the
        full face costs a fraction of re-drawing it.
      - paint() draws each dynamic zone ONLY when the repaint
        clip intersects it: spectrum, the merged centre stack
        plate (LEARN status line + POCKET readout in ONE box),
        crown ring, COMPARE status, BYPASS state line,
        and the five number boxes.
      - The 30 Hz timer no longer calls repaint() unconditionally:
        it computes which zones actually changed (band movement,
        value changes, status changes) and repaints only those
        rectangles. When nothing moves, nothing repaints. */
class ThroneContent final : public juce::Component,
                            private juce::Timer
{
public:
    static constexpr int designWidth = 2240;
    static constexpr int designHeight = 1120;

    explicit ThroneContent (ThroneProcessor&);
    ~ThroneContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // The rendered static layer (spec S6 layer 2: baked face +
    // code-drawn plates/mattes). Exposed for the bench harness:
    // box-conformance checks diff a live snapshot against THIS
    // layer - it is the v2 face's "print", and the dynamic zones
    // are what must sit inside its openings.
    const juce::Image& getStaticImage() const noexcept { return staticImage; }

private:
    void timerCallback() override;
    void selectAB (int index);
    void refreshABStatusText();
    void buildStaticImage();
    void drawSpectrum (juce::Graphics&);
    void renderSpectrumImage();
    void drawPocketReadout (juce::Graphics&);
    void drawCrownState (juce::Graphics&);
    void drawABStatus (juce::Graphics&);
    void drawBypassState (juce::Graphics&);
    void drawNumberBox (juce::Graphics&, int knobIndex);

    ThroneProcessor& processor;
    ThroneLookAndFeel lookAndFeel;

    juce::Image faceRest;
    juce::Image staticImage;
    juce::Image presetTextImages[5];

    juce::Slider pocketSlider, knockSlider, glueSlider,
                 spaceSlider, airSlider, rideSlider;

    ThronePresetBox presetBox;
    int lastAppliedPreset = 0;

    juce::ToggleButton abButtonA { "A" }, abButtonB { "B" };
    int lastAppliedAB = 0;
    juce::String abLine1, abLine2;

    juce::ToggleButton bypassButton { "BYPASS" };

    // Learn: crown toggle (centre top, transparent - the crown is
    // the artwork; its state is the ring + the status line in the
    // merged centre stack plate).
    juce::ToggleButton learnButton;
    juce::String learnStatusText;
    int lastLearnStatus = 0;
    float learnPulse = 0.0f;

    // Live spectrum smoothing (painted by drawSpectrum in paint()).
    // One gold trace plus its slow echo, plus the design's red
    // bars under the trace (spec S8 C1: bars + trace from the same
    // 8 real bands, no node handles - the EQ is display-only).
    // The traces are rasterised into this offscreen image with the
    // software renderer and BLITTED into the glass rectangle - a
    // blit cannot paint outside its destination rectangle on any
    // host renderer (fix round 2's containment proof).
    float spectrumDisplay[8] {};
    float spectrumSlow[8] {};
    bool spectrumInit = false;
    juce::Image spectrumImage;

    // Dirty-region bookkeeping for the timer (bug-hunt F2): the
    // last values each dynamic zone was painted with. A zone is
    // repainted only when its inputs move past its threshold.
    float lastBands[8] {};
    bool bandsInit = false;
    float lastPocketShown = -1.0f;
    float lastCarveShown = -1.0f;
    int lastStatusShown = -1;
    juce::String lastStatusTextShown;
    juce::String lastABLineShown;
    int lastBypassShown = -1;
    int lastKnobShown[5] = { -1, -1, -1, -1, -1 };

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
    content scaled with an AffineTransform. Aspect locked 2:1,
    uniform scale, centred (spec S1). Default size is HIS size,
    1100 x 550; the limits keep the bench harness's smaller proof
    sizes reachable while the design size caps the top. */
class ThroneEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ThroneEditor (ThroneProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

    // Bench-harness access to the content's static layer (see
    // ThroneContent::getStaticImage).
    const juce::Image& getStaticImage() const noexcept { return content.getStaticImage(); }

private:
    ThroneContent content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThroneEditor)
};
