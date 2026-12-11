#include "PluginEditor.h"
#include "FaceData.h"
#include <cmath>

//==============================================================================
// Seat map, measured off the FINAL approved artwork (face = 983x720:
// DESIGN-V3 red/black boombox, shell + chrome handle restored on top;
// every shell seat below is the old 983x686 seat shifted down 34 px).
// All positions are fractions of the editor size so the face scales.
//   knob centres (plate px): DRIVE (342,586) CEILING (480,586)
//   OUTPUT (618,586) - the PRINTED knobs' centres, measured off
//   the plate. (Knob fix round 2026-12-10: the seats used to be
//   285/467/648, offset up to 57 px, so every live knob had a
//   printed ghost twin peeking out behind it - Gutta: "Look at
//   that pic and those knobs." The printed cap rims + tick rings
//   are now erased from the plate; the live knobs sit exactly
//   where his printed knobs sat, aligned over the name pills.)
//   scope screen interior: (645,239)-(930,504); live plot inside it.
//   mascot window interior: (25,239)-(295,469) + PLAY/CLIPPING strip
//   below; the live sprite seats in (28,232)-(302,474).
//   NO preset row (killed 2026-12-10) - the mid panel is blank
//   boombox artwork, nothing seated on it.
namespace seats
{
    constexpr double knobW = 132.0 / 983.0, knobH = 132.0 / 720.0;
    constexpr double driveCx = 342.0 / 983.0, ceilCx = 480.0 / 983.0, outCx = 618.0 / 983.0;
    constexpr double knobCy = 586.0 / 720.0;

    // Live scope plot seated INSIDE the printed CRT screen
    // (screen interior measured off plate ~660,255-915,490).
    // Audit 2026-12-10 ~21:15 AKST (Gutta: "all kinds of line
    // pop up boxes messed up"): the old 652,246 271x251 rect
    // overflowed the frame on every side and the curve tail
    // exited bottom-left outside the screen.
    constexpr double plotX = 666.0 / 983.0, plotY = 260.0 / 720.0;
    constexpr double plotW = 250.0 / 983.0, plotH = 226.0 / 720.0;

    // Mascot window seat (matte + live cassette sprite), inset
    // inside the printed window so the matte never covers the
    // frame or the PLAY/CLIPPING strip (same audit).
    constexpr double mascX = 34.0 / 983.0, mascY = 246.0 / 720.0;
    constexpr double mascW = 254.0 / 983.0, mascH = 208.0 / 720.0;

    // Value tags just under the caps (name pills stay untouched).
    // Seat is below the pointer's lowest reach (pointer tip r38,
    // max downward reach ~31 px at min/max) so the pointer NEVER
    // crosses the tag - it used to dive behind it at the extremes.
    constexpr double tagW = 47.0 / 983.0, tagH = 17.0 / 720.0, tagDy = 34.0 / 720.0;

    // Bypass pill: free backdrop strip, top-right, covers no artwork
    constexpr double bypX = 855.0 / 983.0, bypY = 48.0 / 720.0;
    constexpr double bypW = 120.0 / 983.0, bypH = 32.0 / 720.0;
}

