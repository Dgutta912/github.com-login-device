#pragma once
#include "PluginProcessor.h"
// Native JUCE face matching Gutta's MASTER AI layout/colors.
// Every knob/button/slider/combo is a real juce widget bound via APVTS
// attachments. Panels/graphs/meters are vector-drawn live from audio data.
// NO embedded or drawn plate image anywhere.
class MasterLNF : public juce::LookAndFeel_V4
{
public:
    MasterLNF();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};
class MasterAIEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MasterAIEditor (MasterAIProcessor&);
    ~MasterAIEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    void updateLearnText();
    MasterAIProcessor& proc;
    MasterLNF lnf;
    struct Ctl {
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
        juce::Rectangle<int> bounds;
    };
    std::map<juce::String, std::unique_ptr<Ctl>> ctls;
    juce::ToggleButton bypassBtn { "BYPASS" }, tubeBtn { "TUBE / TAPE" }, learnBtn { "LEARN" };
    juce::TextButton defaultBtn { "DEFAULT" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttach, tubeAttach, learnAttach;
    juce::ComboBox profileBox, presetBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> profileAttach, presetAttach;
    juce::Label dummyLabel;
    void addKnob (const char* id, juce::Rectangle<int> b, bool big);
    void addHSlider (const char* key, const char* id, juce::Rectangle<int> b);
    float param (const char* id) const;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterAIEditor)
};
