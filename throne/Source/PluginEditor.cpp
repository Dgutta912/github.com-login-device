#include "PluginEditor.h"
#include "FaceData.h"
#include "PresetTextData.h"

#include <cmath>

//==============================================================================
// All positions below are DESIGN coordinates (1200 x 600),
// re-measured off the approved artwork (2240 x 1120) with grid
// overlays + gold-cluster analysis (the first measurement pass was
// taken at a wrong x scale and put every overlay right of its
// printed feature - the offsets grew across the row, the tell-tale
// of a scale error; these are the corrected values).
//
// FIX ROUND 3 - the values below are measured off the NEW approved
// face (whole-crown design, blessed 2026-12-04), each by TWO
// methods (labelled grid overlays read visually + cluster /
// cross-correlation analysis; the five knob cells are one repeated
// element in the art - cross-correlation of the KNOCK cell locks
// all five at identical y offsets):
//   LEARN crown:      COMPLETE inside the frame this time: points
//                     top y ~55, LEARN band y 100..132, pearl
//                     extremes x 478..712, centre (600, ~94)
//   POCKET knob:      centre (600, 285) in the throne back (gold
//                     face ~64 across, jeweled ring ~87); the
//                     printed readout display frame spans
//                     (672, 247)..(826, 320), its dark interior
//                     (682, 256)..(816, 311)
//   bottom knobs:     KNOCK x 336, GLUE x 471, SPACE x 604,
//                     AIR x 738, RIDE x 872; printed disc centre
//                     y 436 (disc body rows 410..462), printed
//                     number boxes (40 x 32) centred on the knob
//                     x at y 382..414
//   EQ analyzer:      outer window (102, 472)..(398, 578); the
//                     grid glass inside it is (111, 482)..
//                     (387, 569); the printed curve dances in
//                     x 118..379, y 506..552 - the live trace
//                     playground is (116, 498, 268 x 52)
//   preset box:       (404, 476)..(808, 578), inner gold border
//                     (415, 490)..(793, 570)
//   COMPARE plates:   A (848, 494)..(968, 536), B (982, 494)..
//                     (1100, 536); printed COMPARE caption strips
//                     below them end at y ~556, the pair's panel
//                     bottom border runs at y 563..569 - the
//                     status line plaque sits across it at y 558
//   throne seat:      the red cushion front spans roughly
//                     (495, 348)..(705, 390) - the LEARN status
//                     plate sits centred (600, 358) on it
//   BYPASS pill:      the empty black band left of KNOCK at
//                     (148, 437) - clear of the panel screw at
//                     (120..140, 443..462) and of KNOCK's disc

//==============================================================================
ThroneLookAndFeel::ThroneLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ThroneColours::gold);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, ThroneColours::textMain);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff14100a));
    setColour (juce::PopupMenu::textColourId, ThroneColours::textMain);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a2c10));
    setColour (juce::PopupMenu::highlightedTextColourId, ThroneColours::gold);
    setColour (juce::ToggleButton::textColourId, ThroneColours::textMain);
    setColour (juce::ToggleButton::tickColourId, ThroneColours::gold);
    setColour (juce::ToggleButton::tickDisabledColourId, ThroneColours::textDim);
}

void ThroneLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPosProportional, float rotaryStartAngle,
                                          float rotaryEndAngle, juce::Slider& slider)
{
    // Live jeweled knob over the printed one: a gold disc with a
    // rotating pointer and value arc. The POCKET knob (the hero,
    // centre (600, 252) in the throne back) is bigger and shows no
    // pill - its value lives in the digital readout the content
    // paints over the printed display. The five bottom knobs carry
    // their value in a dark pill covering the printed number box
    // (numbers ALWAYS visible - blueprint).
    //
    // Fix round 2 geometry (measured on the baked face, see the
    // header block): the mini knobs' local layout is FIXED, not
    // derived from the bounds centre - disc centre local (38, 54)
    // lands on the printed disc centre (design y 434); the pill
    // local (11, 3, 54 x 29) lands exactly on the printed number
    // box (design y 383..412). The build-time layout centred the
    // disc at design y 430 with the arc at radius+5, so the disc
    // rode 4 px high, the arc swept across the pill's middle and
    // the pill read as sitting INSIDE the knob in his LUNA.
    //
    // Fix round 3 (NEW face): the printed mini discs are smaller -
    // disc centre local (38, 56) lands on the printed disc centre
    // (design y 436), radius 24 over the printed body (rows
    // 410..462); the pill local (18, 2, 40 x 32) lands exactly on
    // the new printed number box (design (kx-20, 382, 40 x 32)).
    // The POCKET medallion is smaller too: printed face ~64,
    // jeweled ring ~87 across - live radius 40, arc at 45.
    const bool isPocket = slider.getComponentID() == "pocketKnob";
    const auto centre = isPocket
        ? juce::Point<float> ((float) x + (float) width * 0.5f,
                              (float) y + (float) height * 0.5f)
        : juce::Point<float> ((float) x + 38.0f, (float) y + 56.0f);
    const float radius = isPocket ? 40.0f * ((float) width / 130.0f) : 24.0f;
    const float angle = rotaryStartAngle
                        + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // Value arc over the disc's rim.
    juce::Path arc;
    const float arcRadius = radius + (isPocket ? 5.0f : 2.0f);
    arc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                       rotaryStartAngle, angle, true);
    g.setColour (ThroneColours::gold.withAlpha (0.9f));
    g.strokePath (arc, juce::PathStrokeType (isPocket ? 3.0f : 2.2f,
                                             juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    // The gold disc.
    {
        juce::ColourGradient grad (juce::Colour (0xffffe9a8), centre.x, centre.y - radius,
                                   ThroneColours::goldDeep, centre.x, centre.y + radius, false);
        g.setGradientFill (grad);
        g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (juce::Colour (0xff6a4a00));
        g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.2f);
        g.setColour (ThroneColours::gold.withAlpha (0.55f));
        g.drawEllipse (centre.x - radius * 0.72f, centre.y - radius * 0.72f,
                       radius * 1.44f, radius * 1.44f, 1.0f);
    }

    // Pointer: a dark jewel wedge from centre to rim + a gold dot.
    juce::Path pointer;
    const float pw = isPocket ? 6.0f : 4.0f;
    pointer.addRoundedRectangle (-pw * 0.5f, -radius * 0.92f, pw, radius * 0.62f, pw * 0.4f);
    g.setColour (juce::Colour (0xff2a1602));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    g.setColour (ThroneColours::goldBright);
    g.fillEllipse (centre.x - 2.5f, centre.y - 2.5f, 5.0f, 5.0f);

    // Value pill for the bottom knobs, exactly over the printed
    // number box (fix round 3: local (18, 2, 40 x 32) = design
    // (kx-20, 382, 40 x 32), the NEW face's printed box).
    // Painted LAST in this call, so the disc, arc and pointer can
    // never crowd into it from below.
    if (! isPocket)
    {
        auto pill = juce::Rectangle<float> ((float) x + 18.0f, (float) y + 2.0f, 40.0f, 32.0f);
        // Fully opaque (fix round 3): the NEW art prints its own
        // numbers in these boxes, and at 0.92 alpha the printed
        // digits ghosted through behind the live digits.
        g.setColour (juce::Colour (0xff0a0806));
        g.fillRoundedRectangle (pill, 5.0f);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (pill, 5.0f, 1.0f);
        g.setColour (ThroneColours::gold);
        g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        g.drawText (juce::String ((int) std::round (slider.getValue())), pill,
                    juce::Justification::centred, false);
    }
}

void ThroneLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                          bool shouldDrawButtonAsHighlighted, bool)
{
    // The crown LEARN button is transparent: the crown itself is
    // the artwork. A soft gold aura shows while LEARNing (the
    // content also pulses it via the status plate).
    if (button.getComponentID() == "crownLearn")
    {
        if (button.getToggleState())
        {
            g.setColour (ThroneColours::gold.withAlpha (0.16f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (10.0f, 4.0f));
        }
        else if (shouldDrawButtonAsHighlighted)
        {
            g.setColour (ThroneColours::gold.withAlpha (0.10f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (10.0f, 4.0f));
        }
        return;
    }

    // COMPARE A / B plates: the letters are the artwork. The active
    // side is unmissable (Element round-2 lesson): a near-half gold
    // fill, a 3 px bright-gold border, and a solid gold bar along
    // the plate's bottom edge - plus the status line under the
    // plates names the side in words (see ThroneContent::paint).
    if (button.getComponentID() == "abA" || button.getComponentID() == "abB")
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
        if (button.getToggleState())
        {
            g.setColour (ThroneColours::gold.withAlpha (0.48f));
            g.fillRoundedRectangle (bounds, 6.0f);
            g.setColour (ThroneColours::goldBright);
            g.drawRoundedRectangle (bounds, 6.0f, 3.0f);
            auto bar = bounds.withTop (bounds.getBottom() - 6.0f).reduced (7.0f, 0.0f);
            g.setColour (ThroneColours::goldBright);
            g.fillRoundedRectangle (bar, 2.5f);
        }
        else
        {
            g.setColour (juce::Colour (0xff000000).withAlpha (0.42f));
            g.fillRoundedRectangle (bounds, 6.0f);
            g.setColour (juce::Colour (0xff664422).withAlpha (0.8f));
            g.drawRoundedRectangle (bounds, 6.0f, 1.0f);
        }
        return;
    }

    // BYPASS: a functional extra the artwork does not print. Kept
    // deliberately quiet - a translucent dark plate with a thin gold
    // outline and small gold letters, engraved-plate style.
    auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = button.getToggleState();
    g.setColour (on ? juce::Colour (0xff5a1014).withAlpha (0.75f)
                    : juce::Colour (0xff0a0806).withAlpha (0.55f));
    g.fillRoundedRectangle (bounds, 5.0f);
    g.setColour (on ? ThroneColours::red : ThroneColours::goldDeep);
    g.drawRoundedRectangle (bounds, 5.0f, 1.0f);
    g.setColour (on ? ThroneColours::textMain : ThroneColours::gold);
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText (button.getButtonText(), bounds, juce::Justification::centred, false);
}

//==============================================================================
// The five THRONE presets. One list, used by the preset box paint
// (via the baked images) and its popup menu.
static const char* const thronePresetNames[] = {
    "GUTTA Coronation", "GUTTA Heavy Crown", "GUTTA Velvet Throne",
    "GUTTA War Ready", "GUTTA Still Reignin'"
};
static constexpr int numThronePresets = 5;

void ThronePresetBox::paint (juce::Graphics& g)
{
    // The box, drawn as the artwork prints it: a raised black box
    // with an ornate gold border and the name in gold letters,
    // centred. No dropdown arrow, no stock combo look.
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (0xff000000).withAlpha (0.55f));
    g.fillRoundedRectangle (bounds.translated (0.0f, 3.0f), 10.0f);

    juce::ColourGradient face (juce::Colour (0xff1c150a), 0.0f, 0.0f,
                               juce::Colour (0xff0a0803), 0.0f, bounds.getHeight(), false);
    g.setGradientFill (face);
    g.fillRoundedRectangle (bounds, 10.0f);

    // The gold border strokes are ISOLATED in a save/restore state,
    // and the preset words are drawn from the BAKED TEXT IMAGE
    // below - never live text after a stroke (the Magic Mic v5/v6
    // blank-box lesson).
    {
        juce::Graphics::ScopedSaveState saveState (g);
        g.setColour (hovered ? ThroneColours::goldBright : ThroneColours::gold);
        g.drawRoundedRectangle (bounds.reduced (1.5f), 9.0f, 3.0f);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (bounds.reduced (5.5f), 7.0f, 1.2f);
    }

    // Baked words: "GUTTA" caps over the preset name in gold script.
    // The image is the full box-face text at 3x; it is drawn into
    // the box interior, inset from the borders.
    if (ownerImages != nullptr)
    {
        const auto& img = ownerImages[juce::jlimit (0, numThronePresets - 1, currentIndex)];
        if (img.isValid())
            g.drawImage (img, bounds.reduced (14.0f, 10.0f),
                         juce::RectanglePlacement::centred, false);
    }
}

void ThronePresetBox::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    for (int i = 0; i < numThronePresets; ++i)
        menu.addItem (i + 1, thronePresetNames[i], true, i == currentIndex);

    menu.showMenuAsync (juce::PopupMenu::Options {}.withTargetComponent (this)
                                                    .withMinimumWidth (getWidth()),
                        [this] (int result)
                        {
                            if (result > 0 && onSelect != nullptr)
                                onSelect (result - 1);
                        });
}

//==============================================================================
// The POCKET digital readout, painted over the display printed in
// the artwork: the panel fills the display's dark interior
// (fix round 3, NEW face: design (682, 256)..(816, 311) inside
// the printed frame (672, 247)..(826, 320)) and the printed gold
// frame stays visible around it as the border. Big gold digits,
// the POCKET % caption, and the live carve depth on the caption
// line when the pocket is working.
void ThroneContent::drawPocketReadout (juce::Graphics& g)
{
    auto box = juce::Rectangle<float> (683.0f, 257.0f, 132.0f, 53.0f);

    // Fully opaque (fix round 3): covers the art's printed
    // "73.5" outright - at 0.96 alpha bright print could ghost.
    g.setColour (juce::Colour (0xff050403));
    g.fillRoundedRectangle (box, 4.0f);
    {
        juce::Graphics::ScopedSaveState saveState (g);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (box.reduced (1.0f), 4.0f, 1.2f);
    }

    const float pocket = processor.getValueTreeState()
                             .getRawParameterValue ("pocket")->load();
    g.setColour (ThroneColours::goldBright);
    g.setFont (juce::Font (juce::FontOptions (27.0f, juce::Font::bold)));
    g.drawText (juce::String (pocket, 1),
                box.withHeight (32.0f).translated (0.0f, 1.0f),
                juce::Justification::centred, false);

    const float carve = processor.getCarveReductionDb();
    if (carve > 0.1f)
    {
        g.setColour (ThroneColours::red.interpolatedWith (ThroneColours::gold, 0.35f));
        g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        g.drawText ("POCKET %  -  CARVE -" + juce::String (carve, 1) + " dB",
                    box.withHeight (16.0f).translated (0.0f, 35.0f),
                    juce::Justification::centred, false);
    }
    else
    {
        g.setColour (ThroneColours::gold);
        g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        g.drawText ("POCKET %", box.withHeight (16.0f).translated (0.0f, 35.0f),
                    juce::Justification::centred, false);
    }
}

