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
GuttaHeatClipEditor::GuttaHeatClipEditor (GuttaHeatClipProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    face = juce::ImageFileFormat::loadFrom (mixtapeFace, (size_t) mixtapeFaceSize);

    // Auto-size on open (see header): 760x404 default, whole
    // face + labels inside the LUNA window area on 1280x800.
    // Resizable afterwards, aspect locked, limits keep it
    // legible and on screen.
    setSize (defaultW, defaultH);
    setResizable (true, true);
    if (auto* cc = getConstrainer())
        cc->setFixedAspectRatio ((double) faceW / (double) faceH);
    setResizeLimits (minW, minH, maxW, maxH);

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

    bypassButton.setClickingTogglesState (true);
    bypassButton.setLookAndFeel (&knobLnf);
    bypassButton.setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2a1512));
    bypassButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc22414));
    bypassButton.setColour (juce::TextButton::textColourOffId,  juce::Colour (0xffe08068));
    bypassButton.setColour (juce::TextButton::textColourOnId,   juce::Colour (0xfffff2e2));
    addAndMakeVisible (bypassButton);

    driveAtt   = std::make_unique<SAttach> (proc.apvts, "drive",   driveKnob);
    warmthAtt  = std::make_unique<SAttach> (proc.apvts, "warmth",  warmthKnob);
    outputAtt  = std::make_unique<SAttach> (proc.apvts, "output",  outputKnob);
    bypassAtt  = std::make_unique<BAttach> (proc.apvts, "bypass",  bypassButton);

    resized();
    startTimerHz (30);
}

GuttaHeatClipEditor::~GuttaHeatClipEditor()
{
    driveKnob.setLookAndFeel (nullptr);
    warmthKnob.setLookAndFeel (nullptr);
    outputKnob.setLookAndFeel (nullptr);
    bypassButton.setLookAndFeel (nullptr);
}

void GuttaHeatClipEditor::timerCallback()
{
    liveIn  = juce::jmax (proc.getInLevel(),  liveIn  * 0.87f);
    liveOut = juce::jmax (proc.getOutLevel(), liveOut * 0.87f);
    flicker += 0.35f;
    repaint();
}


