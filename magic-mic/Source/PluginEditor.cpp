#include "PluginEditor.h"

#include <cmath>

namespace
{
    namespace C = MagicMicColours;

    // One shared preset palette (Element Run #48 pattern), used by the
    // spectrum, the LEARN crown jewel and the mic in the window:
    // 0 Sweet Spot gold, 1 Trap King red, 2 Pimp Talk pink-red,
    // 3 King Is Back purple, 4 I'm Still Here ice-blue. The gold frame
    // stays gold regardless of preset.
    inline juce::Colour presetAccentColour (int presetIndex)
    {
        static constexpr juce::uint32 accents[5] = { 0xfff2c14e, 0xffd21f2c, 0xfff06a8a,
                                                     0xff9b5de5, 0xff7ec8e3 };
        return juce::Colour (accents[juce::jlimit (0, 4, presetIndex)]);
    }

    // Mic scheme per preset (BLUEPRINT section 5): the microphone in
    // the big window changes with the preset - body gradient light/dark
    // and jewel colour. 0 gold mic, 1 black mic red jewels, 2 rose-gold
    // mic, 3 royal gold mic purple jewels, 4 silver mic ice-blue jewels.
    struct MicScheme { juce::Colour light, dark, jewel; };
    inline MicScheme micSchemeForPreset (int presetIndex)
    {
        static const MicScheme schemes[5] = {
            { juce::Colour (0xffffe9a8), juce::Colour (0xffc8891a), juce::Colour (0xffd21f2c) },
            { juce::Colour (0xff4a4a52), juce::Colour (0xff0c0c0e), juce::Colour (0xffd21f2c) },
            { juce::Colour (0xfff6c9b8), juce::Colour (0xffb76e79), juce::Colour (0xfff06a8a) },
            { juce::Colour (0xffffefb0), juce::Colour (0xffd4a017), juce::Colour (0xff9b5de5) },
            { juce::Colour (0xfff4f8ff), juce::Colour (0xff9aa7b8), juce::Colour (0xff7ec8e3) },
        };
        return schemes[juce::jlimit (0, 4, presetIndex)];
    }
}

//==============================================================================
// The DGUTTA crown LEARN button - Gutta's locked crown standard, the
// same drawing in every plugin of the family (shared chassis code from
// Gutta Element). An ornate three-point crown with ball finials, three
// jewels and LEARN on its band, drawn as vector paths so it stays sharp
// at any size. GOLD while idle or learning (with a pulsing red halo
// while it listens); the moment a learn pass has been applied it turns
// RED AND BLACK. The LookAndFeel routes any toggle button with
// component ID "crownLearn" here.
namespace crownlearn
{
    inline void drawCrownButton (juce::Graphics& g, juce::ToggleButton& button,
                                 bool learnFinished, bool highlighted,
                                 juce::Colour panelLight, juce::Colour panelEdge,
                                 juce::Colour brandRed, juce::Colour darkRed,
                                 juce::Colour textMain, juce::Colour textDim,
                                 juce::Colour presetAccent = juce::Colour (0xfff2c14e),
                                 const juce::String& bandText = "LEARN")
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
        const bool learning = button.getToggleState() && ! learnFinished;

        // NO PILL - the crown IS the button (family standard). Kept:
        // the crown drawing itself, the pulsing halo while learning,
        // and the LEARN band on the crown.
        juce::ignoreUnused (panelLight, panelEdge, highlighted);

        // Crown geometry: the drawing lives in a 100 x 66 unit space
        // and fills the button in BOTH directions, centred, so the
        // crown is as big as the button allows.
        const float availH = bounds.getHeight() - 8.0f;
        const float availW = bounds.getWidth() - 14.0f;
        const float s = juce::jmax (0.05f, juce::jmin (availH / 66.0f, availW / 100.0f));
        const float crownW = 100.0f * s, crownH = 66.0f * s;
        const float x0 = bounds.getCentreX() - crownW * 0.5f;
        const float y0 = bounds.getCentreY() - crownH * 0.5f;
        const auto tr = juce::AffineTransform::scale (s, s)
                            .followedBy (juce::AffineTransform::translation (x0, y0));

        // Silhouette: three points, ball finials on the tips.
        juce::Path body;
        body.startNewSubPath (4.0f, 46.0f);
        body.lineTo (10.0f, 14.0f);
        body.lineTo (30.0f, 30.0f);
        body.lineTo (50.0f, 8.0f);
        body.lineTo (70.0f, 30.0f);
        body.lineTo (90.0f, 14.0f);
        body.lineTo (96.0f, 46.0f);
        body.closeSubPath();
        body.addEllipse (5.8f, 6.6f, 8.4f, 8.4f);
        body.addEllipse (45.2f, 0.2f, 9.6f, 9.6f);
        body.addEllipse (85.8f, 6.6f, 8.4f, 8.4f);

        // Pulsing red halo while it is listening / learning.
        if (learning)
        {
            const double t = juce::Time::getMillisecondCounterHiRes();
            const float pulse = 0.30f + 0.20f * (float) std::sin (t * 0.006);
            auto glow = body;
            glow.applyTransform (juce::AffineTransform::translation (-50.0f, -33.0f)
                                     .followedBy (juce::AffineTransform::scale (1.07f, 1.07f))
                                     .followedBy (juce::AffineTransform::translation (50.0f, 33.0f))
                                     .followedBy (tr));
            g.setColour (brandRed.withAlpha (pulse));
            g.fillPath (glow);
        }

        // BLUEPRINT: crown ALWAYS visible on READY - gold before LEARN,
        // black-and-red after. The SAME crown path is drawn in both
        // states; only the colours change once a pass has landed.
        juce::ColourGradient grad (learnFinished ? juce::Colour (0xff2b2b31)
                                                 : juce::Colour (0xffffe9a8),
                                   x0, y0,
                                   learnFinished ? juce::Colour (0xff070708)
                                                 : juce::Colour (0xffc8891a),
                                   x0, y0 + crownH, false);
        if (! learnFinished)
            grad.addColour (0.55, juce::Colour (0xfff2c14e));
        g.setGradientFill (grad);
        auto bodyDraw = body;
        bodyDraw.applyTransform (tr);
        g.fillPath (bodyDraw);
        g.setColour (learnFinished ? brandRed : juce::Colour (0xff8a5f0e));
        g.strokePath (bodyDraw, juce::PathStrokeType (2.0f));

