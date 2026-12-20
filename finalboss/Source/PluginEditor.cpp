#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Gutta's exact art + live overlay only (2026-12-20). FaceArt.jpg
// byte-identical; overlay = pointers/numbers/lights/meters/state
// words, red/gold/green, no blue, no debug markers. Boss DSP and
// learned numbers hands-off: editor reads state, never solves.
static const float knobX[6] = {181,377,574,770,967,1150};
static const float knobY = 652.0f;
static const char* knobId[6] = {"tone","punch","width","clip","push","taste"};
static const char* muteId[6] = {"muteTone","mutePunch","muteWidth","muteClip","mutePush","muteTaste"};
static void setP (FinalBossProcessor& p, const char* id, float v)
{ if (auto* par = p.apvts.getParameter (id)) par->setValueNotifyingHost (par->convertTo0to1 (v)); }
static float knobNorm (FinalBossProcessor& p, int i)
{ float v = p.apvts.getRawParameterValue (knobId[i])->load();
  if (i==0||i==5) return (v+5)/10.0f; if (i==2) return v/200.0f; if (i==3) return v/12.0f; return v/10.0f; }
static void setKnobNorm (FinalBossProcessor& p, int i, float n)
{ n = juce::jlimit (0.0f,1.0f,n);
  float v = (i==0||i==5)? n*10-5 : i==2? n*200 : i==3? n*12 : n*10; setP (p, knobId[i], v); }
// Face numbers are display offsets from raw params (processor report
// law): Tone-1.2 Punch-6.4 Width-112 Clip-2.8 Push-5.2, Tester raw.
static juce::String knobFaceText (FinalBossProcessor& p, int i)
{ float v = p.apvts.getRawParameterValue (knobId[i])->load();
  auto s1 = [] (float x) { if (std::abs (x) < 0.05f) x = 0.0f;
      return juce::String (x > 0 ? "+" : "") + juce::String (x, 1); };
  switch (i) {
    case 0: return "TONE: " + s1 (v - 1.2f);
    case 1: return "PUNCH: " + s1 (v - 6.4f);
    case 2: return "WIDTH: " + juce::String ((int) std::round (v - 112.0f)) + "%";
    case 3: return "CLIP: " + juce::String (juce::jmax (0.0f, v - 2.8f), 1) + " dB";
    case 4: return "PUSH: " + s1 (v - 5.2f);
    default: return "TESTER: " + s1 (v); } }

