#include "PluginEditor.h"

#include <cmath>

namespace
{
    namespace C = RadioReadyColours;

    using IIRCoeffs = juce::dsp::IIR::Coefficients<float>;

    float freqToX (float freq, juce::Rectangle<float> plot)
    {
        const float t = std::log2 (freq / 20.0f) / std::log2 (20000.0f / 20.0f);
        return plot.getX() + juce::jlimit (0.0f, 1.0f, t) * plot.getWidth();
    }

    // BLUEPRINT §5: preset colour scheme — defined ONCE here and shared
    // by the EQ panel (EqCurvePanel::setPresetScheme) and the LEARN
    // crown centre jewel (RadioReadyLookAndFeel::presetAccent). The
    // gold frame stays gold in every preset.
    inline juce::Colour presetAccentColour (int index)
    {
        switch (juce::jlimit (0, 4, index))
        {
            case 1:  return juce::Colour (0xffd21f2c); // Trap King red
            case 2:  return juce::Colour (0xfff06a8a); // Pimp Talk pink-red
            case 3:  return juce::Colour (0xff9b5de5); // King Is Back purple
            case 4:  return juce::Colour (0xff7ec8e3); // I'm Still Here ice-blue
            case 0:
            default: return juce::Colour (0xfff2c14e); // Sweet Spot gold
        }
    }
}

//==============================================================================
// The DGUTTA crown LEARN button - Gutta's locked crown standard, the same
// drawing in all three plugins. An ornate three-point crown with ball
// finials, three jewels (ruby centre, sapphire, emerald) and LEARN on its
// band, drawn as vector paths so it stays sharp at any size. GOLD while
// idle or learning (with a pulsing red halo while it listens); the moment
// a learn pass has been applied it turns RED AND BLACK. The LookAndFeel
// routes any toggle button with component ID "crownLearn" (LEARN
// TRACK) or "crownListen" (LISTEN) here. Both share this one
// drawing unchanged - including the LEARN band - so the LISTEN
// button's crown also reads LEARN on its band; its own text
// ("LISTEN - AUTO") rides beside the crown.
namespace crownlearn
{
    inline void drawCrownButton (juce::Graphics& g, juce::ToggleButton& button,
                                 bool learnFinished, bool highlighted,
                                 juce::Colour panelLight, juce::Colour panelEdge,
                                 juce::Colour brandRed, juce::Colour darkRed,
                                 juce::Colour textMain, juce::Colour textDim,
                                 juce::Colour presetAccent,
                                 const juce::String& bandText = "LEARN")
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
        const bool learning = button.getToggleState() && ! learnFinished;

        // BLUEPRINT §10 items 3 and 6: NO PILL — the crown IS the
        // button. There is no pill background fill and no frame behind
        // the crown any more (the old pill + gold/red frame fills were
        // removed here); the crown is drawn straight onto the panel,
        // with only the pulsing red halo while learning and the LEARN
        // band on the crown itself. panelLight / panelEdge /
        // highlighted are kept in the signature for the call sites but
        // no longer paint anything here.
        juce::ignoreUnused (highlighted, panelLight, panelEdge);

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

        // BLUEPRINT: crown ALWAYS visible on READY — gold before LEARN, black-and-red after
        // (BLUEPRINT section 2). This is the ONE crown drawing for both
        // states: the same silhouette, jewels and band are drawn whether
        // learnFinished is true or false - only the colours change (gold
        // gradient -> black body with red outline and red band). The
        // LEARN crown button is never hidden and never swapped for a
        // different shape on READY; the window flip to black-and-red in
        // paintContent only repaints the background, panels and title
        // around it. Verified in Run #48: the READY paint path had no
        // separate crown and omitted nothing - this comment marks the
        // guarantee so it is never missed again.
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
        // once finished. BLUEPRINT §5: while NOT learned the centre
        // jewel takes the preset accent colour (gold / red / pink-red /
        // purple / ice-blue); black-and-red still wins once learned.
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
RadioReadyLookAndFeel::RadioReadyLookAndFeel()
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

juce::Font RadioReadyLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    // The PRESET box pops: bold 14 pt gold-on-black text. Every other
    // ComboBox (the LEARN target selector) keeps the default font.
    if (box.getComponentID() == "presetBox")
        return juce::Font (juce::FontOptions (14.0f, juce::Font::bold));
    return LookAndFeel_V4::getComboBoxFont (box);
}

void RadioReadyLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y,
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

void RadioReadyLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y,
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

void RadioReadyLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                              bool highlighted, bool)
{
    // The crown buttons (Gutta's crown standard) draw themselves here:
    // "crownLearn" (LEARN TRACK) and "crownListen" (LISTEN) both route
    // to the same shared crown drawing, unchanged.
    // Run #30: the LISTEN crown is a crown too, but it is NOT a LEARN
    // crown. It reads LISTEN on its band (Run #29 hardcoded LEARN), it
    // stays gold while listening (toggle on = pulsing halo), and it never
    // turns red/black - that colour belongs to a landed LEARN pass only,
    // so it is passed finished=false here.
    if (button.getComponentID() == "crownLearn")
    {
        crownlearn::drawCrownButton (g, button, learnFinished, highlighted,
                                     C::panelLight, C::panelEdge, C::red, C::darkRed,
                                     C::textMain, C::textDim, presetAccent, "LEARN");
        return;
    }
    if (button.getComponentID() == "crownListen")
    {
        crownlearn::drawCrownButton (g, button, false, highlighted,
                                     C::panelLight, C::panelEdge, C::red, C::darkRed,
                                     C::textMain, C::textDim, presetAccent, "LISTEN");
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
void EqCurvePanel::setPresetScheme (int presetIndex)
{
    presetAccent = presetAccentColour (presetIndex);
    repaint();
}

void EqCurvePanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (C::panel);
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (C::panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);

    // Effective stage values, exactly as processBlock combines them:
    // user knob + Listen correction (corrections sit at zero when off).
    auto& state = processor.getValueTreeState();
    const float cleanVal = state.getRawParameterValue ("clean")->load (std::memory_order_relaxed);
    const float airVal = state.getRawParameterValue ("air")->load (std::memory_order_relaxed);
    const float bypassVal = state.getRawParameterValue ("bypass")->load (std::memory_order_relaxed);
    const float clean01 = juce::jlimit (0.0f, 1.0f, (cleanVal + processor.getAutoCleanPoints()) / 100.0f);
    const float air01 = juce::jlimit (0.0f, 1.0f, (airVal + processor.getAutoAirPoints()) / 100.0f);
    const bool bypassed = bypassVal > 0.5f;

    // Title + effective values
    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("EQ CURVE - CLEAN + AIR", 14.0f, 7.0f, 260.0f, 18.0f, juce::Justification::centredLeft);

    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ("CLEAN " + juce::String (juce::roundToInt (clean01 * 100.0f)) + "%"
                    + "   AIR " + juce::String (juce::roundToInt (air01 * 100.0f)) + "%",
                juce::Rectangle<float> (bounds.getWidth() - 224.0f, 0.0f, 210.0f, 25.0f),
                juce::Justification::centredRight);

    // Plot geometry: log frequency 20 Hz - 20 kHz, +9 / -12 dB.
    const juce::Rectangle<float> plot (40.0f, 32.0f,
                                       bounds.getWidth() - 54.0f, bounds.getHeight() - 58.0f);
    constexpr float topDb = 9.0f, botDb = -12.0f;
    auto dbToY = [&] (float db)
    {
        return plot.getY() + (topDb - db) / (topDb - botDb) * plot.getHeight();
    };

    // Horizontal grid + dB labels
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

    // Vertical grid + frequency labels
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

    // Run #42: LIVE SPECTRUM - 8 bars driven by the processor's real
    // FFT of the input signal (not a looped animation), drawn inside
    // the plot behind the EQ curve. Gold bars with red tops and a
    // peak-hold cap; they jump with the music and fall back smoothly,
    // and sit flat at silence. The panel repaints at 30 Hz from the
    // editor timer, so the bars move while the track plays.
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
                // BLUEPRINT §5: spectrum bars are accent (top) -> gold
                // (bottom) for the current preset — never fixed gold/red.
                g.setGradientFill (juce::ColourGradient (presetAccent,
                                                         bar.getX(), bar.getY(),
                                                         juce::Colour (0xfff2c14e),
                                                         bar.getX(), bar.getBottom(), false));
                g.fillRoundedRectangle (bar, 2.0f);
            }
            const float peakH = spectrumPeak[i] * maxBarH;
            if (peakH > 1.0f)
            {
                g.setColour (C::red);
                g.fillRect (cx - barWidth * 0.5f, plot.getBottom() - peakH - 2.0f,
                            barWidth, 2.0f);
            }
        }
    }

    // Coefficients: the same factories and constants the processor runs.
    double sampleRate = processor.getSampleRate();
    if (sampleRate < 1000.0)
        sampleRate = 44100.0;

    auto hpCoeffs = IIRCoeffs::makeHighPass (sampleRate, 35.0, 0.707);
    auto mudCoeffs = IIRCoeffs::makePeakFilter (sampleRate, 300.0, 0.9,
                                                juce::Decibels::decibelsToGain (-4.0f * clean01));
    auto presCoeffs = IIRCoeffs::makePeakFilter (sampleRate, 4000.0, 0.8,
                                                 juce::Decibels::decibelsToGain (4.0f * air01));
    auto shelfCoeffs = IIRCoeffs::makeHighShelf (sampleRate, 10000.0, 0.7,
                                                 juce::Decibels::decibelsToGain (6.0f * air01));

    auto magnitudeDbAt = [&] (double freq)
    {
        const double mag = hpCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * mudCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * presCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * shelfCoeffs->getMagnitudeForFrequency (freq, sampleRate);
        return juce::jlimit (botDb - 2.0f, topDb + 2.0f,
                             juce::Decibels::gainToDecibels ((float) mag, -60.0f));
    };

    // The curve itself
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

    // BLUEPRINT §5: the EQ curve line is the preset accent colour
    // (gold / red / pink-red / purple / ice-blue), not fixed red.
    const juce::Colour curveColour = bypassed ? C::textDim : presetAccent;

    // Filled area under the curve
    juce::Path fill = curve;
    fill.lineTo (plot.getRight(), plot.getBottom());
    fill.lineTo (plot.getX(), plot.getBottom());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (curveColour.withAlpha (bypassed ? 0.05f : 0.16f),
                                             plot.getX(), plot.getY(),
                                             curveColour.withAlpha (0.01f),
                                             plot.getX(), plot.getBottom(), false));
    g.fillPath (fill);

    // Glow pass, then the crisp line
    g.setColour (curveColour.withAlpha (0.22f));
    g.strokePath (curve, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
    g.setColour (curveColour);
    g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));

    // Stage markers + labels
    struct Stage { float freq; const char* label; };
    const Stage stages[] = { { 35.0f, "35 HP" }, { 300.0f, "300 MUD" },
                             { 4000.0f, "4k PRES" }, { 10000.0f, "10k AIR" } };
    g.setFont (juce::Font (juce::FontOptions (9.5f, juce::Font::bold)));
    for (const auto& stage : stages)
    {
        const float x = freqToX (stage.freq, plot);
        const float y = dbToY (magnitudeDbAt ((double) stage.freq));
        g.setColour (C::background);
        g.fillEllipse (x - 3.5f, y - 3.5f, 7.0f, 7.0f);
        g.setColour (curveColour);
        g.drawEllipse (x - 3.5f, y - 3.5f, 7.0f, 7.0f, 1.6f);
        g.setColour (C::textDim);
        g.drawText (stage.label, x - 25.0f, plot.getY() + 2.0f, 50.0f, 13.0f,
                    juce::Justification::centred);
    }

    if (bypassed)
    {
        g.setColour (C::textDim.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        g.drawText ("BYPASSED", plot, juce::Justification::centred);
    }
}