        // Jewels: centre jewel uses the preset accent while NOT learned
        // (black-and-red still wins once learned).
        auto drawJewel = [&] (float ux, float uy, float uw, float uh, juce::Colour c)
        {
            juce::Path j;
            j.addEllipse (ux, uy, uw, uh);
            j.applyTransform (tr);
            g.setColour (c);
            g.fillPath (j);
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            g.fillEllipse (x0 + (ux + uw * 0.30f) * s, y0 + (uy + uh * 0.24f) * s,
                           uw * s * 0.22f, uh * s * 0.22f);
        };
        drawJewel (43.5f, 29.0f, 13.0f, 15.0f,
                   learnFinished ? juce::Colour (0xffd21f2c) : presetAccent);
        drawJewel (22.8f, 35.0f, 8.4f, 9.6f,
                   learnFinished ? darkRed : juce::Colour (0xff2f6fd0));
        drawJewel (68.8f, 35.0f, 8.4f, 9.6f,
                   learnFinished ? darkRed : juce::Colour (0xff2fae5f));

        // The band, with LEARN written on it.
        juce::Path band;
        band.addRoundedRectangle (2.0f, 46.0f, 96.0f, 20.0f, 3.0f);
        auto bandDraw = band;
        bandDraw.applyTransform (tr);
        if (learnFinished)
            g.setGradientFill (juce::ColourGradient (brandRed, x0, y0 + 46.0f * s,
                                                     darkRed, x0, y0 + 66.0f * s, false));
        else
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffc8891a), x0, y0 + 46.0f * s,
                                                     juce::Colour (0xff9c6a10), x0, y0 + 66.0f * s, false));
        g.fillPath (bandDraw);
        g.setColour (learnFinished ? darkRed : juce::Colour (0xff8a5f0e));
        g.strokePath (bandDraw, juce::PathStrokeType (1.6f));

        const auto bandRect = juce::Rectangle<float> (x0 + 2.0f * s, y0 + 46.0f * s,
                                                      96.0f * s, 20.0f * s);
        g.setColour (learnFinished ? juce::Colour (0xff0a0a0c) : juce::Colour (0xff2a1a02));
        g.setFont (juce::Font (juce::FontOptions (bandRect.getHeight() * 0.58f, juce::Font::bold)));
        g.drawText (bandText, bandRect, juce::Justification::centred);

        // On a wide button, the button's own text rides beside the crown.
        const float textX = x0 + crownW + 10.0f;
        if (crownW < bounds.getWidth() * 0.60f && bounds.getRight() - textX > 56.0f)
        {
            g.setColour (learnFinished ? brandRed : (learning ? textMain : textDim));
            g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
            g.drawText (button.getButtonText(),
                        juce::Rectangle<float> (textX, bounds.getY(),
                                                bounds.getRight() - textX - 4.0f, bounds.getHeight()),
                        juce::Justification::centredLeft);
        }
    }
}

//==============================================================================
MagicMicLookAndFeel::MagicMicLookAndFeel()
{
    setColour (juce::Slider::rotarySliderFillColourId, C::red);
    setColour (juce::Slider::rotarySliderOutlineColourId, C::panelEdge);
    setColour (juce::Slider::thumbColourId, C::red);
    setColour (juce::Slider::trackColourId, C::red);
    setColour (juce::Slider::backgroundColourId, C::darkRed);
    setColour (juce::ToggleButton::tickColourId, C::red);
    setColour (juce::ToggleButton::textColourId, C::textMain);
    setColour (juce::Label::textColourId, C::textMain);
}

juce::Font MagicMicLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    // Preset box pops - bold 14 pt gold text on black (family standard).
    return juce::Font (juce::FontOptions (14.0f, juce::Font::bold));
}

void MagicMicLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y,
                                            int width, int height,
                                            float sliderPos, float startAngle,
                                            float endAngle, juce::Slider& slider)
{
    auto bounds = juce::Rectangle<float> ((float) x, (float) y,
                                          (float) width, (float) height).reduced (3.0f);
    auto centre = bounds.getCentre();
    const float outerRadius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const float arcRadius = outerRadius - 7.0f;
    const float knobRadius = arcRadius - 8.0f;
    const float angle = startAngle + sliderPos * (endAngle - startAngle);

    // Gold pill number ABOVE the knob, ALWAYS visible (blueprint): the
    // large gold pill is drawn on every repaint, so a learned value is
    // visible the moment it lands - no hovering needed.
    {
        const juce::String valueText = slider.getTextFromValue (slider.getValue());
        g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        const float pillW = juce::jmin (bounds.getWidth(),
                                        (float) g.getCurrentFont().getStringWidth (valueText) + 18.0f);
        auto pill = juce::Rectangle<float> (centre.x - pillW * 0.5f, bounds.getY() + 1.0f,
                                            pillW, 22.0f);
        g.setColour (juce::Colour (0xee0a0a0c));
        g.fillRoundedRectangle (pill, 6.0f);
        g.setColour (juce::Colour (0xfff2c14e));
        g.drawRoundedRectangle (pill, 6.0f, 1.5f);
        g.drawText (valueText, pill, juce::Justification::centred);
    }

    // Tick ring (11 ticks across the sweep)
    g.setColour (C::panelEdge);
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
        const float c = std::cos (a), s = std::sin (a);
        g.drawLine (centre.x + c * (outerRadius - 3.5f), centre.y + s * (outerRadius - 3.5f),
                    centre.x + c * outerRadius,          centre.y + s * outerRadius, 1.4f);
    }

    // Background arc track
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                         startAngle, endAngle, true);
    g.setColour (juce::Colour (0xff26262e));
    g.strokePath (track, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));

    // Value arc (red)
    if (sliderPos > 0.001f)
    {
        juce::Path valueArc;
        valueArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                startAngle, angle, true);
        g.setColour (C::red);
        g.strokePath (valueArc, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    }

    // The knob is a jewel - a faceted diamond with a ruby base, set in
    // a gold rim (family Crown look).
    juce::Rectangle<float> knobBounds (centre.x - knobRadius, centre.y - knobRadius,
                                       knobRadius * 2.0f, knobRadius * 2.0f);
    juce::ColourGradient gem (juce::Colour (0xfff4f8ff), centre.x, knobBounds.getY(),
                              juce::Colour (0xffd21f2c), centre.x, knobBounds.getBottom(), false);
    gem.addColour (0.45, juce::Colour (0xffcfe0ff));
    gem.addColour (0.72, juce::Colour (0xff9db8e8));
    g.setGradientFill (gem);
    g.fillEllipse (knobBounds);
    g.setColour (juce::Colour (0xfff2c14e));
    g.drawEllipse (knobBounds, 2.0f);
    g.setColour (C::darkRed);
    g.drawEllipse (knobBounds.expanded (1.5f), 1.0f);

    // Facets: lines from the centre stone out to the rim, and a small
    // diamond table in the middle, so the gem reads as cut, not flat.
    const float facetR = knobRadius * 0.92f;
    g.setColour (juce::Colours::white.withAlpha (0.45f));
    for (int i = 0; i < 6; ++i)
    {
        const float a = juce::MathConstants<float>::pi * (float) i / 3.0f;
        g.drawLine (centre.x, centre.y,
                    centre.x + std::cos (a) * facetR, centre.y + std::sin (a) * facetR, 1.0f);
    }
    juce::Path table;
    const float t = knobRadius * 0.34f;
    table.startNewSubPath (centre.x, centre.y - t);
    table.lineTo (centre.x + t, centre.y);
    table.lineTo (centre.x, centre.y + t);
    table.lineTo (centre.x - t, centre.y);
    table.closeSubPath();
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.fillPath (table);
    g.setColour (juce::Colour (0xff8a5f0e));
    g.strokePath (table, juce::PathStrokeType (1.0f));

    // Sparkles on the gem
    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.fillEllipse (centre.x - knobRadius * 0.45f, centre.y - knobRadius * 0.55f, 3.0f, 3.0f);
    g.fillEllipse (centre.x + knobRadius * 0.30f, centre.y - knobRadius * 0.25f, 2.0f, 2.0f);

    // Pointer (gold, on the jewel)
    juce::Path pointer;
    pointer.addRoundedRectangle (-1.8f, -knobRadius * 0.94f, 3.6f, knobRadius * 0.62f, 1.8f);
    pointer.applyTransform (juce::AffineTransform::rotation (angle)
                                .translated (centre.x, centre.y));
    g.setColour (juce::Colour (0xfff2c14e));
    g.fillPath (pointer);

    // Centre cap: a ruby set in gold
    g.setColour (juce::Colour (0xffd21f2c));
    g.fillEllipse (centre.x - 3.0f, centre.y - 3.0f, 6.0f, 6.0f);
    g.setColour (juce::Colour (0xfff2c14e));
    g.drawEllipse (centre.x - 3.0f, centre.y - 3.0f, 6.0f, 6.0f, 1.0f);
}

void MagicMicLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y,
                                            int width, int height, float sliderPos,
                                            float minSliderPos, float maxSliderPos,
                                            juce::Slider::SliderStyle, juce::Slider&)
{
    const float trackY = (float) y + (float) height * 0.5f;

    g.setColour (juce::Colour (0xff26262e));
    g.fillRoundedRectangle ((float) x, trackY - 2.5f, (float) width, 5.0f, 2.5f);

    if (sliderPos > minSliderPos)
    {
        g.setColour (C::red);
        g.fillRoundedRectangle ((float) x, trackY - 2.5f, sliderPos - (float) x, 5.0f, 2.5f);
    }

    juce::Rectangle<float> thumb (sliderPos - 6.0f, (float) y + 1.0f, 12.0f, (float) height - 2.0f);
    g.setColour (C::panelLight);
    g.fillRoundedRectangle (thumb, 3.0f);
    g.setColour (C::red);
    g.drawRoundedRectangle (thumb, 3.0f, 1.2f);

    juce::ignoreUnused (maxSliderPos);
}

void MagicMicLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                            bool highlighted, bool)
{
    // The crown LEARN button draws itself here. No pill behind it -
    // the crown IS the button (family standard).
    if (button.getComponentID() == "crownLearn")
    {
        crownlearn::drawCrownButton (g, button, learnFinished, highlighted,
                                     C::panelLight, C::panelEdge, C::red, C::darkRed,
                                     C::textMain, C::textDim, presetAccent, "LEARN");
        return;
    }

    auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = button.getToggleState();

    if (on)
    {
        g.setGradientFill (juce::ColourGradient (C::red, bounds.getX(), bounds.getY(),
                                                 C::darkRed, bounds.getX(), bounds.getBottom(),
                                                 false));
        g.fillRoundedRectangle (bounds, bounds.getHeight() * 0.5f);
        g.setColour (C::textMain);
    }
    else
    {
        g.setColour (C::panelLight);
        g.fillRoundedRectangle (bounds, bounds.getHeight() * 0.5f);
        g.setColour (highlighted ? C::darkRed : C::panelEdge);
    }
    g.drawRoundedRectangle (bounds, bounds.getHeight() * 0.5f, 1.2f);

    // LED dot
    const float dotR = 4.0f;
    const float dotX = bounds.getX() + 13.0f;
    const float dotY = bounds.getCentreY();
    g.setColour (on ? C::textMain : juce::Colour (0xff4a4a52));
    g.fillEllipse (dotX - dotR, dotY - dotR, dotR * 2.0f, dotR * 2.0f);

    g.setColour (on ? C::textMain : C::textDim);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText (button.getButtonText(),
                bounds.withLeft (bounds.getX() + 22.0f),
                juce::Justification::centredLeft);
}

