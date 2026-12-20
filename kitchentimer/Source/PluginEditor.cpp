#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Gutta's exact art, cached scaled face, overlay ONLY live truth on
// the pictured spots (1280x800 art px). Regions:
//  1 preset  2 A  3 B  4 LEARN  5 OPEN  6 producer/class box
// 10..14 solo names (SPACE..OUTPUT)  20..24 sliders  30..32 panels
// (REVERB->SPACE, stopwatch->TIME, DELAY->ECHO). DSP untouched:
// the editor only reads processor atomics/params and writes params
// through the same setters the frozen face used.
namespace
{
    constexpr float DW = 1280.0f, DH = 800.0f;
    const juce::Rectangle<float> sliderR[5] = {
        {20,600,225,60},{270,600,225,60},{520,600,225,60},
        {760,600,225,60},{1020,600,240,60}};
    const juce::Rectangle<float> panelR[3] = {
        {24,156,358,342},{410,156,288,342},{759,156,202,342}};
    // Pictured slider tracks + column centres (measured off his art).
    const float trackX0[5] = { 82.0f, 328.0f, 582.0f, 822.0f, 1032.0f };
    const float trackX1[5] = { 232.0f, 478.0f, 706.0f, 956.0f, 1212.0f };
    const float colCx[5]   = { 157.0f, 403.0f, 644.0f, 889.0f, 1122.0f };
    const float knobCx[4]  = { 45.0f, 292.0f, 548.0f, 793.0f };
    juce::Rectangle<float> regionDesign (int r)
    {
        switch (r)
        {
            case 1: return { 28, 90, 415, 52 };
            case 2: return { 470, 90, 48, 48 };
            case 3: return { 525, 90, 48, 48 };
            case 4: return { 990, 85, 265, 55 };
            case 5: return { 1085, 688, 168, 56 };
            case 6: return { 28, 676, 1038, 102 };
            default:
                if (r >= 10 && r <= 14)
                    return { colCx[r - 10] - 80.0f, 528, 160, 48 };
                if (r >= 20 && r <= 24) return sliderR[r - 20];
                if (r >= 30 && r <= 32) return panelR[r - 30];
                return {};
        }
    }
    void setP (GuttaKitchenTimerProcessor& p, const char* id, float v)
    { if (auto* par = p.apvts.getParameter (id))
          par->setValueNotifyingHost (par->convertTo0to1 (v)); }
    float rawP (GuttaKitchenTimerProcessor& p, const char* id)
    { auto* v = p.apvts.getRawParameterValue (id); return v ? v->load() : 0.0f; }
    int meterSegs (float db)
    { return db <= -60.0f ? 0
        : (int) std::round (juce::jlimit (0.0f, 1.0f, (db + 36.0f) / 36.0f) * 18.0f); }
}
GuttaKitchenTimerEditor::GuttaKitchenTimerEditor (GuttaKitchenTimerProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    face = juce::ImageCache::getFromMemory (BinaryData::FaceArt_jpg,
                                            BinaryData::FaceArt_jpgSize);
    setOpaque (true); setSize (1024, 640); setResizable (true, true);
    setResizeLimits (768, 480, 1280, 800);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (DW / DH);
    resized();
    // No wasShowing gate: AU editors can exist before isShowing()
    // ever flips true in the host - lights/numbers start NOW.
    startTimerHz (15);
    lastSignature = displaySignature();
}
GuttaKitchenTimerEditor::~GuttaKitchenTimerEditor() { stopTimer(); }
void GuttaKitchenTimerEditor::resized()
{
    // Cache the scaled face once per size; paint is a plain blit
    // (2017 Air: no full-JPG rescale 15x a second).
    if (face.isValid() && getWidth() > 0 && getHeight() > 0)
        scaledFace = (getWidth() == face.getWidth()
                      && getHeight() == face.getHeight())
            ? face
            : face.rescaled (getWidth(), getHeight(),
                             juce::Graphics::highResamplingQuality);
    requestRepaint();
}
void GuttaKitchenTimerEditor::requestRepaint()
{
    ++repaintReqCount;
    lastSignature = displaySignature();
    repaint();
}
juce::String GuttaKitchenTimerEditor::displaySignature()
{
    using LS = GuttaKitchenTimerProcessor::LearnState;
    const int st = proc.learnState.load();
    juce::String s;
    for (int i = 0; i < 5; ++i)
        s << juce::String (rawP (proc, GuttaKitchenTimerProcessor::knobId (i)), 2) << '|';
    s << (int) rawP (proc, "preset") << '|' << (int) rawP (proc, "ab") << '|'
      << proc.soloMode() << '|' << st << '|'
      << (int) std::round (proc.learnProgress.load() * 100.0f) << '|'
      << (int) std::round (proc.bpm.load()) << '|' << proc.detectedSource.load() << '|'
      << proc.keyRoot.load() << (proc.keyMinor.load() ? 1 : 0)
      << (proc.keyUnsure.load() ? 1 : 0) << '|'
      << meterSegs (proc.inLevelDb.load()) << '|'
      << meterSegs (proc.outLevelDb.load()) << '|'
      << (lessonOpen ? 1 : 0) << lessonStep << '|' << pressedRegion << '|'
      << dragKnob << '|'
      << (st == (int) LS::Learning ? (int) ((timerTicks / 4) % 2) : 0) << '|'
      << proc.teacherLine().hashCode64();
    return s;
}
void GuttaKitchenTimerEditor::timerCallback()
{
    ++timerTicks;
    // Repaint-on-change ONLY: a still face costs one string compare.
    if (displaySignature() != lastSignature) requestRepaint();
}
int GuttaKitchenTimerEditor::regionAtForTest (juce::Point<int> pos) const
{
    auto p = design (pos.toFloat());
    for (int r : { 4, 5, 2, 3, 1, 30, 31, 32,
                   10, 11, 12, 13, 14, 20, 21, 22, 23, 24, 6 })
        if (regionDesign (r).contains (p)) return r;
    return -1;
}
void GuttaKitchenTimerEditor::mouseMove (const juce::MouseEvent& e)
{ setMouseCursor (regionAtForTest (e.getPosition()) >= 0
                      ? juce::MouseCursor::PointingHandCursor
                      : juce::MouseCursor::NormalCursor); }
