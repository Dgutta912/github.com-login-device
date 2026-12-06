#include "PluginEditor.h"
#include "FaceData.h"

#include <cmath>

// Design geometry (LAYOUT-SPEC.md), design size 1100x550.
namespace Design
{
    constexpr int W = 1100, H = 550;
    const juce::Rectangle<int> logo        { 24, 16, 44, 40 };
    const juce::Rectangle<int> title       { 76, 12, 340, 48 };
    const juce::Rectangle<int> sidechain   { 470, 16, 300, 40 };
    const juce::Rectangle<int> listen      { 906, 14, 160, 44 };
    const juce::Rectangle<int> meterTitle  { 56, 74, 420, 18 };
    const juce::Rectangle<int> meter       { 44, 98, 1012, 200 };   // plot 186 + axis 14
    const juce::Rectangle<int> knobPocket  { 180, 316, 104, 104 };
    const juce::Rectangle<int> knobCarve   { 498, 316, 104, 104 };
    const juce::Rectangle<int> knobGlue    { 816, 316, 104, 104 };
    const juce::Rectangle<int> knobText[3] = { { 140, 424, 184, 32 },
                                               { 458, 424, 184, 32 },
                                               { 776, 424, 184, 32 } };
    // Four slider columns (fix round 2 adds FOCUS, bottom-right,
    // per the approved design picture): even columns across the
    // strip, 232 wide on 256 centres, inside the baked panel.
    const juce::Rectangle<int> sliderLabel[4] = { { 48, 472, 232, 14 },
                                                  { 304, 472, 232, 14 },
                                                  { 560, 472, 232, 14 },
                                                  { 816, 472, 232, 14 } };
    const juce::Rectangle<int> sliderBox[4] = { { 48, 494, 232, 20 },
                                                { 304, 494, 232, 20 },
                                                { 560, 494, 232, 20 },
                                                { 816, 494, 232, 20 } };
    // The FOCUS column follows the approved picture: the live Hz
    // readout sits in the label line OVER the slider, the word
    // FOCUS captions UNDER it.
    const juce::Rectangle<int> focusCaption { 816, 517, 232, 12 };
    const juce::Rectangle<int> footer      { 24, 534, 1052, 13 };

    const juce::Colour cyan   { 0xff39d5e8 };
    const juce::Colour amber  { 0xfff0a832 };
    const juce::Colour teal   { 0xff2fbfae };
    const juce::Colour textDim{ 0xff9aa7b4 };
    const juce::Colour labelTan { 0xffd8b98a };
}

static juce::Colour accentOf (juce::Slider& s)
{
    const int argb = s.getProperties().getWithDefault ("accent", (int) 0xff39d5e8);
    return juce::Colour ((juce::uint32) argb);
}

//==============================================================================
PocketLookAndFeel::PocketLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
}

void PocketLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y,
                                          int width, int height,
                                          float sliderPosProportional,
                                          float rotaryStartAngle,
                                          float rotaryEndAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 3.0f;
    const auto centre = bounds.getCentre();
    const float angle = rotaryStartAngle
                        + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
    const auto accent = accentOf (slider);

    // Tick ring.
    g.setColour (juce::Colour (0xff3a4656));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = rotaryStartAngle + (rotaryEndAngle - rotaryStartAngle) * (float) i / 10.0f;
        const auto p1 = centre.getPointOnCircumference (radius + 2.0f, a);
        const auto p2 = centre.getPointOnCircumference (radius + 5.0f, a);
        g.drawLine ({ p1, p2 }, 1.5f);
    }

    // Value arc.
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius + 1.0f, radius + 1.0f,
                           0.0f, rotaryStartAngle, angle, true);
        g.setColour (accent);
        g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
    }

    // Disc: dark metallic with a top light.
    {
        juce::ColourGradient grad (juce::Colour (0xff3d454f), centre.x, centre.y - radius,
                                   juce::Colour (0xff14181e), centre.x, centre.y + radius, false);
        g.setGradientFill (grad);
        g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (juce::Colour (0xff05070a));
        g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);
        g.setColour (juce::Colour (0x30ffffff));
        g.drawEllipse (centre.x - radius * 0.62f, centre.y - radius * 0.62f,
                       radius * 1.24f, radius * 1.24f, 1.0f);
    }

    // Pointer: a full spoke so the value reads at a glance.
    {
        const auto p1 = centre.getPointOnCircumference (radius * 0.18f, angle);
        const auto p2 = centre.getPointOnCircumference (radius * 0.86f, angle);
        g.setColour (juce::Colours::white);
        g.drawLine ({ p1, p2 }, 3.0f);
    }
}

void PocketLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y,
                                          int width, int height,
                                          float sliderPos, float /*minSliderPos*/,
                                          float /*maxSliderPos*/,
                                          juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto accent = accentOf (slider);
    const float cy = (float) y + (float) height * 0.5f;
    const float x0 = (float) x + 2.0f, x1 = (float) x + (float) width - 2.0f;

    // Track.
    g.setColour (juce::Colour (0xff05070a));
    g.fillRoundedRectangle (x0, cy - 3.0f, x1 - x0, 6.0f, 3.0f);
    g.setColour (juce::Colour (0xff2a3442));
    g.drawRoundedRectangle (x0, cy - 3.0f, x1 - x0, 6.0f, 3.0f, 1.0f);

    // Fill to the thumb.
    g.setColour (accent);
    g.fillRoundedRectangle (x0, cy - 2.0f, juce::jmax (0.0f, sliderPos - x0), 4.0f, 2.0f);

    // Thumb: a chunky block with a dark centre line.
    const float tw = 22.0f, th = (float) height;
    const float tx = juce::jlimit (x0, x1 - tw, sliderPos - tw * 0.5f);
    juce::ColourGradient grad (accent.brighter (0.35f), tx, cy - th * 0.5f,
                               accent.darker (0.25f), tx, cy + th * 0.5f, false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (tx, cy - th * 0.5f, tw, th, 4.0f);
    g.setColour (juce::Colour (0xff0a0d12));
    g.fillRect (tx + tw * 0.5f - 1.0f, cy - th * 0.32f, 2.0f, th * 0.64f);
}

void PocketLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                          bool highlighted, bool isDown)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = button.getToggleState();

    juce::Colour top = on ? juce::Colour (0xffffc46b) : juce::Colour (0xfff5b04a);
    juce::Colour bottom = on ? juce::Colour (0xffe07f16) : juce::Colour (0xffc97a1e);
    if (highlighted) { top = top.brighter (0.2f); bottom = bottom.brighter (0.2f); }
    if (isDown) { top = top.darker (0.15f); bottom = bottom.darker (0.15f); }

    juce::ColourGradient grad (top, bounds.getX(), bounds.getY(),
                               bottom, bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (bounds, 9.0f);
    g.setColour (juce::Colour (0xff7a4a08));
    g.drawRoundedRectangle (bounds, 9.0f, 1.5f);

    g.setColour (juce::Colour (0xff2a1503));
    g.setFont (juce::Font (juce::FontOptions (bounds.getHeight() * 0.42f).withStyle ("Bold")));
    g.drawText (on ? "LISTENING" : "LISTEN", button.getLocalBounds(),
                juce::Justification::centred, false);
}

//==============================================================================
// Meter helpers: log-frequency interpolation over the 40 spec bands.
float PocketMeter::specAt (bool vocal, float freqHz) const noexcept
{
    const float t = juce::jlimit (0.0f, 1.0f,
        std::log (freqHz / 60.0f) / std::log (16000.0f / 60.0f));
    const float pos = t * (float) (PocketProcessor::numSpecBands - 1);
    const int i0 = (int) std::floor (pos);
    const int i1 = juce::jmin (i0 + 1, PocketProcessor::numSpecBands - 1);
    const float frac = pos - (float) i0;
    const float a = vocal ? proc.getVocalBandDb (i0) : proc.getBeatBandDb (i0);
    const float b = vocal ? proc.getVocalBandDb (i1) : proc.getBeatBandDb (i1);
    return a + (b - a) * frac;
}

