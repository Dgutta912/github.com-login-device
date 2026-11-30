#include "PluginEditor.h"
#include <cmath>

//==============================================================================
// Brand palette: RED and BLACK dominate (DGUTTA912 identity). Gold survives
// only as the tiny accent it already was - knob pointers and knob labels.
namespace brand
{
    const juce::Colour black     (0xff08080a);
    const juce::Colour panelFill (0xff121216);
    const juce::Colour panelEdge (0xff2a2a30);
    const juce::Colour red       (0xffd21f2c);
    const juce::Colour deepRed   (0xff6e0d13);
    const juce::Colour gold      (0xfff2c14e);
    const juce::Colour dimText   (0xff8a8a93);
    const juce::Colour gridLine  (0xff1e1e24);
}

//==============================================================================
// Run #48 (BLUEPRINT §5): shared preset palette - the accent colour
// that drives the face when a preset is picked. The gold frame, gold
// knobs and gold preset box never change; only the accent follows the
// preset: EQ spectrum bars (accent on top, gold at the bottom), the EQ
// curve line, and the LEARN crown's centre jewel while NOT learned
// (black-and-red still wins once learned).
//   0 Sweet Spot gold, 1 Trap King red, 2 Pimp Talk pink-red,
//   3 King Is Back purple, 4 I'm Still Here ice-blue.
static const juce::Colour presetAccents[5] =
{
    juce::Colour (0xfff2c14e), // GUTTA Sweet Spot - gold
    juce::Colour (0xffd21f2c), // GUTTA Trap King - red
    juce::Colour (0xfff06a8a), // GUTTA Pimp Talk - pink-red
    juce::Colour (0xff9b5de5), // The King Is Back - purple
    juce::Colour (0xff7ec8e3), // GUTTA I'm Still Here - ice-blue
};

static juce::Colour presetAccentFor (int presetIndex)
{
    return presetAccents[juce::jlimit (0, 4, presetIndex)];
}

//==============================================================================
// Layout shared by paint() and resized() so the drawn panels always match
// the component placement.
struct EditorLayout
{
    juce::Rectangle<int> eqPanel, meterPanel, knobPanelA, knobPanelB, knobPanelC, controlPanel, readoutPanel;
};

static EditorLayout computeLayout (juce::Rectangle<int> bounds)
{
    EditorLayout l;
    // Run #29 reflow: near-square 800 x 840 face (was 880 x 628) - a
    // vertical stack, Element-like. Header 0-84, then EQ + meter, two
    // knob rows of three, control panel, readout. Nothing overlaps:
    // panels are 12 px apart and every control sits inside its panel.
    const int w = bounds.getWidth();
    l.eqPanel      = { 14, 84, 560, 236 };
    l.meterPanel   = { 586, 84, w - 586 - 14, 236 };
    l.knobPanelA   = { 14, 332, w - 28, 160 };
    l.knobPanelB   = { 14, 504, w - 28, 160 };
    // Run #48: third knob row (TRIM / RIDE / CHARACTER + AUTO MIX - A-B
    // moved to the control panel, BLUEPRINT §10 item 3) - the
    // face grows from 800x840 to 800x1000 to hold it. Nothing above
    // moves: EQ, knob rows A/B, the LEARN crown and every panel keep
    // their exact Run #47 bounds, so the approved look is unchanged
    // and only the new row is added below.
    l.knobPanelC   = { 14, 676, w - 28, 152 };
    // Run #33: control panel is 124 high (was 100) so the LEARN crown
    // button can be 300 x 72 - a hero crown like the mockup, not a
    // 176 x 36 pill - with room for the red progress line under it.
    l.controlPanel = { 14, 840, w - 28, 120 };
    l.readoutPanel = { 14, 968, w - 28, 24 };
    return l;
}

static juce::String signedDb (float db)
{
    return (db >= 0.0f ? "+" : "") + juce::String (db, 1);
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
                                 const juce::String& bandText = "LEARN",
                                 juce::Colour presetAccent = juce::Colour (0xfff2c14e))
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
        const bool learning = button.getToggleState() && ! learnFinished;

        // Run #48 (BLUEPRINT §2/§10 item 3): the crown IS the button -
        // NO pill background fill behind it any more. The old code
        // filled a black / deep-red / panel rounded rect here, which
        // read as a pill with a crown on it. Now the control-panel
        // fill shows straight through and only the crown itself is
        // drawn, inside its thin gold (red once learned) frame below.
        // (panelLight / panelEdge / highlighted are kept in the
        // signature so the single call site is unchanged; they no
        // longer paint anything here.)
        juce::ignoreUnused (panelLight, panelEdge, highlighted);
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

        // BLUEPRINT: crown ALWAYS visible on READY — gold before LEARN, black-and-red after.
        // The SAME crown path is drawn in both states (see the body fill
        // below); only the fill / jewels / band are recoloured when
        // learnFinished is true - the crown is never omitted or redrawn
        // as another shape.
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
        // once finished. Run #48 (BLUEPRINT §5): while NOT learned the
        // CENTRE jewel takes the current preset's accent colour, so the
        // crown matches the preset; once learned, black-and-red wins
        // and the centre jewel is ruby again.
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
// Classy pro look: machined black knobs, red value arcs, gold pointer
// (the one small gold accent carried over from the original design).
class KingLookAndFeel : public juce::LookAndFeel_V4
{
public:
    // Crown LEARN button state (Gutta's crown standard): the editor's
    // timer keeps this in step with the processor's learn status - true
    // once a learn pass has been applied, which is when the gold crown
    // turns red and black.
    bool learnFinished = false;
    // Run #48 (BLUEPRINT §5): the current preset's accent colour.
    // The timer keeps it in step with the `preset` parameter; the
    // crown's centre jewel uses it while NOT learned (black-and-red
    // still wins once learned). The gold frame stays gold.
    juce::Colour presetAccent { 0xfff2c14e };