//==============================================================================
// The live EQ analyzer traces, inside the window printed in the
// artwork (fix round 3, NEW face: the grid glass is design
// (111, 482)..(387, 569); the printed curve dances in
// x 118..379, y 506..552, between the printed EQ ANALYZER
// caption above and the 20Hz-20kHz label below - the live
// trace playground is (116, 498, 268 x 52), strictly inside
// the glass on every side).
//
// FIX ROUND 2 - why this no longer paints paths into the host
// context: in his LUNA the round-1 build's slow ECHO trace - a
// smooth gold curve, every point of it inside the glass by
// construction, with the glass outline as a path clip - was
// photographed crossing the printed glass's right border and
// running straight to the preset box (photo 20261204_203524,
// fix-round2/photo_line_end.png). The identical code measures
// 0 px outside on the bench's software renderer at EVERY size,
// his included: the Mac host renderer's path clipping of the
// stroked trace does not hold the way the software renderer's
// does, and a clip that depends on the renderer is not a fence.
// So the traces are now rasterised into an offscreen image with
// the software renderer (the bench-proven path) and the image is
// BLITTED into the glass rectangle. A blit cannot paint outside
// its destination rectangle on any renderer - containment is a
// property of the blit, not of the clip. The trace points are
// still built inset inside the glass (first line of defence).
void ThroneContent::renderSpectrumImage()
{
    const int numBands = 8;
    const auto glass = juce::Rectangle<float> (116.0f, 498.0f, 268.0f, 52.0f);
    constexpr int ss = 2;   // supersample: image is 2x design px

    auto cleanDb = [] (float v)
    {
        // A non-finite band value must read as silence, never as a
        // wild trace point (see feedSpectrum's sanitising).
        return std::isfinite (v) ? juce::jlimit (-70.0f, 0.0f, v) : -70.0f;
    };

    // First paint: snap every trace to the processor's CURRENT band
    // values, so no phantom line hangs at the top of the window on
    // window open.
    if (! spectrumInit)
    {
        spectrumInit = true;
        for (int b = 0; b < numBands; ++b)
            spectrumDisplay[b] = spectrumSlow[b]
                = cleanDb (processor.getSpectrumBandDb (b));
    }

    // Tamed ballistics (fix round 1): ONE gold trace with musical
    // ballistics and a faint slow gold echo behind it, like the
    // single contained curve printed in the design.
    for (int b = 0; b < numBands; ++b)
    {
        const float db = cleanDb (processor.getSpectrumBandDb (b));

        float& fast = spectrumDisplay[b];
        fast += (db - fast) * (db > fast ? 0.38f : 0.055f);

        float& slow = spectrumSlow[b];
        slow += (db - slow) * (db > slow ? 0.12f : 0.02f);
    }

    if (! spectrumImage.isValid())
        spectrumImage = juce::Image (juce::Image::ARGB,
                                     (int) (glass.getWidth() * ss),
                                     (int) (glass.getHeight() * ss), true);
    spectrumImage.clear (spectrumImage.getBounds(), juce::Colours::transparentBlack);

    juce::Graphics ig (spectrumImage);
    // Design coords -> image px: translate the glass origin to
    // (0, 0), then supersample. One pre-combined transform.
    ig.addTransform (juce::AffineTransform::translation (-glass.getX(), -glass.getY())
                         .followedBy (juce::AffineTransform::scale ((float) ss)));

    // The subtle dark tint over the glass, rounded corners - the
    // image is transparent outside this, so the artwork's frame
    // shows at the corners exactly as printed.
    {
        juce::Path tintPath;
        tintPath.addRoundedRectangle (glass, 4.0f);
        ig.setColour (juce::Colour (0xff04050d).withAlpha (0.22f));
        ig.fillPath (tintPath);
    }

    // Catmull-Rom interpolation of the 8 measured bands into a fine
    // trace (64 segments), mapped onto the glass height (soft-knee
    // mapping, fix round 1), inset 3 px from every edge.
    auto makeTrace = [&glass, numBands] (const float* vals)
    {
        juce::Path path;
        const int steps = 64;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps * (float) (numBands - 1);
            const int idx = juce::jmin ((int) t, numBands - 2);
            const float f = t - (float) idx;
            auto P = [&vals, numBands] (int k)
            {
                return vals[juce::jlimit (0, numBands - 1, k)];
            };
            const float v = 0.5f * ((2.0f * P (idx))
                                    + (-P (idx - 1) + P (idx + 1)) * f
                                    + (2.0f * P (idx - 1) - 5.0f * P (idx)
                                       + 4.0f * P (idx + 1) - P (idx + 2)) * f * f
                                    + (-P (idx - 1) + 3.0f * P (idx)
                                       - 3.0f * P (idx + 1) + P (idx + 2)) * f * f * f);
            float vv = v;
            if (vv > -18.0f) vv = -18.0f + (vv + 18.0f) * 0.45f;
            const float norm = juce::jlimit (0.0f, 1.0f, (vv + 58.0f) / 50.0f);
            const float px = glass.getX() + 3.0f
                             + (glass.getWidth() - 6.0f) * (float) i / (float) steps;
            const float py = glass.getY() + 3.0f
                             + (1.0f - norm) * (glass.getHeight() - 6.0f);
            if (i == 0) path.startNewSubPath (px, py);
            else        path.lineTo (px, py);
        }
        return path;
    };

    auto drawTrace = [&ig] (juce::Path& path, juce::Colour col, float width)
    {
        ig.setColour (col.withAlpha (0.15f));
        ig.strokePath (path, juce::PathStrokeType (width * 3.2f,
                                                   juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
        ig.setColour (col);
        ig.strokePath (path, juce::PathStrokeType (width,
                                                   juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
    };

    auto echoPath = makeTrace (spectrumSlow);
    auto mainPath = makeTrace (spectrumDisplay);
    drawTrace (echoPath, ThroneColours::gold.withAlpha (0.30f), 1.2f);
    drawTrace (mainPath, ThroneColours::gold, 1.5f);
}

void ThroneContent::drawSpectrum (juce::Graphics& g)
{
    renderSpectrumImage();
    if (spectrumImage.isValid())
        g.drawImage (spectrumImage,
                     juce::Rectangle<float> (116.0f, 498.0f, 268.0f, 52.0f));
}

//==============================================================================
ThroneContent::ThroneContent (ThroneProcessor& p)
    : processor (p)
{
    setLookAndFeel (&lookAndFeel);

    faceRest = juce::ImageFileFormat::loadFrom (ThroneFaceData::throneFaceRest,
                                                ThroneFaceData::throneFaceRestSize);

    // Baked preset words (see PresetTextData.h).
    const unsigned char* textData[5] = { ThronePresetText::thronePresetText0,
                                         ThronePresetText::thronePresetText1,
                                         ThronePresetText::thronePresetText2,
                                         ThronePresetText::thronePresetText3,
                                         ThronePresetText::thronePresetText4 };
    const int textSizes[5] = { ThronePresetText::thronePresetText0Size,
                               ThronePresetText::thronePresetText1Size,
                               ThronePresetText::thronePresetText2Size,
                               ThronePresetText::thronePresetText3Size,
                               ThronePresetText::thronePresetText4Size };
    for (int i = 0; i < 5; ++i)
        presetTextImages[i] = juce::ImageFileFormat::loadFrom (textData[i], textSizes[i]);
    presetBox.ownerImages = presetTextImages;

    // POCKET: the hero rotary in the throne back.
    pocketSlider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    pocketSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pocketSlider.setComponentID ("pocketKnob");
    addAndMakeVisible (pocketSlider);

    // The five bottom knobs.
    for (auto* s : { &knockSlider, &glueSlider, &spaceSlider, &airSlider, &rideSlider })
    {
        s->setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setComponentID ("miniKnob");
        addAndMakeVisible (*s);
    }

    // Preset picker in the printed box (bottom centre).
    addAndMakeVisible (presetBox);
    presetBox.onSelect = [this] (int idx)
    {
        if (idx >= 0 && idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            presetBox.setCurrentIndex (idx);
            if (auto* param = processor.getValueTreeState().getParameter ("preset"))
                param->setValueNotifyingHost (param->convertTo0to1 ((float) idx));
            processor.applyPreset (idx);
        }
    };

    // COMPARE A-B (bottom right): two plates over the printed A / B
    // boxes.
    abButtonA.setComponentID ("abA");
    abButtonB.setComponentID ("abB");
    addAndMakeVisible (abButtonA);
    addAndMakeVisible (abButtonB);
    abButtonA.onClick = [this] { selectAB (0); };
    abButtonB.onClick = [this] { selectAB (1); };

    addAndMakeVisible (bypassButton);

    // Crown LEARN (top centre): transparent toggle over the
    // artwork's crown; the status plate on the seat carries the
    // state in words.
    learnButton.setComponentID ("crownLearn");
    addAndMakeVisible (learnButton);

    auto& vts = processor.getValueTreeState();
    pocketAttachment = std::make_unique<SliderAttachment> (vts, "pocket", pocketSlider);
    knockAttachment = std::make_unique<SliderAttachment> (vts, "knock", knockSlider);
    glueAttachment = std::make_unique<SliderAttachment> (vts, "glue", glueSlider);
    spaceAttachment = std::make_unique<SliderAttachment> (vts, "space", spaceSlider);
    airAttachment = std::make_unique<SliderAttachment> (vts, "air", airSlider);
    rideAttachment = std::make_unique<SliderAttachment> (vts, "ride", rideSlider);
    bypassAttachment = std::make_unique<ButtonAttachment> (vts, "bypass", bypassButton);
    learnAttachment = std::make_unique<ButtonAttachment> (vts, "learn", learnButton);

    // The preset box is driven manually (like A-B below): it shows
    // the stored choice on window reopen without re-applying it over
    // settings the user has since changed; the timer applies an
    // external change of the parameter exactly once.
    lastAppliedPreset = (int) std::round (vts.getRawParameterValue ("preset")->load());
    presetBox.setCurrentIndex (lastAppliedPreset);
    lastAppliedAB = (int) std::round (vts.getRawParameterValue ("ab")->load());
    abButtonA.setToggleState (lastAppliedAB == 0, juce::dontSendNotification);
    abButtonB.setToggleState (lastAppliedAB == 1, juce::dontSendNotification);
    // Seed / reconcile the A-B snapshot before the first timer
    // tick, so a session restored from an older state opens with
    // both COMPARE sides real - the first click can no longer be a
    // silent lights-only flip (see reconcileABOnOpen).
    processor.reconcileABOnOpen();
    refreshABStatusText();
    lastLearnStatus = processor.getLearnStatus();

    setSize (designWidth, designHeight);
    startTimerHz (30);
}

ThroneContent::~ThroneContent()
{
    setLookAndFeel (nullptr);
}

void ThroneContent::selectAB (int index)
{
    if (index != lastAppliedAB)
    {
        lastAppliedAB = index;
        if (auto* param = processor.getValueTreeState().getParameter ("ab"))
            param->setValueNotifyingHost (param->convertTo0to1 ((float) index));
        processor.applyAB (index);
    }
    abButtonA.setToggleState (index == 0, juce::dontSendNotification);
    abButtonB.setToggleState (index == 1, juce::dontSendNotification);
    refreshABStatusText();
}

void ThroneContent::refreshABStatusText()
{
    // The B side's name is honest about what B recalls: the LEARNED
    // sound once a pass has landed, the current PRESET before that.
    if (lastAppliedAB == 0)
        abStatusText = "COMPARE: A - YOUR SOUND";
    else
        abStatusText = processor.getLearnStatus() == 2 ? "COMPARE: B - LEARNED"
                                                        : "COMPARE: B - PRESET";
}

void ThroneContent::timerCallback()
{
    // Preset discipline: an external change of the "preset"
    // parameter (host automation / state restore) applies exactly
    // once here; a change made through the box itself has already
    // applied and set the guard in onSelect.
    const int presetIdx = (int) std::round (
        processor.getValueTreeState().getRawParameterValue ("preset")->load());
    if (presetIdx != lastAppliedPreset)
    {
        lastAppliedPreset = presetIdx;
        presetBox.setCurrentIndex (presetIdx);
        processor.applyPreset (presetIdx);
    }

    // Same discipline for A-B.
    const int abIdx = (int) std::round (
        processor.getValueTreeState().getRawParameterValue ("ab")->load());
    if (abIdx != lastAppliedAB)
    {
        lastAppliedAB = abIdx;
        abButtonA.setToggleState (abIdx == 0, juce::dontSendNotification);
        abButtonB.setToggleState (abIdx == 1, juce::dontSendNotification);
        processor.applyAB (abIdx);
        refreshABStatusText();
    }

    // LEARN finishing on its own flips the toggle off in the
    // processor; mirror it here.
    if (processor.consumeLearnAutoFinalized())
        learnButton.setToggleState (false, juce::dontSendNotification);

    const int status = processor.getLearnStatus();
    if (status == 1)
    {
        const int secs = (int) processor.getLearnElapsedSeconds();
        learnStatusText = "LEARNING... " + juce::String (secs) + "s";
        learnPulse += 0.35f;
    }
    else if (status == 2)
    {
        learnStatusText = "READY \u2014 LEARNED! FINISHED";
    }
    else if (status == 3)
    {
        learnStatusText = "TOO SHORT \u2014 TRY AGAIN";
    }
    else
    {
        learnStatusText = "PRESS THE CROWN \u2014 LEARN";
    }
    if (status != lastLearnStatus)
        refreshABStatusText();   // a landed pass renames the B side
    lastLearnStatus = status;

    repaint();
}

//==============================================================================
void ThroneContent::paint (juce::Graphics& g)
{
    // --- The approved face, untouched --------------------------------
    if (faceRest.isValid())
        g.drawImage (faceRest, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit, false);
    else
        g.fillAll (ThroneColours::background);

    // --- Live EQ analyzer traces inside their window ------------------
    drawSpectrum (g);

    // --- POCKET digital readout over the printed display --------------
    drawPocketReadout (g);

    // --- LEARN aura on the crown while learning ------------------------
    // Fix round 3: centred on the NEW crown (600, 94).
    const int status = processor.getLearnStatus();
    if (status == 1)
    {
        const float pulse = 0.5f + 0.5f * std::sin (learnPulse * 2.0f);
        g.setColour (ThroneColours::gold.withAlpha (0.05f + 0.06f * pulse));
        g.fillEllipse (492.0f, 48.0f, 216.0f, 92.0f);
    }

    // --- Crown state ring (fix round 2) --------------------------------
    // He "can't really tell if the crown is working": the round-1
    // aura above is alpha 0.05-0.16 - invisible in a real room.
    // The state is now drawn as a bold ring AROUND the crown,
    // code-drawn over the artwork (the artwork itself is never
    // touched): LEARNING = a thick gold ring breathing with the
    // pulse; LEARNED = a steady bright ring, thinner, with an
    // inner echo ring; TOO SHORT = a steady red ring. Idle = no
    // ring. Fix round 3: the ring hugs the NEW crown's printed
    // extent (pearls x 478..712, points top y ~55, LEARN band
    // bottom y ~132; centre (600, 94)) with margin, so it reads
    // at his window size across the room.
    {
        const auto ring = juce::Rectangle<float> (480.0f, 42.0f, 240.0f, 104.0f);
        if (status == 1)
        {
            const float pulse = 0.5f + 0.5f * std::sin (learnPulse * 2.0f);
            g.setColour (ThroneColours::gold.withAlpha (0.10f + 0.10f * pulse));
            g.drawEllipse (ring, 11.0f);
            g.setColour (ThroneColours::goldBright.withAlpha (0.60f + 0.40f * pulse));
            g.drawEllipse (ring.reduced (5.0f, 5.0f), 4.5f);
        }
        else if (status == 2)
        {
            g.setColour (ThroneColours::goldBright.withAlpha (0.95f));
            g.drawEllipse (ring.reduced (5.0f, 5.0f), 3.5f);
            g.setColour (ThroneColours::gold.withAlpha (0.55f));
            g.drawEllipse (ring.reduced (11.0f, 10.0f), 1.5f);
        }
        else if (status == 3)
        {
            g.setColour (ThroneColours::red.withAlpha (0.90f));
            g.drawEllipse (ring.reduced (5.0f, 5.0f), 3.5f);
        }
    }

    // --- LEARN status plate on the throne seat --------------------------
    // Fix round 3: the NEW cushion front spans (495, 348)..
    // (705, 390) - the plate is centred (600, 358) on it and
    // capped at 208 wide so it stays on the cushion.
    {
        juce::Font font (juce::FontOptions (12.0f, juce::Font::bold));
        const float textW = juce::GlyphArrangement::getStringWidth (font, learnStatusText);
        const float plateW = juce::jmin (textW + 26.0f, 208.0f);
        auto plate = juce::Rectangle<float> (600.0f - plateW * 0.5f, 358.0f, plateW, 24.0f);
        g.setColour (juce::Colour (0xff0a0806).withAlpha (0.88f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (status == 2 ? ThroneColours::red : ThroneColours::goldDeep);
        g.drawRoundedRectangle (plate, 6.0f, 1.2f);
        g.setColour (ThroneColours::gold);
        g.setFont (font);
        g.drawText (learnStatusText, plate, juce::Justification::centred, false);
    }

    // --- COMPARE status line under the A / B plates ----------------------
    // Centred on the pair (x 974 - the printed plates span
    // 848..1100 after the fix-round-3 re-measure). The NEW face
    // leaves no empty strip under the plates: the printed
    // COMPARE caption strips end at y ~556 and the pair's panel
    // bottom border runs at y 563..569, so the line is a slim
    // plaque (18 high, y 558) laid across that border, centred
    // under the pair - it names the active side in words, so
    // which sound he is hearing is never in doubt.
    {
        juce::Font font (juce::FontOptions (10.5f, juce::Font::bold));
        const float textW = juce::GlyphArrangement::getStringWidth (font, abStatusText);
        const float plateW = textW + 24.0f;
        auto plate = juce::Rectangle<float> (974.0f - plateW * 0.5f, 558.0f, plateW, 18.0f);
        g.setColour (juce::Colour (0xff0a0806).withAlpha (0.88f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (plate, 6.0f, 1.2f);
        g.setColour (ThroneColours::gold);
        g.setFont (font);
        g.drawText (abStatusText, plate, juce::Justification::centred, false);
    }
}

void ThroneContent::resized()
{
    // POCKET hero knob, dead centre of the knob printed in the
    // throne back (fix round 3: centre (600, 285) on the NEW face).
    pocketSlider.setBounds (535, 220, 130, 130);

    // Bottom knobs over the printed knobs. Fix round 3 geometry
    // (measured on the NEW baked face, cross-correlation locked):
    // the bounds (kx-38, 380, 76x86) put the L&F's fixed local
    // layout on the print - pill local (18, 2, 40 x 32) lands on
    // the printed number box (design (kx-20, 382, 40 x 32)), disc
    // centre local (38, 56) lands on the printed disc centre
    // (design y 436). Knob x on the NEW face: 336 / 471 / 604 /
    // 738 / 872 (the art's knob row moved right and tightened
    // vs the old face's 310 / 456 / 602 / 747 / 893).
    knockSlider.setBounds (336 - 38, 380, 76, 86);
    glueSlider.setBounds (471 - 38, 380, 76, 86);
    spaceSlider.setBounds (604 - 38, 380, 76, 86);
    airSlider.setBounds (738 - 38, 380, 76, 86);
    rideSlider.setBounds (872 - 38, 380, 76, 86);

    // Preset box over the printed box: (404, 476)..(808, 578)
    // [fix round 3 re-measure on the NEW face - the box is taller
    // than the old face's (88 -> 102) and starts higher; its top
    // edge stays clear of the knob sub-labels printed at
    // y 465..482 on the left/right panels either side of it].
    presetBox.setBounds (404, 476, 404, 102);

    // COMPARE plates over the printed A / B boxes.
    // The PRINTED plates, re-measured on the NEW baked face in
    // fix round 3 (grid overlay fine_plates.png + gold column
    // profiles): A (848,494)..(968,536), B (982,494)..(1100,536).
    // The buttons sit exactly on the printed plates, so the
    // active glow is pinned to the selected plate by construction
    // (the fix-round-1 lesson, carried over).
    abButtonA.setBounds (848, 494, 120, 42);
    abButtonB.setBounds (982, 494, 118, 42);

    // Crown LEARN over the artwork's crown (fix round 3: centre
    // (600, 94), printed extent x 478..712, y 55..132 - the
    // button covers all of it so a click anywhere on the crown
    // lands; the crown sits lower on the NEW face, below the
    // frame's top ornament).
    learnButton.setBounds (482, 40, 236, 108);

    // BYPASS: a functional extra the approved artwork does not
    // print; a small quiet plate on the empty black band left of
    // KNOCK, clear of the panel screw at (120..140, 443..462).
    bypassButton.setBounds (148, 437, 86, 24);
}

//==============================================================================
ThroneEditor::ThroneEditor (ThroneProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);
    content.setSize (ThroneContent::designWidth, ThroneContent::designHeight);

    setResizable (true, true);
    if (auto* constrainer = getConstrainer())
    {
        constrainer->setFixedAspectRatio ((double) ThroneContent::designWidth
                                          / (double) ThroneContent::designHeight);
        setResizeLimits (ThroneContent::designWidth / 2, ThroneContent::designHeight / 2,
                         (int) (ThroneContent::designWidth * 1.5),
                         (int) (ThroneContent::designHeight * 1.5));
    }
    setSize (1200, 600);
}

void ThroneEditor::paint (juce::Graphics& g)
{
    // The picture-frame mat (fix round 2): near-black warm grey
    // behind the shrunken content, so the margin reads as the
    // inside of a frame, not as missing picture.
    g.fillAll (juce::Colour (0xff0b0906));
}

void ThroneEditor::resized()
{
    // Fix round 2 framing (his picture-frame call): the whole
    // design is drawn a little smaller (frameShrink) and centred,
    // so the crown at the top of the design and the status line
    // at the bottom sit INSIDE the window with breathing room at
    // every size - the round-1 editor stretched the face to the
    // window edges, where the host's own window chrome could
    // crowd the crown out of the picture and cut the bottom off.
    // Pure draw-time scaling of the content component: the face
    // image, every overlay and every control shrink together, so
    // all printed/overlay registration is preserved exactly.
    const float scale = juce::jmin ((float) getWidth() / (float) ThroneContent::designWidth,
                                    (float) getHeight() / (float) ThroneContent::designHeight)
                        * frameShrink;
    const float tx = ((float) getWidth()  - (float) ThroneContent::designWidth  * scale) * 0.5f;
    const float ty = ((float) getHeight() - (float) ThroneContent::designHeight * scale) * 0.5f;
    content.setTransform (juce::AffineTransform::scale (scale).translated (tx, ty));
}
