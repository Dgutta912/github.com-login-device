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
    void visibilityChanged() override;       // close-all: host hid/showed us
    void parentHierarchyChanged() override;  // close-all: host attached/detached us
    void setEditorShowingForTest (bool showing); // bench only; host never sets it
    void releaseEditorShowingForTest() { showingForTest = false; } // bench: hand back to real hooks
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    long long repaintReqCountForTest() const { return repaintReqCount; }
    void resetWindowCountersForTest() { timerTicks = repaintReqCount = 0; }
private:
    void timerCallback() override;
    void handleShowingChanged (bool showing); // close-all window law
    void requestRepaint() { if (! wasShowing) return; ++repaintReqCount; repaint(); }
    void requestRepaint (juce::Rectangle<int> r)
        { if (! wasShowing) return; ++repaintReqCount; repaint (r); }
    bool wasShowing = false; // true only while actually on screen
    bool showingForTest = false; // bench only; host never sets it
    long long timerTicks = 0, repaintReqCount = 0;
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
    int lastStemState = -1; float lastStemProg = -1; int lastSoloClean = -1; int lastStemEta = -99; // v1.0.50
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BadTakeRescueEditor)
};
