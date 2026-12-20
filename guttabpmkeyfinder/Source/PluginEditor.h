#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

// Canonical face = Gutta's own supplied artwork (GUTTA PRO ANALYZER
// BPM & Key Finder, black/gold), embedded byte-for-byte as BinaryData
// and drawn untouched: no redraw, repaint, added controls or overlays.
// Invisible hit areas sit exactly over the artwork's LISTEN /
// TAP TEMPO / LOCK so the pictured controls are the working controls.
// NOTE: 128.0 / F# MIN / 8B Camelot / meters / waveform are baked
// into the artwork; live readouts would need overlays painted on top,
// which would break exact-artwork. Gutta decides that trade.
class BpmKeyEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BpmKeyEditor(BpmKeyProcessor&);
    ~BpmKeyEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    void finishLearn();
    void tapTempo();
    BpmKeyProcessor& proc;
    juce::Image face;
    juce::TextButton listenBtn, tapBtn, lockBtn;
    // Internal read state only (not painted over the artwork).
    juce::String bpmText { "--" }, keyText { "--" },
                 status { "Press LISTEN, play the song" };
    bool locked = false;
    double tapBpm = 0.0;
    juce::Array<double> tapTimesMs;
    std::thread worker;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BpmKeyEditor)
};
