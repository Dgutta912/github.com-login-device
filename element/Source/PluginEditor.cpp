#include "PluginEditor.h"
#include "FaceData.h"

#include <cmath>
#include <vector>

//==============================================================================
// Meter band paths, measured from the approved artwork (segment-band
// centroids extracted from the design picture, design coordinates,
// top to bottom). The live segments follow these paths exactly, so
// the moving meter sits on the printed meter band.
static const juce::Point<float> grArcAnchors[] = {
    { 197.0f, 159.0f }, { 181.0f, 184.0f }, { 170.0f, 215.0f }, { 163.0f, 245.0f },
    { 158.0f, 275.0f }, { 149.0f, 305.0f }, { 141.0f, 335.0f }, { 133.0f, 365.0f },
    { 132.0f, 395.0f }, { 134.0f, 425.0f }, { 139.0f, 455.0f }, { 146.0f, 485.0f },
    { 156.0f, 512.0f }, { 168.0f, 540.0f }, { 184.0f, 562.0f }
};
static const juce::Point<float> outArcAnchors[] = {
    { 1006.0f, 178.0f }, { 1025.0f, 200.0f }, { 1043.0f, 229.0f }, { 1056.0f, 258.0f },
    { 1062.0f, 290.0f }, { 1063.0f, 325.0f }, { 1062.0f, 360.0f }, { 1066.0f, 392.0f },
    { 1065.0f, 425.0f }, { 1063.0f, 458.0f }, { 1058.0f, 490.0f }, { 1043.0f, 518.0f },
    { 1030.0f, 548.0f }, { 1022.0f, 578.0f }, { 1020.0f, 596.0f }
};
static constexpr int numMeterSegments = 30;

// The ELEMENT knob's gold ring radius in the artwork (design px);
// its centre is (597, 358), which the knob slider's bounds encode.
static constexpr float knobRingRadius = 119.0f;

//==============================================================================
ElementLookAndFeel::ElementLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ElementColours::gold);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, ElementColours::textMain);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff14121f));
    setColour (juce::PopupMenu::textColourId, ElementColours::textMain);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a2c10));
    setColour (juce::PopupMenu::highlightedTextColourId, ElementColours::gold);
    setColour (juce::ToggleButton::textColourId, ElementColours::textMain);
    setColour (juce::ToggleButton::tickColourId, ElementColours::gold);
    setColour (juce::ToggleButton::tickDisabledColourId, ElementColours::textDim);
}

void ElementLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPosProportional, float rotaryStartAngle,
                                           float rotaryEndAngle, juce::Slider& slider)
{
    // Only the ELEMENT knob is rotary, and its molten core is the
    // artwork itself. Draw the live parts only: the value arc over
    // the printed tick ring, the pointer on the gold ring, and the
    // value pill under the ring (numbers ALWAYS visible - blueprint).
    if (slider.getComponentID() != "elementKnob")
        return;

    const float scale = (float) width / 250.0f;
    const auto centre = juce::Point<float> ((float) x + (float) width * 0.5f,
                                            (float) y + 130.0f * scale);
    const float angle = rotaryStartAngle
                        + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // Value arc over the tick ring.
    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, 134.0f * scale, 134.0f * scale, 0.0f,
                       rotaryStartAngle, angle, true);
    g.setColour (ElementColours::gold.withAlpha (0.9f));
    g.strokePath (arc, juce::PathStrokeType (3.0f * scale, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    // Pointer: a dark jewel wedge on the gold ring + a gold dot.
    juce::Path pointer;
    pointer.addRoundedRectangle (-4.5f * scale, -knobRingRadius * scale,
                                 9.0f * scale, 34.0f * scale, 4.0f * scale);
    g.setColour (juce::Colour (0xff1c1002));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    g.setColour (ElementColours::gold);
    g.strokePath (pointer, juce::PathStrokeType (1.2f * scale),
                  juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));

    // Value pill at the bottom of the slider bounds (just under the
    // ring, above the printed "ELEMENT" caption).
    auto pill = juce::Rectangle<float> (centre.x - 24.0f * scale,
                                        (float) (y + height) - 25.0f * scale,
                                        48.0f * scale, 19.0f * scale);
    g.setColour (juce::Colour (0xff07060e).withAlpha (0.88f));
    g.fillRoundedRectangle (pill, 5.0f * scale);
    g.setColour (ElementColours::goldDeep);
    g.drawRoundedRectangle (pill, 5.0f * scale, 1.0f);
    g.setColour (ElementColours::gold);
    g.setFont (juce::Font (juce::FontOptions (13.0f * scale, juce::Font::bold)));
    g.drawText (juce::String ((int) std::round (slider.getValue())), pill,
                juce::Justification::centred, false);
}

void ElementLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int, int width, int,
                                           float sliderPos, float, float,
                                           juce::Slider::SliderStyle, juce::Slider& slider)
{
    // LOW / MID / HIGH faders: the track, scale and labels are the
    // artwork. Draw only the moving thumb - a gold jewel bar sized
    // to the thumb printed in the artwork - with the value on it
    // (numbers always visible - blueprint). The slider bounds match
    // the printed track exactly, so the thumb travels the track and
    // never sits on the printed labels below it.
    const float cx = (float) x + (float) width * 0.5f;
    auto thumb = juce::Rectangle<float> (cx - 17.0f, sliderPos - 8.0f, 34.0f, 16.0f);

    g.setColour (juce::Colour (0xff000000).withAlpha (0.45f));
    g.fillRoundedRectangle (thumb.translated (0.0f, 2.0f), 4.0f);
    juce::ColourGradient goldGrad (juce::Colour (0xffffe9a8), thumb.getX(), thumb.getY(),
                                   ElementColours::goldDeep, thumb.getX(), thumb.getBottom(), false);
    g.setGradientFill (goldGrad);
    g.fillRoundedRectangle (thumb, 4.0f);
    g.setColour (juce::Colour (0xff6a4a00));
    g.drawRoundedRectangle (thumb.reduced (0.5f), 4.0f, 1.0f);

    g.setColour (juce::Colour (0xff201203));
    g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    g.drawText (juce::String ((int) std::round (slider.getValue())), thumb,
                juce::Justification::centred, false);
}

void ElementLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                           bool shouldDrawButtonAsHighlighted, bool)
{
    // The LEARN saucer button is fully transparent: the saucer itself
    // is the artwork (its colour is the learn state).
    if (button.getComponentID() == "saucerLearn")
    {
        if (shouldDrawButtonAsHighlighted)
        {
            g.setColour (ElementColours::gold.withAlpha (0.15f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (6.0f));
        }
        return;
    }

    // COMPARE A / B plates: the letters are the artwork. The active
    // side gets a gold highlight; the idle side a dark veil.
    // ROUND-2 (2026-12-04): the active wash was 30% alpha with a
    // 2 px border - too easy to miss at arm's length, one of the
    // honest contributors to "A-B doesn't switch" (DIAGNOSIS.md).
    // The active side is now unmissable: a near-half gold fill, a
    // 3 px bright-gold border, and a solid gold bar along the
    // plate's bottom edge - plus the status line under the plates
    // names the side in words (see ElementContent::paint).
    if (button.getComponentID() == "abA" || button.getComponentID() == "abB")
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
        if (button.getToggleState())
        {
            g.setColour (ElementColours::gold.withAlpha (0.48f));
            g.fillRoundedRectangle (bounds, 6.0f);
            g.setColour (juce::Colour (0xffffd977));
            g.drawRoundedRectangle (bounds, 6.0f, 3.0f);
            auto bar = bounds.withTop (bounds.getBottom() - 6.0f).reduced (7.0f, 0.0f);
            g.setColour (juce::Colour (0xffffd977));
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

    // BYPASS: a functional extra the artwork does not print
    // (blueprint S3, disclosed). Kept deliberately quiet - a
    // translucent dark plate with a thin gold outline and small
    // gold letters, engraved-plate style, so it reads as part of
    // the face instead of a UI pill floating on the nebula.
    auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = button.getToggleState();
    g.setColour (on ? juce::Colour (0xff5a1014).withAlpha (0.75f)
                    : juce::Colour (0xff07060e).withAlpha (0.55f));
    g.fillRoundedRectangle (bounds, 5.0f);
    g.setColour (on ? ElementColours::red : ElementColours::goldDeep);
    g.drawRoundedRectangle (bounds, 5.0f, 1.0f);
    g.setColour (on ? ElementColours::textMain : ElementColours::gold);
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText (button.getButtonText(), bounds, juce::Justification::centred, false);
}

//==============================================================================
// The five GOLDEN ELEMENT presets (ELEMENT-BLUEPRINT S6 - Element's
// own space names, his order 2026-12-03). One list, used by the
// preset box paint and its popup menu.
static const char* const elementPresetNames[] = {
    "GUTTA Big Bang", "GUTTA Supernova", "GUTTA Zero Gravity",
    "GUTTA Meteor", "GUTTA Orbit"
};
static constexpr int numElementPresets = 5;

void ElementPresetBox::paint (juce::Graphics& g)
{
    // The GOLDEN ELEMENT box, drawn as the artwork prints it: a
    // raised black box with an ornate gold border and the name in
    // gold letters, centred. No dropdown arrow, no stock combo look.
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (0xff000000).withAlpha (0.55f));
    g.fillRoundedRectangle (bounds.translated (0.0f, 3.0f), 10.0f);

    juce::ColourGradient face (juce::Colour (0xff1c150a), 0.0f, 0.0f,
                               juce::Colour (0xff0a0803), 0.0f, bounds.getHeight(), false);
    g.setGradientFill (face);
    g.fillRoundedRectangle (bounds, 10.0f);

    g.setColour (hovered ? juce::Colour (0xffffd977) : ElementColours::gold);
    g.drawRoundedRectangle (bounds.reduced (1.5f), 9.0f, 3.0f);
    g.setColour (ElementColours::goldDeep);
    g.drawRoundedRectangle (bounds.reduced (5.5f), 7.0f, 1.2f);

    // Serif face for the name (the design's lettering), resolved
    // from the typefaces ACTUALLY installed - Georgia on macOS,
    // a DejaVu/Liberation Serif on Linux - because asking JUCE 8's
    // text shaper for a typeface name that does not exist on the
    // machine can hand it invalid font data and crash the paint.
    // Falls back to the default bold face if no serif exists.
    static const juce::Font presetFont = []
    {
        const auto names = juce::Font::findAllTypefaceNames();
        for (const auto& name : names)
            if (name.containsIgnoreCase ("georgia"))
                return juce::Font (juce::FontOptions (name, 21.0f, juce::Font::bold));
        for (const auto& name : names)
            if (name.containsIgnoreCase ("serif"))
                return juce::Font (juce::FontOptions (name, 21.0f, juce::Font::bold));
        return juce::Font (juce::FontOptions (21.0f, juce::Font::bold));
    }();

    g.setColour (ElementColours::gold);
    g.setFont (presetFont);
    g.drawText (elementPresetNames[juce::jlimit (0, numElementPresets - 1, currentIndex)],
                bounds, juce::Justification::centred, false);
}

void ElementPresetBox::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    for (int i = 0; i < numElementPresets; ++i)
        menu.addItem (i + 1, elementPresetNames[i], true, i == currentIndex);

    menu.showMenuAsync (juce::PopupMenu::Options {}.withTargetComponent (this)
                                                    .withMinimumWidth (getWidth()),
                        [this] (int result)
                        {
                            if (result > 0 && onSelect != nullptr)
                                onSelect (result - 1);
                        });
}

