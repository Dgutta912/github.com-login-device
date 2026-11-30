#include "PluginEditor.h"

#include <cmath>

namespace
{
    namespace C = ElementColours;

    using IIRCoeffs = juce::dsp::IIR::Coefficients<float>;

    float freqToX (float freq, juce::Rectangle<float> plot)
    {
        const float t = std::log2 (freq / 20.0f) / std::log2 (20000.0f / 20.0f);
        return plot.getX() + juce::jlimit (0.0f, 1.0f, t) * plot.getWidth();
    }

    // Run #48 fix (BLUEPRINT §10 item 8): one shared preset palette,
    // defined once here and used by the EQ, the LEARN crown jewel and
    // the header crown. 0 Sweet Spot gold, 1 Trap King red,
    // 2 Pimp Talk pink-red, 3 King Is Back purple, 4 I'm Still Here
    // ice-blue. The gold frame stays gold regardless of preset.
    inline juce::Colour presetAccentColour (int presetIndex)
    {
        static constexpr juce::uint32 accents[5] = { 0xfff2c14e, 0xffd21f2c, 0xfff06a8a,
                                                     0xff9b5de5, 0xff7ec8e3 };
        return juce::Colour (accents[juce::jlimit (0, 4, presetIndex)]);
    }
}

//==============================================================================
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
ElementLookAndFeel::ElementLookAndFeel()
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

juce::Font ElementLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    // Run #48 fix: preset box pops — bold 14 pt gold text on black.
    return juce::Font (juce::FontOptions (14.0f, juce::Font::bold));
}

void ElementLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y,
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

void ElementLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y,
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

void ElementLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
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
void ElementEqCurvePanel::setPresetScheme (int presetIndex)
{
    presetAccent = presetAccentColour (presetIndex);
    repaint();
}

