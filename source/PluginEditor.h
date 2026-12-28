// Connect functions only.
#pragma once
#include "PluginProcessor.h"
// Transparent drag surface over the pictured word strip: drag across words,
// every grid word crossed gets the selected move remembered on it.
struct DragStrip:public juce::Component{
 std::function<void(float,float)> onDrag; // fromX fraction, toX fraction
 std::function<void(float)> onErase; // right-click: paint off that word
 std::function<void()> onLyrics; // tap bottom line: type/paste the words
 std::function<void()> onBrush; // tap BRUSH: next effect
 float lastX=-1.f;
 void mouseDown(const juce::MouseEvent&e) override{
  if(e.mods.isRightButtonDown()){ if(onErase)onErase(frac(e)); return; }
  if(getHeight()>0&&float(e.y)/float(getHeight())>0.88f){
   if(frac(e)<0.45f){ if(onBrush)onBrush(); } else if(onLyrics)onLyrics(); return; }
  lastX=frac(e); if(onDrag)onDrag(lastX,lastX);}
 void mouseDrag(const juce::MouseEvent&e) override{
  if(e.mods.isRightButtonDown())return;
  float x=frac(e); if(onDrag&&lastX>=0.f)onDrag(lastX,x); lastX=x;}
 void mouseUp(const juce::MouseEvent&) override{lastX=-1.f;}
 float frac(const juce::MouseEvent&e) const{
  return getWidth()>0?juce::jlimit(0.f,1.f,float(e.x)/float(getWidth())):0.f;}};
// Transparent pictured box. Click runs onClick, double/right click runs
// onDouble. delaySingle holds the single click briefly so a double click
// does not fire the single action first.
struct ClickBox:public juce::Component,public juce::Timer{
 std::function<void()> onClick,onDouble;
 bool delaySingle=false;
 ~ClickBox() override{stopTimer();}
 void mouseDown(const juce::MouseEvent&e) override{
  if(e.mods.isRightButtonDown()||e.getNumberOfClicks()>=2){
   stopTimer(); if(onDouble)onDouble();}
  else if(delaySingle)startTimer(300);
  else if(onClick)onClick();}
 void timerCallback() override{stopTimer(); if(onClick)onClick();}};
class SlicerEditor:public juce::AudioProcessorEditor,public juce::Timer{
public: explicit SlicerEditor(SlicerProcessor&); ~SlicerEditor() override;
 void paint(juce::Graphics&) override; void resized() override; void timerCallback() override;
 bool keyPressed(const juce::KeyPress&) override; void visibilityChanged() override;
private: SlicerProcessor&proc; juce::Image face;
 // Pictured knob discs/rims lifted from his exact face: the disc (spokes +
 // one red tip) rotates inside the static pictured rim. liveFace is his
 // face with only the printed knob numbers cleaned out of their spots so
 // the live number can sit in the same spot. Nothing else is redrawn.
 juce::Image liveFace; juce::Image discs[6]; juce::Image rims[6];
 juce::Image rotCache[6]; float rotCacheDelta[6]={999.f,999.f,999.f,999.f,999.f,999.f};
 juce::Image rotatedDisc(int,float);
 float lastNorm[6]={-1.f,-1.f,-1.f,-1.f,-1.f,-1.f};
 std::vector<std::unique_ptr<juce::Slider>> knobs;
 std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> atts;
 std::vector<std::unique_ptr<juce::TextButton>> buttons;
 std::vector<juce::Rectangle<float>> btnRects;
 std::vector<std::unique_ptr<ClickBox>> boxes;
 std::vector<juce::Rectangle<float>> boxRects;
 DragStrip strip;
 juce::TextEditor lyricsBox;
 // Teach question choices: clickable inside the same pictured teach box,
 // no popup. Visible/clickable only while the teach box is open.
 juce::TextButton teachChoice[2];
 int teachAnsweredStep=-1; bool teachAnsweredRight=false;
 void syncTeachChoices(); void chooseTeach(int);
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SlicerEditor)};
