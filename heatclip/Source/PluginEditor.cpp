#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Geometry measured off Gutta's art (1376x731 design px): knob
// centres DRIVE(492,620) WARMTH(688,620) OUT(880,620), pictured
// red pointers point right (baked ~92 deg), tick rings r48..64,
// readout strip y300..334, SAT curve in cassette box, notes top.
// HIS PIXELS ONLY in paint(): blits/clips/rotations of his art +
// live text in his readout strip. Nothing drawn over his picture.
namespace
{
    constexpr float DW = 1376.0f, DH = 731.0f;
    const char* knobId[3] = { "drive", "warmth", "output" };
    const float knobCx[3] = { 492.0f, 688.0f, 880.0f };
    constexpr float knobCy = 620.0f, knobR = 65.0f, bakedAng = 92.0f;
    const float factory[3] = { 0.0f, -4.0f, 0.0f };
    float rawP (GuttaHeatClipProcessor& p, const char* id)
    { auto* v = p.apvts.getRawParameterValue (id); return v ? v->load() : 0.0f; }
    float normP (GuttaHeatClipProcessor& p, const char* id)
    { auto* par = p.apvts.getParameter (id); return par ? par->getValue() : 0.0f; }
    void setNorm (GuttaHeatClipProcessor& p, const char* id, float n)
    { if (auto* par = p.apvts.getParameter (id))
          par->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, n)); }
    juce::String signedDb (float v)
    { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; }
    float angDiff (float a, float b)
    { return std::fmod (a - b + 540.0f, 360.0f) - 180.0f; }
    bool isRed (juce::Colour c)
    { return c.getRed() > 85 && (int) c.getRed() - (int) c.getGreen() > 38; }
    juce::Colour litRed (juce::Colour c)
    { return juce::Colour ((juce::uint8) juce::jmin (255.0f, c.getRed() * 1.55f + 46),
                           (juce::uint8) juce::jmin (255.0f, c.getGreen() * 1.25f + 14),
                           (juce::uint8) juce::jmin (255.0f, c.getBlue() * 1.1f + 8)); }
}
GuttaHeatClipEditor::GuttaHeatClipEditor (GuttaHeatClipProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      face (juce::ImageCache::getFromMemory (
                BinaryData::gutta_mixtape_face_jpg,
                BinaryData::gutta_mixtape_face_jpgSize)
                .convertedToFormat (juce::Image::ARGB))
{
    jassert (face.isValid());
    // Image prep ONCE (glitch/CPU: paint is blits only).
    cleanFace = face.duplicateIfShared();
    redFace = face.duplicateIfShared();
    {
        juce::Image::BitmapData bd (redFace, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < bd.height; ++y)
        {
            auto* row = reinterpret_cast<juce::PixelARGB*> (bd.getLinePointer (y));
            for (int x = 0; x < bd.width; ++x)
            {
                auto c = juce::Colour (row[x].getARGB());
                if (isRed (c)) row[x].setARGB (255, litRed (c).getRed(),
                                               litRed (c).getGreen(),
                                               litRed (c).getBlue());
            }
        }
    }
    for (int i = 0; i < 3; ++i)
    {
        const float cx = knobCx[i], cy = knobCy;
        // Erase baked pointer: sector filled by blending his knob
        // pixels at both sector edges, same radius (no remnant,
        // no double pointer when the live one rotates away).
        for (int y = (int) cy - 46; y < (int) cy + 46; ++y)
            for (int x = (int) cx - 46; x < (int) cx + 46; ++x)
            {
                float dx = x - cx, dy = y - cy;
                float r = std::sqrt (dx * dx + dy * dy);
                if (r < 2.0f || r >= 45.0f) continue;
                float ang = juce::radiansToDegrees (std::atan2 (dx, -dy));
                if (std::abs (angDiff (ang, bakedAng)) >= 30.0f) continue;
                const float off = 48.0f;
                auto sample = [&] (float deg)
                {
                    float a = juce::degreesToRadians (deg);
                    return face.getPixelAt (
                        juce::jlimit (0, face.getWidth() - 1,
                                      (int) std::round (cx + r * std::sin (a))),
                        juce::jlimit (0, face.getHeight() - 1,
                                      (int) std::round (cy - r * std::cos (a))));
                };
                float t = juce::jlimit (0.0f, 1.0f,
                                        (angDiff (ang, bakedAng) + off) / (2.0f * off));
                cleanFace.setPixelAt (x, y, sample (bakedAng - off)
                                                .interpolatedWith (sample (bakedAng + off), t));
            }
        // His pointer sprite + his tick sprite: only his red pixels.
        pointerImg[i] = juce::Image (juce::Image::ARGB, 160, 160, true);
        tickImg[i] = juce::Image (juce::Image::ARGB, 160, 160, true);
        for (int y = 0; y < 160; ++y)
            for (int x = 0; x < 160; ++x)
            {
                int fx = (int) cx - 80 + x, fy = (int) cy - 80 + y;
                if (fx < 0 || fy < 0 || fx >= face.getWidth()
                    || fy >= face.getHeight()) continue;
                float dx = fx - cx, dy = fy - cy;
                float r = std::sqrt (dx * dx + dy * dy);
                float ang = juce::radiansToDegrees (std::atan2 (dx, -dy));
                auto c = face.getPixelAt (fx, fy);
                if (! isRed (c)) continue;
                if (r > 10.0f && r < 44.0f
                    && std::abs (angDiff (ang, bakedAng)) < 17.0f)
                    pointerImg[i].setPixelAt (x, y, litRed (c));
                if (r >= 46.0f && r < 66.0f)
                    tickImg[i].setPixelAt (x, y, litRed (c));
            }
    }
    // Erase baked readout digits with his strip pixels (vertical
    // blend from just above/below the digit row, per column).
    for (int x = 475; x < 905; ++x)
    {
        auto top = face.getPixelAt (x, 294), bot = face.getPixelAt (x, 324);
        for (int y = 295; y < 324; ++y)
            cleanFace.setPixelAt (x, y, top.interpolatedWith (
                                            bot, (float) (y - 294) / 30.0f));
    }
    // His SAT/BIAS curve pixels, brightened, revealed by level.
    satImg = juce::Image (juce::Image::ARGB, face.getWidth(), face.getHeight(), true);
    for (int y = 355; y < 478; ++y)
        for (int x = 475; x < 902; ++x)
        {
            auto c = face.getPixelAt (x, y);
            if ((y < 392 || x < 548) && c.getRed() > 110 && (int) c.getRed() - (int) c.getBlue() > 55)
                satImg.setPixelAt (x, y, litRed (c));
        }
    setOpaque (true);
    setSize (defaultW, defaultH);
    setResizable (true, true);
    if (auto* cc = getConstrainer())
        cc->setFixedAspectRatio ((double) faceW / (double) faceH);
    setResizeLimits (minW, minH, maxW, maxH);
    startTimerHz (15); // repaint-on-change only, audio first
    lastSignature = displaySignature();
}
GuttaHeatClipEditor::~GuttaHeatClipEditor() { stopTimer(); }
void GuttaHeatClipEditor::resized() { requestRepaint(); }
juce::Point<float> GuttaHeatClipEditor::design (juce::Point<float> p) const
{ return { p.x * DW / (float) juce::jmax (1, getWidth()),
           p.y * DH / (float) juce::jmax (1, getHeight()) }; }
int GuttaHeatClipEditor::knobAtForTest (juce::Point<int> pos) const
{
    auto d = design (pos.toFloat());
    for (int i = 0; i < 3; ++i)
        if (d.getDistanceFrom ({ knobCx[i], knobCy }) <= knobR + 6.0f)
            return i;
    return -1;
}
void GuttaHeatClipEditor::requestRepaint()
{ ++repaintReqCount; lastSignature = displaySignature(); repaint(); }
juce::String GuttaHeatClipEditor::displaySignature()
{
    juce::String s;
    for (int i = 0; i < 3; ++i)
        s << juce::String (rawP (proc, knobId[i]), 2) << '|';
    float outDb = juce::Decibels::gainToDecibels (proc.getOutLevel(), -60.0f);
    s << (int) std::round (juce::jlimit (-48.0f, 0.0f, outDb) / 3.0f) << '|'
      << proc.getFireZone() << '|' << pressedKnob << '|' << dragKnob
      << '|' << (proc.brainAdopted.load() ? 1 : 0);
    return s;
}
void GuttaHeatClipEditor::timerCallback()
{
    ++timerTicks;
    if (timerTicks % 30 == 0) proc.checkBrainAdoption(); // ~2 s
    if (displaySignature() != lastSignature) requestRepaint();
}
void GuttaHeatClipEditor::mouseMove (const juce::MouseEvent& e)
{ setMouseCursor (knobAtForTest (e.getPosition()) >= 0
                      ? juce::MouseCursor::PointingHandCursor
                      : juce::MouseCursor::NormalCursor); }
void GuttaHeatClipEditor::mouseDown (const juce::MouseEvent& e)
{
    pressedKnob = knobAtForTest (e.getPosition());
    dragKnob = -1;
    if (pressedKnob >= 0 && e.getNumberOfClicks() < 2)
    {
        auto d = design (e.position);
        dragKnob = pressedKnob;
        dragStartX = d.x; dragStartY = d.y;
        dragStartNorm = normP (proc, knobId[dragKnob]);
    }
    requestRepaint();
}
void GuttaHeatClipEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragKnob < 0) return;
    auto d = design (e.position);
    float n = dragStartNorm + ((dragStartY - d.y) + (d.x - dragStartX)) / 220.0f;
    if (e.mods.isShiftDown()) n = dragStartNorm + (n - dragStartNorm) * 0.25f;
    setNorm (proc, knobId[dragKnob], n);
    requestRepaint();
}
void GuttaHeatClipEditor::mouseUp (const juce::MouseEvent&)
{ dragKnob = -1; pressedKnob = -1; requestRepaint(); }
void GuttaHeatClipEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    int k = knobAtForTest (e.getPosition());
    if (k >= 0)
        if (auto* par = proc.apvts.getParameter (knobId[k]))
            par->setValueNotifyingHost (par->convertTo0to1 (factory[k]));
    dragKnob = -1; pressedKnob = k;
    requestRepaint();
}
void GuttaHeatClipEditor::mouseWheelMove (const juce::MouseEvent& e,
                                          const juce::MouseWheelDetails& wheel)
{
    int k = knobAtForTest (e.getPosition());
    if (k < 0 || wheel.deltaY == 0.0f) return;
    float step = (wheel.deltaY > 0.0f ? 1.0f : -1.0f)
               * (e.mods.isShiftDown() ? 0.0025f : 0.01f);
    setNorm (proc, knobId[k], normP (proc, knobId[k]) + step);
    pressedKnob = k;
    requestRepaint();
}
void GuttaHeatClipEditor::paint (juce::Graphics& g)
{
    g.drawImage (cleanFace, getLocalBounds().toFloat());
    paintLive (g);
}
void GuttaHeatClipEditor::paintLive (juce::Graphics& g)
{
    const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
    auto R = [&] (juce::Rectangle<float> d)
    { return juce::Rectangle<float> { d.getX() * sx, d.getY() * sy,
                                      d.getWidth() * sx, d.getHeight() * sy }; };
    const float drive = rawP (proc, "drive"), warmth = rawP (proc, "warmth"),
                output = rawP (proc, "output");

    // Brain connected: his pictured notes light (his pixels only,
    // clipped inside the pictured notes area).
    if (proc.brainAdopted.load())
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (R ({ 500, 68, 380, 47 }).toNearestInt());
        g.drawImage (redFace, getLocalBounds().toFloat());
    }
    // His SAT curve pixels revealed by live level, in his box.
    {
        float outDb = juce::Decibels::gainToDecibels (proc.getOutLevel(), -60.0f);
        float lvl = juce::jlimit (0.0f, 1.0f, (outDb + 48.0f) / 48.0f);
        if (lvl > 0.01f)
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (R ({ 485.0f, 345.0f, 405.0f * lvl, 147.0f })
                                    .toNearestInt());
            g.drawImage (satImg, getLocalBounds().toFloat());
        }
    }
    // His knobs move: his ticks light up to the value, his red
    // pointer rotated to the value. No double knobs/pointers.
    for (int i = 0; i < 3; ++i)
    {
        const float norm = normP (proc, knobId[i]);
        const float ang = -135.0f + 270.0f * norm;
        const bool hot = (i == pressedKnob || i == dragKnob);
        {
            juce::Graphics::ScopedSaveState save (g);
            if (! hot)
            {
                juce::Path wedge;
                wedge.addPieSegment (R ({ knobCx[i] - 68, knobCy - 68, 136, 136 }),
                                     juce::degreesToRadians (-135.0f),
                                     juce::degreesToRadians (ang), 0.0f);
                g.reduceClipRegion (wedge);
            }
            auto t = juce::AffineTransform::translation (knobCx[i] - 80.0f,
                                                         knobCy - 80.0f)
                         .followedBy (juce::AffineTransform::scale (sx, sy));
            g.drawImageTransformed (tickImg[i], t);
        }
        auto t = juce::AffineTransform::translation (knobCx[i] - 80.0f,
                                                     knobCy - 80.0f)
                     .followedBy (juce::AffineTransform::rotation (
                         juce::degreesToRadians (ang - bakedAng),
                         knobCx[i], knobCy))
                     .followedBy (juce::AffineTransform::scale (sx, sy));
        g.drawImageTransformed (pointerImg[i], t);
    }
    // Live numbers only, inside his readout strip, his colour.
    auto readout = [&] (juce::Rectangle<float> box, const juce::String& t,
                        float px = 21.0f)
    {
        g.setColour (juce::Colour (0xffffb347));
        g.setFont (juce::Font (juce::FontOptions (px * sx, juce::Font::bold)));
        g.drawText (t, R (box).toNearestInt(), juce::Justification::centred, false);
    };
    readout ({ 505, 292, 140, 33 }, signedDb (drive));
    readout ({ 646, 292, 174, 33 },
             juce::String (warmth, 1) + " dB / "
                 + juce::String (GuttaHeatClipProcessor::warmthLinear (warmth), 2),
             20.0f);
    readout ({ 820, 292, 100, 33 }, signedDb (output));
}
