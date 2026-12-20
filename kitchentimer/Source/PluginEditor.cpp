#include "PluginEditor.h"
#include "BinaryData.h"
static void setP (GuttaKitchenTimerProcessor& p, const char* id, float v)
{ if (auto* par = p.apvts.getParameter (id)) par->setValueNotifyingHost (par->convertTo0to1 (v)); }
static const juce::Rectangle<float> sliderR[5] = {
    {20,600,225,60},{270,600,225,60},{520,600,225,60},{760,600,225,60},{1020,600,240,60}};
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
    if (juce::Rectangle<float> (990,85,265,55).contains (p)) { proc.startLearn(); return; }
    if (juce::Rectangle<float> (470,90,48,48).contains (p)) { setP (proc, "ab", 0); return; }
    if (juce::Rectangle<float> (525,90,48,48).contains (p)) { setP (proc, "ab", 1); return; }
    if (juce::Rectangle<float> (28,90,415,52).contains (p))
    { int cur = (int) proc.apvts.getRawParameterValue ("preset")->load();
      proc.applyPreset ((cur + 1) % GuttaKitchenTimerProcessor::numPresets); return; }
    for (int i = 0; i < 5; ++i)
        if (juce::Rectangle<float> (sliderR[i].getX(), 530, sliderR[i].getWidth(), 45).contains (p))
        { int cur = proc.soloMode(); proc.setSolo (cur == i + 1 ? 0 : i + 1); return; }
    for (int i = 0; i < 5; ++i) if (sliderR[i].contains (p)) { dragKnob = i; mouseDrag (e); return; }
}
void GuttaKitchenTimerEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragKnob < 0) return;
    auto p = design (e.position); auto r = sliderR[dragKnob];
    float n = juce::jlimit (0.0f, 1.0f, (p.x - (r.getX() + 45.0f)) / (r.getWidth() - 55.0f));
    if (auto* par = proc.apvts.getParameter (GuttaKitchenTimerProcessor::knobId (dragKnob)))
        par->setValueNotifyingHost (n);
}
void GuttaKitchenTimerEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto p = design (e.position);
    for (int i = 0; i < 5; ++i) if (sliderR[i].contains (p))
        setP (proc, GuttaKitchenTimerProcessor::knobId (i), 0.0f);
}