//==============================================================================
void MeterPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (C::panel);
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (C::panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);

    g.setColour (C::textMain);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("LEVELS", 0.0f, 6.0f, bounds.getWidth(), 18.0f, juce::Justification::centred);

    // Fresh values with visual fall-off; peak-hold decays very slowly.
    for (int ch = 0; ch < 2; ++ch)
    {
        displayIn[ch] = juce::jmax (processor.getInputLevel (ch), displayIn[ch] * 0.82f);
        displayOut[ch] = juce::jmax (processor.getOutputLevel (ch), displayOut[ch] * 0.82f);
        peakHoldOut[ch] = juce::jmax (processor.getOutputLevel (ch), peakHoldOut[ch] * 0.9985f);
    }
    displayGr = juce::jmax (processor.getGainReductionDb(), displayGr * 0.88f);

    // Bar geometry: 0 dBFS at the top, -48 at the bottom.
    const float plotTop = 34.0f;
    const float plotBottom = bounds.getHeight() - 64.0f;
    auto dbToY = [&] (float db)
    {
        return plotTop + (0.0f - db) / 48.0f * (plotBottom - plotTop);
    };
    auto levelToY = [&] (float level)
    {
        const float db = juce::Decibels::gainToDecibels (juce::jmax (level, 1.0e-5f), -48.0f);
        return dbToY (juce::jlimit (-48.0f, 0.0f, db));
    };

    const float barWidth = 20.0f;
    const float inX = 40.0f;    // IN L bar x; IN R is +26
    const float outX = 118.0f;  // OUT L bar x; OUT R is +26

    // Target zone on the output bars: -3 dB up to the -1 dB ceiling,
    // with the forbidden zone above the ceiling shaded dark red.
    {
        auto zone = juce::Rectangle<float> (outX - 5.0f, dbToY (-1.0f),
                                            barWidth * 2.0f + 16.0f, dbToY (-3.0f) - dbToY (-1.0f));
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillRect (zone);
        g.setColour (C::darkRed.withAlpha (0.45f));
        g.fillRect (outX - 5.0f, plotTop, barWidth * 2.0f + 16.0f, dbToY (-1.0f) - plotTop);
        g.setColour (C::red);
        g.drawLine (outX - 5.0f, dbToY (-1.0f), outX + barWidth * 2.0f + 11.0f, dbToY (-1.0f), 1.6f);
    }

    auto drawBar = [&] (float x, float level, bool isOutput, float peakHold)
    {
        g.setColour (juce::Colour (0xff202027));
        g.fillRoundedRectangle (x, plotTop, barWidth, plotBottom - plotTop, 3.0f);

        const float y = levelToY (level);
        if (y < plotBottom - 1.0f)
        {
            // Silver fill, turning red inside the target zone and above.
            g.setColour (juce::Colour (0xffc9c9cf));
            g.fillRoundedRectangle (x, y, barWidth, plotBottom - y, 3.0f);

            const float zoneTop = dbToY (-3.0f);
            if (y < zoneTop)
            {
                g.setColour (C::red);
                g.fillRoundedRectangle (x, y, barWidth, zoneTop - y, 3.0f);
            }
        }

        if (isOutput && peakHold > 0.001f)
        {
            g.setColour (C::textMain);
            g.fillRect (x - 2.0f, levelToY (peakHold) - 1.0f, barWidth + 4.0f, 2.0f);
        }
    };

    drawBar (inX, displayIn[0], false, 0.0f);
    drawBar (inX + 26.0f, displayIn[1], false, 0.0f);
    drawBar (outX, displayOut[0], true, peakHoldOut[0]);
    drawBar (outX + 26.0f, displayOut[1], true, peakHoldOut[1]);

    // Scale labels (the 0 mark is replaced by the CEIL -1 label below,
    // which sits at almost the same height)
    g.setFont (juce::Font (juce::FontOptions (9.5f)));
    const float scaleDb[] = { -6.0f, -12.0f, -24.0f, -48.0f };
    for (float db : scaleDb)
    {
        g.setColour (C::textDim);
        g.drawText (juce::String ((int) db), 170.0f, dbToY (db) - 6.0f, 30.0f, 12.0f,
                    juce::Justification::centredLeft);
    }
    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (9.5f, juce::Font::bold)));
    g.drawText ("CEIL -1", 170.0f, dbToY (-1.0f) - 6.0f, 60.0f, 12.0f,
                juce::Justification::centredLeft);

    // Group labels under the bars
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.setColour (C::textDim);
    g.drawText ("IN", inX - 4.0f, plotBottom + 3.0f, barWidth * 2.0f + 14.0f, 14.0f,
                juce::Justification::centred);
    g.drawText ("OUT", outX - 4.0f, plotBottom + 3.0f, barWidth * 2.0f + 14.0f, 14.0f,
                juce::Justification::centred);

    // Gain reduction bar
    const float grY = bounds.getHeight() - 40.0f;
    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.drawText ("GR", 12.0f, grY - 2.0f, 24.0f, 14.0f, juce::Justification::centredLeft);

    const float grBarX = 38.0f, grBarW = bounds.getWidth() - 118.0f;
    g.setColour (juce::Colour (0xff202027));
    g.fillRoundedRectangle (grBarX, grY, grBarW, 9.0f, 3.0f);
    const float grFrac = juce::jlimit (0.0f, 1.0f, displayGr / 15.0f);
    if (grFrac > 0.01f)
    {
        g.setColour (C::red);
        g.fillRoundedRectangle (grBarX, grY, grBarW * grFrac, 9.0f, 3.0f);
    }
    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    g.drawText ("-" + juce::String (displayGr, 1) + " dB",
                bounds.getWidth() - 76.0f, grY - 3.0f, 64.0f, 16.0f,
                juce::Justification::centredRight);

    // Numeric output peak
    const float peakDb = juce::Decibels::gainToDecibels (
        juce::jmax (peakHoldOut[0], peakHoldOut[1]), -48.0f);
    g.setColour (C::textMain);
    g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    g.drawText ("OUT PEAK " + juce::String (juce::jlimit (-48.0f, 0.0f, peakDb), 1) + " dB",
                0.0f, bounds.getHeight() - 20.0f, bounds.getWidth(), 15.0f,
                juce::Justification::centred);
}

//==============================================================================
void PocketPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (C::panel);
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (C::darkRed);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.5f);

    displayActivity = juce::jmax (processor.getPocketActivity(), displayActivity * 0.92f);

    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("POCKET - VOCAL GROOVE", 14.0f, 8.0f, 200.0f, 18.0f,
                juce::Justification::centredLeft);

    g.setColour (C::textMain);
    g.drawText (juce::String (juce::roundToInt (displayActivity * 100.0f)) + "%",
                bounds.getWidth() - 66.0f, 8.0f, 52.0f, 18.0f,
                juce::Justification::centredRight);

    // Activity bar
    const juce::Rectangle<float> bar (14.0f, 36.0f, bounds.getWidth() - 28.0f, 14.0f);
    g.setColour (juce::Colour (0xff202027));
    g.fillRoundedRectangle (bar, 4.0f);
    if (displayActivity > 0.01f)
    {
        auto fill = bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, displayActivity));
        g.setGradientFill (juce::ColourGradient (C::red, fill.getX(), fill.getY(),
                                                 C::darkRed, fill.getRight(), fill.getY(), false));
        g.fillRoundedRectangle (fill, 4.0f);
    }

    // Host tempo readout
    const float bpm = processor.getHostBpm();
    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ((bpm >= 40.0f && bpm <= 240.0f)
                    ? "HOST " + juce::String (bpm, 0) + " BPM - RELEASE RIDES THE BEAT"
                    : "NO HOST TEMPO - FIXED RELEASE",
                14.0f, 58.0f, bounds.getWidth() - 28.0f, 16.0f,
                juce::Justification::centredLeft);

    g.setFont (juce::Font (juce::FontOptions (10.0f)));
    g.drawText ("Dips the crowd at 350 Hz, lifts the voice at 3 kHz.",
                juce::Rectangle<float> (14.0f, 82.0f, bounds.getWidth() - 28.0f, 40.0f),
                juce::Justification::topLeft);
}

