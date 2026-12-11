#include "PluginEditor.h"
#include "FaceData.h"
#include <cmath>

//==============================================================================
// Seat map, measured off the FINAL approved artwork (face = 983x686,
// DESIGN-V3 red/black boombox cropped to the shell edge). All
// positions are fractions of the editor size so the face scales.
//   knob centres (plate px): DRIVE (285,552) CEILING (467,552)
//   OUTPUT (648,552); printed cap radius 47, printed tick ring
//   r 52..65 (gap ~5, tick length ~13 - the hug Gutta ordered).
//   scope screen interior: (645,205)-(930,470); live plot inside it.
//   mascot window interior: (25,205)-(295,435) + PLAY/CLIPPING strip
//   below; the live sprite seats in (28,198)-(302,440).
//   preset buttons (plate px): (320,448,65,60) (398,448,62,60)
//   (473,448,85,60) (572,448,83,60) on the mid-row panel.
namespace seats
{
    constexpr double knobW = 132.0 / 983.0, knobH = 132.0 / 686.0;
    constexpr double driveCx = 285.0 / 983.0, ceilCx = 467.0 / 983.0, outCx = 648.0 / 983.0;
    constexpr double knobCy = 552.0 / 686.0;

    // Live scope plot (covers the printed screen interior + its curve)
    constexpr double plotX = 652.0 / 983.0, plotY = 212.0 / 686.0;
    constexpr double plotW = 271.0 / 983.0, plotH = 251.0 / 686.0;

    // Mascot window seat (matte + live cassette sprite)
    constexpr double mascX = 28.0 / 983.0, mascY = 198.0 / 686.0;
    constexpr double mascW = 274.0 / 983.0, mascH = 242.0 / 686.0;

    // Value tags on the caps' lower arcs (name pills stay untouched)
    constexpr double tagW = 47.0 / 983.0, tagH = 17.0 / 686.0, tagDy = 18.0 / 686.0;

    // Preset buttons (2 px bleed over the printed buttons)
    constexpr double presY = 446.0 / 686.0, presH = 64.0 / 686.0;
    constexpr double presX[4] = { 318.0 / 983.0, 396.0 / 983.0, 471.0 / 983.0, 570.0 / 983.0 };
    constexpr double presW[4] = { 69.0 / 983.0, 66.0 / 983.0, 89.0 / 983.0, 87.0 / 983.0 };

    // Bypass pill: free backdrop strip, top-right, covers no artwork
    constexpr double bypX = 855.0 / 983.0, bypY = 14.0 / 686.0;
    constexpr double bypW = 120.0 / 983.0, bypH = 32.0 / 686.0;
}

//==============================================================================
void HeatKnobLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                                            float pos, float startA, float endA, juce::Slider&)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float unit = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 132.0f; // native scale
    const auto c = bounds.getCentre();
    const float capR = 48.0f * unit;
    const float angle = startA + pos * (endA - startA);

    // Tick ring HUGGING the cap (Gutta's catch: "them lines stay got
    // space from the circle" - still he meant the ticks must sit
    // tight). Inner radius = cap + ~4.5 native px, the FINAL art's
    // own proportion; minors 11.5 long, majors 15, same on all knobs.
    const float tickIn = capR + 4.5f * unit;
    for (int i = 0; i <= 36; ++i)
    {
        const float a = startA + (endA - startA) * (i / 36.0f);
        const bool major = (i % 9 == 0);
        const float tickOut = tickIn + (major ? 15.0f : 11.5f) * unit;
        const float sx = std::sin (a), cy = -std::cos (a);
        g.setColour (major ? juce::Colour (0xfff0563c) : juce::Colour (0xffd8402e));
        g.drawLine (c.x + sx * tickIn, c.y + cy * tickIn,
                    c.x + sx * tickOut, c.y + cy * tickOut,
                    (major ? 2.6f : 2.1f) * unit);
    }

    // Dark cap with a soft top-left sheen (the art's caps are black
    // with a brushed highlight), thin light rim.
    juce::ColourGradient grad (juce::Colour (0xff3d383e), c.x - capR * 0.4f, c.y - capR * 0.5f,
                               juce::Colour (0xff100e10), c.x + capR * 0.3f, c.y + capR, false);
    g.setGradientFill (grad);
    g.fillEllipse (c.x - capR, c.y - capR, capR * 2.0f, capR * 2.0f);
    g.setColour (juce::Colour (0xff8a7a80));
    g.drawEllipse (c.x - capR, c.y - capR, capR * 2.0f, capR * 2.0f, 1.2f * unit);

    // Pointer: ONE clean straight line, centre to rim, the same red
    // line on every knob, angle exactly the value's angle. (Gutta, on
    // the first build's short floating dash: "Your line work like a
    // drunk tattoo artist" - and the FINAL art's pointers are red.)
    juce::Path p;
    const float pw = 4.4f * unit;
    p.addRoundedRectangle (-pw * 0.5f, -capR * 0.92f, pw, capR * 0.80f, pw * 0.36f);
    g.setColour (juce::Colour (0xffff4a3a));
    g.fillPath (p, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
}

