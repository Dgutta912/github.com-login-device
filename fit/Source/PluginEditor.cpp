#include "PluginEditor.h"

#include "FaceData.h"

#include <cmath>

namespace
{
const juce::Colour kGold (0xffd4af37);
const juce::Colour kGoldDim (0xff8a6d2f);
const juce::Colour kText (0xffe8e6df);
const juce::Colour kTextDim (0xff9a978c);
const juce::Colour kValueGold (0xfff0d089);
const juce::Colour kRed (0xffff2b2b);
const juce::Colour kRedDeep (0xffa01622);
const juce::Colour kBeat (0xffb0766a);   // dim rose, like the poster
const juce::Colour kPlate (0xff101114);

juce::String fmtDb (float v, const char* unit = " dB")
{
    if (v <= -89.0f) return "--";
    return juce::String (v, 1) + unit;
}

// Magnitude response (dB) of one RBJ biquad at frequency f - the
// editor-side twin of the processor's coefficient math, used only
// to draw the EQ curve.
double biquadResponseDb (int kind, double sr, double fc, double qOrSlope,
                         double gainDb, double f)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    double b0, b1, b2, a0, a1, a2;
    if (kind == 1 || kind == 2) // shelves
    {
        const double S = qOrSlope;
        const double alpha = sw * 0.5 * std::sqrt ((A + 1.0 / A) * (1.0 / S - 1.0) + 2.0);
        const double sqA = std::sqrt (A);
        if (kind == 1)
        {
            b0 = A * ((A + 1.0) - (A - 1.0) * cw + 2.0 * sqA * alpha);
            b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw);
            b2 = A * ((A + 1.0) - (A - 1.0) * cw - 2.0 * sqA * alpha);
            a0 = (A + 1.0) + (A - 1.0) * cw + 2.0 * sqA * alpha;
            a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw);
            a2 = (A + 1.0) + (A - 1.0) * cw - 2.0 * sqA * alpha;
        }
        else
        {
            b0 = A * ((A + 1.0) + (A - 1.0) * cw + 2.0 * sqA * alpha);
            b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw);
            b2 = A * ((A + 1.0) + (A - 1.0) * cw - 2.0 * sqA * alpha);
            a0 = (A + 1.0) - (A - 1.0) * cw + 2.0 * sqA * alpha;
            a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw);
            a2 = (A + 1.0) - (A - 1.0) * cw - 2.0 * sqA * alpha;
        }
    }
    else // peaking
    {
        const double alpha = sw / (2.0 * qOrSlope);
        b0 = 1.0 + alpha * A; b1 = -2.0 * cw; b2 = 1.0 - alpha * A;
        a0 = 1.0 + alpha / A; a1 = -2.0 * cw; a2 = 1.0 - alpha / A;
    }
    const double w = 2.0 * juce::MathConstants<double>::pi * f / sr;
    const double c1 = std::cos (w), s1 = std::sin (w);
    const double c2 = std::cos (2.0 * w), s2 = std::sin (2.0 * w);
    const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
    const double dr = a0 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
    const double mag2 = (nr * nr + ni * ni) / juce::jmax (1.0e-12, dr * dr + di * di);
    return 10.0 * std::log10 (juce::jmax (1.0e-9, mag2));
}
}

//==============================================================================
FitLookAndFeel::FitLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, kValueGold);
    setColour (juce::Slider::textBoxBackgroundColourId, kPlate);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, kText);
    setColour (juce::TextButton::buttonColourId, kPlate);
    setColour (juce::TextButton::textColourOffId, kGold);
    setColour (juce::ToggleButton::textColourId, kGold);
}

void FitLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                       float pos, float startAngle, float endAngle,
                                       juce::Slider& slider)
{
    const bool isFit = slider.getName() == "fit";
    const float minDim = (float) juce::jmin (width, height);
    const float radius = minDim * (isFit ? 0.55f : 0.50f);
    const juce::Point<float> centre ((float) x + (float) width * 0.5f,
                                     (float) y + (float) height * 0.5f);
    const float angle = startAngle + pos * (endAngle - startAngle);

    // FIT burns red behind the knob, like the poster's lit ring.
    if (isFit)
    {
        g.setColour (juce::Colour (0x2eff2020));
        g.fillEllipse (centre.x - radius - 11.0f, centre.y - radius - 11.0f,
                       (radius + 11.0f) * 2.0f, (radius + 11.0f) * 2.0f);
    }

    // Value arc: full-range track, then the live value.
    const float arcRadius = radius + 7.0f;
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                         startAngle, endAngle, true);
    g.setColour (juce::Colour (0xff2c2c31));
    g.strokePath (track, juce::PathStrokeType (3.0f));
    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                       startAngle, angle, true);
    g.setColour (isFit ? kRed : kGold);
    g.strokePath (arc, juce::PathStrokeType (3.0f));

    // The black disc.
    g.setColour (juce::Colour (0xff101013));
    g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
    g.setColour (juce::Colour (0xff000000));
    g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);
    g.setColour (juce::Colour (0x14ffffff));
    g.fillEllipse (centre.x - radius * 0.62f, centre.y - radius * 0.78f,
                   radius * 1.24f, radius * 0.62f);

    // The jeweled ring: red gems seated on the rim, like the poster.
    const int gems = isFit ? 16 : 14;
    for (int i = 0; i < gems; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * (float) i / (float) gems
                      - juce::MathConstants<float>::halfPi;
        const float gx = centre.x + std::cos (a) * (radius + 1.5f);
        const float gy = centre.y + std::sin (a) * (radius + 1.5f);
        const float gr = isFit ? 3.1f : 2.4f;
        g.setColour ((i % 2 == 0) ? juce::Colour (0xffd42438) : kRedDeep);
        g.fillEllipse (gx - gr, gy - gr, gr * 2.0f, gr * 2.0f);
    }

    // Gold pointer + centre cap.
    juce::Path pointer;
    pointer.addRectangle (-1.6f, -radius * 0.92f, 3.2f, radius * 0.58f);
    g.setColour (kGold);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle)
                            .translated (centre.x, centre.y));
    g.fillEllipse (centre.x - 3.0f, centre.y - 3.0f, 6.0f, 6.0f);
}

void FitLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                       bool, bool)
{
    // The BYPASS plate: dark plate over the poster's empty plate,
    // red dot + red border while bypass is engaged.
    auto r = button.getLocalBounds().toFloat().reduced (1.5f);
    const bool on = button.getToggleState();
    g.setColour (juce::Colour (0xf20d0d10));
    g.fillRoundedRectangle (r, 6.0f);
    if (on)
    {
        g.setColour (juce::Colour (0x40ff2020));
        g.drawRoundedRectangle (r.expanded (1.0f), 7.0f, 3.0f);
    }
    g.setColour (on ? kRed : juce::Colour (0xff3a3b42));
    g.drawRoundedRectangle (r, 6.0f, on ? 1.8f : 1.2f);

    const float cy = r.getCentreY();
    g.setColour (on ? juce::Colour (0xffff3030) : juce::Colour (0xff571d1d));
    g.fillEllipse (r.getX() + 12.0f, cy - 4.0f, 8.0f, 8.0f);

    g.setColour (kGold);
    g.setFont (juce::Font (juce::FontOptions (
        juce::jmin (15.0f, r.getHeight() * 0.42f), juce::Font::bold)));
    g.drawText (button.getButtonText(),
                r.withTrimmedLeft (26.0f).withTrimmedRight (6.0f),
                juce::Justification::centred, false);
}

void FitLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                           const juce::Colour&, bool isHighlighted, bool isDown)
{
    // The A-B plate, matching the BYPASS plate.
    auto r = button.getLocalBounds().toFloat().reduced (1.5f);
    g.setColour (juce::Colour (0xf20d0d10));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (isDown || isHighlighted ? kGold : juce::Colour (0xff3a3b42));
    g.drawRoundedRectangle (r, 6.0f, isDown ? 1.8f : 1.2f);
}

void FitLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button,
                                     bool, bool)
{
    g.setColour (kGold);
    g.setFont (juce::Font (juce::FontOptions (
        juce::jmin (15.0f, (float) button.getHeight() * 0.42f), juce::Font::bold)));
    g.drawText (button.getButtonText(), button.getLocalBounds(),
                juce::Justification::centred, false);
}

