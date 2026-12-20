#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Gutta exact picture 32759_15_qi0a.jpg SC1/SC2 top buttons 1280x800 EXACT PIXELS ONLY.
// His red knob discs spin, thumbs slide, rainbow bars jump revealing
// his pictured bars, levels reveal his segments, pills light his
// pixels. No yellow overlay, no drawn lines/boxes/knobs, no double.
// Producer what+why inside big EQ box. DSP/brain hands-off.
static const float knobX[7] = {107,282,460,637,814,990,1166};
static const float knobY = 561.0f;
static const char* knobId[7] = {"mud","boxy","harsh","warmth","punch","presence","air"};
static const int eqBand[7] = {4,3,0,1,2,5,6};
static const float sliderCx[2] = {337,906};
static const float sliderCy = 668.0f;
static const float sliderHalf[2] = {142,141};
static const char* sliderId[2] = {"breathe","output"};
static const float sliderRange[2] = {10.0f,9.0f};
static void setP (GuttaPreciseCutProcessor& p, const char* id, float v)
{ if (auto* par = p.apvts.getParameter (id)) par->setValueNotifyingHost (par->convertTo0to1 (v)); }
static float getP (GuttaPreciseCutProcessor& p, const char* id)
{ return p.apvts.getRawParameterValue (id)->load(); }
static juce::Image argbCopy (const juce::Image& src, juce::Rectangle<int> r)
{ juce::Image img (juce::Image::ARGB, r.getWidth(), r.getHeight(), true);
  juce::Graphics g (img); g.drawImage (src, 0, 0, r.getWidth(), r.getHeight(),
                                       r.getX(), r.getY(), r.getWidth(), r.getHeight());
  return img; }
static juce::Image variant (const juce::Image& face, juce::Rectangle<int> r, float gain, float redGain = 1.0f)
{ auto img = argbCopy (face, r);
  juce::Image::BitmapData bd (img, juce::Image::BitmapData::readWrite);
  for (int y = 0; y < bd.height; ++y) for (int x = 0; x < bd.width; ++x)
  { auto c = bd.getPixelColour (x, y);
    auto cl = [] (float v) { return (juce::uint8) juce::jlimit (0, 255, (int) std::round (v)); };
    bd.setPixelColour (x, y, juce::Colour (cl (c.getRed()*gain*redGain), cl (c.getGreen()*gain), cl (c.getBlue()*gain), c.getAlpha())); }
  return img; }
static juce::Image patchFrom (const juce::Image& src, juce::Rectangle<int> r, int stripX)
{ juce::Image img (juce::Image::ARGB, r.getWidth(), r.getHeight(), true);
  juce::Graphics g (img);
  for (int x = 0; x < r.getWidth(); x += 4)
      g.drawImage (src, x, 0, 4, r.getHeight(), stripX, r.getY(), 4, r.getHeight());
  return img; }
static juce::Image saturatedOnly (const juce::Image& face, juce::Rectangle<int> r, float gain)
{ auto img = argbCopy (face, r);
  juce::Image::BitmapData bd (img, juce::Image::BitmapData::readWrite);
  for (int y = 0; y < bd.height; ++y) for (int x = 0; x < bd.width; ++x)
  { auto c = bd.getPixelColour (x, y);
    int mx = juce::jmax (c.getRed(), juce::jmax (c.getGreen(), c.getBlue()));
    int mn = juce::jmin (c.getRed(), juce::jmin (c.getGreen(), c.getBlue()));
    bool sat = (mx - mn > 70 && mx > 80);
    auto cl = [] (float v) { return (juce::uint8) juce::jlimit (0, 255, (int) std::round (v)); };
    bd.setPixelColour (x, y, sat ? juce::Colour (cl (c.getRed()*gain), cl (c.getGreen()*gain), cl (c.getBlue()*gain), (juce::uint8) 255) : juce::Colours::transparentBlack); }
  return img; }

