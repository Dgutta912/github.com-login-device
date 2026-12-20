#include "PluginEditor.h"
#include <FaceArtData.h>
#include <cmath>
// His art drawn first (byte-identical JPG), live overlays only on
// pictured spots. Hits:
// Regions: 1 preset,2 A,3 B,4 ZERO,5 LEARN,6 SC1 solo,7 SC2 solo,
// 8 SC1 pill (sc1on), 9 SC2 pill (sc2on), 10..16 knobs Mud..Air,
// 20..26 band solos, 30 Breathe solo, 31 Breathe slider,
// 32 Output slider, 33 OPEN, 34 producer box/COVERED/plaque (=OPEN).
namespace
{
    constexpr float DW = 1280.0f, DH = 800.0f;
    // Pictured knob centres measured off the art (1280x800). The old
    // evenly-spaced hits drifted off the art (AIR hit sat left of it).
    constexpr float knobX[7] = { 105, 283, 460, 635, 811, 987, 1166 };
    juce::Rectangle<float> designRect (int r)
    {
        switch (r)
        {
            case 1: return { 30, 93, 415, 48 };
            case 2: return { 468, 93, 55, 48 };
            case 3: return { 528, 93, 55, 48 };
            case 4: return { 830, 93, 145, 48 };
            case 5: return { 990, 93, 260, 48 };
            case 6: return { 207, 188, 36, 36 };
            case 7: return { 738, 188, 36, 36 };
            case 8: return { 45, 173, 160, 36 };    // SC1 VOCAL pill
            case 9: return { 782, 173, 161, 36 };   // SC2 KICK pill
            case 30: return { 145, 645, 45, 54 };
            case 31: return { 195, 662, 290, 40 };
            case 32: return { 745, 662, 320, 40 };
            case 33: return { 1085, 728, 165, 50 };
            case 34: return { 26, 714, 796, 70 };   // producer+COVERED+plaque
            default: break;
        }
        if (r >= 10 && r < 17) return { knobX[r - 10] - 48, 524, 96, 96 };
        if (r >= 20 && r < 27) return { knobX[r - 20] - 38, 612, 76, 30 };
        return {};
    }
    const char* bandIdFor (int b) { return GuttaPreciseCutProcessor::bandId (b); }
}
GuttaPreciseCutEditor::GuttaPreciseCutEditor (GuttaPreciseCutProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setOpaque (true);
    face = juce::ImageCache::getFromMemory (BinaryData::FaceArt_jpg, BinaryData::FaceArt_jpgSize);
    setResizable (true, true);
    setResizeLimits (768, 480, 1280, 800);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (DW / DH);
    setSize (1024, 640);
    lastSig = displaySignature();
    startTimerHz (30);
}
juce::Rectangle<float> GuttaPreciseCutEditor::regionRect (int r) const
{
    auto d = designRect (r);
    const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
    return { d.getX() * sx, d.getY() * sy, d.getWidth() * sx, d.getHeight() * sy };
}
int GuttaPreciseCutEditor::regionAt (juce::Point<int> pos) const
{
    const int regions[] = { 1,2,3,4,5,6,7,8,9,30,31,32,33,34,
        10,11,12,13,14,15,16, 20,21,22,23,24,25,26 };
    for (int r : regions)
        if (regionRect (r).contains (pos.toFloat())) return r;
    return -1;
}
void GuttaPreciseCutEditor::setParam (const char* id, float v)
{ if (auto* par = proc.apvts.getParameter (id)) par->setValueNotifyingHost (par->convertTo0to1 (v)); }
float GuttaPreciseCutEditor::getParam (const char* id) const
{ auto* v = proc.apvts.getRawParameterValue (id); return v ? v->load() : 0.0f; }
void GuttaPreciseCutEditor::mouseMove (const juce::MouseEvent& e)
{ setMouseCursor (regionAt (e.getPosition()) >= 0 ? juce::MouseCursor::PointingHandCursor
                                                  : juce::MouseCursor::NormalCursor); }
