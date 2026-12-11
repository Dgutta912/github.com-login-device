#include "PluginEditor.h"
#include "FaceData.h"
#include <cmath>

//==============================================================================
// Seat map, measured off the approved MIXTAPE artwork (plate
// 1264x672, image crop (40,40)-(1304,712)). Fractions of editor
// size so the face scales.
//   knob centres (plate px): DRIVE (448,572) WARMTH (626,572)
//   OUT (804,572) - the PRINTED knobs' centres; printed tick
//   rings erased from the plate, live knobs seat exactly there.
//   cassette window interior: (408,278)-(858,500); live plot
//   inside it, SAT printed bottom-left, BIAS right.
//   mascot (175,165)-(335,305) baked in the art; fire glow
//   reacts over it (three readings, off when bypassed).
namespace seats
{
    constexpr double knobW = 140.0 / 1264.0, knobH = 140.0 / 672.0;
    constexpr double driveCx = 448.0 / 1264.0, warmthCx = 626.0 / 1264.0, outCx = 804.0 / 1264.0;
    constexpr double knobCy = 572.0 / 672.0;

    // Live plot INSIDE the cassette window frame.
    constexpr double plotX = 428.0 / 1264.0, plotY = 304.0 / 672.0;
    constexpr double plotW = 410.0 / 1264.0, plotH = 172.0 / 672.0;

    // Mascot seat (glow/dim overlay only - art stays his).
    constexpr double mascX = 168.0 / 1264.0, mascY = 158.0 / 672.0;
    constexpr double mascW = 176.0 / 1264.0, mascH = 154.0 / 672.0;

    // Value tags between cap and name plate.
    constexpr double tagW = 58.0 / 1264.0, tagH = 19.0 / 672.0, tagDy = 44.0 / 672.0;

    // Bypass pill: bottom-right shell strip, covers no artwork
    // that matters (dark shell below the right speaker).
    constexpr double bypX = 1072.0 / 1264.0, bypY = 622.0 / 672.0;
    constexpr double bypW = 150.0 / 1264.0, bypH = 34.0 / 672.0;
}