//==============================================================================
void ValueTag::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xfff4dfc0));
    g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
    g.setColour (juce::Colour (0xffc9503a));
    g.drawRoundedRectangle (b.reduced (0.75f), b.getHeight() * 0.5f, 1.2f);
    g.setColour (juce::Colour (0xff261b10));
    g.setFont (juce::FontOptions (juce::jmax (8.0f, b.getHeight() * 0.58f), juce::Font::bold));
    g.drawText (text, b, juce::Justification::centred, false);
}

//==============================================================================
PresetButton::PresetButton (const juce::String& line1, const juce::String& line2)
    : juce::Button (line1 + " " + line2), l1 (line1), l2 (line2)
{
}

void PresetButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto b = getLocalBounds().toFloat();
    const float u = b.getHeight() / 64.0f; // native scale
    const float rad = 7.0f * u;

    if (lit)
    {
        // Glow halo, then the hot body (the art draws TRAP KING lit
        // exactly like this: bright red body, pale legend).
        g.setColour (juce::Colour (0x66ff2a18));
        g.fillRoundedRectangle (b.expanded (2.5f * u), rad + 2.0f * u);
        juce::ColourGradient grad (juce::Colour (0xffff6042), b.getX(), b.getY(),
                                   juce::Colour (0xffc22414), b.getX(), b.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (b, rad);
        g.setColour (juce::Colour (0xffffa88e));
        g.drawRoundedRectangle (b.reduced (0.75f), rad, 1.4f * u);
        g.setColour (juce::Colour (0xfffff2e2));
    }
    else
    {
        g.setColour (juce::Colour (0xff2a1512));
        g.fillRoundedRectangle (b, rad);
        g.setColour (juce::Colour (0xff6e3a30));
        g.drawRoundedRectangle (b.reduced (0.75f), rad, 1.2f * u);
        g.setColour (juce::Colour (0xffe08068));
    }
    if (down)
    {
        g.setColour (juce::Colour (0x33000000));
        g.fillRoundedRectangle (b, rad);
    }
    if (highlighted && ! lit)
    {
        g.setColour (juce::Colour (0x22ffffff));
        g.fillRoundedRectangle (b, rad);
    }

    g.setFont (juce::FontOptions (juce::jmax (8.0f, b.getHeight() * 0.27f), juce::Font::bold));
    const float lh = b.getHeight() * 0.30f;
    g.drawText (l1, juce::Rectangle<float> (b.getX(), b.getCentreY() - lh, b.getWidth(), lh),
                juce::Justification::centred, false);
    g.drawText (l2, juce::Rectangle<float> (b.getX(), b.getCentreY(), b.getWidth(), lh),
                juce::Justification::centred, false);
}