void GuttaKitchenTimerEditor::mouseDown (const juce::MouseEvent& e)
{
    auto p = design (e.position);
    dragKnob = -1;
    pressedRegion = regionAtForTest (e.getPosition());
    if (pressedRegion == 4) { proc.startLearn(); requestRepaint(); return; }
    if (pressedRegion == 2) { setP (proc, "ab", 0); requestRepaint(); return; }
    if (pressedRegion == 3) { setP (proc, "ab", 1); requestRepaint(); return; }
    if (pressedRegion == 1)
    { int cur = (int) rawP (proc, "preset");
      proc.applyPreset ((cur + 1) % GuttaKitchenTimerProcessor::numPresets);
      requestRepaint(); return; }
    // Second click of a double-tap starts no drag and moves nothing:
    // pictured "double-tap slider = take control", the spot holds.
    if (e.getNumberOfClicks() > 1) { requestRepaint(); return; }
    auto beginDrag = [&] (int i, bool vertical)
    { dragKnob = i; dragVertical = vertical;
      dragStartX = p.x; dragStartY = p.y;
      dragStartNorm = proc.apvts.getParameter (
          GuttaKitchenTimerProcessor::knobId (i))->getValue(); };
    if (pressedRegion >= 30 && pressedRegion <= 32)
        beginDrag (pressedRegion - 30, true);
    else if (pressedRegion >= 10 && pressedRegion <= 14)
    { int i = pressedRegion - 10;
      int cur = proc.soloMode(); proc.setSolo (cur == i + 1 ? 0 : i + 1); }
    else if (pressedRegion >= 20 && pressedRegion <= 24)
        beginDrag (pressedRegion - 20, false); // relative grab, no jump
    requestRepaint(); // pressed light shows under the finger
}
void GuttaKitchenTimerEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragKnob < 0) return;
    auto p = design (e.position);
    float n = dragVertical ? dragStartNorm + (dragStartY - p.y) / 180.0f
                           : dragStartNorm + (p.x - dragStartX) / 170.0f;
    if (e.mods.isShiftDown()) n = dragStartNorm + (n - dragStartNorm) * 0.25f;
    if (auto* par = proc.apvts.getParameter (
            GuttaKitchenTimerProcessor::knobId (dragKnob)))
        par->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, n));
    requestRepaint(); // thumb/number ride the hand, same frame
}
void GuttaKitchenTimerEditor::mouseUp (const juce::MouseEvent& e)
{
    const int upRegion = regionAtForTest (e.getPosition());
    if (dragKnob < 0 && upRegion == pressedRegion)
    {
        if (pressedRegion == 5) { lessonOpen = ! lessonOpen; lessonStep = 0; }
        else if (pressedRegion == 6 && lessonOpen)
            lessonStep = (lessonStep + 1) % 7; // tap box = next WHY step
    }
    dragKnob = -1;
    pressedRegion = -1;
    requestRepaint();
}
void GuttaKitchenTimerEditor::mouseDoubleClick (const juce::MouseEvent&)
{ dragKnob = -1; requestRepaint(); } // take control: value holds
void GuttaKitchenTimerEditor::mouseWheelMove (
    const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int r = regionAtForTest (e.getPosition());
    const float step = wheel.deltaY > 0.0f ? 1.0f : -1.0f;
    int knob = (r >= 20 && r <= 24) ? r - 20
             : (r >= 30 && r <= 32) ? r - 30 : -1;
    if (knob >= 0)
    {
        const char* id = GuttaKitchenTimerProcessor::knobId (knob);
        const float d = knob == 1 ? 1.0f : knob == 4 ? 0.5f : 2.0f;
        setP (proc, id, rawP (proc, id) + step * d);
        requestRepaint();
    }
    else if (r == 1) // wheel the preset box
    {
        int cur = (int) rawP (proc, "preset");
        int n = GuttaKitchenTimerProcessor::numPresets;
        proc.applyPreset ((cur + (step > 0 ? 1 : n - 1)) % n);
        requestRepaint();
    }
}
void GuttaKitchenTimerEditor::paint (juce::Graphics& g)
{
    if (scaledFace.isValid()) g.drawImageAt (scaledFace, 0, 0);
    else if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
    paintLive (g);
}
void GuttaKitchenTimerEditor::paintLive (juce::Graphics& g)
{
    using LS = GuttaKitchenTimerProcessor::LearnState;
    const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
    auto R = [&] (juce::Rectangle<float> d)
    { return juce::Rectangle<float> { d.getX() * sx, d.getY() * sy,
                                      d.getWidth() * sx, d.getHeight() * sy }; };
    auto cover = [&] (juce::Rectangle<float> d, juce::Colour c, float rad = 6.0f)
    { g.setColour (c); g.fillRoundedRectangle (R (d), rad * sx); };
    auto text = [&] (juce::Rectangle<float> d, const juce::String& t,
                     float px, juce::Colour c,
                     juce::Justification j = juce::Justification::centred)
    { g.setColour (c);
      g.setFont (juce::Font (juce::FontOptions (px * sx, juce::Font::bold)));
      g.drawText (t, R (d).toNearestInt(), j, false); };
    const float space = rawP (proc, "space"), time = rawP (proc, "time");
    const float echo = rawP (proc, "echo"), wet = rawP (proc, "wet");
    const float output = rawP (proc, "output");
    const int timeIdx = juce::jlimit (0, 4, (int) std::round (time));
    const int preset = (int) rawP (proc, "preset");
    const bool bSide = rawP (proc, "ab") > 0.5f;
    const int st = proc.learnState.load();
    const float bpm = juce::jlimit (40.0f, 240.0f, proc.bpm.load());
    const int delayMs = (int) std::round (
        GuttaKitchenTimerProcessor::timeBeats (timeIdx) * 60000.0f / bpm);
    const juce::Colour gold (0xfff0d9a0), dark (0xff101010);

    // Version truth over the baked v1.0.1 (source is 1.0.7).
    cover ({ 1200, 47, 62, 22 }, juce::Colour (0xff202020), 3.0f);
    text ({ 1200, 47, 62, 22 }, "v" + juce::String (
              GuttaKitchenTimerProcessor::version), 15.0f,
          juce::Colour (0xffd8d8d8), juce::Justification::centredRight);
    // Preset box: live name (AUTO shows what LEARN heard).
    cover ({ 40, 97, 352, 38 }, juce::Colour (0xff050505));
    {
        juce::String t = GuttaKitchenTimerProcessor::presetName (preset);
        if (preset == 0)
            t += " . " + juce::String (GuttaKitchenTimerProcessor::presetName (
                     st == (int) LS::Learned
                         ? juce::jlimit (1, 4, proc.detectedSource.load()) : 1));
        text ({ 54, 97, 330, 38 }, t, 21.0f, juce::Colours::white,
              juce::Justification::centredLeft);
    }
    // A / B lights: lit side glows, dark side dims (baked A-red/B-dark
    // must not lie when B is the live side).
    if (bSide)
    {
        cover ({ 472, 92, 44, 44 }, juce::Colour (0x8c000000), 7.0f);
        text ({ 472, 92, 44, 44 }, "A", 22.0f, juce::Colour (0xff9a9a9a));
        cover ({ 527, 92, 44, 44 }, juce::Colour (0xffc8102e), 7.0f);
        text ({ 527, 92, 44, 44 }, "B", 22.0f, juce::Colours::white);
    }
    g.setColour (juce::Colour (0xffffc233));
    g.drawRoundedRectangle (R (regionDesign (bSide ? 3 : 2)).expanded (2.0f * sx),
                            9.0f * sx, 2.5f * sx);
    // LEARN dot + state word + progress light.
    {
        juce::Colour c = st == (int) LS::Learned ? juce::Colour (0xff20ff60)
            : st == (int) LS::Learning
                ? ((timerTicks / 4) % 2 == 0 ? juce::Colours::white
                                             : juce::Colour (0xffffc233))
            : st == (int) LS::NoSignal ? juce::Colour (0xff802020)
                                       : juce::Colours::white;
        const float cx = 1035.0f * sx, cy = 112.0f * sy, rad = 9.0f * sx;
        g.setColour (c.withAlpha (0.35f));
        g.fillEllipse (cx - rad * 1.8f, cy - rad * 1.8f, rad * 3.6f, rad * 3.6f);
        g.setColour (c);
        g.fillEllipse (cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
        if (st != (int) LS::Idle)
        {
            g.setColour (juce::Colour (0xffb00d24));
            g.fillRoundedRectangle (R ({ 1062, 94, 182, 38 }), 4.0f * sx);
            juce::String t = st == (int) LS::Learning
                ? "LEARNING " + juce::String ((int) std::round (
                      proc.learnProgress.load() * 100.0f)) + "%"
                : st == (int) LS::Learned ? "LEARNED" : "NO SIGNAL";
            text ({ 1062, 94, 182, 38 }, t, 23.0f, juce::Colours::white);
        }
        if (st == (int) LS::Learning)
        {
            auto bar = R ({ 994, 133, 257, 5 });
            g.setColour (juce::Colour (0xffffc233));
            g.fillRect (bar.removeFromLeft (
                bar.getWidth() * juce::jlimit (0.0f, 1.0f,
                                               proc.learnProgress.load())));
        }
    }
    // REVERB rings ride SPACE, centre light rides WET.
    {
        const float cx = 207.0f * sx, cy = 325.0f * sy;
        const float rad = (34.0f + 0.85f * space) * sx;
        g.setColour (juce::Colour (0xffff3020).withAlpha (0.55f));
        g.drawEllipse (cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, 3.0f * sx);
        g.setColour (juce::Colour (0xffff8030).withAlpha (0.35f));
        g.drawEllipse (cx - rad * 0.66f, cy - rad * 0.66f,
                       rad * 1.32f, rad * 1.32f, 2.0f * sx);
        const float lr = (9.0f + 0.16f * wet) * sx;
        g.setColour (juce::Colour (0xffffe9b0).withAlpha (0.4f));
        g.fillEllipse (cx - lr * 1.8f, cy - lr * 1.8f, lr * 3.6f, lr * 3.6f);
        g.setColour (juce::Colour (0xfffff3d0));
        g.fillEllipse (cx - lr, cy - lr, lr * 2.0f, lr * 2.0f);
        cover ({ 117, 446, 180, 38 }, juce::Colour (0xff0a0a0a));
        text ({ 117, 448, 180, 34 },
              "SPACE " + juce::String ((int) std::round (space)) + "%",
              20.0f, juce::Colours::white);
    }
    // Stopwatch hand: TIME division, or LEARN progress while clocking.
    {
        const float cx = 550.0f * sx, cy = 328.0f * sy;
        g.setColour (juce::Colour (0xffefe6d4)); // baked hand erased
        g.fillRect (R ({ 545, 250, 10, 70 }));
        const float frac = st == (int) LS::Learning
            ? juce::jlimit (0.0f, 1.0f, proc.learnProgress.load())
            : (float) timeIdx / 4.0f * 0.75f;
        const float ang = (-90.0f + 360.0f * frac)
                          * juce::MathConstants<float>::pi / 180.0f;
        const float len = 116.0f * sx;
        const float tx = cx + len * std::cos (ang), ty = cy + len * std::sin (ang);
        g.setColour (juce::Colour (0xff8c0d18));
        g.drawLine (cx, cy, tx, ty, 6.0f * sx);
        g.setColour (juce::Colour (0xffff2020));
        g.drawLine (cx, cy, tx, ty, 3.0f * sx);
        g.setColour (juce::Colour (0xffffc233));
        g.fillEllipse (tx - 5.0f * sx, ty - 5.0f * sx, 10.0f * sx, 10.0f * sx);
        g.setColour (juce::Colour (0xff8c0d18));
        g.fillEllipse (cx - 8.0f * sx, cy - 8.0f * sx, 16.0f * sx, 16.0f * sx);
        if (st == (int) LS::Learned)
        {
            juce::String t = juce::String ((int) std::round (bpm)) + " BPM";
            const int kr = proc.keyRoot.load();
            if (kr >= 0 && kr < 12 && ! proc.keyUnsure.load())
            {
                static const char* names[12] = { "C","C#","D","D#","E","F",
                                                 "F#","G","G#","A","A#","B" };
                t += " . " + juce::String (names[kr])
                   + (proc.keyMinor.load() ? " MINOR" : " MAJOR");
            }
            cover ({ 460, 468, 180, 26 }, juce::Colour (0xff141414));
            text ({ 460, 468, 180, 26 }, t, 17.0f, gold);
        }
    }
    // DELAY bar rides ECHO; division + ms are live.
    {
        cover ({ 840, 240, 32, 172 }, juce::Colour (0xf0050505), 8.0f);
        auto col = R ({ 848, 248, 16, 156 });
        const float f = juce::jlimit (0.0f, 1.0f, echo / 70.0f);
        g.setColour (juce::Colour (0xff3a3a3a));
        g.fillRoundedRectangle (col, 7.0f * sx);
        if (f > 0.0f)
        {
            auto fill = col.withTop (col.getBottom() - col.getHeight() * f);
            g.setColour (juce::Colour (0xffff2020));
            g.fillRoundedRectangle (fill, 7.0f * sx);
            g.setColour (juce::Colour (0xffffc233));
            g.fillEllipse (col.getCentreX() - 5.0f * sx, fill.getY() - 5.0f * sy,
                           10.0f * sx, 10.0f * sx);
        }
        cover ({ 772, 446, 180, 38 }, juce::Colour (0xff0a0a0a));
        text ({ 772, 448, 180, 34 },
              juce::String (GuttaKitchenTimerProcessor::timeName (timeIdx))
                  + " . " + juce::String (delayMs) + "ms",
              20.0f, juce::Colours::white);
    }
    // IN / OUT meter lights in the pictured columns.
    auto meter = [&] (float designX, float db)
    {
        auto col = R ({ designX - 2.0f, 212, 52, 246 });
        g.setColour (juce::Colour (0xff050505));
        g.fillRect (col);
        const int segs = 18, lit = meterSegs (db);
        for (int i = 0; i < lit; ++i)
        {
            const float t = (float) i / (float) segs;
            g.setColour (t > 0.85f ? juce::Colour (0xffff2020)
                       : t > 0.65f ? juce::Colour (0xffffc233)
                                   : juce::Colour (0xff20ff60));
            const float segH = col.getHeight() / segs;
            g.fillRect (col.getX(), col.getBottom() - segH * (i + 1) + 1.0f,
                        col.getWidth(), segH - 2.0f);
        }
    };
    meter (1041.0f, proc.inLevelDb.load());
    meter (1135.0f, proc.outLevelDb.load());
    // Sliders: live thumb + fill + knob pointer light + number.
    const float vals[5] = { space, time, echo, wet, output };
    const float norms[5] = { space / 100.0f, time / 4.0f, echo / 70.0f,
                             wet / 60.0f, (output + 12.0f) / 18.0f };
    const juce::String valText[5] = {
        juce::String ((int) std::round (space)) + "%",
        GuttaKitchenTimerProcessor::timeName (timeIdx),
        juce::String ((int) std::round (echo)) + "%",
        juce::String ((int) std::round (wet)) + "%",
        (output >= 0 ? "+" : "") + juce::String (output, 1) + "dB" };
    for (int i = 0; i < 5; ++i)
    {
        const float n = juce::jlimit (0.0f, 1.0f, norms[i]);
        cover ({ trackX0[i] - 5.0f, 586, trackX1[i] - trackX0[i] + 10.0f, 28 },
               juce::Colour (0xff161616), 8.0f);
        const float y = 600.0f * sy;
        g.setColour (juce::Colour (0xff555555));
        g.drawLine (trackX0[i] * sx, y, trackX1[i] * sx, y, 4.0f * sx);
        const float thumbX = (trackX0[i] + n * (trackX1[i] - trackX0[i])) * sx;
        g.setColour (juce::Colour (0xffff2020));
        g.drawLine (trackX0[i] * sx, y, thumbX, y, 4.0f * sx);
        auto thumb = juce::Rectangle<float> (thumbX - 8.0f * sx, 586.0f * sy,
                                             16.0f * sx, 28.0f * sy);
        g.setColour (juce::Colour (0xffc9c9c9));
        g.fillRoundedRectangle (thumb, 4.0f * sx);
        g.setColour (juce::Colour (0xff333333));
        g.drawRoundedRectangle (thumb, 4.0f * sx, 1.5f * sx);
        g.setColour (juce::Colour (0xffff2020));
        g.fillRect (thumbX - 1.5f * sx, 590.0f * sy, 3.0f * sx, 20.0f * sy);
        if (i < 4) // pictured knob icon pointer light
        {
            const float ang = (-225.0f + 270.0f * n)
                              * juce::MathConstants<float>::pi / 180.0f;
            const float dx = (knobCx[i] + 15.0f * std::cos (ang)) * sx;
            const float dy = (600.0f + 15.0f * std::sin (ang)) * sy;
            g.setColour (juce::Colour (0xffff2020).withAlpha (0.4f));
            g.fillEllipse (dx - 7.0f * sx, dy - 7.0f * sx, 14.0f * sx, 14.0f * sx);
            g.setColour (juce::Colour (0xffff2020));
            g.fillEllipse (dx - 4.0f * sx, dy - 4.0f * sx, 8.0f * sx, 8.0f * sx);
        }
        cover ({ colCx[i] - 58.0f, 618, 116, 36 }, juce::Colour (0xff161616));
        text ({ colCx[i] - 58.0f, 618, 116, 36 }, valText[i], 20.0f,
              i == 1 ? juce::Colour (0xffff4040) : gold);
        (void) vals;
    }
    // SOLO mark on the pictured name.
    if (const int solo = proc.soloMode(); solo >= 1 && solo <= 5)
    {
        const float cx = colCx[solo - 1];
        cover ({ cx - 32.0f, 510, 64, 19 }, juce::Colour (0xffffc233), 9.0f);
        text ({ cx - 32.0f, 510, 64, 19 }, "SOLO", 13.0f,
              juce::Colour (0xff141414));
        g.setColour (juce::Colour (0xffffc233));
        g.fillRect (R ({ cx - 55.0f, 560, 110, 3 }));
    }
    // Producer in the room: live teacher line, OPEN = WHY steps.
    if (! lessonOpen)
    {
        cover ({ 44, 716, 508, 54 }, juce::Colour (0xff141414));
        g.setColour (juce::Colour (0xffe8e0cc));
        g.setFont (juce::Font (juce::FontOptions (16.0f * sx)));
        g.drawFittedText (proc.teacherLine(), R ({ 52, 718, 492, 50 }).toNearestInt(),
                          juce::Justification::centredLeft, 2, 0.85f);
    }
    else
    {
        cover ({ 28, 676, 1038, 102 }, juce::Colour (0xff111111), 12.0f);
        g.setColour (juce::Colour (0xffb8860b));
        g.drawRoundedRectangle (R ({ 28, 676, 1038, 102 }), 12.0f * sx, 2.0f * sx);
        juce::String body = lessonStep == 0 ? proc.teacherLine()
            : lessonStep <= 5 ? proc.whyLine (lessonStep - 1)
                              : proc.reverbVsDelayLine();
        text ({ 52, 684, 700, 26 },
              "CLASS IS IN SESSION  " + juce::String (lessonStep + 1) + "/7",
              19.0f, juce::Colour (0xffff4040), juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xfff2ead8));
        g.setFont (juce::Font (juce::FontOptions (17.0f * sx)));
        g.drawFittedText (body, R ({ 52, 712, 990, 58 }).toNearestInt(),
                          juce::Justification::topLeft, 3, 0.85f);
        text ({ 830, 684, 220, 26 }, "tap box = next step", 14.0f, gold,
              juce::Justification::centredRight);
        cover ({ 1095, 696, 148, 40 }, juce::Colour (0xff8c0d18), 10.0f);
        text ({ 1095, 696, 148, 40 }, "CLOSE v", 21.0f, juce::Colours::white);
    }
    // Pressed light: the pictured control under the finger lights up.
    if (pressedRegion >= 0)
    {
        auto r = R (regionDesign (pressedRegion));
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.fillRoundedRectangle (r, 10.0f * sx);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.drawRoundedRectangle (r.expanded (2.0f * sx), 10.0f * sx, 2.5f * sx);
    }
}