//==============================================================================
void RadioReadyEditor::ContentComponent::paint (juce::Graphics& g)
{
    if (owner != nullptr)
        owner->paintContent (g);
}

void RadioReadyEditor::ContentComponent::resized()
{
    if (owner != nullptr)
        owner->layoutContent();
}

//==============================================================================
RadioReadyEditor::RadioReadyEditor (RadioReadyProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      eqPanel (p), meterPanel (p), pocketPanel (p)
{
    setLookAndFeel (&lookAndFeel);

    // The scaled design-size content component (see PluginEditor.h).
    // All controls are moved into it at the end of this constructor.
    content.owner = this;
    addAndMakeVisible (content);

    auto setupKnob = [this] (juce::Slider& slider, juce::Label& label,
                             juce::Label& subLabel,
                             const juce::String& name, const juce::String& subText)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 18);
        slider.setColour (juce::Slider::textBoxTextColourId, C::textMain);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        label.setText (name, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        label.setJustificationType (juce::Justification::centred);
        // Run #36 (Crown Me look): knob names in gold, like the titles.
        label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (label);

        // BLUEPRINT §2: little two-word down/up label under the knob.
        subLabel.setText (subText, juce::dontSendNotification);
        subLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        subLabel.setJustificationType (juce::Justification::centred);
        subLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (subLabel);
    };

    setupKnob (cleanSlider, cleanLabel, cleanSubLabel, "CLEAN", "down dull / up clear");
    setupKnob (punchSlider, punchLabel, punchSubLabel, "PUNCH", "down soft / up hard");
    setupKnob (airSlider, airLabel, airSubLabel, "AIR", "down dark / up bright");
    setupKnob (pocketSlider, pocketLabel, pocketSubLabel, "POCKET", "down loose / up tight");
    setupKnob (loudSlider, loudLabel, loudSubLabel, "LOUD", "down quiet / up loud");

    auto setupTrim = [this] (juce::Slider& slider, juce::Label& label,
                             juce::Label& subLabel,
                             const juce::String& name, const juce::String& subText)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 18);
        slider.setColour (juce::Slider::textBoxTextColourId, C::textMain);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        label.setText (name, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        label.setColour (juce::Label::textColourId, C::textDim);
        addAndMakeVisible (label);

        // BLUEPRINT §2: little two-word down/up label under the trim.
        subLabel.setText (subText, juce::dontSendNotification);
        subLabel.setFont (juce::Font (juce::FontOptions (9.5f, juce::Font::bold)));
        subLabel.setJustificationType (juce::Justification::centred);
        subLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (subLabel);
    };

    setupTrim (inputSlider, inputLabel, inputSubLabel, "INPUT dB", "down quiet / up loud");
    setupTrim (outputSlider, outputLabel, outputSubLabel, "OUTPUT dB", "down quiet / up loud");

    // Run #48: Gain Ride + Character trims (gold labels, so the sauce
    // controls read as part of the Crown Me face, not as plain trims).
    setupTrim (rideSlider, rideLabel, rideSubLabel, "RIDE", "down off / up steady");
    setupTrim (characterSlider, characterLabel, characterSubLabel, "CHARACTER", "down intimate / up big stage");
    rideLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
    characterLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));

    // Run #48: A-B button. A tap flips between the user's current
    // settings (A) and the learned / preset pro sound (B) - see
    // RadioReadyProcessor::applyAB. The next side is derived from the
    // `ab` parameter itself, not from the button's toggle state, so the
    // result is correct no matter when the toggle flips relative to
    // this handler. The timer keeps the button's state and text in step
    // with the parameter (including the saved value on reload).
    addAndMakeVisible (abButton);
    abButton.onClick = [this]
    {
        auto& abState = processor.getValueTreeState();
        auto* abParam = abState.getParameter ("ab");
        if (abParam == nullptr)
            return;
        const int next = abParam->getValue() > 0.5f ? 0 : 1;
        abParam->setValueNotifyingHost (abParam->convertTo0to1 ((float) next));
        processor.applyAB (next);
    };

    addAndMakeVisible (bypassButton);

    // Listen (Auto) mode: big toggle, status indicator, live readouts.
    // Run #29: LISTEN gets the crown drawing too (its own ID,
    // "crownListen", routed to the shared crown drawing above).
    listenButton.setComponentID ("crownListen");
    addAndMakeVisible (listenButton);

    listenIndicator.setText ("AUTO OFF", juce::dontSendNotification);
    listenIndicator.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
    listenIndicator.setColour (juce::Label::textColourId, C::textDim);
    addAndMakeVisible (listenIndicator);

    readoutLabel.setText ("Play your mix - Listen hears level and balance here.",
                          juce::dontSendNotification);
    readoutLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    readoutLabel.setColour (juce::Label::textColourId, C::textDim);
    addAndMakeVisible (readoutLabel);

    // Learn Track: arm toggle, target selector, live status line.
    // The toggle is the crown LEARN button (crown standard).
    learnButton.setComponentID ("crownLearn");
    addAndMakeVisible (learnButton);

    learnTargetBox.addItem ("-14 LUFS", 1);
    learnTargetBox.addItem ("-13 LUFS", 2);
    learnTargetBox.addItem ("-16 LUFS", 3);
    learnTargetBox.setColour (juce::ComboBox::backgroundColourId, C::panelLight);
    learnTargetBox.setColour (juce::ComboBox::textColourId, C::textMain);
    learnTargetBox.setColour (juce::ComboBox::outlineColourId, C::panelEdge);
    learnTargetBox.setColour (juce::ComboBox::arrowColourId, C::red);
    learnTargetBox.setColour (juce::ComboBox::buttonColourId, C::panelLight);
    addAndMakeVisible (learnTargetBox);

    learnTargetLabel.setText ("TARGET", juce::dontSendNotification);
    learnTargetLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    learnTargetLabel.setColour (juce::Label::textColourId, C::textDim);
    addAndMakeVisible (learnTargetLabel);

    learnLabel.setText ("LEARN TRACK: PRESS IT, PLAY THE WHOLE TRACK, THEN STOP - IT SETS ITSELF TO RADIO LOUDNESS.",
                        juce::dontSendNotification);
    learnLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    learnLabel.setColour (juce::Label::textColourId, C::textDim);
    addAndMakeVisible (learnLabel);

    addAndMakeVisible (eqPanel);
    addAndMakeVisible (meterPanel);
    addAndMakeVisible (pocketPanel);

    auto& state = processor.getValueTreeState();
    cleanAttachment = std::make_unique<SliderAttachment> (state, "clean", cleanSlider);
    punchAttachment = std::make_unique<SliderAttachment> (state, "punch", punchSlider);
    airAttachment = std::make_unique<SliderAttachment> (state, "air", airSlider);
    pocketAttachment = std::make_unique<SliderAttachment> (state, "pocket", pocketSlider);
    loudAttachment = std::make_unique<SliderAttachment> (state, "loud", loudSlider);
    inputAttachment = std::make_unique<SliderAttachment> (state, "inputGain", inputSlider);
    outputAttachment = std::make_unique<SliderAttachment> (state, "outputGain", outputSlider);
    // Run #48: Gain Ride + Character attachments (abButton has none -
    // see the abButton comment in the header).
    rideAttachment = std::make_unique<SliderAttachment> (state, "ride", rideSlider);
    characterAttachment = std::make_unique<SliderAttachment> (state, "character", characterSlider);
    bypassAttachment = std::make_unique<ButtonAttachment> (state, "bypass", bypassButton);
    listenAttachment = std::make_unique<ButtonAttachment> (state, "listen", listenButton);
    learnAttachment = std::make_unique<ButtonAttachment> (state, "learnTrack", learnButton);
    learnTargetAttachment = std::make_unique<ComboBoxAttachment> (state, "learnTarget", learnTargetBox);

    // Run #47: GUTTA preset picker, gold-on-black to match the Crown Me
    // look, in the BOTTOM LEARN row (BLUEPRINT §10 item 3 — no preset
    // bar at the top; the LEARN target selector took the top strip).
    // Items come from the "preset" parameter itself, so the list can
    // never drift from the processor's choices. onChange calls
    // processor.applyPreset - but only for a genuine new pick (see
    // lastAppliedPreset in the header): the attachment restoring the
    // saved preset on window reopen must not reset tweaked knobs.
    // The box pops with a gold glow halo (paintContent) and bold 14 pt
    // gold text (RadioReadyLookAndFeel::getComboBoxFont, via the
    // "presetBox" component ID below).
    presetLabel.setText ("PRESET", juce::dontSendNotification);
    presetLabel.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    presetLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
    addAndMakeVisible (presetLabel);

    presetBox.setComponentID ("presetBox");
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

    // Initialise the preset colour scheme (EQ + crown jewel) from the
    // saved preset, so the face matches the preset on first open.
    applyPresetVisuals (lastAppliedPreset);

    // Run #48: match the A-B button to the saved `ab` value on open
    // (the timer keeps it in step afterwards).
    if (auto* abParam = state.getParameter ("ab"))
    {
        const bool isB = abParam->getValue() > 0.5f;
        abButton.setToggleState (isB, juce::dontSendNotification);
        abButton.setButtonText (isB ? "A/B: B" : "A/B: A");
    }

    // Move every control into the design-size content component, in the
    // same order they were added to the editor, so z-order is unchanged.
    // (addAndMakeVisible on the new parent reparents automatically.)
    juce::Component* controls[] = {
        &cleanSlider, &cleanLabel, &cleanSubLabel,
        &punchSlider, &punchLabel, &punchSubLabel,
        &airSlider, &airLabel, &airSubLabel,
        &pocketSlider, &pocketLabel, &pocketSubLabel,
        &loudSlider, &loudLabel, &loudSubLabel,
        &inputSlider, &inputLabel, &inputSubLabel,
        &outputSlider, &outputLabel, &outputSubLabel,
        &bypassButton, &listenButton, &listenIndicator, &readoutLabel,
        &learnButton, &learnTargetBox, &learnTargetLabel, &learnLabel,
        &eqPanel, &meterPanel, &pocketPanel,
        &presetBox, &presetLabel,
        &rideSlider, &rideLabel, &rideSubLabel,
        &characterSlider, &characterLabel, &characterSubLabel,
        &abButton
    };
    for (auto* control : controls)
        content.addAndMakeVisible (control);

    // Run #29: resizable 50%-100% of the 800x860 design size, aspect
    // locked to 800/860, opening at ~0.78 scale (624x671) like Element.
    setResizable (true, true);
    setResizeLimits (400, 430, 800, 860);
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio ((double) designWidth / (double) designHeight);
    setSize (624, 671);
    startTimerHz (30);
}

