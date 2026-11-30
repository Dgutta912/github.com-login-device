#include "PluginEditor.h"

#include <cmath>

namespace
{
    namespace C = CrownMeColours;

    using IIRCoeffs = juce::dsp::IIR::Coefficients<float>;

    float freqToX (float freq, juce::Rectangle<float> plot)
    {
        const float t = std::log2 (freq / 20.0f) / std::log2 (20000.0f / 20.0f);
        return plot.getX() + juce::jlimit (0.0f, 1.0f, t) * plot.getWidth();
    }

    // One shared preset palette (chassis Run 48 pattern, blueprint
    // section 5 colours): 0 gold, 1 red/black, 2 rose/pink-red,
    // 3 purple+gold, 4 ice-blue/silver. The gold frame stays gold.
    inline juce::Colour presetAccentColour (int presetIndex)
    {
        static constexpr juce::uint32 accents[5] = { 0xfff2c14e, 0xffd21f2c, 0xfff06a8a,
                                                     0xff9b5de5, 0xff7ec8e3 };
        return juce::Colour (accents[juce::jlimit (0, 4, presetIndex)]);
    }

    // Draws the crown emblem with THREE gems (one for each of the three
    // plugins inside Crown Me) inside the given rect, in a 100 x 66 unit
    // space. `body` is the fill colour (gold, or black once learned);
    // the three gems are tinted by the preset scheme.
    void drawCrownEmblem (juce::Graphics& g, juce::Rectangle<float> bounds,
                          juce::Colour body, juce::Colour gemCentre,
                          juce::Colour gemLeft, juce::Colour gemRight,
                          bool learned)
    {
        const float s = juce::jmax (0.05f, juce::jmin (bounds.getHeight() / 66.0f,
                                                       bounds.getWidth() / 100.0f));
        const float crownW = 100.0f * s, crownH = 66.0f * s;
        const float x0 = bounds.getCentreX() - crownW * 0.5f;
        const float y0 = bounds.getCentreY() - crownH * 0.5f;
        const auto tr = juce::AffineTransform::scale (s, s)
                            .followedBy (juce::AffineTransform::translation (x0, y0));

        juce::Path crownPath;
        crownPath.startNewSubPath (4.0f, 46.0f);
        crownPath.lineTo (10.0f, 14.0f);
        crownPath.lineTo (30.0f, 30.0f);
        crownPath.lineTo (50.0f, 8.0f);
        crownPath.lineTo (70.0f, 30.0f);
        crownPath.lineTo (90.0f, 14.0f);
        crownPath.lineTo (96.0f, 46.0f);
        crownPath.closeSubPath();
        crownPath.addEllipse (5.8f, 6.6f, 8.4f, 8.4f);
        crownPath.addEllipse (45.2f, 0.2f, 9.6f, 9.6f);
        crownPath.addEllipse (85.8f, 6.6f, 8.4f, 8.4f);
        crownPath.applyTransform (tr);

        if (learned)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b2b31), x0, y0,
                                                     juce::Colour (0xff070708), x0, y0 + crownH, false));
        }
        else
        {
            juce::ColourGradient grad (juce::Colour (0xffffe9a8), x0, y0,
                                       juce::Colour (0xffc8891a), x0, y0 + crownH, false);
            grad.addColour (0.55, body);
            g.setGradientFill (grad);
        }
        g.fillPath (crownPath);
        g.setColour (learned ? C::red : juce::Colour (0xff8a5f0e));
        g.strokePath (crownPath, juce::PathStrokeType (2.0f));

        auto drawGem = [&] (float ux, float uy, float uw, float uh, juce::Colour c)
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
        // The three gems: one for Radio Ready, one for Vocal King, one
        // for Gutta Element - all three inside this one crown.
        drawGem (43.5f, 29.0f, 13.0f, 15.0f, learned ? juce::Colour (0xffd21f2c) : gemCentre);
        drawGem (22.8f, 35.0f, 8.4f, 9.6f,  learned ? C::darkRed : gemLeft);
        drawGem (68.8f, 35.0f, 8.4f, 9.6f,  learned ? C::darkRed : gemRight);

        // Band under the gems.
        juce::Path band;
        band.addRoundedRectangle (2.0f, 46.0f, 96.0f, 20.0f, 3.0f);
        band.applyTransform (tr);
        if (learned)
            g.setGradientFill (juce::ColourGradient (C::red, x0, y0 + 46.0f * s,
                                                     C::darkRed, x0, y0 + 66.0f * s, false));
        else
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffc8891a), x0, y0 + 46.0f * s,
                                                     juce::Colour (0xff9c6a10), x0, y0 + 66.0f * s, false));
        g.fillPath (band);
    }
}