void ElementEqCurvePanel::paint (juce::Graphics& g)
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

    const float amount01 = juce::jlimit (0.0f, 2.0f, paramVal ("element") / 100.0f);
    const float lowDb = paramVal ("lowEq");
    const float midDb = paramVal ("midEq");
    const float highDb = paramVal ("highEq");
    const bool bypassed = paramVal ("bypass") > 0.5f;

    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("LIVE EQ - CROWN RESPONSE CURVE", 14.0f, 7.0f, 340.0f, 18.0f,
                juce::Justification::centredLeft);

    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ("ELEMENT " + juce::String (juce::roundToInt (amount01 * 100.0f)) + "%",
                juce::Rectangle<float> (bounds.getWidth() - 134.0f, 0.0f, 120.0f, 25.0f),
                juce::Justification::centredRight);

    // Plot geometry: log frequency 20 Hz - 20 kHz, +9 / -9 dB.
    const juce::Rectangle<float> plot (40.0f, 32.0f,
                                       bounds.getWidth() - 54.0f, bounds.getHeight() - 58.0f);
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
            spectrumPeak[i] = juce::jmax (spectrumDisplay[i],
                                                  spectrumPeak[i] * 0.93f);

            const float cx = freqToX (bandCentreHz[i], plot);
            const float h = spectrumDisplay[i] * maxBarH;
            if (h > 1.0f)
            {
                auto bar = juce::Rectangle<float> (cx - barWidth * 0.5f,
                                                   plot.getBottom() - h, barWidth, h);
                // Run #48 fix: bars follow the preset — accent at the top,
                // gold at the bottom (was fixed gold -> red).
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
        }
    }

    // Coefficients: the same factories and constants the processor runs.
    double sampleRate = processor.getSampleRate();
    if (sampleRate < 1000.0)
        sampleRate = 44100.0;

    auto lowCoeffs = IIRCoeffs::makeLowShelf (sampleRate, 120.0, 0.7,
                                              juce::Decibels::decibelsToGain (lowDb));
    auto midCoeffs = IIRCoeffs::makePeakFilter (sampleRate, 800.0, 0.9,
                                                juce::Decibels::decibelsToGain (midDb));
    auto highCoeffs = IIRCoeffs::makeHighShelf (sampleRate, 8000.0, 0.7,
                                                juce::Decibels::decibelsToGain (highDb));
    auto charLowCoeffs = IIRCoeffs::makeLowShelf (sampleRate, 100.0, 0.7,
                                                  juce::Decibels::decibelsToGain (2.2f * amount01));
    auto charMidCoeffs = IIRCoeffs::makePeakFilter (sampleRate, 650.0, 0.55,
                                                    juce::Decibels::decibelsToGain (4.0f * amount01));
    auto charHighCoeffs = IIRCoeffs::makeHighShelf (sampleRate, 13000.0, 0.7,
                                                    juce::Decibels::decibelsToGain (-1.2f * amount01));

    auto magnitudeDbAt = [&] (double freq)
    {
        const double mag = lowCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * midCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * highCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * charLowCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * charMidCoeffs->getMagnitudeForFrequency (freq, sampleRate)
                         * charHighCoeffs->getMagnitudeForFrequency (freq, sampleRate);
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

    // Preset-accent curve (Run #48 fix — was fixed gold): the curve line
    // follows the preset's accent colour; gold is the Sweet Spot accent,
    // so the default look is unchanged.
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

    struct Stage { float freq; const char* label; };
    const Stage stages[] = { { 100.0f, "CHAR LOW" }, { 650.0f, "CHAR MID" },
                             { 800.0f, "MID" }, { 8000.0f, "HIGH" } };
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
void ElementMeterPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (C::panel);
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (C::panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);

    g.setColour (C::textMain);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("LEVELS", 0.0f, 6.0f, bounds.getWidth(), 18.0f, juce::Justification::centred);

    for (int ch = 0; ch < 2; ++ch)
    {
        displayIn[ch] = juce::jmax (processor.getInputLevel (ch), displayIn[ch] * 0.82f);
        displayOut[ch] = juce::jmax (processor.getOutputLevel (ch), displayOut[ch] * 0.82f);
        peakHoldOut[ch] = juce::jmax (processor.getOutputLevel (ch), peakHoldOut[ch] * 0.9985f);
    }
    for (int b = 0; b < 3; ++b)
        displayBandGr[b] = juce::jmax (processor.getBandGainReductionDb (b),
                                       displayBandGr[b] * 0.88f);
    displayLimiterGr = juce::jmax (processor.getLimiterGainReductionDb(),
                                   displayLimiterGr * 0.88f);

    // Bar geometry: 0 dBFS at the top, -48 at the bottom.
    const float plotTop = 34.0f;
    const float plotBottom = bounds.getHeight() - 118.0f;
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
    const float inX = 40.0f;
    const float outX = 150.0f;

    // Input target zone: feed the plugin in the -18 to -9 dBFS pocket.
    {
        auto zone = juce::Rectangle<float> (inX - 5.0f, dbToY (-9.0f),
                                            barWidth * 2.0f + 16.0f, dbToY (-18.0f) - dbToY (-9.0f));
        g.setColour (C::red.withAlpha (0.16f));
        g.fillRect (zone);
        g.setColour (C::red.withAlpha (0.65f));
        g.drawRect (zone, 1.0f);
    }

    // Output target zone: -3 dB up to the -1 dB ceiling, forbidden zone
    // above the ceiling shaded dark red.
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
            g.setColour (juce::Colour (0xffc9c9cf));
            g.fillRoundedRectangle (x, y, barWidth, plotBottom - y, 3.0f);

            const float zoneTop = isOutput ? dbToY (-3.0f) : dbToY (-9.0f);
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

    g.setFont (juce::Font (juce::FontOptions (9.5f)));
    const float scaleDb[] = { -6.0f, -12.0f, -24.0f, -48.0f };
    for (float db : scaleDb)
    {
        g.setColour (C::textDim);
        g.drawText (juce::String ((int) db), 236.0f, dbToY (db) - 6.0f, 30.0f, 12.0f,
                    juce::Justification::centredLeft);
    }
    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (9.5f, juce::Font::bold)));
    g.drawText ("CEIL -1", 236.0f, dbToY (-1.0f) - 6.0f, 60.0f, 12.0f,
                juce::Justification::centredLeft);
    g.drawText ("IN ZONE", 236.0f, dbToY (-13.5f) - 6.0f, 70.0f, 12.0f,
                juce::Justification::centredLeft);

    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.setColour (C::textDim);
    g.drawText ("IN", inX - 4.0f, plotBottom + 3.0f, barWidth * 2.0f + 14.0f, 14.0f,
                juce::Justification::centred);
    g.drawText ("OUT", outX - 4.0f, plotBottom + 3.0f, barWidth * 2.0f + 14.0f, 14.0f,
                juce::Justification::centred);

    // Per-band multiband GR bars
    const char* bandNames[3] = { "GR LOW", "GR MID", "GR HIGH" };
    float grY = bounds.getHeight() - 92.0f;
    for (int b = 0; b < 3; ++b)
    {
        g.setColour (C::textDim);
        g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        g.drawText (bandNames[b], 12.0f, grY - 2.0f, 58.0f, 14.0f,
                    juce::Justification::centredLeft);

        const float grBarX = 74.0f, grBarW = bounds.getWidth() - 154.0f;
        g.setColour (juce::Colour (0xff202027));
        g.fillRoundedRectangle (grBarX, grY, grBarW, 9.0f, 3.0f);
        const float grFrac = juce::jlimit (0.0f, 1.0f, displayBandGr[b] / 12.0f);
        if (grFrac > 0.01f)
        {
            g.setColour (C::red);
            g.fillRoundedRectangle (grBarX, grY, grBarW * grFrac, 9.0f, 3.0f);
        }
        g.setColour (C::red);
        g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
        g.drawText ("-" + juce::String (displayBandGr[b], 1),
                    bounds.getWidth() - 76.0f, grY - 3.0f, 64.0f, 16.0f,
                    juce::Justification::centredRight);

        grY += 22.0f;
    }

    // Limiter GR + numeric output peak
    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.drawText ("LIMITER GR", 12.0f, grY - 2.0f, 84.0f, 14.0f,
                juce::Justification::centredLeft);
    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    g.drawText ("-" + juce::String (displayLimiterGr, 1) + " dB",
                96.0f, grY - 3.0f, 70.0f, 16.0f, juce::Justification::centredLeft);

    const float peakDb = juce::Decibels::gainToDecibels (
        juce::jmax (peakHoldOut[0], peakHoldOut[1]), -48.0f);
    g.setColour (C::textMain);
    g.drawText ("OUT PEAK " + juce::String (juce::jlimit (-48.0f, 0.0f, peakDb), 1) + " dB",
                166.0f, grY - 3.0f, bounds.getWidth() - 178.0f, 16.0f,
                juce::Justification::centredRight);
}