float PocketMeter::duckAt (float freqHz) const noexcept
{
    // Log interpolation between the four carve band centres, clamped
    // at the ends; the broadband duck rides on top.
    static constexpr float centres[4] = { 200.0f, 550.0f, 2500.0f, 7000.0f };
    float bandDuck;
    if (freqHz <= centres[0])
        bandDuck = proc.getBandDuckDb (0);
    else if (freqHz >= centres[3])
        bandDuck = proc.getBandDuckDb (3);
    else
    {
        int i = 0;
        while (i < 2 && freqHz > centres[i + 1]) ++i;
        const float frac = std::log (freqHz / centres[i]) / std::log (centres[i + 1] / centres[i]);
        bandDuck = proc.getBandDuckDb (i) + (proc.getBandDuckDb (i + 1) - proc.getBandDuckDb (i)) * frac;
    }
    return bandDuck + proc.getBroadDuckDb();
}

void PocketMeter::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    const auto plot = bounds.withHeight (186 * bounds.getHeight() / 200).toFloat();
    const float s = (float) getWidth() / 1012.0f;

    auto xForFreq = [&] (float f)
    {
        return plot.getX() + std::log (f / 60.0f) / std::log (16000.0f / 60.0f) * plot.getWidth();
    };
    auto yForDb = [&] (float db)   // spectrum/carve axis: +6 top, -18 bottom
    {
        return plot.getY() + (6.0f - db) / 24.0f * plot.getHeight();
    };
    const float y0 = yForDb (0.0f);
    // Spectrum level -> bar/curve height above the 0 line. The
    // window is -58..-6 dB: real programme band levels live around
    // -15..-45 dB, and the old -62..-18 window pegged every bar at
    // the plot's top edge (a uniform picket fence) and pushed the
    // vocal curve clean off the plot.
    auto yForSpec = [&] (float levelDb)
    {
        const float frac = juce::jlimit (0.0f, 1.0f, (levelDb + 58.0f) / 52.0f);
        // The 0 dB line sits 25% down the plot (+6..-18 axis), so
        // spectrum height must fit in that top quarter: 0.23 of
        // the plot height, not 0.52 (which overflowed the top).
        return y0 - frac * plot.getHeight() * 0.23f;
    };

    const int cols = 96;
    const float colW = plot.getWidth() / (float) cols;

    // Amber carve fill (under the 0 line) + stroke.
    {
        juce::Path fill, line;
        for (int c = 0; c <= cols; ++c)
        {
            const float f = 60.0f * std::pow (16000.0f / 60.0f, (float) c / (float) cols);
            const float x = xForFreq (f);
            const float y = yForDb (-duckAt (f));
            if (c == 0) { fill.startNewSubPath (x, y0); line.startNewSubPath (x, y); }
            else { fill.lineTo (x, y); line.lineTo (x, y); }
            if (c == cols) fill.lineTo (x, y0);
        }
        fill.closeSubPath();
        g.setColour (Design::amber.withAlpha (0.22f));
        g.fillPath (fill);
        g.setColour (Design::amber);
        g.strokePath (line, juce::PathStrokeType (2.0f * s));
    }

    // Grey beat bars.
    g.setColour (juce::Colour (0xff8b98a5).withAlpha (0.55f));
    for (int c = 0; c < cols; ++c)
    {
        const float f = 60.0f * std::pow (16000.0f / 60.0f, ((float) c + 0.5f) / (float) cols);
        const float y = yForSpec (specAt (false, f));
        const float x = plot.getX() + colW * (float) c + colW * 0.18f;
        g.fillRect (x, y, colW * 0.64f, juce::jmax (0.0f, y0 - y));
    }

    // Cyan vocal curve: same mapping as the beat bars, lifted a
    // few px so it threads just over them where the vocal lives.
    {
        juce::Path curve;
        for (int c = 0; c <= cols; ++c)
        {
            const float f = 60.0f * std::pow (16000.0f / 60.0f, (float) c / (float) cols);
            const float x = xForFreq (f);
            const float y = yForSpec (specAt (true, f)) - plot.getHeight() * 0.02f;
            if (c == 0) curve.startNewSubPath (x, y);
            else curve.lineTo (x, y);
        }
        g.setColour (Design::cyan);
        g.strokePath (curve, juce::PathStrokeType (2.4f * s,
                      juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Carve callout at the deepest point.
    {
        float bestF = 2500.0f, bestDuck = 0.0f;
        for (int c = 0; c <= 64; ++c)
        {
            const float f = 60.0f * std::pow (16000.0f / 60.0f, (float) c / 64.0f);
            const float d = duckAt (f);
            if (d > bestDuck) { bestDuck = d; bestF = f; }
        }
        if (bestDuck > 0.4f)
        {
            const float x = xForFreq (bestF);
            const float y = yForDb (-bestDuck);
            // Keep the whole label box inside the plot - with
            // FOCUS dragged low the deepest point sits at the left
            // edge and the centred box would spill out (round 2).
            const float boxW = 120.0f * s;
            const float bx = juce::jlimit (plot.getX(), plot.getRight() - boxW, x - boxW * 0.5f);
            juce::String freqText = bestF >= 1000.0f
                ? juce::String (bestF / 1000.0f, 1) + "kHz"
                : juce::String ((int) bestF) + "Hz";
            g.setColour (Design::amber);
            g.setFont (juce::Font (juce::FontOptions (11.0f * s).withStyle ("Bold")));
            g.drawText ("CARVE ZONE", juce::Rectangle<float> (bx, y + 6.0f * s, boxW, 13.0f * s),
                        juce::Justification::centred, false);
            g.setFont (juce::Font (juce::FontOptions (11.0f * s)));
            g.drawText (freqText + "  -" + juce::String (bestDuck, 1) + "dB",
                        juce::Rectangle<float> (bx, y + 19.0f * s, boxW, 13.0f * s),
                        juce::Justification::centred, false);
        }
    }

    // dB labels (left, inside the plot, on a dark chip so the
    // traces never strike through the text).
    g.setFont (juce::Font (juce::FontOptions (10.0f * s)));
    for (float db : { 0.0f, -6.0f, -12.0f })
    {
        auto chip = juce::Rectangle<float> (plot.getX() + 2.0f * s, yForDb (db) - 7.0f * s, 34.0f * s, 14.0f * s);
        g.setColour (juce::Colour (0xff0a0e14));
        g.fillRoundedRectangle (chip, 3.0f * s);
        g.setColour (Design::textDim);
        g.drawText (juce::String ((int) db) + "dB",
                    chip.withX (chip.getX() + 4.0f * s),
                    juce::Justification::left, false);
    }

    // Frequency axis labels.
    const float axisY = (float) bounds.getHeight() - 14.0f * s;
    g.setFont (juce::Font (juce::FontOptions (10.5f * s)));
    const struct { float f; const char* label; } labels[] = {
        { 100.0f, "100Hz" }, { 500.0f, "500Hz" }, { 1000.0f, "1kHz" },
        { 5000.0f, "5kHz" }, { 10000.0f, "10kHz" }
    };
    for (auto& l : labels)
        g.drawText (l.label,
                    juce::Rectangle<float> (xForFreq (l.f) - 25.0f * s, axisY, 50.0f * s, 12.0f * s),
                    juce::Justification::centred, false);
}

//==============================================================================
int PocketSidechainBox::currentIndex() const noexcept
{
    if (auto* p = proc.getValueTreeState().getRawParameterValue ("sidechain"))
        return (int) p->load (std::memory_order_relaxed);
    return 0;
}

void PocketSidechainBox::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float s = (float) getWidth() / 300.0f;
    g.setColour (Design::textDim);
    g.setFont (juce::Font (juce::FontOptions (15.0f * s)));
    g.drawText ("Sidechain:", juce::Rectangle<float> (14.0f * s, 0.0f, 92.0f * s, bounds.getHeight()),
                juce::Justification::centredLeft, false);
    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (juce::FontOptions (16.0f * s).withStyle ("Bold")));
    g.drawText (currentIndex() == 1 ? "OFF" : "BEAT BUS",
                juce::Rectangle<float> (112.0f * s, 0.0f, 150.0f * s, bounds.getHeight()),
                juce::Justification::centredLeft, false);
    // Chevron drawn as a path (no reliance on exotic glyphs).
    g.setColour (Design::cyan);
    const float cx = bounds.getWidth() - 22.0f * s;
    const float cy = bounds.getCentreY();
    juce::Path chev;
    chev.startNewSubPath (cx - 6.0f * s, cy - 3.5f * s);
    chev.lineTo (cx + 6.0f * s, cy - 3.5f * s);
    chev.lineTo (cx, cy + 4.5f * s);
    chev.closeSubPath();
    g.fillPath (chev);
}