    KingLookAndFeel()
    {
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff141417));
        setColour (juce::PopupMenu::textColourId, juce::Colours::white);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, brand::red);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider& slider) override
    {
        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (5.0f);
        auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        auto centre = bounds.getCentre();
        auto angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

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
            g.setColour (brand::gold);
            g.drawRoundedRectangle (pill, 6.0f, 1.5f);
            g.drawText (valueText, pill, juce::Justification::centred);
        }

        // tick marks around the bezel (lit red up to the value)
        for (int i = 0; i <= 10; ++i)
        {
            float a = rotaryStartAngle + (rotaryEndAngle - rotaryStartAngle) * ((float) i / 10.0f);
            auto dir = juce::Point<float> (std::sin (a), -std::cos (a));
            auto p1 = centre + dir * (radius + 1.0f);
            auto p2 = centre + dir * (radius + 5.0f);
            g.setColour ((float) i / 10.0f <= sliderPos ? brand::red : juce::Colour (0xff3c3c44));
            g.drawLine (p1.x, p1.y, p2.x, p2.y, 1.5f);
        }

        // bezel
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff26262c), centre.x, centre.y - radius,
                                                 juce::Colour (0xff101013), centre.x, centre.y + radius, false));
        g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (juce::Colour (0xff3f3f47));
        g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.0f);

        // value arc: soft red glow under a solid red core
        auto drawArc = [&] (float w, juce::Colour c)
        {
            juce::Path arc;
            arc.addCentredArc (centre.x, centre.y, radius - 3.0f, radius - 3.0f, 0.0f,
                               rotaryStartAngle, angle, true);
            g.setColour (c);
            g.strokePath (arc, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        // track arc (full range, dark)
        {
            juce::Path track;
            track.addCentredArc (centre.x, centre.y, radius - 3.0f, radius - 3.0f, 0.0f,
                                 rotaryStartAngle, rotaryEndAngle, true);
            g.setColour (juce::Colour (0xff2b2b31));
            g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        if (sliderPos > 0.001f)
        {
            drawArc (6.0f, brand::red.withAlpha (0.18f));
            drawArc (3.0f, brand::red);
        }

        // Run #36 (Crown Me look): the knob face is a jewel - a faceted
        // diamond with a ruby base, set in a gold rim.
        auto faceR = radius * 0.70f;
        juce::ColourGradient gem (juce::Colour (0xfff4f8ff), centre.x, centre.y - faceR,
                                  juce::Colour (0xffd21f2c), centre.x, centre.y + faceR, false);
        gem.addColour (0.45, juce::Colour (0xffcfe0ff));
        gem.addColour (0.72, juce::Colour (0xff9db8e8));
        g.setGradientFill (gem);
        g.fillEllipse (centre.x - faceR, centre.y - faceR, faceR * 2.0f, faceR * 2.0f);
        g.setColour (brand::gold);
        g.drawEllipse (centre.x - faceR, centre.y - faceR, faceR * 2.0f, faceR * 2.0f, 2.0f);
        g.setColour (brand::deepRed);
        g.drawEllipse (centre.x - faceR - 1.5f, centre.y - faceR - 1.5f,
                       faceR * 2.0f + 3.0f, faceR * 2.0f + 3.0f, 1.0f);

        // Facets: lines from the centre stone out to the rim, and a small
        // diamond table in the middle, so the gem reads as cut, not flat.
        const float facetR = faceR * 0.92f;
        g.setColour (juce::Colours::white.withAlpha (0.45f));
        for (int i = 0; i < 6; ++i)
        {
            const float a = juce::MathConstants<float>::pi * (float) i / 3.0f;
            g.drawLine (centre.x, centre.y,
                        centre.x + std::cos (a) * facetR, centre.y + std::sin (a) * facetR, 1.0f);
        }
        juce::Path table;
        const float t = faceR * 0.34f;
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
        g.fillEllipse (centre.x - faceR * 0.45f, centre.y - faceR * 0.55f, 3.0f, 3.0f);
        g.fillEllipse (centre.x + faceR * 0.30f, centre.y - faceR * 0.25f, 2.0f, 2.0f);

        // pointer (gold - the carried-over accent)
        juce::Path pointer;
        pointer.addRectangle (-1.75f, -radius * 0.62f, 3.5f, radius * 0.32f);
        g.setColour (brand::gold);
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));

        // centre cap: a ruby set in gold (Run #36)
        g.setColour (juce::Colour (0xffd21f2c));
        g.fillEllipse (centre.x - radius * 0.10f, centre.y - radius * 0.10f, radius * 0.20f, radius * 0.20f);
        g.setColour (brand::gold);
        g.drawEllipse (centre.x - radius * 0.10f, centre.y - radius * 0.10f, radius * 0.20f, radius * 0.20f, 1.0f);
    }

    // Run #48 (BLUEPRINT §2): the preset picker reads in big bold
    // gold letters - 14 pt bold for every combo box on this face
    // (key / scale pick up the same weight; the preset box is the
    // one that has to pop).
    juce::Font getComboBoxFont (juce::ComboBox&) override
    {
        return juce::Font (juce::FontOptions (14.0f, juce::Font::bold));
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override
    {
        auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (1.0f);
        g.setColour (juce::Colour (0xff141417));
        g.fillRoundedRectangle (bounds, 5.0f);
        g.setColour (brand::red.withAlpha (0.55f));
        g.drawRoundedRectangle (bounds, 5.0f, 1.2f);

        float cx = (float) buttonX + (float) buttonW * 0.5f;
        float cy = (float) buttonY + (float) buttonH * 0.5f;
        juce::Path p;
        p.addTriangle (cx - 5.0f, cy - 2.5f, cx + 5.0f, cy - 2.5f, cx, cy + 3.5f);
        g.setColour (brand::gold);
        g.fillPath (p);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b,
                           bool highlighted, bool) override
    {
        // The crown LEARN button (Gutta's crown standard) draws itself here.
        if (b.getComponentID() == "crownLearn")
        {
            crownlearn::drawCrownButton (g, b, learnFinished, highlighted,
                                         juce::Colour (0xff17171a), juce::Colour (0xff3a3a42),
                                         brand::red, brand::deepRed,
                                         juce::Colours::white, brand::dimText, "LEARN",
                                         presetAccent);
            return;
        }

        auto bounds = b.getLocalBounds().toFloat().reduced (2.0f);
        const bool on = b.getToggleState();

        g.setColour (on ? brand::red : juce::Colour (0xff17171a));
        g.fillRoundedRectangle (bounds, 6.0f);
        g.setColour (on ? brand::gold : juce::Colour (0xff3a3a42));
        g.drawRoundedRectangle (bounds, 6.0f, 1.5f);

        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (13.5f, juce::Font::bold));
        g.drawText (on ? "AUTO MIX - ON" : "AUTO MIX - OFF", bounds, juce::Justification::centred);
    }
};

//==============================================================================
void ToneEqDisplay::setTone (float newTone01, double sampleRate, bool autoActive, float autoOffsetPoints)
{
    tone01 = newTone01;
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    autoOn = autoActive;
    autoPoints = autoOffsetPoints;
}

void ToneEqDisplay::setPresetScheme (int presetIndex)
{
    presetAccent = presetAccentFor (presetIndex);
}

void ToneEqDisplay::setSpectrum (const float* db, int count)
{
    for (int i = 0; i < 8; ++i)
        spectrumDb[i] = (db != nullptr && i < count) ? db[i] : -70.0f;
}