//==============================================================================
GuttaElementContent::GuttaElementContent (GuttaElementProcessor& p)
    : processor (p),
      eqPanel (p), meterPanel (p)
{
    setLookAndFeel (&lookAndFeel);

    auto setupKnob = [this] (juce::Slider& slider, juce::Label& label,
                             const juce::String& name, int textBoxWidth)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, textBoxWidth, 18);
        slider.setColour (juce::Slider::textBoxTextColourId, C::textMain);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        label.setText (name, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        label.setJustificationType (juce::Justification::centred);
        // Run #36 (Crown Me look): knob names in gold, like the titles.
        label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (label);
    };

    setupKnob (elementSlider, elementLabel, "ELEMENT", 72);
    setupKnob (lowSlider, lowLabel, "LOW", 56);
    setupKnob (midSlider, midLabel, "MID", 56);
    setupKnob (highSlider, highLabel, "HIGH", 56);
    setupKnob (limiterSlider, limiterLabel, "LIMITER", 56);

    // Run #48: "the sauce" knobs - GAIN RIDE and CHARACTER, bottom
    // panel flanking the LEARN crown (see resized()).
    setupKnob (rideSlider, rideLabel, "GAIN RIDE", 56);
    setupKnob (characterSlider, characterLabel, "CHARACTER", 56);
    // The bottom-panel gaps are knob-wide (72 px), so these two names
    // run at 11 pt instead of the 14 pt the other knob names use.
    rideLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    characterLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));

    auto setupTrim = [this] (juce::Slider& slider, juce::Label& label,
                             const juce::String& name)
    {
        // Rotary knobs, matching the approved design (INPUT and OUTPUT
        // are knobs there, not sliders).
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
    };

    setupTrim (inputSlider, inputLabel, "INPUT");
    setupTrim (outputSlider, outputLabel, "OUTPUT");

    // Run #48 fix (BLUEPRINT §2/§10 item 2): little two-word down/up
    // sublabel under EVERY rotary knob, small gold letters. Exact
    // wording, down = one thing, up = the other. Narrow bottom knobs
    // (RIDE / CHARACTER, 72 px wide) run at 8.5 pt in an 88 px label
    // so the text fits without touching the neighbouring sublabel.
    auto setupSublabel = [this] (juce::Label& label, const juce::String& text,
                                 float fontSize)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (fontSize, juce::Font::bold)));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (label);
    };
    setupSublabel (lowSubLabel,       "down thin / up fat",      10.0f);
    setupSublabel (midSubLabel,       "down scooped / up full",  10.0f);
    setupSublabel (highSubLabel,      "down dull / up bright",   10.0f);
    setupSublabel (inputSubLabel,     "down quiet / up loud",    10.0f);
    setupSublabel (elementSubLabel,   "down dry / up full",      10.0f);
    setupSublabel (limiterSubLabel,   "down soft / up hard",     10.0f);
    setupSublabel (rideSubLabel,      "down off / up steady",    8.5f);
    setupSublabel (characterSubLabel, "down warm / up open",     8.5f);
    setupSublabel (outputSubLabel,    "down quiet / up loud",    10.0f);

    addAndMakeVisible (dynamicsButton);
    addAndMakeVisible (bypassButton);

    // Learn: the crown toggle (crown standard) + its status line.
    learnButton.setComponentID ("crownLearn");
    addAndMakeVisible (learnButton);

    learnLabel.setText ("LEARN: PRESS IT, PLAY THE TRACK, THEN STOP - IT SETS ELEMENT, EQ + LIMITER TO RADIO LOUDNESS.",
                        juce::dontSendNotification);
    learnLabel.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    learnLabel.setJustificationType (juce::Justification::centred);
    learnLabel.setColour (juce::Label::textColourId, C::textDim);
    addAndMakeVisible (learnLabel);

    addAndMakeVisible (eqPanel);
    addAndMakeVisible (meterPanel);

    auto& state = processor.getValueTreeState();
    elementAttachment = std::make_unique<SliderAttachment> (state, "element", elementSlider);
    lowAttachment = std::make_unique<SliderAttachment> (state, "lowEq", lowSlider);
    midAttachment = std::make_unique<SliderAttachment> (state, "midEq", midSlider);
    highAttachment = std::make_unique<SliderAttachment> (state, "highEq", highSlider);
    limiterAttachment = std::make_unique<SliderAttachment> (state, "limiter", limiterSlider);
    inputAttachment = std::make_unique<SliderAttachment> (state, "inputGain", inputSlider);
    outputAttachment = std::make_unique<SliderAttachment> (state, "outputGain", outputSlider);
    dynamicsAttachment = std::make_unique<ButtonAttachment> (state, "dynamics", dynamicsButton);
    bypassAttachment = std::make_unique<ButtonAttachment> (state, "bypass", bypassButton);
    learnAttachment = std::make_unique<ButtonAttachment> (state, "learn", learnButton);
    rideAttachment = std::make_unique<SliderAttachment> (state, "ride", rideSlider);
    characterAttachment = std::make_unique<SliderAttachment> (state, "character", characterSlider);

    // Run #48: dragging the RIDE / CHARACTER knob marks it as
    // user-set, so a later preset pick leaves it alone (see
    // applyPreset). Programmatic moves (presets, LEARN, A-B) never
    // fire onDragStart, so they never set these flags.
    rideSlider.onDragStart = [this] { processor.markRideUserSet(); };
    characterSlider.onDragStart = [this] { processor.markCharacterUserSet(); };

    // Run #47: GUTTA preset picker, gold-on-black to match the Crown Me
    // look, in the PRESET strip at the BOTTOM (y860-896 — it used to sit
    // top-left). Items come from the "preset" parameter itself, so the
    // list can never drift from the processor's choices. onChange calls
    // processor.applyPreset - but only for a genuine new pick (see
    // lastAppliedPreset in the header): the attachment restoring the
    // saved preset on window reopen must not reset tweaked knobs.
    // It also applies the preset's visual scheme (EQ / crown colours).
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
    // Paint the face in the restored preset's colours on open (default
    // gold for Sweet Spot) — the EQ, crown jewel and header crown all
    // follow the preset from the first paint, not just after a new pick.
    applyPresetVisuals (lastAppliedPreset);

    // Run #48: A-B compare box, gold-on-black like the preset picker.
    // Items come from the "ab" parameter itself, so the list can never
    // drift. onChange calls processor.applyAB - but only for a genuine
    // new pick (see lastAppliedAB in the header): the attachment
    // restoring the saved A-B choice on window reopen must not
    // re-apply anything.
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