RadioReadyEditor::~RadioReadyEditor()
{
    setLookAndFeel (nullptr);
}

void RadioReadyEditor::applyPresetVisuals (int presetIndex)
{
    const int idx = juce::jlimit (0, 4, presetIndex);
    eqPanel.setPresetScheme (idx);
    lookAndFeel.presetAccent = presetAccentColour (idx);
    content.repaint();
}

void RadioReadyEditor::timerCallback()
{
    eqPanel.repaint();
    meterPanel.repaint();
    pocketPanel.repaint();

    const bool listening = processor.isListening();
    const juce::String indicatorText = listening ? "LISTENING" : "AUTO OFF";
    if (listenIndicator.getText() != indicatorText)
    {
        listenIndicator.setText (indicatorText, juce::dontSendNotification);
        listenIndicator.setColour (juce::Label::textColourId,
                                   listening ? C::red : C::textDim);
    }

    auto signedStr = [] (float v, int decimals)
    {
        return (v >= 0.0f ? "+" : "") + juce::String (v, decimals);
    };

    juce::String text;
    text << "HEARD " << juce::String (processor.getDetectedLoudnessDb(), 1) << " dB RMS"
         << "  |  MUD " << signedStr (processor.getMudRelativeDb(), 1)
         << "  PRES " << signedStr (processor.getPresenceRelativeDb(), 1)
         << "  AIR " << signedStr (processor.getAirRelativeDb(), 1)
         << "  |  AUTO: CLEAN " << signedStr (processor.getAutoCleanPoints(), 0)
         << "  AIR " << signedStr (processor.getAutoAirPoints(), 0)
         << "  LOUD " << signedStr (processor.getAutoLoudPoints(), 0);

    if (text != lastReadoutText)
    {
        lastReadoutText = text;
        readoutLabel.setText (text, juce::dontSendNotification);
    }

    // Learn Track: if a pass finalized itself when the transport stopped,
    // switch the toggle back off so the button tells the truth.
    if (processor.consumeLearnAutoFinalized())
    {
        if (auto* learnParam = processor.getValueTreeState().getParameter ("learnTrack"))
            learnParam->setValueNotifyingHost (0.0f);
    }

    const int learnStatus = processor.getLearnStatus();
    // Run #33: FINISHED pop - when a pass flips 1 -> 2, the status
    // line reads READY - LEARNED! FINISHED for 3 s, then the READY line below.
    if (lastLearnStatus == 1 && learnStatus == 2)
        learnFinishedPopUntilMs = juce::Time::getMillisecondCounterHiRes() + 3000.0;
    learnPopActive = learnStatus == 2
        && juce::Time::getMillisecondCounterHiRes() < learnFinishedPopUntilMs;
    lastLearnStatus = learnStatus;
    juce::String learnText;
    juce::Colour learnColour = C::textDim;

    if (learnStatus == 1)
    {
        const int elapsed = (int) processor.getLearnElapsedSeconds();
        learnText = "LEARN: PLAY YOUR WHOLE TRACK...  "
                  + juce::String (elapsed / 60) + ":"
                  + juce::String (elapsed % 60).paddedLeft ('0', 2)
                  + "  -  TARGET " + juce::String (processor.getLearnTargetLufs(), 0) + " LUFS";
        learnColour = C::red;
    }
    else if (learnStatus == 2)
    {
        // Run #46: the learned line reads READY - LEARNED! FINISHED
        // permanently, not "LEARN SET" and not just a 3 s pop.
        learnText = "READY - LEARNED! FINISHED  -  TRACK MEASURED "
                  + juce::String (processor.getLearnMeasuredLufs(), 1)
                  + " LUFS, SET TO " + juce::String (processor.getLearnTargetLufs(), 0) + " LUFS";
        learnColour = C::red;
    }
    else if (learnStatus == 3)
    {
        learnText = "LEARN: TOO SHORT - PLAY AT LEAST 4 SECONDS OF THE TRACK, THEN STOP";
        learnColour = C::textMain;
    }
    else
    {
        learnText = "LEARN TRACK: PRESS IT, PLAY THE WHOLE TRACK, THEN STOP - IT SETS ITSELF TO RADIO LOUDNESS.";
    }

    if (learnPopActive)
        learnText = "READY - LEARNED!  FINISHED  -  CLEAN, DRY AND UPFRONT AT -14 LUFS";
    if (learnText != lastLearnText)
    {
        lastLearnText = learnText;
        learnLabel.setText (learnText, juce::dontSendNotification);
        learnLabel.setColour (juce::Label::textColourId, learnColour);
    }

    // Run #48: keep the A-B button honest - its toggle state and text
    // follow the `ab` parameter (set by the onClick handler, restored
    // from the session on reload). dontSendNotification, so syncing
    // never re-fires the click handler.
    if (auto* abParam = processor.getValueTreeState().getParameter ("ab"))
    {
        const bool isB = abParam->getValue() > 0.5f;
        if (abButton.getToggleState() != isB)
            abButton.setToggleState (isB, juce::dontSendNotification);
        const juce::String abText = isB ? "A/B: B" : "A/B: A";
        if (abButton.getButtonText() != abText)
            abButton.setButtonText (abText);
    }

    // BLUEPRINT §5: host-driven preset changes (automation, a preset
    // loaded from the host) move the `preset` parameter without firing
    // presetBox.onChange — the ComboBoxAttachment updates the box with
    // dontSendNotification — so sync here. If the parameter differs
    // from lastAppliedPreset, apply it and update the visuals exactly
    // like a user pick. On open they already agree (lastAppliedPreset
    // was initialised from the box after the attachment restored it),
    // so this never re-applies a preset over tweaked knobs on reopen.
    if (auto* presetRaw = processor.getValueTreeState().getRawParameterValue ("preset"))
    {
        const int idx = juce::jlimit (0, 4, (int) std::round (presetRaw->load (std::memory_order_relaxed)));
        if (idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            processor.applyPreset (idx);
            applyPresetVisuals (idx);
        }
    }

    // Crown standard: gold while idle / learning, red and black once a
    // learn pass has been applied (status 2). Repaint while learning so
    // the crown's halo pulses.
    lookAndFeel.learnFinished = (learnStatus == 2);
    if (learnStatus == 1)
        learnButton.repaint();
    if (listening)
        listenButton.repaint();
    // Run #33: repaint the content while learning / popping so the
    // red progress line and the FINISHED frame actually move.
    if (learnStatus == 1 || learnPopActive)
        content.repaint();
}

