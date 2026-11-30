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
                                 const juce::String& bandText = "LEARN")
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
        const bool learning = button.getToggleState() && ! learnFinished;

        // Pill background: black once finished, deep red while learning,
        // plain panel while idle.
        if (learnFinished)
        {
            g.setColour (juce::Colour (0xff0b0b0d));
            g.fillRoundedRectangle (bounds, 9.0f);
            g.setColour (brandRed);
        }
        else if (learning)
        {
            g.setGradientFill (juce::ColourGradient (darkRed, bounds.getX(), bounds.getY(),
                                                     juce::Colour (0xff2a0508), bounds.getX(),
                                                     bounds.getBottom(), false));
            g.fillRoundedRectangle (bounds, 9.0f);
            g.setColour (brandRed);
        }
        else
        {
            g.setColour (panelLight);
            g.fillRoundedRectangle (bounds, 9.0f);
            g.setColour (highlighted ? darkRed : panelEdge);
        }
        g.drawRoundedRectangle (bounds, 9.0f, 1.3f);
        // Run #33: thick gold frame (red once learned) so the crown button
        // reads as the hero control, like the mockup's gold crown panel.
        g.setColour (learnFinished ? brandRed : juce::Colour (0xfff2c14e));
        g.drawRoundedRectangle (bounds.reduced (2.5f), 7.0f, 2.2f);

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
        // once finished.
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
        drawJewel (43.5f, 29.0f, 13.0f, 15.0f, juce::Colour (0xffd21f2c));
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
    if (button.getComponentID() == "crownLearn")
    {
        crownlearn::drawCrownButton (g, button, learnFinished, highlighted,
                                     C::panelLight, C::panelEdge, C::red, C::darkRed,
                                     C::textMain, C::textDim, "LEARN");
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
                g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff2c14e),
                                                         bar.getX(), bar.getBottom(),
                                                         C::red, bar.getX(), bar.getY(), false));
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

    // Gold curve, as in the approved design (gold is the crown colour).
    const juce::Colour curveColour = bypassed ? C::textDim : juce::Colour (0xfff2c14e);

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

    setSize (designWidth, designHeight);
    startTimerHz (30);
}

GuttaElementContent::~GuttaElementContent()
{
    setLookAndFeel (nullptr);
}

void GuttaElementContent::timerCallback()
{
    eqPanel.repaint();
    meterPanel.repaint();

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
    // curtain drapes down both sides, sparkling bokeh dots, and a wide
    // sideways-oval gold frame around the crown and title. Painted in code
    // with fixed positions, so it looks the same on every open. (A true
    // oval WINDOW is not possible in JUCE - host plugin windows are
    // rectangles - so the oval is the face/frame drawn inside it.)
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
        // Wide sideways-oval gold frame around the crown and title.
        g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.85f));
        g.drawEllipse (juce::Rectangle<float> (14.0f, 8.0f, bw - 28.0f, 200.0f), 2.0f);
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
        g.setColour (learnDone ? C::red : juce::Colour (0xfff2c14e));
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

    // Bottom panel (LIMITER / LEARN / OUTPUT) and the footer strip
    drawPanel ({ 16, 720, 688, 128 });
    drawPanel ({ 16, 860, 688, 36 });

    // Run #33: LEARN progress - a thin RED line under the LEARN crown
    // that fills left to right while it listens (elapsed / 3 s), and
    // a red frame around the crown for 3 s after it lands (the
    // FINISHED pop). The crown is gold while learning, red-and-black
    // once learned, and stays that way on reload.
    {
        const int ls = processor.getLearnStatus();
        if (ls == 1 || ls == 2)
        {
            const float prog = ls == 2 ? 1.0f
                : juce::jlimit (0.0f, 1.0f, processor.getLearnElapsedSeconds() / 3.0f);
            auto bar = juce::Rectangle<float> (235.0f, 836.0f, 250.0f, 8.0f);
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
                g.drawRoundedRectangle (juce::Rectangle<float> (235.0f, 736.0f, 250.0f, 96.0f).expanded (3.0f), 10.0f, 3.0f);
            }
        }
    }
}

void GuttaElementContent::resized()
{
    // TONE panel: LOW / MID / HIGH across the top, as in the design.
    lowLabel.setBounds (76, 144, 120, 18);
    lowSlider.setBounds (76, 164, 120, 100);
    midLabel.setBounds (300, 144, 120, 18);
    midSlider.setBounds (300, 164, 120, 100);
    highLabel.setBounds (524, 144, 120, 18);
    highSlider.setBounds (524, 164, 120, 100);

    // Middle row: INPUT knob left, big ELEMENT knob centre, meters right.
    inputLabel.setBounds (26, 322, 120, 18);
    inputSlider.setBounds (22, 346, 128, 128);

    elementLabel.setBounds (174, 322, 196, 18);
    elementSlider.setBounds (174, 342, 196, 164);

    meterPanel.setBounds (388, 292, 316, 228);

    // LIVE EQ under the middle row.
    eqPanel.setBounds (16, 532, 688, 176);

    // Bottom panel: LIMITER left, LEARN crown centre, OUTPUT right.
    limiterLabel.setBounds (36, 732, 120, 18);
    limiterSlider.setBounds (36, 752, 120, 88);

    // Run #33: the crown is 250 x 96 (was 190 x 76) - a hero crown
    // like the mockup, with the red progress line under it.
    learnButton.setBounds (235, 736, 250, 96);

    outputLabel.setBounds (564, 732, 120, 18);
    outputSlider.setBounds (564, 752, 120, 88);

    // Footer strip: the two remaining toggles, split left / right.
    dynamicsButton.setBounds (28, 865, 150, 26);
    bypassButton.setBounds (542, 865, 150, 26);

    // Learn status line under everything (the design's status text spot).
    learnLabel.setBounds (16, 904, 688, 30);
}

//==============================================================================
// Resizable editor shell: the design-size content lives at 720 x 948 and
// is scaled to whatever size the host/user picks. The default size is
// ~0.78 scale (562 x 739) so the whole face fits a 1280 x 800 MacBook Air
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

    // Default: scale ~0.78 -> 562 x 739, fits 1280 x 800 with room for
    // the host window chrome and the macOS menu bar / Dock.
    setSize (562, 739);
}

void GuttaElementEditor::resized()
{
    const float scale = (float) getWidth() / (float) GuttaElementContent::designWidth;
    content.setTransform (juce::AffineTransform::scale (scale));
    content.setBounds (0, 0, GuttaElementContent::designWidth,
                       GuttaElementContent::designHeight);
}