GuttaElementContent::~GuttaElementContent()
{
    setLookAndFeel (nullptr);
}

void GuttaElementContent::applyPresetVisuals (int presetIndex)
{
    const int idx = juce::jlimit (0, 4, presetIndex);
    const juce::Colour accent = presetAccentColour (idx);
    lookAndFeel.presetAccent = accent;
    eqPanel.setPresetScheme (idx);
    // The header crown tint in paint() reads lastAppliedPreset, and the
    // gold frame is never recoloured — it stays gold for every preset.
    repaint();
}

void GuttaElementContent::timerCallback()
{
    eqPanel.repaint();
    meterPanel.repaint();

    // Run #48 fix (BLUEPRINT §10 item 8): host-driven preset changes
    // (automation, preset load) must recolour the face too. If the
    // `preset` param moved since the last applied pick, apply it and
    // update the visuals. The attachment restoring the saved preset on
    // window reopen matches lastAppliedPreset, so it never re-applies
    // over tweaked knobs.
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

    // Learn: if a pass finalized itself when the transport stopped,
    // switch the toggle back off so the crown tells the truth.
    if (processor.consumeLearnAutoFinalized())
    {
        if (auto* learnParam = processor.getValueTreeState().getParameter ("learn"))
            learnParam->setValueNotifyingHost (0.0f);
    }

    const int learnStatus = processor.getLearnStatus();
    // Run #33: FINISHED pop - when a pass flips 1 -> 2, the status
    // line reads READY - LEARNED! FINISHED for 3 s, then the READY line below.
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
        // Run #46: permanent READY - LEARNED! FINISHED line (was LEARN SET).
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
        learnText = "LEARN: PRESS IT, PLAY THE TRACK, THEN STOP - IT SETS ELEMENT, EQ + LIMITER TO RADIO LOUDNESS.";
    }

    if (learnPopActive)
        learnText = "READY - LEARNED!  FINISHED  -  CLEAN, DRY AND UPFRONT AT -14 LUFS";
    if (learnText != lastLearnText)
    {
        lastLearnText = learnText;
        learnLabel.setText (learnText, juce::dontSendNotification);
        learnLabel.setColour (juce::Label::textColourId, learnColour);
    }

    // Crown standard: gold while idle / learning, red and black once a
    // learn pass has been applied (status 2). Repaint while learning so
    // the crown's halo pulses.
    lookAndFeel.learnFinished = (learnStatus == 2);
    if (learnStatus == 1)
        learnButton.repaint();
    // Run #33: repaint while learning / popping so the red progress
    // line and the FINISHED frame actually move.
    if (learnStatus == 1 || learnPopActive)
        repaint();
}