//==============================================================================
void HeatKnobLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                                            float pos, float startA, float endA, juce::Slider&)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float unit = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 140.0f; // native scale
    const auto c = bounds.getCentre();
    const float capR = 44.0f * unit;   // printed cap r~42 + red ring
    const float angle = startA + pos * (endA - startA);

    // Tick ring: SMALL lines with SPACE from the circle (Gutta's
    // standing spec). 25 ticks, inner radius cap + 7 native px
    // clear gap, minors 6 long, majors 9, identical all knobs.
    // Outer r62 < half the 178 px spacing: rings never overlap.
    const float tickIn = capR + 7.0f * unit;
    for (int i = 0; i <= 24; ++i)
    {
        const float a = startA + (endA - startA) * (i / 24.0f);
        const bool major = (i % 6 == 0);
        const float tickOut = tickIn + (major ? 9.0f : 6.0f) * unit;
        const float sx = std::sin (a), cy = -std::cos (a);
        // Dark under-stroke first: ticks over the speaker ring
        // (OUT knob) must still read clean.
        g.setColour (juce::Colour (0xff180808));
        g.drawLine (c.x + sx * tickIn, c.y + cy * tickIn,
                    c.x + sx * tickOut, c.y + cy * tickOut,
                    (major ? 3.6f : 3.0f) * unit);
        g.setColour (major ? juce::Colour (0xfff0563c) : juce::Colour (0xffd8402e));
        g.drawLine (c.x + sx * tickIn, c.y + cy * tickIn,
                    c.x + sx * tickOut, c.y + cy * tickOut,
                    (major ? 2.2f : 1.8f) * unit);
    }

    // Black cap with the art's red ring + soft top-left sheen.
    g.setColour (juce::Colour (0xff8f1610));
    g.fillEllipse (c.x - capR, c.y - capR, capR * 2.0f, capR * 2.0f);
    const float innerR = capR - 6.0f * unit;
    juce::ColourGradient grad (juce::Colour (0xff3a3438), c.x - innerR * 0.4f, c.y - innerR * 0.5f,
                               juce::Colour (0xff0e0c0e), c.x + innerR * 0.3f, c.y + innerR, false);
    g.setGradientFill (grad);
    g.fillEllipse (c.x - innerR, c.y - innerR, innerR * 2.0f, innerR * 2.0f);
    g.setColour (juce::Colour (0xffc22414));
    g.drawEllipse (c.x - capR, c.y - capR, capR * 2.0f, capR * 2.0f, 1.6f * unit);

    // Pointer: ONE clean straight red line, centre toward rim,
    // same on every knob, angle exactly the value's angle.
    // r6..r36: lowest reach ~25 px, never crosses the value tag.
    juce::Path p;
    const float pw = 4.6f * unit;
    p.addRoundedRectangle (-pw * 0.5f, -36.0f * unit, pw, 30.0f * unit, pw * 0.36f);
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
    face = juce::ImageFileFormat::loadFrom (mixtapeFace, (size_t) mixtapeFaceSize);

    // Auto-size on open: whole face inside his 1280x800 screen
    // with LUNA chrome + dock - nothing cut off, no dragging
    // owed. Resizable afterwards, aspect locked.
    setSize (980, 521);
    setResizable (true, true);
    if (auto* cc = getConstrainer())
        cc->setFixedAspectRatio ((double) faceW / (double) faceH);
    setResizeLimits (640, 340, 1120, 596);

    auto setupKnob = [this] (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setLookAndFeel (&knobLnf);
        addAndMakeVisible (s);
    };
    setupKnob (driveKnob);
    setupKnob (warmthKnob);
    setupKnob (outputKnob);

    addAndMakeVisible (driveTag);
    addAndMakeVisible (warmthTag);
    addAndMakeVisible (outputTag);

    bypassButton.setClickingTogglesState (true);
    bypassButton.setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2a1512));
    bypassButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc22414));
    bypassButton.setColour (juce::TextButton::textColourOffId,  juce::Colour (0xffe08068));
    bypassButton.setColour (juce::TextButton::textColourOnId,   juce::Colour (0xfffff2e2));
    addAndMakeVisible (bypassButton);

    driveAtt   = std::make_unique<SAttach> (proc.apvts, "drive",   driveKnob);
    warmthAtt  = std::make_unique<SAttach> (proc.apvts, "warmth",  warmthKnob);
    outputAtt  = std::make_unique<SAttach> (proc.apvts, "output",  outputKnob);
    bypassAtt  = std::make_unique<BAttach> (proc.apvts, "bypass",  bypassButton);

    updateTags();
    resized();
    startTimerHz (30);
}

GuttaHeatClipEditor::~GuttaHeatClipEditor()
{
    driveKnob.setLookAndFeel (nullptr);
    warmthKnob.setLookAndFeel (nullptr);
    outputKnob.setLookAndFeel (nullptr);
}

void GuttaHeatClipEditor::timerCallback()
{
    updateTags();
    liveIn  = juce::jmax (proc.getInLevel(),  liveIn  * 0.87f);
    liveOut = juce::jmax (proc.getOutLevel(), liveOut * 0.87f);
    flicker += 0.35f;
    repaint();
}

void GuttaHeatClipEditor::updateTags()
{
    driveTag.setText   (formatDb  (proc.apvts.getRawParameterValue ("drive")->load(),  false));
    warmthTag.setText  (formatPct (proc.apvts.getRawParameterValue ("warmth")->load()));
    outputTag.setText  (formatDb  (proc.apvts.getRawParameterValue ("output")->load(), true));
}