GuttaPreciseCutEditor::GuttaPreciseCutEditor (GuttaPreciseCutProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    face = juce::ImageCache::getFromMemory (BinaryData::FaceArt_jpg, BinaryData::FaceArt_jpgSize);
    for (int i = 0; i < 7; ++i)
    { knobDisc[i] = argbCopy (face, { (int) knobX[i]-28, (int) knobY-28, 56, 56 });
      juce::Image::BitmapData bd (knobDisc[i], juce::Image::BitmapData::readWrite);
      for (int y = 0; y < bd.height; ++y) for (int x = 0; x < bd.width; ++x)
      { float r = std::sqrt ((x-28.0f)*(x-28.0f) + (y-28.0f)*(y-28.0f));
        float a = juce::jlimit (0.0f, 1.0f, (25.0f-r)/4.0f);
        bd.setPixelColour (x, y, bd.getPixelColour (x, y).withAlpha (a)); }
      auto sr = juce::Rectangle<int> ((int) knobX[i]-34, 604, 68, 38);
      soloBright[i] = variant (face, sr, 1.5f);
      soloRed[i] = variant (face, sr, 1.1f, 2.4f);
      numberPatch[i] = patchFrom (face, { (int) knobX[i]-30, 582, 60, 22 }, (int) knobX[i]-52); }
    for (int i = 0; i < 2; ++i)
    { thumb[i] = argbCopy (face, { (int) sliderCx[i]-36, (int) sliderCy-28, 72, 56 });
      juce::Image::BitmapData bd (thumb[i], juce::Image::BitmapData::readWrite);
      for (int y = 0; y < bd.height; ++y) for (int x = 0; x < bd.width; ++x)
      { float dx = (x-36.0f)/24.0f, dy = (y-28.0f)/26.0f;
        float r = std::sqrt (dx*dx + dy*dy);
        float a = juce::jlimit (0.0f, 1.0f, (1.08f-r)/0.18f);
        bd.setPixelColour (x, y, bd.getPixelColour (x, y).withAlpha (a)); }
      int tx = i == 0 ? 188 : 758;
      trackPatch[i] = patchFrom (face, { tx, 638, 300, 60 }, tx+6);
      sliderNumPatch[i] = patchFrom (face, { i==0?492:1062, 652, 58, 32 }, i==0?488:1058); }
    eqBarsDim = saturatedOnly (face, { 50, 205, 890, 190 }, 0.42f);
    eqBarsBright = saturatedOnly (face, { 50, 205, 890, 190 }, 1.25f);
    dotsBright = saturatedOnly (face, { 50, 388, 890, 24 }, 1.6f);
    eqDim = variant (face, { 28, 158, 935, 285 }, 0.20f);
    { const int mx[2] = { 1063, 1143 };
      for (int i = 0; i < 2; ++i)
      { meterDim[i] = variant (face, { mx[i], 200, 40, 195 }, 0.30f);
        meterBright[i] = variant (face, { mx[i], 200, 40, 195 }, 1.30f); } }
    levelsDim = variant (face, { 990, 158, 270, 285 }, 0.25f);
    aBright = variant (face, { 468, 84, 48, 44 }, 1.15f, 1.4f);
    aDim = variant (face, { 468, 84, 48, 44 }, 0.45f);
    bBright = variant (face, { 518, 84, 48, 44 }, 1.15f, 2.2f);
    bDim = variant (face, { 518, 84, 48, 44 }, 0.50f);
    zeroBright = variant (face, { 878, 84, 88, 44 }, 1.45f, 1.35f);
    scTopBright[0] = variant (face, { 738, 84, 66, 44 }, 1.5f, 2.0f);
    scTopBright[1] = variant (face, { 808, 84, 66, 44 }, 1.5f, 2.0f);
    learnBright = variant (face, { 990, 84, 268, 44 }, 1.35f);
    learnDim = variant (face, { 990, 84, 268, 44 }, 0.40f);
    openBright = variant (face, { 1082, 718, 165, 62 }, 1.45f, 1.2f);
    presetPatch = patchFrom (face, { 40, 90, 300, 32 }, 36);
    learnPatch = patchFrom (learnBright, { 90, 6, 100, 32 }, 8);
    scBright[0] = variant (face, { 42, 168, 155, 36 }, 1.5f, 1.3f);
    scBright[1] = variant (face, { 768, 168, 155, 36 }, 1.5f, 1.3f);
    scSoloBright[0] = variant (face, { 202, 168, 36, 36 }, 1.5f, 2.0f);
    scSoloBright[1] = variant (face, { 728, 168, 36, 36 }, 1.5f, 2.0f);
    breatheSoloBright = variant (face, { 143, 638, 50, 64 }, 1.5f, 2.0f);
    setOpaque (true); setSize (1024, 640); setResizable (true, true);
    setResizeLimits (640, 400, 1280, 800);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (1280.0/800.0);
    lastFace = makeFaceState(); faceValid = true;
    startTimerHz (15);
}
GuttaPreciseCutEditor::FaceState GuttaPreciseCutEditor::makeFaceState() const
{
    FaceState f;
    for (int i = 0; i < 7; ++i) f.params[i] = getP (proc, knobId[i]);
    f.params[7] = getP (proc, "breathe"); f.params[8] = getP (proc, "output");
    f.ab = getP (proc, "ab") > 0.5f ? 1 : 0;
    f.ls = proc.learnState.load();
    f.pct = (int) (proc.learnProgress.load() * 100.0f);
    f.solo = proc.solo.load(); f.preset = (int) getP (proc, "preset");
    f.sc1 = getP (proc, "sc1on") > 0.5f ? 1 : 0;
    f.sc2 = getP (proc, "sc2on") > 0.5f ? 1 : 0;
    f.pressed = pressed; f.width = getWidth();
    f.whyOpen = whyOpen; f.quizFace = quizFace;
    f.quizAnswered = quizAnswered; f.whyIdx = whyIdx;
    for (int i = 0; i < 7; ++i) f.bandQ[i] = (int) std::round (proc.bandLevelDb[i].load() * 1.5f);
    f.inQ = (int) std::round (proc.inLevelDb.load() * 1.5f);
    f.outQ = (int) std::round (proc.outLevelDb.load() * 1.5f);
    f.sc1Q = (int) std::round (proc.sc1LevelDb.load() * 1.5f);
    f.sc2Q = (int) std::round (proc.sc2LevelDb.load() * 1.5f);
    return f;
}
void GuttaPreciseCutEditor::timerCallback()
{ ++timerTicks; auto now = makeFaceState();
  if (! faceValid || now != lastFace)
  { if (whyOpen && ! quizFace) whyLines = proc.whyLessons(); repaint(); }
  lastFace = now; faceValid = true; }