//==============================================================================
// The king-staff microphone, drawn lying sideways in the centre window
// (the approved Magic Mic cover): a jeweled vintage mic body running
// horizontally - crown base on the left, grille head on the right -
// coloured by the preset scheme. Gold hardware ties it to the frame
// for every preset.
static void drawKingStaffMic (juce::Graphics& g, juce::Rectangle<float> area,
                              int presetIndex)
{
    const auto scheme = micSchemeForPreset (presetIndex);
    const float cx = area.getCentreX();
    const float cy = area.getCentreY();
    const float micW = area.getWidth() * 0.86f;
    const float micH = area.getHeight() * 0.46f;
    const float x0 = cx - micW * 0.5f;
    const float y0 = cy - micH * 0.5f;

    // Soft shadow under the mic.
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (x0 + micW * 0.06f, y0 + micH * 0.92f, micW * 0.88f, micH * 0.22f);

    // Crown base at the left end: a small three-point crown standing
    // as the mic's tail mount, in the scheme's metal.
    {
        juce::Path crown;
        crown.startNewSubPath (4.0f, 46.0f);
        crown.lineTo (10.0f, 14.0f);
        crown.lineTo (30.0f, 30.0f);
        crown.lineTo (50.0f, 8.0f);
        crown.lineTo (70.0f, 30.0f);
        crown.lineTo (90.0f, 14.0f);
        crown.lineTo (96.0f, 46.0f);
        crown.closeSubPath();
        crown.addRoundedRectangle (2.0f, 46.0f, 96.0f, 20.0f, 3.0f);
        const float cs = (micH * 1.05f) / 66.0f;
        crown.applyTransform (juce::AffineTransform::scale (cs, cs)
            .followedBy (juce::AffineTransform::translation (x0 - 52.0f * cs,
                                                             cy - 33.0f * cs)));
        juce::ColourGradient cg (scheme.light, x0, cy - micH * 0.5f,
                                 scheme.dark, x0, cy + micH * 0.5f, false);
        g.setGradientFill (cg);
        g.fillPath (crown);
        g.setColour (juce::Colour (0xfff2c14e));
        g.strokePath (crown, juce::PathStrokeType (1.4f));
    }

    // Mic body: long rounded capsule, scheme gradient along its height.
    auto bodyRect = juce::Rectangle<float> (x0, y0, micW, micH);
    juce::ColourGradient bg (scheme.light, x0, y0, scheme.dark, x0, y0 + micH, false);
    bg.addColour (0.5, scheme.light.interpolatedWith (scheme.dark, 0.35f));
    g.setGradientFill (bg);
    g.fillRoundedRectangle (bodyRect, micH * 0.5f);
    g.setColour (juce::Colour (0xfff2c14e));
    g.drawRoundedRectangle (bodyRect.reduced (0.5f), micH * 0.5f, 1.6f);

    // Gold rings along the staff.
    g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.9f));
    for (float t : { 0.16f, 0.30f, 0.62f })
        g.fillRect (x0 + micW * t, y0 + 2.0f, 3.0f, micH - 4.0f);

    // Grille head (right ~34%): vertical mesh lines + a gold band.
    {
        auto grille = juce::Rectangle<float> (x0 + micW * 0.66f, y0 + micH * 0.08f,
                                              micW * 0.30f, micH * 0.84f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (grille, micH * 0.4f);
        g.setColour (scheme.light.withAlpha (0.85f));
        for (int i = 0; i < 9; ++i)
        {
            const float gx = grille.getX() + grille.getWidth() * (0.08f + 0.105f * (float) i);
            g.drawLine (gx, grille.getY() + 4.0f, gx, grille.getBottom() - 4.0f, 1.2f);
        }
        g.setColour (juce::Colour (0xfff2c14e));
        g.drawRoundedRectangle (grille.reduced (0.5f), micH * 0.4f, 1.4f);
        g.fillRect (grille.getX() - 4.0f, y0 + 2.0f, 3.0f, micH - 4.0f);
    }

    // Jewels studding the body: scheme jewel colour with white sparkle.
    for (int i = 0; i < 5; ++i)
    {
        const float jx = x0 + micW * (0.36f + 0.055f * (float) i);
        const float jy = cy + ((i % 2 == 0) ? -micH * 0.22f : micH * 0.16f);
        const float jr = micH * 0.085f;
        g.setColour (scheme.jewel);
        g.fillEllipse (jx - jr, jy - jr, jr * 2.0f, jr * 2.0f);
        g.setColour (juce::Colour (0xfff2c14e));
        g.drawEllipse (jx - jr, jy - jr, jr * 2.0f, jr * 2.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.fillEllipse (jx - jr * 0.35f, jy - jr * 0.45f, jr * 0.4f, jr * 0.4f);
    }

    // Highlight sheen along the top of the capsule.
    g.setColour (juce::Colours::white.withAlpha (0.20f));
    g.fillRoundedRectangle (x0 + micW * 0.05f, y0 + micH * 0.10f,
                            micW * 0.55f, micH * 0.14f, micH * 0.07f);
}

//==============================================================================
void MagicMicSpectrumPanel::setPresetScheme (int presetIndex)
{
    presetAccent = presetAccentColour (presetIndex);
    repaint();
}

void MagicMicSpectrumPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (C::panel);
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (C::panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);

    auto& state = processor.getValueTreeState();
    const bool bypassed = state.getRawParameterValue ("bypass")->load (std::memory_order_relaxed) > 0.5f;

    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("LIVE EQ - MAGIC MIC SPECTRUM", 14.0f, 7.0f, 320.0f, 18.0f,
                juce::Justification::centredLeft);

    // In / out peak readouts, top right.
    const float inDb = juce::Decibels::gainToDecibels (
        juce::jmax (processor.getInputLevel (0), processor.getInputLevel (1)), -48.0f);
    const float outDb = juce::Decibels::gainToDecibels (
        juce::jmax (processor.getOutputLevel (0), processor.getOutputLevel (1)), -48.0f);
    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("IN " + juce::String (juce::jlimit (-48.0f, 0.0f, inDb), 1)
                + "   OUT " + juce::String (juce::jlimit (-48.0f, 0.0f, outDb), 1) + " dB",
                juce::Rectangle<float> (bounds.getWidth() - 214.0f, 4.0f, 200.0f, 20.0f),
                juce::Justification::centredRight);

    // Plot geometry.
    const juce::Rectangle<float> plot (16.0f, 32.0f,
                                       bounds.getWidth() - 32.0f, bounds.getHeight() - 58.0f);

    g.setColour (C::gridLine);
    for (int i = 1; i < 4; ++i)
    {
        const float y = plot.getY() + plot.getHeight() * (float) i / 4.0f;
        g.drawLine (plot.getX(), y, plot.getRight(), y, 1.0f);
    }

    // 8 live bars from the processor's IIR analysis bank: tall,
    // glowing, accent at the top melting to gold at the bottom, with a
    // peak-hold cap and a smooth gold curve riding the bar tops - the
    // expensive EQ look (BLUEPRINT section 2).
    {
        static constexpr float bandCentreHz[8] = { 65.0f, 135.0f, 265.0f, 525.0f,
                                                   1050.0f, 2100.0f, 4200.0f, 12000.0f };
        const char* bandLabels[8] = { "65", "135", "265", "525", "1k", "2.1k", "4.2k", "12k" };
        const float slotW = plot.getWidth() / 8.0f;
        const float barWidth = slotW * 0.58f;
        const float maxBarH = plot.getHeight();

        juce::Path topCurve;
        for (int i = 0; i < 8; ++i)
        {
            const float db = processor.getSpectrumBandDb (i);
            const float norm = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            spectrumDisplay[i] = juce::jmax (norm, spectrumDisplay[i] * 0.80f);
            spectrumPeak[i] = juce::jmax (spectrumDisplay[i], spectrumPeak[i] * 0.93f);

            const float cx = plot.getX() + slotW * ((float) i + 0.5f);
            const float h = spectrumDisplay[i] * maxBarH;
            if (h > 1.0f)
            {
                auto bar = juce::Rectangle<float> (cx - barWidth * 0.5f,
                                                   plot.getBottom() - h, barWidth, h);
                g.setGradientFill (juce::ColourGradient (presetAccent,
                                                         bar.getX(), bar.getY(),
                                                         juce::Colour (0xfff2c14e),
                                                         bar.getX(), bar.getBottom(), false));
                g.fillRoundedRectangle (bar, 2.0f);
            }
            const float peakH = spectrumPeak[i] * maxBarH;
            if (peakH > 1.0f)
            {
                g.setColour (presetAccent);
                g.fillRect (cx - barWidth * 0.5f, plot.getBottom() - peakH - 2.0f,
                            barWidth, 2.0f);
            }

            const float topY = plot.getBottom() - juce::jmax (h, 2.0f);
            if (i == 0)
                topCurve.startNewSubPath (cx, topY);
            else
                topCurve.lineTo (cx, topY);

            g.setColour (C::textDim);
            g.setFont (juce::Font (juce::FontOptions (9.0f)));
            g.drawText (bandLabels[i], cx - slotW * 0.5f, plot.getBottom() + 4.0f,
                        slotW, 12.0f, juce::Justification::centred);
            juce::ignoreUnused (bandCentreHz);
        }

        // Smooth gold curve over the bar tops.
        g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.25f));
        g.strokePath (topCurve, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        g.setColour (juce::Colour (0xfff2c14e));
        g.strokePath (topCurve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    }

    if (bypassed)
    {
        g.setColour (C::textDim.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        g.drawText ("BYPASSED", plot, juce::Justification::centred);
    }
}

//==============================================================================
MagicMicContent::MagicMicContent (MagicMicProcessor& p)
    : processor (p),
      spectrumPanel (p)
{
    setLookAndFeel (&lookAndFeel);

    auto setupKnob = [this] (juce::Slider& slider, juce::Label& label,
                             const juce::String& name)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 18);
        slider.setColour (juce::Slider::textBoxTextColourId, C::textMain);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        label.setText (name, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        label.setJustificationType (juce::Justification::centred);
        // Knob names in gold, like the titles (family look).
        label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (label);
    };

    setupKnob (driveSlider, driveLabel, "DRIVE");
    setupKnob (bodySlider, bodyLabel, "BODY");
    setupKnob (airSlider, airLabel, "AIR");
    setupKnob (deessSlider, deessLabel, "DE-ESS");
    setupKnob (inputSlider, inputLabel, "INPUT");
    setupKnob (outputSlider, outputLabel, "OUTPUT");
    setupKnob (mixSlider, mixLabel, "MIX");
    setupKnob (reverbSlider, reverbLabel, "REVERB");
    setupKnob (delaySlider, delayLabel, "DELAY");
    setupKnob (characterSlider, characterLabel, "CHARACTER");
    setupKnob (rideSlider, rideLabel, "GAIN RIDE");
    setupKnob (memorySlider, memoryLabel, "VOICE MEMORY");
    // The two long names run smaller so they fit their knob column.
    characterLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    rideLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    memoryLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));

    // Little two-word down/up sublabel under EVERY knob, in small gold
    // letters - EXACT blueprint wording, down = one thing, up = the
    // other. Never left out.
    auto setupSublabel = [this] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (8.5f, juce::Font::bold)));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (label);
    };
    setupSublabel (driveSubLabel,     "down clean / up grit");
    setupSublabel (bodySubLabel,      "down thin / up full");
    setupSublabel (airSubLabel,       "down dark / up bright");
    setupSublabel (deessSubLabel,     "down off / up smooth");
    setupSublabel (inputSubLabel,     "down quiet / up loud");
    setupSublabel (outputSubLabel,    "down quiet / up loud");
    setupSublabel (mixSubLabel,       "down dry / up wet");
    setupSublabel (reverbSubLabel,    "down dry / up big");
    setupSublabel (delaySubLabel,     "down off / up echo");
    setupSublabel (characterSubLabel, "down intimate / up big stage");
    setupSublabel (rideSubLabel,      "down off / up steady");
    setupSublabel (memorySubLabel,    "down slow learn / up fast learn");

    // MIC + SPACE strip combos: items come from the parameters
    // themselves, so the lists can never drift from the processor.
    auto& state = processor.getValueTreeState();
    auto setupStrip = [this, &state] (juce::ComboBox& box, juce::Label& label,
                                      const char* paramId, const juce::String& name)
    {
        label.setText (name, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (label);

        if (auto* param = state.getParameter (paramId))
            box.addItemList (param->getAllValueStrings(), 1);
        box.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0a0a0c));
        box.setColour (juce::ComboBox::textColourId, juce::Colour (0xfff2c14e));
        box.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xfff2c14e));
        box.setColour (juce::ComboBox::arrowColourId, C::red);
        box.setColour (juce::ComboBox::buttonColourId, juce::Colour (0xff141418));
        addAndMakeVisible (box);
    };
    setupStrip (modelBox, modelStripLabel, "model", "MODEL");
    setupStrip (reverbPresetBox, reverbStripLabel, "reverbPreset", "REVERB");
    setupStrip (delayPresetBox, delayStripLabel, "delayPreset", "DELAY");

    // Model name label under the mic window (timer keeps it current).
    modelLabel.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    modelLabel.setJustificationType (juce::Justification::centred);
    modelLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
    addAndMakeVisible (modelLabel);

    addAndMakeVisible (bypassButton);

    // Learn: the crown toggle (crown standard) + its status line.
    learnButton.setComponentID ("crownLearn");
    addAndMakeVisible (learnButton);

    learnLabel.setText ("LEARN: PRESS THE CROWN, PLAY YOUR VOCAL - IT TUNES ITSELF TO YOUR MIC.",
                        juce::dontSendNotification);
    learnLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    learnLabel.setJustificationType (juce::Justification::centred);
    learnLabel.setColour (juce::Label::textColourId, C::textDim);
    addAndMakeVisible (learnLabel);

    addAndMakeVisible (spectrumPanel);

    driveAttachment = std::make_unique<SliderAttachment> (state, "drive", driveSlider);
    bodyAttachment = std::make_unique<SliderAttachment> (state, "body", bodySlider);
    airAttachment = std::make_unique<SliderAttachment> (state, "air", airSlider);
    deessAttachment = std::make_unique<SliderAttachment> (state, "deess", deessSlider);
    inputAttachment = std::make_unique<SliderAttachment> (state, "input", inputSlider);
    outputAttachment = std::make_unique<SliderAttachment> (state, "output", outputSlider);
    mixAttachment = std::make_unique<SliderAttachment> (state, "mix", mixSlider);
    reverbAttachment = std::make_unique<SliderAttachment> (state, "reverb", reverbSlider);
    delayAttachment = std::make_unique<SliderAttachment> (state, "delay", delaySlider);
    characterAttachment = std::make_unique<SliderAttachment> (state, "character", characterSlider);
    rideAttachment = std::make_unique<SliderAttachment> (state, "ride", rideSlider);
    memoryAttachment = std::make_unique<SliderAttachment> (state, "memory", memorySlider);
    bypassAttachment = std::make_unique<ButtonAttachment> (state, "bypass", bypassButton);
    learnAttachment = std::make_unique<ButtonAttachment> (state, "learn", learnButton);
    modelAttachment = std::make_unique<ComboBoxAttachment> (state, "model", modelBox);
    reverbPresetAttachment = std::make_unique<ComboBoxAttachment> (state, "reverbPreset", reverbPresetBox);
    delayPresetAttachment = std::make_unique<ComboBoxAttachment> (state, "delayPreset", delayPresetBox);

    // GUTTA preset picker, in the popping gold box at the bottom
    // centre. onChange calls processor.applyPreset - but only for a
    // genuine new pick (see lastAppliedPreset): the attachment
    // restoring the saved preset on window reopen must not reset
    // tweaked knobs. It also applies the preset's visual scheme.
    presetLabel.setText ("PRESET", juce::dontSendNotification);
    presetLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    presetLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
    addAndMakeVisible (presetLabel);

    if (auto* presetParam = state.getParameter ("preset"))
        presetBox.addItemList (presetParam->getAllValueStrings(), 1);
    presetBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0a0a0c));
    presetBox.setColour (juce::ComboBox::textColourId, juce::Colour (0xfff2c14e));
    presetBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xfff2c14e));
    presetBox.setColour (juce::ComboBox::arrowColourId, C::red);
    presetBox.setColour (juce::ComboBox::buttonColourId, juce::Colour (0xff141418));
    addAndMakeVisible (presetBox);

    presetAttachment = std::make_unique<ComboBoxAttachment> (state, "preset", presetBox);
    lastAppliedPreset = juce::jlimit (0, 4, presetBox.getSelectedItemIndex());
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (idx >= 0 && idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            processor.applyPreset (idx);
            applyPresetVisuals (idx);
        }
    };
    // Paint the face in the restored preset's colours on open.
    applyPresetVisuals (lastAppliedPreset);

    // A-B compare box, bottom centre-right next to the preset box.
    // Guarded the same way: a reopen restore must not re-apply.
    abLabel.setText ("A-B", juce::dontSendNotification);
    abLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    abLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
    addAndMakeVisible (abLabel);

    if (auto* abParam = state.getParameter ("ab"))
        abBox.addItemList (abParam->getAllValueStrings(), 1);
    abBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0a0a0c));
    abBox.setColour (juce::ComboBox::textColourId, juce::Colour (0xfff2c14e));
    abBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xfff2c14e));
    abBox.setColour (juce::ComboBox::arrowColourId, C::red);
    abBox.setColour (juce::ComboBox::buttonColourId, juce::Colour (0xff141418));
    addAndMakeVisible (abBox);

    abAttachment = std::make_unique<ComboBoxAttachment> (state, "ab", abBox);
    lastAppliedAB = juce::jlimit (0, 1, abBox.getSelectedItemIndex());
    abBox.onChange = [this]
    {
        const int idx = abBox.getSelectedItemIndex();
        if (idx >= 0 && idx != lastAppliedAB)
        {
            lastAppliedAB = idx;
            processor.applyAB (idx);
        }
    };

    setSize (designWidth, designHeight);
    startTimerHz (30);
}

