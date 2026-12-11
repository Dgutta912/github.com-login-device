#pragma once
#include "PluginProcessor.h"
#include <array>
#include <memory>

//==============================================================================
// GUTTA HEAT CLIP wearing the MIXTAPE face (Gutta, 2026-12-10:
// "This is how I want it no more excuses" / "Mixtape is the heat
// clip"). Transparent red boombox, handle inside the frame,
// BOUTIQUE AUDIO pill, LED GUTTA MIXTAPE, crowned cassette
// mascot top-left, cassette window centre (live transfer curve
// over the reels, SAT/BIAS readouts), speakers, three knobs
// DRIVE / WARMTH / OUT with screwed name plates. No presets,
// no menus, no extra words. Boxes first, artwork around them:
// live knobs/curve/numbers seated on his exact picture.
class HeatKnobLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle, juce::Slider&) override;
};

//==============================================================================
// Small cream pill with dark text - the live value readout,
// seated between cap and name plate (plate stays untouched).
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

    // The exact text a value tag shows (one decimal dB, optional
    // leading +, never "-0.0"; warmth as whole %). Static so the
    // numbers audit tests the same code the face paints.
    static juce::String formatDb (float valueDb, bool showPlus)
    {
        const float v = valueDb == 0.0f ? 0.0f : valueDb; // kill -0.0
        return (showPlus && v >= 0.0f ? "+" : "") + juce::String (v, 1) + " dB";
    }
    static juce::String formatPct (float pct)
    {
        return juce::String (juce::roundToInt (pct)) + "%";
    }

    // SAT readout in the cassette window: how much of the DRIVE
    // knob is in play (truthful to the knob, 0..100%).
    static int satPercent (float driveDb)
    {
        return juce::roundToInt (juce::jlimit (0.0f, 24.0f, driveDb) / 24.0f * 100.0f);
    }

    juce::String getTagText (int idx) const
    {
        return idx == 0 ? driveTag.getText() : (idx == 1 ? warmthTag.getText() : outputTag.getText());
    }

    // Native face size (approved MIXTAPE artwork plate).
    static constexpr int faceW = 1264;
    static constexpr int faceH = 672;

private:
    void timerCallback() override;
    void drawWindow (juce::Graphics& g);   // live curve in cassette window
    void drawMascotFire (juce::Graphics& g); // truthful glow over baked mascot
    float liveIn = 0.0f, liveOut = 0.0f;  // live graph dot envelope
    float flicker = 0.0f;                  // fire flicker phase
    void updateTags();

    GuttaHeatClipProcessor& proc;
    juce::Image face;
    HeatKnobLookAndFeel knobLnf;

    juce::Slider driveKnob, warmthKnob, outputKnob;
    ValueTag driveTag, warmthTag, outputTag;
    juce::TextButton bypassButton { "BYPASS" };

    using SAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BAttach = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SAttach> driveAtt, warmthAtt, outputAtt;
    std::unique_ptr<BAttach> bypassAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipEditor)
};
