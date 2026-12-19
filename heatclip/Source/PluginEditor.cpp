#include "PluginEditor.h"
#include "FaceData.h"
#include "MascotData.h"
#include <cmath>
#include <vector>

//==============================================================================
// Seat map, measured off the approved MIXTAPE artwork (plate
// 1264x672, image crop (40,40)-(1304,712)). Fractions of editor
// size so the face scales.
//   knob centres (plate px): DRIVE (448,572) WARMTH (626,572)
//   OUT (804,572) - the PRINTED knobs' centres; printed tick
//   rings erased from the plate, live knobs seat exactly there.
//   cassette window interior: (408,278)-(858,500); live plot
//   inside it, SAT printed bottom-left, BIAS right.
//   v1.0.4 WALKING MAN (Gutta 2026-12-18): the crowned
//   cassette man is OFF the speaker/top of the radio. He
//   stands on the knob-row floor left of DRIVE/WARMTH/OUT,
//   walks to whichever knob is dragged, turns it with you,
//   lights up while working, and his mood face shows when
//   the setting is not right. Same panels, same DSP.
// Burnt tape-out amount: 0 until WARMTH (2nd knob) passes
// -28 dB (spiral territory), full burnt by pepper's measured
// end -51.8 dB, stays burnt to the -60 stop.
static float burntAmount (float warmthDb)
{
    return juce::jlimit (0.0f, 1.0f, (-28.0f - warmthDb) / 23.8f);
}

//==============================================================================
// v1.0.1 BACKGROUND (Gutta: boombox same red/black, background
// all black, red screws, black/red music notes in the
// background blink/dance with the beat, lights react to each
// face, each face its own mood/tone flash, faces change but
// do NOT blink). All of it lives in the black band inside the
// handle (plate x344-1136, y54-152) plus four corner screws,
// so knobs/numbers/mascot/header are never covered.
namespace bgfx
{
    struct Mood { juce::Colour colour; float speed, base, flash; };
    // One mood/tone per face: 1 cool calm deep-red on-time,
    // then brighter/hotter/faster through 5 angry, 6 burnt
    // ember. Speed multiplies the read tempo (off = faster).
    inline const Mood& moodForFace (int face)
    {
        static const Mood moods[6] = {
            { juce::Colour (0xffc22414), 1.00f, 0.35f, 0.35f }, // 1 cool
            { juce::Colour (0xffe0341e), 1.15f, 0.45f, 0.50f }, // 2 smirk
            { juce::Colour (0xffff5a24), 1.35f, 0.55f, 0.65f }, // 3 OH
            { juce::Colour (0xffff7a1e), 1.60f, 0.65f, 0.80f }, // 4 grin
            { juce::Colour (0xffff2a1a), 2.00f, 0.75f, 1.00f }, // 5 angry
            { juce::Colour (0xffff6a1e), 2.30f, 0.60f, 0.90f }, // 6 burnt
        };
        return moods[juce::jlimit (1, 6, face) - 1];
    }

    // Red screw: red cap, darker rim, one slot, tiny highlight.
    inline void drawScrew (juce::Graphics& g, juce::Point<float> c,
                           float r, float slotAngle)
    {
        g.setColour (juce::Colour (0xff5c0d08));
        g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
        juce::ColourGradient grad (juce::Colour (0xffff4a3a), c.x - r * 0.5f, c.y - r * 0.6f,
                                   juce::Colour (0xff8f1610), c.x + r * 0.4f, c.y + r, false);
        g.setGradientFill (grad);
        g.fillEllipse (c.x - r * 0.86f, c.y - r * 0.86f, r * 1.72f, r * 1.72f);
        const float dx = std::cos (slotAngle) * r * 0.62f;
        const float dy = std::sin (slotAngle) * r * 0.62f;
        g.setColour (juce::Colour (0xff2a0503));
        g.drawLine (c.x - dx, c.y - dy, c.x + dx, c.y + dy, r * 0.30f);
        g.setColour (juce::Colour (0x66ffffff));
        g.fillEllipse (c.x - r * 0.48f, c.y - r * 0.58f, r * 0.34f, r * 0.22f);
    }

    // Vector music note (no font/emoji dependency): tilted
    // head, stem, flag; doubleNote = beamed pair. Black notes
    // get a red rim so they read on the all-black background;
    // red notes get a dark rim. Alpha is the blink.
    inline void drawNote (juce::Graphics& g, juce::Point<float> c, float size,
                          juce::Colour colour, float alpha, float tilt,
                          bool doubleNote, bool blackNote)
    {
        const auto fill = blackNote ? juce::Colour (0xff0a0a0a) : colour;
        const auto rim  = blackNote ? colour : juce::Colour (0xff2a0503);
        auto head = [&] (juce::Point<float> h)
        {
            juce::Path p;
            p.addEllipse (-size * 0.30f, -size * 0.21f, size * 0.60f, size * 0.42f);
            const auto t = juce::AffineTransform::rotation (-0.32f + tilt)
                               .translated (h.x, h.y);
            g.setColour (fill.withAlpha (alpha));
            g.fillPath (p, t);
            g.setColour (rim.withAlpha (juce::jmin (1.0f, alpha + 0.25f)));
            g.strokePath (p, juce::PathStrokeType (juce::jmax (1.2f, size * 0.055f)), t);
        };
        const float stemTop = c.y - size * 0.95f;
        const float stemX = c.x + size * 0.27f;
        g.setColour (fill.withAlpha (alpha));
        g.drawLine (stemX, c.y - size * 0.05f, stemX, stemTop,
                    juce::jmax (2.0f, size * 0.11f));
        g.setColour (rim.withAlpha (juce::jmin (1.0f, alpha + 0.25f)));
        g.drawLine (stemX, c.y - size * 0.05f, stemX, stemTop,
                    juce::jmax (1.0f, size * 0.045f));
        if (doubleNote)
        {
            const float x2 = c.x + size * 0.92f;
            g.setColour (fill.withAlpha (alpha));
            g.drawLine (x2, c.y - size * 0.18f, x2, stemTop - size * 0.10f,
                        juce::jmax (2.0f, size * 0.11f));
            juce::Path beam;
            beam.addQuadrilateral (stemX, stemTop, x2 + size * 0.05f, stemTop - size * 0.10f,
                                   x2 + size * 0.05f, stemTop + size * 0.16f,
                                   stemX, stemTop + size * 0.26f);
            g.fillPath (beam);
            g.setColour (rim.withAlpha (juce::jmin (1.0f, alpha + 0.25f)));
            g.strokePath (beam, juce::PathStrokeType (juce::jmax (1.0f, size * 0.04f)));
            head ({ x2 - size * 0.27f, c.y - size * 0.13f });
        }
        else
        {
            juce::Path flag;
            flag.startNewSubPath (stemX, stemTop);
            flag.quadraticTo (stemX + size * 0.42f, stemTop + size * 0.10f,
                              stemX + size * 0.34f, stemTop + size * 0.52f);
            flag.quadraticTo (stemX + size * 0.16f, stemTop + size * 0.30f,
                              stemX, stemTop + size * 0.34f);
            flag.closeSubPath();
            g.setColour (fill.withAlpha (alpha));
            g.fillPath (flag);
            g.setColour (rim.withAlpha (juce::jmin (1.0f, alpha + 0.25f)));
            g.strokePath (flag, juce::PathStrokeType (juce::jmax (1.0f, size * 0.04f)));
        }
        head (c);
    }
}


