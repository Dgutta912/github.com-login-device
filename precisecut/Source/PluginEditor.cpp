#include "PluginEditor.h"
#include <FaceArtData.h>
// One drawImage of Gutta's art. Invisible hits only.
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
    wasShowing = isShowing();
}
void GuttaPreciseCutEditor::handleShowingChanged (bool s)
{ wasShowing = s; if (s) { ++repaintReqCount; repaint(); } }
void GuttaPreciseCutEditor::visibilityChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaPreciseCutEditor::parentHierarchyChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaPreciseCutEditor::setEditorShowingForTest (bool s)
{ showingForTest = s; handleShowingChanged (s); }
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
}
void GuttaPreciseCutEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int r = regionAt (e.getPosition());
    if (r >= 10 && r < 17) setParam (bandIdFor (r - 10), 0.0f);
    else if (r == 31) setParam ("breathe", 0.0f);
    else if (r == 32) setParam ("output", 0.0f);
}
void GuttaPreciseCutEditor::paint (juce::Graphics& g)
{
    if (! wasShowing) return;
    ++paintCount;
    paintClipArea += (long long) getWidth() * getHeight();
    if (face.isValid())
        g.drawImage (face, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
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
}
