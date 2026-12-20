#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Overlay geometry measured off Gutta's art (1376x731 design px):
// knob centres DRIVE(502,615) WARMTH(682,615) OUT(874,615) r~65,
// baked pointers all point right (norm ~0.83 = 16.0/-4.0/+0.0 spots);
// readout strip digit boxes y284..320; SAT curve plateau y402.
namespace
{
    constexpr float DW = 1376.0f, DH = 731.0f;
    const char* knobId[3] = { "drive", "warmth", "output" };
    const float knobCx[3] = { 502.0f, 682.0f, 874.0f };
    constexpr float knobCy = 619.0f, knobR = 65.0f;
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
}
GuttaHeatClipEditor::GuttaHeatClipEditor (GuttaHeatClipProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      face (juce::ImageCache::getFromMemory (
          BinaryData::gutta_mixtape_face_jpg,
          BinaryData::gutta_mixtape_face_jpgSize))
{
    jassert (face.isValid());
    setOpaque (true);
    setSize (defaultW, defaultH);
    setResizable (true, true);
    if (auto* cc = getConstrainer())
        cc->setFixedAspectRatio ((double) faceW / (double) faceH);
    setResizeLimits (minW, minH, maxW, maxH);
    resized();
    // No wasShowing gate: lights/numbers start NOW.
    startTimerHz (15);
    lastSignature = displaySignature();
}
GuttaHeatClipEditor::~GuttaHeatClipEditor() { stopTimer(); }
void GuttaHeatClipEditor::resized()
{
    if (face.isValid() && getWidth() > 0 && getHeight() > 0)
        scaledFace = (getWidth() == faceW && getHeight() == faceH)
            ? face : face.rescaled (getWidth(), getHeight(),
                                    juce::Graphics::highResamplingQuality);
    requestRepaint();
}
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
    // Repaint-on-change ONLY.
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
    requestRepaint(); // pressed light under the finger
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
    if (scaledFace.isValid()) g.drawImageAt (scaledFace, 0, 0);
    else if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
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

    // Live numbers: cover ONLY the pictured digit boxes in the strip.
    auto readout = [&] (juce::Rectangle<float> box, const juce::String& t, float px = 25.0f)
    {
        g.setColour (juce::Colour (0xff14100c));
        g.fillRoundedRectangle (R (box), 4.0f * sx);
        g.setColour (juce::Colour (0xffffb347));
        g.setFont (juce::Font (juce::FontOptions (px * sx, juce::Font::bold)));
        g.drawText (t, R (box).toNearestInt(), juce::Justification::centred, false);
    };
    readout ({ 505, 300, 140, 34 }, signedDb (drive));
    readout ({ 646, 300, 174, 34 },
             juce::String (warmth, 1) + " dB / "
                 + juce::String (GuttaHeatClipProcessor::warmthLinear (warmth), 2), 23.0f);
    readout ({ 820, 300, 100, 34 }, signedDb (output));

    // Live level segment on the pictured SAT curve plateau.
    float outDb = juce::Decibels::gainToDecibels (proc.getOutLevel(), -60.0f);
    float lvl = juce::jlimit (0.0f, 1.0f, (outDb + 48.0f) / 48.0f);
    if (lvl > 0.01f)
    {
        auto a = juce::Point<float> (522.0f * sx, 402.0f * sy);
        auto b = juce::Point<float> ((522.0f + 378.0f * lvl) * sx, 402.0f * sy);
        g.setColour (juce::Colour (0x66ff5a1f));
        g.drawLine ({ a, b }, 9.0f * sx);
        g.setColour (juce::Colour (0xffffd27a));
        g.drawLine ({ a, b }, 3.5f * sx);
    }
    // Brain connected: pictured notes glow (chain present, fp matched).
    if (proc.brainAdopted.load())
    {
        g.setColour (juce::Colour (0x33ff3b1f));
        g.fillRoundedRectangle (R ({ 470, 48, 440, 78 }), 18.0f * sx);
    }

    // Knobs: cover baked right-pointing pointer, draw live pointer +
    // tick-ring arc light. Angle from parameter norm: -135..+135 deg
    // (drive 0 = top, warmth -4 / out 0 = near 3 o'clock, as pictured).
    for (int i = 0; i < 3; ++i)
    {
        const float cx = knobCx[i] * sx, cy = knobCy * sy, r = knobR * sx;
        const bool hot = (i == pressedKnob || i == dragKnob);
        // baked pointer cover (dark, blends with knob face)
        g.setColour (juce::Colour (0xff171310));
        g.drawLine (cx, cy, cx + r * 0.88f, cy + 2.0f * sy, 9.0f * sx);
        // arc light on pictured tick ring
        float norm = normP (proc, knobId[i]);
        juce::Path arc;
        arc.addCentredArc (cx, cy, r * 0.90f, r * 0.90f, 0.0f,
                           juce::degreesToRadians (-135.0f),
                           juce::degreesToRadians (-135.0f + 270.0f * norm),
                           true);
        g.setColour (hot ? juce::Colour (0xffffd27a)
                         : juce::Colour (0xccff3b1f));
        g.strokePath (arc, juce::PathStrokeType (hot ? 5.0f * sx : 3.5f * sx));
        // live pointer
        float ang = juce::degreesToRadians (-135.0f + 270.0f * norm);
        auto tip = juce::Point<float> (cx + std::sin (ang) * r * 0.70f,
                                       cy - std::cos (ang) * r * 0.70f);
        g.setColour (juce::Colour (0x66ff3b1f));
        g.drawLine ({ { cx, cy }, tip }, 11.0f * sx);
        g.setColour (hot ? juce::Colour (0xffffe6a3)
                         : juce::Colour (0xffff5a3c));
        g.drawLine ({ { cx, cy }, tip }, 5.0f * sx);
        g.fillEllipse (cx - 5.0f * sx, cy - 5.0f * sy, 10.0f * sx, 10.0f * sy);
    }
}