void GuttaPreciseCutEditor::paint (juce::Graphics& g)
{
    ++paintCount;
    g.drawImage (face, getLocalBounds().toFloat());
    const float s = getWidth() / 1280.0f;
    juce::Graphics::ScopedSaveState save (g);
    g.addTransform (juce::AffineTransform::scale (s));
    using Col = juce::Colour;
    const Col red (0xffe84545), white (0xfff2f2f2), gold (0xffd8a848);
    auto text = [&] (const juce::String& t, juce::Rectangle<float> r, float size, Col c,
                     juce::Justification j = juce::Justification::centred)
    { g.setColour (c); g.setFont (juce::Font (juce::FontOptions (size, juce::Font::bold)));
      g.drawText (t, r, j, false); };
    auto s1 = [] (float x) { if (std::abs (x) < 0.05f) x = 0.0f;
        return juce::String (x > 0 ? "+" : "") + juce::String (x, 1); };
    const int ls = proc.learnState.load();
    const int pct = juce::jlimit (0, 100, (int) (proc.learnProgress.load() * 100.0f));
    { int idx = juce::jlimit (0, 3, (int) getP (proc, "preset"));
      if (idx != 0 || pressed == 27)
      { g.drawImageAt (presetPatch, 40, 90);
        text (proc.presetName (idx), { 48, 90, 300, 32 }, 20.0f, white, juce::Justification::centredLeft); } }
    { bool b = getP (proc, "ab") > 0.5f;
      g.drawImageAt (b ? aDim : aBright, 468, 84);
      g.drawImageAt (b ? bBright : bDim, 518, 84); }
    if (ls == 0 || pressed == 21) g.drawImageAt (zeroBright, 878, 84);
    if (getP (proc, "sc1on") > 0.5f) g.drawImageAt (scTopBright[0], 738, 84);
    if (getP (proc, "sc2on") > 0.5f) g.drawImageAt (scTopBright[1], 808, 84);
    if (ls == 1) { g.drawImageAt (learnDim, 990, 84);
      text ("LEARN " + juce::String (pct) + "%", { 990, 84, 268, 44 }, 22.0f, white); }
    else if (ls == 2) { g.drawImageAt (learnDim, 990, 84);
      text ("LEARNED", { 990, 84, 268, 44 }, 22.0f, white); }
    else if (ls == 3) { g.drawImageAt (learnDim, 990, 84);
      text ("NO SIGNAL", { 990, 84, 268, 44 }, 20.0f, white); }
    if (pressed == 20) g.drawImageAt (learnBright, 990, 84);
    if (getP (proc, "sc1on") > 0.5f || proc.sc1LevelDb.load() > -45.0f) g.drawImageAt (scBright[0], 42, 168);
    if (getP (proc, "sc2on") > 0.5f || proc.sc2LevelDb.load() > -45.0f) g.drawImageAt (scBright[1], 768, 168);
    if (proc.solo.load() == GuttaPreciseCutProcessor::SoloSc1) g.drawImageAt (scSoloBright[0], 202, 168);
    if (proc.solo.load() == GuttaPreciseCutProcessor::SoloSc2) g.drawImageAt (scSoloBright[1], 728, 168);
    if (whyOpen)
    { g.drawImageAt (eqDim, 28, 158);
      text (quizFace ? "CLASS IS IN SESSION" : "PRODUCER IN THE ROOM - WHAT + WHY",
            { 55, 172, 880, 32 }, 23.0f, red, juce::Justification::centredLeft);
      if (quizFace)
      { text (quizQ, { 55, 220, 880, 60 }, 21.0f, white, juce::Justification::centredLeft);
        text ("A: " + quizChoiceA, { 55, 290, 420, 34 }, 20.0f, gold, juce::Justification::centredLeft);
        text ("B: " + quizChoiceB, { 500, 290, 420, 34 }, 20.0f, gold, juce::Justification::centredLeft);
        if (quizAnswered >= 0)
            text ((quizAnswered == 1 ? "RIGHT. " : "NOT YET. ") + quizA, { 55, 340, 880, 70 }, 19.0f,
                  quizAnswered == 1 ? Col (0xff5fd35f) : red, juce::Justification::centredLeft); }
      else
      { float y = 212.0f;
        text (proc.teacherLine(), { 55, y, 880, 52 }, 15.0f, white, juce::Justification::centredLeft); y += 56.0f;
        for (int i = 0; i < whyLines.size() && y < 400.0f; ++i)
        { text (whyLines[i], { 55, y, 880, 26 }, 14.5f, i == whyIdx ? gold : white, juce::Justification::centredLeft);
          y += 27.0f; } } }
    else
    { g.drawImageAt (eqBarsDim, 50, 205);
      const int strips = 42;
      for (int i = 0; i < strips; ++i)
      { int band = eqBand[juce::jlimit (0, 6, i * 7 / strips)];
        float db = proc.bandLevelDb[band].load() + proc.dynCutDb[band].load();
        float frac = juce::jlimit (0.0f, 1.0f, (db + 55.0f) / 50.0f);
        int h = (int) std::round (frac * 190.0f);
        if (h <= 0) continue;
        int x0 = (int) (i * 890.0f / strips), x1 = (int) ((i+1) * 890.0f / strips);
        g.drawImage (eqBarsBright, 50+x0, 205+190-h, x1-x0, h, x0, 190-h, x1-x0, h); }
      for (int i = 0; i < 7; ++i)
      { float db = proc.bandLevelDb[eqBand[i]].load();
        float alpha = juce::jlimit (0.15f, 1.0f, (db + 55.0f) / 50.0f);
        int x0 = (int) (i * 890.0f / 7), x1 = (int) ((i+1) * 890.0f / 7);
        g.setOpacity (alpha);
        g.drawImage (dotsBright, 50+x0, 388, x1-x0, 24, x0, 0, x1-x0, 24);
        g.setOpacity (1.0f); } }
    { const int mx[2] = { 1063, 1143 };
      const float lv[2] = { proc.inLevelDb.load(), proc.outLevelDb.load() };
      for (int i = 0; i < 2; ++i)
      { g.drawImageAt (meterDim[i], mx[i], 200);
        float frac = juce::jlimit (0.0f, 1.0f, (lv[i] + 36.0f) / 36.0f);
        int h = (int) std::round (frac * 195.0f);
        if (h > 0) g.drawImage (meterBright[i], mx[i], 200+195-h, 40, h, 0, 195-h, 40, h); } }
    for (int i = 0; i < 7; ++i)
    { float v = getP (proc, knobId[i]);
      float rad = juce::degreesToRadians (juce::jlimit (-135.0f, 135.0f, v * 15.0f));
      if (std::abs (rad) > 0.0001f)
          g.drawImageTransformed (knobDisc[i],
              juce::AffineTransform::translation (knobX[i]-28.0f, knobY-28.0f)
                  .followedBy (juce::AffineTransform::rotation (rad, knobX[i], knobY)));
      g.drawImageAt (numberPatch[i], (int) knobX[i]-30, 582);
      text (s1 (v), { knobX[i]-30.0f, 582, 60, 22 }, 19.0f, red);
      if (proc.solo.load() == i) g.drawImageAt (soloRed[i], (int) knobX[i]-34, 604);
      else if (pressed == 30+i) g.drawImageAt (soloBright[i], (int) knobX[i]-34, 604); }
    for (int i = 0; i < 2; ++i)
    { float v = getP (proc, sliderId[i]);
      float cx = sliderCx[i] + (v / sliderRange[i]) * sliderHalf[i];
      g.drawImageAt (trackPatch[i], i == 0 ? 188 : 758, 638);
      g.drawImageAt (thumb[i], (int) std::round (cx)-36, (int) sliderCy-28);
      g.drawImageAt (sliderNumPatch[i], i == 0 ? 492 : 1062, 652);
      text (s1 (v), { i==0?492.0f:1062.0f, 652, 58, 32 }, 21.0f, white); }
    if (proc.solo.load() == GuttaPreciseCutProcessor::SoloBreathe) g.drawImageAt (breatheSoloBright, 143, 638);
    if (whyOpen || pressed == 24) g.drawImageAt (openBright, 1082, 718);
}
void GuttaPreciseCutEditor::mouseDown (const juce::MouseEvent& e)
{
    auto p = design (e.position);
    auto hit = [&] (float x,float y,float w,float h) { return juce::Rectangle<float> (x,y,w,h).contains (p); };
    if (whyOpen && quizFace && quizAnswered < 0)
    { if (hit (55,285,420,44)) { quizAnswered = (quizCorrect == 0) ? 1 : 0; repaint(); return; }
      if (hit (500,285,420,44)) { quizAnswered = (quizCorrect == 1) ? 1 : 0; repaint(); return; } }
    for (int i = 0; i < 7; ++i) if (hit (knobX[i]-38,600,76,46))
        { pressed = 30+i; proc.setSolo (proc.solo.load() == i ? -1 : i); repaint(); return; }
    for (int i = 0; i < 7; ++i) if (hit (knobX[i]-52,505,104,100))
        { dragKnob = i; pressed = 40+i; dragStartY = p.y; dragStartVal = getP (proc, knobId[i]); repaint(); return; }
    for (int i = 0; i < 2; ++i)
    { float tx = i == 0 ? 188.0f : 758.0f;
      if (hit (tx,632,300,72))
      { dragSlider = i; pressed = 50+i;
        float v = ((p.x - sliderCx[i]) / sliderHalf[i]) * sliderRange[i];
        setP (proc, sliderId[i], juce::jlimit (-sliderRange[i], sliderRange[i], v)); repaint(); return; } }
    if (hit (143,638,50,64)) { proc.setSolo (proc.solo.load() == GuttaPreciseCutProcessor::SoloBreathe ? -1 : GuttaPreciseCutProcessor::SoloBreathe); repaint(); return; }
    if (hit (202,168,36,36)) { proc.setSolo (proc.solo.load() == GuttaPreciseCutProcessor::SoloSc1 ? -1 : GuttaPreciseCutProcessor::SoloSc1); repaint(); return; }
    if (hit (728,168,36,36)) { proc.setSolo (proc.solo.load() == GuttaPreciseCutProcessor::SoloSc2 ? -1 : GuttaPreciseCutProcessor::SoloSc2); repaint(); return; }
    if (hit (42,168,155,36)) { setP (proc,"sc1on", getP(proc,"sc1on")>0.5f?0:1); repaint(); return; }
    if (hit (768,168,155,36)) { setP (proc,"sc2on", getP(proc,"sc2on")>0.5f?0:1); repaint(); return; }
    if (hit (738,84,66,44)) { setP (proc,"sc1on", getP(proc,"sc1on")>0.5f?0:1); repaint(); return; }
    if (hit (808,84,66,44)) { setP (proc,"sc2on", getP(proc,"sc2on")>0.5f?0:1); repaint(); return; }
    if (hit (25,84,425,44)) { pressed = 27; proc.applyPreset (((int) getP (proc,"preset") + 1) % 4);
      whyOpen = false; quizFace = false; repaint(); return; }
    if (hit (878,84,88,44)) { pressed = 21; proc.zeroAll(); whyOpen = false; quizFace = false;
      quizAnswered = -1; whyIdx = 0; repaint(); return; }
    if (hit (990,84,268,44)) { pressed = 20; proc.startLearn(); whyOpen = false; quizFace = false;
      quizAnswered = -1; whyIdx = 0; repaint(); return; }
    if (hit (468,84,48,44)) { pressed = 22; setP (proc,"ab",0); repaint(); return; }
    if (hit (518,84,48,44)) { pressed = 23; setP (proc,"ab",1); repaint(); return; }
    if (hit (990,158,270,285))
    { quizFace = true; whyOpen = true; quizAnswered = -1;
      static const char* qs[3] = { "Precise Cut order: what comes first?",
        "Mud at 300 Hz is crowding the vocal. First move?",
        "After LEARN, B sounds carved. A is what?" };
      static const char* ca[3] = { "CUT first, then season", "Cut the mud", "The original" };
      static const char* cb[3] = { "Boost first, then cut", "Boost the air", "The carved one" };
      static const char* ans[3] = { "Cut first makes room, seasoning after sits right.",
        "Cut mud out first, vocal clears without getting harsh.",
        "A original, B carved - compare level-matched." };
      quizIdx = (quizIdx + 1) % 3;
      quizQ = qs[quizIdx]; quizChoiceA = ca[quizIdx]; quizChoiceB = cb[quizIdx];
      quizA = ans[quizIdx]; quizCorrect = 0; repaint(); return; }
    if (hit (1082,718,165,62) || hit (25,710,1020,80))
    { pressed = 24; whyOpen = ! whyOpen; quizFace = false;
      if (whyOpen) whyLines = proc.whyLessons(); repaint(); return; }
    if (whyOpen && hit (28,158,935,285))
    { whyIdx = whyLines.isEmpty() ? 0 : (whyIdx + 1) % whyLines.size(); repaint(); return; }
}
void GuttaPreciseCutEditor::mouseDrag (const juce::MouseEvent& e)
{
    auto p = design (e.position);
    if (dragKnob >= 0)
    { float v = dragStartVal + (dragStartY - p.y) / (e.mods.isShiftDown() ? 70.0f : 14.0f);
      setP (proc, knobId[dragKnob], juce::jlimit (-9.0f, 9.0f, v)); repaint(); }
    else if (dragSlider >= 0)
    { int i = dragSlider;
      float v = ((p.x - sliderCx[i]) / sliderHalf[i]) * sliderRange[i];
      setP (proc, sliderId[i], juce::jlimit (-sliderRange[i], sliderRange[i], v)); repaint(); }
}
void GuttaPreciseCutEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    auto p = design (e.position);
    for (int i = 0; i < 7; ++i)
        if (juce::Rectangle<float> (knobX[i]-52,505,104,100).contains (p))
        { setP (proc, knobId[i], juce::jlimit (-9.0f, 9.0f, getP (proc, knobId[i]) + w.deltaY * 1.2f)); repaint(); return; }
    for (int i = 0; i < 2; ++i)
    { float tx = i == 0 ? 188.0f : 758.0f;
      if (juce::Rectangle<float> (tx,632,300,72).contains (p))
      { setP (proc, sliderId[i], juce::jlimit (-sliderRange[i], sliderRange[i], getP (proc, sliderId[i]) + w.deltaY * 1.2f)); repaint(); return; } }
}
void GuttaPreciseCutEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto p = design (e.position);
    for (int i = 0; i < 7; ++i)
        if (juce::Rectangle<float> (knobX[i]-52,505,104,100).contains (p))
        { setP (proc, knobId[i], 0.0f); dragKnob = -1; repaint(); return; }
    for (int i = 0; i < 2; ++i)
    { float tx = i == 0 ? 188.0f : 758.0f;
      if (juce::Rectangle<float> (tx,632,300,72).contains (p))
      { setP (proc, sliderId[i], 0.0f); dragSlider = -1; repaint(); return; } }
}