MagicMicContent::~MagicMicContent()
{
    setLookAndFeel (nullptr);
}

void MagicMicContent::applyPresetVisuals (int presetIndex)
{
    const int idx = juce::jlimit (0, 4, presetIndex);
    lookAndFeel.presetAccent = presetAccentColour (idx);
    spectrumPanel.setPresetScheme (idx);
    // The mic in the window is drawn in paint() from the preset
    // parameter itself; the gold frame is never recoloured.
    repaint();
}

void MagicMicContent::timerCallback()
{
    spectrumPanel.repaint();

    // Host-driven preset changes (automation, session load) recolour
    // the face and re-apply, exactly like a picker pick (Element
    // pattern). A reopen restore matches lastAppliedPreset, so it
    // never re-applies over tweaked knobs.
    if (auto* presetParam = processor.getValueTreeState().getRawParameterValue ("preset"))
    {
        const int idx = juce::jlimit (0, 4, (int) std::round (presetParam->load (std::memory_order_relaxed)));
        if (idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            processor.applyPreset (idx);
            applyPresetVisuals (idx);
        }
    }

    // Host-driven A-B changes apply too, guarded the same way.
    if (auto* abParam = processor.getValueTreeState().getRawParameterValue ("ab"))
    {
        const int idx = juce::jlimit (0, 1, (int) std::round (abParam->load (std::memory_order_relaxed)));
        if (idx != lastAppliedAB)
        {
            lastAppliedAB = idx;
            processor.applyAB (idx);
        }
    }

    // Model name under the mic window follows the model parameter.
    if (auto* modelParam = processor.getValueTreeState().getParameter ("model"))
    {
        const juce::String name = modelParam->getCurrentValueAsText()
                                + "  -  IN THE CHARACTER OF";
        if (modelLabel.getText() != name)
            modelLabel.setText (name, juce::dontSendNotification);
    }

    // Learn: if a pass finalized itself when the transport stopped,
    // switch the toggle back off so the crown tells the truth.
    if (processor.consumeLearnAutoFinalized())
    {
        if (auto* learnParam = processor.getValueTreeState().getParameter ("learn"))
            learnParam->setValueNotifyingHost (0.0f);
    }

    const int learnStatus = processor.getLearnStatus();
    // FINISHED pop: when a pass flips 1 -> 2, the pop frame shows for 3 s.
    if (lastLearnStatus == 1 && learnStatus == 2)
        learnPopUntilMs = juce::Time::getMillisecondCounterHiRes() + 3000.0;
    learnPopActive = learnStatus == 2
        && juce::Time::getMillisecondCounterHiRes() < learnPopUntilMs;
    lastLearnStatus = learnStatus;

    juce::String learnText;
    juce::Colour learnColour = C::textDim;

    if (learnStatus == 1)
    {
        // While learning the status under the crown shows progress %.
        const int pct = juce::jlimit (0, 100,
            (int) std::round (processor.getLearnElapsedSeconds() / 3.0f * 100.0f));
        learnText = "LEARNING... " + juce::String (pct) + "%";
        learnColour = C::red;
    }
    else if (learnStatus == 2)
    {
        learnText = juce::String (juce::CharPointer_UTF8 ("READY \xe2\x80\x94 LEARNED! FINISHED"));
        learnColour = C::red;
    }
    else if (learnStatus == 3)
    {
        learnText = "TOO SHORT - PLAY 3 SECONDS OF VOCAL";
        learnColour = C::textMain;
    }
    else
    {
        learnText = "PRESS THE CROWN + SING";
    }

    if (learnText != lastLearnText)
    {
        lastLearnText = learnText;
        learnLabel.setText (learnText, juce::dontSendNotification);
        learnLabel.setColour (juce::Label::textColourId, learnColour);
    }

    // Crown standard: gold while idle / learning, red and black once a
    // learn pass has been applied (status 2). Repaint while learning so
    // the crown's halo pulses and the red progress line fills.
    lookAndFeel.learnFinished = (learnStatus == 2);
    if (learnStatus == 1)
    {
        learnButton.repaint();
        repaint();
    }
    if (learnPopActive)
        repaint();
}