//==============================================================================
GuttaHeatClipEditor::GuttaHeatClipEditor (GuttaHeatClipProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    face = juce::ImageFileFormat::loadFrom (heatClipFace, (size_t) heatClipFaceSize);
    sprites = juce::ImageFileFormat::loadFrom (heatClipSprites, (size_t) heatClipSpritesSize);

    setSize (faceW, faceH);
    setResizable (true, true);
    if (auto* cc = getConstrainer())
        cc->setFixedAspectRatio ((double) faceW / (double) faceH);
    setResizeLimits (560, 391, 1474, 1029);

    auto setupKnob = [this] (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setLookAndFeel (&knobLnf);
        addAndMakeVisible (s);
    };
    setupKnob (driveKnob);
    setupKnob (ceilingKnob);
    setupKnob (outputKnob);

    addAndMakeVisible (driveTag);
    addAndMakeVisible (ceilingTag);
    addAndMakeVisible (outputTag);

    static const char* lines[4][2] = {
        { "TRAP", "KING" }, { "PIMP", "TALK" },
        { "THE KING", "IS BACK" }, { "I'M STILL", "HERE" }
    };
    for (int i = 0; i < 4; ++i)
    {
        presetButtons[(size_t) i] = std::make_unique<PresetButton> (lines[i][0], lines[i][1]);
        auto* b = presetButtons[(size_t) i].get();
        b->onClick = [this, i] { recallPreset (i + 1); };
        addAndMakeVisible (*b);
    }

    bypassButton.setClickingTogglesState (true);
    bypassButton.setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2a1512));
    bypassButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc22414));
    bypassButton.setColour (juce::TextButton::textColourOffId,  juce::Colour (0xffe08068));
    bypassButton.setColour (juce::TextButton::textColourOnId,   juce::Colour (0xfffff2e2));
    addAndMakeVisible (bypassButton);

    driveAtt   = std::make_unique<SAttach> (proc.apvts, "drive",   driveKnob);
    ceilingAtt = std::make_unique<SAttach> (proc.apvts, "ceiling", ceilingKnob);
    outputAtt  = std::make_unique<SAttach> (proc.apvts, "output",  outputKnob);
    bypassAtt  = std::make_unique<BAttach> (proc.apvts, "bypass",  bypassButton);

    updateTags();
    refreshPresetLights();
    resized(); // the constructor's setSize ran before the preset buttons existed
    startTimerHz (30);
}

GuttaHeatClipEditor::~GuttaHeatClipEditor()
{
    driveKnob.setLookAndFeel (nullptr);
    ceilingKnob.setLookAndFeel (nullptr);
    outputKnob.setLookAndFeel (nullptr);
}

void GuttaHeatClipEditor::timerCallback()
{
    updateTags();
    refreshPresetLights();
    repaint();
}

void GuttaHeatClipEditor::updateTags()
{
    const float d = proc.apvts.getRawParameterValue ("drive")->load();
    const float c = proc.apvts.getRawParameterValue ("ceiling")->load();
    const float o = proc.apvts.getRawParameterValue ("output")->load();
    driveTag.setText   (juce::String (d, 1) + " dB");
    ceilingTag.setText (juce::String (c, 1) + " dB");
    outputTag.setText  ((o >= 0.0f ? "+" : "") + juce::String (o, 1) + " dB");
}

//==============================================================================
void GuttaHeatClipEditor::recallPreset (int idx)
{
    float d, c, o;
    GuttaHeatClipProcessor::presetLanding (idx, d, c, o);
    auto setParam = [this] (const char* id, float value)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    setParam ("drive", d);
    setParam ("ceiling", c);
    setParam ("output", o);
    setParam ("preset", (float) idx);
    refreshPresetLights();
}

