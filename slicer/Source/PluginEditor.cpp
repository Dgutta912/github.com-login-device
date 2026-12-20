#include "PluginEditor.h"
#include <GuttaSlicerFaceData.h>
// One drawImage of Gutta's silver art. Invisible hits only.
// Regions: 2 A, 3 B, 4 LEARN, 5 waveform, 6 DOUBLE CHOP,
// 7 CHOP, 8 REVERSE. Moves: Double=2, Chop=1, Reverse=3.
namespace
{
    constexpr float DW = 1279.0f, DH = 800.0f;
    juce::Rectangle<float> designRect (int r)
    {
        switch (r)
        {
            case 2: return { 468, 92, 55, 48 };
            case 3: return { 530, 92, 55, 48 };
            case 4: return { 945, 90, 305, 52 };
            case 5: return { 30, 155, 930, 215 };
            case 6: return { 240, 635, 215, 52 };
            case 7: return { 470, 635, 195, 52 };
            case 8: return { 680, 635, 195, 52 };
            default: return {};
        }
    }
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
    for (int r : { 2, 3, 4, 6, 7, 8, 5 })
        if (regionRect (r).contains (pos.toFloat())) return r;
    return -1;
}
void GuttaSlicerAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{ setMouseCursor (regionAt (e.getPosition()) >= 0 ? juce::MouseCursor::PointingHandCursor
                                                  : juce::MouseCursor::NormalCursor); }
void GuttaSlicerAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    pressedRegion = regionAt (e.getPosition());
    if (pressedRegion == 5)
    {
        const double dur = processor.timelineDurationSeconds();
        if (dur > 0.0)
        {
            auto rect = regionRect (5);
            const float t = juce::jlimit (0.0f, 1.0f, ((float) e.getPosition().x - rect.getX()) / rect.getWidth());
            marking = true;
            markStartSec = processor.timelineStartSeconds() + dur * t;
            processor.selectWordAtSongTime (markStartSec, 250.0, false);
        }
    }
}
void GuttaSlicerAudioProcessorEditor::mouseDrag (const juce::MouseEvent& e)
{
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
    if (marking)
    {
        processor.commitWordSelection();
        marking = false;
    }
    else if (regionAt (e.getPosition()) == pressedRegion)
    {
        switch (pressedRegion)
        {
            case 2: processor.setListenB (false); break;
            case 3: processor.setListenB (true); break;
            case 4: processor.startLearn(); break;
            case 6: processor.applyMoveToMarkedWord ((int) SlicerMove::Double); break;
            case 7: processor.applyMoveToMarkedWord ((int) SlicerMove::Chop); break;
            case 8: processor.applyMoveToMarkedWord ((int) SlicerMove::Reverse); break;
            default: break;
        }
    }
    pressedRegion = -1;
}
void GuttaSlicerAudioProcessorEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (regionAt (e.getPosition()) == 5) processor.unlockMarkedWord();
}
void GuttaSlicerAudioProcessorEditor::paint (juce::Graphics& g)
{
    if (! wasShowing) return;
    if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
}