//==============================================================================
void CrownButton::paint (juce::Graphics& g)
{
    // Transparent over the printed crown: only the LEARN state
    // shows, as a glow around the crown.
    const int status = proc.getLearnStatus();
    if (status == 0)
        return;

    auto area = getLocalBounds().toFloat().reduced (2.0f, 6.0f);
    float alpha = 0.0f;
    juce::Colour glow = kGold;
    if (status == 1)
    {
        alpha = 0.30f + 0.28f * std::abs (std::sin (pulse * 6.28318f));
        glow = kGold;
    }
    else if (status == 2)
    {
        alpha = 0.42f;
        glow = juce::Colour (0xffff5030);
    }
    else
    {
        alpha = 0.30f;
        glow = kRed;
    }

    juce::ColourGradient grad (glow.withAlpha (alpha), area.getCentreX(), area.getCentreY(),
                               glow.withAlpha (0.0f), area.getX(), area.getCentreY(), true);
    g.setGradientFill (grad);
    g.fillEllipse (area);
}

void CrownButton::mouseDown (const juce::MouseEvent&)
{
    if (auto* param = proc.getValueTreeState().getParameter ("learn"))
        param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
}

//==============================================================================
void SpectrumView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (0xff12040a));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colour (0xff571c26));
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);

    const auto plot = bounds.reduced (34.0f, 14.0f).withTrimmedBottom (16.0f);
    const double sr = juce::jmax (1000.0, proc.getSampleRate());
    auto xForFreq = [&plot] (double f)
    {
        const double t = (std::log10 (f) - std::log10 (20.0))
                       / (std::log10 (20000.0) - std::log10 (20.0));
        return plot.getX() + (float) (t * (double) plot.getWidth());
    };
    // EQ gain scale: +6 dB top .. -12 dB bottom (tightened in fix
    // round 2 so a learned carve reads as a clear valley, not a
    // near-flat line on a 24 dB axis).
    auto yForGain = [&plot] (double db)
    {
        const double t = (6.0 - juce::jlimit (-12.0, 6.0, db)) / 18.0;
        return plot.getY() + (float) (t * (double) plot.getHeight());
    };
    // Level scale for the band curves: 0 dBFS top .. -66 bottom.
    auto yForLevel = [&plot] (double db)
    {
        const double t = (0.0 - juce::jlimit (-66.0, 0.0, db)) / 66.0;
        return plot.getY() + (float) (t * (double) plot.getHeight());
    };

    // Grid: 0 dB gain line + frequency ticks.
    g.setColour (juce::Colour (0xff4a1620));
    g.drawHorizontalLine ((int) yForGain (0.0), plot.getX(), plot.getRight());
    g.setFont (juce::Font (juce::FontOptions (9.0f)));
    g.setColour (kTextDim);
    for (double f : { 20.0, 50.0, 100.0, 500.0, 1000.0, 5000.0, 10000.0, 20000.0 })
    {
        const float x = xForFreq (f);
        g.setColour (juce::Colour (0xff33121a));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (kTextDim);
        g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k"
                               : juce::String ((int) f),
                    juce::Rectangle<float> (x - 14.0f, plot.getBottom() + 1.0f, 28.0f, 10.0f),
                    juce::Justification::centred, false);
    }
    g.drawText ("+6", juce::Rectangle<float> (bounds.getX() + 4.0f, plot.getY() - 4.0f, 26.0f, 10.0f),
                juce::Justification::centredLeft, false);
    g.drawText ("-12", juce::Rectangle<float> (bounds.getX() + 4.0f, plot.getBottom() - 6.0f, 26.0f, 10.0f),
                juce::Justification::centredLeft, false);

    //==================================================================
    // The spectra (fix round 2, the Pocket / Phil Speiser
    // standard): BEAT and VOCAL as smooth FILLED shapes built from
    // the processor's 40-band spectrum - log-interpolated across
    // 96 columns, filled down to the floor with a glowing top
    // edge. The old drawing joined the four analysis bands with
    // straight segments, which sliced across the graph as
    // diagonals and told him nothing true.
    auto specAt = [&] (bool vocal, double f) -> float
    {
        const double lo = std::log10 ((double) FitProcessor::specCentreHz (0));
        const double hi = std::log10 ((double) FitProcessor::specCentreHz (FitProcessor::numSpecBands - 1));
        double t = (std::log10 (f) - lo) / (hi - lo);
        t = juce::jlimit (0.0, 1.0, t);
        const double pos = t * (double) (FitProcessor::numSpecBands - 1);
        const int i0 = (int) std::floor (pos);
        const int i1 = juce::jmin (i0 + 1, FitProcessor::numSpecBands - 1);
        const float frac = (float) (pos - (double) i0);
        const float a = vocal ? proc.getSpecVocalDb (i0) : proc.getSpecBeatDb (i0);
        const float b = vocal ? proc.getSpecVocalDb (i1) : proc.getSpecBeatDb (i1);
        return a + (b - a) * frac;
    };
    const int specSteps = 96;
    auto drawSpectrum = [&] (bool vocal)
    {
        juce::Path shape;
        for (int i = 0; i <= specSteps; ++i)
        {
            const double f = 20.0 * std::pow (1000.0, (double) i / (double) specSteps);
            const auto pt = juce::Point<float> (xForFreq (f), yForLevel ((double) specAt (vocal, f)));
            if (i == 0) shape.startNewSubPath (pt); else shape.lineTo (pt);
        }
        juce::Path fill = shape;
        fill.lineTo (plot.getRight(), plot.getBottom());
        fill.lineTo (plot.getX(), plot.getBottom());
        fill.closeSubPath();
        if (vocal)
        {
            g.setColour (juce::Colour (0xffff3535).withAlpha (0.45f));
            g.fillPath (fill);
            g.setColour (juce::Colour (0xffff2020).withAlpha (0.30f));
            g.strokePath (shape, juce::PathStrokeType (5.0f));
            g.setColour (juce::Colour (0xffff3535));
            g.strokePath (shape, juce::PathStrokeType (2.0f));
        }
        else
        {
            g.setColour (kBeat.withAlpha (0.55f));
            g.fillPath (fill);
            g.setColour (kBeat);
            g.strokePath (shape, juce::PathStrokeType (1.75f));
        }
    };
    drawSpectrum (false);
    drawSpectrum (true);

    //==================================================================
    // The EQ carve (Phil Speiser style): ONE smooth gold curve -
    // the combined response of the four biquads at the current
    // effective (FIT-scaled) gains - with a soft translucent
    // gold fill between the curve and the 0 dB line, a glow under
    // the stroke, and small round node handles on the curve at
    // the four band centres.
    auto& apvts = proc.getValueTreeState();
    const float fitFrac = apvts.getRawParameterValue ("fit")->load() * 0.01f;
    const float gains[4] = {
        apvts.getRawParameterValue ("low")->load() * fitFrac,
        apvts.getRawParameterValue ("lowmid")->load() * fitFrac,
        apvts.getRawParameterValue ("presence")->load() * fitFrac,
        apvts.getRawParameterValue ("air")->load() * fitFrac
    };
    auto eqResponseAt = [&] (double f)
    {
        double db = biquadResponseDb (1, sr, 120.0, 0.9, (double) gains[0], f)
                  + biquadResponseDb (0, sr, 400.0, 0.9, (double) gains[1], f)
                  + biquadResponseDb (0, sr, 3000.0, 0.9, (double) gains[2], f)
                  + biquadResponseDb (2, sr, 9000.0, 0.9, (double) gains[3], f);
        return std::isfinite (db) ? db : 0.0; // never draw a 0/0 notch
    };
    juce::Path eqPath;
    const int steps = 96;
    for (int i = 0; i <= steps; ++i)
    {
        const double f = 20.0 * std::pow (1000.0, (double) i / (double) steps);
        const auto pt = juce::Point<float> (xForFreq (f), yForGain (eqResponseAt (f)));
        if (i == 0) eqPath.startNewSubPath (pt); else eqPath.lineTo (pt);
    }
    {
        juce::Path eqFill = eqPath;
        eqFill.lineTo (plot.getRight(), yForGain (0.0));
        eqFill.lineTo (plot.getX(), yForGain (0.0));
        eqFill.closeSubPath();
        g.setColour (kGold.withAlpha (0.28f));
        g.fillPath (eqFill);
    }
    g.setColour (kGold.withAlpha (0.35f));
    g.strokePath (eqPath, juce::PathStrokeType (5.0f));
    g.setColour (kGold);
    g.strokePath (eqPath, juce::PathStrokeType (2.25f));
    // Node handles at the band centres (EQ centres: 120 / 400 /
    // 3000 / 9000 Hz).
    for (double fc : { 120.0, 400.0, 3000.0, 9000.0 })
    {
        const float x = xForFreq (fc);
        const float y = yForGain (eqResponseAt (fc));
        g.setColour (kGold);
        g.fillEllipse (x - 3.5f, y - 3.5f, 7.0f, 7.0f);
        g.setColour (kGoldDim);
        g.drawEllipse (x - 3.5f, y - 3.5f, 7.0f, 7.0f, 1.2f);
        g.setColour (juce::Colour (0xff2a1e05));
        g.fillEllipse (x - 1.2f, y - 1.2f, 2.4f, 2.4f);
    }

    // Legend.
    g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    g.setColour (kBeat);
    g.drawText ("BEAT", plot.getX() + 6.0f, plot.getY() + 4.0f, 44.0f, 12.0f,
                juce::Justification::centredLeft, false);
    g.setColour (juce::Colour (0xffff3535));
    g.drawText ("VOCAL", plot.getX() + 54.0f, plot.getY() + 4.0f, 48.0f, 12.0f,
                juce::Justification::centredLeft, false);
    g.setColour (kGold);
    g.drawText ("EQ", plot.getX() + 106.0f, plot.getY() + 4.0f, 30.0f, 12.0f,
                juce::Justification::centredLeft, false);

    // Live readouts along the bottom inside edge - the numbers the
    // old face carried on their own row, kept on the poster face by
    // moving them onto the display, which is a live surface anyway.
    const float trim = apvts.getRawParameterValue ("trim")->load() * fitFrac;
    const float quarter = bounds.getWidth() * 0.25f;
    const float ry = bounds.getBottom() - 15.0f;
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.setColour (kBeat);
    g.drawText ("BEAT " + fmtDb (proc.getBeatLevelDb()), bounds.getX() + 6.0f, ry, quarter - 8.0f, 12.0f,
                juce::Justification::centred, false);
    g.setColour (juce::Colour (0xffff3535));
    g.drawText ("VOCAL " + fmtDb (proc.getVocalLevelDb()), bounds.getX() + quarter, ry, quarter - 8.0f, 12.0f,
                juce::Justification::centred, false);
    g.setColour (kText);
    g.drawText ("OUT " + fmtDb (proc.getOutputLevelDb()), bounds.getX() + quarter * 2.0f, ry, quarter - 8.0f, 12.0f,
                juce::Justification::centred, false);
    g.setColour (kGold);
    g.drawText ("TRIM " + fmtDb (trim), bounds.getX() + quarter * 3.0f, ry, quarter - 8.0f, 12.0f,
                juce::Justification::centred, false);
}

