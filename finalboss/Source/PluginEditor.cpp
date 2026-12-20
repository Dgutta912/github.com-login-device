#include "PluginEditor.h"
#include "BinaryData.h"
static const float knobX[6] = {181,377,574,770,967,1150};
static const char* knobId[6] = {"tone","punch","width","clip","push","taste"};
static const char* muteId[6] = {"muteTone","mutePunch","muteWidth","muteClip","mutePush","muteTaste"};
static void setP (FinalBossProcessor& p, const char* id, float v)
{ if (auto* par = p.apvts.getParameter (id)) par->setValueNotifyingHost (par->convertTo0to1 (v)); }
static float knobNorm (FinalBossProcessor& p, int i)
{ float v = p.apvts.getRawParameterValue (knobId[i])->load();
  if (i==0||i==5) return (v+5)/10.0f; if (i==2) return v/200.0f; if (i==3) return v/12.0f; return v/10.0f; }
static void setKnobNorm (FinalBossProcessor& p, int i, float n)
{ n = juce::jlimit (0.0f,1.0f,n);
  float v = (i==0||i==5)? n*10-5 : i==2? n*200 : i==3? n*12 : n*10; setP (p, knobId[i], v); }
FinalBossEditor::FinalBossEditor (FinalBossProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    face = juce::ImageCache::getFromMemory (BinaryData::FaceArt_jpg, BinaryData::FaceArt_jpgSize);
    setOpaque (true); setSize (1000, 562); setResizable (true, true);
    setResizeLimits (672, 378, 1152, 648);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (1344.0 / 756.0);
}
void FinalBossEditor::paint (juce::Graphics& g)
{ g.drawImage (face, getLocalBounds().toFloat()); }
void FinalBossEditor::mouseDown (const juce::MouseEvent& e)
{
    auto p = design (e.position);
    auto hit = [&] (float x,float y,float w,float h){ return juce::Rectangle<float>(x,y,w,h).contains(p); };
    for (int i=0;i<6;i++) if (hit (knobX[i]+54,619,44,44))
        { bool on = proc.apvts.getRawParameterValue (muteId[i])->load() > 0.5f;
          setP (proc, muteId[i], on?0:1); return; }
    for (int i=0;i<6;i++) if (hit (knobX[i]-62,585,124,140))
        { dragKnob=i; proc.dragFaceKnob.store (i<5?i:-1);
          dragStartY=p.y; dragStartNorm=knobNorm(proc,i); return; }
    if (hit (540,64,250,44))
    { int cur=(int)proc.apvts.getRawParameterValue("profile")->load();
      setP (proc,"profile",(float)((cur+1)%3)); return; }
    if (hit (908,60,140,52)) { proc.zeroAll(); return; }
    if (hit (796,60,104,52)) { proc.startLearn(); return; }
    // A/B split-hit: pictured A (left) sets A/original, pictured B
    // (right) sets B/learned. Idempotent - tapping A never flips to B.
    if (hit (1064,62,46,48)) { setP (proc,"ab",0); return; }
    if (hit (1110,62,46,48)) { setP (proc,"ab",1); return; }
    if (hit (182,484,72,38)) { int m=((int)proc.apvts.getRawParameterValue("monitor")->load()+1)%5;
        setP (proc,"monitor",(float)m); return; }
    if (hit (1095,484,155,38)) { int d=(int)proc.apvts.getRawParameterValue("delivery")->load();
        setP (proc,"delivery",d?0:1); return; }
    // FINISH pictured: producer/PRO box not in his artwork, no overlay painted.
}
void FinalBossEditor::mouseDrag (const juce::MouseEvent& e)
{ if (dragKnob>=0) setKnobNorm (proc, dragKnob, dragStartNorm + (dragStartY-design(e.position).y)/180.0f); }
void FinalBossEditor::mouseDoubleClick (const juce::MouseEvent& e)
{ auto p=design(e.position);
  if (juce::Rectangle<float>(182,484,72,38).contains(p)) { setP(proc,"monitor",0); return; }
  for (int i=0;i<5;i++) if (juce::Rectangle<float>(knobX[i]-62,585,124,140).contains(p))
      { proc.takeControlKnob(i); dragKnob=-1; return; } }