void ToneEqDisplay::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (0xff0b0b0d));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colour (0xff26262c));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);

    // The exact gains the processor derives from the (effective) tone value.
    const float lowDb  = (0.5f - tone01) * 8.0f;
    const float presDb = (tone01 - 0.5f) * 10.0f;
    const float airDb  = (tone01 - 0.5f) * 12.0f;

    auto lowC  = juce::dsp::IIR::Coefficients<float>::makeLowShelf   (sr, 220.0f,   0.7f, juce::Decibels::decibelsToGain (lowDb));
    auto presC = juce::dsp::IIR::Coefficients<float>::makePeakFilter (sr, 4200.0f,  0.9f, juce::Decibels::decibelsToGain (presDb));
    auto airC  = juce::dsp::IIR::Coefficients<float>::makeHighShelf  (sr, 11000.0f, 0.7f, juce::Decibels::decibelsToGain (airDb));

    auto magAt = [&] (double f) -> double
    {
        return (double) lowC->getMagnitudeForFrequency (f, sr)
             * (double) presC->getMagnitudeForFrequency (f, sr)
             * (double) airC->getMagnitudeForFrequency (f, sr);
    };

    // Graph geometry: +-12 dB, 20 Hz - 20 kHz log scale.
    const float gx = 40.0f, gy = 10.0f;
    const float gw = bounds.getWidth() - gx - 12.0f;
    const float gh = bounds.getHeight() - gy - 48.0f;
    const float dbRange = 12.0f;

    auto xForFreq = [&] (double f) { return gx + gw * (float) (std::log10 (f / 20.0) / 3.0); };
    auto yForDb   = [&] (float db) { return gy + gh * (dbRange - db) / (2.0f * dbRange); };

    // Horizontal grid + dB labels
    g.setFont (juce::Font (10.0f));
    for (float db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
    {
        float y = yForDb (db);
        g.setColour (db == 0.0f ? juce::Colour (0xff4a4a52) : brand::gridLine);
        g.fillRect (gx, y, gw, db == 0.0f ? 1.2f : 1.0f);
        g.setColour (brand::dimText);
        g.drawText (db > 0.0f ? "+" + juce::String ((int) db) : juce::String ((int) db),
                    0, (int) y - 6, (int) gx - 5, 12, juce::Justification::right);
    }

    // Vertical grid + frequency labels
    const double freqs[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    const char* flabels[] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
    for (int i = 0; i < 10; ++i)
    {
        float x = xForFreq (freqs[i]);
        g.setColour (brand::gridLine);
        g.fillRect (x, gy, 1.0f, gh);
        g.setColour (brand::dimText);
        g.drawText (flabels[i], (int) x - 15, (int) (gy + gh) + 4, 30, 12, juce::Justification::centred);
    }

    // Run #42: LIVE SPECTRUM - 8 bars driven by the processor's real
    // FFT of the input signal (not a looped animation), drawn inside
    // the plot behind the EQ curve. Gold bars with red tops and a
    // peak-hold cap; they jump with the vocal and fall back smoothly,
    // and sit flat at silence. The display repaints at 30 Hz from the
    // content timer, so the bars move while the singer sings.
    // Run #48 (BLUEPRINT §5): the bar gradient follows the preset -
    // accent on top, gold at the bottom (Sweet Spot stays gold/red).
    // The peak-hold cap stays red.
    {
        static const double bandCentreHz[8] = { 65, 135, 265, 525, 1050, 2100, 4200, 12000 };
        const float barWidth = gw / 8.0f * 0.55f;
        const float maxBarH = gh * 0.65f;
        const float plotBottom = gy + gh;

        for (int i = 0; i < 8; ++i)
        {
            const float norm = juce::jlimit (0.0f, 1.0f, (spectrumDb[i] + 60.0f) / 60.0f);
            spectrumDisplay[i] = juce::jmax (norm, spectrumDisplay[i] * 0.80f);
            spectrumPeak[i] = juce::jmax (spectrumDisplay[i], spectrumPeak[i] * 0.93f);

            const float cx = xForFreq (bandCentreHz[i]);
            const float h = spectrumDisplay[i] * maxBarH;
            if (h > 1.0f)
            {
                auto bar = juce::Rectangle<float> (cx - barWidth * 0.5f,
                                                   plotBottom - h, barWidth, h);
                g.setGradientFill (juce::ColourGradient (brand::gold,
                                                         bar.getX(), bar.getBottom(),
                                                         presetAccent, bar.getX(), bar.getY(), false));
                g.fillRoundedRectangle (bar, 2.0f);
            }
            const float peakH = spectrumPeak[i] * maxBarH;
            if (peakH > 1.0f)
            {
                g.setColour (brand::red);
                g.fillRect (cx - barWidth * 0.5f, plotBottom - peakH - 2.0f,
                            barWidth, 2.0f);
            }
        }
    }

    // The curve
    juce::Path curve;
    const int steps = juce::jmax (16, (int) gw / 2);
    for (int i = 0; i <= steps; ++i)
    {
        double f = 20.0 * std::pow (1000.0, (double) i / (double) steps);
        float db = juce::Decibels::gainToDecibels ((float) magAt (f));
        db = juce::jlimit (-dbRange - 1.0f, dbRange + 1.0f, db);
        float px = gx + gw * ((float) i / (float) steps);
        float py = yForDb (db);
        if (i == 0) curve.startNewSubPath (px, py); else curve.lineTo (px, py);
    }

    // Fill under the curve down to the 0 dB line (translucent accent)
    juce::Path fill = curve;
    fill.lineTo (gx + gw, yForDb (0.0f));
    fill.lineTo (gx, yForDb (0.0f));
    fill.closeSubPath();
    g.setColour (presetAccent.withAlpha (0.15f));
    g.fillPath (fill);

    // Glow pass + core stroke - the curve line is the preset accent
    // (Run #48, BLUEPRINT §5); Sweet Spot stays red-gold.
    g.setColour (presetAccent.withAlpha (0.16f));
    g.strokePath (curve, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (presetAccent);
    g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Band markers at the three filter frequencies
    for (double f : { 220.0, 4200.0, 11000.0 })
    {
        float db = juce::jlimit (-dbRange, dbRange, juce::Decibels::gainToDecibels ((float) magAt (f)));
        auto cx = xForFreq (f), cy = yForDb (db);
        g.setColour (presetAccent);
        g.fillEllipse (cx - 4.5f, cy - 4.5f, 9.0f, 9.0f);
        g.setColour (juce::Colours::white);
        g.fillEllipse (cx - 1.8f, cy - 1.8f, 3.6f, 3.6f);
    }

    // Per-band gain readout strip
    juce::String line = "LOW " + signedDb (lowDb) + " dB      PRESENCE " + signedDb (presDb)
                      + " dB      AIR " + signedDb (airDb) + " dB";
    if (autoOn)
        line += "      AUTO " + signedDb (autoPoints);
    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (12.0f, juce::Font::bold));
    g.drawText (line, 0, (int) bounds.getHeight() - 24, (int) bounds.getWidth(), 18,
                juce::Justification::centred);
}

//==============================================================================
void PeakMeter::update (float peakDb)
{
    if (peakDb > displayDb)
        displayDb = peakDb;
    else
        displayDb = juce::jmax (peakDb, displayDb - 1.4f);

    if (peakDb >= holdDb)
    {
        holdDb = peakDb;
        holdTicks = 40;
    }
    else if (holdTicks > 0)
        --holdTicks;
    else
        holdDb = juce::jmax (displayDb, holdDb - 0.7f);
}

void PeakMeter::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const float w = bounds.getWidth();
    const float h = bounds.getHeight();

    g.setColour (brand::red);
    g.setFont (juce::Font (11.5f, juce::Font::bold));
    g.drawText ("OUTPUT PEAK", 0, 0, (int) w, 16, juce::Justification::centred);

    // Scale: +3 dB at the top, -48 dB at the bottom.
    const float topDb = 3.0f, botDb = -48.0f;
    const float barX = 36.0f, barW = 40.0f;
    const float barTop = 24.0f, barBot = h - 42.0f;
    auto yForDb = [&] (float db) { return barTop + (topDb - db) / (topDb - botDb) * (barBot - barTop); };

    // Danger tint above the -1 ceiling line
    g.setColour (brand::red.withAlpha (0.10f));
    g.fillRect (barX, barTop, barW, yForDb (-1.0f) - barTop);

    // Bar well
    g.setColour (juce::Colour (0xff0b0b0d));
    g.fillRect (barX, barTop, barW, barBot - barTop);
    g.setColour (juce::Colour (0xff2a2a30));
    g.drawRect (barX, barTop, barW, barBot - barTop, 1.0f);

    // Target zone: -3..-1 dB (brighter red band, white edges)
    const float zoneTop = yForDb (-1.0f), zoneBot = yForDb (-3.0f);
    g.setColour (brand::red.withAlpha (0.30f));
    g.fillRect (barX + 1.0f, zoneTop, barW - 2.0f, zoneBot - zoneTop);
    g.setColour (juce::Colours::white.withAlpha (0.65f));
    g.fillRect (barX, zoneTop, barW, 1.0f);
    g.fillRect (barX, zoneBot, barW, 1.0f);
    g.setFont (juce::Font (8.5f, juce::Font::bold));
    g.setColour (juce::Colours::white);
    g.drawText ("TGT", (int) barX + (int) barW + 5, (int) zoneTop - 2, 26, 10, juce::Justification::left);

    // Level fill (red family: deep red at the bottom, hot red at the top)
    if (displayDb > botDb)
    {
        float y = yForDb (juce::jmin (displayDb, topDb));
        juce::ColourGradient grad (juce::Colour (0xffff4d55), barX, barTop,
                                   brand::deepRed, barX, barBot, false);
        g.setGradientFill (grad);
        g.fillRect (barX + 1.0f, y, barW - 2.0f, barBot - y);
    }

    // Peak-hold tick (white)
    if (holdDb > botDb)
    {
        float y = yForDb (juce::jmin (holdDb, topDb));
        g.setColour (juce::Colours::white);
        g.fillRect (barX - 3.0f, y - 1.0f, barW + 6.0f, 2.0f);
    }

    // Scale labels
    g.setFont (juce::Font (9.5f));
    g.setColour (brand::dimText);
    for (float db : { 3.0f, 0.0f, -6.0f, -12.0f, -24.0f, -36.0f, -48.0f })
    {
        float y = yForDb (db);
        g.drawText (db > 0.0f ? "+" + juce::String ((int) db) : juce::String ((int) db),
                    (int) barX + (int) barW + 5, (int) y - 6, 34, 12, juce::Justification::left);
        g.setColour (juce::Colour (0xff3a3a42));
        g.fillRect (barX + barW + 1.0f, y, 3.0f, 1.0f);
        g.setColour (brand::dimText);
    }
    // -1 / -3 labels on the left of the zone
    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (9.0f, juce::Font::bold));
    g.drawText ("-1", 0, (int) zoneTop - 6, (int) barX - 4, 12, juce::Justification::right);
    g.drawText ("-3", 0, (int) zoneBot - 6, (int) barX - 4, 12, juce::Justification::right);

    // Numeric readout + caption
    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (15.0f, juce::Font::bold));
    g.drawText (displayDb <= botDb + 0.1f ? "-inf dB" : juce::String (displayDb, 1) + " dB",
                0, (int) h - 38, (int) w, 20, juce::Justification::centred);
    g.setColour (brand::dimText);
    g.setFont (juce::Font (8.5f));
    g.drawText ("TARGET -3..-1  -  CEILING -1 dB", 0, (int) h - 18, (int) w, 14,
                juce::Justification::centred);
}

