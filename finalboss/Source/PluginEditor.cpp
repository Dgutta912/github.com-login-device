#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Gutta's exact art, EXACT PIXELS ONLY (2026-12-20). FaceArt.jpg
// byte-identical. His knob discs rotate (outer gold rings/ticks
// stay pictured, no double knob, no yellow pointer). His red EQ
// curve, A/B, ZERO, MONITOR, STREAM, mutes and meter columns light
// by brightening/dimming his own pixels inside his pictured spots.
// Live text only in his number/word spots over patches cloned from
// his own background pixels. Producer why = text inside the big
// EQ box. Boss DSP/learned numbers hands-off: editor reads state.
static const float knobX[6] = {179,377,574,770,967,1150};
static const float knobY = 652.0f;
static const char* knobId[6] = {"tone","punch","width","clip","push","taste"};
static const char* muteId[6] = {"muteTone","mutePunch","muteWidth","muteClip","mutePush","muteTaste"};
// Pictured tick angles (deg, 0 = up at his 0 tick): PUNCH pictured
// at -1.2 with tick up-left; TASTE spoon pictured level at 0.0.
static const float bakedTick[6] = {0.0f,-38.0f,0.0f,0.0f,0.0f,0.0f};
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
// Zero lineup = every face number 0, every tick up at his 0 tick.
static float knobFaceValue (FinalBossProcessor& p, int i)
{ float v = p.apvts.getRawParameterValue (knobId[i])->load();
  switch (i) { case 0: return v-1.2f; case 1: return v-6.4f;
    case 2: return v-112.0f; case 3: return juce::jmax (0.0f, v-2.8f);
    case 4: return v-5.2f; default: return v; } }
static juce::String knobFaceText (FinalBossProcessor& p, int i)
{ float f = knobFaceValue (p, i);
  auto s1 = [] (float x) { if (std::abs (x) < 0.05f) x = 0.0f;
      return juce::String (x > 0 ? "+" : "") + juce::String (x, 1); };
  switch (i) {
    case 0: return "TONE: " + s1 (f);
    case 1: return "PUNCH: " + s1 (f);
    case 2: return "WIDTH: " + juce::String ((int) std::round (f)) + "%";
    case 3: return "CLIP: " + juce::String (f, 1) + " dB";
    case 4: return "PUSH: " + s1 (f);
    default: return "TESTER: " + s1 (f); } }
// His disc rotation for a face value: 27 deg/unit (WIDTH 1.35/%,
// CLIP 15/dB), zero straight up, minus his pictured tick angle.
static float knobDeltaDeg (FinalBossProcessor& p, int i)
{ float f = knobFaceValue (p, i);
  float target = i==2 ? f*1.35f : i==3 ? f*15.0f : f*27.0f;
  return juce::jlimit (-140.0f, 140.0f, target) - bakedTick[i]; }

// Region of his art, brightened/dimmed/red-boosted. Once, at open.
static juce::Image variant (const juce::Image& face, juce::Rectangle<int> r,
                            float gain, float redGain = 1.0f)
{ auto img = face.getClippedImage (r).createCopy();
  juce::Image::BitmapData bd (img, juce::Image::BitmapData::readWrite);
  for (int y = 0; y < bd.height; ++y)
    for (int x = 0; x < bd.width; ++x)
    { auto c = bd.getPixelColour (x, y);
      auto cl = [] (float v) { return (juce::uint8) juce::jlimit (0, 255, (int) std::round (v)); };
      bd.setPixelColour (x, y, juce::Colour (
          cl (c.getRed() * gain * redGain), cl (c.getGreen() * gain),
          cl (c.getBlue() * gain), c.getAlpha())); }
  return img; }
// Patch cloned from his own background strip at the spot's left
// edge, tiled across: live words sit on his pixels, no drawn box.
static juce::Image patchFrom (const juce::Image& src, juce::Rectangle<int> r,
                              int stripX)
{ juce::Image img (juce::Image::ARGB, r.getWidth(), r.getHeight(), true);
  juce::Graphics g (img);
  for (int x = 0; x < r.getWidth(); x += 4)
      g.drawImage (src, x, 0, 4, r.getHeight(),
                   stripX, r.getY(), 4, r.getHeight());
  return img; }