//==============================================================================
void PresetBox::paint (juce::Graphics& g)
{
    // Over the poster's red-glowing preset plate: a translucent
    // dark fill so the live name owns the box, the glow border
    // redrawn live, the name in gold.
    //
    // Fix round 3 (edge audit): every painted pixel stays INSIDE
    // the printed plate. Measured on the face artwork, the plate
    // spans design x 353..588, y 518..577; this component sits at
    // design (350, 518) sized 239x64, so in local units the plate
    // is (3, 0, 235, 59). The old paint drew the glow stroke on a
    // rect expanded past the fill, which ran the red halo ~5 px
    // below the plate's bottom edge and ~3 px past its left edge -
    // the spill Gutta saw at the bottom edge. The component seat
    // is unchanged; only the paint geometry moved.
    const float sx = (float) getWidth() / 239.0f;
    const float sy = (float) getHeight() / 64.0f;
    const auto plate = juce::Rectangle<float> (3.0f * sx, 0.0f,
                                               235.0f * sx, 59.0f * sy);
    auto bounds = plate.reduced (1.0f * sx, 1.0f * sy);
    g.setColour (juce::Colour (0xd90b0b0e));
    g.fillRoundedRectangle (bounds, 8.0f * sx);
    g.setColour (juce::Colour (0x59ff2020));
    g.drawRoundedRectangle (plate.reduced (1.75f * sx, 1.75f * sy),
                            8.0f * sx, 3.5f * sx);
    g.setColour (kRed);
    g.drawRoundedRectangle (bounds, 8.0f * sx, 1.6f * sx);

    auto textArea = bounds;
    g.setColour (kGoldDim);
    g.setFont (juce::Font (juce::FontOptions (
        juce::jmin (9.0f, textArea.getHeight() * 0.16f), juce::Font::bold)));
    g.drawText ("<   PRESET   >", textArea.removeFromTop (15.0f * sy),
                juce::Justification::centred, false);
    g.setColour (kGold);
    g.setFont (juce::Font (juce::FontOptions (
        juce::jmin (19.0f, textArea.getHeight() * 0.36f), juce::Font::bold)));
    g.drawText (FitProcessor::presetName (proc.getCurrentPreset()),
                textArea, juce::Justification::centred, false);
}