// The DGUTTA crown LEARN button - Gutta's locked crown standard, the same
// drawing in all three plugins. An ornate three-point crown with ball
// finials, three jewels (ruby centre, sapphire, emerald) and LEARN on its
// band, drawn as vector paths so it stays sharp at any size. GOLD while
// idle or learning (with a pulsing red halo while it listens); the moment
// a learn pass has been applied it turns RED AND BLACK. The LookAndFeel
// routes any toggle button with component ID "crownLearn" here.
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

        // Run #48 fix (BLUEPRINT §10 items 3/6): NO PILL — the crown IS
        // the button. The old pill background fill (black once finished,
        // deep red while learning, panel while idle) and its rounded-rect
        // outlines are gone, so nothing sits behind the crown. Kept: the
        // crown drawing itself, the pulsing halo while learning, and the
        // LEARN band on the crown. (Magic Mic reference: the LEARN button
        // is invisible and paint() draws the crown over it.)
        juce::ignoreUnused (panelLight, panelEdge, highlighted);

        // Crown geometry: the drawing lives in a 100 x 66 unit space and
        // is scaled to fit the button height, anchored to the left so a
        // wide button can carry its text beside the crown.
        // Run #33: the crown is the hero of the face (mockup: big gold
        // crown, ~1/3 of the panel). It used to scale to button height only
        // and sit left, so in a wide button it was a small pill and the
        // face read as plain. Now it fills the button in BOTH directions
        // and is centred, so the crown is as big as the button allows.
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

        // BLUEPRINT: crown ALWAYS visible on READY — gold before LEARN, black-and-red after.
        // The SAME crown path is drawn in both states (body, jewels and
        // band below); only the colours change once a pass has landed.
        // Body fill: gold gradient - black once the learn has landed.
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

        // Jewels: ruby centre, sapphire left, emerald right - red family
        // once finished. Run #48 fix: the CENTRE jewel uses the preset
        // accent colour while NOT learned (black-and-red still wins once
        // learned — the learned branch below keeps its red).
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

        // On a wide button, the button's own text rides beside the crown
        // at full size so the control always reads clearly.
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
CrownMeLookAndFeel::CrownMeLookAndFeel()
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

juce::Font CrownMeLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    // Run #48 fix: preset box pops — bold 14 pt gold text on black.
    return juce::Font (juce::FontOptions (14.0f, juce::Font::bold));
}

void CrownMeLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y,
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

// Run #46 (blueprint: gold numbers ABOVE the knobs, always visible):
// the value used to pop up only while the mouse was over a knob, so
// after LEARN landed you could not see the numbers change at all.
// The large gold pill is now drawn on every repaint, so a learned
// value is visible the moment it lands - no hovering needed.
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

    // Run #36 (Crown Me look): the knob is a jewel - a faceted diamond
    // with a ruby base, set in a gold rim. The value arc and tick ring
    // above are unchanged.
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

void CrownMeLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y,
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

void CrownMeLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                           bool highlighted, bool)
{
    // The crown LEARN button (Gutta's crown standard) draws itself here.
    // No pill behind it — the crown IS the button (Run #48 fix).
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
void CrownMeEqPanel::setPresetScheme (int presetIndex)
{
    presetAccent = presetAccentColour (presetIndex);
    repaint();
}

void CrownMeEqPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (C::panel);
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (C::panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);

    auto& state = processor.getValueTreeState();
    auto paramVal = [&state] (const char* id)
    {
        return state.getRawParameterValue (id)->load (std::memory_order_relaxed);
    };

    const float elementKnob = paramVal ("element");
    const float vocalKnob = paramVal ("vocal");
    const float airKnob = paramVal ("air");
    const bool bypassed = paramVal ("bypass") > 0.5f;

    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("LIVE EQ - CROWN RESPONSE CURVE", 14.0f, 7.0f, 340.0f, 18.0f,
                juce::Justification::centredLeft);

    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ("ELEMENT " + juce::String (juce::roundToInt (elementKnob)) + "%",
                juce::Rectangle<float> (bounds.getWidth() - 134.0f, 0.0f, 120.0f, 25.0f),
                juce::Justification::centredRight);

    // Plot geometry: log frequency 20 Hz - 20 kHz, +9 / -9 dB. The
    // bottom 26 px carry the IN / OUT / GR readouts.
    const juce::Rectangle<float> plot (40.0f, 32.0f,
                                       bounds.getWidth() - 54.0f, bounds.getHeight() - 88.0f);
    constexpr float topDb = 9.0f, botDb = -9.0f;
    auto dbToY = [&] (float db)
    {
        return plot.getY() + (topDb - db) / (topDb - botDb) * plot.getHeight();
    };

    g.setFont (juce::Font (juce::FontOptions (9.5f)));
    for (float db = botDb; db <= topDb + 0.01f; db += 3.0f)
    {
        const float y = dbToY (db);
        g.setColour (db == 0.0f ? C::red.withAlpha (0.40f) : C::gridLine);
        g.drawLine (plot.getX(), y, plot.getRight(), y, db == 0.0f ? 1.2f : 1.0f);
        g.setColour (C::textDim);
        g.drawText ((db > 0.0f ? "+" : "") + juce::String ((int) db),
                    4.0f, y - 7.0f, 30.0f, 14.0f, juce::Justification::centredRight);
    }

    const float gridFreqs[] = { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f,
                                1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
    const char* gridLabels[] = { "20", "50", "100", "200", "500",
                                 "1k", "2k", "5k", "10k", "20k" };
    for (int i = 0; i < 10; ++i)
    {
        const float x = freqToX (gridFreqs[i], plot);
        g.setColour (C::gridLine);
        g.drawLine (x, plot.getY(), x, plot.getBottom(), 1.0f);
        g.setColour (C::textDim);
        g.drawText (gridLabels[i], x - 15.0f, plot.getBottom() + 3.0f, 30.0f, 14.0f,
                    juce::Justification::centred);
    }

    // LIVE SPECTRUM: 8 bars from the processor's IIR analysis bank,
    // accent at the top, gold at the bottom (chassis Run 48 pattern).
    {
        static constexpr float bandCentreHz[8] = { 65.0f, 135.0f, 265.0f, 525.0f,
                                                   1050.0f, 2100.0f, 4200.0f, 12000.0f };
        const float barWidth = plot.getWidth() / 8.0f * 0.55f;
        const float maxBarH = plot.getHeight() * 0.65f;

        for (int i = 0; i < 8; ++i)
        {
            const float db = processor.getSpectrumBandDb (i);
            const float norm = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            spectrumDisplay[i] = juce::jmax (norm, spectrumDisplay[i] * 0.80f);
            spectrumPeak[i] = juce::jmax (spectrumDisplay[i], spectrumPeak[i] * 0.93f);

            const float cx = freqToX (bandCentreHz[i], plot);
            const float h = spectrumDisplay[i] * maxBarH;
            if (h > 1.0f)
            {
                auto bar = juce::Rectangle<float> (cx - barWidth * 0.5f,
                                                   plot.getBottom() - h, barWidth, h);
                g.setGradientFill (juce::ColourGradient (presetAccent,
                                                         bar.getX(), bar.getY(),
                                                         C::gold,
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
        }
    }

    // EQ curve: the same coefficient factories the processor runs for
    // the static stages (vocal peak, Element curve, air shelf).
    double sampleRate = processor.getSampleRate();
    if (sampleRate < 1000.0)
        sampleRate = 44100.0;

    const float amount = juce::jlimit (0.0f, 1.5f, elementKnob / 100.0f * 1.5f);
    auto vocalCoeffs = IIRCoeffs::makePeakFilter (sampleRate, 3500.0, 0.7,
        juce::Decibels::decibelsToGain ((vocalKnob - 50.0f) * 0.1f));
    auto charLowCoeffs = IIRCoeffs::makeLowShelf (sampleRate, 100.0, 0.7,
        juce::Decibels::decibelsToGain (2.2f * amount));
    auto charMidCoeffs = IIRCoeffs::makePeakFilter (sampleRate, 650.0, 0.55,
        juce::Decibels::decibelsToGain (4.0f * amount));
    auto charHighCoeffs = IIRCoeffs::makeHighShelf (sampleRate, 13000.0, 0.7,
        juce::Decibels::decibelsToGain (-1.2f * amount));
    auto airCoeffs = IIRCoeffs::makeHighShelf (sampleRate, 10000.0, 0.7,
        juce::Decibels::decibelsToGain ((airKnob - 50.0f) * 0.14f));

    auto magnitudeDbAt = [&] (double freq)
    {
        const double mag = vocalCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * charLowCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * charMidCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * charHighCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * airCoeffs->getMagnitudeForFrequency (freq, sampleRate);
        return juce::jlimit (botDb - 2.0f, topDb + 2.0f,
                             juce::Decibels::gainToDecibels ((float) mag, -60.0f));
    };

    constexpr int numPoints = 220;
    juce::Path curve;
    for (int i = 0; i < numPoints; ++i)
    {
        const float t = (float) i / (float) (numPoints - 1);
        const double freq = 20.0 * std::pow (1000.0, (double) t);
        const float x = plot.getX() + t * plot.getWidth();
        const float y = dbToY (magnitudeDbAt (freq));
        if (i == 0)
            curve.startNewSubPath (x, y);
        else
            curve.lineTo (x, y);
    }

    const juce::Colour curveColour = bypassed ? C::textDim : presetAccent;

    juce::Path fill = curve;
    fill.lineTo (plot.getRight(), plot.getBottom());
    fill.lineTo (plot.getX(), plot.getBottom());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (curveColour.withAlpha (bypassed ? 0.05f : 0.16f),
                                             plot.getX(), plot.getY(),
                                             curveColour.withAlpha (0.01f),
                                             plot.getX(), plot.getBottom(), false));
    g.fillPath (fill);
    g.setColour (curveColour.withAlpha (0.22f));
    g.strokePath (curve, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
    g.setColour (curveColour);
    g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));

    if (bypassed)
    {
        g.setColour (C::textDim.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        g.drawText ("BYPASSED", plot, juce::Justification::centred);
    }

    // Readouts under the plot: IN / OUT peaks + glue / limiter GR.
    displayIn = juce::jmax (juce::jmax (processor.getInputLevel (0),
                                        processor.getInputLevel (1)), displayIn * 0.82f);
    displayOut = juce::jmax (juce::jmax (processor.getOutputLevel (0),
                                         processor.getOutputLevel (1)), displayOut * 0.82f);
    const float inDb = juce::jlimit (-48.0f, 0.0f,
        juce::Decibels::gainToDecibels (juce::jmax (displayIn, 1.0e-5f), -48.0f));
    const float outDb = juce::jlimit (-48.0f, 0.0f,
        juce::Decibels::gainToDecibels (juce::jmax (displayOut, 1.0e-5f), -48.0f));

    const float ry = bounds.getHeight() - 24.0f;
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.setColour (C::textDim);
    g.drawText ("IN " + juce::String (inDb, 1) + " dB", 14.0f, ry, 110.0f, 16.0f,
                juce::Justification::centredLeft);
    g.drawText ("OUT " + juce::String (outDb, 1) + " dB", 130.0f, ry, 120.0f, 16.0f,
                juce::Justification::centredLeft);
    g.setColour (C::red);
    g.drawText ("GLUE -" + juce::String (processor.getGlueGainReductionDb(), 1) + " dB",
                256.0f, ry, 130.0f, 16.0f, juce::Justification::centredLeft);
    g.drawText ("LIMIT -" + juce::String (processor.getLimiterGainReductionDb(), 1) + " dB",
                bounds.getWidth() - 144.0f, ry, 130.0f, 16.0f,
                juce::Justification::centredRight);
}

//==============================================================================
CrownMeContent::CrownMeContent (CrownMeProcessor& p)
    : processor (p),
      eqPanel (p)
{
    setLookAndFeel (&lookAndFeel);

    auto setupKnob = [this] (juce::Slider& slider, juce::Label& label,
                             const juce::String& name)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible (slider);

        label.setText (name, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, C::gold);
        addAndMakeVisible (label);
    };

    setupKnob (inputSlider, inputLabel, "INPUT");
    setupKnob (cleanSlider, cleanLabel, "CLEAN");
    setupKnob (pocketSlider, pocketLabel, "POCKET");
    setupKnob (vocalSlider, vocalLabel, "VOCAL");
    setupKnob (elementSlider, elementLabel, "ELEMENT");
    setupKnob (glueSlider, glueLabel, "GLUE");
    setupKnob (airSlider, airLabel, "AIR");
    setupKnob (widthSlider, widthLabel, "WIDTH");
    setupKnob (characterSlider, characterLabel, "CHARACTER");
    setupKnob (rideSlider, rideLabel, "RIDE");
    setupKnob (limitSlider, limitLabel, "LIMIT");
    setupKnob (outputSlider, outputLabel, "OUTPUT");
    characterLabel.setFont (juce::Font (juce::FontOptions (9.5f, juce::Font::bold)));

    // Exact two-word down/up sublabels under EVERY knob, small gold
    // (blueprint rule - never left out). Wording per the Crown Me spec.
    auto setupSublabel = [this] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (7.5f, juce::Font::bold)));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, C::gold);
        addAndMakeVisible (label);
    };
    setupSublabel (inputSubLabel,     "down quiet / up loud");
    setupSublabel (cleanSubLabel,     "down dull / up clear");
    setupSublabel (pocketSubLabel,    "down loose / up locked");
    setupSublabel (vocalSubLabel,     "down back / up front");
    setupSublabel (elementSubLabel,   "down dry / up full");
    setupSublabel (glueSubLabel,      "down loose / up tight");
    setupSublabel (airSubLabel,       "down dark / up bright");
    setupSublabel (widthSubLabel,     "down mono / up wide");
    setupSublabel (characterSubLabel, "down intimate / up big stage");
    setupSublabel (rideSubLabel,      "down off / up steady");
    setupSublabel (limitSubLabel,     "down soft / up hard");
    setupSublabel (outputSubLabel,    "down quiet / up loud");

    addAndMakeVisible (eqPanel);

    // Crown LEARN toggle (crown standard) + its status line.
    learnButton.setComponentID ("crownLearn");
    addAndMakeVisible (learnButton);

    learnLabel.setText ("LEARN: PRESS IT, PLAY THE TRACK - IT SETS CROWN ME TO RADIO LOUDNESS.",
                        juce::dontSendNotification);
    learnLabel.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    learnLabel.setJustificationType (juce::Justification::centred);
    learnLabel.setColour (juce::Label::textColourId, C::textDim);
    addAndMakeVisible (learnLabel);

    addAndMakeVisible (bypassButton);

    auto& state = processor.getValueTreeState();
    inputAttachment     = std::make_unique<SliderAttachment> (state, "input", inputSlider);
    cleanAttachment     = std::make_unique<SliderAttachment> (state, "clean", cleanSlider);
    pocketAttachment    = std::make_unique<SliderAttachment> (state, "pocket", pocketSlider);
    vocalAttachment     = std::make_unique<SliderAttachment> (state, "vocal", vocalSlider);
    elementAttachment   = std::make_unique<SliderAttachment> (state, "element", elementSlider);
    glueAttachment      = std::make_unique<SliderAttachment> (state, "glue", glueSlider);
    airAttachment       = std::make_unique<SliderAttachment> (state, "air", airSlider);
    widthAttachment     = std::make_unique<SliderAttachment> (state, "width", widthSlider);
    characterAttachment = std::make_unique<SliderAttachment> (state, "character", characterSlider);
    rideAttachment      = std::make_unique<SliderAttachment> (state, "ride", rideSlider);
    limitAttachment     = std::make_unique<SliderAttachment> (state, "limit", limitSlider);
    outputAttachment    = std::make_unique<SliderAttachment> (state, "output", outputSlider);
    learnAttachment     = std::make_unique<ButtonAttachment> (state, "learn", learnButton);
    bypassAttachment    = std::make_unique<ButtonAttachment> (state, "bypass", bypassButton);

    // GUTTA preset picker, gold-on-black popping box at the BOTTOM
    // centre (chassis pattern). Items come from the "preset" parameter
    // itself. lastAppliedPreset guards onChange: the attachment
    // restoring the saved preset on reopen must NOT re-apply it over
    // tweaked knobs - only a genuine new pick calls applyPreset.
    presetLabel.setText ("PRESET", juce::dontSendNotification);
    presetLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    presetLabel.setColour (juce::Label::textColourId, C::gold);
    addAndMakeVisible (presetLabel);

    if (auto* presetParam = state.getParameter ("preset"))
        presetBox.addItemList (presetParam->getAllValueStrings(), 1);
    presetBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0a0a0c));
    presetBox.setColour (juce::ComboBox::textColourId, C::gold);
    presetBox.setColour (juce::ComboBox::outlineColourId, C::gold);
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
    applyPresetVisuals (lastAppliedPreset);

    // A-B compare box, centre-right in the bottom row (chassis pattern,
    // same guard as the preset box).
    abLabel.setText ("A-B", juce::dontSendNotification);
    abLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    abLabel.setColour (juce::Label::textColourId, C::gold);
    addAndMakeVisible (abLabel);

    if (auto* abParam = state.getParameter ("ab"))
        abBox.addItemList (abParam->getAllValueStrings(), 1);
    abBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0a0a0c));
    abBox.setColour (juce::ComboBox::textColourId, C::gold);
    abBox.setColour (juce::ComboBox::outlineColourId, C::gold);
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

