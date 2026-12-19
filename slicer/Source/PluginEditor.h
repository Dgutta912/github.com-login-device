#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

//==============================================================================
// GUTTA SLICER v1.0.6 — simple editor.
// No knobs. Two steps: 1 MARK WORD, 2 PUSH PRESET.
// Kitchen set paint: gray-black body, #14161A panels, red / gold.
// CPU law v1.0.5: panels poll for change and repaint only what moved
// (playhead strip / meter / changed state). Idle = zero repaints.
struct SlicerPollable
{
    virtual ~SlicerPollable() = default;
    virtual void pollRepaint() = 0;
};

class GuttaSlicerAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                               private juce::Timer
{
public:
    explicit GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor&);
    ~GuttaSlicerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    // v1.0.6 window law: hidden editor = no timer, no repaint.
    void visibilityChanged() override;
    void parentHierarchyChanged() override;

private:
    void timerCallback() override;
    void updateVisibility(); // stop timer + close drawer when not showing
    void refreshState();
    void setAB (bool useB);
    void showPresetDrawer (bool shouldShow);

    GuttaSlicerAudioProcessor& processor;

    // Header
    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label learnStatusLabel;
    juce::TextButton learnButton  { "LEARN" };
    juce::TextButton zeroButton   { "ZERO" };
    juce::TextButton aButton      { "A" };
    juce::TextButton bButton      { "B" };
    juce::TextButton undoButton   { "UNDO" };

    // Steps strip
    juce::Label stepsLabel;

    // Whole-song waveform + remembered word boxes (defined in the .cpp)
    std::unique_ptr<juce::Component> waveformStrip;
    std::unique_ptr<juce::Component> wordGrid;
    std::unique_ptr<juce::Component> outMeter;
    std::unique_ptr<juce::Component> presetOverlay;

    // Producer suggestion box
    juce::Label producerTitleLabel;
    juce::Label producerLineLabel;
    juce::Label suggestionLabel;
    juce::Label suggestionWhyLabel;
    juce::TextButton useItButton { "USE IT" };

    // Five big moves. Momentary only: they highlight while pressed and
    // never lock or toggle. Order: REVERSE RISER first.
    juce::TextButton moveButtons[5] = {
        juce::TextButton { "REVERSE\nRISER" },
        juce::TextButton { "CHOP" },
        juce::TextButton { "DOUBLE" },
        juce::TextButton { "REVERSE" },
        juce::TextButton { "WATERY" }
    };
    juce::TextButton presetsButton { "PRESETS  >" };

    // Footer read-outs
    juce::Label selectedLabel;
    juce::Label modeLabel;

    juce::Rectangle<int> producerBoxBounds;
    juce::String lastProducerLine, lastSuggestion, lastWhy, lastSelected, lastMode, lastLearnStatus;
    int lastLearnState = -1;
    bool lastUseB = false;
    bool abKnown = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerAudioProcessorEditor)
};
