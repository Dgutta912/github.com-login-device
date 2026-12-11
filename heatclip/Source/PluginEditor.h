#pragma once
#include "PluginProcessor.h"
#include <array>
#include <memory>

//==============================================================================
// Draws the tick ring + cap + pointer for one knob. The ticks are
// DRAWN (not the artwork's print) so the ring can hug the cap at
// every size: Gutta's catch on the last face was "them lines stay
// got space from the circle" - the ticks floated with a gap. Here
// the tick ring's inner radius sits ~4.5 px (native) off the cap
// edge, matching the FINAL artwork's printed rings, which hug.
class HeatKnobLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle, juce::Slider&) override;
};

//==============================================================================
// Small cream pill with dark text - the live value readout, sitting on
// each knob cap's lower arc. (NOT over the artwork's name pills: those
// printed names stay fully visible - see the gauntlet ink check.)
class ValueTag : public juce::Component
{
public:
    void setText (const juce::String& t) { if (text != t) { text = t; repaint(); } }
    void paint (juce::Graphics&) override;

private:
    juce::String text;
};

//==============================================================================
// One of the FINAL face's four preset buttons (TRAP KING / PIMP TALK /
// THE KING IS BACK / I'M STILL HERE), seated exactly on the artwork's
// printed button. The lit state is not stored opinion - the editor
// computes it from the live knob values (see refreshPresetLights), so
// the light tells the truth or goes out.
class PresetButton : public juce::Button
{
public:
    PresetButton (const juce::String& line1, const juce::String& line2);
    void setLit (bool shouldBeLit) { if (lit != shouldBeLit) { lit = shouldBeLit; repaint(); } }
    bool isLit() const { return lit; }
    void paintButton (juce::Graphics&, bool, bool) override;

private:
    juce::String l1, l2;
    bool lit = false;
};

//==============================================================================
class GuttaHeatClipEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaHeatClipEditor (GuttaHeatClipProcessor&);
    ~GuttaHeatClipEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Recall preset idx (1..4): sets DRIVE / CEILING / OUTPUT to the
    // landing through the APVTS (the host sees the moves) and records
    // the preset. The knobs stay live afterwards.
    void recallPreset (int idx);

    // Recompute which preset (if any) the live knob values match and
    // light that button; also keeps the stored preset parameter in
    // step with the truth, so a saved session restores the same light.
    void refreshPresetLights();

    PresetButton& getPresetButton (int idx) { return *presetButtons[(size_t) (idx - 1)]; }

    // Native face size (the FINAL approved artwork, cropped to the shell).
    static constexpr int faceW = 983;
    static constexpr int faceH = 686;

private:
    void timerCallback() override;
    void drawScope (juce::Graphics& g);
    void drawMascot (juce::Graphics& g);
    void updateTags();

    GuttaHeatClipProcessor& proc;
    juce::Image face;
    juce::Image sprites;
    HeatKnobLookAndFeel knobLnf;

    juce::Slider driveKnob, ceilingKnob, outputKnob;
    ValueTag driveTag, ceilingTag, outputTag;
    juce::TextButton bypassButton { "BYPASS" };
    std::array<std::unique_ptr<PresetButton>, 4> presetButtons;

    using SAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BAttach = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SAttach> driveAtt, ceilingAtt, outputAtt;
    std::unique_ptr<BAttach> bypassAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipEditor)
};