CrownMeContent::~CrownMeContent()
{
    setLookAndFeel (nullptr);
}

void CrownMeContent::applyPresetVisuals (int presetIndex)
{
    const int idx = juce::jlimit (0, 4, presetIndex);
    lookAndFeel.presetAccent = presetAccentColour (idx);
    eqPanel.setPresetScheme (idx);
    repaint();
}

void CrownMeContent::timerCallback()
{
    eqPanel.repaint();

    // Host-driven preset changes (automation, session load) recolour
    // the face and apply the preset too (chassis guard pattern).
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
    // Same guard for host-driven A-B changes.
    if (auto* abParam = processor.getValueTreeState().getRawParameterValue ("ab"))
    {
        const int idx = juce::jlimit (0, 1, (int) std::round (abParam->load (std::memory_order_relaxed)));
        if (idx != lastAppliedAB)
        {
            lastAppliedAB = idx;
            processor.applyAB (idx);
        }
    }

    if (processor.consumeLearnAutoFinalized())
    {
        if (auto* learnParam = processor.getValueTreeState().getParameter ("learn"))
            learnParam->setValueNotifyingHost (0.0f);
    }

    const int learnStatus = processor.getLearnStatus();
    if (lastLearnStatus == 1 && learnStatus == 2)
        learnPopUntilMs = juce::Time::getMillisecondCounterHiRes() + 3000.0;
    learnPopActive = learnStatus == 2
        && juce::Time::getMillisecondCounterHiRes() < learnPopUntilMs;
    lastLearnStatus = learnStatus;

    juce::String learnText;
    juce::Colour learnColour = C::textDim;

    if (learnStatus == 1)
    {
        const int elapsed = (int) processor.getLearnElapsedSeconds();
        learnText = "LEARN: PLAY YOUR TRACK...  "
                  + juce::String (elapsed / 60) + ":"
                  + juce::String (elapsed % 60).paddedLeft ('0', 2)
                  + "  -  TARGET -14 LUFS";
        learnColour = C::red;
    }
    else if (learnStatus == 2)
    {
        learnText = "READY - LEARNED! FINISHED  -  TRACK MEASURED "
                  + juce::String (processor.getLearnMeasuredLufs(), 1)
                  + " LUFS, SET TO -14";
        learnColour = C::red;
    }
    else if (learnStatus == 3)
    {
        learnText = "LEARN: TOO SHORT - PLAY AT LEAST 3 SECONDS, THEN STOP";
        learnColour = C::textMain;
    }
    else
    {
        learnText = "LEARN: PRESS IT, PLAY THE TRACK - IT SETS CROWN ME TO RADIO LOUDNESS.";
    }

    if (learnPopActive)
        learnText = "READY - LEARNED!  FINISHED  -  ALL THREE PLUGINS, ONE CROWN, AT -14 LUFS";
    if (learnText != lastLearnText)
    {
        lastLearnText = learnText;
        learnLabel.setText (learnText, juce::dontSendNotification);
        learnLabel.setColour (juce::Label::textColourId, learnColour);
    }

    lookAndFeel.learnFinished = (learnStatus == 2);
    if (learnStatus == 1)
        learnButton.repaint();
    if (learnStatus == 1 || learnPopActive)
        repaint();
}