// ---- Unraveled cassette tape (Gutta grade 2026-12-11: "F -
// Tape"; his panel 5): REAL ribbon, not stroked arcs. Each
// strand is a filled ribbon whose width twists narrow/wide
// along its length (tape turning edge-on), dark brown/black
// body, one scorched edge, a broken sheen where the flat of
// the tape catches light, soft shadow under. Strands cross
// over/under each other in a loose messy pile.
namespace tape
{
    struct Strand
    {
        std::vector<juce::Point<float>> pts; // centreline control pts
        float width;      // full ribbon width, plate px
        float twistFreq;  // twists along the strand
        float twistPhase;
        float at;         // burn amount where it appears
        juce::Colour body;
    };

    inline std::vector<juce::Point<float>> sample (const std::vector<juce::Point<float>>& c)
    {
        std::vector<juce::Point<float>> out;
        if (c.size() < 2) return out;
        auto at = [&] (int i) { return c[(size_t) juce::jlimit (0, (int) c.size() - 1, i)]; };
        for (int i = 0; i + 1 < (int) c.size(); ++i)
        {
            const auto p0 = at (i - 1), p1 = at (i), p2 = at (i + 1), p3 = at (i + 2);
            const float segLen = p1.getDistanceFrom (p2);
            const int steps = juce::jmax (4, (int) (segLen / 5.0f));
            for (int j = 0; j < steps; ++j)
            {
                const float t = (float) j / (float) steps, t2 = t * t, t3 = t2 * t;
                out.push_back ({
                    0.5f * ((2.0f * p1.x) + (-p0.x + p2.x) * t
                          + (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * t2
                          + (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * t3),
                    0.5f * ((2.0f * p1.y) + (-p0.y + p2.y) * t
                          + (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * t2
                          + (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * t3) });
            }
        }
        out.push_back (c.back());
        return out;
    }

    inline void drawStrand (juce::Graphics& g, const Strand& st, float alpha, float scale)
    {
        const auto pts = sample (st.pts);
        if (pts.size() < 3 || alpha <= 0.0f) return;
        const int n = (int) pts.size();
        std::vector<juce::Point<float>> left ((size_t) n), right ((size_t) n), sheen ((size_t) n);
        std::vector<float> face ((size_t) n); // 1 = flat to viewer, 0 = edge-on
        float dist = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            if (i > 0) dist += pts[(size_t) i].getDistanceFrom (pts[(size_t) i - 1]);
            const auto a = pts[(size_t) juce::jmax (0, i - 1)];
            const auto b = pts[(size_t) juce::jmin (n - 1, i + 1)];
            auto tang = b - a;
            const float len = juce::jmax (0.001f, tang.getDistanceFromOrigin());
            tang = tang / len;
            const juce::Point<float> norm (-tang.y, tang.x);
            // Twist: ribbon rolls over, width breathes to a
            // sliver where it turns edge-on.
            const float tw = std::sin (dist * 0.045f * st.twistFreq + st.twistPhase);
            face[(size_t) i] = std::abs (tw);
            const float half = st.width * scale * 0.5f * (0.16f + 0.84f * face[(size_t) i]);
            left[(size_t) i]  = pts[(size_t) i] + norm * half;
            right[(size_t) i] = pts[(size_t) i] - norm * half;
            sheen[(size_t) i] = pts[(size_t) i] + norm * (half * 0.45f);
        }
        auto ribbonPath = [&] (float dy)
        {
            juce::Path path;
            path.startNewSubPath (left[0].x, left[0].y + dy);
            for (int i = 1; i < n; ++i) path.lineTo (left[(size_t) i].x, left[(size_t) i].y + dy);
            for (int i = n - 1; i >= 0; --i) path.lineTo (right[(size_t) i].x, right[(size_t) i].y + dy);
            path.closeSubPath();
            return path;
        };
        // Shadow, body, scorched edge, broken sheen.
        g.setColour (juce::Colour (0xff000000).withAlpha (0.38f * alpha));
        g.fillPath (ribbonPath (2.2f * scale));
        g.setColour (st.body.withAlpha (alpha));
        g.fillPath (ribbonPath (0.0f));
        juce::Path edge;
        edge.startNewSubPath (left[0]);
        for (int i = 1; i < n; ++i) edge.lineTo (left[(size_t) i]);
        g.setColour (juce::Colour (0xff120702).withAlpha (0.8f * alpha));
        g.strokePath (edge, juce::PathStrokeType (1.1f * scale, juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
        for (int i = 1; i < n; ++i)
        {
            if (face[(size_t) i] < 0.55f) continue; // sheen only on the flat
            g.setColour (juce::Colour (0xffc98d4e).withAlpha (0.42f * alpha * face[(size_t) i]));
            g.drawLine (sheen[(size_t) i - 1].x, sheen[(size_t) i - 1].y,
                        sheen[(size_t) i].x, sheen[(size_t) i].y, 2.4f * scale);
        }
    }

    inline void drawPile (juce::Graphics& g, const std::vector<Strand>& strands,
                          float burn, float scale)
    {
        for (const auto& st : strands)
        {
            if (burn <= st.at) continue;
            drawStrand (g, st, juce::jmin (1.0f, (burn - st.at) * 3.5f), scale);
        }
    }
}

namespace seats
{
    constexpr double knobW = 140.0 / 1264.0, knobH = 140.0 / 672.0;
    constexpr double driveCx = 448.0 / 1264.0, warmthCx = 626.0 / 1264.0, outCx = 804.0 / 1264.0;
    constexpr double knobCy = 572.0 / 672.0;

    // Live plot INSIDE the cassette window frame.
    constexpr double plotX = 428.0 / 1264.0, plotY = 304.0 / 672.0;
    constexpr double plotW = 410.0 / 1264.0, plotH = 172.0 / 672.0;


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
    : AudioProcessorEditor (&p), proc (p), manOverlay (*this)
{
    face = juce::ImageFileFormat::loadFrom (mixtapeFace, (size_t) mixtapeFaceSize);
    mascotPanels[0] = juce::ImageFileFormat::loadFrom (mascotPanel1, (size_t) mascotPanel1Size);
    mascotPanels[1] = juce::ImageFileFormat::loadFrom (mascotPanel2, (size_t) mascotPanel2Size);
    mascotPanels[2] = juce::ImageFileFormat::loadFrom (mascotPanel3, (size_t) mascotPanel3Size);
    mascotPanels[3] = juce::ImageFileFormat::loadFrom (mascotPanel4, (size_t) mascotPanel4Size);
    mascotPanels[4] = juce::ImageFileFormat::loadFrom (mascotPanel5, (size_t) mascotPanel5Size);
    mascotPanels[5] = juce::ImageFileFormat::loadFrom (mascotPanel6, (size_t) mascotPanel6Size);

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
    driveKnob.addListener (this);
    warmthKnob.addListener (this);
    outputKnob.addListener (this);
    addAndMakeVisible (manOverlay);
    // Child z-order only (man in front of knobs). No
    // always-on-top flag: the host owns the plugin window.
    manOverlay.toFront (false);

    // No bypass button on the face (Gutta 2026-12-11: pepper
    // has none). Host bypass + the session parameter still work.

    driveAtt   = std::make_unique<SAttach> (proc.apvts, "drive",   driveKnob);
    warmthAtt  = std::make_unique<SAttach> (proc.apvts, "warmth",  warmthKnob);
    outputAtt  = std::make_unique<SAttach> (proc.apvts, "output",  outputKnob);

    resized();
    // Do not start the animation timer in the ctor: a host may
    // create the editor hidden (song switch / session restore).
    // visibilityChanged/parentHierarchyChanged start it on show.
    wasShowing = isShowing();
    if (wasShowing)
        startTimerHz (idlePollHz);
}

GuttaHeatClipEditor::~GuttaHeatClipEditor()
{
    stopTimer();
    driveKnob.removeListener (this);
    warmthKnob.removeListener (this);
    outputKnob.removeListener (this);
    driveKnob.setLookAndFeel (nullptr);
    warmthKnob.setLookAndFeel (nullptr);
    outputKnob.setLookAndFeel (nullptr);
}

//==============================================================================
// v1.0.4 walking man helpers. Plate-px seats: man centre sits
// 92 px left of each knob centre, feet at y=648, height 150,
// so his hand side meets the knob's left edge and he never
// covers the knob, its label, or the readouts.
float GuttaHeatClipEditor::manSeatX (int knobIdx)
{
    static constexpr float seatsX[3] = { 356.0f, 534.0f, 712.0f };
    return seatsX[(size_t) juce::jlimit (0, 2, knobIdx)];
}

int GuttaHeatClipEditor::knobIndex (juce::Slider* slider) const
{
    if (slider == &driveKnob)  return 0;
    if (slider == &warmthKnob) return 1;
    if (slider == &outputKnob) return 2;
    return -1;
}

void GuttaHeatClipEditor::repaintManLane()
{
    if (! wasShowing)
        return; // hidden: zero repaint requests
    const auto dirty = mascotDirtyRect();
    repaint (dirty);
    manOverlay.repaint (dirty);
    ++repaintRequests;
    paintedManX = manX;
    paintedManKnob = manKnob;
}

void GuttaHeatClipEditor::handleShowingChanged (bool showing)
{
    if (showing)
    {
        wasShowing = true;
        lastTimerMs = 0.0; // no dt jump after hidden/song switch
        timerFast = false;
        startTimerHz (idlePollHz);
        repaint();
        manOverlay.repaint();
    }
    else
    {
        // Hidden / song switched away: animation timer OFF.
        // No idle repaint loop burning CPU/RAM in background.
        // Unconditional: also covers created-hidden editors
        // that were never shown (wasShowing already false).
        wasShowing = false;
        activeKnob = -1;
        manGlow = 0.0f;
        timerFast = false;
        stopTimer();
    }
}

void GuttaHeatClipEditor::setEditorShowingForTest (bool showing)
{
    showingForTest = showing;
    handleShowingChanged (showing);
}

void GuttaHeatClipEditor::sendManToKnob (int knobIdx, bool dragging)
{
    if (knobIdx < 0 || knobIdx > 2)
        return;
    manKnob = knobIdx;
    manTargetX = manSeatX (knobIdx);
    activeKnob = dragging ? knobIdx : -1;
    manGlow = dragging ? 1.0f : 0.55f;
    // State always updates (correct face on re-show, which
    // repaints in full); timer/repaint only while showing.
    if (wasShowing && ! timerFast) { timerFast = true; startTimerHz (animationHz); }
    if (wasShowing)
        repaintManLane();
}

void GuttaHeatClipEditor::sliderValueChanged (juce::Slider* slider)
{
    // Turning: keep him lit at the knob being moved. Mood
    // face itself is read from knob heat in paint/timer.
    const int idx = knobIndex (slider);
    if (idx >= 0 && activeKnob == idx)
        manGlow = 1.0f;
}

void GuttaHeatClipEditor::sliderDragStarted (juce::Slider* slider)
{
    sendManToKnob (knobIndex (slider), true);
}

void GuttaHeatClipEditor::sliderDragEnded (juce::Slider* slider)
{
    const int idx = knobIndex (slider);
    if (idx >= 0 && activeKnob == idx)
        activeKnob = -1;
    manGlow = juce::jmax (manGlow, 0.65f);
    repaintManLane();
}

void GuttaHeatClipEditor::walkToKnobForTest (int idx, bool dragging)
{
    sendManToKnob (idx, dragging);
}

void GuttaHeatClipEditor::advanceManForTest (float seconds)
{
    updateMan (seconds);
}

bool GuttaHeatClipEditor::updateMan (float dtSeconds)
{
    const float dt = juce::jlimit (0.0f, 0.10f, dtSeconds);
    bool moved = false;
    const float dx = manTargetX - manX;
    if (std::abs (dx) > 0.5f)
    {
        const float step = juce::jmin (std::abs (dx), 460.0f * dt);
        manX += dx > 0.0f ? step : -step;
        manWalkPhase += dt * 11.0f;
        moved = true;
    }
    if (activeKnob >= 0)
    {
        manGlow = juce::jmin (1.0f, manGlow + dt * 5.0f);
        manTurnPhase += dt * 7.0f;
        moved = true;
    }
    else if (manGlow > 0.0f)
    {
        manGlow = juce::jmax (0.0f, manGlow - dt * 1.1f);
        moved = true;
    }
    return moved;
}

juce::Rectangle<float> GuttaHeatClipEditor::manRectPlate (int panel) const
{
    const auto& img = mascotPanels[(size_t) juce::jlimit (0, 5, panel)];
    const float h = 150.0f;
    const float aspect = img.isValid() && img.getHeight() > 0
        ? (float) img.getWidth() / (float) img.getHeight() : 0.61f;
    const float w = h * aspect;
    const bool walking = std::abs (manTargetX - manX) > 1.0f;
    const float bob = walking ? std::abs (std::sin (manWalkPhase)) * -5.0f : 0.0f;
    return { manX - w * 0.5f, 648.0f - h + bob, w, h };
}

// PLAY WELL WITH OTHERS (blueprint 19b, Gutta 2026-12-11):
// the old timer repainted the WHOLE face 30x/sec even in
// silence, starving the shared GUI thread - his Chili Pepper
// glitched only while MIXTAPE was in the session. Now:
//  - silence + still knobs = NO repaint at all, timer drops
//    to a 4 Hz poll until programme returns;
//  - active = repaint only the cassette window (live dot /
//    curve / readouts) and, when the face actually changes,
//    the mascot seat. The boombox plate is never redrawn
//    per frame. Knob children repaint themselves on drag.
juce::Rectangle<int> GuttaHeatClipEditor::windowDirtyRect() const
{
    const double W = (double) getWidth(), H = (double) getHeight();
    const float sx = (float) (W / (double) faceW);
    // plot + readout strip above it, small margin for glow
    return juce::Rectangle<float> ((float) (seats::plotX * W) - 4.0f,
                                   (float) (seats::plotY * H) - 28.0f * sx,
                                   (float) (seats::plotW * W) + 8.0f,
                                   (float) (seats::plotH * H) + 32.0f * sx)
               .getSmallestIntegerContainer()
               .getIntersection (getLocalBounds());
}

juce::Rectangle<int> GuttaHeatClipEditor::mascotDirtyRect() const
{
    const float sx = (float) getWidth() / (float) faceW;
    const float sy = (float) getHeight() / (float) faceH;
    // CPU guard: dirty = union of where the man WAS last paint
    // and where he IS now, plus the lit knob's glow ring.
    // Never the whole lane, never the full face. Plate is
    // redrawn under it first, so no ghost man survives.
    auto manBox = [sx, sy] (float centreX)
    {
        return juce::Rectangle<float> ((centreX - 62.0f) * sx, 488.0f * sy,
                                       124.0f * sx, 172.0f * sy);
    };
    static constexpr float knobCx[3] = { 448.0f, 626.0f, 804.0f };
    auto glowBox = [sx, sy] (int knob)
    {
        const float cx = knobCx[(size_t) juce::jlimit (0, 2, knob)];
        return juce::Rectangle<float> ((cx - 84.0f) * sx, 488.0f * sy,
                                       168.0f * sx, 172.0f * sy);
    };
    juce::Rectangle<float> u = manBox (paintedManX).getUnion (manBox (manX));
    u = u.getUnion (glowBox (paintedManKnob)).getUnion (glowBox (manKnob));
    return u.expanded (4.0f).getSmallestIntegerContainer()
            .getIntersection (getLocalBounds());
}

// Animated background band only (notes+lights inside the
// handle): ~9% of face pixels. Screws are static and drawn
// on full paint; they never drive a repaint.
juce::Rectangle<int> GuttaHeatClipEditor::backgroundDirtyRect() const
{
    const float sx = (float) getWidth() / (float) faceW;
    const float sy = (float) getHeight() / (float) faceH;
    return juce::Rectangle<float> (344.0f * sx, 54.0f * sy, 792.0f * sx, 98.0f * sy)
               .getSmallestIntegerContainer()
               .getIntersection (getLocalBounds());
}

void GuttaHeatClipEditor::timerCallback()
{
    if (! isShowing() && ! showingForTest)
    {
        handleShowingChanged (false);
        return;
    }
    if (proc.getInLevel() < 1.0e-3f) ++idleFrames; else idleFrames = 0;
    liveIn  = juce::jmax (proc.getInLevel(),  liveIn  * 0.87f);
    liveOut = juce::jmax (proc.getOutLevel(), liveOut * 0.87f);

    const float drive   = proc.apvts.getRawParameterValue ("drive")->load();
    const float warmth  = proc.apvts.getRawParameterValue ("warmth")->load();
    const float output  = proc.apvts.getRawParameterValue ("output")->load();
    const bool bypassed = proc.apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    const bool signal   = proc.getSignalPresent() && idleFrames <= 10;
    // v1.0.4 mood: the man shows the SETTING, knob-heat law,
    // the instant a knob moves - even in silence while he is
    // turning it. Bypassed = cool/dim. DSP/face law unchanged.
    const int faceState = bypassed ? 1
        : GuttaHeatClipProcessor::faceForKnobs (drive, warmth);
    const bool paramsChanged = drive != lastDrive || warmth != lastWarmth
                            || output != lastOutput || bypassed != lastBypassed;
    const bool faceChanged = faceState != lastFaceState;
    // Live dot position in whole pixels: sub-pixel meter
    // wiggle is not worth a repaint.
    const auto win = windowDirtyRect();
    const int dotX = signal ? (int) (liveIn * (float) win.getWidth()) : -1;
    const int dotY = signal ? (int) (liveOut * (float) win.getHeight()) : -1;
    const bool dotMoved = dotX != lastDotX || dotY != lastDotY;
    // Ember flicker only while actually burnt + playing,
    // bucketed to ~10 Hz so it cannot drive full-rate paint.
    const bool burnt = signal && burntAmount (warmth) > 0.0f;
    if (burnt) flicker += 0.35f;
    const int bucket = burnt ? (int) (flicker * 3.0f) : -1;
    const bool flickerChanged = bucket != flickerBucket;

    // --- Smart beat read (notes/lights only, face never blinks)
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const double dt = lastTimerMs > 0.0
        ? juce::jlimit (0.0, 0.10, (nowMs - lastTimerMs) / 1000.0) : 1.0 / 30.0;
    lastTimerMs = nowMs;
    // Host/automation knob moves send him walking too (a drag
    // already sent him via the slider listener).
    if (paramsChanged && activeKnob < 0 && lastDrive < 1.0e8f)
    {
        if (drive != lastDrive)       sendManToKnob (0, false);
        else if (warmth != lastWarmth) sendManToKnob (1, false);
        else if (output != lastOutput) sendManToKnob (2, false);
    }
    const bool manMoved = updateMan ((float) dt);
    const bool needMan = manMoved || faceChanged
                      || activeKnob != lastActiveKnob
                      || std::abs (manX - lastManX) > 0.5f
                      || std::abs (manGlow - lastManGlow) > 0.03f;
    const float inLevel = proc.getInLevel();
    if (signal && inLevel > 0.18f && inLevel > onsetEnv * 1.55f + 0.06f
        && nowMs - lastOnsetMs > 220.0)
    {
        const double interval = nowMs - lastOnsetMs;
        if (lastOnsetMs > 0.0 && interval >= 333.0 && interval <= 1000.0)
        {
            const double instBpm = 60000.0 / interval; // 60..180
            beatBpm = beatLocked ? beatBpm * 0.65 + instBpm * 0.35 : instBpm;
            beatLocked = true;
        }
        lastOnsetMs = nowMs;
        beatPulse = 1.0f;
        // On-time lock: a hit landing near the beat snaps the
        // dance onto it; an off-beat hit does not jerk it.
        const double frac = beatPhase - std::floor (beatPhase);
        if (frac > 0.72)      beatPhase = std::ceil (beatPhase);
        else if (frac < 0.18) beatPhase = std::floor (beatPhase);
    }
    onsetEnv = juce::jmax (inLevel, onsetEnv * (float) std::exp (-dt * 6.0));
    if (signal)
    {
        // Cool = on-time at the read tempo. Hotter face, or no
        // tempo lock (off), = faster dance.
        const bool locked = beatLocked && nowMs - lastOnsetMs < 2500.0;
        const float speed = bgfx::moodForFace (faceState).speed * (locked ? 1.0f : 1.25f);
        beatPhase += dt * (beatBpm / 60.0) * (double) speed;
        beatPulse *= (float) std::exp (-dt * (faceState >= 5 ? 7.0 : 5.0));
    }
    else
    {
        beatPulse *= (float) std::exp (-dt * 5.0);
        if (beatPulse < 0.01f) beatPulse = 0.0f;
    }
    // Bucketed animation (~8 steps/beat): repaint the small
    // background band only when the dance visibly moved, the
    // face/mood changed, or signal came/went. Idle = nothing.
    const int animBucket = (int) (beatPhase * 8.0) * 10 + (int) (beatPulse * 4.0f);
    const bool needBg = (signal && animBucket != lastAnimBucket)
                     || (lastFaceState != -1 && (faceChanged || signal != lastSignal));

    const bool needWindow = paramsChanged || dotMoved || flickerChanged
                         || signal != lastSignal;
    if (! needWindow && ! faceChanged && ! needBg && ! needMan)
    {
        ++skippedFrames; // idle/still: paint nothing, free the thread
        if (! signal && activeKnob < 0 && ! isManWalking() && timerFast)
        { timerFast = false; startTimerHz (idlePollHz); }
        lastDrive = drive; lastWarmth = warmth; lastOutput = output;
        lastBypassed = bypassed; lastSignal = signal;
        lastFaceState = faceState; lastDotX = dotX; lastDotY = dotY;
        flickerBucket = bucket; lastAnimBucket = animBucket;
        lastManX = manX; lastManGlow = manGlow; lastActiveKnob = activeKnob;
        return;
    }
    if ((signal || activeKnob >= 0 || isManWalking()) && ! timerFast)
    { timerFast = true; startTimerHz (animationHz); }
    if (needWindow) { repaint (win); ++repaintRequests; }
    if (faceChanged || needMan) repaintManLane();
    if (needBg) { repaint (backgroundDirtyRect()); ++repaintRequests; }
    lastDrive = drive; lastWarmth = warmth; lastOutput = output;
    lastBypassed = bypassed; lastSignal = signal;
    lastFaceState = faceState; lastDotX = dotX; lastDotY = dotY;
    flickerBucket = bucket; lastAnimBucket = animBucket;
    lastManX = manX; lastManGlow = manGlow; lastActiveKnob = activeKnob;
}


//==============================================================================
// MIXTAPE MASCOT = Gutta's OWN 5-panel art (2026-12-11: he
// graded our overlay drawing "F - Tape" / "still not mines"
// and ordered his panels embedded + ALL old mascot/face
// overlay code and old face art deleted, zero old left).
// Pepper ladder state -> his panel:
//   1 COOL = panel1 thumbs-up    2 OH = panel2 smirk
//   3 TEETH = panel3 grin flames 4 WORRIED = panel4 angry
//   5 SPIRAL/BURNT (2nd knob WARMTH to the end) = panel5
//   burnt spiral tongue tape-out 6 FIRE = panel4 angry fire
// v1.0.4: same panels, man off the speaker, walking the
// knob row. No drawing over his art. Bypassed = dimmed.
void GuttaHeatClipEditor::drawMascotPanel (juce::Graphics& g)
{
    drawKnobGlow (g);
    drawManFigure (g);
}

void GuttaHeatClipEditor::drawKnobGlow (juce::Graphics& g)
{
    const bool bypassed = proc.apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    const float drive  = proc.apvts.getRawParameterValue ("drive")->load();
    const float warmth = proc.apvts.getRawParameterValue ("warmth")->load();
    // Mood face = knob-heat law: right = cool, not right =
    // smirk/OH/grin/angry/burnt, shown while he turns it.
    const int state = bypassed ? 1
        : GuttaHeatClipProcessor::faceForKnobs (drive, warmth);
    const int panel = state - 1;
    const auto& img = scaledPanels[(size_t) panel].isValid()
                          ? scaledPanels[(size_t) panel]
                          : mascotPanels[(size_t) panel];
    if (! img.isValid())
        return;
    const float sx = (float) getWidth() / (float) faceW;
    const float sy = (float) getHeight() / (float) faceH;
    const bool walking = isManWalking();
    const float dir = manTargetX >= manX ? 1.0f : -1.0f;
    const auto rectPlate = manRectPlate (panel);
    const juce::Rectangle<float> rect (rectPlate.getX() * sx, rectPlate.getY() * sy,
                                       rectPlate.getWidth() * sx, rectPlate.getHeight() * sy);
    const auto& mood = bgfx::moodForFace (state);

    // Active knob lights up: mood-colour glow ring behind the
    // knob child component, pulsing while he turns it.
    if (manGlow > 0.01f && ! bypassed)
    {
        static constexpr float knobCx[3] = { 448.0f, 626.0f, 804.0f };
        const juce::Point<float> kc (knobCx[(size_t) manKnob] * sx, 572.0f * sy);
        const float pulse = (activeKnob >= 0
            ? 0.75f + 0.25f * std::sin (manTurnPhase) : 0.8f)
            * (walking ? 0.30f : 1.0f);
        for (int i = 3; i >= 1; --i)
        {
            const float r = (52.0f + 9.0f * (float) i) * sx;
            g.setColour (mood.colour.withAlpha (0.10f * manGlow * pulse * (float) (4 - i)));
            g.fillEllipse (kc.x - r, kc.y - r * (sy / sx), r * 2.0f, r * 2.0f * (sy / sx));
        }
        g.setColour (mood.colour.withAlpha (0.85f * manGlow * pulse));
        g.drawEllipse (kc.x - 54.0f * sx, kc.y - 54.0f * sy,
                       108.0f * sx, 108.0f * sy, 3.0f * sx);
        // Turning spark at his hand side of the knob.
        const float sa = manTurnPhase;
        const juce::Point<float> spark (kc.x + std::cos (sa) * 58.0f * sx,
                                        kc.y + std::sin (sa) * 58.0f * sy);
        g.setColour (juce::Colour (0xffffe2b0).withAlpha (0.9f * manGlow));
        g.fillEllipse (spark.x - 4.0f * sx, spark.y - 4.0f * sy,
                       8.0f * sx, 8.0f * sy);
    }

}

void GuttaHeatClipEditor::drawManFigure (juce::Graphics& g)
{
    const bool bypassed = proc.apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    const float drive  = proc.apvts.getRawParameterValue ("drive")->load();
    const float warmth = proc.apvts.getRawParameterValue ("warmth")->load();
    const int state = bypassed ? 1
        : GuttaHeatClipProcessor::faceForKnobs (drive, warmth);
    const int panel = state - 1;
    const auto& img = scaledPanels[(size_t) panel].isValid()
                          ? scaledPanels[(size_t) panel]
                          : mascotPanels[(size_t) panel];
    if (! img.isValid())
        return;
    const float sx = (float) getWidth() / (float) faceW;
    const float sy = (float) getHeight() / (float) faceH;
    const bool walking = isManWalking();
    const float dir = manTargetX >= manX ? 1.0f : -1.0f;
    const auto rectPlate = manRectPlate (panel);
    const juce::Rectangle<float> rect (rectPlate.getX() * sx, rectPlate.getY() * sy,
                                       rectPlate.getWidth() * sx, rectPlate.getHeight() * sy);
    const auto& mood = bgfx::moodForFace (state);
    // Floor shadow + step marks while walking.
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (rect.getCentreX() - rect.getWidth() * 0.42f, 642.0f * sy,
                   rect.getWidth() * 0.84f, 12.0f * sy);
    if (walking && ! bypassed)
    {
        g.setColour (mood.colour.withAlpha (0.55f));
        for (int i = 0; i < 3; ++i)
        {
            const float fx = rect.getCentreX() - dir * (18.0f + 16.0f * (float) i) * sx;
            const float fy = (640.0f - (i % 2) * 5.0f) * sy;
            g.drawLine (fx, fy, fx - dir * 10.0f * sx, fy, 2.4f * sx);
        }
    }

    // He lights up while working: warm halo behind his panel.
    if (manGlow > 0.01f && ! bypassed)
    {
        juce::ColourGradient halo (mood.colour.withAlpha (0.38f * manGlow),
                                   rect.getCentreX(), rect.getCentreY(),
                                   mood.colour.withAlpha (0.0f),
                                   rect.getX() - 26.0f * sx, rect.getCentreY(), true);
        g.setGradientFill (halo);
        g.fillEllipse (rect.expanded (30.0f * sx, 18.0f * sy));
    }

    // Walk lean + bob, or a small turning rock at the knob.
    const float lean = walking ? dir * 0.07f * std::sin (manWalkPhase)
                     : activeKnob >= 0 ? 0.035f * std::sin (manTurnPhase)
                                       : 0.0f;
    juce::Graphics::ScopedSaveState ss (g);
    g.addTransform (juce::AffineTransform::rotation (
        lean, rect.getCentreX(), rect.getBottom()));
    g.setOpacity (bypassed ? 0.45f : 1.0f);
    g.drawImage (img, rect, juce::RectanglePlacement::stretchToFit);
    g.setOpacity (1.0f);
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
    const float warmthDb = proc.apvts.getRawParameterValue ("warmth")->load();
    const float outputDb  = proc.apvts.getRawParameterValue ("output")->load();
    const float threshLin = juce::Decibels::decibelsToGain (
        GuttaHeatClipProcessor::thresholdDb (warmthDb));
    const float pad = 10.0f * sx;

    // BURNT TAPE OUT (2nd knob WARMTH dragged back to the end,
    // pepper spiral/burnt frames): scorched tape spilling and
    // looping inside the cassette window, charred bottom/corners,
    // ember edges. Drawn under the curve; readouts paint after
    // the window, so numbers/knobs are never covered. All of it
    // clipped to the plot rect above.
    if (const float burn = proc.getSignalPresent() && idleFrames <= 10 ? burntAmount (warmthDb) : 0.0f; burn > 0.0f)
    {
        const float px = plot.getX(), py = plot.getY();
        const float pw = plot.getWidth(), ph = plot.getHeight();
        auto X = [&] (float f) { return px + f * pw; };
        auto Y = [&] (float f) { return py + f * ph; };
        const auto alpha = [] (juce::Colour c, float a)
            { return c.withAlpha (juce::jlimit (0.0f, 1.0f, a)); };

        // Scorch wash: darkens toward the bottom like pepper's
        // blackened end state.
        juce::ColourGradient scorch (alpha (juce::Colour (0xff351b0d), 0.25f * burn), px, py,
                                     alpha (juce::Colour (0xff050302), 0.78f * burn), px, py + ph, false);
        g.setGradientFill (scorch);
        g.fillRect (plot);

        // Tape spilling off both reels into a loose messy
        // pile (his panel 5, in-window): thin dark ribbons,
        // twisted, crossing over/under, ends tucked in the
        // pile. NOT arcs - every strand kinks and rolls.
        // Strands cached per plot rect: building 15 strand
        // vectors every paint was message-thread churn.
        struct StrandCache { juce::Rectangle<float> plot; std::vector<tape::Strand> strands; };
        auto cache = std::static_pointer_cast<StrandCache> (strandCache);
        if (cache == nullptr || cache->plot != plot)
        {
            cache = std::make_shared<StrandCache>();
            cache->plot = plot;
            strandCache = cache;
        using P = juce::Point<float>;
        auto S = [&] (std::vector<P> frac, float w, float tf, float tp, float at, juce::Colour c)
        {
            for (auto& pt : frac) pt = P (X (pt.x), Y (pt.y));
            return tape::Strand { frac, w, tf, tp, at, c };
        };
        cache->strands = {
            // back pile: flat tangled loops along the bottom
            S ({ {0.08,0.94},{0.20,0.82},{0.34,0.86},{0.36,0.96},{0.22,1.00},{0.10,0.98} }, 10.8f, 1.0f, 0.3f, 0.15f, juce::Colour (0xff331a0c)),
            S ({ {0.92,0.92},{0.80,0.80},{0.66,0.85},{0.64,0.95},{0.78,1.00},{0.90,0.97} }, 10.8f, 1.1f, 2.4f, 0.25f, juce::Colour (0xff3a1f0f)),
            S ({ {0.30,0.98},{0.42,0.84},{0.58,0.86},{0.62,0.97},{0.48,1.01},{0.34,1.00} }, 10.1f, 1.2f, 4.1f, 0.40f, juce::Colour (0xff2c160a)),
            // spill strands off the reels, S-kinks down
            S ({ {0.29,0.40},{0.24,0.55},{0.32,0.66},{0.24,0.78},{0.34,0.88},{0.48,0.90} }, 9.5f, 1.5f, 1.1f, 0.00f, juce::Colour (0xff472612)),
            S ({ {0.70,0.40},{0.76,0.54},{0.67,0.65},{0.77,0.77},{0.66,0.88},{0.52,0.92} }, 9.5f, 1.4f, 3.0f, 0.10f, juce::Colour (0xff3f2210)),
            S ({ {0.33,0.44},{0.40,0.58},{0.34,0.72},{0.44,0.82},{0.38,0.94},{0.52,0.98} }, 8.1f, 1.8f, 5.0f, 0.45f, juce::Colour (0xff351b0d)),
            S ({ {0.66,0.44},{0.59,0.59},{0.66,0.71},{0.56,0.83},{0.63,0.95},{0.48,0.99} }, 8.1f, 1.7f, 0.8f, 0.55f, juce::Colour (0xff3d2010)),
            // mid tangles: loops tilted, crossing each other
            S ({ {0.16,0.86},{0.28,0.70},{0.42,0.74},{0.40,0.88},{0.26,0.92},{0.15,0.90} }, 8.8f, 1.3f, 2.0f, 0.35f, juce::Colour (0xff4a2812)),
            S ({ {0.85,0.84},{0.73,0.69},{0.59,0.74},{0.61,0.88},{0.75,0.91},{0.86,0.88} }, 8.8f, 1.2f, 4.4f, 0.50f, juce::Colour (0xff42240f)),
            S ({ {0.38,0.80},{0.50,0.66},{0.62,0.72},{0.58,0.86},{0.44,0.88},{0.37,0.84} }, 8.1f, 1.6f, 1.6f, 0.65f, juce::Colour (0xff331a0c)),
            // front crossings, ends trailing out of the pile
            S ({ {0.05,0.96},{0.24,0.86},{0.44,0.94},{0.64,0.85},{0.84,0.93},{0.96,0.88} }, 7.4f, 1.5f, 0.5f, 0.70f, juce::Colour (0xff4f2c14)),
            S ({ {0.95,0.98},{0.76,0.90},{0.56,0.97},{0.36,0.89},{0.17,0.97},{0.06,0.93} }, 6.8f, 1.8f, 2.9f, 0.80f, juce::Colour (0xff3a1f0f)),
            S ({ {0.22,1.00},{0.40,0.92},{0.60,1.00},{0.78,0.94},{0.90,1.00} }, 6.2f, 2.1f, 4.8f, 0.88f, juce::Colour (0xff472612)),
            // one loose strand flung up-left, kinked
            S ({ {0.30,0.62},{0.20,0.52},{0.13,0.60},{0.18,0.72},{0.12,0.84} }, 6.8f, 1.9f, 3.7f, 0.60f, juce::Colour (0xff3f2210)),
            S ({ {0.71,0.60},{0.81,0.50},{0.88,0.59},{0.82,0.71},{0.89,0.82} }, 6.8f, 1.8f, 1.9f, 0.72f, juce::Colour (0xff351b0d)),
        };
        }
        tape::drawPile (g, cache->strands, burn, sx);

        // Charred pile along the bottom + burnt corners.
        for (int i = 0; i < 14; ++i) // small char lumps under pile
        {
            const float fx = 0.04f + 0.92f * (float) i / 13.0f;
            const float fr = (7.0f + 4.0f * std::sin ((float) i * 2.39f)) * sx * (0.4f + 0.6f * burn);
            g.setColour (alpha (juce::Colour (0xff0a0503), 0.88f * burn));
            g.fillEllipse (X (fx) - fr, Y (1.0f) - fr * 0.85f, fr * 2.0f, fr * 1.7f);
        }
        // Embers glowing in the char (flicker like the flames).
        for (int i = 0; i < 26; ++i)
        {
            const float fx = 0.06f + 0.88f * std::fmod ((float) i * 0.618f, 1.0f);
            const float fy = 0.62f + 0.34f * std::fmod ((float) i * 0.381f, 1.0f);
            const float tw = 0.55f + 0.45f * std::sin (flicker * 3.0f + (float) i * 1.93f);
            const float er = (1.6f + 1.4f * std::fmod ((float) i * 0.27f, 1.0f)) * sx;
            g.setColour (alpha (juce::Colour (0xffff6a1e), burn * tw));
            g.fillEllipse (X (fx) - er, Y (fy) - er, er * 2.0f, er * 2.0f);
        }
    }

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
            inAmp, driveDb, warmthDb, outputDb);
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

void GuttaHeatClipEditor::visibilityChanged()
{
    clampOversizedOnOpen();
    if (! showingForTest)
        handleShowingChanged (isShowing());
}
void GuttaHeatClipEditor::parentHierarchyChanged()
{
    clampOversizedOnOpen();
    if (! showingForTest)
        handleShowingChanged (isShowing());
}

void GuttaHeatClipEditor::rebuildScaledCache()
{
    // Pre-scale once per resize; per-frame paint is a 1:1
    // blit of the dirty region only, no resampling churn.
    if (face.isValid() && getWidth() > 0 && getHeight() > 0)
        scaledFace = face.rescaled (getWidth(), getHeight(),
                                    juce::Graphics::mediumResamplingQuality);
    const float sx = (float) getWidth() / (float) faceW;
    const float sy = (float) getHeight() / (float) faceH;
    for (int i = 0; i < 6; ++i)
        if (mascotPanels[(size_t) i].isValid())
        {
            const float aspect = mascotPanels[(size_t) i].getHeight() > 0
                ? (float) mascotPanels[(size_t) i].getWidth()
                      / (float) mascotPanels[(size_t) i].getHeight()
                : 0.61f;
            scaledPanels[(size_t) i] = mascotPanels[(size_t) i].rescaled (
                juce::jmax (1, (int) (150.0f * aspect * sx)),
                juce::jmax (1, (int) (150.0f * sy)),
                juce::Graphics::highResamplingQuality);
        }
    strandCache.reset();
    lastFaceState = -1; lastDrive = 1.0e9f; // force one full refresh
}

// Boombox plate on an ALL-BLACK background (v1.0.1): fill
// black, then draw the same red/black boombox artwork clipped
// to its own silhouette (body + handle rail/posts, measured
// off the plate). The plate's old brown backdrop never shows;
// inside the silhouette every pixel is his artwork unchanged.
void GuttaHeatClipEditor::drawPlate (juce::Graphics& g, juce::Rectangle<int> clip)
{
    g.setColour (juce::Colours::black);
    g.fillRect (clip);
    const float sx = (float) getWidth() / (float) faceW;
    const float sy = (float) getHeight() / (float) faceH;
    juce::Path silhouette;
    auto plateRect = [&] (float x, float y, float w, float h, float r)
    {
        silhouette.addRoundedRectangle (x * sx, y * sy, w * sx, h * sy, r * sx);
    };
    plateRect (24.0f, 140.0f, 1216.0f, 524.0f, 30.0f);   // body
    plateRect (92.0f, 12.0f, 1080.0f, 46.0f, 18.0f);     // handle rail
    plateRect (92.0f, 12.0f, 50.0f, 142.0f, 14.0f);      // left post
    plateRect (1122.0f, 12.0f, 50.0f, 142.0f, 14.0f);    // right post
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (silhouette);
    if (scaledFace.isValid()
        && scaledFace.getWidth() == getWidth() && scaledFace.getHeight() == getHeight())
        g.drawImage (scaledFace, clip.getX(), clip.getY(), clip.getWidth(), clip.getHeight(),
                     clip.getX(), clip.getY(), clip.getWidth(), clip.getHeight());
    else if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
}

// Notes + mood lights + red screws. Notes blink/bob and the
// lights flash with beatPulse/beatPhase; colour, brightness
// and speed come from the CURRENT face's mood. The mascot
// panel itself is drawn separately at constant opacity -
// faces change, they never blink. Idle: notes/lights rest
// dim and still (and the timer requests no repaint).
void GuttaHeatClipEditor::drawBackgroundFX (juce::Graphics& g)
{
    const float sx = (float) getWidth() / (float) faceW;
    const float sy = (float) getHeight() / (float) faceH;
    const bool bypassed = proc.apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    const bool idle = bypassed || ! proc.getSignalPresent() || idleFrames > 10;
    const int faceState = idle ? 1 : juce::jlimit (1, 6, proc.getFaceState());
    const auto& mood = bgfx::moodForFace (faceState);
    const float pulse = idle ? 0.0f : beatPulse;
    const float glow = mood.base + mood.flash * pulse; // 0.35..1.75

    // Mood/tone flash wash inside the handle band only.
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (backgroundDirtyRect());
        const juce::Rectangle<float> band (344.0f * sx, 54.0f * sy, 792.0f * sx, 98.0f * sy);
        juce::ColourGradient wash (mood.colour.withAlpha (juce::jlimit (0.0f, 0.34f, glow * 0.20f)),
                                   band.getCentreX(), band.getCentreY(),
                                   mood.colour.withAlpha (0.0f),
                                   band.getX(), band.getCentreY(), true);
        g.setGradientFill (wash);
        g.fillRect (band);

        // Lights row: reacts to the face (colour/brightness)
        // and flashes on the beat, alternating phase.
        for (int i = 0; i < 9; ++i)
        {
            const float lx = (380.0f + 87.5f * (float) i) * sx;
            const float ly = 68.0f * sy;
            const float tw = 0.65f + 0.35f * std::sin ((float) (beatPhase * juce::MathConstants<double>::twoPi)
                                                        + (float) i * 1.05f);
            const float a = idle ? 0.30f
                                 : juce::jlimit (0.08f, 1.0f, (mood.base * 0.7f + mood.flash * pulse) * tw);
            const float r = 5.0f * sx * (1.0f + 0.35f * pulse);
            g.setColour (mood.colour.withAlpha (a * 0.35f));
            g.fillEllipse (lx - r * 2.6f, ly - r * 2.6f, r * 5.2f, r * 5.2f);
            g.setColour (mood.colour.withAlpha (a));
            g.fillEllipse (lx - r, ly - r, r * 2.0f, r * 2.0f);
            g.setColour (juce::Colour (0xffffe2b0).withAlpha (a * 0.8f));
            g.fillEllipse (lx - r * 0.38f, ly - r * 0.38f, r * 0.76f, r * 0.76f);
        }

        // Black/red notes dancing: bob + tilt + blink on the
        // beat, each note offset so the row ripples.
        static const float noteX[7] = { 317.0f, 422.0f, 527.0f, 632.0f, 737.0f, 842.0f, 947.0f }; // v1.0.3 row centred on face centre 632
        for (int i = 0; i < 7; ++i)
        {
            const double ph = beatPhase + (double) i * 0.14;
            const float bob = idle ? 0.0f
                : (float) std::sin (ph * juce::MathConstants<double>::twoPi) * 4.5f * sy;
            const float blink = idle ? 0.55f
                : juce::jlimit (0.30f, 1.0f, 0.55f + 0.45f * pulse
                                              + 0.18f * (float) std::sin (ph * juce::MathConstants<double>::twoPi));
            const float size = (40.0f + (i % 3) * 4.0f) * sx * (1.0f + 0.10f * pulse);
            const float cy = ((i % 2 == 0) ? 126.0f : 118.0f) * sy + bob; // v1.0.3 notes slid down, centred in handle cage
            const float tilt = idle ? 0.0f
                : (float) std::sin (ph * juce::MathConstants<double>::twoPi) * 0.10f;
            bgfx::drawNote (g, { noteX[i] * sx, cy }, size,
                            (i % 2 == 0) ? mood.colour : juce::Colour (0xffd8402e),
                            blink, tilt, i == 1 || i == 4, i % 2 == 1);
        }
    }

    // Red screws EXACTLY where the plate's gray screws are
    // (measured 71/1193 x 192/616), covering them (v1.0.3).
    const float sr = 12.0f * sx;
    bgfx::drawScrew (g, { 71.0f * sx, 192.0f * sy }, sr, 0.6f);
    bgfx::drawScrew (g, { 1193.0f * sx, 192.0f * sy }, sr, -0.4f);
    bgfx::drawScrew (g, { 71.0f * sx, 616.0f * sy }, sr, 1.1f);
    bgfx::drawScrew (g, { 1193.0f * sx, 616.0f * sy }, sr, 0.2f);
}

void GuttaHeatClipEditor::paint (juce::Graphics& g)
{
    if (! wasShowing)
        return; // paint gate: host has us hidden (song switch)
    ++paintCount;
    const auto clip = g.getClipBounds().getIntersection (getLocalBounds());
    paintedPixels += (long long) clip.getWidth() * (long long) clip.getHeight();
    // Only the clipped region is drawn: a window-only repaint
    // never touches the plate, speakers or mascot.
    drawPlate (g, clip);
    // Background FX when the band or a screw corner is in the
    // clip (full paint and band repaints; window/mascot-only
    // repaints skip it entirely).
    const float sx = (float) getWidth() / (float) faceW;
    const float sy = (float) getHeight() / (float) faceH;
    auto screwRect = [&] (float x, float y)
    {
        return juce::Rectangle<float> ((x - 16.0f) * sx, (y - 16.0f) * sy,
                                       32.0f * sx, 32.0f * sy)
                   .getSmallestIntegerContainer();
    };
    if (clip.intersects (backgroundDirtyRect())
        || clip.intersects (screwRect (71.0f, 192.0f))
        || clip.intersects (screwRect (1193.0f, 192.0f))
        || clip.intersects (screwRect (71.0f, 616.0f))
        || clip.intersects (screwRect (1193.0f, 616.0f)))
        drawBackgroundFX (g);
    if (clip.intersects (mascotDirtyRect()))
    {
        // GHOST FIX: redraw plate over the man dirty union
        // before the new panel - old alpha never survives.
        const auto md = mascotDirtyRect();
        drawPlate (g, md);
        drawKnobGlow (g); // figure rides manOverlay, above knobs
    }
    // Window drawn ONCE, after the man plate (CPU guard: the
    // old order redrew the whole curve twice per man frame).
    if (clip.intersects (windowDirtyRect()))
    {
        { juce::Graphics::ScopedSaveState ss (g); drawWindow (g); }
        drawReadouts (g);
    }
}

void GuttaHeatClipEditor::resized()
{
    manOverlay.setBounds (getLocalBounds());
    manOverlay.toFront (false);
    const double W = (double) getWidth(), H = (double) getHeight();
    const int kw = (int) (seats::knobW * W), kh = (int) (seats::knobH * H);

    auto seatKnob = [&] (juce::Slider& s, double cx)
    {
        s.setBounds ((int) (cx * W) - kw / 2, (int) (seats::knobCy * H) - kh / 2, kw, kh);
    };
    seatKnob (driveKnob,  seats::driveCx);
    seatKnob (warmthKnob, seats::warmthCx);
    seatKnob (outputKnob, seats::outCx);
    rebuildScaledCache();


}