void GuttaPreciseCutEditor::mouseDown (const juce::MouseEvent& e)
{
    pressedRegion = dragRegion = regionAt (e.getPosition());
    repaint();
    dragStartY = (float) e.getPosition().y;
    if (dragRegion >= 10 && dragRegion < 17) dragStartVal = getParam (bandIdFor (dragRegion - 10));
    else if (dragRegion == 31 || dragRegion == 32)
    {
        auto rect = regionRect (dragRegion);
        const float t = juce::jlimit (0.0f, 1.0f, ((float) e.getPosition().x - rect.getX()) / rect.getWidth());
        if (dragRegion == 31) setParam ("breathe", -10.0f + t * 20.0f);
        else setParam ("output", -9.0f + t * 18.0f);
    }
}
void GuttaPreciseCutEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragRegion >= 10 && dragRegion < 17)
    {
        const float dy = dragStartY - (float) e.getPosition().y;
        const float scale = 18.0f / (200.0f * (float) getHeight() / DH);
        setParam (bandIdFor (dragRegion - 10), juce::jlimit (-9.0f, 9.0f, dragStartVal + dy * scale));
    }
    else if (dragRegion == 31 || dragRegion == 32)
    {
        auto rect = regionRect (dragRegion);
        const float t = juce::jlimit (0.0f, 1.0f, ((float) e.getPosition().x - rect.getX()) / rect.getWidth());
        if (dragRegion == 31) setParam ("breathe", -10.0f + t * 20.0f);
        else setParam ("output", -9.0f + t * 18.0f);
    }
    repaint();
}
void GuttaPreciseCutEditor::mouseUp (const juce::MouseEvent& e)
{
    const int r = regionAt (e.getPosition());
    if (r == pressedRegion)
    {
        switch (r)
        {
            case 1:
            {
                // Pictured dropdown: real pick menu by name (functional
                // popup; face stays the single drawImage).
                juce::PopupMenu menu;
                for (int i = 0; i < GuttaPreciseCutProcessor::numPresets; ++i)
                    menu.addItem (i + 1, GuttaPreciseCutProcessor::presetName (i),
                                  true, (int) getParam ("preset") == i);
                juce::Component::SafePointer<GuttaPreciseCutEditor> self (this);
                menu.showMenuAsync (juce::PopupMenu::Options()
                                        .withTargetComponent (this)
                                        .withTargetScreenArea (localAreaToGlobal (
                                            regionRect (1).toNearestInt())),
                    [self] (int picked)
                    { if (self != nullptr && picked > 0)
                          self->proc.applyPreset (picked - 1); });
                break;
            }
            case 2: if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f); break;
            case 3: if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f); break;
            case 4: proc.zeroAll(); proc.editorCovered = 1; break;
            case 5: proc.editorCovered = 1; proc.startLearn(); break;
            case 6: proc.setSolo (proc.solo.load() == GuttaPreciseCutProcessor::SoloSc1 ? -1 : GuttaPreciseCutProcessor::SoloSc1); break;
            case 7: proc.setSolo (proc.solo.load() == GuttaPreciseCutProcessor::SoloSc2 ? -1 : GuttaPreciseCutProcessor::SoloSc2); break;
            case 8: setParam ("sc1on", getParam ("sc1on") > 0.5f ? 0.0f : 1.0f); break;
            case 9: setParam ("sc2on", getParam ("sc2on") > 0.5f ? 0.0f : 1.0f); break;
            case 30: proc.setSolo (proc.solo.load() == GuttaPreciseCutProcessor::SoloBreathe ? -1 : GuttaPreciseCutProcessor::SoloBreathe); break;
            case 34:
            case 33:
                if (proc.learnState.load() == 2)
                    proc.editorCovered = proc.editorCovered.load() ? 0 : 1;
                break;
            default:
                if (r >= 20 && r < 27)
                    proc.setSolo (proc.solo.load() == r - 20 ? -1 : r - 20);
                break;
        }
    }
    pressedRegion = dragRegion = -1;
    repaint();
}
void GuttaPreciseCutEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int r = regionAt (e.getPosition());
    if (r >= 10 && r < 17) setParam (bandIdFor (r - 10), 0.0f);
    else if (r == 31) setParam ("breathe", 0.0f);
    else if (r == 32) setParam ("output", 0.0f);
    repaint();
}
juce::String GuttaPreciseCutEditor::displaySignature() const
{
    juce::String s;
    for (int b = 0; b < 7; ++b)
        s << juce::String (getParam (bandIdFor (b)), 2) << '|'
          << juce::String (proc.bandLevelDb[b].load(), 0) << '|';
    s << juce::String (getParam ("breathe"), 2) << '|'
      << juce::String (getParam ("output"), 2) << '|'
      << (int) getParam ("preset") << '|' << (int) getParam ("ab") << '|'
      << (int) getParam ("sc1on") << '|' << (int) getParam ("sc2on") << '|'
      << proc.solo.load() << '|' << proc.learnState.load() << '|'
      << juce::String (proc.learnProgress.load(), 3) << '|'
      << juce::String (proc.inLevelDb.load(), 0) << '|'
      << juce::String (proc.outLevelDb.load(), 0) << '|'
      << proc.editorCovered.load() << '|' << pressedRegion << '|' << dragRegion;
    return s;
}
void GuttaPreciseCutEditor::timerCallback()
{
    ++timerTicks;
    auto sig = displaySignature();
    if (sig != lastSig) { lastSig = sig; ++repaintReqCount; repaint(); }
}
void GuttaPreciseCutEditor::paint (juce::Graphics& g)
{
    ++paintCount;
    paintClipArea += (long long) getWidth() * getHeight();
    if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
    const float sx = (float) getWidth() / DW;
    auto font = [&] (float px, bool bold) {
        return juce::Font (juce::FontOptions (px * sx).withStyle (bold ? "Bold" : "Regular")); };
    const auto red = juce::Colour (0xffff3b30);
    const auto gold = juce::Colour (0xffd8b878);
    const auto panel = juce::Colour (0xff141414);
    // Version (pictured top-right, was baked v1.0.21)
    { auto r = dr (1190, 36, 68, 26); g.setColour (panel); g.fillRect (r);
      g.setColour (juce::Colours::white); g.setFont (font (17, false));
      g.drawText ("v" + juce::String (GuttaPreciseCutProcessor::version), r,
                  juce::Justification::centredRight, false); }
    // Preset name (pictured dropdown)
    { auto r = dr (38, 99, 400, 36); g.setColour (panel); g.fillRoundedRectangle (r, 6.0f * sx);
      g.setColour (juce::Colours::white); g.setFont (font (24, false));
      g.drawText (GuttaPreciseCutProcessor::presetName ((int) getParam ("preset")),
                  r.reduced (14.0f * sx, 0), juce::Justification::centredLeft, false);
      juce::Path tri; auto tc = dr (408, 117, 0, 0).getTopLeft();
      tri.addTriangle (tc.x - 9 * sx, tc.y - 6 * sx, tc.x + 9 * sx, tc.y - 6 * sx, tc.x, tc.y + 7 * sx);
      g.setColour (gold); g.fillPath (tri); }
    // A / B lights
    for (int b = 0; b < 2; ++b)
    { auto r = dr (b ? 528 : 468, 95, 55, 44);
      const bool active = (getParam ("ab") > 0.5f) == (b == 1);
      g.setColour (active ? red : juce::Colour (0xff2a2a2a));
      g.fillRoundedRectangle (r, 8.0f * sx);
      g.setColour (active ? juce::Colours::white : juce::Colour (0xffaaaaaa));
      g.setFont (font (24, true));
      g.drawText (b ? "B" : "A", r, juce::Justification::centred, false); }
    // LEARN button state + progress (pictured button)
    { auto r = dr (994, 97, 252, 40);
      const int ls = proc.learnState.load();
      g.setColour (ls == 2 ? juce::Colour (0xff1e7a3c)
                           : ls == 1 ? juce::Colour (0xff7a1610) : red);
      g.fillRoundedRectangle (r, 8.0f * sx);
      if (ls == 1) { g.setColour (red);
          g.fillRoundedRectangle (r.withWidth (r.getWidth()
              * juce::jlimit (0.0f, 1.0f, proc.learnProgress.load())), 8.0f * sx); }
      g.setColour (juce::Colours::white); g.setFont (font (24, true));
      g.drawText (ls == 1 ? "LEARNING " + juce::String (juce::roundToInt (proc.learnProgress.load() * 100.0f)) + "%"
                  : ls == 2 ? "LEARNED" : ls == 3 ? "NO SIGNAL" : "LEARN",
                  r, juce::Justification::centred, false); }
    // SC pills dots + S solo lights (pictured pills/buttons)
    for (int sc = 0; sc < 2; ++sc)
    { auto c = dr (sc ? 800 : 63, 191, 0, 0).getTopLeft();
      const bool on = getParam (sc ? "sc2on" : "sc1on") > 0.5f;
      g.setColour (on ? juce::Colour (0xff37d67a) : juce::Colour (0xff777777));
      g.fillEllipse (c.x - 7 * sx, c.y - 7 * sx, 14 * sx, 14 * sx);
      auto sr = regionRect (sc ? 7 : 6);
      const bool soloOn = proc.solo.load() == (sc ? GuttaPreciseCutProcessor::SoloSc2
                                                  : GuttaPreciseCutProcessor::SoloSc1);
      if (soloOn) { g.setColour (red); g.fillRoundedRectangle (sr, 6.0f * sx);
          g.setColour (juce::Colours::white); g.setFont (font (20, true));
          g.drawText ("S", sr, juce::Justification::centred, false); } }
    // EQ curve on the pictured dot grid (freq order L->R) + red-dot
    // row lights by live band level.
    { static const int order[7] = { 4, 3, 0, 1, 2, 5, 6 }; // Punch Warmth Mud Boxy Harsh Presence Air
      static const float xs[7] = { 70, 210, 350, 490, 630, 770, 905 };
      juce::Path curve;
      for (int i = 0; i < 7; ++i)
      { const float v = juce::jlimit (-9.0f, 9.0f, getParam (bandIdFor (order[i])));
        auto pt = dr (xs[i], 305.0f - v * 8.5f, 0, 0).getTopLeft();
        if (i == 0) curve.startNewSubPath (pt); else curve.lineTo (pt);
        g.setColour (red); g.fillEllipse (pt.x - 6 * sx, pt.y - 6 * sx, 12 * sx, 12 * sx); }
      g.setColour (red.withAlpha (0.85f));
      g.strokePath (curve, juce::PathStrokeType (3.0f * sx));
      for (int i = 0; i < 7; ++i)
      { const float lvl = proc.bandLevelDb[order[i]].load();
        const float a = juce::jlimit (0.15f, 1.0f, (lvl + 45.0f) / 40.0f);
        auto c = dr (xs[i], 396, 0, 0).getTopLeft();
        g.setColour (red.withAlpha (a));
        g.fillEllipse (c.x - 7 * sx, c.y - 7 * sx, 14 * sx, 14 * sx); } }
    // LEVELS meters + LED (pictured bars)
    for (int m = 0; m < 2; ++m)
    { auto r = dr (m ? 1142 : 1066, 214, 44, 206);
      g.setColour (juce::Colour (0xff0a0a0a)); g.fillRect (r);
      const float db = m ? proc.outLevelDb.load() : proc.inLevelDb.load();
      const float t = juce::jlimit (0.0f, 1.0f, (db + 36.0f) / 36.0f);
      const int segs = 24, lit = juce::roundToInt (t * (float) segs);
      for (int i = 0; i < lit; ++i)
      { const float y = r.getBottom() - r.getHeight() * (float) (i + 1) / (float) segs;
        g.setColour (i > 20 ? red : i > 16 ? juce::Colour (0xffffb020)
                                           : juce::Colour (0xff37d67a));
        g.fillRect (r.getX() + 3 * sx, y + 1.0f,
                    r.getWidth() - 6 * sx, r.getHeight() / (float) segs - 2.0f); } }
    { auto c = dr (1228, 190, 0, 0).getTopLeft();
      const bool hot = proc.outLevelDb.load() > -1.0f;
      g.setColour (hot ? red : juce::Colour (0xff5a1a16));
      g.fillEllipse (c.x - 9 * sx, c.y - 9 * sx, 18 * sx, 18 * sx); }
    // Knob pointers + numbers + SOLO lights (pictured knobs)
    for (int b = 0; b < 7; ++b)
    { const float v = juce::jlimit (-9.0f, 9.0f, getParam (bandIdFor (b)));
      auto c = dr (knobX[b], 568, 0, 0).getTopLeft();
      g.setColour (juce::Colour (0xff180808));
      g.fillEllipse (c.x - 25 * sx, c.y - 25 * sx, 50 * sx, 50 * sx);
      const float ang = juce::degreesToRadians (v / 9.0f * 135.0f);
      juce::Point<float> tip (c.x + std::sin (ang) * 20.0f * sx,
                              c.y - std::cos (ang) * 20.0f * sx);
      g.setColour (red); g.drawLine ({ c, tip }, 4.0f * sx);
      g.setColour (gold); g.fillEllipse (c.x - 4 * sx, c.y - 4 * sx, 8 * sx, 8 * sx);
      auto nr = dr (knobX[b] - 32, 594, 64, 22);
      g.setColour (panel); g.fillRect (nr);
      g.setColour (red); g.setFont (font (19, true));
      g.drawText (juce::String (v, 1), nr, juce::Justification::centred, false);
      if (proc.solo.load() == b)
      { auto sr = regionRect (20 + b);
        g.setColour (red); g.fillRoundedRectangle (sr, 6.0f * sx);
        g.setColour (juce::Colours::white); g.setFont (font (17, true));
        g.drawText ("SOLO", sr, juce::Justification::centred, false); } }
    // Breathe S solo light
    if (proc.solo.load() == GuttaPreciseCutProcessor::SoloBreathe)
    { auto sr = regionRect (30); g.setColour (red);
      g.fillRoundedRectangle (sr, 8.0f * sx);
      g.setColour (juce::Colours::white); g.setFont (font (24, true));
      g.drawText ("S", sr, juce::Justification::centred, false); }
    // Breathe / Output slider thumbs + numbers (pictured tracks)
    for (int sl = 0; sl < 2; ++sl)
    { const float lo = sl ? -9.0f : -10.0f, hi = sl ? 9.0f : 10.0f;
      const float v = juce::jlimit (lo, hi, getParam (sl ? "output" : "breathe"));
      auto track = dr (sl ? 750 : 200, 658, 310, 44);
      g.setColour (panel); g.fillRoundedRectangle (track, 8.0f * sx);
      const float t = (v - lo) / (hi - lo);
      const float cx = track.getX() + 16 * sx + t * (track.getWidth() - 32 * sx);
      g.setColour (juce::Colour (0xff3a0d0d));
      g.fillRect (track.getX() + 8 * sx, track.getCentreY() - 2 * sx,
                  track.getWidth() - 16 * sx, 4 * sx);
      auto thumb = juce::Rectangle<float> (cx - 15 * sx, track.getY() + 4 * sx, 30 * sx, 36 * sx);
      g.setColour (juce::Colour (0xff2c2c2c)); g.fillRoundedRectangle (thumb, 5.0f * sx);
      g.setColour (red); g.fillRect (cx - 2 * sx, thumb.getY() + 3 * sx, 4 * sx, 26 * sx);
      auto nr = dr (sl ? 1072 : 518, 668, 64, 28);
      g.setColour (panel); g.fillRect (nr);
      g.setColour (juce::Colours::white); g.setFont (font (23, false));
      g.drawText (juce::String (v, 1), nr, juce::Justification::centred, false); }
    // COVERED pill + OPEN/CLOSE (pictured producer box/button)
    { const bool covered = proc.editorCovered.load() != 0;
      auto pill = dr (372, 732, 120, 26);
      g.setColour (covered ? juce::Colour (0xff2a2a2a) : juce::Colour (0xff1e7a3c));
      g.fillRoundedRectangle (pill, 14.0f * sx);
      g.setColour (juce::Colours::white); g.setFont (font (14, true));
      g.drawText (covered ? "COVERED" : "OPEN", pill, juce::Justification::centred, false);
      auto ob = dr (1089, 732, 157, 42);
      g.setColour (juce::Colour (0xff2c2c2c)); g.fillRoundedRectangle (ob, 8.0f * sx);
      g.setColour (juce::Colours::white); g.setFont (font (24, false));
      g.drawText (covered ? "OPEN" : "CLOSE", ob, juce::Justification::centred, false); }
    // Pressed highlight over whichever pictured control is down
    if (pressedRegion >= 0)
    { auto r = regionRect (pressedRegion);
      g.setColour (juce::Colours::white.withAlpha (0.22f));
      g.fillRoundedRectangle (r, 8.0f * sx);
      g.setColour (red); g.drawRoundedRectangle (r, 8.0f * sx, 3.0f * sx); }
}

void GuttaPreciseCutEditor::mouseWheelMove (const juce::MouseEvent& e,
                                            const juce::MouseWheelDetails& w)
{
    const int r = regionAt (e.getPosition());
    if (r >= 10 && r < 17)
        setParam (bandIdFor (r - 10), juce::jlimit (-9.0f, 9.0f,
            getParam (bandIdFor (r - 10)) + (float) w.deltaY * 4.5f));
    else if (r == 31)
        setParam ("breathe", juce::jlimit (-10.0f, 10.0f,
            getParam ("breathe") + (float) w.deltaY * 5.0f));
    else if (r == 32)
        setParam ("output", juce::jlimit (-9.0f, 9.0f,
            getParam ("output") + (float) w.deltaY * 4.5f));
    repaint();
}