//==============================================================================
void MagicMicContent::paint (juce::Graphics& g)
{
    const bool learnDone = processor.getLearnStatus() == 2;
    const int presetIndex = juce::jlimit (0, 4,
        (int) std::round (processor.getValueTreeState()
                              .getRawParameterValue ("preset")->load (std::memory_order_relaxed)));

    // Once LEARN has landed, the whole window turns BLACK AND RED and
    // stays that way on reload (learn status is persisted).
    if (learnDone)
        g.fillAll (juce::Colour (0xff050506));
    else
    {
        g.fillAll (C::background);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a0508), 0.0f, 0.0f,
                                                 juce::Colour (0x00000000), 0.0f, 320.0f, false));
        g.fillRect (0, 0, getWidth(), 320);
    }

    // Glamorous studio background (blueprint): warm golden light from
    // the top, red velvet curtain drapes down both sides, sparkling
    // bokeh, and a RECTANGULAR ornate gold frame around the crown and
    // title. (The red sideways-oval design is REJECTED.)
    {
        const float bw = (float) (getWidth());
        const float bh = (float) (getHeight());
        g.setGradientFill (juce::ColourGradient (juce::Colour (0x55ffd98a), bw * 0.5f, 0.0f,
                                                 juce::Colour (0x00000000), bw * 0.5f, 280.0f, false));
        g.fillRect (0, 0, (int) bw, 280);
        for (int side = 0; side < 2; ++side)
        {
            const float cx = side == 0 ? 0.0f : bw - 44.0f;
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a1218), cx, 0.0f,
                                                     juce::Colour (0xff2a0508), cx + 44.0f, 0.0f, false));
            g.fillRect ((int) cx, 0, 44, (int) bh);
            g.setColour (juce::Colour (0x40ff7a6a));
            for (int fold = 0; fold < 4; ++fold)
                g.fillRect ((int) cx + 5 + fold * 11, 0, 3, (int) bh);
        }
        static const float bokeh[][3] = { {0.14f, 0.09f, 9.0f}, {0.24f, 0.05f, 6.0f},
                                          {0.86f, 0.08f, 10.0f}, {0.93f, 0.15f, 6.0f},
                                          {0.66f, 0.04f, 7.0f}, {0.35f, 0.13f, 5.0f},
                                          {0.76f, 0.19f, 5.0f}, {0.06f, 0.22f, 6.0f} };
        for (auto& b : bokeh)
        {
            g.setColour (juce::Colour (0x66ffd98a));
            g.fillEllipse (b[0] * bw - b[2] * 0.5f, b[1] * bh - b[2] * 0.5f, b[2], b[2]);
            g.setColour (juce::Colour (0x55ff3b30));
            g.fillEllipse (b[0] * bw - b[2] * 0.25f, b[1] * bh - b[2] * 0.25f, b[2] * 0.5f, b[2] * 0.5f);
        }
        // Rectangular ornate gold frame around the crown and title.
        g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.85f));
        g.drawRoundedRectangle (juce::Rectangle<float> (52.0f, 6.0f, bw - 104.0f, 118.0f),
                                12.0f, 3.0f);
        g.setColour (juce::Colour (0xffc8891a).withAlpha (0.85f));
        g.drawRoundedRectangle (juce::Rectangle<float> (58.0f, 12.0f, bw - 116.0f, 106.0f),
                                10.0f, 1.5f);
    }
    g.setColour (C::red.withAlpha (learnDone ? 1.0f : 0.30f));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 12.0f,
                            learnDone ? 3.0f : 2.0f);

    // Red top strip
    g.setColour (C::red);
    g.fillRect (0, 0, getWidth(), 4);

    // Gold crown on TOP centre (same three-point silhouette as the
    // LEARN crown). Gold before LEARN - tinted with the preset accent,
    // which is gold for Sweet Spot - red once learned. ALWAYS visible.
    {
        juce::Path crown;
        crown.startNewSubPath (4.0f, 46.0f);
        crown.lineTo (10.0f, 14.0f);
        crown.lineTo (30.0f, 30.0f);
        crown.lineTo (50.0f, 8.0f);
        crown.lineTo (70.0f, 30.0f);
        crown.lineTo (90.0f, 14.0f);
        crown.lineTo (96.0f, 46.0f);
        crown.closeSubPath();
        crown.addEllipse (5.8f, 6.6f, 8.4f, 8.4f);
        crown.addEllipse (45.2f, 0.2f, 9.6f, 9.6f);
        crown.addEllipse (85.8f, 6.6f, 8.4f, 8.4f);
        crown.addRoundedRectangle (2.0f, 46.0f, 96.0f, 20.0f, 3.0f);
        crown.applyTransform (juce::AffineTransform::scale (0.62f, 0.62f)
                                  .followedBy (juce::AffineTransform::translation (449.0f, 4.0f)));
        g.setColour (learnDone ? C::red : presetAccentColour (presetIndex));
        g.fillPath (crown);
    }

    // Title + subtitle, centred.
    g.setColour (learnDone ? C::red : juce::Colour (0xfff2c14e));
    g.setFont (juce::Font (juce::FontOptions (34.0f, juce::Font::bold)));
    g.drawText ("GUTTA MAGIC MIC", 0, 48, getWidth(), 34, juce::Justification::centred);

    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    g.drawText ("DGUTTA912  -  MIC CHARACTER, IN THE CHARACTER OF THE GREATS  -  ANY MIC, YOUR VOICE",
                0, 84, getWidth(), 18, juce::Justification::centred);

    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("CEILING -1.0 dBFS", 0, 102, getWidth(), 14, juce::Justification::centred);

    auto drawPanel = [&] (juce::Rectangle<int> r)
    {
        g.setColour (C::panel);
        g.fillRoundedRectangle (r.toFloat(), 10.0f);
        g.setColour (learnDone ? C::red : C::panelEdge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, learnDone ? 2.0f : 1.0f);
    };

    // Centre window: the king-staff mic lying sideways, coloured by
    // the preset scheme. The window glass is a deep red-black gradient.
    {
        auto win = juce::Rectangle<float> (140.0f, 132.0f, 680.0f, 190.0f);
        juce::ColourGradient glass (juce::Colour (0xff2a0d10), win.getX(), win.getY(),
                                    juce::Colour (0xff0a0508), win.getX(), win.getBottom(), false);
        g.setGradientFill (glass);
        g.fillRoundedRectangle (win, 12.0f);
        g.setColour (juce::Colour (0xfff2c14e));
        g.drawRoundedRectangle (win.reduced (0.5f), 12.0f, 2.0f);
        g.setColour (juce::Colour (0xffc8891a).withAlpha (0.8f));
        g.drawRoundedRectangle (win.reduced (5.0f), 9.0f, 1.0f);

        drawKingStaffMic (g, win.reduced (16.0f, 22.0f), presetIndex);
    }

    // MIC + SPACE strip and the knob-row panel.
    drawPanel ({ 16, 356, 928, 64 });
    drawPanel ({ 16, 436, 928, 196 });

    // Bottom panel behind preset / A-B / crown (the spectrum panel
    // draws its own background, bottom-left).
    drawPanel ({ 448, 648, 496, 216 });

    // The PRESET box POPS: a gold glow halo plus a 2 px gold outline
    // behind the preset box, drawn here so it sits behind the ComboBox.
    {
        auto halo = presetBox.getBounds().toFloat().expanded (3.0f);
        if (! halo.isEmpty())
        {
            g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.35f));
            g.fillRoundedRectangle (halo, 8.0f);
            g.setColour (juce::Colour (0xfff2c14e));
            g.drawRoundedRectangle (halo, 8.0f, 2.0f);
        }
    }

    // LEARN progress: a thin RED line under the LEARN crown that fills
    // left to right while it listens (elapsed / 3 s), and a red frame
    // around the crown for 3 s after it lands (the FINISHED pop).
    {
        const int ls = processor.getLearnStatus();
        if (ls == 1 || ls == 2)
        {
            const float prog = ls == 2 ? 1.0f
                : juce::jlimit (0.0f, 1.0f, processor.getLearnElapsedSeconds() / 3.0f);
            auto btn = learnButton.getBounds().toFloat();
            auto bar = juce::Rectangle<float> (btn.getX(), btn.getBottom() + 6.0f,
                                               btn.getWidth(), 8.0f);
            g.setColour (juce::Colour (0xff202027));
            g.fillRoundedRectangle (bar, 4.0f);
            if (prog > 0.001f)
            {
                g.setGradientFill (juce::ColourGradient (C::red, bar.getX(), bar.getY(),
                                                         C::darkRed, bar.getRight(), bar.getY(), false));
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * prog), 4.0f);
            }
            g.setColour (juce::Colour (0xfff2c14e));
            g.drawRoundedRectangle (bar, 4.0f, 1.0f);
            if (learnPopActive)
            {
                g.setColour (C::red);
                g.drawRoundedRectangle (btn.expanded (3.0f), 10.0f, 3.0f);
            }
        }
    }
}

