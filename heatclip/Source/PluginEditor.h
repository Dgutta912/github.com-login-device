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
    juce::String getText() const { return text; }
    void paint (juce::Graphics&) override;

private:
    juce::String text;
};

//==============================================================================
class GuttaHeatClipEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaHeatClipEditor (GuttaHeatClipProcessor&);
    ~GuttaHeatClipEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // NO PRESETS (Gutta, 2026-12-10: "I want the face to do the
    // teaching. I don't need no presets."). The preset row is gone
    // from the face and the printed buttons are erased from the
    // plate; the blank panel is clean radio artwork.

    // The exact text a value tag shows for a dB setting (one decimal,
    // optional leading +, never "-0.0"). Static so the numbers audit
    // tests the same code the face paints.
    static juce::String formatDb (float valueDb, bool showPlus)
    {
        const float v = valueDb == 0.0f ? 0.0f : valueDb; // kill -0.0
        return (showPlus && v >= 0.0f ? "+" : "") + juce::String (v, 1) + " dB";
    }

    // The KNEE % the scope shows for a DRIVE setting.
    static int kneePercent (float driveDb)
    {
        return juce::roundToInt (GuttaHeatClipProcessor::kneeForDrive (driveDb) * 100.0f);
    }

    juce::String getTagText (int idx) const
    {
        return idx == 0 ? driveTag.getText() : (idx == 1 ? ceilingTag.getText() : outputTag.getText());
    }

    // Native face size (the FINAL approved artwork, shell + chrome
    // handle restored on top - 983x720).
    static constexpr int faceW = 983;
    static constexpr int faceH = 720;

private:
    void timerCallback() override;
    void drawScope (juce::Graphics& g);
    void drawMascot (juce::Graphics& g);
    void drawNamePills (juce::Graphics& g);
    float liveIn = 0.0f, liveOut = 0.0f; // live graph dot envelope
    void updateTags();

    GuttaHeatClipProcessor& proc;
    juce::Image face;
    juce::Image sprites;
    HeatKnobLookAndFeel knobLnf;

    juce::Slider driveKnob, ceilingKnob, outputKnob;
    ValueTag driveTag, ceilingTag, outputTag;
    juce::TextButton bypassButton { "BYPASS" };

    using SAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BAttach = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SAttach> driveAtt, ceilingAtt, outputAtt;
    std::unique_ptr<BAttach> bypassAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipEditor)
};