void RadioReadyEditor::paint (juce::Graphics& g)
{
    // The editor itself only paints the letterbox area around the scaled
    // content component; all real painting happens in paintContent() at
    // design coordinates.
    g.fillAll (C::background);
}

void RadioReadyEditor::paintContent (juce::Graphics& g)
{
    // Run #36 (Crown Me look): once LEARN has landed, the whole window
    // turns BLACK AND RED - black body, solid red frame, red title and a
    // READY badge - and stays that way on reload (learn status is
    // persisted in the APVTS, same as Run #33). While learning the crown
    // stays gold; the flip happens with the FINISHED pop.
    const bool learnDone = processor.getLearnStatus() == 2;

    // Run #33: deep red-black body like the mockup (was flat near-black,
    // which is why the face read as plain in LUNA).
    if (learnDone)
        g.fillAll (juce::Colour (0xff050506));
    else
    {
        g.fillAll (C::background);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a0508), 0.0f, 0.0f,
                                                 juce::Colour (0x00000000), 0.0f, 320.0f, false));
        g.fillRect (0, 0, designWidth, 320);
    }

    // Run #46 (blueprint: glamorous studio background, like the Magic Mic
    // design): warm golden light washing down from the top, red velvet
    // curtain drapes down both sides, sparkling bokeh dots, and a
    // RECTANGULAR ornate gold frame around the crown and title.
    // Painted in code with fixed positions, so it looks the same on
    // every open. (JUCE windows are rectangles — the frame is the face
    // drawn inside the rectangle. The sideways-oval frame is REJECTED,
    // BLUEPRINT §2 / §10 item 1 — never draw an oval frame.)
    {
        const float bw = (float) (designWidth);
        const float bh = (float) (designHeight);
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
        // (BLUEPRINT §2 / §10 item 1 — rectangular, NOT the rejected
        // sideways-oval): double border, outer ~3 px gold, inner
        // ~1.5 px darker gold, same inset rect the oval used.
        auto frameRect = juce::Rectangle<float> (14.0f, 8.0f, bw - 28.0f, 200.0f);
        g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.85f));
        g.drawRoundedRectangle (frameRect, 10.0f, 3.0f);
        g.setColour (juce::Colour (0xff8a5f0e).withAlpha (0.9f));
        g.drawRoundedRectangle (frameRect.reduced (5.0f), 8.0f, 1.5f);
    }
    // Run #48: the READY flip below only repaints the window AROUND the
    // crown - the LEARN crown button itself is a child component drawn
    // by the LookAndFeel (see crownlearn::drawCrownButton), never hidden
    // or painted over here. BLUEPRINT: crown ALWAYS visible on READY -
    // gold before LEARN, black-and-red after.
    if (learnDone)
    {
        g.setColour (C::red);
        g.drawRect (juce::Rectangle<int> (0, 0, designWidth, designHeight), 3);
        g.setColour (C::red.withAlpha (0.25f));
        g.fillRect (0, 0, designWidth, 320);
    }

    // Red top strip
    g.setColour (C::red);
    g.fillRect (0, 0, designWidth, 4);

    // Title
    // Run #33: large GOLD title (was small white) - the mockup header.
    // Run #36: red once learned, gold while learning / idle.
    g.setColour (learnDone ? C::red : juce::Colour (0xfff2c14e));
    g.setFont (juce::Font (juce::FontOptions (34.0f, juce::Font::bold)));
    g.drawText ("GUTTA RADIO READY", 22, 12, 520, 34, juce::Justification::left);

    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    g.drawText ("DGUTTA912  -  RADIO-READY MASTER BUS",
                22, 46, 460, 18, juce::Justification::left);

    // Ceiling badge, top right - READY once learned
    auto badge = juce::Rectangle<float> ((float) designWidth - 218.0f, 14.0f, 202.0f, 36.0f);
    g.setColour (learnDone ? C::red : C::panel);
    g.fillRoundedRectangle (badge, 8.0f);
    g.setColour (learnDone ? juce::Colour (0xff0a0a0c) : C::red);
    g.drawRoundedRectangle (badge.reduced (0.5f), 8.0f, 1.2f);
    g.setColour (learnDone ? juce::Colour (0xff0a0a0c) : C::textMain);
    g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText (learnDone ? "READY - LEARNED" : "CEILING -1.0 dBFS", badge,
                juce::Justification::centred);

    // Knob panel
    // Run #29 vertical stack (800x860): knobs panel covers both knob rows.
    auto knobPanel = juce::Rectangle<int> (16, 304, 768, 272).toFloat();
    g.setColour (C::panel);
    g.fillRoundedRectangle (knobPanel, 10.0f);
    g.setColour (learnDone ? C::red : C::panelEdge);
    g.drawRoundedRectangle (knobPanel.reduced (0.5f), 10.0f, learnDone ? 2.0f : 1.0f);

    // Bottom panel (trims / Listen / bypass / Learn Track row)
    auto bottomPanel = juce::Rectangle<int> (16, 588, 768, 256).toFloat();
    g.setColour (C::panel);
    g.fillRoundedRectangle (bottomPanel, 10.0f);
    g.setColour (learnDone ? C::red : C::panelEdge);
    g.drawRoundedRectangle (bottomPanel.reduced (0.5f), 10.0f, learnDone ? 2.0f : 1.0f);

    // BLUEPRINT §10 item 4: the PRESET box POPS — a gold glow halo
    // (soft gold wash, then a 2 px gold outline) drawn behind the
    // presetBox bounds. This runs in paintContent, before the child
    // components paint, so the halo sits behind the box itself. The
    // gold frame stays gold in every preset.
    {
        auto presetBounds = presetBox.getBounds().toFloat();
        g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.16f));
        g.fillRoundedRectangle (presetBounds.expanded (6.0f), 8.0f);
        g.setColour (juce::Colour (0xfff2c14e));
        g.drawRoundedRectangle (presetBounds.expanded (3.0f), 8.0f, 2.0f);
    }

    // Run #33: LEARN progress - a thin RED line under the LEARN crown
    // that fills left to right while it listens (elapsed / 4 s), and
    // a red frame around the crown for 3 s after it lands (the
    // FINISHED pop). The crown is gold while learning, red-and-black
    // once learned, and stays that way on reload. The crown lives in
    // the BOTTOM-RIGHT corner (576, 700, 208 x 72), so the line and
    // the pop frame sit under / around it there — not bottom-left.
    {
        const int ls = processor.getLearnStatus();
        if (ls == 1 || ls == 2)
        {
            const float prog = ls == 2 ? 1.0f
                : juce::jlimit (0.0f, 1.0f, processor.getLearnElapsedSeconds() / 4.0f);
            auto bar = juce::Rectangle<float> (576.0f, 774.0f, 208.0f, 10.0f);
            g.setColour (juce::Colour (0xff202027));
            g.fillRoundedRectangle (bar, 5.0f);
            if (prog > 0.001f)
            {
                g.setGradientFill (juce::ColourGradient (C::red, bar.getX(), bar.getY(),
                                                         C::darkRed, bar.getRight(), bar.getY(), false));
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * prog), 5.0f);
            }
            g.setColour (juce::Colour (0xfff2c14e));
            g.drawRoundedRectangle (bar, 5.0f, 1.2f);
            if (learnPopActive)
            {
                g.setColour (C::red);
                g.drawRoundedRectangle (juce::Rectangle<float> (576.0f, 700.0f, 208.0f, 72.0f).expanded (3.0f), 10.0f, 3.0f);
            }
        }
    }
}

