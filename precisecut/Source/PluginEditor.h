#pragma once
#include "PluginProcessor.h"
// Gutta exact picture editor (2026-12-20): his pixels only.
class GuttaPreciseCutEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuttaPreciseCutEditor (GuttaPreciseCutProcessor&);
    ~GuttaPreciseCutEditor() override = default;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragKnob = dragSlider = -1; pressed = -1; repaint(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    // bench hooks kept
    void setEditorShowingForTest (bool) {}
    void releaseEditorShowingForTest() {}
    bool timerRunningForTest() const { return isTimerRunning(); }
    long long timerTicksForTest() const { return timerTicks; }
    void resetWindowCountersForTest() { timerTicks = 0; }
    float producerScrollOffset() const { return 0.0f; }
    bool producerManualHold() const { return false; }
    static constexpr float producerFontHeight() { return 17.0f; }
    void scrollProducerBy (float) {}
    float quizRevealAlpha() const { return quizAnswered >= 0 ? 1.0f : 0.0f; }
    juce::String quizExplanationText() const { return quizAnswered >= 0 ? quizA : juce::String(); }
    int whyLessonIndex() const { return whyIdx; }
    long long paintCountForTest() const { return paintCount; }
    long long paintClipAreaForTest() const { return 0; }
    long long repaintReqCountForTest() const { return 0; }
    long long repaintReqAreaForTest() const { return 0; }
    void resetRepaintCountersForTest() { paintCount = 0; }
private:
    void timerCallback() override;
    struct FaceState {
        float params[9] = {}; int ab=-1, ls=-1, pct=-1, solo=-99, preset=-1;
        int sc1=-1, sc2=-1, pressed=-2, width=0;
        bool whyOpen=false, quizFace=false; int quizAnswered=-2, whyIdx=-1;
        int bandQ[7]={}, inQ=0, outQ=0, sc1Q=0, sc2Q=0;
        bool operator== (const FaceState& o) const {
            if (ab!=o.ab||ls!=o.ls||pct!=o.pct||solo!=o.solo||preset!=o.preset
                ||sc1!=o.sc1||sc2!=o.sc2||pressed!=o.pressed||width!=o.width
                ||whyOpen!=o.whyOpen||quizFace!=o.quizFace
                ||quizAnswered!=o.quizAnswered||whyIdx!=o.whyIdx
                ||inQ!=o.inQ||outQ!=o.outQ||sc1Q!=o.sc1Q||sc2Q!=o.sc2Q) return false;
            for (int i=0;i<9;i++) if (params[i]!=o.params[i]) return false;
            for (int i=0;i<7;i++) if (bandQ[i]!=o.bandQ[i]) return false;
            return true; }
        bool operator!= (const FaceState& o) const { return ! (*this==o); }
    };
    FaceState makeFaceState() const;
    juce::Point<float> design (juce::Point<float> p) const
    { return p * (1280.0f / (float) juce::jmax (1, getWidth())); }
    GuttaPreciseCutProcessor& proc;
    juce::Image face, eqDim, eqBarsDim, eqBarsBright, dotsBright;
    juce::Image knobDisc[7], soloBright[7], soloRed[7], numberPatch[7];
    juce::Image thumb[2], trackPatch[2], sliderNumPatch[2];
    juce::Image aBright,aDim,bBright,bDim,zeroBright,learnBright,learnDim;
    juce::Image presetPatch, learnPatch, openBright;
    juce::Image scBright[2], scSoloBright[2], scTopBright[2], breatheSoloBright;
    juce::Image meterDim[2], meterBright[2], levelsDim;
    int dragKnob=-1, dragSlider=-1, pressed=-1;
    float dragStartY=0, dragStartVal=0;
    bool whyOpen=false, quizFace=false;
    int whyIdx=0, quizIdx=-1, quizAnswered=-1, quizCorrect=0;
    juce::String quizQ, quizA, quizChoiceA, quizChoiceB;
    juce::StringArray whyLines;
    FaceState lastFace; bool faceValid=false;
    long long timerTicks=0, paintCount=0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPreciseCutEditor)
};