//==============================================================================
// MIXTAPE FACES (Gutta 2026-12-11, pepper face photos): the
// mascot FACE reacts like the pepper ladder, five states from
// the measured distortion activity (processor faceState):
//   1 COOL grin = his baked art, flames dimmed down
//   2 OH                   3 TEETH CLENCHED, eyes squeezed
//   4 WORRIED / SIDE-EYE   5 FIRE / TERRIBLE, angry yell
// NO flames around the head except state 5 (his order; the
// baked printed flames are dimmed + the mascot silhouette
// redrawn from his own artwork so the body/crown stay bright
// while the flames go down). NO tape unravel (rejected: too
// much, covers the knobs). Bypassed/silent = cool, dimmer.
// All drawing in plate coordinates (1264x672), scaled.
void GuttaHeatClipEditor::drawMascotFace (juce::Graphics& g)
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const bool bypassed = proc.apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    const int state = bypassed ? 1 : juce::jlimit (1, 5, proc.getFaceState());

    juce::Graphics::ScopedSaveState ss (g);
    g.addTransform (juce::AffineTransform::scale ((float) (W / (double) faceW),
                                                  (float) (H / (double) faceH)));

    // Mascot silhouette (measured off the plate): crown, body,
    // arms/fists, legs/feet. Used to redraw his artwork bright
    // over the dimmed flames, and for the heat wash.
    juce::Path silhouette;
    silhouette.addRoundedRectangle (200.0f, 203.0f, 117.0f, 85.0f, 10.0f); // body
    {
        juce::Path crown;
        crown.startNewSubPath (222.0f, 208.0f);
        crown.lineTo (224.0f, 184.0f); crown.lineTo (238.0f, 198.0f);
        crown.lineTo (252.0f, 174.0f); crown.lineTo (264.0f, 196.0f);
        crown.lineTo (280.0f, 184.0f); crown.lineTo (284.0f, 208.0f);
        crown.closeSubPath();
        silhouette.addPath (crown);
    }
    silhouette.addEllipse (219.0f, 177.0f, 11.0f, 11.0f);  // crown balls
    silhouette.addEllipse (247.0f, 165.0f, 11.0f, 11.0f);
    silhouette.addEllipse (277.0f, 177.0f, 11.0f, 11.0f);
    silhouette.addEllipse (178.0f, 258.0f, 30.0f, 30.0f);  // left fist
    silhouette.addEllipse (313.0f, 219.0f, 32.0f, 32.0f);  // right fist
    silhouette.addEllipse (220.0f, 292.0f, 34.0f, 20.0f);  // feet
    silhouette.addEllipse (274.0f, 290.0f, 36.0f, 20.0f);
    silhouette.addRectangle (228.0f, 278.0f, 15.0f, 20.0f); // legs
    silhouette.addRectangle (284.0f, 278.0f, 15.0f, 20.0f);
    {   // arms as tight polygons (wide ellipses redrew flames)
        juce::Path armL, armR;
        armL.startNewSubPath (184.0f, 254.0f); armL.lineTo (204.0f, 240.0f);
        armL.lineTo (212.0f, 252.0f); armL.lineTo (194.0f, 266.0f);
        armL.closeSubPath();
        armR.startNewSubPath (302.0f, 242.0f); armR.lineTo (318.0f, 234.0f);
        armR.lineTo (321.0f, 248.0f); armR.lineTo (305.0f, 255.0f);
        armR.closeSubPath();
        silhouette.addPath (armL);
        silhouette.addPath (armR);
    }

    if (state < 5)
    {
        // Flames DOWN: radial dark wash over the mascot seat
        // (strongest at the body, fading out so no rectangle
        // edge shows), then his silhouette redrawn at full
        // colour from the plate. Cool dim at idle/right;
        // bypassed redraws dimmer = off.
        const juce::Point<float> c (258.0f, 238.0f);
        const float r = 142.0f;
        juce::ColourGradient dim (juce::Colour (0xe6080810), c.x, c.y,
                                  juce::Colour (0x00080810), c.x + r, c.y, true);
        dim.addColour (0.55, juce::Colour (0xdc080810));
        dim.addColour (0.80, juce::Colour (0x90080810));
        g.setGradientFill (dim);
        g.fillEllipse (c.x - r, c.y - r * 0.86f, r * 2.0f, r * 1.72f);
        if (face.isValid())
        {
            juce::Graphics::ScopedSaveState ss2 (g);
            g.reduceClipRegion (silhouette);
            g.setOpacity (bypassed ? 0.45f : 1.0f);
            g.drawImage (face, juce::Rectangle<float> (0.0f, 0.0f, (float) faceW, (float) faceH),
                         juce::RectanglePlacement::stretchToFit);
            g.setOpacity (1.0f);
        }
        // Heat wash on the body only (no flames) as it climbs.
        if (state >= 3 && ! bypassed)
        {
            juce::Graphics::ScopedSaveState ss3 (g);
            g.reduceClipRegion (silhouette);
            g.setColour (juce::Colour (state == 3 ? 0x14ff5a18 : 0x24ff5a18));
            g.fillRect (juce::Rectangle<float> (160.0f, 150.0f, 200.0f, 175.0f));
        }
    }
    else
    {
        // TERRIBLE: baked flames at full colour + live glow.
        const float wob = 1.0f + 0.06f * std::sin (flicker * 2.2f);
        const juce::Point<float> c (258.0f, 238.0f);
        const float r = 104.0f * wob;
        juce::ColourGradient glow (juce::Colour (0x78ff5a18), c.x, c.y,
                                   juce::Colour (0x00ff5a18), c.x + r, c.y, true);
        g.setGradientFill (glow);
        g.fillEllipse (c.x - r, c.y - r * 0.82f, r * 2.0f, r * 1.64f);
    }

    if (state == 1)
        return; // cool grin = baked art, untouched

    // ---- Face overlay on the cassette label (states 2-5) ----
    // Repaint the label in its own stripe colours first so no
    // baked brow/eye/mouth ghosts through, then draw the
    // state's eyes/brows/mouth in the art's cartoon linework.
    const juce::Colour ink (0xff1a0f0c);
    juce::Path label;
    label.startNewSubPath (214.0f, 219.0f);
    label.lineTo (303.0f, 212.0f);
    label.quadraticTo (309.0f, 212.0f, 309.0f, 220.0f);
    label.lineTo (309.0f, 254.0f);
    label.quadraticTo (309.0f, 260.0f, 302.0f, 260.0f);
    label.lineTo (217.0f, 263.0f);
    label.quadraticTo (211.0f, 263.0f, 211.0f, 256.0f);
    label.lineTo (211.0f, 226.0f);
    label.quadraticTo (211.0f, 220.0f, 214.0f, 219.0f);
    label.closeSubPath();
    {
        juce::Graphics::ScopedSaveState ss4 (g);
        g.reduceClipRegion (label);
        g.setColour (juce::Colour (0xfff0dbb6)); // cream band
        g.fillRect (juce::Rectangle<float> (205.0f, 205.0f, 112.0f, 25.0f));
        g.setColour (juce::Colour (0xffd8402a)); // red stripe
        g.fillRect (juce::Rectangle<float> (205.0f, 230.0f, 112.0f, 19.0f));
        g.setColour (juce::Colour (0xffeed6ae)); // cream band
        g.fillRect (juce::Rectangle<float> (205.0f, 249.0f, 112.0f, 18.0f));
        // Baked-in shading so the repaint sits in the art.
        juce::ColourGradient shade (juce::Colour (0x18ffffff), 260.0f, 212.0f,
                                    juce::Colour (0x22000000), 260.0f, 264.0f, false);
        g.setGradientFill (shade);
        g.fillRect (juce::Rectangle<float> (205.0f, 205.0f, 112.0f, 62.0f));
    }
    g.setColour (juce::Colour (0x662a140c));
    g.strokePath (label, juce::PathStrokeType (1.6f));

    auto brow = [&] (float x1, float y1, float x2, float y2, float w)
    {
        juce::Path b;
        b.startNewSubPath (x1, y1);
        b.quadraticTo ((x1 + x2) * 0.5f, juce::jmin (y1, y2) - 3.0f, x2, y2);
        g.setColour (ink);
        g.strokePath (b, juce::PathStrokeType (w, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    };
    auto eye = [&] (float cx, float cy, float w, float h, float pdx, float pdy, float pr)
    {
        g.setColour (juce::Colour (0xfffff8ec));
        g.fillEllipse (cx - w * 0.5f, cy - h * 0.5f, w, h);
        g.setColour (ink);
        g.drawEllipse (cx - w * 0.5f, cy - h * 0.5f, w, h, 2.6f);
        g.fillEllipse (cx + pdx - pr, cy + pdy - pr, pr * 2.0f, pr * 2.0f);
        g.setColour (juce::Colour (0xffffffff));
        g.fillEllipse (cx + pdx - pr * 0.35f, cy + pdy - pr * 0.75f, pr * 0.7f, pr * 0.7f);
    };
    auto teeth = [&] (float x, float y, float w, float h)
    {
        juce::Path m;
        m.addRoundedRectangle (x, y, w, h, h * 0.38f);
        g.setColour (juce::Colour (0xfffff6e8));
        g.fillPath (m);
        g.setColour (ink);
        g.strokePath (m, juce::PathStrokeType (2.8f));
        for (float tx = x + w / 5.0f; tx < x + w - 2.0f; tx += w / 5.0f)
            g.drawLine (tx, y + 1.5f, tx, y + h - 1.5f, 1.6f);
        g.drawLine (x + 2.0f, y + h * 0.5f, x + w - 2.0f, y + h * 0.5f, 1.6f);
    };

    if (state == 2)
    {
        // OH: brows up, eyes wide looking up, round "oh"
        // mouth (pepper cool finger-up o-mouth, warming up).
        brow (221.0f, 222.0f, 249.0f, 218.0f, 5.0f);
        brow (271.0f, 218.0f, 299.0f, 222.0f, 5.0f);
        eye (236.0f, 238.0f, 25.0f, 22.0f, 2.0f, -3.0f, 5.2f);
        eye (284.0f, 238.0f, 25.0f, 22.0f, 2.0f, -3.0f, 5.2f);
        g.setColour (juce::Colour (0xff5a140c));
        g.fillEllipse (253.0f, 246.0f, 14.0f, 15.0f);
        g.setColour (ink);
        g.drawEllipse (253.0f, 246.0f, 14.0f, 15.0f, 2.6f);
        g.setColour (juce::Colour (0xffc23a2a));
        g.fillEllipse (256.5f, 255.0f, 7.0f, 4.5f);
    }
    else if (state == 3)
    {
        // TEETH CLENCHED, eyes squeezed shut (pepper photo 2).
        brow (220.0f, 221.0f, 250.0f, 231.0f, 6.0f);
        brow (300.0f, 221.0f, 270.0f, 231.0f, 6.0f);
        for (float cx : { 236.0f, 284.0f })
        {
            juce::Path lid;
            lid.startNewSubPath (cx - 13.0f, 238.0f);
            lid.quadraticTo (cx, 248.0f, cx + 13.0f, 238.0f);
            g.setColour (ink);
            g.strokePath (lid, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
            g.drawLine (cx - 10.0f, 243.0f, cx - 13.0f, 248.0f, 2.6f);
            g.drawLine (cx + 10.0f, 243.0f, cx + 13.0f, 248.0f, 2.6f);
        }
        teeth (229.0f, 246.0f, 62.0f, 15.0f);
    }
    else if (state == 4)
    {
        // WORRIED / SIDE-EYE: brows up in the middle, wide
        // eyes cut to the side, grimace (pepper worried +
        // side-eye smirk photos).
        brow (221.0f, 229.0f, 248.0f, 216.0f, 5.5f);
        brow (299.0f, 229.0f, 272.0f, 216.0f, 5.5f);
        eye (236.0f, 240.0f, 26.0f, 24.0f, 6.0f, -2.0f, 4.2f);
        eye (284.0f, 240.0f, 26.0f, 24.0f, 6.0f, -2.0f, 4.2f);
        teeth (235.0f, 249.0f, 50.0f, 13.0f);
    }
    else // state == 5
    {
        // FIRE / TERRIBLE: steep angry brows, narrowed eyes,
        // open yell (pepper photo 4, on fire).
        brow (219.0f, 219.0f, 252.0f, 234.0f, 7.0f);
        brow (301.0f, 219.0f, 268.0f, 234.0f, 7.0f);
        eye (236.0f, 241.0f, 24.0f, 16.0f, 0.0f, 1.0f, 4.6f);
        eye (284.0f, 241.0f, 24.0f, 16.0f, 0.0f, 1.0f, 4.6f);
        juce::Path mouth;
        mouth.addRoundedRectangle (237.0f, 244.0f, 46.0f, 20.0f, 8.0f);
        g.setColour (juce::Colour (0xff4a0d08));
        g.fillPath (mouth);
        {
            juce::Graphics::ScopedSaveState ss5 (g);
            g.reduceClipRegion (mouth);
            g.setColour (juce::Colour (0xfffff6e8)); // top teeth
            g.fillRect (juce::Rectangle<float> (237.0f, 244.0f, 46.0f, 6.0f));
            g.setColour (juce::Colour (0xffc23a2a)); // tongue
            g.fillEllipse (248.0f, 255.0f, 24.0f, 10.0f);
        }
        g.setColour (ink);
        g.strokePath (mouth, juce::PathStrokeType (3.0f));

        // Flame tongues around the head/body (top state only),
        // licking up the sides and over the crown, never over
        // the face itself.
        for (int i = 0; i < 9; ++i)
        {
            const float fx = 182.0f + 19.0f * (float) i;
            const float baseY = (i == 0 || i == 8) ? 262.0f : 196.0f;
            const float fh = 26.0f + 12.0f * std::sin (flicker * 2.0f + (float) i * 1.7f)
                           + ((i % 2) ? 10.0f : 0.0f);
            juce::Path flame;
            flame.startNewSubPath (fx - 9.0f, baseY);
            flame.quadraticTo (fx - 3.0f, baseY - fh * 0.6f, fx + 2.0f, baseY - fh);
            flame.quadraticTo (fx + 8.0f, baseY - fh * 0.55f, fx + 9.0f, baseY);
            flame.closeSubPath();
            g.setColour (juce::Colour (0x99ff7a20));
            g.fillPath (flame);
            g.setColour (juce::Colour (0x77ffc23a));
            juce::Path inner;
            inner.startNewSubPath (fx - 4.5f, baseY);
            inner.quadraticTo (fx, baseY - fh * 0.55f, fx + 4.5f, baseY);
            inner.closeSubPath();
            g.fillPath (inner);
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
    const float warmthPct = GuttaHeatClipProcessor::warmthPctFromDb (proc.apvts.getRawParameterValue ("warmth")->load());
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

}

// KNOB NUMBERS INSIDE THE TAPE SCREEN (Gutta: "I want them
// numbers inside the tape screen, just like the pepper";
// oval lights under the knobs are gone). Top frame strip of
// the cassette window: DRIVE | WARMTH | OUT, dark backing,
// amber text. Printed SAT/BIAS labels stay (his design);
// no % values. Drawn outside the plot clip so it can't be
// clipped away or cover the curve/threshold dash.
void GuttaHeatClipEditor::drawReadouts (juce::Graphics& g)
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const juce::Rectangle<float> plot ((float) (seats::plotX * W), (float) (seats::plotY * H),
                                       (float) (seats::plotW * W), (float) (seats::plotH * H));
    const float sx = (float) (W / (double) faceW);
    const float stripH = 24.0f * sx;
    const juce::Rectangle<float> strip (plot.getX() + 6.0f * sx, plot.getY() - 25.0f * sx,
                                        plot.getWidth() - 12.0f * sx, stripH);
    g.setColour (juce::Colour (0xd8140806));
    g.fillRoundedRectangle (strip, 6.0f * sx);
    g.setFont (juce::FontOptions (juce::jmax (9.0f, 21.0f * sx), juce::Font::bold));
    g.setColour (juce::Colour (0xffffc46a));
    const float third = strip.getWidth() / 3.0f;
    for (int i = 0; i < 3; ++i)
        g.drawText (getReadoutText (i),
                    juce::Rectangle<float> (strip.getX() + third * (float) i, strip.getY(),
                                            third, stripH),
                    juce::Justification::centred, false);
}

// A host/session may restore an oversized editor (the old
// 980x521 default, or bigger) after construction, ignoring
// setSize in the constructor. On first show, clamp anything
// outside the legible/on-screen limits back inside, aspect
// preserved. Later resizes are Gutta's option and untouched.
void GuttaHeatClipEditor::clampOversizedOnOpen()
{
    if (openSizeChecked || ! isVisible())
        return;
    openSizeChecked = true;
    const double scale = juce::jmin ((double) maxW / (double) juce::jmax (1, getWidth()),
                                     (double) maxH / (double) juce::jmax (1, getHeight()));
    if (scale < 1.0)
        setSize (juce::jmax (minW, (int) (getWidth() * scale)),
                 juce::jmax (minH, (int) (getHeight() * scale)));
    else if (getWidth() < minW || getHeight() < minH)
        setSize (juce::jmax (minW, getWidth()), juce::jmax (minH, getHeight()));
}

void GuttaHeatClipEditor::visibilityChanged() { clampOversizedOnOpen(); }
void GuttaHeatClipEditor::parentHierarchyChanged() { clampOversizedOnOpen(); }

void GuttaHeatClipEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff14090a));
    if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
    { juce::Graphics::ScopedSaveState ss (g); drawWindow (g); }
    drawReadouts (g);
    drawMascotFace (g);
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


    bypassButton.setBounds ((int) (seats::bypX * W), (int) (seats::bypY * H),
                            (int) (seats::bypW * W), (int) (seats::bypH * H));
}
