#pragma once
#include "PluginProcessor.h"
// GUTTA SLICER v7 kitchen-set face: gray panel, black deck,
// gray/black outline, gray knob rings, blender-blade knobs
// (4 curved silver blades, gold hub, red tip), kitchen lettering,
// red waveform / white word in dark-red block, CHOP + REVERSE
// inside the waveform control, preset box, Producer In The Room
// with Class Is In Session OPEN drawer. Centered, slide-resize
// 672x420..1050x656 (blueprint max), default 840x525, text-size
// control scales the words on top of resize scaling.
class GuttaSlicerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaSlicerEditor (GuttaSlicerProcessor&);
    ~GuttaSlicerEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    float textScaleForTest() const;              // resize x text-size
    void setProducerOpen (bool open);
    bool producerOpen() const { return open; }
private:
    void timerCallback() override;
    void refreshButtons();
    juce::Rectangle<int> waveArea() const { return waveRect; }
    float xToFrac (int x) const;
    GuttaSlicerProcessor& proc;
    struct BlenderLookAndFeel;
    std::unique_ptr<BlenderLookAndFeel> lnf;
    struct KnobSlider : public juce::Slider
    {
        std::function<void()> onDoubleTap;
        void mouseDoubleClick (const juce::MouseEvent& e) override
        { if (onDoubleTap) onDoubleTap(); juce::Slider::mouseDoubleClick (e); }
    };
    KnobSlider knobs[GuttaSlicerProcessor::NumKnobs];
    juce::Label knobLabels[GuttaSlicerProcessor::NumKnobs],
                knobSubs[GuttaSlicerProcessor::NumKnobs],
                knobValues[GuttaSlicerProcessor::NumKnobs],
                knobRanges[GuttaSlicerProcessor::NumKnobs];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> atts[GuttaSlicerProcessor::NumKnobs];
    juce::ComboBox presetBox, modeBox;
    juce::TextButton aBtn {"A"}, bBtn {"B"}, zeroBtn {"ZERO"}, learnBtn {"LEARN"},
                     freezeBtn {"FREEZE"}, doubleBtn {"DOUBLE CHOP"},
                     chopBtn {"CHOP"}, reverseBtn {"REVERSE OFF"},
                     soloBtn {"SOLO CHOP"}, autoBtn {"AUTO: OFF"},
                     openBtn {"OPEN ^"}, addBtn {"ADD"},
                     reverbBtn {"REVERB"}, wateryBtn {"WATERY"},
                     textMinusBtn {"TEXT-"}, textPlusBtn {"TEXT+"},
                     undoBtn {"UNDO"}, snapBtn {"SNAP ON"},
                     quizA, quizB;
    juce::TextButton addBtns[3] { juce::TextButton{"ADD 1"}, juce::TextButton{"ADD 2"}, juce::TextButton{"ADD 3"} };
    juce::Label teacher, classLabel;
    juce::Rectangle<int> waveRect, levelsRect, producerRect;
    float dragStartFrac = 0.5f; bool dragging = false;
    bool open = false;
    int quizState = 0; // 0 none 1 asking (answer hidden) 2 revealed
    juce::String lastAddText;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerEditor)
};
