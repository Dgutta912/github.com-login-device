#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>

// GUTTA FINAL BOSS v2 — GOD MODE blueprint engine:
// 1 MASTER ENGINEER  2 MIXING ENGINEER  3 PRODUCER  4 FINAL MASTER
// LEARN listens, solves, knobs glide. Cryo benchmark: ceiling -0.8, loudness ~-13 LUFS.
class FinalBossProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    FinalBossProcessor();
    ~FinalBossProcessor() override;
    // Message-thread service: applies LEARN result + knob glide.
    // Audio thread NEVER calls setValueNotifyingHost (host automation
    // flood / LUNA freeze in v3.1.0). Timer calls this; tests call it.
    void serviceLearn();
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA FINAL BOSS"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void applyPreset (int idx);
    void startLearn();
    // live state for editor
    std::atomic<float> inLevel{-90}, outLevel{-90}, grDb{0}, lufs{-90};
    std::atomic<int> learnState{0}; //0 idle 1 listening 2 learned 3 no-signal
    std::atomic<float> confidence{-1};
    std::array<std::atomic<float>, 24> bands; // before
    std::array<std::atomic<float>, 24> outBands; // after
    std::atomic<int> qcCount{2};
    std::atomic<bool> audioActive{false};
    // learn targets: pocket punch weight color push ceiling tone width clip
    // (processor glides to these even with editor closed; editor mirrors)
    std::array<std::atomic<float>,9> learnTarget;
    std::atomic<bool> learnReady{false};
    std::atomic<bool> learnStartPending{false}; // audio thread resets capture
    std::atomic<bool> learnApplyPending{false}; // message thread applies result
    std::atomic<int> learnAutoPreset{0}, learnAutoProfile{0};

    static constexpr const char* presetNames[7] = {
        "HEAVY 808","GUTTA RAP","GUTTA TRAP","GUTTA R&B",
        "GUTTA RADIO","GUTTA CLUB","GUTTA SWEET SPOT" };
    // pocket punch weight color push ceiling
    static constexpr float presetVals[7][6] = {
        {6.2f,6.8f,7.1f,4.5f,5.4f,-0.8f},
        {6.5f,6.0f,5.5f,5.0f,5.8f,-0.8f},
        {7.0f,7.5f,8.0f,4.0f,6.5f,-0.8f},
        {5.0f,4.0f,4.5f,6.5f,4.5f,-0.8f},
        {6.0f,5.5f,5.0f,5.5f,6.0f,-0.8f},
        {6.8f,8.0f,8.5f,5.0f,8.0f,-0.3f},
        {5.5f,5.0f,5.5f,5.0f,5.4f,-0.8f} };
private:
    void timerCallback() override { serviceLearn(); }
    struct Biquad {
        double b0=1,b1=0,b2=0,a1=0,a2=0,x1=0,x2=0,y1=0,y2=0;
        void set (double B0,double B1,double B2,double A1,double A2){b0=B0;b1=B1;b2=B2;a1=A1;a2=A2;}
        void reset(){x1=x2=y1=y2=0;}
        float tick (float x){ double y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2; x2=x1;x1=x;y2=y1;y1=y; return (float)y; }
    };
    static void peaking (Biquad&, double sr,double f,double q,double gainDb);
    static void shelf (Biquad&, double sr,double f,double gainDb,bool high);
    static void lowpass (Biquad&, double sr,double f,double q=0.707);
    static void highpass (Biquad&, double sr,double f,double q=0.707);
    static void bandpass (Biquad&, double sr,double f,double q);
    double sr=44100;
    // per-channel filters [2]
    Biquad hpf[2], mud[2], harsh[2], presence[2], weightF[2], air[2];
    Biquad lowLP[2], midBP[2], voxBP[2], phoneBP[2], toneLP[2];
    Biquad stemBP[2], monPhoneBP[2], monLowLP[2]; // dedicated: never re-tick chain filters
    Biquad mudBP[2]; // dynamic mud detector 200-300Hz
    Biquad ringBP[4][2]; float ringEnv[4]={}; // Cryo ringing detectors 926/138/186/249Hz
    Biquad monoLP[2], monoLP2[2], monoHP[2], monoHP2[2], harshBP[2]; // LR crossover mono bass <90Hz
    float tpHist[2][3]{}; // true-peak-style intersample estimation history
    Biquad bandF[24][2]; Biquad bandFout[24][2];
    float glueEnv=0, limEnv=0, transEnv=0, voxEnv=0, mudEnv=0, harshEnv=0;
    float haasBuf[64]={}; int haasPos=0;
    float lastVals[6]={-99,-99,-99,-99,-99,-99};
    void updateFilters (const float v[6]);
    // learn capture
    int learnSamples=0, learnLoudSamples=0; double learnSq=0, learnLoudSq=0, learnLow=0, learnMid=0, learnHigh=0, learnPeak=0, learnSide=0, learnMidS=0;
    int learnTimeout=0; int learnQuiet=0; // samples since last gated (loud) learn sample
    float smoothPush=1, smoothCeil=0.912f; float abMatchDb=0;
    // v3.1.4 anti-pop: A/B is a 20ms audio-thread crossfade (0=A, 1=B),
    // never a hard branch switch. aGainLin is the smoothed A loudmatch
    // gain; during LISTEN its target is exactly 1 (true original level).
    float abFade=0; float aGainLin=1;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FinalBossProcessor)
};
