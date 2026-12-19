#pragma once
#include "PluginProcessor.h"

class BadTakeRescueEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BadTakeRescueEditor(BadTakeRescueProcessor&);
    ~BadTakeRescueEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void visibilityChanged() override;       // window-fix: host hid/showed us
    void parentHierarchyChanged() override;  // window-fix: host attached/detached us
private:
    void timerCallback() override;
    void syncTimerToVisibility(); // window-fix: timer+popups follow isShowing()
    bool editorShowing = false;   // window-fix: last synced visibility
    int waveTick = 0;
    juce::Rectangle<float> knobBounds(int i) const;
    juce::Rectangle<float> knobCellBounds(int i) const; // knob + ticks + name + number + sub
    juce::Rectangle<float> lifesaverBounds() const;
    juce::Rectangle<float> presetBounds() const;
    juce::Rectangle<float> abBounds(bool b) const;
    juce::Rectangle<float> zeroBounds() const; // v1.0.37 ZERO pill
    juce::Rectangle<float> stemBounds(int i) const; // v1.0.37 six-stem pills
    int lastStemSolo = -99; int lastSmartTag = -99; // v1.0.41
    juce::Rectangle<float> waveBounds(bool after) const;
    juce::Rectangle<float> muteBounds(bool words) const; // v1.0.12 side buttons
    float knobValue(int i) const;
    float displayValue(int i) const; // v1.0.14 combined sum when unmuted
    void setKnob(int i, float v);
    BadTakeRescueProcessor& proc;
    juce::TextEditor unlockBox; juce::TextButton unlockBtn{"UNLOCK"};
    bool wasUnlocked = true;
    bool learnArmed = false; // v1.0.11 LEARN fires on press+release click only
    int dragKnob = -1; float dragStartY = 0, dragStartVal = 0;
    float smoothIn = 0, smoothOut = 0;
    int lastLearnState = -1; float lastProgress = -1;
    float lastKnob[4] = {999.0f, 999.0f, 999.0f, 999.0f};
    int lastSideB = -1; int lastPreset = -1; int lastMute = -1;
    int lastStemState = -1; float lastStemProg = -1; int lastSoloClean = -1;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BadTakeRescueEditor)
};