//==============================================================================
void CrownMeContent::paint (juce::Graphics& g)
{
    const bool learnDone = processor.getLearnStatus() == 2;

    // Framed royal face (chassis pattern): glamorous studio backdrop -
    // warm golden light from the top, red velvet curtain drapes both
    // sides, sparkling bokeh, rectangular ornate gold frame. Once LEARN
    // has landed the body turns black and the frame/title go red, and
    // it stays that way on reload (learn status persists).
    if (learnDone)
        g.fillAll (juce::Colour (0xff050506));
    else
    {
        g.fillAll (C::background);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a0508), 0.0f, 0.0f,
                                                 juce::Colour (0x00000000), 0.0f, 320.0f, false));
        g.fillRect (0, 0, getWidth(), 320);
    }

    {
        const float bw = (float) getWidth();
        const float bh = (float) getHeight();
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
        // Rectangular ornate gold frame around the crown and title
        // (double border; the red sideways-oval is REJECTED, blueprint).
        g.setColour (C::gold.withAlpha (0.85f));
        g.drawRoundedRectangle (juce::Rectangle<float> (14.0f, 8.0f, bw - 28.0f, 196.0f),
                                12.0f, 3.0f);
        g.setColour (juce::Colour (0xffc8891a).withAlpha (0.85f));
        g.drawRoundedRectangle (juce::Rectangle<float> (20.0f, 14.0f, bw - 40.0f, 184.0f),
                                10.0f, 1.5f);
    }
    g.setColour (C::red.withAlpha (learnDone ? 1.0f : 0.30f));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 12.0f,
                            learnDone ? 3.0f : 2.0f);
    g.setColour (C::red);
    g.fillRect (0, 0, getWidth(), 4);

    // Big gold crown on TOP, always visible (black-and-red once learned).
    drawCrownEmblem (g, juce::Rectangle<float> (415.0f, 10.0f, 130.0f, 86.0f),
                     presetAccentColour (lastAppliedPreset),
                     presetAccentColour (lastAppliedPreset),
                     juce::Colour (0xff2f6fd0), juce::Colour (0xff2fae5f),
                     learnDone);

    g.setColour (learnDone ? C::red : C::gold);
    g.setFont (juce::Font (juce::FontOptions (38.0f, juce::Font::bold)));
    g.drawText ("CROWN ME", 0, 100, getWidth(), 38, juce::Justification::centred);

    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText ("ALL THREE. ONE CROWN.  -  MASTER BUS",
                0, 140, getWidth(), 18, juce::Justification::centred);

    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("DGUTTA912  -  CEILING -1.0 dBFS  -  TARGET -14 LUFS",
                0, 160, getWidth(), 14, juce::Justification::centred);

    auto drawPanel = [&] (juce::Rectangle<int> r)
    {
        g.setColour (C::panel);
        g.fillRoundedRectangle (r.toFloat(), 10.0f);
        g.setColour (learnDone ? C::red : C::panelEdge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, learnDone ? 2.0f : 1.0f);
    };

    // Centre window: the crown emblem with THREE gems (one per plugin),
    // tinted by the preset scheme; black-and-red once learned.
    drawPanel ({ 240, 216, 480, 176 });
    drawCrownEmblem (g, juce::Rectangle<float> (355.0f, 226.0f, 250.0f, 120.0f),
                     presetAccentColour (lastAppliedPreset),
                     presetAccentColour (lastAppliedPreset),
                     juce::Colour (0xff2f6fd0), juce::Colour (0xff2fae5f),
                     learnDone);
    g.setColour (learnDone ? C::red : C::gold);
    g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    g.drawText ("RADIO READY  x  VOCAL KING  x  GUTTA ELEMENT",
                240, 356, 480, 16, juce::Justification::centred);
    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    g.drawText ("CLEAN + POCKET + PRESENCE + CHARACTER + GLUE + LIMIT - ONE LEARN",
                240, 372, 480, 14, juce::Justification::centred);

    // Knob row panel + bottom panel.
    drawPanel ({ 16, 404, 928, 168 });
    drawPanel ({ 16, 592, 928, 240 });

    // PRESET box pops: gold glow halo + 2 px gold outline behind it.
    {
        auto halo = presetBox.getBounds().toFloat().expanded (3.0f);
        if (! halo.isEmpty())
        {
            g.setColour (C::gold.withAlpha (0.35f));
            g.fillRoundedRectangle (halo, 8.0f);
            g.setColour (C::gold);
            g.drawRoundedRectangle (halo, 8.0f, 2.0f);
        }
    }

    // LEARN progress: thin red line under the bottom-right crown,
    // filling left to right while it listens (elapsed / 3 s), and a
    // red pop frame around the crown for 3 s after it lands.
    {
        const int ls = processor.getLearnStatus();
        if (ls == 1 || ls == 2)
        {
            const float prog = ls == 2 ? 1.0f
                : juce::jlimit (0.0f, 1.0f, processor.getLearnElapsedSeconds() / 3.0f);
            auto bar = juce::Rectangle<float> (716.0f, 768.0f, 216.0f, 8.0f);
            g.setColour (juce::Colour (0xff202027));
            g.fillRoundedRectangle (bar, 4.0f);
            if (prog > 0.001f)
            {
                g.setGradientFill (juce::ColourGradient (C::red, bar.getX(), bar.getY(),
                                                         C::darkRed, bar.getRight(), bar.getY(), false));
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * prog), 4.0f);
            }
            g.setColour (C::gold);
            g.drawRoundedRectangle (bar, 4.0f, 1.0f);
            if (learnPopActive)
            {
                g.setColour (C::red);
                g.drawRoundedRectangle (juce::Rectangle<float> (716.0f, 608.0f, 216.0f, 150.0f).expanded (3.0f),
                                        10.0f, 3.0f);
            }
        }
    }
}

