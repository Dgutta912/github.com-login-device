#include "PluginEditor.h"
#include "BinaryData.h"
static void setP (GuttaKitchenTimerProcessor& p, const char* id, float v)
{ if (auto* par = p.apvts.getParameter (id)) par->setValueNotifyingHost (par->convertTo0to1 (v)); }
static const juce::Rectangle<float> sliderR[5] = {
    {20,600,225,60},{270,600,225,60},{520,600,225,60},{760,600,225,60},{1020,600,240,60}};
// Pictured panels drag their slider: REVERB panel -> SPACE (0),
// stopwatch -> TIME (1), DELAY panel -> ECHO (2). Vertical, up = more.
static const juce::Rectangle<float> panelR[3] = {
    {24,156,358,342},{410,156,288,342},{759,156,202,342}};
GuttaKitchenTimerEditor::GuttaKitchenTimerEditor (GuttaKitchenTimerProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    face = juce::ImageCache::getFromMemory (BinaryData::FaceArt_jpg, BinaryData::FaceArt_jpgSize);
    setOpaque (true); setSize (1024, 640); setResizable (true, true);
    setResizeLimits (768, 480, 1280, 800);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (1280.0 / 800.0);
}
void GuttaKitchenTimerEditor::paint (juce::Graphics& g)
{ g.drawImage (face, getLocalBounds().toFloat()); }
void GuttaKitchenTimerEditor::mouseDown (const juce::MouseEvent& e)
{
    auto p = design (e.position);
    dragKnob = -1;
    if (juce::Rectangle<float> (990,85,265,55).contains (p)) { proc.startLearn(); return; }
    if (juce::Rectangle<float> (470,90,48,48).contains (p)) { setP (proc, "ab", 0); return; }
    if (juce::Rectangle<float> (525,90,48,48).contains (p)) { setP (proc, "ab", 1); return; }
    if (juce::Rectangle<float> (28,90,415,52).contains (p))
    { int cur = (int) proc.apvts.getRawParameterValue ("preset")->load();
      proc.applyPreset ((cur + 1) % GuttaKitchenTimerProcessor::numPresets); return; }
    // Second click of a double-tap starts no drag and moves nothing:
    // pictured "double-tap slider = take control", the spot holds.
    if (e.getNumberOfClicks() > 1) return;
    auto beginDrag = [&] (int i, bool vertical)
    { dragKnob = i; dragVertical = vertical;
      dragStartX = p.x; dragStartY = p.y;
      dragStartNorm = proc.apvts.getParameter (
          GuttaKitchenTimerProcessor::knobId (i))->getValue(); };
    for (int i = 0; i < 3; ++i)
        if (panelR[i].contains (p)) { beginDrag (i, true); return; }
    for (int i = 0; i < 5; ++i)
        if (juce::Rectangle<float> (sliderR[i].getX(), 530, sliderR[i].getWidth(), 45).contains (p))
        { int cur = proc.soloMode(); proc.setSolo (cur == i + 1 ? 0 : i + 1); return; }
    // Relative grab: clicking a slider never jumps it to the click
    // point; it moves only as far as the hand drags from the grab.
    for (int i = 0; i < 5; ++i)
        if (sliderR[i].contains (p)) { beginDrag (i, false); return; }
    // OPEN / Class Is In Session pictured: producer lesson would need
    // an overlay over his artwork, so no hit is wired here.
}
void GuttaKitchenTimerEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragKnob < 0) return;
    auto p = design (e.position);
    float n = dragVertical ? dragStartNorm + (dragStartY - p.y) / 180.0f
                           : dragStartNorm + (p.x - dragStartX) / 170.0f;
    if (auto* par = proc.apvts.getParameter (GuttaKitchenTimerProcessor::knobId (dragKnob)))
        par->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, n));
}
void GuttaKitchenTimerEditor::mouseDoubleClick (const juce::MouseEvent&)
{
    // Take control: cancel any drag, value stays exactly where it was.
    dragKnob = -1;
}