void GuttaHeatClipEditor::refreshPresetLights()
{
    const float d = proc.apvts.getRawParameterValue ("drive")->load();
    const float c = proc.apvts.getRawParameterValue ("ceiling")->load();
    const float o = proc.apvts.getRawParameterValue ("output")->load();
    const int active = GuttaHeatClipProcessor::presetForSettings (d, c, o);
    for (int i = 0; i < 4; ++i)
        presetButtons[(size_t) i]->setLit (active == i + 1);

    // The stored preset parameter must tell the same truth as the
    // light, or a saved session would restore a lie.
    auto* pp = proc.apvts.getParameter ("preset");
    if (pp != nullptr && std::abs (pp->convertFrom0to1 (pp->getValue()) - (float) active) > 0.01f)
        pp->setValueNotifyingHost (pp->convertTo0to1 ((float) active));
}

//==============================================================================
void GuttaHeatClipEditor::drawMascot (juce::Graphics& g)
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const juce::Rectangle<float> seat ((float) (seats::mascX * W), (float) (seats::mascY * H),
                                       (float) (seats::mascW * W), (float) (seats::mascH * H));

    // Interior matte in the state sheet's own near-black, so the
    // sprite (shot on that black) sits in the window naturally.
    g.setColour (juce::Colour (0xff141010));
    g.fillRoundedRectangle (seat, 10.0f * (float) (H / (double) faceH));

    if (sprites.isValid())
    {
        const int state = juce::jlimit (0, 7, proc.getMascotState());
        const int sx = (state % 4) * heatClipSpriteCellW;
        const int sy = (state / 4) * heatClipSpriteCellH;
        const float destH = seat.getHeight() - 6.0f;
        const float destW = destH * (float) heatClipSpriteCellW / (float) heatClipSpriteCellH;
        const float dx = seat.getCentreX() - destW * 0.5f;
        const float dy = seat.getBottom() - 3.0f - destH;
        g.drawImage (sprites, (int) dx, (int) dy, (int) destW, (int) destH,
                     sx, sy, heatClipSpriteCellW, heatClipSpriteCellH);
    }

    g.setColour (juce::Colour (0x59000000));
    g.drawRoundedRectangle (seat, 10.0f * (float) (H / (double) faceH), 2.0f);
}