void PocketSidechainBox::mouseDown (const juce::MouseEvent&)
{
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (
            proc.getValueTreeState().getParameter ("sidechain")))
    {
        const int next = currentIndex() == 1 ? 0 : 1;
        p->setValueNotifyingHost (p->convertTo0to1 ((float) next));
        repaint();
    }
}

//==============================================================================
PocketContent::PocketContent (PocketProcessor& p)
    : proc (p), meter (p), sidechainBox (p)
{
    faceImage = juce::ImageCache::getFromMemory (PocketFace::facePng, PocketFace::facePngSize);

    setLookAndFeel (&lookAndFeel);

    auto setupKnob = [this] (juce::Slider& s, const char* name, juce::Colour accent)
    {
        s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setName (name);
        s.getProperties().set ("accent", (int) accent.getARGB());
        addAndMakeVisible (s);
    };
    setupKnob (pocketSlider, "pocket", Design::cyan);
    setupKnob (carveSlider, "carve", Design::amber);
    setupKnob (glueSlider, "glue", Design::teal);

    auto setupSlider = [this] (juce::Slider& s, const char* name, juce::Colour accent)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setName (name);
        s.getProperties().set ("accent", (int) accent.getARGB());
        addAndMakeVisible (s);
    };
    setupSlider (airSlider, "air", Design::cyan);
    setupSlider (demudSlider, "demud", Design::amber);
    setupSlider (spaceSlider, "space", Design::cyan);
    setupSlider (focusSlider, "focus", Design::cyan);

    listenButton.setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (listenButton);
    addAndMakeVisible (meter);
    addAndMakeVisible (sidechainBox);

    auto& vts = proc.getValueTreeState();
    pocketAttachment = std::make_unique<SliderAttachment> (vts, "pocket", pocketSlider);
    carveAttachment = std::make_unique<SliderAttachment> (vts, "carve", carveSlider);
    glueAttachment = std::make_unique<SliderAttachment> (vts, "glue", glueSlider);
    airAttachment = std::make_unique<SliderAttachment> (vts, "air", airSlider);
    demudAttachment = std::make_unique<SliderAttachment> (vts, "demud", demudSlider);
    spaceAttachment = std::make_unique<SliderAttachment> (vts, "space", spaceSlider);
    focusAttachment = std::make_unique<SliderAttachment> (vts, "focus", focusSlider);
    listenAttachment = std::make_unique<ButtonAttachment> (vts, "listen", listenButton);

    startTimerHz (30);
}

