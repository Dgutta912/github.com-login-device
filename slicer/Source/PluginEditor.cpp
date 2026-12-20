#include "PluginEditor.h"
#include <GuttaSlicerFaceData.h>
#include <cmath>
// Gutta's words art, one drawImage. Overlay ONLY where he ordered:
// live caption words in the pictured word-box lane + pictured
// lights connected. Regions (1586x992 art px):
//  1 preset box   2 A   3 B   4 LEARN   5 caption lane
//  6 DOUBLE CHOP  7 CHOP  8 REVERSE  9 FREEZE  10 SOLO CHOP
// 11 AUTO        12 OPEN
// 20 RATE 21 REPEATS 22 MIX 23 LENGTH 24 DECAY 25 OUTPUT (knobs)
// Moves: Double=2, Chop=1, Reverse=3.
namespace
{
    constexpr float DW = 1586.0f, DH = 992.0f;
    juce::Rectangle<float> designRect (int r)
    {
        switch (r)
        {
            case 1:  return { 35, 97, 492, 58 };      // AUTO - VOCAL box
            case 2:  return { 558, 104, 56, 56 };     // A
            case 3:  return { 620, 104, 56, 56 };     // B
            case 4:  return { 1172, 112, 378, 64 };   // LEARN
            case 5:  return { 37, 192, 1153, 267 };   // caption lane
            case 6:  return { 254, 774, 285, 71 };    // DOUBLE CHOP
            case 7:  return { 558, 774, 229, 71 };    // CHOP
            case 8:  return { 800, 774, 242, 71 };    // REVERSE
            case 9:  return { 32, 774, 205, 71 };     // FREEZE
            case 10: return { 1059, 774, 243, 71 };   // SOLO CHOP
            case 11: return { 1318, 774, 212, 71 };   // AUTO: OFF
            case 12: return { 1288, 877, 229, 73 };   // OPEN
            case 20: return { 47, 620, 99, 109 };     // RATE knob
            case 21: return { 320, 620, 99, 109 };    // REPEATS knob
            case 22: return { 642, 620, 104, 109 };   // MIX knob
            case 23: return { 910, 620, 104, 109 };   // LENGTH knob
            case 24: return { 1187, 620, 104, 109 };  // DECAY knob
            case 25: return { 1458, 620, 104, 109 };  // OUTPUT knob
            default: return {};
        }
    }
    bool isKnob (int r) { return r >= 20 && r <= 25; }
    // Caption lane inner word-box grid: 8 across x 2 rows (the
    // processor's 16-box caption window), inside the pictured lane.
    juce::Rectangle<float> laneDesign() { return { 52, 282, 1123, 150 }; }
}
GuttaSlicerAudioProcessorEditor::GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setOpaque (true);
    face = juce::ImageCache::getFromMemory (BinaryData::GuttaSlicerFace_jpg,
                                            BinaryData::GuttaSlicerFace_jpgSize);
    setResizable (true, true);
    setResizeLimits (793, 496, 1586, 992);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (DW / DH);
    setSize (1269, 794);
    resized();
    // No wasShowing gate: an AU editor can exist before isShowing()
    // ever flips true in the host, which froze captions/lights.
    // Timer + paint start NOW, unconditionally.
    startTimerHz (15);
    lastSignature = displaySignature();
}
GuttaSlicerAudioProcessorEditor::~GuttaSlicerAudioProcessorEditor() { stopTimer(); }
void GuttaSlicerAudioProcessorEditor::resized()
{
    // Cache the scaled face once per size (2017 Air): paint blits
    // it, never rescales the 1586x992 JPG per frame.
    if (face.isValid() && getWidth() > 0 && getHeight() > 0)
        scaledFace = (getWidth() == face.getWidth()
                      && getHeight() == face.getHeight())
            ? face
            : face.rescaled (getWidth(), getHeight(),
                             juce::Graphics::highResamplingQuality);
    requestRepaint();
}
void GuttaSlicerAudioProcessorEditor::requestRepaint()
{
    ++repaintReqCount;
    lastSignature = displaySignature();
    repaint();
}
juce::String GuttaSlicerAudioProcessorEditor::displaySignature()
{
    auto segs = [] (float db) { return db <= -60.0f ? 0 : (int) std::round (
        juce::jlimit (0.0f, 1.0f, (db + 36.0f) / 36.0f) * 18.0f); };
    juce::String s;
    s << processor.rateDivision() << '|' << processor.repeats() << '|'
      << juce::String (processor.mixPercent(), 1) << '|'
      << juce::String (processor.knobLengthMs(), 0) << '|'
      << juce::String (processor.decayPercent(), 1) << '|'
      << juce::String (processor.outputDb(), 1) << '|'
      << processor.selectedPresetIndex() << '|' << (processor.listeningB() ? 1 : 0)
      << '|' << processor.learnState() << '|'
      << (int) std::round (processor.learnProgress() * 100.0) << '|'
      << processor.captionCount() << '|' << processor.captionWindowStart()
      << '|' << processor.markedIndex() << '|' << processor.lockedCount()
      << '|' << (processor.captionReading() ? 1 : 0)
      << (int) std::round (processor.captionReadProgress() * 100.0) << '|'
      << (processor.frozen() ? 1 : 0) << (processor.soloChop() ? 1 : 0)
      << (processor.autoMode() ? 1 : 0) << (processor.openMode() ? 1 : 0)
      << '|' << (processor.activeVoiceCount() > 0 ? 1 : 0) << '|'
      << segs (processor.inLevelDb()) << '|' << segs (processor.outLevelDb())
      << '|' << pressedRegion << '|' << dragKnob << '|'
      << (processor.learnState() == 1 ? (int) ((timerTicks / 4) % 2) : 0)
      << '|' << (int) std::round (processor.bpm()) << '|'
      << processor.keyText() << '|' << processor.producerLine().hashCode64();
    // Locked-word badges in the visible window.
    const int start = processor.captionWindowStart();
    for (int slot = 0; slot < 16; ++slot)
    {
        const int idx = start + slot;
        if (idx >= processor.captionCount()) break;
        const int rem = processor.captionRememberedIndex (idx);
        s << '|' << (rem >= 0 ? processor.rememberedMove (rem) : -9);
    }
    return s;
}
void GuttaSlicerAudioProcessorEditor::timerCallback()
{
    ++timerTicks;
    // Repaint-on-change: captions/lights/meters move it, a still
    // face costs one signature compare (2017 Air fan law).
    if (displaySignature() != lastSignature) requestRepaint();
}
void GuttaSlicerAudioProcessorEditor::setEditorShowingForTest (bool)
{ requestRepaint(); } // showing never gates paint/timer (AU fix)
juce::Rectangle<float> GuttaSlicerAudioProcessorEditor::regionRect (int r) const
{
    auto d = designRect (r);
    const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
    return { d.getX() * sx, d.getY() * sy, d.getWidth() * sx, d.getHeight() * sy };
}
int GuttaSlicerAudioProcessorEditor::regionAt (juce::Point<int> pos) const
{
    for (int r : { 20, 21, 22, 23, 24, 25, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12, 5 })
        if (regionRect (r).contains (pos.toFloat())) return r;
    return -1;
}
juce::Rectangle<float> GuttaSlicerAudioProcessorEditor::captionBoxRect (int slot) const
{
    auto lane = laneDesign();
    const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
    const float bw = lane.getWidth() / 8.0f, bh = lane.getHeight() / 2.0f;
    juce::Rectangle<float> d { lane.getX() + bw * (float) (slot % 8) + 3.0f,
                               lane.getY() + bh * (float) (slot / 8) + 3.0f,
                               bw - 6.0f, bh - 6.0f };
    return { d.getX() * sx, d.getY() * sy, d.getWidth() * sx, d.getHeight() * sy };
}
int GuttaSlicerAudioProcessorEditor::captionBoxAt (juce::Point<int> pos) const
{
    if (processor.captionCount() <= 0) return -1;
    const int start = processor.captionWindowStart();
    for (int slot = 0; slot < 16; ++slot)
    {
        const int idx = start + slot;
        if (idx >= processor.captionCount()) break;
        if (captionBoxRect (slot).contains (pos.toFloat())) return idx;
    }
    return -1;
}
void GuttaSlicerAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{ setMouseCursor (regionAt (e.getPosition()) >= 0 ? juce::MouseCursor::PointingHandCursor
                                                  : juce::MouseCursor::NormalCursor); }