//==============================================================================
// The live spectrum, painted by the content itself in PARENT
// (design) coordinates - see the note in PluginEditor.h for why the
// transformed child panel is gone. The window printed in the
// artwork is an arc strip following the rim (measured off the
// artwork, round-2 re-fit - see the strip model inside): trace
// points are interpolated between the strip's two edge curves
// with every point inset inside the glass, and the strip outline
// is the clip - the second line of defence. A stroke whose every
// point starts inside the window cannot wander across the face on
// any renderer.
void ElementContent::drawSpectrum (juce::Graphics& g)
{
    juce::Graphics::ScopedSaveState saveState (g);
    // FINE multi-colour traces inside the window printed in the
    // artwork - the design's look. NO opaque fill and NO bars: the
    // printed window (its border, its grid) stays the window; only a
    // whisper of dark tint deepens it so the live traces read.
    const int numBands = 8;

    auto cleanDb = [] (float v)
    {
        // A non-finite band value must read as silence, never as a
        // wild trace point (see feedSpectrum's sanitising).
        return std::isfinite (v) ? juce::jlimit (-70.0f, 0.0f, v) : -70.0f;
    };

    // First paint: snap every trace to the processor's CURRENT band
    // values. Without this the arrays start at 0 dBFS and the peak
    // trace hangs at the top of the window, sinking slowly - a
    // phantom line across the window on every window open.
    if (! spectrumInit)
    {
        spectrumInit = true;
        for (int b = 0; b < numBands; ++b)
            spectrumDisplay[b] = spectrumPeak[b] = spectrumSlow[b]
                = cleanDb (processor.getSpectrumBandDb (b));
    }

    for (int b = 0; b < numBands; ++b)
    {
        const float db = cleanDb (processor.getSpectrumBandDb (b));

        float& fast = spectrumDisplay[b];
        fast += (db - fast) * (db > fast ? 0.7f : 0.12f);

        float& peak = spectrumPeak[b];
        peak = juce::jmax (fast, peak - 0.8f);

        float& slow = spectrumSlow[b];
        slow += (db - slow) * (db > slow ? 0.25f : 0.05f);
    }

    // ROUND-2 RE-FIT (2026-12-04): the trace frame is fitted to the
    // printed glass AS MEASURED off the approved artwork (grid
    // overlays in round2/glass_*.png). The printed window is an arc
    // strip following the rim - NOT the rectangle the old code
    // assumed: top edge (238,598) -> (340,634) -> (443,665), bottom
    // edge (240,652) -> (340,690) -> (441,716), left edge x ~239,
    // right edge x ~442 (design coords). The old frame (origin
    // (176,602), 324 x 96, +5 deg tilt) started ~60 px left of the
    // glass, overshot its right edge by ~50 px, and its clip slashed
    // diagonally across the glass's lower right - so live traces
    // stopped short of the glass's real right end and were cut
    // diagonally mid-glass (round2/DIAGNOSIS.md, defect 3). The
    // strip is now modelled as two quadratic edge curves; every
    // trace point is interpolated between them (u along the strip,
    // v across it, both inset), and the clip is the strip outline
    // itself - traces fill the printed window, end at its real
    // edges, and cannot leave it on any frame.
    auto stripPoint = [] (float u, float v)
    {
        auto bez = [] (juce::Point<float> p0, juce::Point<float> c,
                       juce::Point<float> p2, float t)
        {
            const float s = 1.0f - t;
            return juce::Point<float> (s * s * p0.x + 2.0f * s * t * c.x + t * t * p2.x,
                                       s * s * p0.y + 2.0f * s * t * c.y + t * t * p2.y);
        };
        const auto top = bez ({ 238.0f, 598.0f }, { 339.5f, 636.5f }, { 443.0f, 665.0f }, u);
        const auto bot = bez ({ 240.0f, 652.0f }, { 339.5f, 696.0f }, { 441.0f, 716.0f }, u);
        return top + (bot - top) * v;
    };

    // Clip EVERYTHING painted here to the printed glass (the strip
    // outline), and lay the whisper of dark tint inside it - the
    // printed window (its border, its grid) stays the window.
    {
        juce::Path glass;
        for (int i = 0; i <= 24; ++i)
        {
            const auto p = stripPoint ((float) i / 24.0f, 0.0f);
            if (i == 0) glass.startNewSubPath (p);
            else        glass.lineTo (p);
        }
        for (int i = 24; i >= 0; --i)
            glass.lineTo (stripPoint ((float) i / 24.0f, 1.0f));
        glass.closeSubPath();
        g.reduceClipRegion (glass);
        g.setColour (juce::Colour (0xff04050d).withAlpha (0.22f));
        g.fillPath (glass);
    }

    // Catmull-Rom interpolation of the 8 measured bands into a fine
    // trace (72 segments), mapped -62..-8 dBFS onto the strip's
    // height. Points are built directly in parent coords via
    // stripPoint, inset from the strip's edges (u 0.015..0.985,
    // v 0.05..0.95), so every point starts inside the glass before
    // the clip is even consulted.
    auto makeTrace = [&stripPoint, numBands] (const float* vals)
    {
        juce::Path path;
        const int steps = 72;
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
            const float norm = juce::jlimit (0.0f, 1.0f, (v + 62.0f) / 54.0f);
            const float u = 0.015f + 0.97f * (float) i / (float) steps;
            const auto pt = stripPoint (u, 0.05f + (1.0f - norm) * 0.90f);
            if (i == 0) path.startNewSubPath (pt);
            else        path.lineTo (pt);
        }
        return path;
    };

    auto drawTrace = [&g] (juce::Path& path, juce::Colour col, float width)
    {
        g.setColour (col.withAlpha (0.15f));
        g.strokePath (path, juce::PathStrokeType (width * 3.2f,
                                                  juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
        g.setColour (col);
        g.strokePath (path, juce::PathStrokeType (width,
                                                  juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    };

    // The design's three trace colours: blue echo underneath, green
    // peak line, orange live trace on top - all in parent coords,
    // all inside the strip by construction and by clip.
    auto bluePath  = makeTrace (spectrumSlow);
    auto greenPath = makeTrace (spectrumPeak);
    auto mainPath  = makeTrace (spectrumDisplay);
    drawTrace (bluePath,  juce::Colour (0xff2fb9ff), 1.2f);
    drawTrace (greenPath, juce::Colour (0xff37e08b), 1.2f);
    drawTrace (mainPath,  juce::Colour (0xffff8a2a), 1.5f);
}

//==============================================================================
ElementContent::ElementContent (ElementProcessor& p)
    : processor (p)
{
    setLookAndFeel (&lookAndFeel);

    faceRest    = juce::ImageFileFormat::loadFrom (ElementFaceData::elementFaceRest,
                                                   ElementFaceData::elementFaceRestSize);
    faceWarp    = juce::ImageFileFormat::loadFrom (ElementFaceData::elementFaceWarp,
                                                   ElementFaceData::elementFaceWarpSize);
    faceLearned = juce::ImageFileFormat::loadFrom (ElementFaceData::elementFaceLearned,
                                                   ElementFaceData::elementFaceLearnedSize);

    // Build the nebula-only streak layer from the warp face: every
    // pixel that belongs to the frame, the molten knob, a jewel, the
    // title or the bottom control band is made transparent, so when
    // this layer is drawn (fixed geometry, clipped - see paint())
    // over the static rest face, ONLY the background nebula moves -
    // the approved animation's behaviour and the design law. Face
    // images are 1920 x 1280, design is 1200 x 800 (factor 1.6).
    //
    // ROUND-2 (2026-12-04): the mask edge used to be a HARD 1-px
    // alpha cut. Combined with the old breathing scale, that sharp
    // contour swept across the inner gold moulding and read in LUNA
    // as "the warp jumps into the gold". The mask is now ERODED a
    // few px and FEATHERED (alpha ramp over ~5 design px), so no
    // hard contour exists anywhere and the gold-toned blur baked
    // near the rim is excluded from the layer entirely.
    if (faceWarp.isValid())
    {
        // Force an alpha channel: the decoded warp face is RGB, and
        // on an RGB image the mask writes below would land as opaque
        // BLACK (premultiplied colour at alpha 0) instead of
        // transparency - the first post-fix render showed exactly
        // that (black discs over the knob and jewels).
        faceStreaks = juce::Image (juce::Image::ARGB, faceWarp.getWidth(),
                                   faceWarp.getHeight(), true);
        {
            juce::Graphics fg (faceStreaks);
            fg.drawImageAt (faceWarp, 0, 0);
        }
        juce::Image::BitmapData data (faceStreaks, juce::Image::BitmapData::readWrite);
        auto protect = [] (float dx, float dy)
        {
            // Bottom control band: sliders, labels, spectrum,
            // preset box, COMPARE, saucer all live below y 500.
            if (dy >= 500.0f) return true;
            // Title band.
            if (dy <= 112.0f) return true;
            // Outside the inner oval (the gold frame and beyond).
            const float ox = (dx - 600.0f) / 472.0f, oy = (dy - 400.0f) / 298.0f;
            if (ox * ox + oy * oy > 1.0f) return true;
            // Molten knob disc.
            const float kx = dx - 597.0f, ky = dy - 368.0f;
            if (kx * kx + ky * ky < 178.0f * 178.0f) return true;
            // Jewels: WATER / FIRE / AIR / EARTH / high sparkle.
            static constexpr float jewels[5][3] = {
                { 600.0f, 118.0f, 44.0f }, { 757.0f, 192.0f, 42.0f },
                { 460.0f, 290.0f, 42.0f }, { 757.0f, 417.0f, 42.0f },
                { 757.0f, 318.0f, 40.0f }
            };
            for (auto& j : jewels)
            {
                const float jx = dx - j[0], jy = dy - j[1];
                if (jx * jx + jy * jy < j[2] * j[2]) return true;
            }
            return false;
        };

        // Binary allowed-field (1 = streak may show, 0 = protected),
        // blurred into a soft field, then remapped: alpha reaches 1
        // only ~2.5 design px INSIDE the allowed region (erosion)
        // and ramps smoothly across the boundary (feather).
        const int W = data.width, H = data.height;
        std::vector<float> field ((size_t) W * (size_t) H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                field[(size_t) y * (size_t) W + (size_t) x] =
                    protect ((float) x / 1.6f, (float) y / 1.6f) ? 0.0f : 1.0f;

        // Separable box blur, radius 10 image px (~6 design px),
        // two full passes for a smooth falloff.
        std::vector<float> tmp ((size_t) W * (size_t) H);
        constexpr int kBlurR = 10;
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int y = 0; y < H; ++y)          // horizontal
            {
                auto* row = &field[(size_t) y * (size_t) W];
                auto* out = &tmp[(size_t) y * (size_t) W];
                float acc = 0.0f;
                for (int x = -kBlurR; x <= kBlurR; ++x)
                    acc += row[juce::jlimit (0, W - 1, x)];
                for (int x = 0; x < W; ++x)
                {
                    out[x] = acc / (float) (2 * kBlurR + 1);
                    acc += row[juce::jlimit (0, W - 1, x + kBlurR + 1)]
                         - row[juce::jlimit (0, W - 1, x - kBlurR)];
                }
            }
            for (int x = 0; x < W; ++x)          // vertical
            {
                float acc = 0.0f;
                for (int y = -kBlurR; y <= kBlurR; ++y)
                    acc += tmp[(size_t) juce::jlimit (0, H - 1, y) * (size_t) W + (size_t) x];
                for (int y = 0; y < H; ++y)
                {
                    field[(size_t) y * (size_t) W + (size_t) x] = acc / (float) (2 * kBlurR + 1);
                    acc += tmp[(size_t) juce::jlimit (0, H - 1, y + kBlurR + 1) * (size_t) W + (size_t) x]
                         - tmp[(size_t) juce::jlimit (0, H - 1, y - kBlurR) * (size_t) W + (size_t) x];
                }
            }
        }

        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                const float f = field[(size_t) y * (size_t) W + (size_t) x];
                const float a = juce::jlimit (0.0f, 1.0f, (f - 0.30f) / 0.40f);
                if (a < 0.999f)
                    data.setPixelColour (x, y,
                        data.getPixelColour (x, y).withAlpha (
                            (juce::uint8) juce::roundToInt (a * 255.0f)));
            }
    }

    // Big ELEMENT knob (rotary): the molten core is the artwork; the
    // L&F draws pointer, value arc and value pill over it.
    elementSlider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    elementSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    elementSlider.setComponentID ("elementKnob");
    addAndMakeVisible (elementSlider);

    // LOW / MID / HIGH: vertical faders over the printed tracks.
    for (auto* s : { &lowSlider, &midSlider, &highSlider })
    {
        s->setSliderStyle (juce::Slider::LinearVertical);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible (*s);
    }

    // Preset picker in the GOLDEN ELEMENT box (bottom centre): the
    // custom box component (painted to match the artwork's printed
    // box; its popup menu carries the five presets).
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

    // COMPARE A-B (bottom right of the preset box): two plates over
    // the printed A / B buttons.
    abButtonA.setComponentID ("abA");
    abButtonB.setComponentID ("abB");
    addAndMakeVisible (abButtonA);
    addAndMakeVisible (abButtonB);
    abButtonA.onClick = [this] { selectAB (0); };
    abButtonB.onClick = [this] { selectAB (1); };

    addAndMakeVisible (bypassButton);

    // Saucer LEARN (bottom RIGHT): transparent toggle over the
    // artwork's saucer; the status plate is painted under it.
    learnButton.setComponentID ("saucerLearn");
    addAndMakeVisible (learnButton);

    auto& vts = processor.getValueTreeState();
    elementAttachment = std::make_unique<SliderAttachment> (vts, "element", elementSlider);
    lowAttachment = std::make_unique<SliderAttachment> (vts, "low", lowSlider);
    midAttachment = std::make_unique<SliderAttachment> (vts, "mid", midSlider);
    highAttachment = std::make_unique<SliderAttachment> (vts, "high", highSlider);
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
    // Round-2: seed / reconcile the A-B snapshot before the first
    // timer tick, so a session restored from an older build opens
    // with both COMPARE sides real - the first click can no longer
    // be a silent lights-only flip (see reconcileABOnOpen).
    processor.reconcileABOnOpen();
    refreshABStatusText();
    lastLearnStatus = processor.getLearnStatus();

    setSize (designWidth, designHeight);
    startTimerHz (30);
}

ElementContent::~ElementContent()
{
    setLookAndFeel (nullptr);
}

void ElementContent::selectAB (int index)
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

void ElementContent::refreshABStatusText()
{
    // The B side's name is honest about what B recalls: the LEARNED
    // sound once a pass has landed, the current PRESET before that.
    if (lastAppliedAB == 0)
        abStatusText = "COMPARE: A - YOUR SOUND";
    else
        abStatusText = processor.getLearnStatus() == 2 ? "COMPARE: B - LEARNED"
                                                        : "COMPARE: B - PRESET";
}

void ElementContent::timerCallback()
{
    // Preset discipline (same as A-B below): an external change of
    // the "preset" parameter (host automation / state restore)
    // applies exactly once here; a change made through the box
    // itself has already applied and set the guard in onSelect.
    const int presetIdx = (int) std::round (
        processor.getValueTreeState().getRawParameterValue ("preset")->load());
    if (presetIdx != lastAppliedPreset)
    {
        lastAppliedPreset = presetIdx;
        presetBox.setCurrentIndex (presetIdx);
        processor.applyPreset (presetIdx);
    }

    // Same discipline for A-B: an external change of the "ab"
    // parameter (host automation / state restore) applies once here,
    // never twice.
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

    // LEARN finishing on its own (auto-finish / transport stop) flips
    // the toggle off in the processor; mirror it here.
    if (processor.consumeLearnAutoFinalized())
        learnButton.setToggleState (false, juce::dontSendNotification);

    const int status = processor.getLearnStatus();
    if (status == 1)
    {
        const int secs = (int) processor.getLearnElapsedSeconds();
        learnStatusText = "LEARNING... " + juce::String (secs) + "s";
        warpPhase += 0.35f;
    }
    else if (status == 2)
    {
        learnStatusText = "READY - LEARNED! FINISHED";
    }
    else if (status == 3)
    {
        learnStatusText = "TOO SHORT - TRY AGAIN";
    }
    else
    {
        learnStatusText = "PRESS THE SAUCER";
    }
    if (status != lastLearnStatus)
        refreshABStatusText();   // a landed pass renames the B side
    lastLearnStatus = status;

    // Meter smoothing.
    const float gr = processor.getGainReductionDb();
    grDisplayDb += (gr - grDisplayDb) * 0.4f;
    const float outPeak = juce::jmax (processor.getOutputLevel (0), processor.getOutputLevel (1));
    const float outDb = juce::Decibels::gainToDecibels (outPeak, -70.0f);
    outDisplayDb = juce::jmax (outDb, outDisplayDb - 1.2f);

    repaint();
}

//==============================================================================
juce::Point<float> ElementContent::arcPoint (const juce::Point<float>* anchors, int numAnchors,
                                             float t, juce::Point<float>& tangentOut)
{
    // Catmull-Rom through the anchors (ends duplicated).
    const float scaled = juce::jlimit (0.0f, 0.99999f, t) * (float) (numAnchors - 1);
    const int i = (int) scaled;
    const float f = scaled - (float) i;
    auto P = [anchors, numAnchors] (int idx)
    {
        return anchors[juce::jlimit (0, numAnchors - 1, idx)];
    };
    const auto p0 = P (i - 1), p1 = P (i), p2 = P (i + 1), p3 = P (i + 2);
    auto cr = [f] (float a, float b, float c, float d)
    {
        return 0.5f * ((2.0f * b) + (-a + c) * f + (2.0f * a - 5.0f * b + 4.0f * c - d) * f * f
                       + (-a + 3.0f * b - 3.0f * c + d) * f * f * f);
    };
    auto crd = [f] (float a, float b, float c, float d)
    {
        return 0.5f * ((-a + c) + 2.0f * (2.0f * a - 5.0f * b + 4.0f * c - d) * f
                       + 3.0f * (-a + 3.0f * b - 3.0f * c + d) * f * f);
    };
    tangentOut = { crd (p0.x, p1.x, p2.x, p3.x), crd (p0.y, p1.y, p2.y, p3.y) };
    return { cr (p0.x, p1.x, p2.x, p3.x), cr (p0.y, p1.y, p2.y, p3.y) };
}

void ElementContent::drawArcMeter (juce::Graphics& g, const juce::Point<float>* anchors,
                                   int numAnchors, float norm, bool isGr)
{
    norm = juce::jlimit (0.0f, 1.0f, norm);
    for (int i = 0; i < numMeterSegments; ++i)
    {
        const float t = ((float) i + 0.5f) / (float) numMeterSegments;   // 0 top .. 1 bottom
        const float fromBottom = 1.0f - t;
        juce::Point<float> tangent;
        const auto pos = arcPoint (anchors, numAnchors, t, tangent);
        const float ang = std::atan2 (tangent.y, tangent.x);

        const bool lit = fromBottom <= norm;
        juce::Colour col;
        if (lit)
        {
            if (isGr)
            {
                col = ElementColours::gold.interpolatedWith (ElementColours::molten,
                                                             fromBottom * 0.85f);
            }
            else if (fromBottom < 0.62f) col = juce::Colour (0xff35d461);
            else if (fromBottom < 0.87f) col = ElementColours::gold;
            else                        col = ElementColours::red;
        }
        else
        {
            col = juce::Colour (0xff0a0a10).withAlpha (0.85f);
        }

        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (ang).translated (pos.x, pos.y));
        if (lit)
        {
            g.setColour (col.withAlpha (0.22f));
            g.fillRoundedRectangle (-9.0f, -8.5f, 18.0f, 17.0f, 4.0f);
        }
        g.setColour (col);
        g.fillRoundedRectangle (-7.0f, -5.5f, 14.0f, 11.0f, 3.0f);
        g.restoreState();
    }

    if (! isGr)
    {
        // The -1 CEILING tick at its TRUE position on the -60..0
        // display scale (the ceiling law is absolute - blueprint).
        const float ceilFromBottom = 59.0f / 60.0f;
        juce::Point<float> tangent;
        const auto pos = arcPoint (anchors, numAnchors, 1.0f - ceilFromBottom, tangent);
        const float ang = std::atan2 (tangent.y, tangent.x);
        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (ang).translated (pos.x, pos.y));
        g.setColour (ElementColours::red);
        g.fillRect (-13.0f, -1.5f, 26.0f, 3.0f);
        g.restoreState();
    }
}

