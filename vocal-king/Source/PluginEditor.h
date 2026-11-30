#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

//==============================================================================
// Live display of the TONE EQ magnitude response - the exact three filters
// the processor runs (low shelf 220 Hz, presence peak 4.2 kHz, air shelf
// 11 kHz), drawn on a log-frequency grid (20 Hz - 20 kHz) with a dB scale.
// Red on black: the DGUTTA912 colours.
class ToneEqDisplay : public juce::Component
{
public:
    void setTone (float newTone01, double sampleRate, bool autoActive, float autoOffsetPoints);
    // Run #42: live spectrum levels (dBFS, -70..0) from the processor's
    // real FFT of the input. The timer pushes fresh levels every tick.
    void setSpectrum (const float* db, int count);
    // Run #48 (BLUEPRINT §5): the spectrum bars and EQ curve follow
    // the current preset's accent colour - accent on top, gold at the
    // bottom - so the EQ always matches the preset. Gold frame stays gold.
    void setPresetScheme (int presetIndex);
    void paint (juce::Graphics& g) override;

private:
    // Preset accent for the spectrum / curve (default = Sweet Spot gold).
    juce::Colour presetAccent { 0xfff2c14e };
    float tone01 = 0.5f;
    double sr = 48000.0;
    bool autoOn = false;
    float autoPoints = 0.0f;
    // Live spectrum display state: smoothed bar heights + peak caps.
    float spectrumDb[8] {};
    float spectrumDisplay[8] {};
    float spectrumPeak[8] {};
};

//==============================================================================
// Peak meter for the processed output, with the target zone marked:
// aim for -3..-1 dB - the plugin's soft ceiling sits at about -1 dBFS.
class PeakMeter : public juce::Component
{
public:
    void update (float peakDb);
    void paint (juce::Graphics& g) override;

private:
    float displayDb = -60.0f;
    float holdDb = -60.0f;
    int holdTicks = 0;
};

// Run #45: forward declaration - the class itself lives in
// PluginEditor.cpp, but each VocalKingContent now owns its own
// instance (see the lookAndFeel member below) instead of sharing one
// file-scope LookAndFeel whose learnFinished flag two open Vocal King
// windows fought over.
class KingLookAndFeel;

//==============================================================================
// The plugin face at its approved design size (800 x 1000; Run #48:
// a third knob row - TRIM / RIDE / CHARACTER + AUTO MIX (A-B moved to
// the control panel, BLUEPRINT §10 item 3) - was added below
// the Run #47 face, which is unchanged above it).
// All painting and
// layout happen in this fixed design space; the editor below scales this
// component with an AffineTransform so the window can resize without the
// design changing at design size.
class VocalKingContent : public juce::Component,
                         private juce::Timer
{
public:
    static constexpr int designWidth = 800;
    static constexpr int designHeight = 1000;

    explicit VocalKingContent (VocalReadyProcessor& processor);
    ~VocalKingContent() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    static juce::String midiToName (float midi);

    VocalReadyProcessor& proc;

    // Run #45: per-instance LookAndFeel. The old code shared one
    // file-scope KingLookAndFeel across every Vocal King editor, and
    // its learnFinished flag (gold crown vs red/black crown) was
    // written by whichever window's timer ran last. Each window now
    // owns its own.
    std::unique_ptr<KingLookAndFeel> lookAndFeel;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        // Run #48 (BLUEPRINT §2): small gold two-word down/up label
        // under the knob ("down dirty / up clean" etc.) - set in
        // setupKnob, laid out at the bottom of the knob cell.
        juce::Label subLabel;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    Knob cleanupKnob, tuneKnob, retuneKnob, toneKnob, dynKnob, spaceKnob, outputKnob;
    Knob trimKnob, rideKnob, characterKnob;

    juce::ComboBox keyBox, scaleBox;
    juce::Label keyLabel, scaleLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyAttachment, scaleAttachment;

    // Run #47: GUTTA preset picker (BOTTOM of the window, in the
    // control panel's first row between SCALE and AUTO MIX - Run #48
    // moved it out of the old top-left strip, BLUEPRINT §2/§10 item 3:
    // no preset bar at the top). Gold-on-black, popping gold halo.
    // lastAppliedPreset guards the onChange handler: the attachment
    // restoring the saved preset when the window reopens must NOT
    // re-apply the preset over knobs the user has tweaked since -
    // only a genuine new pick calls applyPreset. The timer also
    // syncs host-driven preset changes the same way.
    juce::ComboBox presetBox;
    juce::Label presetLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> presetAttachment;
    int lastAppliedPreset = 0;

    juce::ToggleButton autoButton { "AUTO MIX" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoAttachment;

    // Learn (crown standard): crown toggle in the control panel's
    // bottom-right corner + status line beside it on the left.
    juce::ToggleButton learnButton { "LEARN" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> learnAttachment;

    // Run #48: A-B compare - two buttons (no attachment: the processor
    // owns the snapshot, the editor only calls proc.setAB and mirrors
    // the `ab` parameter's state in timerCallback).
    juce::TextButton abButtonA { "A" };
    juce::TextButton abButtonB { "B" };
    juce::Label abLabel;
    int lastAB = -1;
    juce::Label learnLabel;
    juce::String lastLearnText;

    // Run #33: LEARN progress pop. lastLearnStatus tracks the flip
    // 1 -> 2; learnFinishedPopUntilMs is when the "LEARNED! FINISHED"
    // banner stops showing (3 s after the pass lands).
    int lastLearnStatus = 0;
    double learnFinishedPopUntilMs = 0.0;
    bool learnPopActive = false;

    juce::Label readout;

    ToneEqDisplay eqDisplay;
    PeakMeter peakMeter;

    float lastEqTone = -1.0f;
    bool lastEqAuto = false;

    void setupKnob (Knob& knob, const juce::String& paramId, const juce::String& text,
                    const juce::String& subText);
    // Run #48 (BLUEPRINT §5): apply a preset's visual scheme - the
    // EQ spectrum/curve accent and the LEARN crown's centre jewel -
    // without touching any parameter. Called from presetBox.onChange,
    // from the timer's host-driven preset sync, and once in the
    // constructor so a reopened window shows the saved preset's colours.
    void applyPresetVisuals (int presetIndex);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalKingContent)
};

//==============================================================================
// Resizable editor: hosts the design-size content and scales it (uniformly,
// centred) to whatever size the host/user gives the window. Limits are
// 50%-100% of the design size (aspect locked, like Gutta Element); the
// default 624 x 780 (~0.78 scale) fits a 1280 x 800 13-inch MacBook Air
// screen. Mouse handling works through the transform.
class VocalReadyEditor : public juce::AudioProcessorEditor
{
public:
    explicit VocalReadyEditor (VocalReadyProcessor& processor);
    ~VocalReadyEditor() override = default;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    VocalKingContent content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalReadyEditor)
};
