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
    wasShowing = isShowing();
    if (wasShowing) startTimerHz (15); // lights + captions stay live
}
GuttaSlicerAudioProcessorEditor::~GuttaSlicerAudioProcessorEditor() { stopTimer(); }
void GuttaSlicerAudioProcessorEditor::timerCallback()
{ ++timerTicks; if (wasShowing) repaint(); }
void GuttaSlicerAudioProcessorEditor::handleShowingChanged (bool s)
{
    wasShowing = s;
    if (s) { ++repaintReqCount; repaint(); if (! isTimerRunning()) startTimerHz (15); }
    else stopTimer();
}
void GuttaSlicerAudioProcessorEditor::visibilityChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaSlicerAudioProcessorEditor::parentHierarchyChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaSlicerAudioProcessorEditor::setEditorShowingForTest (bool s)
{ showingForTest = s; handleShowingChanged (s); }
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
    repaint();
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
    repaint();
}
void GuttaSlicerAudioProcessorEditor::mouseWheelMove (
    const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int region = regionAt (e.getPosition());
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
    repaint();
}

void GuttaSlicerAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    pressedRegion = regionAt (e.getPosition());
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
        if (cap >= 0) { processor.pickCaptionWord (cap); repaint(); return; }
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
    repaint();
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
    repaint();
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
        repaint();
    }
}
void GuttaSlicerAudioProcessorEditor::paintCaptionLane (juce::Graphics& g)
{
    const int count = processor.captionCount();
    if (count <= 0 && ! processor.captionReading()) return; // baked words stay exact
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
    // A / B lights: the lit side glows how it looks in the picture.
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
        const float top = 238.0f, bot = 462.0f, w = 54.0f;
        juce::Rectangle<float> col { designX * sx, top * sy, w * sx, (bot - top) * sy };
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
    meter (1292.0f, processor.inLevelDb());
    meter (1420.0f, processor.outLevelDb());
}
void GuttaSlicerAudioProcessorEditor::paint (juce::Graphics& g)
{
    if (! wasShowing) return;
    if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
    paintCaptionLane (g); // ordered overlay: printed live words
    paintLights (g);      // ordered overlay: pictured lights connected
}