PocketContent::~PocketContent()
{
    stopTimer();
    setLookAndFeel (nullptr);
    listenButton.setLookAndFeel (nullptr);
}

juce::Rectangle<int> PocketContent::scaled (juce::Rectangle<int> r) const noexcept
{
    const float s = scale();
    return { (int) std::lround (r.getX() * s), (int) std::lround (r.getY() * s),
             (int) std::lround (r.getWidth() * s), (int) std::lround (r.getHeight() * s) };
}

void PocketContent::resized()
{
    meter.setBounds (scaled (Design::meter));
    sidechainBox.setBounds (scaled (Design::sidechain));
    listenButton.setBounds (scaled (Design::listen));
    pocketSlider.setBounds (scaled (Design::knobPocket));
    carveSlider.setBounds (scaled (Design::knobCarve));
    glueSlider.setBounds (scaled (Design::knobGlue));
    airSlider.setBounds (scaled (Design::sliderBox[0]));
    demudSlider.setBounds (scaled (Design::sliderBox[1]));
    spaceSlider.setBounds (scaled (Design::sliderBox[2]));
    focusSlider.setBounds (scaled (Design::sliderBox[3]));
}

void PocketContent::paint (juce::Graphics& g)
{
    const float s = scale();

    // Cached static face (furniture only), drawn once per paint.
    if (faceImage.isValid())
        g.drawImage (faceImage, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);

    // Logo: three hexagon outlines.
    {
        const auto logo = scaled (Design::logo).toFloat();
        g.setColour (Design::cyan);
        const float r = logo.getHeight() * 0.26f;
        const auto centres = { logo.getCentre() + juce::Point<float> (-r * 0.9f, -r * 0.55f),
                               logo.getCentre() + juce::Point<float> (r * 0.9f, -r * 0.55f),
                               logo.getCentre() + juce::Point<float> (0.0f, r * 0.75f) };
        for (auto c : centres)
        {
            juce::Path hex;
            for (int i = 0; i < 6; ++i)
            {
                const float a = (float) i * juce::MathConstants<float>::pi / 3.0f
                                + juce::MathConstants<float>::pi / 6.0f;
                const auto pt = c.getPointOnCircumference (r, a);
                if (i == 0) hex.startNewSubPath (pt);
                else hex.lineTo (pt);
            }
            hex.closeSubPath();
            g.strokePath (hex, juce::PathStrokeType (2.0f * s));
        }
    }

    // Title.
    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (juce::FontOptions (33.0f * s).withStyle ("Bold")));
    g.drawText ("GUTTA POCKET", scaled (Design::title), juce::Justification::centredLeft, false);

    // Meter title.
    g.setColour (Design::cyan);
    g.setFont (juce::Font (juce::FontOptions (13.0f * s).withStyle ("Bold")));
    g.drawText ("LIVE SPECTRUM & POCKET METER", scaled (Design::meterTitle),
                juce::Justification::centredLeft, false);

    // Knob readouts + sublabels.
    const struct { const char* name; const char* sub; juce::Colour accent; juce::Slider* slider; }
    knobs[3] = { { "POCKET", "Auto-Level & Ride", Design::cyan, &pocketSlider },
                 { "CARVE", "Beat Frequency Duck", Design::amber, &carveSlider },
                 { "GLUE", "Analog Sat & Comp", Design::teal, &glueSlider } };
    for (int i = 0; i < 3; ++i)
    {
        const auto box = scaled (Design::knobText[i]);
        const int value = (int) std::lround (knobs[i].slider->getValue());
        g.setColour (knobs[i].accent);
        g.setFont (juce::Font (juce::FontOptions (16.0f * s).withStyle ("Bold")));
        g.drawText (juce::String (knobs[i].name) + " " + juce::String (value) + "%",
                    box.withHeight ((int) (18.0f * s)), juce::Justification::centred, false);
        g.setColour (Design::textDim);
        g.setFont (juce::Font (juce::FontOptions (11.5f * s)));
        g.drawText (knobs[i].sub, box.withY (box.getY() + (int) (18.0f * s)).withHeight ((int) (14.0f * s)),
                    juce::Justification::centred, false);
    }

    // Slider labels.
    g.setFont (juce::Font (juce::FontOptions (12.0f * s).withStyle ("Bold")));
    const char* sliderNames[3] = { "AIR / PRESENCE", "DE-MUD / BODY", "SPACE / MIX" };
    for (int i = 0; i < 3; ++i)
    {
        g.setColour (Design::labelTan);
        g.drawText (sliderNames[i], scaled (Design::sliderLabel[i]),
                    juce::Justification::centred, false);
    }

    // FOCUS column (fix round 2, per the approved picture): the
    // live centre-frequency readout over the slider, "FOCUS" under
    // it. The Hz comes from the processor's own mapping, so the
    // readout and the DSP can never disagree.
    {
        const float hz = PocketProcessor::focusCentreHz ((float) focusSlider.getValue());
        juce::String hzText;
        if (hz < 1000.0f)
            hzText = juce::String ((int) (std::lround (hz / 10.0f) * 10)) + " Hz";
        else
            hzText = juce::String (hz / 1000.0f, 1) + " kHz";
        g.setColour (Design::cyan);
        g.setFont (juce::Font (juce::FontOptions (12.0f * s).withStyle ("Bold")));
        g.drawText (hzText, scaled (Design::sliderLabel[3]),
                    juce::Justification::centred, false);
        g.setColour (Design::textDim);
        g.setFont (juce::Font (juce::FontOptions (10.5f * s).withStyle ("Bold")));
        g.drawText ("FOCUS", scaled (Design::focusCaption),
                    juce::Justification::centred, false);
    }

    // Footer: version left, learn state right.
    const auto footer = scaled (Design::footer);
    g.setColour (Design::textDim);
    g.setFont (juce::Font (juce::FontOptions (10.5f * s)));
    g.drawText ("Version 1.0.0  |  Latency 0 samples  |  Ceiling -1 dB",
                footer, juce::Justification::centredLeft, false);

    const int status = proc.getLearnStatus();
    juce::String stateText;
    juce::Colour stateColour = Design::textDim;
    if (status == 1)
    {
        stateText = "LISTENING\xe2\x80\xa6 " + juce::String (proc.getLearnElapsedSeconds(), 1) + "s";
        stateColour = Design::amber;
    }
    else if (status == 2)
    {
        stateText = "READY \xe2\x80\x94 LEARNED! FINISHED";
        stateColour = juce::Colour (0xff57d97a);
    }
    else if (status == 3)
    {
        stateText = "NOTHING HEARD \xe2\x80\x94 TRY AGAIN";
        stateColour = juce::Colour (0xffe05a4e);
    }
    else
    {
        stateText = "READY";
        stateColour = juce::Colour (0xff57d97a);
    }
    g.setColour (stateColour);
    g.setFont (juce::Font (juce::FontOptions (10.5f * s).withStyle ("Bold")));
    g.drawText (stateText, footer, juce::Justification::centredRight, false);
}

