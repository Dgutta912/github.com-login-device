#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

class VCrownEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit VCrownEditor (VCrownProcessor&);
    ~VCrownEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void setTabForRender (int t) { setTab (t); } // bench renders
    // bench geometry (LUNA fix round checks)
    juce::Rectangle<float> crownRect() const { return frac (.840f,.022f,.086f,.098f); }
    juce::Rectangle<float> trackRect() const { return frac (.560f,.076f,.120f,.044f); } // TRACK/MIX, free panel right of REDO
    juce::Rectangle<float> laneRect()  const { return frac (.215f,.205f,.570f,.320f); }
    juce::Rectangle<float> panelRect() const { return frac (.066f,.764f,.863f,.210f); }
    juce::Rectangle<float> tabRect (int i) const
    { const float x[5]={.184f,.318f,.449f,.576f,.710f}; const float w[5]={.122f,.119f,.114f,.121f,.106f};
      return frac (x[i],.706f,w[i],.052f); }
    juce::String stateReadback() const;
    // command bar keyboard focus (his "talk into it and I can't"):
    // click in/around the bar grabs focus; typed orders are the real route
    bool focusCommand();
    juce::TextEditor& commandRef() { return command; }
    void mouseDown (const juce::MouseEvent&) override; // MANUAL / B / MANUAL | B / empty - reads true
    // bench: every text string currently on the face (words-off audit)
    juce::StringArray faceTexts() const
    {
        juce::StringArray out;
        out.add (command.getTextToShowWhenEmpty());
        out.add (readback.getText());
        out.add (pageOnBtn.getButtonText());
        out.add (trackBtn.getButtonText());
        if (keyBtn.isVisible()) out.add (keyBtn.getButtonText());
        if (scaleBtn.isVisible()) out.add (scaleBtn.getButtonText());
        for (auto& k : knobs) if (k->slider.isVisible())
        { out.add (k->tag.getText()); if (k->name.isVisible()) out.add (k->name.getText()); }
        return out;
    }
private:
    VCrownProcessor& proc;
    juce::Image plate;
    // crown artwork itself, keyed off the plate (no box, ever):
    // gold flash while learning, red/black when learned; idle = plate
    juce::Image crownGold, crownRedBlack;
    void buildCrownSprites();
    struct Knob {
        juce::Slider slider; juce::Label tag, name;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
        juce::String paramId; int page = 0;
    };
    std::vector<std::unique_ptr<Knob>> knobs;
    std::array<juce::TextButton, 5> tabs;
    juce::TextButton backBtn, fwdBtn, manualBtn, compareBtn, undoBtn, redoBtn, crownBtn, pageOnBtn, keyBtn, scaleBtn, trackBtn;
    bool trackShown = false;
    juce::TextEditor command;
    juce::Label readback;
    std::vector<int> tabHistory; int tabHistPos = -1;
    int flash = 0;
    vcrown::Snapshot snapCache; bool snapValid = false; // one snapshot per timer tick, not per knob
    void timerCallback() override;
    void setTab (int t, bool record = true);
    void layoutKnobs();
    juce::Rectangle<float> frac (float x, float y, float w, float h) const;
    void drawLadder (juce::Graphics&, juce::Rectangle<float>, float db) const;
    void drawScreen (juce::Graphics&);
    void drawEqCurve (juce::Graphics&, juce::Rectangle<float>);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VCrownEditor)
};