//==============================================================================
void ElementContent::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const int status = processor.getLearnStatus();
    const bool learning = status == 1;
    const bool learned = status == 2;

    // --- The approved face ------------------------------------------------
    // The face itself is ALWAYS the static artwork (rest, or the
    // learned variant once a pass has landed). It is never swapped
    // for a warped whole-face image: that was the v5 LUNA failure -
    // the whole editor radially streaked and shook during LEARN,
    // frame, title, preset box and meters included, where the
    // approved animation warps ONLY the background.
    {
        const auto& face = learned && faceLearned.isValid() ? faceLearned : faceRest;
        if (face.isValid())
        {
            // RIM RULE (Gutta, 2026-12-03): "some of the outer space
            // behind the gold, we don't want to see all that. The
            // only thing should be showing is the gold rim of the
            // plugin." The artwork's corners are starfield; outside
            // the rim the window must be plain dark. So: black fill,
            // then the face drawn clipped to the rim's outer ellipse
            // (measured off the artwork: centre (598, 400), semi-axes
            // 574 x 387 design px; clip shrunk 2 px so no space
            // sliver survives at the gold edge). Everything else in
            // this paint (meters sit ON the rim, controls inside it)
            // is drawn after, unclipped. The clip is in design
            // coords, so it holds at every window size.
            g.fillAll (juce::Colours::black);
            juce::Graphics::ScopedSaveState rimClip (g);
            juce::Path rim;
            rim.addEllipse (598.0f - 572.0f, 400.0f - 385.0f,
                            572.0f * 2.0f, 385.0f * 2.0f);
            g.reduceClipRegion (rim);
            g.drawImage (face, bounds, juce::RectanglePlacement::stretchToFit, false);
        }
        else
            g.fillAll (ElementColours::background);
    }

    // Time-travel warp: ONLY the nebula streak layer (faceStreaks -
    // the warp face with the frame, knob, jewels, title and bottom
    // band masked transparent) is drawn over the static face. The
    // saucer stays the crisp gold artwork underneath, the frame and
    // controls never move, and when LEARN ends the layer simply
    // stops being drawn - the background settles back to normal
    // with no jump cut, matching the approved animation.
    //
    // ROUND-2 (2026-12-04): the layer used to be drawn with a
    // BREATHING SCALE (pulse 1.00 -> 1.02) and NO clip - the only
    // thing keeping it off the gold was its own baked mask, so the
    // mask edge swept +-9 design px across the inner edge of the
    // gold moulding ~1.5x/second for the whole pass: the "warp
    // jumps into the gold" Gutta saw in LUNA, root-caused in
    // round2/DIAGNOSIS.md (ring at normalised radius 0.98-1.03 of
    // the protect oval oscillating 6.5-21.3%/frame; freezing the
    // pulse measured 0.00%). Now the layer's geometry is FIXED
    // (scale exactly 1200/1920, no translation, no pulse) and the
    // draw is CLIPPED to an ellipse at 0.97x the protect oval, so
    // no streak pixel can ever land on the moulding - moving or
    // not. Rim motion is now structurally impossible, not tuned.
    if (learning && faceStreaks.isValid())
    {
        juce::Graphics::ScopedSaveState saveState (g);
        juce::Path nebulaClip;
        nebulaClip.addEllipse (600.0f - 472.0f * 0.97f, 400.0f - 298.0f * 0.97f,
                               472.0f * 2.0f * 0.97f, 298.0f * 2.0f * 0.97f);
        g.reduceClipRegion (nebulaClip);
        const float s = 1200.0f / 1920.0f;
        g.setOpacity (0.92f);
        g.drawImageTransformed (faceStreaks, juce::AffineTransform::scale (s, s), false);
        g.setOpacity (1.0f);
    }

    // Gold aura around the saucer while LEARNing - kept TIGHT to the
    // saucer as printed in the artwork (centre 903, 628; the saucer
    // spans 831..975 x 590..666). The previous ellipse was 230 x 130
    // at up to 0.20 alpha and, laid over the smeared warp face, read
    // in LUNA as a big pale smear covering the saucer and part of
    // the COMPARE plates.
    if (learning)
    {
        const float pulse = 0.5f + 0.5f * std::sin (warpPhase * 2.0f);
        g.setColour (ElementColours::gold.withAlpha (0.05f + 0.05f * pulse));
        g.fillEllipse (903.0f - 88.0f, 628.0f - 48.0f, 176.0f, 96.0f);
    }

    // --- Live spectrum traces inside their window -------------------------
    drawSpectrum (g);

    // --- Curved meters over the printed bands -----------------------------
    drawArcMeter (g, grArcAnchors, (int) (sizeof (grArcAnchors) / sizeof (grArcAnchors[0])),
                  grDisplayDb / 12.0f, true);
    drawArcMeter (g, outArcAnchors, (int) (sizeof (outArcAnchors) / sizeof (outArcAnchors[0])),
                  (outDisplayDb + 60.0f) / 60.0f, false);

    // --- LEARN status plate -------------------------------------------------
    // Above the saucer, in the open nebula under the OUT meter's
    // lower end (centre 906, 560, measured clear space). It must
    // NEVER reach the COMPARE A / B plates (they end at x 935,
    // y 694) or the saucer itself (top at y 590): the plate's width
    // is clamped and its position kept inside x 790..1012,
    // y 549..572 for every status text, the long learned line
    // included.
    {
        juce::Font font (juce::FontOptions (11.5f, juce::Font::bold));
        const float textW = juce::GlyphArrangement::getStringWidth (font, learnStatusText);
        const float plateW = juce::jmin (textW + 26.0f, 222.0f);
        const float plateX = juce::jlimit (790.0f, 1012.0f - plateW,
                                           906.0f - plateW * 0.5f);
        auto plate = juce::Rectangle<float> (plateX, 549.0f, plateW, 23.0f);
        g.setColour (juce::Colour (0xff07060e).withAlpha (0.88f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (learned ? ElementColours::red : ElementColours::goldDeep);
        g.drawRoundedRectangle (plate, 6.0f, 1.2f);
        g.setColour (ElementColours::gold);
        g.setFont (font);
        g.drawText (learnStatusText, plate, juce::Justification::centred, false);
    }

    // --- COMPARE status line ------------------------------------------------
    // Round-2: a plate directly under the A / B plates (they span
    // x 808..935, bottoms at y 694/696) naming the active side in
    // words - "COMPARE: A - YOUR SOUND" / "COMPARE: B - LEARNED" -
    // so which sound he is hearing is never in doubt. Centred on
    // the pair (x 871), clear of the preset box (ends x 754), the
    // saucer (bottom y 646) and the footer line (y ~755).
    {
        juce::Font font (juce::FontOptions (11.0f, juce::Font::bold));
        const float textW = juce::GlyphArrangement::getStringWidth (font, abStatusText);
        const float plateW = textW + 24.0f;
        auto plate = juce::Rectangle<float> (871.0f - plateW * 0.5f, 703.0f, plateW, 21.0f);
        g.setColour (juce::Colour (0xff07060e).withAlpha (0.88f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (ElementColours::goldDeep);
        g.drawRoundedRectangle (plate, 6.0f, 1.2f);
        g.setColour (ElementColours::gold);
        g.setFont (font);
        g.drawText (abStatusText, plate, juce::Justification::centred, false);
    }
}

void ElementContent::resized()
{
    // Big ELEMENT knob, dead centre of the artwork's molten knob.
    elementSlider.setBounds (472, 228, 250, 280);

    // LOW / MID / HIGH faders over the printed tracks. Centres
    // measured from the approved artwork: LOW x 459, MID x 597,
    // HIGH x 734; the printed slot runs y 528..612 (pass 3: HIGH
    // was 16 px left of its track and is now on it).
    lowSlider.setBounds (437, 528, 44, 84);
    midSlider.setBounds (575, 528, 44, 84);
    highSlider.setBounds (712, 528, 44, 84);

    // Bottom row - every rectangle measured from the approved
    // artwork (1920 x 1280 face, x0.625 into design coordinates):
    //   spectrum window: an arc strip following the rim, measured
    //     off the artwork (round-2 re-fit): top edge (238,598) ->
    //     (340,634) -> (443,665), bottom edge (240,652) ->
    //     (340,690) -> (441,716). (The corners recorded here before
    //     - (175,591) (494,619) (500,709) (184,681) - were measured
    //     loosely and overshot the glass on both sides; see
    //     round2/DIAGNOSIS.md defect 3.) No component lives there:
    //     drawSpectrum paints the traces in parent coordinates,
    //     interpolated between the strip's edge curves.
    //   preset box: (434, 664) to (756, 738).
    //   COMPARE plates: A (810, 654) 60 x 41; B (875, 650) 58 x 45
    //     (B sits 4 px higher - the plates follow the rim curve).
    //   saucer: centre (903, 628), 144 x 76.
    presetBox.setBounds (436, 666, 318, 70);
    abButtonA.setBounds (808, 652, 62, 44);
    abButtonB.setBounds (873, 648, 62, 46);
    // The saucer button stops at y 646: at its old height (to y 666)
    // this transparent toggle sat ON TOP of the COMPARE plates
    // (A top 652, B top 648) and swallowed clicks aimed at their
    // upper halves - one of the ways "COMPARE doesn't switch" in
    // his LUNA. The dome and centre of the saucer stay clickable.
    learnButton.setBounds (831, 590, 144, 56);

    // BYPASS: a functional extra the approved artwork does not print;
    // a small quiet plate in the free nebula left of the ELEMENT
    // knob, clear of the GR band, the AIR jewel and the spectrum
    // window.
    bypassButton.setBounds (258, 500, 84, 26);
}

//==============================================================================
ElementEditor::ElementEditor (ElementProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);
    content.setSize (ElementContent::designWidth, ElementContent::designHeight);

    setResizable (true, true);
    if (auto* constrainer = getConstrainer())
    {
        constrainer->setFixedAspectRatio ((double) ElementContent::designWidth
                                          / (double) ElementContent::designHeight);
        setResizeLimits (ElementContent::designWidth / 2, ElementContent::designHeight / 2,
                         (int) (ElementContent::designWidth * 1.5),
                         (int) (ElementContent::designHeight * 1.5));
    }
    setSize (1080, 720);
}

void ElementEditor::resized()
{
    const float scale = juce::jmin ((float) getWidth() / (float) ElementContent::designWidth,
                                    (float) getHeight() / (float) ElementContent::designHeight);
    content.setTransform (juce::AffineTransform::scale (scale));
}