//==============================================================================
void HeatKnobLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                                            float pos, float startA, float endA, juce::Slider&)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float unit = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 132.0f; // native scale
    const auto c = bounds.getCentre();
    const float capR = 46.0f * unit;
    const float angle = startA + pos * (endA - startA);

    // Tick ring: SMALL lines with SPACE from the circle (Gutta's
    // standing spec, 2026-12-10: "them lines stay got space from
    // the circle"). 25 ticks, inner radius = cap + 7 native px
    // clear gap, minors 6 long, majors 9, identical on all knobs.
    // Outer radius 62 < half the 138 px knob spacing, so adjacent
    // rings never overlap (the old 37 long ticks crowded into
    // each other).
    const float tickIn = capR + 7.0f * unit;
    for (int i = 0; i <= 24; ++i)
    {
        const float a = startA + (endA - startA) * (i / 24.0f);
        const bool major = (i % 6 == 0);
        const float tickOut = tickIn + (major ? 9.0f : 6.0f) * unit;
        const float sx = std::sin (a), cy = -std::cos (a);
        g.setColour (major ? juce::Colour (0xfff0563c) : juce::Colour (0xffd8402e));
        g.drawLine (c.x + sx * tickIn, c.y + cy * tickIn,
                    c.x + sx * tickOut, c.y + cy * tickOut,
                    (major ? 2.2f : 1.8f) * unit);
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
    // r6..r38: same length/width on every knob, and short enough
    // that its lowest reach (~31 px at min/max) never crosses the
    // value tag seated at +34.
    p.addRoundedRectangle (-pw * 0.5f, -38.0f * unit, pw, 32.0f * unit, pw * 0.36f);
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
GuttaHeatClipEditor::GuttaHeatClipEditor (GuttaHeatClipProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    face = juce::ImageFileFormat::loadFrom (heatClipFace, (size_t) heatClipFaceSize);
    sprites = juce::ImageFileFormat::loadFrom (heatClipSprites, (size_t) heatClipSpritesSize);

    // Auto-size on open: whole face inside his 1280x800 screen with
    // LUNA chrome + dock - never cut off, no corner-dragging owed.
    setSize (820, 601);
    setResizable (true, true);
    if (auto* cc = getConstrainer())
        cc->setFixedAspectRatio ((double) faceW / (double) faceH);
    setResizeLimits (560, 410, 1040, 762); // max fits his 1280x800 screen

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
    resized();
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
    // Live-dot envelope: instant attack, ~250 ms release.
    liveIn  = juce::jmax (proc.getInLevel(),  liveIn  * 0.87f);
    liveOut = juce::jmax (proc.getOutLevel(), liveOut * 0.87f);
    repaint();
}

void GuttaHeatClipEditor::updateTags()
{
    driveTag.setText   (formatDb (proc.apvts.getRawParameterValue ("drive")->load(),   false));
    ceilingTag.setText (formatDb (proc.apvts.getRawParameterValue ("ceiling")->load(), false));
    outputTag.setText  (formatDb (proc.apvts.getRawParameterValue ("output")->load(),  true));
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
    // Everything scope-drawn is CLIPPED to the screen rect: no
    // line, dash or glow may pop outside the box (audit fix).
    juce::Path clipPath;
    clipPath.addRoundedRectangle (plot, 16.0f * (float) (H / (double) faceH));
    g.reduceClipRegion (clipPath);
    g.setColour (juce::Colour (0xff180b09));
    g.fillRoundedRectangle (plot, 16.0f * (float) (H / (double) faceH));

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
    const float ceilingLin = juce::Decibels::decibelsToGain (ceilingDb);

    // The REAL transfer curve (same function the audio path settles to)
    juce::Path curve;
    constexpr int steps = 96;
    for (int i = 0; i <= steps; ++i)
    {
        const float inAmp = (float) i / (float) steps;
        const float outAmp = GuttaHeatClipProcessor::transferSampleDb (inAmp, driveDb, ceilingDb, outputDb);
        const float pad = 8.0f * (float) (W / (double) faceW);
        const float px = plot.getX() + pad + inAmp * (plot.getWidth() - 2.0f * pad);
        const float py = plot.getBottom() - pad
                       - juce::jlimit (0.0f, 1.0f, outAmp) * (plot.getHeight() - 2.0f * pad);
        if (i == 0) curve.startNewSubPath (px, py);
        else        curve.lineTo (px, py);
    }

    g.setColour (juce::Colour (0x55ff5a24));
    g.strokePath (curve, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colour (0xffffb85c));
    g.strokePath (curve, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Ceiling (TRIM) dashed line drawn OVER the curve: at low
    // ceilings the curve's flat top sits a few px under the line
    // and its glow used to swallow the dashes (numbers audit).
    const float padY = 8.0f * (float) (W / (double) faceW);
    const float ceilY = plot.getBottom() - padY
                      - juce::jlimit (0.0f, 1.0f, ceilingLin) * (plot.getHeight() - 2.0f * padY);
    g.setColour (juce::Colour (0xccffb27a)); // bright enough to read at every ceiling
    for (float x = plot.getX(); x < plot.getRight() - 8.0f; x += 10.0f)
        g.drawLine (x, ceilY, x + 5.0f, ceilY, 1.2f);


    // THRESHOLD line: where the driven signal hits the clamp
    // (input amp = ceiling / effective input gain). Vertical dash,
    // pepper-graph style - you see the signal cross it.
    {
        const float driveLin = juce::Decibels::decibelsToGain (
            GuttaHeatClipProcessor::effectiveDriveDb (driveDb));
        const float thrAmp = juce::jlimit (0.0f, 1.0f, ceilingLin / juce::jmax (0.001f, driveLin));
        const float pad = 8.0f * (float) (W / (double) faceW);
        const float tx = plot.getX() + pad + thrAmp * (plot.getWidth() - 2.0f * pad);
        g.setColour (juce::Colour (0x99f5c66a));
        for (float y = plot.getY() + 4.0f; y < plot.getBottom() - 8.0f; y += 10.0f)
            g.drawLine (tx, y, tx, y + 5.0f, 1.2f);
    }

    // LIVE DOT: where the signal is right now on the curve
    // (in peak -> out peak, decayed in the timer). Real-time
    // graph, pepper style: watch it hit the threshold and bend.
    if (liveIn > 0.001f)
    {
        const float pad = 8.0f * (float) (W / (double) faceW);
        const float dx = plot.getX() + pad
            + juce::jlimit (0.0f, 1.0f, liveIn) * (plot.getWidth() - 2.0f * pad);
        const float dy = plot.getBottom() - pad
            - juce::jlimit (0.0f, 1.0f, liveOut) * (plot.getHeight() - 2.0f * pad);
        const float r = 5.0f * (float) (W / (double) faceW);
        g.setColour (juce::Colour (0x66ff5a24));
        g.fillEllipse (dx - r * 1.9f, dy - r * 1.9f, r * 3.8f, r * 3.8f);
        g.setColour (juce::Colour (0xffffe2b0));
        g.fillEllipse (dx - r, dy - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colour (0xffc22414));
        g.drawEllipse (dx - r, dy - r, r * 2.0f, r * 2.0f, 1.4f);
    }

    // Labels in their printed spots (the art's TRIM top-right, KNEE
    // low on the bend), warm red-gold like the art.
    const float labelH = (float) (16.0 / 720.0 * H);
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
    g.drawText (juce::String (kneePercent (driveDb)) + "%",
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
    { juce::Graphics::ScopedSaveState ss (g); drawScope (g); } // scope clip must not eat the pills
    drawNamePills (g);
}

// Pepper blueprint knob names (INPUT GAIN / THRESHOLD / POST) drawn
// as cream pills over the artwork's printed DRIVE/CEILING/OUTPUT
// pills - same pill style, wider for the longer names. Parameter
// IDs unchanged (drive/ceiling/output) so sessions restore.
void GuttaHeatClipEditor::drawNamePills (juce::Graphics& g)
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const float sx = (float) (W / (double) faceW), sy = (float) (H / (double) faceH);
    static const char* names[3] = { "INPUT GAIN", "THRESHOLD", "POST" };
    const double cxs[3] = { seats::driveCx, seats::ceilCx, seats::outCx };
    for (int k = 0; k < 3; ++k)
    {
        const float pw = 122.0f * sx, ph = 36.0f * sy;
        const juce::Rectangle<float> pill ((float) (cxs[k] * W) - pw * 0.5f,
                                           646.0f * sy, pw, ph);
        g.setColour (juce::Colour (0xfff4dfc0));
        g.fillRoundedRectangle (pill, ph * 0.5f);
        g.setColour (juce::Colour (0xffc9503a));
        g.drawRoundedRectangle (pill.reduced (0.75f), ph * 0.5f, 1.2f);
        g.setColour (juce::Colour (0xff261b10));
        g.setFont (juce::FontOptions (ph * 0.46f, juce::Font::bold));
        g.drawText (names[k], pill, juce::Justification::centred, false);
    }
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

    bypassButton.setBounds ((int) (seats::bypX * W), (int) (seats::bypY * H),
                            (int) (seats::bypW * W), (int) (seats::bypH * H));
}
