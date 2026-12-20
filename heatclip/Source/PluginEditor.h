#pragma once
#include "PluginProcessor.h"
#include <memory>

//==============================================================================
// GUTTA MIXTAPE - bench face (2026-12-19, Gutta only, not shipped).
//
// The face IS Gutta's exact artwork, embedded byte-for-byte and
// painted full-bounds with nothing drawn over it: no live knobs,
// no numbers, no mascot, no overlays of ours. The three pictured
// knobs (DRIVE / WARMTH / OUT) carry invisible rotary hit areas
// seated exactly on the pictured knobs, attached to the same
// three parameters as before. DSP is untouched.
//
// Tradeoff baked into the artwork itself: the pictured numbers
// (16.0 dB / -4.0 dB / 0.63 / +0.0 dB), knob pointers and flame
// mascot are part of the picture, so they do not move or update
// when a knob is dragged, and the mascot partly covers the
// DRIVE label. That is the price of painting his picture
// untouched; changing any of it means repainting over his art.
class InvisibleKnobLookAndFeel : public juce::LookAndFeel_V4
{
public:
    // Draw nothing: the pictured knob underneath is the knob.
    void drawRotarySlider (juce::Graphics&, int, int, int, int,
                           float, float, float, juce::Slider&) override {}
};

//==============================================================================
class GuttaHeatClipEditor : public juce::AudioProcessorEditor
{
public:
    explicit GuttaHeatClipEditor (GuttaHeatClipProcessor&);
    ~GuttaHeatClipEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Native size of Gutta's artwork (1376x731 = 32:17).
    static constexpr int faceW = 1376;
    static constexpr int faceH = 731;

    // Opens smaller than native so the whole face sits inside
    // the LUNA window on a 1280x800 screen; resize is locked
    // to the artwork's aspect ratio so it never stretches.
    static constexpr int defaultW = 760;
    static constexpr int defaultH = 404;
    static constexpr int minW = 680;
    static constexpr int minH = 361;
    static constexpr int maxW = faceW;
    static constexpr int maxH = faceH;

private:
    GuttaHeatClipProcessor& proc;
    juce::Image face;
    InvisibleKnobLookAndFeel invisibleLnf;

    // Invisible hit areas over the three pictured knobs.
    juce::Slider driveKnob, warmthKnob, outputKnob;

    using SAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SAttach> driveAtt, warmthAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipEditor)
};