void CrownMeContent::resized()
{
    // ONE row of 12 knobs: cells 76 px wide from x=20 (20 + 12*76 = 932).
    juce::Slider* sliders[12] = { &inputSlider, &cleanSlider, &pocketSlider, &vocalSlider,
                                  &elementSlider, &glueSlider, &airSlider, &widthSlider,
                                  &characterSlider, &rideSlider, &limitSlider, &outputSlider };
    juce::Label* labels[12] = { &inputLabel, &cleanLabel, &pocketLabel, &vocalLabel,
                                &elementLabel, &glueLabel, &airLabel, &widthLabel,
                                &characterLabel, &rideLabel, &limitLabel, &outputLabel };
    juce::Label* subs[12] = { &inputSubLabel, &cleanSubLabel, &pocketSubLabel, &vocalSubLabel,
                              &elementSubLabel, &glueSubLabel, &airSubLabel, &widthSubLabel,
                              &characterSubLabel, &rideSubLabel, &limitSubLabel, &outputSubLabel };
    for (int i = 0; i < 12; ++i)
    {
        const int x = 20 + i * 76;
        labels[i]->setBounds (x - 10, 414, 96, 16);
        sliders[i]->setBounds (x, 432, 76, 106);
        subs[i]->setBounds (x - 22, 542, 120, 12);
    }

    // Bottom row: EQ bottom-LEFT, PRESET centre (popping gold box),
    // A-B centre-right, crown LEARN bottom-RIGHT.
    eqPanel.setBounds (28, 608, 400, 200);

    presetLabel.setBounds (452, 612, 70, 22);
    presetBox.setBounds (452, 638, 230, 34);
    abLabel.setBounds (452, 692, 40, 24);
    abBox.setBounds (496, 690, 150, 28);
    bypassButton.setBounds (452, 748, 140, 28);

    learnButton.setBounds (716, 608, 216, 150);
    learnLabel.setBounds (16, 842, 928, 26);
}