void PocketContent::timerCallback()
{
    // The meter is the moving part: repaint it every tick.
    meter.repaint();

    // Sidechain selector follows its parameter.
    if (sidechainBox.pollIndex() >= 0)
        sidechainBox.repaint();

    // Learn state changes repaint the footer + the LISTEN button.
    const int status = proc.getLearnStatus();
    if (status != lastLearnStatus)
    {
        lastLearnStatus = status;
        repaint (scaled (Design::footer));
        listenButton.repaint();
    }
    else if (status == 1)
    {
        repaint (scaled (Design::footer));   // elapsed seconds tick
    }
    if (proc.consumeLearnAutoFinalized())
        listenButton.repaint();

    // Knob readouts repaint only when a value actually changed.
    juce::Slider* sliders[3] = { &pocketSlider, &carveSlider, &glueSlider };
    for (int i = 0; i < 3; ++i)
    {
        const float v = (float) sliders[i]->getValue();
        if (std::abs (v - lastKnobShown[i]) > 0.05f)
        {
            lastKnobShown[i] = v;
            repaint (scaled (Design::knobText[i]));
        }
    }

    // FOCUS Hz readout follows its slider the same way.
    {
        const float v = (float) focusSlider.getValue();
        if (std::abs (v - lastFocusShown) > 0.05f)
        {
            lastFocusShown = v;
            repaint (scaled (Design::sliderLabel[3]));
        }
    }
}

//==============================================================================
PocketEditor::PocketEditor (PocketProcessor& p)
    : AudioProcessorEditor (p), content (p)
{
    addAndMakeVisible (content);
    setSize (1100, 550);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (2.0);
        c->setSizeLimits (550, 275, 2200, 1100);
    }
    setResizable (true, true);
}

void PocketEditor::resized()
{
    content.setBounds (getLocalBounds());
}