void MagicMicContent::resized()
{
    // Model name label under the mic window.
    modelLabel.setBounds (140, 326, 680, 20);

    // MIC + SPACE strip (panel y356-420): label over box per group.
    modelStripLabel.setBounds (32, 360, 280, 14);
    modelBox.setBounds (32, 378, 280, 28);
    reverbStripLabel.setBounds (340, 360, 280, 14);
    reverbPresetBox.setBounds (340, 378, 280, 28);
    delayStripLabel.setBounds (648, 360, 280, 14);
    delayPresetBox.setBounds (648, 378, 280, 28);

    // ONE row of 12 knobs (panel y436-632). Column pitch 928/12.
    juce::Slider* sliders[12] = { &driveSlider, &bodySlider, &airSlider, &deessSlider,
                                  &inputSlider, &outputSlider, &mixSlider, &reverbSlider,
                                  &delaySlider, &characterSlider, &rideSlider, &memorySlider };
    juce::Label* labels[12] = { &driveLabel, &bodyLabel, &airLabel, &deessLabel,
                                &inputLabel, &outputLabel, &mixLabel, &reverbLabel,
                                &delayLabel, &characterLabel, &rideLabel, &memoryLabel };
    juce::Label* subs[12] = { &driveSubLabel, &bodySubLabel, &airSubLabel, &deessSubLabel,
                              &inputSubLabel, &outputSubLabel, &mixSubLabel, &reverbSubLabel,
                              &delaySubLabel, &characterSubLabel, &rideSubLabel, &memorySubLabel };
    const float pitch = 928.0f / 12.0f;
    for (int i = 0; i < 12; ++i)
    {
        const int centreX = 16 + (int) (pitch * ((float) i + 0.5f));
        labels[i]->setBounds (centreX - 50, 450, 100, 16);
        sliders[i]->setBounds (centreX - 37, 470, 74, 112);
        subs[i]->setBounds (centreX - 58, 590, 116, 14);
    }

    // Bottom row: spectrum bottom-LEFT.
    spectrumPanel.setBounds (16, 648, 420, 200);

    // PRESET centre in the popping gold box; A-B centre-right under it.
    presetLabel.setBounds (452, 660, 240, 16);
    presetBox.setBounds (452, 680, 240, 34);
    abLabel.setBounds (452, 740, 50, 26);
    abBox.setBounds (506, 738, 150, 30);
    bypassButton.setBounds (452, 800, 150, 28);

    // Crown LEARN in the bottom-RIGHT corner; status label under it.
    learnButton.setBounds (724, 664, 220, 140);
    learnLabel.setBounds (714, 824, 240, 36);
}

