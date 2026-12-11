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
    // bench: every text string currently on the face (words-off audit)
    juce::StringArray faceTexts() const
    {
        juce::StringArray out;
        out.add (command.getTextToShowWhenEmpty());
        out.add (readback.getText());
        out.add (pageOnBtn.getButtonText());
        if (keyBtn.isVisible()) out.add (keyBtn.getButtonText());
        if (scaleBtn.isVisible()) out.add (scaleBtn.getButtonText());
        for (auto& k : knobs) if (k->slider.isVisible())
        { out.add (k->tag.getText()); if (k->name.isVisible()) out.add (k->name.getText()); }
        return out;
    }
private:
    VCrownProcessor& proc;
    juce::Image plate;
    struct Knob {
        juce::Slider slider; juce::Label tag, name;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
        juce::String paramId; int page = 0;
    };
    std::vector<std::unique_ptr<Knob>> knobs;
    std::array<juce::TextButton, 5> tabs;
    juce::TextButton backBtn, fwdBtn, manualBtn, compareBtn, undoBtn, redoBtn, crownBtn, pageOnBtn, keyBtn, scaleBtn;
    juce::TextEditor command;
    juce::Label readback;
    std::vector<int> tabHistory; int tabHistPos = -1;
    int flash = 0;
    void timerCallback() override;
    void setTab (int t, bool record = true);
    void layoutKnobs();
    juce::Rectangle<float> frac (float x, float y, float w, float h) const;
    void drawLadder (juce::Graphics&, juce::Rectangle<float>, float db) const;
    void drawScreen (juce::Graphics&);
    void drawEqCurve (juce::Graphics&, juce::Rectangle<float>);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VCrownEditor)
};