//==============================================================================
// Fire over the baked mascot: three readings only (cool / warm /
// fire), driven by the measured distortion ratio, OFF when
// bypassed or silent. The printed flames are his art; the glow
// is the truthful part - calm at working settings like the
// pepper, blazing only when the audio is genuinely destroyed.
void GuttaHeatClipEditor::drawMascotFire (juce::Graphics& g)
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const juce::Rectangle<float> seat ((float) (seats::mascX * W), (float) (seats::mascY * H),
                                       (float) (seats::mascW * W), (float) (seats::mascH * H));
    const bool bypassed = proc.apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    const int zone = bypassed ? 0 : proc.getFireZone();

    if (zone == 0)
    {
        // Idle: slight dim. Bypassed: clearly dimmer, fire off.
        g.setColour (juce::Colour (bypassed ? 0x59000000 : 0x1a000000));
        g.fillRoundedRectangle (seat, 14.0f * (float) (H / (double) faceH));
        return;
    }

    const float heat = zone == 1 ? 0.25f : (zone == 2 ? 0.6f : 1.0f);
    const float wob = 1.0f + 0.06f * std::sin (flicker * (zone == 3 ? 2.2f : 1.0f));
    const auto c = seat.getCentre();
    const float r = seat.getWidth() * (0.52f + 0.30f * heat) * wob;
    juce::ColourGradient glow (juce::Colour ((juce::uint8) 0xff, (juce::uint8) 0x5a, (juce::uint8) 0x18, (juce::uint8) (120.0f * heat)),
                               c.x, c.y,
                               juce::Colour (0x00ff5a18), c.x + r, c.y, true);
    g.setGradientFill (glow);
    g.fillEllipse (c.x - r, c.y - r * 0.82f, r * 2.0f, r * 1.64f);

    if (zone == 3)
    {
        // TERRIBLE: flame tongues licking up around the cassette.
        g.setColour (juce::Colour (0x88ff7a20));
        for (int i = 0; i < 7; ++i)
        {
            const float fx = seat.getX() + seat.getWidth() * (0.08f + 0.14f * (float) i);
            const float fh = seat.getHeight() * (0.20f + 0.10f * std::sin (flicker * 2.0f + (float) i * 1.7f));
            juce::Path flame;
            flame.startNewSubPath (fx - 8.0f, seat.getY() + 30.0f);
            flame.quadraticTo (fx, seat.getY() + 30.0f - fh, fx + 8.0f, seat.getY() + 30.0f);
            flame.closeSubPath();
            g.fillPath (flame);
        }
    }
}

