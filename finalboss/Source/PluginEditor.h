#pragma once
#include "PluginProcessor.h"
#include <cmath>
// Gutta's exact artwork (FaceArt.jpg byte-identical) + LIVE OVERLAY
// ONLY: pointers, numbers, lights, meters, state words in his
// red/gold/green. No blue, no debug markers. DSP/numbers hands-off.
class FinalBossEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit FinalBossEditor (FinalBossProcessor&);
    ~FinalBossEditor() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void resized() override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override
    { if (dragKnob >= 0 && dragKnob < 5) proc.knobReleased (dragKnob);
      proc.dragFaceKnob.store (-1); dragKnob = -1; pressed = -1; repaint(); }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&,
                         const juce::MouseWheelDetails&) override;
private:
    void timerCallback() override;
    struct FaceState {
        float params[6] = {}; bool mutes[6] = {};
        int ab = -1, ls = -1, pct = -1, profile = -1, monitor = -1,
            delivery = -1, pressed = -2, width = 0;
        bool producerOpen = false;
        int grQ = 0, outQ = 0, lufsQ = 0, bandQ[24] = {};
        bool operator== (const FaceState& o) const
        {
            if (ab != o.ab || ls != o.ls || pct != o.pct || profile != o.profile
                || monitor != o.monitor || delivery != o.delivery
                || pressed != o.pressed || width != o.width
                || producerOpen != o.producerOpen || grQ != o.grQ
                || outQ != o.outQ || lufsQ != o.lufsQ) return false;
            for (int i = 0; i < 6; ++i)
                if (std::abs (params[i] - o.params[i]) > 0.0001f
                    || mutes[i] != o.mutes[i]) return false;
            for (int i = 0; i < 24; ++i)
                if (bandQ[i] != o.bandQ[i]) return false;
            return true;
        }
        bool operator!= (const FaceState& o) const { return ! (*this == o); }
    };
    FaceState makeFaceState() const;
    FaceState lastFace; bool faceValid = false;
    FinalBossProcessor& proc;
    juce::Image face;
    int dragKnob = -1; float dragStartY = 0, dragStartNorm = 0;
    int pressed = -1; // hit id for pressed feedback, -1 none
    bool producerOpen = false; // FINISH toggles producer panel
    juce::Point<float> design (juce::Point<float> p) const
        { return { p.x * 1344.0f / (float) juce::jmax (1, getWidth()),
                   p.y * 756.0f / (float) juce::jmax (1, getHeight()) }; }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FinalBossEditor)
};