//==============================================================================
// Resizable editor shell: the design-size content lives at 960 x 880
// and is scaled to whatever size the host/user picks. The default size
// is 0.85 scale (816 x 748) so the whole face fits a 1280 x 800 screen;
// limits are 50%-150% of design size, aspect locked to design.
MagicMicEditor::MagicMicEditor (MagicMicProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);

    setResizable (true, false);
    if (auto* boundsConstrainer = getConstrainer())
    {
        boundsConstrainer->setFixedAspectRatio ((double) MagicMicContent::designWidth
                                                / (double) MagicMicContent::designHeight);
        boundsConstrainer->setSizeLimits (MagicMicContent::designWidth / 2,
                                          MagicMicContent::designHeight / 2,
                                          (int) (MagicMicContent::designWidth * 1.5),
                                          (int) (MagicMicContent::designHeight * 1.5));
    }
    setResizeLimits (MagicMicContent::designWidth / 2,
                     MagicMicContent::designHeight / 2,
                     (int) (MagicMicContent::designWidth * 1.5),
                     (int) (MagicMicContent::designHeight * 1.5));

    setSize (816, 748);
}

void MagicMicEditor::resized()
{
    const float scale = (float) getWidth() / (float) MagicMicContent::designWidth;
    content.setTransform (juce::AffineTransform::scale (scale));
    content.setBounds (0, 0, MagicMicContent::designWidth,
                       MagicMicContent::designHeight);
}