//==============================================================================
// Run #45: defined out of line (in the header it is only declared) so
// the per-instance KingLookAndFeel unique_ptr can be destroyed here,
// where the class is complete.
VocalKingContent::~VocalKingContent() = default;

VocalKingContent::VocalKingContent (VocalReadyProcessor& p)
    : proc (p)
{
    lookAndFeel = std::make_unique<KingLookAndFeel>();
    setLookAndFeel (lookAndFeel.get());
    setSize (designWidth, designHeight);

    setupKnob (cleanupKnob, "cleanup", "CLEANUP", "down dirty / up clean");
    setupKnob (tuneKnob, "tune", "TUNE", "down off / up tuned");
    setupKnob (retuneKnob, "retune", "RETUNE", "down slow / up fast");
    setupKnob (toneKnob, "tone", "TONE", "down dark / up bright");
    setupKnob (dynKnob, "dynamics", "DYNAMICS", "down flat / up punchy");
    setupKnob (spaceKnob, "space", "SPACE", "down dry / up big");
    setupKnob (outputKnob, "output", "OUTPUT", "down quiet / up loud");
    setupKnob (trimKnob, "trim", "TRIM", "down quiet / up loud");
    setupKnob (rideKnob, "ride", "RIDE", "down off / up steady");
    setupKnob (characterKnob, "character", "CHARACTER", "down intimate / up big stage");

    keyLabel.setText ("KEY", juce::dontSendNotification);
    scaleLabel.setText ("SCALE", juce::dontSendNotification);
    for (auto* l : { &keyLabel, &scaleLabel })
    {
        l->setColour (juce::Label::textColourId, brand::red);
        l->setJustificationType (juce::Justification::centred);
        l->setFont (juce::Font (13.0f, juce::Font::bold));
        addAndMakeVisible (*l);
    }

    auto& params = proc.getParams();
    keyBox.addItemList (params.getParameter ("key")->getAllValueStrings(), 1);
    scaleBox.addItemList (params.getParameter ("scale")->getAllValueStrings(), 1);
    for (auto* box : { &keyBox, &scaleBox })
    {
        box->setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff141417));
        box->setColour (juce::ComboBox::textColourId, juce::Colours::white);
        box->setColour (juce::ComboBox::outlineColourId, brand::red);
        box->setColour (juce::ComboBox::arrowColourId, brand::gold);
        addAndMakeVisible (*box);
    }
    keyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (params, "key", keyBox);
    scaleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (params, "scale", scaleBox);

    // Run #47: GUTTA preset picker, gold-on-black to match the Crown Me
    // look. Run #48 moved it to the BOTTOM (control panel, first row
    // between SCALE and AUTO MIX - see resized()); it no longer lives
    // in the top-left strip. Items come from the "preset" parameter
    // itself, so the list can never drift from the processor's choices.
    // onChange calls proc.applyPreset - but only for a genuine new pick
    // (see lastAppliedPreset in the header): the attachment restoring
    // the saved preset on window reopen must not reset tweaked knobs.
    // A genuine pick also repaints the preset-driven face
    // (applyPresetVisuals); host-driven preset changes are picked up
    // by the timer instead (same guard, same call).
    presetLabel.setText ("PRESET", juce::dontSendNotification);
    presetLabel.setColour (juce::Label::textColourId, brand::gold);
    presetLabel.setJustificationType (juce::Justification::centredLeft);
    presetLabel.setFont (juce::Font (13.0f, juce::Font::bold));
    addAndMakeVisible (presetLabel);

    if (auto* presetParam = params.getParameter ("preset"))
        presetBox.addItemList (presetParam->getAllValueStrings(), 1);
    presetBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0a0a0c));
    presetBox.setColour (juce::ComboBox::textColourId, brand::gold);
    presetBox.setColour (juce::ComboBox::outlineColourId, brand::gold);
    presetBox.setColour (juce::ComboBox::arrowColourId, brand::red);
    presetBox.setColour (juce::ComboBox::buttonColourId, juce::Colour (0xff141417));
    addAndMakeVisible (presetBox);

    presetAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (params, "preset", presetBox);
    lastAppliedPreset = juce::jlimit (0, 4, presetBox.getSelectedItemIndex());
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (idx >= 0 && idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            proc.applyPreset (idx);
            applyPresetVisuals (idx);
        }
    };
    // The saved preset is already showing in the box (attachment
    // restored it); paint the face in its colours from the first open.
    applyPresetVisuals (lastAppliedPreset);

    autoButton.setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    addAndMakeVisible (autoButton);
    autoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (params, "auto", autoButton);

    // Learn: the crown toggle (crown standard), on the control panel's
    // second row under AUTO MIX, with its own status line.
    learnButton.setComponentID ("crownLearn");
    addAndMakeVisible (learnButton);
    learnAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (params, "learn", learnButton);

    // Run #48: A-B compare buttons (see the header note). A = your
    // current settings, B = the learned / preset pro sound. The
    // processor snapshots on the switch to B and restores on the switch
    // back to A. The buttons are plain (not clicking-toggles): the timer
    // sets their toggle state from the `ab` parameter, so they stay true
    // even when the host / automation changes it.
    abLabel.setText ("A/B", juce::dontSendNotification);
    abLabel.setColour (juce::Label::textColourId, brand::gold);
    abLabel.setJustificationType (juce::Justification::centred);
    abLabel.setFont (juce::Font (13.0f, juce::Font::bold));
    addAndMakeVisible (abLabel);
    for (auto* b : { &abButtonA, &abButtonB })
    {
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff17171a));
        b->setColour (juce::TextButton::buttonOnColourId, brand::red);
        b->setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        b->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (*b);
    }
    abButtonA.onClick = [this] { proc.setAB (0); };
    abButtonB.onClick = [this] { proc.setAB (1); };

    learnLabel.setText ("LEARN: PRESS IT, SING A FEW SECONDS, THEN STOP - IT DIALS IN YOUR STARTING POINT.",
                        juce::dontSendNotification);
    learnLabel.setFont (juce::Font (11.0f, juce::Font::bold));
    learnLabel.setColour (juce::Label::textColourId, brand::dimText);
    addAndMakeVisible (learnLabel);

    readout.setColour (juce::Label::textColourId, juce::Colour (0xff9be29b));
    readout.setJustificationType (juce::Justification::centred);
    readout.setFont (juce::Font (15.0f, juce::Font::bold));
    readout.setText ("sing something - I'm listening...", juce::dontSendNotification);
    addAndMakeVisible (readout);

    addAndMakeVisible (eqDisplay);
    addAndMakeVisible (peakMeter);

    eqDisplay.setTone (0.5f, 48000.0, false, 0.0f);

    startTimerHz (30);
}