void PresetBox::mouseDown (const juce::MouseEvent& e)
{
    const int current = proc.getCurrentPreset();
    const int n = FitProcessor::numPresets;
    if (e.position.x < (float) getWidth() / 3.0f)
        proc.applyPreset ((current + n - 1) % n);
    else
        proc.applyPreset ((current + 1) % n);
    repaint();
}

//==============================================================================
FitContent::FitContent (FitProcessor& p)
    : proc (p), crownButton (p), presetBox (p), spectrum (p)
{
    setLookAndFeel (&lookAndFeel);

    faceImage = juce::ImageFileFormat::loadFrom (FitFaceData::faceJpg,
                                                 (size_t) FitFaceData::faceJpgSize);

    statusLabel.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
    statusLabel.setColour (juce::Label::textColourId, kGold);
    statusLabel.setJustificationType (juce::Justification::centredLeft);
    statusLabel.setText ("READY", juce::dontSendNotification);
    addAndMakeVisible (statusLabel);

    hintLabel.setText ("FIT LISTENS TO YOUR VOCAL", juce::dontSendNotification);
    hintLabel.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    hintLabel.setColour (juce::Label::textColourId, kTextDim);
    hintLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (hintLabel);

    addAndMakeVisible (crownButton);
    addAndMakeVisible (presetBox);
    addAndMakeVisible (spectrum);

    auto setupKnob = [this] (juce::Slider& s, const char* name, bool isFit)
    {
        s.setName (name);
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        if (isFit)
        {
            s.setTextBoxStyle (juce::Slider::TextBoxAbove, false, 82, 36);
            s.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffff4040));
            s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff4a1216));
        }
        else
        {
            s.setTextBoxStyle (juce::Slider::TextBoxAbove, false, 76, 30);
            s.setColour (juce::Slider::textBoxTextColourId, kValueGold);
            s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff2e2e33));
        }
        addAndMakeVisible (s);
    };
    setupKnob (lowSlider, "low", false);
    setupKnob (lowmidSlider, "lowmid", false);
    setupKnob (presenceSlider, "presence", false);
    setupKnob (airSlider, "air", false);
    setupKnob (fitSlider, "fit", true);

    // First paint must tell the truth about a restored session
    // (fix round 2): read the live side from the processor
    // instead of assuming A.
    lastShowingB = proc.isShowingB();
    abButton.setButtonText (lastShowingB ? "A-B: B" : "A-B: A");
    abButton.onClick = [this]
    {
        proc.toggleAB();
        abButton.setButtonText (proc.isShowingB() ? "A-B: B" : "A-B: A");
    };
    addAndMakeVisible (abButton);

    bypassButton.setButtonText ("BYPASS");
    addAndMakeVisible (bypassButton);

    auto& apvts = proc.getValueTreeState();
    lowAttachment = std::make_unique<SliderAttachment> (apvts, "low", lowSlider);
    lowmidAttachment = std::make_unique<SliderAttachment> (apvts, "lowmid", lowmidSlider);
    presenceAttachment = std::make_unique<SliderAttachment> (apvts, "presence", presenceSlider);
    airAttachment = std::make_unique<SliderAttachment> (apvts, "air", airSlider);
    fitAttachment = std::make_unique<SliderAttachment> (apvts, "fit", fitSlider);
    bypassAttachment = std::make_unique<ButtonAttachment> (apvts, "bypass", bypassButton);

    startTimerHz (20);
}