void GuttaElementContent::paint (juce::Graphics& g)
{
    // Layout follows the approved design: centred crown header, TONE
    // panel on top, INPUT / big ELEMENT / meters across the middle,
    // LIVE EQ under that, LIMITER - LEARN - OUTPUT along the bottom.
    // Run #36 (Crown Me look): once LEARN has landed, the whole window
    // turns BLACK AND RED - black body, solid red frame, red header
    // crown and red title - and stays that way on reload (learn status
    // is persisted in the APVTS, same as Run #33).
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
        g.fillRect (0, 0, getWidth(), 320);
    }

    // Run #46 (blueprint: glamorous studio background, like the Magic Mic
    // design): warm golden light washing down from the top, red velvet
    // curtain drapes down both sides, sparkling bokeh dots, and a
    // RECTANGULAR ornate gold frame around the crown and title. Painted
    // in code with fixed positions, so it looks the same on every open.
    // (JUCE host plugin windows are rectangles — the frame is the face
    // drawn inside it. The red sideways-oval design is REJECTED — do
    // not use it, here or anywhere else in this file.)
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
        // Rectangular ornate gold frame around the crown and title —
        // double gold border: outer ~3 px bright gold, inner ~1.5 px
        // darker gold, same inset rect the old ellipse used. Rectangular,
        // NOT elliptical: the sideways-oval frame is REJECTED (BLUEPRINT
        // §2/§10 item 1, final framed cover).
        g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.85f));
        g.drawRoundedRectangle (juce::Rectangle<float> (14.0f, 8.0f, bw - 28.0f, 200.0f),
                                12.0f, 3.0f);
        g.setColour (juce::Colour (0xffc8891a).withAlpha (0.85f));
        g.drawRoundedRectangle (juce::Rectangle<float> (20.0f, 14.0f, bw - 40.0f, 188.0f),
                                10.0f, 1.5f);
    }
    g.setColour (C::red.withAlpha (learnDone ? 1.0f : 0.30f));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 12.0f,
                            learnDone ? 3.0f : 2.0f);

    // Red top strip
    g.setColour (C::red);
    g.fillRect (0, 0, getWidth(), 4);

    // Gold crown mark above the title (same three-point silhouette as
    // the LEARN crown, drawn small).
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
        // Run #33: header crown is bigger (0.55 scale, was 0.36) - the
        // mockup's gold crown mark, not a tiny glyph.
        crown.applyTransform (juce::AffineTransform::scale (0.55f, 0.55f)
                                  .followedBy (juce::AffineTransform::translation (334.0f, 8.0f)));
        // Run #36: header crown turns red once learned, gold otherwise.
        // Run #48 fix: while NOT learned it is tinted with the preset's
        // accent colour (gold for Sweet Spot, so the default look is
        // unchanged); black-and-red still wins once learned.
        // BLUEPRINT: crown ALWAYS visible on READY — gold before LEARN, black-and-red after.
        // Same crown path in both states; only the fill colour flips.
        g.setColour (learnDone ? C::red : presetAccentColour (lastAppliedPreset));
        g.fillPath (crown);
    }

    // Title + subtitle, centred. Run #33: large GOLD title (was small
    // white) - the mockup header. Run #36: red once learned.
    g.setColour (learnDone ? C::red : juce::Colour (0xfff2c14e));
    g.setFont (juce::Font (juce::FontOptions (36.0f, juce::Font::bold)));
    g.drawText ("GUTTA ELEMENT", 0, 42, getWidth(), 36, juce::Justification::centred);

    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    g.drawText ("DGUTTA912  -  THE INTELLIGENT MIX-BUS  -  DYNAMIC TONE SHAPER",
                0, 74, getWidth(), 18, juce::Justification::centred);

    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("CEILING -1.0 dBFS", 0, 92, getWidth(), 14, juce::Justification::centred);

    auto drawPanel = [&] (juce::Rectangle<int> r)
    {
        g.setColour (C::panel);
        g.fillRoundedRectangle (r.toFloat(), 10.0f);
        // Run #36: panel edges turn red once learned.
        g.setColour (learnDone ? C::red : C::panelEdge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, learnDone ? 2.0f : 1.0f);
    };

    // TONE panel (LOW / MID / HIGH)
    drawPanel ({ 16, 112, 688, 168 });
    g.setColour (C::red);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("TONE - LOW / MID / HIGH", 32, 120, 300, 18, juce::Justification::centredLeft);

    // Middle row side panels (the meter panel draws its own background)
    drawPanel ({ 16, 292, 140, 228 });    // INPUT
    drawPanel ({ 164, 292, 216, 228 });   // ELEMENT (core blend)

    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.drawText ("TARGET ZONE", 16, 302, 140, 14, juce::Justification::centred);
    g.drawText ("CORE BLEND", 164, 302, 216, 14, juce::Justification::centred);

    // Bottom panel (LIMITER / RIDE / CHARACTER / OUTPUT left to right,
    // LEARN crown in the bottom-RIGHT corner) and the strips below it:
    // PRESET strip (preset centre, A-B centre-right) then the footer
    // strip (DYNAMICS left, BYPASS right). BLUEPRINT §10 item 3 bottom
    // row, left to right: LIVE EQ (the full-width panel above, y532-708)
    // / PRESET / A-B / crown LEARN bottom-right.
    drawPanel ({ 16, 720, 688, 128 });
    drawPanel ({ 16, 860, 688, 36 });   // PRESET strip
    drawPanel ({ 16, 900, 688, 36 });   // footer strip

    // Run #48 fix (BLUEPRINT §10 item 4): the PRESET box POPS — a gold
    // glow halo (rounded rect expanded ~3 px, gold) plus a 2 px gold
    // outline behind the preset box, drawn here in paint() so it sits
    // behind the ComboBox itself. Bold 13-14 pt gold text comes from
    // ElementLookAndFeel::getComboBoxFont.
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

    // Run #33: LEARN progress - a thin RED line under the LEARN crown
    // that fills left to right while it listens (elapsed / 3 s), and
    // a red frame around the crown for 3 s after it lands (the
    // FINISHED pop). The crown is gold while learning, red-and-black
    // once learned, and stays that way on reload. Crown is bottom-right
    // (x448-698), so the line and the pop frame live under/around it.
    {
        const int ls = processor.getLearnStatus();
        if (ls == 1 || ls == 2)
        {
            const float prog = ls == 2 ? 1.0f
                : juce::jlimit (0.0f, 1.0f, processor.getLearnElapsedSeconds() / 3.0f);
            auto bar = juce::Rectangle<float> (448.0f, 836.0f, 250.0f, 8.0f);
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
                g.drawRoundedRectangle (juce::Rectangle<float> (448.0f, 736.0f, 250.0f, 96.0f).expanded (3.0f), 10.0f, 3.0f);
            }
        }
    }
}