void VocalKingContent::applyPresetVisuals (int presetIndex)
{
    const int idx = juce::jlimit (0, 4, presetIndex);
    eqDisplay.setPresetScheme (idx);
    lookAndFeel->presetAccent = presetAccentFor (idx);
    eqDisplay.repaint();
    learnButton.repaint();
}

void VocalKingContent::setupKnob (Knob& knob, const juce::String& paramId, const juce::String& text,
                                  const juce::String& subText)
{
    knob.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    knob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 16);
    knob.slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    knob.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff101014));
    knob.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (knob.slider);

    knob.label.setText (text, juce::dontSendNotification);
    knob.label.setColour (juce::Label::textColourId, brand::gold);
    knob.label.setJustificationType (juce::Justification::centred);
    knob.label.setFont (juce::Font (13.0f, juce::Font::bold));
    addAndMakeVisible (knob.label);

    // Run #48 (BLUEPRINT §2): the little gold down/up label under the
    // knob - two words for what the knob does, down vs up.
    knob.subLabel.setText (subText, juce::dontSendNotification);
    knob.subLabel.setColour (juce::Label::textColourId, brand::gold);
    knob.subLabel.setJustificationType (juce::Justification::centred);
    knob.subLabel.setFont (juce::Font (10.0f, juce::Font::bold));
    addAndMakeVisible (knob.subLabel);

    knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.getParams(), paramId, knob.slider);
}