FitContent::~FitContent()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

juce::Rectangle<int> FitContent::scaled (juce::Rectangle<int> r) const noexcept
{
    const float s = scale();
    return { juce::roundToInt ((float) r.getX() * s),
             juce::roundToInt ((float) r.getY() * s),
             juce::roundToInt ((float) r.getWidth() * s),
             juce::roundToInt ((float) r.getHeight() * s) };
}

void FitContent::resized()
{
    // Boxes first (blueprint section 17): every live control sits
    // on the seat the poster printed for it, at a real usable size.
    // Design space 960x600; the face plate is drawn behind them.
    statusLabel.setBounds (scaled ({ 146, 52, 252, 20 }));
    // Fix round 3 (edge audit): the right-justified hint text
    // ended ~6 design px from the frame's top-right corner
    // ornament (text to x 814, ornament reaching x 818 at the
    // label's rows) - it read as crowding the frame edge, worse
    // at 640x400 where the font does not shrink with the face.
    // Same label, same wording, same row: the box moves 18 px
    // left so the text ends at 796 with real clearance.
    hintLabel.setBounds (scaled ({ 544, 52, 252, 20 }));
    crownButton.setBounds (scaled ({ 398, 28, 146, 102 }));

    spectrum.setBounds (scaled ({ 173, 168, 595, 222 }));

    // Band knobs: value box above the knob, JUCE TextBoxAbove
    // layout - box lands on the poster's printed value plate, the
    // disc lands on the printed knob seat.
    lowSlider.setBounds (scaled ({ 169, 403, 104, 82 }));
    lowmidSlider.setBounds (scaled ({ 285, 403, 104, 82 }));
    presenceSlider.setBounds (scaled ({ 401, 403, 104, 82 }));
    airSlider.setBounds (scaled ({ 518, 403, 104, 82 }));
    // FIT: the big knob, right-hand seat.
    fitSlider.setBounds (scaled ({ 644, 392, 124, 98 }));

    bypassButton.setBounds (scaled ({ 162, 527, 140, 45 }));
    presetBox.setBounds (scaled ({ 350, 518, 239, 64 }));
    abButton.setBounds (scaled ({ 637, 527, 143, 45 }));
}