void RadioReadyEditor::resized()
{
    // Scale the design-size content uniformly to fit the window and
    // centre it (letterboxed). The content keeps its 800x860 local
    // bounds, so its painting and layout always run at design size and
    // the transform scales the result; JUCE maps mouse events back
    // through the transform, so every control stays interactive.
    const float scale = juce::jmin ((float) getWidth() / (float) designWidth,
                                    (float) getHeight() / (float) designHeight);
    const float offsetX = ((float) getWidth() - (float) designWidth * scale) * 0.5f;
    const float offsetY = ((float) getHeight() - (float) designHeight * scale) * 0.5f;

    content.setBounds (0, 0, designWidth, designHeight);
    content.setTransform (juce::AffineTransform::scale (scale)
                              .followedBy (juce::AffineTransform::translation (offsetX, offsetY)));
}

void RadioReadyEditor::layoutContent()
{
    // Run #29 vertical stack, design 800x860 (near-square, Element-like).
    //   header (painted)            y 12-64  (rectangular ornate gold
    //                                 frame, BLUEPRINT §2 — oval REJECTED)
    //   EQ curve + meters           y 72-292
    //   knobs row 1: CLEAN/PUNCH/AIR, row 2: POCKET/LOUD + Pocket panel
    //                                 y 304-576, each knob with its
    //                                 little down/up sublabel underneath
    //   trims + LISTEN crown + bypass, readout row
    //                                 y 588-696 (bottom panel)
    //   LEARN row, left to right (BLUEPRINT §10 item 3): RIDE /
    //   CHARACTER trims left, PRESET bottom centre, A-B bottom
    //   centre-right, crown LEARN in the BOTTOM-RIGHT corner,
    //   learn status line underneath
    //                                 y 700-836 (bottom panel)
    // All bounds are inside 800x860 and no two controls overlap
    // (checked row by row — see the notes at each row).

    // LEARN target selector, TOP strip in the free gap between the
    // title glyphs (end ~x400) and the ceiling badge (starts x582),
    // above the EQ panel (starts y72). The PRESET picker used to live
    // here; it moved to the bottom LEARN row (BLUEPRINT §10 item 3 —
    // no preset bar at the top). It sits on the painted rectangular
    // frame background only - no crown, knob, EQ or LEARN control is
    // under it.
    learnTargetLabel.setBounds (414, 8, 156, 16);
    learnTargetBox.setBounds (414, 26, 156, 30);

    // Top row: EQ curve (left) + meters (right)
    eqPanel.setBounds (16, 72, 500, 220);
    meterPanel.setBounds (532, 72, 252, 220);

    // Knob row 1: CLEAN / PUNCH / AIR (three across). Sliders 100 tall
    // so the little down/up sublabel fits at y432-444, inside the knob
    // panel (ends y576) and clear of row 2 (names y448).
    cleanLabel.setBounds (74, 312, 140, 18);
    cleanSlider.setBounds (74, 330, 140, 100);
    cleanSubLabel.setBounds (74, 432, 140, 12);
    punchLabel.setBounds (330, 312, 140, 18);
    punchSlider.setBounds (330, 330, 140, 100);
    punchSubLabel.setBounds (330, 432, 140, 12);
    airLabel.setBounds (586, 312, 140, 18);
    airSlider.setBounds (586, 330, 140, 100);
    airSubLabel.setBounds (586, 432, 140, 12);

    // Knob row 2: POCKET / LOUD, with the Pocket readout to the right.
    // Sliders y466 h96 (end 562), sublabels y564-576 — flush with the
    // knob panel bottom (y576), and only under knobs at x74-470, so
    // they never touch the Pocket panel (x500-784, y448-570).
    pocketLabel.setBounds (74, 448, 140, 18);
    pocketSlider.setBounds (74, 466, 140, 96);
    pocketSubLabel.setBounds (74, 564, 140, 12);
    loudLabel.setBounds (330, 448, 140, 18);
    loudSlider.setBounds (330, 466, 140, 96);
    loudSubLabel.setBounds (330, 564, 140, 12);
    pocketPanel.setBounds (500, 448, 284, 122);

    // Bottom panel: trims left, LISTEN crown centre, bypass right.
    // Each trim slider carries its down/up sublabel directly underneath
    // it (input y622-634, output y660-672), clear of the next row and
    // of the LISTEN crown (x390+, sublabels end x362).
    inputLabel.setBounds (28, 600, 72, 20);
    inputSlider.setBounds (102, 600, 260, 22);
    inputSubLabel.setBounds (102, 622, 260, 12);
    outputLabel.setBounds (28, 638, 72, 20);
    outputSlider.setBounds (102, 638, 260, 22);
    outputSubLabel.setBounds (102, 660, 260, 12);

    // LISTEN crown (taller, 60, so the crown reads like the LEARN crown)
    listenButton.setBounds (390, 600, 240, 60);
    bypassButton.setBounds (636, 604, 148, 52);

    // Readout row under the trims / crowns (h14, ends y696, so the
    // LEARN row at y700 stays clear).
    readoutLabel.setBounds (28, 682, 590, 14);
    listenIndicator.setBounds (636, 682, 148, 14);

    // LEARN row, left to right (BLUEPRINT §10 item 3).
    // RIDE / CHARACTER trims, bottom-left: stacked, each with its
    // down/up sublabel under the slider (ride y723-735, character
    // y761-773). They moved here from the bottom-right strip because
    // the crown now owns that corner; nothing is dropped.
    rideLabel.setBounds (28, 700, 76, 20);
    rideSlider.setBounds (106, 700, 130, 22);
    rideSubLabel.setBounds (28, 723, 208, 12);
    characterLabel.setBounds (28, 738, 76, 20);
    characterSlider.setBounds (106, 738, 130, 22);
    characterSubLabel.setBounds (28, 761, 208, 12);

    // PRESET, bottom centre (box centre x386, ~true centre): label
    // above the popping gold box. The halo in paintContent follows
    // these bounds, so it moves with the box.
    presetLabel.setBounds (296, 700, 180, 16);
    presetBox.setBounds (296, 718, 180, 34);

    // A-B, bottom centre-right, next to the preset box, aligned with
    // it (y718 h34). Clear of the crown (starts x576) and of the red
    // progress line (y774, x576-784 only) and the status line (y800).
    abButton.setBounds (488, 718, 80, 34);

    // Crown LEARN, BOTTOM-RIGHT corner (right edge x784 = bottom panel
    // right edge, y700-772). 208 wide, down from 340: the crown graphic
    // itself is height-limited so it draws the same size as before —
    // only the empty width around it shrank. At this width the side
    // text ("LEARN TRACK") is suppressed by the width guard in
    // crownlearn::drawCrownButton (only ~41 px beside the crown, the
    // guard needs >56), so no clipped partial text ever renders; the
    // LEARN band on the crown reads LEARN, and the status line below
    // explains the rest. The thin red progress line sits under it at
    // y774 (paintContent) and the READY line at y800.
    learnButton.setBounds (576, 700, 208, 72);

    // Learn status line, full width, directly under the LEARN row
    // (row ends y772, progress line y774-784, status y800-836 — inside
    // the bottom panel, ends y844, and inside the 860 design height).
    // It reads "READY - LEARNED! FINISHED" permanently once learned
    // (timerCallback, learnStatus 2, persisted via the LearnApplied
    // state child — verified in PluginProcessor.cpp
    // get/setStateInformation — so it stays after reload).
    learnLabel.setBounds (28, 800, 756, 36);
}
