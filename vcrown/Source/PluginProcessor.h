#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "Pitch.h"
#include "CommandBrain.h"
#include <array>
#include <atomic>
#include <deque>

class VCrownProcessor : public juce::AudioProcessor
{
public:
    VCrownProcessor();
    ~VCrownProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Gutta V-Crown"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // --- command brain / history (message thread) ---
    vcrown::Snapshot snapshot() const;
    void applySnapshot (const vcrown::Snapshot& s);
    void pushUndo();
    bool undo(); bool redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void toggleCompare();
    int compareSide() const { return activeSide; } // 0=A 1=B
    juce::String executeCommand (const juce::String& line);
    void startLearn();
    bool servicePending(); // apply finished LEARN landing; true if applied
    bool isLearning() const { return learnArmed.load(); }
    bool isLearned() const { return learned; }
    juce::String lastReadback() const { return readback; }
    bool manualMode = false;
    int currentTab = 2; // TONE, as drawn

    // --- live truth for the editor ---
    struct PitchFrame { float detMidi = -1, corrMidi = -1, conf = 0, rms = 0; };
    static constexpr int kTraceSize = 600;
    std::array<PitchFrame, kTraceSize> trace {};
    std::atomic<int> traceWrite { 0 };
    std::atomic<float> inPeakDb { -90 }, outPeakDb { -90 }, compGrDb { 0 }, deessGrDb { 0 }, gateOpen01 { 1 };
    std::atomic<float> detHz { 0 }, detConf { 0 }, targetMidi { -1 };
    static constexpr int kLatency = 1024 + 128;      // MIX: tune centre + limiter lookahead (24 ms @48k)
    static constexpr int kTrackLatency = 192 + 32;   // TRACK: tune centre + limiter lookahead (224 = 4.67 ms @48k)
    bool trackingMode() const { return pv ("tracking") > 0.5f; }

private:
    float pv (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    struct Biquad {
        double b0=1,b1=0,b2=0,a1=0,a2=0, x1=0,x2=0,y1=0,y2=0;
        void set (double B0,double B1,double B2,double A1,double A2){b0=B0;b1=B1;b2=B2;a1=A1;a2=A2;}
        float process (float x){ double y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2; x2=x1;x1=x;y2=y1;y1=y; return (float)y; }
        void reset(){x1=x2=y1=y2=0;}
    };
    static void makeHP (Biquad&, double sr, double f, double q=0.707);
    static void makeShelf (Biquad&, double sr, double f, double gainDb, bool high);
    static void makeBell (Biquad&, double sr, double f, double gainDb, double q);
    static void makeBP (Biquad&, double sr, double f, double q);

    double sr = 48000;
    vcrown::YinDetector detector;
    // MIX and TRACK tune paths both run always (state warm); output
    // crossfades 10 ms on mode switch - no click, no loudness jump
    vcrown::PitchShifter shifter, shifterTrack;
    std::vector<float> monoBuf, trackBufL, trackBufR, fadeGainMix, fadeGainTrack;
    double smoothRatioLog = 0;
    double periodSmooth = 0; // detector period wobble must not flip the TRACK splice (AM ripple)
    double fadePos = 0.0;      // 0 = MIX, 1 = TRACK
    int fadeTarget = 0;
    bool fadeInit = false;

    Biquad hpL, hpR, deboxL, deboxR, lowL, lowR, midL, midR, highL, highR, airL, airR, dessBpL, dessBpR;
    double lastRumble=-1,lastDebox=-1,lastLow=99,lastMid=99,lastHigh=99,lastAir=99;
    float gateEnv=0, gateGain=1, compEnv=0, rideGain=1, rideEnv=0, fastEnv=0, slowEnv=0, dessEnv=0;
    float compGrAvgDb=0; // smoothed GR for loudness-neutral auto makeup
    float inPeak=0, outPeak=0;

    // space
    struct Comb { std::vector<float> buf; int pos=0; float lp=0; float process(float x,float fb,float damp){ float y=buf[(size_t)pos]; lp=lp*(1-damp)+y*damp; buf[(size_t)pos]=x+lp*fb; pos=(pos+1)%(int)buf.size(); return y; } };
    struct Allpass { std::vector<float> buf; int pos=0; float process(float x){ float y=buf[(size_t)pos]; float v=x+y*0.5f; buf[(size_t)pos]=v; pos=(pos+1)%(int)buf.size(); return y-v*0.5f; } };
    Comb combsL[4], combsR[4]; Allpass apsL[2], apsR[2];
    std::vector<float> delayL, delayR; int delayPos=0;
    float wetLpL=0, wetLpR=0;

    // limiter lookahead, dual: MIX 128 / TRACK 32, both fed always,
    // outputs crossfade with the tune paths on mode switch
    struct Limiter {
        int lookahead = 128;
        std::vector<float> bufL, bufR; int pos = 0; float gain = 1;
        std::deque<std::pair<long,float>> deque; long count = 0;
        float histL[3] = {}, histR[3] = {};
        void prepare (int la) { lookahead = la; bufL.assign ((size_t) la, 0); bufR.assign ((size_t) la, 0);
            pos = 0; gain = 1; deque.clear(); count = 0;
            histL[0]=histL[1]=histL[2]=histR[0]=histR[1]=histR[2]=0; }
    };
    Limiter limMix, limTrack;
    void processLimiter (Limiter&, float inL, float inR, float ceiling,
                         float atk, float rel, float& outL, float& outR);

    // learn stats
    std::atomic<bool> learnArmed { false };
    std::atomic<bool> learnReady { false };
    long learnSamples=0; double learnSumSq=0, learnPeak=0, learnLowSq=0, learnHighSq=0;
    float learnLp=0; double learnHist[12] = {};
    vcrown::Snapshot learnLanding; juce::String learnNote;
    bool learned = false;
    vcrown::KeySuggestion suggestion;

    std::vector<vcrown::Snapshot> undoStack, redoStack;
    vcrown::Snapshot slotA, slotB; int activeSide = 0; bool slotsSeeded = false;
    juce::String readback;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VCrownProcessor)
};