void FitContent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
    if (faceImage.isValid())
        g.drawImage (faceImage, getLocalBounds().toFloat());
}

void FitContent::timerCallback()
{
    ++tick;
    crownButton.setPulsePhase ((float) tick / 20.0f);
    crownButton.repaint();
    spectrum.repaint();

    const int status = proc.getLearnStatus();
    if (status != lastLearnStatus)
    {
        lastLearnStatus = status;
        juce::String text = "READY";
        juce::Colour colour = kGold;
        if (status == 1) text = "LEARNING...";
        else if (status == 2) text = "READY - LEARNED! FINISHED";
        else if (status == 3)
        {
            text = proc.getLearnAbortReason() == 2 ? "LEARN - NO BEAT HEARD"
                                                   : "LEARN - NO VOCAL HEARD";
            colour = kRed;
        }
        statusLabel.setText (text, juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, colour);
    }
    if (proc.consumeLearnAutoFinalized())
    {
        statusLabel.setText ("READY - LEARNED! FINISHED", juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, kGold);
    }

    const int preset = proc.getCurrentPreset();
    if (preset != lastPreset)
    {
        lastPreset = preset;
        presetBox.repaint();
    }
    const bool showingB = proc.isShowingB();
    if (showingB != lastShowingB)
    {
        lastShowingB = showingB;
        abButton.setButtonText (showingB ? "A-B: B" : "A-B: A");
    }
}

//==============================================================================
FitEditor::FitEditor (FitProcessor& p)
    : AudioProcessorEditor (p), content (p)
{
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (content);
    setResizable (true, true);
    // Design size 960x600 fits a 1280x800 screen with DAW chrome to
    // spare; resize range 640x400 .. 1200x750 at a fixed aspect.
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (960.0 / 600.0);
        c->setSizeLimits (640, 400, 1200, 750);
    }
    setSize (960, 600);
}

FitEditor::~FitEditor()
{
    setLookAndFeel (nullptr);
}

void FitEditor::resized()
{
    content.setBounds (getLocalBounds());
}
