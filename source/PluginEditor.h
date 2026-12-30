// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Connect functions only. Pictured pixels only: no drawing, no overlays.
#pragma once
#include "PluginProcessor.h"
class MasterAIEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
 explicit MasterAIEditor(MasterAIProcessor&);
 ~MasterAIEditor() override { stopTimer(); }
 void paint(juce::Graphics&) override;
 void resized() override;
private:
 MasterAIProcessor& proc; juce::Image plate, plateDim, plateBright;
 struct Ctl{ juce::Slider s; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> at;
   float cx,cy,r,defNorm; bool horizontal=false; };
 std::vector<std::unique_ptr<Ctl>> ctls;
 struct Btn{ juce::TextButton b; std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> at;
   float x,y,w,h; bool picturedOn; };
 std::vector<std::unique_ptr<Btn>> btns;
 juce::TextButton resetBtn; // pictured trash icon: reset to pictured defaults
 void addKnob(const char* id,float cx,float cy,float r);
 void addWidth(const char* id);
 void addBtn(const char* id,float x,float y,float w,float h,bool picturedOn);
 void timerCallback() override { repaint(); }
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterAIEditor)
};
// DO NOT TOUCH