void GuttaSlicerAudioProcessorEditor::applyKnobDrag (int region, float deltaPx)
{
    switch (region)
    {
        case 20: processor.setRateDivision ((int) dragStartValue
                     + (int) std::lround (deltaPx / 24.0f)); break;
        case 21: processor.setRepeats ((int) dragStartValue
                     + (int) std::lround (deltaPx / 12.0f)); break;
        case 22: processor.setMixPercent (dragStartValue + deltaPx * 100.0 / 160.0); break;
        case 23: processor.setKnobLengthMs (std::round (
                     (dragStartValue + deltaPx * 950.0 / 220.0) / 5.0) * 5.0); break;
        case 24: processor.setDecayPercent (dragStartValue + deltaPx * 100.0 / 160.0); break;
        case 25: processor.setOutputDb (std::round (
                     (dragStartValue + deltaPx * 24.0 / 180.0) * 10.0) / 10.0); break;
        default: break;
    }
    requestRepaint();
}
void GuttaSlicerAudioProcessorEditor::resetKnob (int region)
{
    switch (region)
    {
        case 20: processor.setRateDivision (2); break;
        case 21: processor.setRepeats (4); break;
        case 22: processor.setMixPercent (65.0); break;
        case 23: processor.setKnobLengthMs (250.0); break;
        case 24: processor.setDecayPercent (85.0); break;
        case 25: processor.setOutputDb (0.0); break;
        default: break;
    }
    requestRepaint();
}
void GuttaSlicerAudioProcessorEditor::mouseWheelMove (
    const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int region = regionAt (e.getPosition());
    if (region == 1) // wheel the preset box (locks/arms like a click)
    { processor.cyclePresetBox (wheel.deltaY > 0.0f); requestRepaint(); return; }
    if (! isKnob (region)) return;
    const float step = wheel.deltaY > 0.0f ? 1.0f : -1.0f;
    switch (region)
    {
        case 20: processor.setRateDivision (processor.rateDivision() + (int) step); break;
        case 21: processor.setRepeats (processor.repeats() + (int) step); break;
        case 22: processor.setMixPercent (processor.mixPercent() + step * 2.0); break;
        case 23: processor.setKnobLengthMs (processor.knobLengthMs() + step * 10.0); break;
        case 24: processor.setDecayPercent (processor.decayPercent() + step * 2.0); break;
        case 25: processor.setOutputDb (processor.outputDb() + step * 0.5); break;
        default: break;
    }
    requestRepaint();
}

void GuttaSlicerAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    pressedRegion = regionAt (e.getPosition());
    requestRepaint(); // pressed light under the finger, same frame
    if (isKnob (pressedRegion))
    {
        dragKnob = pressedRegion;
        dragStartY = (float) e.getPosition().y;
        switch (dragKnob)
        {
            case 20: dragStartValue = processor.rateDivision(); break;
            case 21: dragStartValue = processor.repeats(); break;
            case 22: dragStartValue = processor.mixPercent(); break;
            case 23: dragStartValue = processor.knobLengthMs(); break;
            case 24: dragStartValue = processor.decayPercent(); break;
            case 25: dragStartValue = processor.outputDb(); break;
            default: dragStartValue = 0.0; break;
        }
    }
    else if (pressedRegion == 5)
    {
        // MOVE 1: pick the exact printed word.
        const int cap = captionBoxAt (e.getPosition());
        if (cap >= 0) { processor.pickCaptionWord (cap); requestRepaint(); return; }
        // No captions yet: drag-mark on the lane (take control).
        const double dur = processor.timelineDurationSeconds();
        if (dur > 0.0)
        {
            auto rect = regionRect (5);
            const float t = juce::jlimit (0.0f, 1.0f, ((float) e.getPosition().x - rect.getX()) / rect.getWidth());
            marking = true;
            markStartSec = processor.timelineStartSeconds() + dur * t;
            processor.selectWordAtSongTime (markStartSec,
                                            processor.knobLengthMs(), false);
        }
    }
}
void GuttaSlicerAudioProcessorEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragKnob >= 0)
    {
        float delta = dragStartY - (float) e.getPosition().y;
        if (e.mods.isShiftDown()) delta *= 0.25f;
        applyKnobDrag (dragKnob, delta);
        return;
    }
    if (! marking) return;
    const double dur = processor.timelineDurationSeconds();
    if (dur <= 0.0) return;
    auto rect = regionRect (5);
    const float t = juce::jlimit (0.0f, 1.0f, ((float) e.getPosition().x - rect.getX()) / rect.getWidth());
    const double endSec = processor.timelineStartSeconds() + dur * t;
    const double a = juce::jmin (markStartSec, endSec);
    const double lenMs = juce::jmax (50.0, std::abs (endSec - markStartSec) * 1000.0);
    processor.selectWordAtSongTime (a, lenMs, false);
    requestRepaint();
}
void GuttaSlicerAudioProcessorEditor::mouseUp (const juce::MouseEvent& e)
{
    if (dragKnob >= 0) dragKnob = -1;
    else if (marking) { processor.commitWordSelection(); marking = false; }
    else if (regionAt (e.getPosition()) == pressedRegion)
    {
        const bool backwards = e.mods.isShiftDown() || e.mods.isRightButtonDown();
        switch (pressedRegion)
        {
            case 1:  processor.cyclePresetBox (! backwards); break; // MOVE 2: preset locks in box
            case 2:  processor.setListenB (false); break;
            case 3:  processor.setListenB (true); break;
            case 4:  processor.startLearn(); break;
            case 6:  processor.applyMoveToMarkedWord ((int) SlicerMove::Double); break;
            case 7:  processor.applyMoveToMarkedWord ((int) SlicerMove::Chop); break;
            case 8:  processor.applyMoveToMarkedWord ((int) SlicerMove::Reverse); break;
            case 9:  processor.toggleFreeze(); break;
            case 10: processor.toggleSoloChop(); break;
            case 11: processor.toggleAutoMode(); break;
            case 12: processor.toggleOpenMode(); break;
            default: break;
        }
    }
    pressedRegion = -1;
    requestRepaint();
}
void GuttaSlicerAudioProcessorEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int region = regionAt (e.getPosition());
    if (isKnob (region)) resetKnob (region);
    else if (region == 5)
    {
        // MOVE 3: double-click the word = unlock it (stays picked).
        const int cap = captionBoxAt (e.getPosition());
        if (cap >= 0) processor.pickCaptionWord (cap);
        processor.unlockMarkedWord();
        requestRepaint();
    }
}
void GuttaSlicerAudioProcessorEditor::paintCaptionLane (juce::Graphics& g)
{
    const int count = processor.captionCount();
    if (count <= 0 && ! processor.captionReading())
    {
        // No real words yet: baked words stay exact, but a marked
        // word still shows its live box/badge in the pictured lane.
        const int marked = processor.markedIndex();
        const double dur = processor.timelineDurationSeconds();
        if (marked < 0 || dur <= 0.0) return;
        const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
        auto lane = laneDesign();
        const double t = (processor.rememberedSongSeconds (marked)
                          - processor.timelineStartSeconds()) / dur;
        const float bw = juce::jmax (90.0f, (float) (processor.rememberedLengthMs (marked)
                                  / 1000.0 / dur) * lane.getWidth());
        const float bx = juce::jlimit (lane.getX(), lane.getRight() - bw,
            lane.getX() + (float) t * lane.getWidth() - bw * 0.5f);
        juce::Rectangle<float> box { bx * sx, (lane.getY() + 18.0f) * sy,
                                     bw * sx, (lane.getHeight() - 36.0f) * sy };
        const int move = processor.rememberedMove (marked);
        g.setColour (juce::Colour (0xd9050505));
        g.fillRoundedRectangle (box, 8.0f * sx);
        g.setColour (move >= 0 ? juce::Colour (0xffff2020)
                               : juce::Colours::yellow);
        g.drawRoundedRectangle (box, 8.0f * sx, 3.0f * sx);
        g.setFont (juce::Font (juce::FontOptions (24.0f * sx, juce::Font::bold)));
        g.drawText (move >= 0 ? processor.moveTag (move) + " LOCKED"
                              : "PICKED",
                    box.toNearestInt(), juce::Justification::centred, false);
        return;
    }
    const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
    auto lane = laneDesign();
    juce::Rectangle<float> lanePx { lane.getX() * sx, lane.getY() * sy,
                                    lane.getWidth() * sx, lane.getHeight() * sy };
    g.setColour (juce::Colour (0xff050505));
    g.fillRoundedRectangle (lanePx, 10.0f * sx);
    const int start = processor.captionWindowStart();
    const int marked = processor.markedIndex();
    for (int slot = 0; slot < 16; ++slot)
    {
        const int idx = start + slot;
        if (idx >= count) break;
        auto box = captionBoxRect (slot);
        const int rem = processor.captionRememberedIndex (idx);
        const int move = rem >= 0 ? processor.rememberedMove (rem) : -1;
        const bool picked = rem >= 0 && rem == marked;
        g.setColour (move >= 0 ? juce::Colour (0xff3a0505)
                               : juce::Colour (0xff141414));
        g.fillRoundedRectangle (box, 8.0f * sx);
        g.setColour (picked ? juce::Colours::yellow
                            : move >= 0 ? juce::Colour (0xffff2020)
                                        : juce::Colour (0xffb8860b));
        g.drawRoundedRectangle (box, 8.0f * sx, (picked || move >= 0 ? 3.0f : 1.5f) * sx);
        auto word = processor.captionLabel (idx).toUpperCase();
        float fontPx = 34.0f * sx;
        g.setFont (juce::Font (juce::FontOptions (fontPx, juce::Font::bold)));
        while (fontPx > 11.0f * sx
               && g.getCurrentFont().getStringWidthFloat (word) > box.getWidth() - 8.0f * sx)
        {
            fontPx -= 2.0f * sx;
            g.setFont (juce::Font (juce::FontOptions (fontPx, juce::Font::bold)));
        }
        g.setColour (picked ? juce::Colours::yellow
                            : (slot % 2 == 0 ? juce::Colour (0xffffc233)
                                             : juce::Colours::white));
        g.drawText (word, box.toNearestInt(), juce::Justification::centred, false);
        if (move >= 0) // badge: what the lock does (REV / RR^ / CHOP ...)
        {
            auto badge = box.removeFromTop (20.0f * sy).removeFromRight (52.0f * sx);
            g.setColour (juce::Colour (0xffff2020));
            g.fillRoundedRectangle (badge, 5.0f * sx);
            g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (13.0f * sx, juce::Font::bold)));
            g.drawText (processor.moveTag (move), badge.toNearestInt(),
                        juce::Justification::centred, false);
        }
    }
    if (processor.captionReading())
    {
        g.setColour (juce::Colour (0xffffc233));
        g.setFont (juce::Font (juce::FontOptions (15.0f * sx, juce::Font::bold)));
        auto strip = lanePx.removeFromBottom (20.0f * sy);
        g.drawText ("READING WORDS " + juce::String ((int) std::round (
                        processor.captionReadProgress() * 100.0)) + "%",
                    strip.toNearestInt(), juce::Justification::centred, false);
    }
}
void GuttaSlicerAudioProcessorEditor::paintLights (juce::Graphics& g)
{
    const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
    auto glow = [&] (juce::Rectangle<float> design, juce::Colour c, float w)
    {
        juce::Rectangle<float> r { design.getX() * sx, design.getY() * sy,
                                   design.getWidth() * sx, design.getHeight() * sy };
        g.setColour (c.withAlpha (0.35f));
        g.drawRoundedRectangle (r.expanded (3.0f * sx), 10.0f * sx, w * 2.2f * sx);
        g.setColour (c);
        g.drawRoundedRectangle (r, 10.0f * sx, w * sx);
    };
    // LEARN dot light (pictured white dot in the red LEARN pill).
    {
        const int st = processor.learnState(); // 0 idle 1 listening 2 learned
        juce::Colour c = st == 2 ? juce::Colour (0xff20ff60)
                       : st == 1 ? ((timerTicks / 4) % 2 == 0
                                        ? juce::Colours::white
                                        : juce::Colour (0xffffc233))
                                 : juce::Colours::white;
        const float cx = 1282.0f * sx, cy = 131.0f * sy, rad = 12.0f * sx;
        g.setColour (c.withAlpha (0.35f));
        g.fillEllipse (cx - rad * 1.7f, cy - rad * 1.7f, rad * 3.4f, rad * 3.4f);
        g.setColour (c);
        g.fillEllipse (cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
        if (st == 1) // learn progress light bar under the pill
        {
            auto bar = regionRect (4).removeFromBottom (5.0f * sy);
            g.setColour (juce::Colour (0xffffc233));
            g.fillRect (bar.removeFromLeft (
                bar.getWidth() * (float) processor.learnProgress()));
        }
    }
    // A / B lights: lit side glows; baked B-green dims when A is live.
    if (! processor.listeningB())
    {
        auto b = designRect (3);
        juce::Rectangle<float> br { b.getX() * sx, b.getY() * sy,
                                    b.getWidth() * sx, b.getHeight() * sy };
        g.setColour (juce::Colour (0xff1a1d1a));
        g.fillRoundedRectangle (br.reduced (3.0f * sx), 8.0f * sx);
        g.setColour (juce::Colour (0xff9a9a9a));
        g.setFont (juce::Font (juce::FontOptions (26.0f * sx, juce::Font::bold)));
        g.drawText ("B", br.toNearestInt(), juce::Justification::centred, false);
    }
    glow (designRect (processor.listeningB() ? 3 : 2),
          processor.listeningB() ? juce::Colour (0xff20ff60)
                                 : juce::Colour (0xffffc233), 2.5f);
    // Active pictured buttons glow.
    if (processor.frozen())   glow (designRect (9),  juce::Colour (0xff66ccff), 2.5f);
    if (processor.soloChop()) glow (designRect (10), juce::Colour (0xffff2020), 2.5f);
    if (processor.autoMode()) glow (designRect (11), juce::Colour (0xff20ff60), 2.5f);
    if (processor.openMode()) glow (designRect (12), juce::Colour (0xffffc233), 2.5f);
    if (processor.activeVoiceCount() > 0)
        glow (designRect (7), juce::Colour (0xffff2020), 2.0f);
    // Knob pointer lights: red dot rides each pictured knob.
    const double norm[6] = {
        processor.rateDivision() / 5.0,
        (processor.repeats() - 1) / 15.0,
        processor.mixPercent() / 100.0,
        (processor.knobLengthMs() - 50.0) / 950.0,
        processor.decayPercent() / 100.0,
        (processor.outputDb() + 12.0) / 24.0 };
    for (int i = 0; i < 6; ++i)
    {
        auto k = regionRect (20 + i);
        const float cx = k.getCentreX(), cy = k.getCentreY();
        const float rad = 36.0f * sx;
        const float ang = (-225.0f + 270.0f * (float) juce::jlimit (0.0, 1.0, norm[i]))
                          * juce::MathConstants<float>::pi / 180.0f;
        const float dx = cx + rad * std::cos (ang), dy = cy + rad * std::sin (ang);
        g.setColour (juce::Colour (0xffff2020).withAlpha (0.4f));
        g.fillEllipse (dx - 9.0f * sx, dy - 9.0f * sx, 18.0f * sx, 18.0f * sx);
        g.setColour (juce::Colour (0xffff2020));
        g.fillEllipse (dx - 5.0f * sx, dy - 5.0f * sx, 10.0f * sx, 10.0f * sx);
    }
    // IN / OUT meter lights in the pictured LEVELS columns.
    auto meter = [&] (float designX, float db)
    {
        const float top = 240.0f, bot = 462.0f, w = 62.0f;
        juce::Rectangle<float> col { (designX - 2.0f) * sx, top * sy, (w + 4.0f) * sx, (bot - top) * sy };
        g.setColour (juce::Colour (0xff050505));
        g.fillRect (col);
        const float frac = db <= -60.0f ? 0.0f : juce::jlimit (0.0f, 1.0f, (db + 36.0f) / 36.0f);
        const int segs = 18, lit = (int) std::round (frac * segs);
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
    meter (1288.0f, processor.inLevelDb());
    meter (1448.0f, processor.outLevelDb());
}
void GuttaSlicerAudioProcessorEditor::paintLiveText (juce::Graphics& g)
{
    // Live numbers/words on their pictured spots (1586x992 art px).
    // Fresh insert prints the pictured values exactly; from there
    // every number/word follows the real state - nothing frozen.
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
    const juce::Colour red (0xffff2020), dark (0xff1c1e20);
    // Version truth over the baked 2056.
    cover ({ 1496, 58, 74, 26 }, juce::Colour (0xff8a8f94), 3.0f);
    text ({ 1496, 58, 74, 26 }, "v1.0.13", 19.0f, juce::Colour (0xff141414),
          juce::Justification::centredRight);
    // Preset box: live preset/AUTO name (dropdown arrow stays).
    cover ({ 44, 102, 428, 48 }, juce::Colour (0xff050505));
    text ({ 58, 104, 400, 44 }, processor.presetBoxText(), 26.0f,
          juce::Colours::white, juce::Justification::centredLeft);
    // LEARN state word (dot/progress light is in paintLights).
    if (const int st = processor.learnState(); st != 0)
    {
        cover ({ 1320, 108, 215, 52 }, juce::Colour (0xffb00d24), 8.0f);
        text ({ 1320, 108, 215, 52 },
              st == 1 ? "LEARNING " + juce::String ((int) std::round (
                            processor.learnProgress() * 100.0)) + "%"
                      : "LEARNED",
              27.0f, juce::Colours::white);
    }
    // BPM / key truth, bottom-right of the pictured lane, once read.
    if (processor.bpm() > 0.0 || processor.keyText().isNotEmpty())
    {
        juce::String t;
        if (processor.bpm() > 0.0)
            t << (int) std::round (processor.bpm()) << " BPM";
        if (processor.keyText().isNotEmpty())
            t << (t.isEmpty() ? "" : " . ") << processor.keyText();
        cover ({ 842, 428, 330, 30 }, juce::Colour (0xd9050505));
        text ({ 842, 428, 330, 30 }, t, 20.0f, juce::Colour (0xffffc233),
              juce::Justification::centredRight);
    }
    // Knob numbers under the pictured knobs.
    // Baked number centres measured off his art (not knob centres).
    const float knobCx[6] = { 156.0f, 415.0f, 685.0f, 955.0f, 1225.0f, 1438.0f };
    const double out = processor.outputDb();
    const juce::String vals[6] = {
        processor.rateText(),
        juce::String (processor.repeats()),
        juce::String ((int) std::round (processor.mixPercent())) + "%",
        juce::String ((int) std::round (processor.knobLengthMs())) + "ms",
        juce::String ((int) std::round (processor.decayPercent())) + "%",
        (out >= 0.0 ? "+" : "") + juce::String (out, 1) };
    for (int i = 0; i < 6; ++i)
    {
        cover ({ knobCx[i] - 76.0f, 710, 152, 42 }, dark);
        text ({ knobCx[i] - 76.0f, 710, 152, 42 }, vals[i], 30.0f, red);
    }
    // AUTO / OPEN words follow the real mode.
    cover ({ 1324, 780, 200, 59 }, juce::Colour (0xff14161a), 10.0f);
    text ({ 1324, 780, 200, 59 },
          processor.autoMode() ? "AUTO: ON" : "AUTO: OFF", 26.0f,
          processor.autoMode() ? juce::Colour (0xff20ff60)
                               : juce::Colours::white);
    if (processor.openMode())
    {
        cover ({ 1300, 885, 205, 57 }, juce::Colour (0xff8c0d18), 14.0f);
        text ({ 1300, 885, 205, 57 }, "CLOSE v", 27.0f, juce::Colours::white);
    }
    // Producer in the room: the live teaching line, not the picture's.
    cover ({ 52, 912, 700, 58 }, juce::Colour (0xff111111));
    g.setColour (juce::Colour (0xfff2ead8));
    g.setFont (juce::Font (juce::FontOptions (19.0f * sx)));
    g.drawFittedText (processor.producerLine(),
                      R ({ 60, 910, 684, 58 }).toNearestInt(),
                      juce::Justification::centredLeft, 2, 0.85f);
}
void GuttaSlicerAudioProcessorEditor::paint (juce::Graphics& g)
{
    // No showing gate: paint always (AU editor truth).
    if (scaledFace.isValid()) g.drawImageAt (scaledFace, 0, 0);
    else if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
    paintCaptionLane (g); // ordered overlay: printed live words
    paintLights (g);      // ordered overlay: pictured lights connected
    paintLiveText (g);    // live numbers/words on pictured spots
    if (pressedRegion >= 0) // pressed light under the finger
    {
        auto r = regionRect (pressedRegion);
        const float sx = (float) getWidth() / DW;
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.fillRoundedRectangle (r, 10.0f * sx);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.drawRoundedRectangle (r.expanded (2.0f * sx), 10.0f * sx, 2.5f * sx);
    }
}