void GuttaElementContent::resized()
{
    // Run #48 fix (BLUEPRINT §10 item 3): the preset picker lives in
    // the PRESET strip at the BOTTOM (y860-896), centred — it used to
    // sit top-left (16, 8)/(16, 26), which the final framed cover
    // forbids ("no preset bar at the top"). The A-B box sits in the
    // same strip, centre-right, next to the preset.
    presetLabel.setBounds (176, 866, 60, 26);
    presetBox.setBounds (240, 862, 240, 30);
    abLabel.setBounds (496, 866, 40, 26);
    abBox.setBounds (540, 862, 120, 26);

    // TONE panel: LOW / MID / HIGH across the top, as in the design.
    // Sliders keep h100 (bottom 264); the down/up sublabel sits
    // y266-278, inside the 112-280 panel.
    lowLabel.setBounds (76, 144, 120, 18);
    lowSlider.setBounds (76, 164, 120, 100);
    lowSubLabel.setBounds (76, 266, 120, 12);
    midLabel.setBounds (300, 144, 120, 18);
    midSlider.setBounds (300, 164, 120, 100);
    midSubLabel.setBounds (300, 266, 120, 12);
    highLabel.setBounds (524, 144, 120, 18);
    highSlider.setBounds (524, 164, 120, 100);
    highSubLabel.setBounds (524, 266, 120, 12);

    // Middle row: INPUT knob left, big ELEMENT knob centre, meters right.
    // INPUT slider keeps h128 (bottom 474); sublabel y476-488, inside
    // the 292-520 panel. ELEMENT slider is h158 (bottom 500, was 164);
    // sublabel y502-514, inside the panel.
    inputLabel.setBounds (26, 322, 120, 18);
    inputSlider.setBounds (22, 346, 128, 128);
    inputSubLabel.setBounds (22, 476, 128, 12);

    elementLabel.setBounds (174, 322, 196, 18);
    elementSlider.setBounds (174, 342, 196, 158);
    elementSubLabel.setBounds (174, 502, 196, 12);

    meterPanel.setBounds (388, 292, 316, 228);

    // LIVE EQ under the middle row — the bottom row's left element
    // (BLUEPRINT §10 item 3: EQ bottom left). It stays full-width
    // (16, 532, 688, 176): a literal same-row share with preset/A-B/
    // crown would shrink the 20 Hz-20 kHz curve and its 8 spectrum
    // bars to ~220 px wide and make them illegible, so the EQ anchors
    // the lower half directly above the bottom row instead.
    eqPanel.setBounds (16, 532, 688, 176);

    // Bottom panel, left to right: LIMITER / RIDE / CHARACTER / OUTPUT,
    // then the LEARN crown in the bottom-RIGHT corner (448-698).
    // Bottom sliders are h82 (bottom 834, was 88); sublabels sit
    // y836-848, exactly on the panel's bottom edge, clear of the red
    // progress line (x448-698) and of each other. The crown is 250 x 96
    // (Run #33 hero crown), with the red progress line under it.
    limiterLabel.setBounds (20, 732, 120, 18);
    limiterSlider.setBounds (20, 752, 120, 82);
    limiterSubLabel.setBounds (28, 836, 104, 12);

    rideLabel.setBounds (152, 732, 72, 18);
    rideSlider.setBounds (152, 752, 72, 82);
    rideSubLabel.setBounds (146, 836, 84, 12);

    characterLabel.setBounds (236, 732, 72, 18);
    characterSlider.setBounds (236, 752, 72, 82);
    characterSubLabel.setBounds (230, 836, 84, 12);

    outputLabel.setBounds (320, 732, 120, 18);
    outputSlider.setBounds (320, 752, 120, 82);
    outputSubLabel.setBounds (324, 836, 112, 12);

    // Run #48 fix (BLUEPRINT §10 item 3): crown LEARN in the bottom
    // RIGHT corner (was bottom-centre, 235, 736). No pill behind it —
    // the crown IS the button.
    learnButton.setBounds (448, 736, 250, 96);

    // Footer strip (y900-936): the two remaining toggles, split left / right.
    dynamicsButton.setBounds (28, 905, 150, 26);
    bypassButton.setBounds (542, 905, 150, 26);

    // Learn status line under everything (the design's status text spot).
    // It spans the full width at y944-974, directly underneath the
    // bottom-right crown's column, and reads "READY — LEARNED!
    // FINISHED ..." permanently once a pass lands (set in
    // timerCallback, persisted via the learn status in the APVTS).
    learnLabel.setBounds (16, 944, 688, 30);
}

