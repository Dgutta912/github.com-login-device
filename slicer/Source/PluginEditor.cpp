#include "PluginEditor.h"
#include <GuttaSlicerFaceData.h>
// One drawImage of Gutta's silver art. Invisible hits only, every
// pictured control real. Regions (1279x800 art px):
//  1 preset box   2 A   3 B   4 LEARN   5 waveform
//  6 DOUBLE CHOP  7 CHOP  8 REVERSE  9 FREEZE  10 SOLO CHOP
// 11 AUTO        12 OPEN
// 20 RATE 21 REPEATS 22 MIX 23 LENGTH 24 DECAY 25 OUTPUT (knobs)
// Moves: Double=2, Chop=1, Reverse=3.
namespace
{
    constexpr float DW = 1279.0f, DH = 800.0f;
    juce::Rectangle<float> designRect (int r)
    {
        switch (r)
        {
            case 1:  return { 28, 78, 397, 47 };     // AUTO - VOCAL box
            case 2:  return { 468, 92, 55, 48 };     // A
            case 3:  return { 530, 92, 55, 48 };     // B
            case 4:  return { 945, 90, 305, 52 };    // LEARN
            case 5:  return { 30, 155, 930, 215 };   // waveform
            case 6:  return { 205, 624, 230, 57 };   // DOUBLE CHOP
            case 7:  return { 450, 624, 185, 57 };   // CHOP
            case 8:  return { 645, 624, 195, 57 };   // REVERSE
            case 9:  return { 26, 624, 165, 57 };    // FREEZE
            case 10: return { 854, 624, 196, 57 };   // SOLO CHOP
            case 11: return { 1063, 624, 171, 57 };  // AUTO: OFF
            case 12: return { 1039, 707, 185, 59 };  // OPEN
            case 20: return { 38, 500, 80, 88 };     // RATE knob
            case 21: return { 258, 500, 80, 88 };    // REPEATS knob
            case 22: return { 518, 500, 84, 88 };    // MIX knob
            case 23: return { 734, 500, 84, 88 };    // LENGTH knob
            case 24: return { 957, 500, 84, 88 };    // DECAY knob
            case 25: return { 1176, 500, 84, 88 };   // OUTPUT knob
            default: return {};
        }
    }
    bool isKnob (int r) { return r >= 20 && r <= 25; }
}
GuttaSlicerAudioProcessorEditor::GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setOpaque (true);
    face = juce::ImageCache::getFromMemory (BinaryData::GuttaSlicerFace_jpg,
                                            BinaryData::GuttaSlicerFace_jpgSize);
    setResizable (true, true);
    setResizeLimits (768, 480, 1279, 800);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (DW / DH);
    setSize (1023, 640);
    wasShowing = isShowing();
}
void GuttaSlicerAudioProcessorEditor::handleShowingChanged (bool s)
{ wasShowing = s; if (s) { ++repaintReqCount; repaint(); } }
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
void GuttaSlicerAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{ setMouseCursor (regionAt (e.getPosition()) >= 0 ? juce::MouseCursor::PointingHandCursor
                                                  : juce::MouseCursor::NormalCursor); }

void GuttaSlicerAudioProcessorEditor::applyKnobDrag (int region, float deltaPx)
{
    // deltaPx: drag up = positive. Values set from the drag-start
    // value, so a knob never jumps or accumulates error.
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
}
void GuttaSlicerAudioProcessorEditor::resetKnob (int region)
{
    // Double-tap a knob = back to the pictured value.
    switch (region)
    {
        case 20: processor.setRateDivision (2); break;      // 1/8
        case 21: processor.setRepeats (4); break;           // 4
        case 22: processor.setMixPercent (65.0); break;     // 65%
        case 23: processor.setKnobLengthMs (250.0); break;  // 250ms
        case 24: processor.setDecayPercent (85.0); break;   // 85%
        case 25: processor.setOutputDb (0.0); break;       // +0.0
        default: break;
    }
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
        const double dur = processor.timelineDurationSeconds();
        if (dur > 0.0)
        {
            auto rect = regionRect (5);
            const float t = juce::jlimit (0.0f, 1.0f, ((float) e.getPosition().x - rect.getX()) / rect.getWidth());
            marking = true;
            markStartSec = processor.timelineStartSeconds() + dur * t;
            // A click marks one LENGTH-sized word; dragging stretches it.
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
        if (e.mods.isShiftDown()) delta *= 0.25f; // fine turn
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
}
void GuttaSlicerAudioProcessorEditor::mouseUp (const juce::MouseEvent& e)
{
    if (dragKnob >= 0)
    {
        dragKnob = -1;
    }
    else if (marking)
    {
        processor.commitWordSelection();
        marking = false;
    }
    else if (regionAt (e.getPosition()) == pressedRegion)
    {
        const bool backwards = e.mods.isShiftDown() || e.mods.isRightButtonDown();
        switch (pressedRegion)
        {
            case 1:  processor.cyclePresetBox (! backwards); break;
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
}
void GuttaSlicerAudioProcessorEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int region = regionAt (e.getPosition());
    if (isKnob (region)) resetKnob (region);          // pictured value back
    else if (region == 5) processor.unlockMarkedWord(); // move 3: unlock
}
void GuttaSlicerAudioProcessorEditor::paint (juce::Graphics& g)
{
    if (! wasShowing) return;
    if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
}