void VocalKingContent::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds();

    // Run #36 (Crown Me look): once LEARN has landed, the whole window
    // turns BLACK AND RED - black body, solid red frame, red header
    // crown and red title - and stays that way on reload (learn status
    // is persisted in the APVTS, same as Run #33).
    const bool learnDone = proc.getLearnStatus() == 2;
    if (learnDone)
        g.fillAll (juce::Colour (0xff050506));
    else
    {
        // Run #33: deep red-black body like the mockup (was flat near-black,
        // which is why the face read as plain in LUNA). Red glow at the
        // top fading to black, plus a thin red frame around the whole face.
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a0508), 0.0f, 0.0f,
                                                 brand::black, 0.0f, (float) bounds.getHeight(), false));
        g.fillAll();
    }

    // Run #46 (blueprint: glamorous studio background, like the Magic Mic
    // design): warm golden light washing down from the top, red velvet
    // curtain drapes down both sides, sparkling bokeh dots, and a
    // RECTANGULAR ornate gold frame around the crown and title.
    // Painted in code with fixed positions, so it looks the same on
    // every open. The red sideways-oval frame is REJECTED (BLUEPRINT
    // §2/§10 item 1) - the frame is a rectangular double gold border,
    // never an ellipse. (JUCE host windows are rectangles in any case.)
    {
        const float bw = (float) (bounds.getWidth());
        const float bh = (float) (bounds.getHeight());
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
        // Rectangular ornate gold frame around the crown and title -
        // a double gold border on the same inset rect the rejected
        // oval used (x14, y8, w bw-28, h210): outer ~3 px gold,
        // inner ~1.5 px darker gold, both rounded rectangles, never
        // an ellipse. The red sideways-oval frame is REJECTED.
        g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.85f));
        g.drawRoundedRectangle (juce::Rectangle<float> (14.0f, 8.0f, bw - 28.0f, 210.0f),
                                8.0f, 3.0f);
        g.setColour (juce::Colour (0xff8a5f0e).withAlpha (0.9f));
        g.drawRoundedRectangle (juce::Rectangle<float> (20.0f, 14.0f, bw - 40.0f, 198.0f),
                                6.0f, 1.5f);
    }
    g.setColour (brand::red.withAlpha (learnDone ? 1.0f : 0.30f));
    g.drawRoundedRectangle (bounds.toFloat().reduced (2.0f), 12.0f, learnDone ? 3.0f : 2.0f);

    // Crown-red header strip
    g.setColour (brand::red);
    g.fillRect (0, 0, bounds.getWidth(), 5);
    g.setColour (brand::deepRed);
    g.fillRect (0, 5, bounds.getWidth(), 2);

    // Run #33: big gold header crown (was a tiny 34 px mark) and a
    // large GOLD title (was small white) - the mockup's header.
    {
        const float cx = bounds.getWidth() * 0.5f;
        juce::Path crown;
        crown.startNewSubPath (cx - 34.0f, 34.0f);
        crown.lineTo (cx - 34.0f, 12.0f);
        crown.lineTo (cx - 16.0f, 24.0f);
        crown.lineTo (cx, 6.0f);
        crown.lineTo (cx + 16.0f, 24.0f);
        crown.lineTo (cx + 34.0f, 12.0f);
        crown.lineTo (cx + 34.0f, 34.0f);
        crown.closeSubPath();
        crown.addEllipse (cx - 38.0f, 4.0f, 9.0f, 9.0f);
        crown.addEllipse (cx - 4.5f, -2.0f, 9.0f, 9.0f);
        crown.addEllipse (cx + 29.0f, 4.0f, 9.0f, 9.0f);
        // BLUEPRINT: crown ALWAYS visible on READY — gold before LEARN, black-and-red after.
        // The SAME header crown path is filled in both states; only its
        // colour flips (gold -> red) when learnDone is true.
        // Run #36: header crown turns red once learned, gold otherwise.
        g.setColour (learnDone ? brand::red : brand::gold);
        g.fillPath (crown);
    }

    g.setColour (learnDone ? brand::red : brand::gold);
    g.setFont (juce::Font (32.0f, juce::Font::bold));
    g.drawText ("GUTTA VOCAL KING", 0, 38, bounds.getWidth(), 30, juce::Justification::centred);

    g.setColour (brand::red);
    g.setFont (juce::Font (11.0f, juce::Font::bold));
    g.drawText ("THE PLUGIN THAT MIXES FOR YOU  -  DGUTTA912", 0, 66, bounds.getWidth(), 14,
                juce::Justification::centred);

    // Panels
    auto l = computeLayout (bounds);
    for (auto* r : { &l.eqPanel, &l.meterPanel, &l.knobPanelA, &l.knobPanelB, &l.knobPanelC, &l.controlPanel })
    {
        g.setColour (brand::panelFill);
        g.fillRoundedRectangle (r->toFloat(), 8.0f);
        // Run #36: panel edges turn red once learned.
        g.setColour (learnDone ? brand::red : brand::panelEdge);
        g.drawRoundedRectangle (r->toFloat().reduced (0.5f), 8.0f, learnDone ? 2.0f : 1.0f);
    }
    g.setColour (juce::Colour (0xff0c0c0f));
    g.fillRoundedRectangle (l.readoutPanel.toFloat(), 8.0f);
    g.setColour (brand::panelEdge);
    g.drawRoundedRectangle (l.readoutPanel.toFloat().reduced (0.5f), 8.0f, 1.0f);

    // EQ panel title
    g.setColour (brand::red);
    g.setFont (juce::Font (12.0f, juce::Font::bold));
    g.drawText ("TONE EQ - LIVE CURVE", l.eqPanel.getX() + 12, l.eqPanel.getY() + 5, 300, 18,
                juce::Justification::left);

    // Knob panel dividers (two rows of three)
    g.setColour (juce::Colour (0xff232329));
    for (auto* panel : { &l.knobPanelA, &l.knobPanelB })
    {
        const int cellW = panel->getWidth() / 3;
        for (int i = 1; i < 3; ++i)
            g.fillRect (panel->getX() + cellW * i, panel->getY() + 12, 1,
                        panel->getHeight() - 24);
    }

    // Run #48: row C has four cells (TRIM / RIDE / CHARACTER / AUTO MIX).
    g.setColour (juce::Colour (0xff232329));
    {
        const int cellW = l.knobPanelC.getWidth() / 4;
        for (int i = 1; i < 4; ++i)
            g.fillRect (l.knobPanelC.getX() + cellW * i, l.knobPanelC.getY() + 12, 1,
                        l.knobPanelC.getHeight() - 24);
    }

    // Run #48 (BLUEPRINT §2): the preset box POPS - a gold glow halo
    // behind it (rounded rect expanded 3 px, translucent gold) plus a
    // 2 px gold outline, drawn here in the content paint so it sits
    // under the combo box itself. The gold frame stays gold. (The old
    // centre note "SOFT CEILING -1 dB - RIDE THE TARGET ZONE" used to
    // be painted in this exact gap; it is gone - the peak meter
    // already carries "TARGET -3..-1 - CEILING -1 dB".)
    {
        auto halo = presetBox.getBounds().toFloat().expanded (3.0f);
        g.setColour (brand::gold.withAlpha (0.22f));
        g.fillRoundedRectangle (halo, 8.0f);
        g.setColour (brand::gold);
        g.drawRoundedRectangle (halo, 8.0f, 2.0f);
    }

    // Run #33: LEARN progress - a thin RED line under the LEARN crown
    // that fills left to right while it listens (elapsed / 3 s), and
    // a red frame around the crown for 3 s after it lands (the
    // FINISHED pop). The crown itself is gold while learning and
    // red-and-black once learned, and it stays that way on reload.
    {
        const int ls = proc.getLearnStatus();
        if (ls == 1 || ls == 2)
        {
            const float prog = ls == 2 ? 1.0f
                : juce::jlimit (0.0f, 1.0f, proc.getLearnElapsedSeconds() / 3.0f);
            auto bar = juce::Rectangle<float> ((float) learnButton.getX(),
                                               (float) learnButton.getBottom() + 4.0f,
                                               (float) learnButton.getWidth(), 10.0f);
            g.setColour (juce::Colour (0xff202027));
            g.fillRoundedRectangle (bar, 5.0f);
            if (prog > 0.001f)
            {
                g.setGradientFill (juce::ColourGradient (brand::red, bar.getX(), bar.getY(),
                                                         brand::deepRed, bar.getRight(), bar.getY(), false));
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * prog), 5.0f);
            }
            g.setColour (brand::gold);
            g.drawRoundedRectangle (bar, 5.0f, 1.2f);
            if (learnPopActive)
            {
                g.setColour (brand::red);
                g.drawRoundedRectangle (learnButton.getBounds().toFloat().expanded (3.0f), 10.0f, 3.0f);
            }
        }
    }
}