FinalBossEditor::FinalBossEditor (FinalBossProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    face = juce::ImageCache::getFromMemory (BinaryData::FaceArt_jpg, BinaryData::FaceArt_jpgSize);
    setOpaque (true); setSize (1000, 562); setResizable (true, true);
    setResizeLimits (672, 378, 1152, 648);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (1344.0 / 756.0);
    lastFace = makeFaceState(); faceValid = true;
    startTimerHz (20); // repaint-on-change poll, no idle burn
}
FinalBossEditor::FaceState FinalBossEditor::makeFaceState() const
{
    FaceState f;
    for (int i = 0; i < 6; ++i)
    { f.params[i] = proc.apvts.getRawParameterValue (knobId[i])->load();
      f.mutes[i] = proc.apvts.getRawParameterValue (muteId[i])->load() > 0.5f; }
    f.ab = proc.apvts.getRawParameterValue ("ab")->load() > 0.5f ? 1 : 0;
    f.ls = proc.learnState.load();
    f.pct = (int) (proc.learnProgress.load() * 100.0f);
    f.profile = (int) proc.apvts.getRawParameterValue ("profile")->load();
    f.monitor = (int) proc.apvts.getRawParameterValue ("monitor")->load();
    f.delivery = (int) proc.apvts.getRawParameterValue ("delivery")->load();
    f.pressed = pressed; f.width = getWidth(); f.producerOpen = producerOpen;
    f.grQ = (int) std::round (proc.grDb.load() * 4.0f);
    f.outQ = (int) std::round (proc.outLevel.load() * 2.0f);
    f.lufsQ = (int) std::round (proc.lufs.load() * 2.0f);
    for (int i = 0; i < 24; ++i)
        f.bandQ[i] = (int) std::round (proc.outBands[i].load() * 2.0f);
    return f;
}
void FinalBossEditor::timerCallback()
{
    auto now = makeFaceState();
    if (! faceValid || now != lastFace) repaint(); // on-change only
    lastFace = now; faceValid = true;
}
void FinalBossEditor::paint (juce::Graphics& g)
{
    g.drawImage (face, getLocalBounds().toFloat()); // HIS art, exact.
    const float s = getWidth() / 1344.0f;
    juce::Graphics::ScopedSaveState save (g);
    g.addTransform (juce::AffineTransform::scale (s));
    using Col = juce::Colour;
    const Col gold (0xffd8a848), red (0xffe02a2a), green (0xff2ee66b),
              white (0xfff2f2f2), dark (0xe6141414), grey (0xff3a3a3a);
    auto pill = [&] (juce::Rectangle<float> r, Col fill, Col border)
    { g.setColour (fill); g.fillRoundedRectangle (r, 7.0f);
      g.setColour (border); g.drawRoundedRectangle (r, 7.0f, 1.6f); };
    auto text = [&] (const juce::String& t, juce::Rectangle<float> r,
                     float size, Col c, juce::Justification j = juce::Justification::centred)
    { g.setColour (c); g.setFont (juce::Font (juce::FontOptions (size, juce::Font::bold)));
      g.drawText (t, r, j, false); };
    auto param = [this] (const char* id)
    { return proc.apvts.getRawParameterValue (id)->load(); };
    const int ls = proc.learnState.load();
    const int pct = juce::jlimit (0, 100, (int) (proc.learnProgress.load() * 100.0f));

    // Profile word live.
    { static const char* names[3] = { "2-TRACK+VOX", "FULL MIX", "STEMS" };
      int idx = juce::jlimit (0, 2, (int) param ("profile"));
      pill ({ 546, 68, 238, 36 }, dark, gold.withAlpha (0.55f));
      text (names[idx], { 546, 68, 238, 36 }, 20.0f, white); }
    // LEARN state word.
    { Col fill = ls == 2 ? green : ls == 1 ? Col (0xffe8a020) : ls == 3 ? red : grey;
      juce::String t = ls == 1 ? "LEARN " + juce::String (pct) + "%"
                     : ls == 2 ? "LEARNED" : ls == 3 ? "NO SIGNAL" : "LEARN";
      pill ({ 796, 60, 104, 52 }, fill, pressed == 20 ? white : gold.withAlpha (0.7f));
      text (t, { 796, 60, 104, 52 }, ls == 1 ? 15.0f : 18.0f,
            ls == 0 ? white : Col (0xff141414)); }
    // ZERO pressed feedback only.
    if (pressed == 21) pill ({ 908, 60, 140, 52 }, red.withAlpha (0.45f), white);
    // A/B lights (active red as pictured, inactive grey).
    { bool b = param ("ab") > 0.5f;
      pill ({ 1064, 62, 46, 48 }, b ? grey : red, pressed == 22 ? white : gold.withAlpha (0.6f));
      text ("A", { 1064, 62, 46, 48 }, 20.0f, white);
      pill ({ 1110, 62, 46, 48 }, b ? red : grey, pressed == 23 ? white : gold.withAlpha (0.6f));
      text ("B", { 1110, 62, 46, 48 }, 20.0f, white); }
    // FINISH: lit while producer panel open, pressed ring.
    if (producerOpen || pressed == 24)
    { pill ({ 1165, 62, 150, 48 }, Col (0xffe8a020).withAlpha (producerOpen ? 0.85f : 0.45f), white);
      text ("FINISH", { 1165, 62, 100, 48 }, 18.0f, Col (0xff141414)); }
    // EQ live curve (outBands) over baked curve.
    { bool any = false;
      for (int i = 0; i < 24; ++i) if (proc.outBands[i].load() > -89.0f) any = true;
      if (any && ! producerOpen)
      { juce::Path curve;
        for (int i = 0; i < 24; ++i)
        { float x = 125.0f + (float) i / 23.0f * 785.0f;
          float db = juce::jlimit (-60.0f, 0.0f, proc.outBands[i].load());
          float y = 452.0f - (db + 60.0f) / 60.0f * 300.0f;
          if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y); }
        g.setColour (red); g.strokePath (curve, juce::PathStrokeType (3.0f)); } }
    // Meters: GR (top-down), TP + LUFS (bottom-up), live.
    { auto bar = [&] (float x, float frac, Col c, bool topDown)
      { pill ({ x, 168, 28, 284 }, Col (0xf20a0a0a), gold.withAlpha (0.35f));
        float h = juce::jlimit (0.0f, 1.0f, frac) * 276.0f;
        g.setColour (c);
        g.fillRect (x + 4.0f, topDown ? 172.0f : 448.0f - h, 20.0f, h); };
      bar (1012.0f, -proc.grDb.load() / 6.0f, red, true);
      bar (1094.0f, (proc.outLevel.load() + 12.0f) / 12.0f, white, false);
      bar (1174.0f, (proc.lufs.load() + 24.0f) / 18.0f, gold, false); }
    // MONITOR + delivery words live.
    { static const char* mon[5] = { "MAIN", "MONO", "PHONE", "CAR", "DELTA" };
      int m = juce::jlimit (0, 4, (int) param ("monitor"));
      pill ({ 182, 484, 72, 38 }, red, pressed == 25 ? white : gold.withAlpha (0.6f));
      text (mon[m], { 182, 484, 72, 38 }, m == 2 || m == 4 ? 15.0f : 17.0f, white);
      bool club = param ("delivery") > 0.5f;
      pill ({ 1095, 484, 155, 38 }, dark, pressed == 26 ? white : gold.withAlpha (0.6f));
      text (club ? "CLUB" : "STREAM", { 1095, 484, 155, 38 }, 18.0f, red); }
    // Knobs: live gold pointer + live number; MUTE light when muted.
    for (int i = 0; i < 6; ++i)
    { float cx = knobX[i];
      float a = juce::degreesToRadians (-135.0f
          + juce::jlimit (0.0f, 1.0f, knobNorm (proc, i)) * 270.0f);
      bool down = dragKnob == i;
      g.setColour (down ? white : gold);
      g.drawLine (cx + std::sin (a) * 16.0f, knobY - std::cos (a) * 16.0f,
                  cx + std::sin (a) * 44.0f, knobY - std::cos (a) * 44.0f,
                  down ? 5.0f : 4.0f);
      g.fillEllipse (cx + std::sin (a) * 44.0f - 4.5f,
                     knobY - std::cos (a) * 44.0f - 4.5f, 9.0f, 9.0f);
      pill ({ cx - 72.0f, 696, 144, 30 }, dark, gold.withAlpha (0.35f));
      text (knobFaceText (proc, i), { cx - 72.0f, 696, 144, 30 }, 19.0f, white);
      if (param (muteId[i]) > 0.5f)
      { g.setColour (red); g.fillEllipse (knobX[i] + 58.0f, 623.0f, 36.0f, 36.0f);
        g.setColour (white); g.drawEllipse (knobX[i] + 58.0f, 623.0f, 36.0f, 36.0f, 2.0f); }
      else if (pressed == 30 + i)
      { g.setColour (white); g.drawEllipse (knobX[i] + 54.0f, 619.0f, 44.0f, 44.0f, 2.5f); } }
    // Producer panel over EQ spot (FINISH), readable, his report.
    if (producerOpen)
    { pill ({ 110, 140, 820, 325 }, Col (0xf21a0505), red);
      text ("PRODUCER IN THE ROOM", { 136, 152, 768, 34 }, 24.0f, red,
            juce::Justification::centredLeft);
      auto lines = proc.producerReportLines();
      float y = 196.0f;
      for (auto& line : lines)
      { if (y > 428.0f) break;
        text (line, { 136, y, 768, 30 }, 19.0f, white,
              juce::Justification::centredLeft);
        y += 32.0f; } }
}
void FinalBossEditor::mouseDown (const juce::MouseEvent& e)
{
    auto p = design (e.position);
    auto hit = [&] (float x,float y,float w,float h){ return juce::Rectangle<float>(x,y,w,h).contains(p); };
    for (int i=0;i<6;i++) if (hit (knobX[i]+54,619,44,44))
        { pressed = 30 + i;
          bool on = proc.apvts.getRawParameterValue (muteId[i])->load() > 0.5f;
          setP (proc, muteId[i], on?0:1); repaint(); return; }
    for (int i=0;i<6;i++) if (hit (knobX[i]-62,585,124,140))
        { dragKnob=i; pressed = 40 + i; proc.dragFaceKnob.store (i<5?i:-1);
          dragStartY=p.y; dragStartNorm=knobNorm(proc,i); repaint(); return; }
    if (hit (540,64,250,44))
    { pressed = 27;
      int cur=(int)proc.apvts.getRawParameterValue("profile")->load();
      setP (proc,"profile",(float)((cur+1)%3)); repaint(); return; }
    if (hit (908,60,140,52)) { pressed = 21; proc.zeroAll(); repaint(); return; }
    if (hit (796,60,104,52)) { pressed = 20; proc.startLearn(); repaint(); return; }
    // A/B split-hit: pictured A sets A/original, pictured B sets
    // B/learned. Idempotent - tapping A never flips to B.
    if (hit (1064,62,46,48)) { pressed = 22; setP (proc,"ab",0); repaint(); return; }
    if (hit (1110,62,46,48)) { pressed = 23; setP (proc,"ab",1); repaint(); return; }
    if (hit (1165,62,150,48)) { pressed = 24; producerOpen = ! producerOpen; repaint(); return; }
    if (hit (182,484,72,38)) { pressed = 25;
        int m=((int)proc.apvts.getRawParameterValue("monitor")->load()+1)%5;
        setP (proc,"monitor",(float)m); repaint(); return; }
    if (hit (1095,484,155,38)) { pressed = 26;
        int d=(int)proc.apvts.getRawParameterValue("delivery")->load();
        setP (proc,"delivery",d?0:1); repaint(); return; }
}
void FinalBossEditor::mouseDrag (const juce::MouseEvent& e)
{ if (dragKnob>=0) { setKnobNorm (proc, dragKnob, dragStartNorm + (dragStartY-design(e.position).y)/180.0f); repaint(); } }
void FinalBossEditor::mouseWheelMove (const juce::MouseEvent& e,
                                      const juce::MouseWheelDetails& w)
{
    auto p = design (e.position);
    for (int i=0;i<6;i++)
        if (juce::Rectangle<float>(knobX[i]-62,585,124,140).contains(p))
        { // wheel up = turn up, fine step; mutes checked first on click
          if (juce::Rectangle<float>(knobX[i]+54,619,44,44).contains(p)) return;
          setKnobNorm (proc, i, knobNorm (proc, i) + w.deltaY * 0.05f);
          repaint(); return; }
}
void FinalBossEditor::mouseDoubleClick (const juce::MouseEvent& e)
{ auto p=design(e.position);
  if (juce::Rectangle<float>(182,484,72,38).contains(p)) { setP(proc,"monitor",0); repaint(); return; }
  for (int i=0;i<5;i++) if (juce::Rectangle<float>(knobX[i]-62,585,124,140).contains(p))
      { proc.takeControlKnob(i); dragKnob=-1; repaint(); return; } }