//==============================================================================
// Resizable editor shell: the design-size content lives at 720 x 988 and
// is scaled to whatever size the host/user picks. The default size is
// ~0.78 scale (562 x 771) so the whole face fits a 1280 x 800 MacBook Air
// screen; limits are 50%-100% of design size, aspect locked to design.
GuttaElementEditor::GuttaElementEditor (GuttaElementProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);

    setResizable (true, false);
    if (auto* boundsConstrainer = getConstrainer())
    {
        boundsConstrainer->setFixedAspectRatio ((double) GuttaElementContent::designWidth
                                                / (double) GuttaElementContent::designHeight);
        boundsConstrainer->setSizeLimits (GuttaElementContent::designWidth / 2,
                                          GuttaElementContent::designHeight / 2,
                                          GuttaElementContent::designWidth,
                                          GuttaElementContent::designHeight);
    }
    setResizeLimits (GuttaElementContent::designWidth / 2,
                     GuttaElementContent::designHeight / 2,
                     GuttaElementContent::designWidth,
                     GuttaElementContent::designHeight);

    // Default: scale ~0.78 -> 562 x 771, fits 1280 x 800 with room for
    // the host window chrome and the macOS menu bar / Dock.
    setSize (562, 771);
}

void GuttaElementEditor::resized()
{
    const float scale = (float) getWidth() / (float) GuttaElementContent::designWidth;
    content.setTransform (juce::AffineTransform::scale (scale));
    content.setBounds (0, 0, GuttaElementContent::designWidth,
                       GuttaElementContent::designHeight);
}