void VocalKingContent::resized()
{
    auto l = computeLayout (getLocalBounds());

    // EQ display + TONE knob inside the EQ panel
    eqDisplay.setBounds (l.eqPanel.getX() + 12, l.eqPanel.getY() + 26,
                         l.eqPanel.getWidth() - 152, l.eqPanel.getHeight() - 36);
    {
        auto col = juce::Rectangle<int> (l.eqPanel.getRight() - 132, l.eqPanel.getY() + 26, 120,
                                         l.eqPanel.getHeight() - 36);
        toneKnob.label.setBounds (col.removeFromTop (18));
        // Run #48: slider shrunk by 14 so the little gold down/up
        // sublabel fits at the bottom of the TONE column (bottom -14,
        // height 12), like every other knob.
        toneKnob.slider.setBounds (col.removeFromTop (col.getHeight() - 14));
        toneKnob.subLabel.setBounds (col.getX(), col.getBottom() - 14, col.getWidth(), 12);
    }

    // Peak meter inside its panel
    peakMeter.setBounds (l.meterPanel.reduced (10, 10));

    // Knob rows: 6 knobs in two rows of three (TONE lives in the EQ panel).
    // Run #29 reflow for the near-square face: row A CLEANUP / TUNE /
    // RETUNE, row B DYNAMICS / SPACE / OUTPUT. Cells are 257 px wide, so
    // the knobs are larger than in the old six-across row.
    // Run #48: slider shrunk by 14 (panel-50, was panel-36) so the
    // little gold down/up sublabel fits at the bottom of each cell
    // (panel bottom -14, height 12). Label top +8, slider +28.
    auto layoutKnobRow = [] (const juce::Rectangle<int>& panel, Knob* knobs[3])
    {
        const int cellW = panel.getWidth() / 3;
        for (int i = 0; i < 3; ++i)
        {
            auto cell = juce::Rectangle<int> (panel.getX() + cellW * i, panel.getY(),
                                              cellW, panel.getHeight());
            knobs[i]->label.setBounds (cell.getX(), cell.getY() + 8, cellW, 18);
            knobs[i]->slider.setBounds (cell.getX() + 10, cell.getY() + 28, cellW - 20,
                                        cell.getHeight() - 50);
            knobs[i]->subLabel.setBounds (cell.getX(), cell.getBottom() - 14, cellW, 12);
        }
    };
    Knob* rowA[] = { &cleanupKnob, &tuneKnob, &retuneKnob };
    Knob* rowB[] = { &dynKnob, &spaceKnob, &outputKnob };
    layoutKnobRow (l.knobPanelA, rowA);
    layoutKnobRow (l.knobPanelB, rowB);

    // Run #48: third knob row - TRIM / RIDE / CHARACTER in three cells,
    // AUTO MIX in the fourth. The three knobs get the same -14 slider
    // shrink and bottom sublabel as rows A/B. A-B used to live in this
    // 4th cell; it moved to the control panel's first row, centre-right
    // (BLUEPRINT §10 item 3: bottom row EQ / PRESET / A-B / crown),
    // and AUTO MIX takes its place here - a 30 px toggle centred in
    // the cell, so the freed slot is not dead space and the control
    // panel's first row has room for PRESET + A-B side by side.
    {
        const int cellW = l.knobPanelC.getWidth() / 4;
        Knob* rowC[] = { &trimKnob, &rideKnob, &characterKnob };
        for (int i = 0; i < 3; ++i)
        {
            auto cell = juce::Rectangle<int> (l.knobPanelC.getX() + cellW * i, l.knobPanelC.getY(),
                                              cellW, l.knobPanelC.getHeight());
            rowC[i]->label.setBounds (cell.getX(), cell.getY() + 8, cellW, 18);
            rowC[i]->slider.setBounds (cell.getX() + 10, cell.getY() + 28, cellW - 20,
                                       cell.getHeight() - 50);
            rowC[i]->subLabel.setBounds (cell.getX(), cell.getBottom() - 14, cellW, 12);
        }
        auto autoCell = juce::Rectangle<int> (l.knobPanelC.getX() + cellW * 3, l.knobPanelC.getY(),
                                              cellW, l.knobPanelC.getHeight());
        autoButton.setBounds (autoCell.getX() + 10,
                              autoCell.getY() + (autoCell.getHeight() - 30) / 2,
                              cellW - 20, 30);
    }

    // Control row 1 (BLUEPRINT §2/§10 item 3 - bottom row, left to
    // right): KEY / SCALE, then PRESET bottom centre, then A-B bottom
    // centre-right. (EQ is NOT down here - see the note below row 2.)
    auto row = l.controlPanel;
    const int cy = row.getY() + 9, ch = 26;
    // Run #29: KEY/SCALE boxes narrowed (key items are 1-2 chars, longest
    // scale "Chromatic" still fits 120 px) so the centre gap before
    // A-B at x=600 is clear.
    keyLabel.setBounds (row.getX() + 10, cy, 44, ch);
    keyBox.setBounds (row.getX() + 56, cy, 88, ch);
    scaleLabel.setBounds (row.getX() + 162, cy, 56, ch);
    scaleBox.setBounds (row.getX() + 222, cy, 120, ch);
    // Run #48 (BLUEPRINT §2/§10 item 3): the preset picker lives HERE,
    // bottom centre in the first row's gap between SCALE (ends x356)
    // and A-B (starts x600) - label x360-408, box x410-590. It is no
    // longer in the top-left strip (see the header comment and
    // paint()'s gold halo, drawn behind these bounds).
    presetLabel.setBounds (row.getX() + 346, cy, 48, ch);
    presetBox.setBounds (row.getX() + 396, cy, 180, ch);
    // A-B bottom centre-right: label + A + B in the 176 px slot at the
    // right end of row 1 (x600-774), where AUTO MIX used to sit.
    abLabel.setBounds (row.getRight() - 186, cy, 32, ch);
    abButtonA.setBounds (row.getRight() - 152, cy, 69, ch);
    abButtonB.setBounds (row.getRight() - 81, cy, 69, ch);

    // Control row 2: status line + LEARN crown in the bottom RIGHT
    // corner (BLUEPRINT §10 item 3). Run #33: the crown is 300 x 72
    // (was 176 x 36) - a hero crown like the mockup - now at the
    // right end (x486-786) instead of bottom-left. The status line
    // sits BESIDE it on the left (x24-476, 452 wide): it cannot go
    // underneath the crown, because the control panel is 120 high and
    // row two already fills it (crown y884-956 + the thin red progress
    // line y960-970) - there is no vertical room under the crown
    // before the readout panel at y968, so underneath would overlap
    // the readout or need a taller face.
    // NOTE on EQ (BLUEPRINT §10 item 3 wants EQ bottom left): the EQ
    // panel stays at the TOP (y84-320, with the peak meter beside it).
    // Moving it to the bottom is genuinely not possible without
    // breaking the face - knob rows A/B/C fill y332-828 and the
    // control panel y840-960, so there is no bottom-left slot for a
    // 560x236 EQ panel short of a full face redesign / taller window.
    // The bottom-row order that IS achieved: PRESET bottom centre,
    // A-B bottom centre-right, crown LEARN bottom right corner.
    learnLabel.setBounds (row.getX() + 10, row.getY() + 44, 452, 72);
    learnButton.setBounds (row.getRight() - 300, row.getY() + 44, 300, 72);

    readout.setBounds (l.readoutPanel.reduced (8, 2));
}

juce::String VocalKingContent::midiToName (float midi)
{
    if (midi < 0.0f) return "--";
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    int m = (int) std::round (midi);
    int pc = ((m % 12) + 12) % 12;
    int oct = m / 12 - 1;
    return juce::String (names[pc]) + juce::String (oct);
}