//==============================================================================
// Resizable shell: default ~0.72 scale (691 x 634) fits 1280 x 800;
// limits 50%-150% of design size, aspect locked to the design.
CrownMeEditor::CrownMeEditor (CrownMeProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);

    setResizable (true, false);
    if (auto* boundsConstrainer = getConstrainer())
    {
        boundsConstrainer->setFixedAspectRatio ((double) CrownMeContent::designWidth
                                                / (double) CrownMeContent::designHeight);
        boundsConstrainer->setSizeLimits (CrownMeContent::designWidth / 2,
                                          CrownMeContent::designHeight / 2,
                                          (int) (CrownMeContent::designWidth * 1.5),
                                          (int) (CrownMeContent::designHeight * 1.5));
    }
    setResizeLimits (CrownMeContent::designWidth / 2,
                     CrownMeContent::designHeight / 2,
                     (int) (CrownMeContent::designWidth * 1.5),
                     (int) (CrownMeContent::designHeight * 1.5));

    setSize (691, 634);
}

void CrownMeEditor::resized()
{
    const float scale = (float) getWidth() / (float) CrownMeContent::designWidth;
    content.setTransform (juce::AffineTransform::scale (scale));
    content.setBounds (0, 0, CrownMeContent::designWidth,
                       CrownMeContent::designHeight);
}