//==============================================================================
void GuttaHeatClipEditor::drawScope (juce::Graphics& g)
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const juce::Rectangle<float> plot ((float) (seats::plotX * W), (float) (seats::plotY * H),
                                       (float) (seats::plotW * W), (float) (seats::plotH * H));

    // Red-toned CRT interior (covers the printed curve + labels so
    // only the live ones show; the FINAL art's scope is red-gold).
    g.setColour (juce::Colour (0xff180b09));
    g.fillRoundedRectangle (plot, 8.0f);

    // Faint red grid
    g.setColour (juce::Colour (0x2ed84a3a));
    for (int i = 1; i < 6; ++i)
    {
        const float gx = plot.getX() + plot.getWidth() * (i / 6.0f);
        g.drawVerticalLine ((int) gx, plot.getY(), plot.getBottom());
    }
    for (int i = 1; i < 5; ++i)
    {
        const float gy = plot.getY() + plot.getHeight() * (i / 5.0f);
        g.drawHorizontalLine ((int) gy, plot.getX(), plot.getRight());
    }

    const float driveDb   = proc.apvts.getRawParameterValue ("drive")->load();
    const float ceilingDb = proc.apvts.getRawParameterValue ("ceiling")->load();
    const float outputDb  = proc.apvts.getRawParameterValue ("output")->load();
    const float driveLin   = juce::Decibels::decibelsToGain (driveDb);
    const float ceilingLin = juce::Decibels::decibelsToGain (ceilingDb);
    const float outputLin  = juce::Decibels::decibelsToGain (outputDb);
    const float knee = GuttaHeatClipProcessor::kneeForDrive (driveDb);

    // Ceiling (TRIM) dashed line
    const float ceilY = plot.getBottom() - juce::jlimit (0.0f, 1.0f, ceilingLin) * plot.getHeight();
    g.setColour (juce::Colour (0x88ffb27a));
    for (float x = plot.getX(); x < plot.getRight() - 8.0f; x += 10.0f)
        g.drawLine (x, ceilY, x + 5.0f, ceilY, 1.2f);

    // The REAL transfer curve (same function the audio path settles to)
    juce::Path curve;
    constexpr int steps = 96;
    for (int i = 0; i <= steps; ++i)
    {
        const float inAmp = (float) i / (float) steps;
        const float outAmp = GuttaHeatClipProcessor::transferSample (inAmp, driveLin, ceilingLin, outputLin, knee);
        const float px = plot.getX() + inAmp * plot.getWidth();
        const float py = plot.getBottom() - juce::jlimit (0.0f, 1.0f, outAmp) * plot.getHeight();
        if (i == 0) curve.startNewSubPath (px, py);
        else        curve.lineTo (px, py);
    }

    g.setColour (juce::Colour (0x55ff5a24));
    g.strokePath (curve, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colour (0xffffb85c));
    g.strokePath (curve, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Labels in their printed spots (the art's TRIM top-right, KNEE
    // low on the bend), warm red-gold like the art.
    const float labelH = (float) (16.0 / 686.0 * H);
    const float sx = (float) (W / (double) faceW);
    g.setFont (juce::FontOptions (labelH * 0.92f, juce::Font::bold));
    g.setColour (juce::Colour (0xfff0906a));
    g.drawText ("TRIM", juce::Rectangle<float> (plot.getRight() - 78.0f * sx, plot.getY() + 10.0f,
                                                70.0f * sx, labelH),
                juce::Justification::right, false);
    const float kneeX = plot.getX() + plot.getWidth() * 0.28f;
    const float kneeY = plot.getBottom() - plot.getHeight() * 0.16f - labelH;
    g.drawText ("KNEE", juce::Rectangle<float> (kneeX, kneeY, 60.0f * sx, labelH),
                juce::Justification::left, false);
    g.setColour (juce::Colour (0xfff5c66a));
    g.drawText (juce::String (juce::roundToInt (knee * 100.0f)) + "%",
                juce::Rectangle<float> (kneeX + 62.0f * sx, kneeY, 50.0f * sx, labelH),
                juce::Justification::left, false);
}

void GuttaHeatClipEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1a1214));
    if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
    drawMascot (g);
    drawScope (g);
}

void GuttaHeatClipEditor::resized()
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const int kw = (int) (seats::knobW * W), kh = (int) (seats::knobH * H);

    auto seatKnob = [&] (juce::Slider& s, double cx)
    {
        s.setBounds ((int) (cx * W) - kw / 2, (int) (seats::knobCy * H) - kh / 2, kw, kh);
    };
    seatKnob (driveKnob,   seats::driveCx);
    seatKnob (ceilingKnob, seats::ceilCx);
    seatKnob (outputKnob,  seats::outCx);

    const int tw = (int) (seats::tagW * W), th = (int) (seats::tagH * H);
    const int tdy = (int) (seats::tagDy * H);
    driveTag.setBounds   ((int) (seats::driveCx * W) - tw / 2, (int) (seats::knobCy * H) + tdy, tw, th);
    ceilingTag.setBounds ((int) (seats::ceilCx  * W) - tw / 2, (int) (seats::knobCy * H) + tdy, tw, th);
    outputTag.setBounds  ((int) (seats::outCx   * W) - tw / 2, (int) (seats::knobCy * H) + tdy, tw, th);

    for (int i = 0; i < 4; ++i)
        if (presetButtons[(size_t) i] != nullptr) // setSize fires resized() before these exist
            presetButtons[(size_t) i]->setBounds ((int) (seats::presX[i] * W), (int) (seats::presY * H),
                                                  (int) (seats::presW[i] * W), (int) (seats::presH * H));

    bypassButton.setBounds ((int) (seats::bypX * W), (int) (seats::bypY * H),
                            (int) (seats::bypW * W), (int) (seats::bypH * H));
}