//==============================================================================
// Live transfer curve inside the cassette window, over the
// reels. Everything clipped to the window: no line pops out.
void GuttaHeatClipEditor::drawWindow (juce::Graphics& g)
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const juce::Rectangle<float> plot ((float) (seats::plotX * W), (float) (seats::plotY * H),
                                       (float) (seats::plotW * W), (float) (seats::plotH * H));
    const float sx = (float) (W / (double) faceW);

    juce::Path clipPath;
    clipPath.addRoundedRectangle (plot, 12.0f * (float) (H / (double) faceH));
    g.reduceClipRegion (clipPath);

    // Light wash so the curve reads over the reels; reels, grid,
    // SAT and BIAS stay visible underneath.
    g.setColour (juce::Colour (0x38140806));
    g.fillRoundedRectangle (plot, 12.0f * (float) (H / (double) faceH));

    const float driveDb   = proc.apvts.getRawParameterValue ("drive")->load();
    const float ceilingDb = proc.apvts.getRawParameterValue ("ceiling")->load();
    const float outputDb  = proc.apvts.getRawParameterValue ("output")->load();
    const float warmthPct = proc.apvts.getRawParameterValue ("warmth")->load();
    const float threshLin = juce::Decibels::decibelsToGain (
        GuttaHeatClipProcessor::thresholdDb (ceilingDb, warmthPct));
    const float pad = 10.0f * sx;

    // Unity diagonal reference (faint): where "no bend" would be.
    g.setColour (juce::Colour (0x33f5c66a));
    g.drawLine (plot.getX() + pad, plot.getBottom() - pad,
                plot.getRight() - pad, plot.getY() + pad, 1.0f);

    // The REAL transfer curve (same function the audio settles to)
    juce::Path curve;
    constexpr int steps = 96;
    for (int i = 0; i <= steps; ++i)
    {
        const float inAmp = (float) i / (float) steps;
        const float outAmp = GuttaHeatClipProcessor::transferSampleDb (
            inAmp, driveDb, ceilingDb, outputDb, warmthPct);
        const float px = plot.getX() + pad + inAmp * (plot.getWidth() - 2.0f * pad);
        const float py = plot.getBottom() - pad
                       - juce::jlimit (0.0f, 1.0f, outAmp) * (plot.getHeight() - 2.0f * pad);
        if (i == 0) curve.startNewSubPath (px, py);
        else        curve.lineTo (px, py);
    }
    g.setColour (juce::Colour (0x55ff5a24));
    g.strokePath (curve, juce::PathStrokeType (6.0f * sx, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colour (0xffffb85c));
    g.strokePath (curve, juce::PathStrokeType (2.6f * sx, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Threshold dashed line (where the bend clamps), over curve.
    const float thrY = plot.getBottom() - pad
                     - juce::jlimit (0.0f, 1.0f, threshLin) * (plot.getHeight() - 2.0f * pad);
    g.setColour (juce::Colour (0xccffb27a));
    for (float x = plot.getX(); x < plot.getRight() - 10.0f; x += 10.0f * sx)
        g.drawLine (x, thrY, x + 5.0f * sx, thrY, 1.2f);

    // Standing line: input amp where driven signal hits threshold.
    {
        const float driveLin = juce::Decibels::decibelsToGain (
            GuttaHeatClipProcessor::effectiveDriveDb (driveDb));
        const float thrAmp = juce::jlimit (0.0f, 1.0f, threshLin / juce::jmax (0.001f, driveLin));
        const float tx = plot.getX() + pad + thrAmp * (plot.getWidth() - 2.0f * pad);
        g.setColour (juce::Colour (0x99f5c66a));
        for (float y = plot.getY() + 4.0f; y < plot.getBottom() - 8.0f; y += 10.0f * sx)
            g.drawLine (tx, y, tx, y + 5.0f * sx, 1.2f);
    }

    // LIVE DOT: signal right now, riding the curve.
    if (liveIn > 0.001f)
    {
        const float dx = plot.getX() + pad
            + juce::jlimit (0.0f, 1.0f, liveIn) * (plot.getWidth() - 2.0f * pad);
        const float dy = plot.getBottom() - pad
            - juce::jlimit (0.0f, 1.0f, liveOut) * (plot.getHeight() - 2.0f * pad);
        const float r = 5.5f * sx;
        g.setColour (juce::Colour (0x66ff5a24));
        g.fillEllipse (dx - r * 1.9f, dy - r * 1.9f, r * 3.8f, r * 3.8f);
        g.setColour (juce::Colour (0xffffe2b0));
        g.fillEllipse (dx - r, dy - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colour (0xffc22414));
        g.drawEllipse (dx - r, dy - r, r * 2.0f, r * 2.0f, 1.4f);
    }

    // SAT / BIAS values beside their printed labels (truthful:
    // SAT = DRIVE share, BIAS = WARMTH). Printed SAT sits
    // bottom-left of the window, BIAS right - values follow.
    const float labelH = (float) (20.0 / 672.0 * H);
    g.setFont (juce::FontOptions (labelH, juce::Font::bold));
    g.setColour (juce::Colour (0xfff5c66a));
    g.drawText (juce::String (satPercent (driveDb)) + "%",
                juce::Rectangle<float> (plot.getX() + 6.0f * sx,
                                        plot.getBottom() - 34.0f * sx, 64.0f * sx, labelH),
                juce::Justification::left, false);
    g.drawText (juce::String (juce::roundToInt (warmthPct)) + "%",
                juce::Rectangle<float> (plot.getRight() - 70.0f * sx,
                                        plot.getY() + 82.0f * sx, 64.0f * sx, labelH),
                juce::Justification::left, false);
}

void GuttaHeatClipEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff14090a));
    if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
    { juce::Graphics::ScopedSaveState ss (g); drawWindow (g); }
    drawMascotFire (g);
}

void GuttaHeatClipEditor::resized()
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const int kw = (int) (seats::knobW * W), kh = (int) (seats::knobH * H);

    auto seatKnob = [&] (juce::Slider& s, double cx)
    {
        s.setBounds ((int) (cx * W) - kw / 2, (int) (seats::knobCy * H) - kh / 2, kw, kh);
    };
    seatKnob (driveKnob,  seats::driveCx);
    seatKnob (warmthKnob, seats::warmthCx);
    seatKnob (outputKnob, seats::outCx);

    const int tw = (int) (seats::tagW * W), th = (int) (seats::tagH * H);
    const int tdy = (int) (seats::tagDy * H);
    driveTag.setBounds  ((int) (seats::driveCx  * W) - tw / 2, (int) (seats::knobCy * H) + tdy, tw, th);
    warmthTag.setBounds ((int) (seats::warmthCx * W) - tw / 2, (int) (seats::knobCy * H) + tdy, tw, th);
    outputTag.setBounds ((int) (seats::outCx    * W) - tw / 2, (int) (seats::knobCy * H) + tdy, tw, th);

    bypassButton.setBounds ((int) (seats::bypX * W), (int) (seats::bypY * H),
                            (int) (seats::bypW * W), (int) (seats::bypH * H));
}