FinalBossEditor::FinalBossEditor (FinalBossProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    face = juce::ImageCache::getFromMemory (BinaryData::FaceArt_jpg, BinaryData::FaceArt_jpgSize);
    if (! face.isValid() || face.getWidth() != 1344 || face.getHeight() != 756)
        face = juce::Image (juce::Image::ARGB, 1344, 756, true); // BinaryData guard
    // His knob discs (inner disc only; gold ring/ticks stay pictured).
    for (int i = 0; i < 6; ++i)
    { knobDisc[i] = face.getClippedImage (
          { (int) knobX[i] - 37, (int) knobY - 37, 74, 74 }).createCopy();
      // Feather disc edge alpha (r31-35) so rotation blends into
      // his pictured disc: no seam, no double-knob edge.
      juce::Image::BitmapData bd (knobDisc[i], juce::Image::BitmapData::readWrite);
      for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        { float r = std::sqrt ((x - 37.0f) * (x - 37.0f) + (y - 37.0f) * (y - 37.0f));
          float a = juce::jlimit (0.0f, 1.0f, (35.0f - r) / 4.0f);
          auto c = bd.getPixelColour (x, y);
          bd.setPixelColour (x, y, c.withAlpha (a)); } }
    // His EQ red curve, brightened, transparent elsewhere: glow only.
    { auto eq = face.getClippedImage ({ 95, 140, 845, 335 }).createCopy();
      juce::Image::BitmapData bd (eq, juce::Image::BitmapData::readWrite);
      for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        { auto c = bd.getPixelColour (x, y);
          bool red = c.getRed() > 90 && c.getRed() > c.getGreen() + 45
                     && c.getRed() > c.getBlue() + 45;
          bd.setPixelColour (x, y, red
              ? juce::Colour ((juce::uint8) juce::jmin (255, (int) (c.getRed() * 1.7f)),
                              c.getGreen(), c.getBlue(), (juce::uint8) 255)
              : juce::Colours::transparentBlack); }
      eqRedGlow = eq; }
    eqDim = variant (face, { 95, 140, 845, 335 }, 0.22f);
    // Meter columns GR / TP / LUFS, his segments dim/bright.
    { const int mx[3] = { 1016, 1095, 1185 };
      for (int i = 0; i < 3; ++i)
      { meterDim[i]    = variant (face, { mx[i], 168, 28, 284 }, 0.32f);
        meterBright[i] = variant (face, { mx[i], 168, 28, 284 }, 1.30f,
                                   i == 0 ? 2.2f : 1.0f); } }
    learnDim    = variant (face, { 796, 60, 104, 52 }, 0.35f);
    learnBright = variant (face, { 796, 60, 104, 52 }, 1.35f);
    learnRed    = variant (face, { 796, 60, 104, 52 }, 0.85f, 2.4f);
    zeroBright  = variant (face, { 908, 60, 140, 52 }, 1.45f, 1.35f);
    aBright = variant (face, { 1064, 62, 46, 48 }, 1.10f, 2.1f);
    aDim    = variant (face, { 1064, 62, 46, 48 }, 0.55f);
    bBright = variant (face, { 1110, 62, 46, 48 }, 1.35f, 1.25f);
    bDim    = variant (face, { 1110, 62, 46, 48 }, 0.45f);
    finishBright = variant (face, { 1165, 62, 150, 48 }, 1.45f);
    for (int i = 0; i < 6; ++i)
    { auto r = juce::Rectangle<int> ((int) knobX[i] + 58, 623, 36, 36);
      muteBright[i] = variant (face, r, 1.5f);
      muteRed[i]    = variant (face, r, 1.15f, 2.6f);
      numberPatch[i] = patchFrom (face,
          { (int) knobX[i] - 72, 692, 144, 34 }, (int) knobX[i] - 88); }
    profilePatch    = patchFrom (face, { 546, 68, 238, 36 }, 552);
    monitorPatch    = patchFrom (face, { 182, 484, 72, 38 }, 186);
    deliveryPatch   = patchFrom (face, { 1095, 484, 155, 38 }, 1100);
    // LEARN word patches from the variant strips themselves.
    { juce::Image full (juce::Image::ARGB, 1344, 756, true);
      auto stripPatch = [&] (const juce::Image& v)
      { juce::Image img (juce::Image::ARGB, 104, 52, true);
        juce::Graphics g (img);
        for (int x = 0; x < 104; x += 4)
            g.drawImage (v, x, 0, 4, 52, 4, 0, 4, 52);
        return img; };
      learnPatchDim = stripPatch (learnDim);
      learnPatchBright = stripPatch (learnBright);
      learnPatchRed = stripPatch (learnRed); }
    setOpaque (true); setSize (1000, 562); setResizable (true, true);
    setResizeLimits (672, 378, 1152, 648);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (1344.0 / 756.0);
    lastFace = makeFaceState(); faceValid = true;
    startTimerHz (15); // repaint-on-change poll, no idle burn
}
FinalBossEditor::FaceState FinalBossEditor::makeFaceState() const
{
    FaceState f;
    for (int i = 0; i < 6; ++i)
    { f.params[i] = proc.apvts.getRawParameterValue (knobId[i])->load();
      f.mutes[i] = proc.apvts.getRawParameterValue (muteId[i])->load() > 0.5f; }
    f.ab = proc.apvts.getRawParameterValue ("ab")->load() > 0.5f ? 1 : 0;
    f.ls = proc.learnState.load();
    f.pct = std::isfinite (proc.learnProgress.load()) ? (int) (proc.learnProgress.load() * 100.0f) : 0;
    f.profile = (int) proc.apvts.getRawParameterValue ("profile")->load();
    f.monitor = (int) proc.apvts.getRawParameterValue ("monitor")->load();
    f.delivery = (int) proc.apvts.getRawParameterValue ("delivery")->load();
    f.pressed = pressed; f.width = getWidth(); f.producerOpen = producerOpen;
    f.grQ = std::isfinite (proc.grDb.load()) ? (int) std::round (proc.grDb.load() * 4.0f) : 0;
    f.outQ = std::isfinite (proc.outLevel.load()) ? (int) std::round (proc.outLevel.load() * 2.0f) : 0;
    f.lufsQ = std::isfinite (proc.lufs.load()) ? (int) std::round (proc.lufs.load() * 2.0f) : 0;
    for (int i = 0; i < 24; ++i)
        f.bandQ[i] = std::isfinite (proc.outBands[i].load()) ? (int) std::round (proc.outBands[i].load() * 2.0f) : -120;
    return f;
}
void FinalBossEditor::timerCallback()
{
    auto now = makeFaceState();
    if (! faceValid || now != lastFace)
    { if (producerOpen) producerLines = proc.producerReportLines();
      repaint(); } // on-change only, quantized meters/bands
    lastFace = now; faceValid = true;
}
void FinalBossEditor::paint (juce::Graphics& g)
{
    g.drawImage (face, getLocalBounds().toFloat()); // HIS art, exact.
    const float s = getWidth() / 1344.0f;
    juce::Graphics::ScopedSaveState save (g);
    g.addTransform (juce::AffineTransform::scale (s));
    using Col = juce::Colour;
    const Col gold (0xffd8a848), red (0xffe02a2a), white (0xfff2f2f2);
    auto text = [&] (const juce::String& t, juce::Rectangle<float> r,
                     float size, Col c, juce::Justification j = juce::Justification::centred)
    { g.setColour (c); g.setFont (juce::Font (juce::FontOptions (size, juce::Font::bold)));
      g.drawText (t, r, j, false); };
    auto param = [this] (const char* id)
    { return proc.apvts.getRawParameterValue (id)->load(); };
    const int ls = proc.learnState.load();
    const int pct = juce::jlimit (0, 100, (int) (proc.learnProgress.load() * 100.0f));

    // Profile word live in his pill.
    { static const char* names[3] = { "2-TRACK+VOX", "FULL MIX", "STEMS" };
      int idx = juce::jlimit (0, 2, (int) param ("profile"));
      g.drawImageAt (profilePatch, 546, 68);
      text (names[idx], { 546, 68, 238, 36 }, 20.0f, white); }
    // LEARN: pictured green LEARNED exact when learned; his box
    // dimmed/red/bright + word in his spot for other states.
    if (ls == 1)
    { g.drawImageAt (learnBright, 796, 60); g.drawImageAt (learnPatchBright, 796, 60);
      text ("LEARN " + juce::String (pct) + "%", { 796, 60, 104, 52 }, 16.0f, Col (0xff141414)); }
    else if (ls == 3)
    { g.drawImageAt (learnRed, 796, 60); g.drawImageAt (learnPatchRed, 796, 60);
      text ("NO SIGNAL", { 796, 60, 104, 52 }, 15.0f, white); }
    else if (ls == 0)
    { g.drawImageAt (learnDim, 796, 60); g.drawImageAt (learnPatchDim, 796, 60);
      text ("LEARN", { 796, 60, 104, 52 }, 18.0f, white); }
    if (pressed == 20) g.drawImageAt (learnBright, 796, 60);
    // ZERO red light: bright at zero/idle or pressed, pictured else.
    if (ls == 0 || pressed == 21) g.drawImageAt (zeroBright, 908, 60);
    // A/B: active pictured box bright, inactive dim. A red at zero.
    { bool b = param ("ab") > 0.5f;
      g.drawImageAt (b ? aDim : aBright, 1064, 62);
      g.drawImageAt (b ? bBright : bDim, 1110, 62); }
    // FINISH bright while why open / pressed; pictured else.
    if (producerOpen || pressed == 24) g.drawImageAt (finishBright, 1165, 62);

    // Big EQ box: producer why inside it, or his red curve glowing
    // by band (his red pixels only, strip alpha, no drawn curve).
    if (producerOpen)
    { g.drawImageAt (eqDim, 95, 140);
      text ("PRODUCER IN THE ROOM", { 125, 158, 785, 34 }, 24.0f, red,
            juce::Justification::centredLeft);
      float y = 206.0f;
      for (auto& line : producerLines)
      { if (y > 428.0f) break;
        text (line, { 125, y, 785, 30 }, 19.0f, white,
              juce::Justification::centredLeft);
        y += 34.0f; } }
    else
    { for (int i = 0; i < 24; ++i)
      { float db = proc.outBands[i].load();
        if (db <= -89.0f) continue; // silence: his picture exact
        float alpha = juce::jlimit (0.0f, 0.85f, (db + 60.0f) / 60.0f);
        int x0 = 95 + (int) (i * 845.0f / 24.0f);
        int x1 = 95 + (int) ((i + 1) * 845.0f / 24.0f);
        g.setOpacity (alpha);
        g.drawImage (eqRedGlow, x0, 140, x1 - x0, 335,
                     x0 - 95, 0, x1 - x0, 335);
        g.setOpacity (1.0f); } }
    // Meters: his columns dim, level part bright (GR red top-down,
    // TP white / LUFS gold bottom-up, his segments only).
    { const int mx[3] = { 1016, 1095, 1185 };
      const float frac[3] = { juce::jlimit (0.0f, 1.0f, -proc.grDb.load() / 6.0f),
          juce::jlimit (0.0f, 1.0f, (proc.outLevel.load() + 12.0f) / 12.0f),
          juce::jlimit (0.0f, 1.0f, (proc.lufs.load() + 24.0f) / 18.0f) };
      for (int i = 0; i < 3; ++i)
      { g.drawImageAt (meterDim[i], mx[i], 168);
        int h = (int) std::round (frac[i] * 284.0f);
        if (h <= 0) continue;
        if (i == 0) g.drawImage (meterBright[i], mx[i], 168, 28, h, 0, 0, 28, h);
        else g.drawImage (meterBright[i], mx[i], 168 + 284 - h, 28, h,
                          0, 284 - h, 28, h); } }
    // MONITOR red pill: MAIN pictured exact; other words in his pill.
    { static const char* mon[5] = { "MAIN", "MONO", "PHONE", "CAR", "DELTA" };
      int m = juce::jlimit (0, 4, (int) param ("monitor"));
      if (m != 0 || pressed == 25)
      { g.drawImageAt (monitorPatch, 182, 484);
        text (mon[m], { 182, 484, 72, 38 }, m == 2 || m == 4 ? 15.0f : 17.0f, white); } }
    // Delivery: STREAM pictured exact; CLUB word in his box.
    if (param ("delivery") > 0.5f || pressed == 26)
    { g.drawImageAt (deliveryPatch, 1095, 484);
      text (param ("delivery") > 0.5f ? "CLUB" : "STREAM",
            { 1095, 484, 155, 38 }, 18.0f, red); }
    // Knobs: HIS discs rotate, rings/ticks pictured, no pointer.
    // Numbers in his spots; MUTE his button red when muted.
    for (int i = 0; i < 6; ++i)
    { float cx = knobX[i];
      float rad = juce::degreesToRadians (knobDeltaDeg (proc, i));
      if (std::abs (rad) > 0.0001f)
      { g.drawImageTransformed (knobDisc[i],
            juce::AffineTransform::translation (cx - 37.0f, knobY - 37.0f)
                .followedBy (juce::AffineTransform::rotation (rad, cx, knobY))); }
      g.drawImageAt (numberPatch[i], (int) cx - 72, 692);
      text (knobFaceText (proc, i), { cx - 72.0f, 692, 144, 34 }, 19.0f,
            i == 3 || i == 4 ? gold : white);
      if (param (muteId[i]) > 0.5f)
          g.drawImageAt (muteRed[i], (int) cx + 58, 623);
      else if (pressed == 30 + i)
          g.drawImageAt (muteBright[i], (int) cx + 58, 623); }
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
    if (hit (1165,62,150,48))
    { pressed = 24; producerOpen = ! producerOpen;
      if (producerOpen) producerLines = proc.producerReportLines();
      repaint(); return; }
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
        { if (juce::Rectangle<float>(knobX[i]+54,619,44,44).contains(p)) return;
          setKnobNorm (proc, i, knobNorm (proc, i) + w.deltaY * 0.05f);
          repaint(); return; }
}
void FinalBossEditor::mouseDoubleClick (const juce::MouseEvent& e)
{ auto p=design(e.position);
  if (juce::Rectangle<float>(182,484,72,38).contains(p)) { setP(proc,"monitor",0); repaint(); return; }
  for (int i=0;i<5;i++) if (juce::Rectangle<float>(knobX[i]-62,585,124,140).contains(p))
      { proc.takeControlKnob(i); dragKnob=-1; repaint(); return; } }