void VocalKingContent::timerCallback()
{
    // --- peak meter (processor tap is read-only metering)
    float peakLin = proc.fetchOutputPeak();
    float peakDb = peakLin > 0.0f ? juce::Decibels::gainToDecibels (peakLin) : -60.0f;
    peakMeter.update (peakDb);
    peakMeter.repaint();

    // --- EQ curve follows the effective tone (knob + AUTO offset, the same
    // target the processor smooths towards every block)
    auto& params = proc.getParams();

    // --- Run #48: A-B buttons mirror the `ab` parameter.
    {
        const int ab = juce::jlimit (0, 1, (int) params.getRawParameterValue ("ab")->load());
        if (ab != lastAB)
        {
            lastAB = ab;
            abButtonA.setToggleState (ab == 0, juce::dontSendNotification);
            abButtonB.setToggleState (ab == 1, juce::dontSendNotification);
        }
    }

    // --- Run #48 (BLUEPRINT §5): preset sync for host-driven changes.
    // The picker itself (presetBox.onChange) only fires on a mouse
    // pick; a preset change from automation, a host preset, or a state
    // restore moves the `preset` parameter without touching the box.
    // When it differs from lastAppliedPreset, apply it exactly like a
    // pick - same guard as onChange, so a window reopen (attachment
    // restore, lastAppliedPreset already set in the constructor) does
    // NOT re-apply the preset over tweaked knobs.
    {
        const int presetIdx = juce::jlimit (0, 4, (int) params.getRawParameterValue ("preset")->load());
        if (presetIdx != lastAppliedPreset)
        {
            lastAppliedPreset = presetIdx;
            proc.applyPreset (presetIdx);
            applyPresetVisuals (presetIdx);
        }
    }

    float toneVal = params.getRawParameterValue ("tone")->load();
    bool autoParamOn = params.getRawParameterValue ("auto")->load() > 0.5f;
    bool autoActive = autoParamOn && proc.getAutoActive();
    float autoOff = autoActive ? proc.getAutoTone() : 0.0f;
    float effTone = juce::jlimit (0.0f, 100.0f, toneVal + autoOff);
    double sr = proc.getSampleRate();

    if (std::abs (effTone - lastEqTone) > 0.05f || autoActive != lastEqAuto)
    {
        lastEqTone = effTone;
        lastEqAuto = autoActive;
        eqDisplay.setTone (effTone / 100.0f, sr, autoActive, autoOff);
        eqDisplay.repaint();
    }

    // Run #42: live spectrum - push fresh FFT band levels every tick
    // and repaint the display so the EQ bars move with the vocal.
    {
        float levels[8];
        for (int i = 0; i < 8; ++i) levels[i] = proc.getSpectrumBandDb (i);
        eqDisplay.setSpectrum (levels, 8);
        eqDisplay.repaint();
    }

    // --- pitch / auto readout line
    float det = proc.getDetectedMidi();
    float tgt = proc.getTargetMidi();

    juce::String text;
    if (det < 0.0f)
        text = "sing something - I'm listening...";
    else if (std::abs (det - tgt) < 0.6f)
        text = "you're singing " + midiToName (det) + " - locked in, on key";
    else
        text = "you're singing " + midiToName (det) + " - I'm pulling you to " + midiToName (tgt);

    if (autoActive)
        text += "   |   AUTO MIX: on";

    readout.setText (text, juce::dontSendNotification);

    // --- Learn (crown standard)
    // If a pass finalized itself when the transport stopped, switch the
    // toggle back off so the crown tells the truth.
    if (proc.consumeLearnAutoFinalized())
    {
        if (auto* learnParam = params.getParameter ("learn"))
            learnParam->setValueNotifyingHost (0.0f);
    }

    const int learnStatus = proc.getLearnStatus();
    // Run #33: FINISHED pop - when a pass flips 1 -> 2, the status
    // line reads READY - LEARNED! FINISHED for 3 s, then the READY line below.
    if (lastLearnStatus == 1 && learnStatus == 2)
        learnFinishedPopUntilMs = juce::Time::getMillisecondCounterHiRes() + 3000.0;
    learnPopActive = learnStatus == 2
        && juce::Time::getMillisecondCounterHiRes() < learnFinishedPopUntilMs;
    lastLearnStatus = learnStatus;
    juce::String learnText;
    juce::Colour learnColour = brand::dimText;

    if (learnStatus == 1)
    {
        const int elapsed = (int) proc.getLearnElapsedSeconds();
        learnText = "LEARN: SING YOUR PART...  "
                  + juce::String (elapsed / 60) + ":"
                  + juce::String (elapsed % 60).paddedLeft ('0', 2);
        learnColour = brand::red;
    }
    else if (learnStatus == 2)
    {
        // Run #46: permanent READY - LEARNED! FINISHED line (was LEARN SET).
        learnText = "READY - LEARNED! FINISHED  -  CLEANUP "
                  + juce::String (juce::roundToInt (proc.getLearnAppliedCleanup()))
                  + " / TONE " + juce::String (juce::roundToInt (proc.getLearnAppliedTone()))
                  + " / DYN " + juce::String (juce::roundToInt (proc.getLearnAppliedDyn()))
                  + " / SPACE " + juce::String (juce::roundToInt (proc.getLearnAppliedSpace()))
                  + "  -  MEASURED " + juce::String (proc.getLearnMeasuredLufs(), 1)
                  + " LUFS, SET TO -14";
        // Run #42: show the key LEARN found on its own, when it found one.
        const int foundKey = proc.getLearnDetectedKey();
        if (foundKey >= 0 && foundKey < 12)
        {
            static const char* keyNames[] = { "C", "C#", "D", "D#", "E", "F",
                                              "F#", "G", "G#", "A", "A#", "B" };
            learnText += "  -  KEY " + juce::String (keyNames[foundKey])
                       + (proc.getLearnDetectedScale() == 0 ? " MAJOR" : " MINOR");
        }
        learnColour = juce::Colours::white;
    }
    else if (learnStatus == 3)
    {
        learnText = "LEARN: TOO SHORT - SING AT LEAST 3 SECONDS, THEN STOP";
        learnColour = juce::Colours::white;
    }
    else
    {
        learnText = "LEARN: PRESS IT, SING A FEW SECONDS, THEN STOP - IT DIALS IN YOUR STARTING POINT.";
    }

    if (learnPopActive)
        learnText = "READY - LEARNED!  FINISHED  -  CLEAN, DRY AND UPFRONT AT -14 LUFS";
    if (learnText != lastLearnText)
    {
        lastLearnText = learnText;
        learnLabel.setText (learnText, juce::dontSendNotification);
        learnLabel.setColour (juce::Label::textColourId, learnColour);
        // Make sure the crown redraws the moment its state flips (gold ->
        // red/black on "LEARN SET") even if the host does not echo the
        // toggle change back as a repaint trigger.
        learnButton.repaint();
    }

    // Crown standard: gold while idle / learning, red and black once a
    // learn pass has been applied (status 2). Repaint while learning so
    // the crown's halo pulses.
    lookAndFeel->learnFinished = (learnStatus == 2);
    if (learnStatus == 1)
        learnButton.repaint();
    // Run #33: repaint the whole face while learning / popping so the
    // red progress line and the FINISHED frame actually move.
    if (learnStatus == 1 || learnPopActive)
        repaint();
}

//==============================================================================
// Resizable wrapper editor: the content above always lives at its design
// size (800 x 1000, Run #48) and is scaled uniformly
// with an AffineTransform, centred in the window. JUCE routes mouse events
// through component transforms, so every knob, combo and button stays
// fully usable at any window size, and at the default size the scale is
// ~0.78 - the approved design, pixel for pixel at that scale.
VocalReadyEditor::VocalReadyEditor (VocalReadyProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);

    setResizable (true, true);
    // Run #48: 50%-100% of the 800 x 1000 design (was 50%-100% of 800 x 840),
    // aspect locked to 800/1000 like Gutta Element, opens at ~0.78 scale.
    if (auto* boundsConstrainer = getConstrainer())
    {
        boundsConstrainer->setFixedAspectRatio ((double) VocalKingContent::designWidth
                                                / (double) VocalKingContent::designHeight);
        boundsConstrainer->setSizeLimits (VocalKingContent::designWidth / 2,
                                          VocalKingContent::designHeight / 2,
                                          VocalKingContent::designWidth,
                                          VocalKingContent::designHeight);
    }
    setResizeLimits (VocalKingContent::designWidth / 2, VocalKingContent::designHeight / 2,
                     VocalKingContent::designWidth, VocalKingContent::designHeight);
    setSize (624, 780);
}

void VocalReadyEditor::paint (juce::Graphics& g)
{
    // Letterbox area around the centred, scaled content.
    g.fillAll (brand::black);
}

void VocalReadyEditor::resized()
{
    const float scale = juce::jmin ((float) getWidth()  / (float) VocalKingContent::designWidth,
                                    (float) getHeight() / (float) VocalKingContent::designHeight);
    const float tx = ((float) getWidth()  - (float) VocalKingContent::designWidth  * scale) * 0.5f;
    const float ty = ((float) getHeight() - (float) VocalKingContent::designHeight * scale) * 0.5f;

    content.setTransform (juce::AffineTransform::scale (scale)
                              .followedBy (juce::AffineTransform::translation (tx, ty)));
    content.setBounds (0, 0, VocalKingContent::designWidth, VocalKingContent::designHeight);
}
