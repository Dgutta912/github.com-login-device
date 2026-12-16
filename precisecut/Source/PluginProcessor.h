#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

// GUTTA PRECISE CUT (name on hold, Gutta choosing) - simple learning EQ.
// Cut before boost, in order. Dynamics breathes. Two sidechains,
// bus inside the EQ: SC1 VOCAL carves space, SC2 KICK ducks mud.
// No sidechain hooked up? Internal band ears do the same job.
class GuttaPreciseCutProcessor : public juce::AudioProcessor
{
public:
    GuttaPreciseCutProcessor();
    ~GuttaPreciseCutProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA PRECISE CUT"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Band order = LEARN order. Cuts first, boosts after.
    enum Band { Mud = 0, Boxy, Harsh, Warmth, Punch, Presence, Air, NumBands };
    static const char* bandName (int b);
    static const char* bandId (int b);
    static float bandFreq (int b);
    void applyPreset (int index);
    static const char* presetName (int i);
    static constexpr int numPresets = 4; // AUTO, GUTTA RAP, GUTTA R&B, GUTTA ALL GENRES (3rd genre TBD by Gutta)

    enum class LearnState { Idle, Learning, Learned, NoSignal };
    std::atomic<int> learnState { (int) LearnState::Idle };
    std::atomic<float> learnProgress { 0.0f };
    std::atomic<float> bandLevelDb[NumBands];
    std::atomic<float> sc1LevelDb { -60.0f }, sc2LevelDb { -60.0f };
    std::atomic<float> inLevelDb { -60.0f }, outLevelDb { -60.0f };
    std::atomic<int> detectedGenre { 1 }; // 1 RAP, 2 R&B, 3 ALL GENRES
    std::atomic<float> stageDb { 0.0f };       // AUTO gain stage under hood, beat sits about -12 before EQ
    std::atomic<float> autoPeakDb { -60.0f };  // raw peak auto-stage heard
    std::atomic<float> learnPeakDb { -60.0f }; // raw peak LEARN heard
    std::atomic<int> editorCovered { 1 };      // producer box cover survives reopen
    std::atomic<float> dynCutDb[NumBands];
    juce::String teacherLine();
    void startLearn();
    // test hooks
    void finishLearnNowForTest() { finishLearn(); }

private:
    struct Biquad
    {
        float b0=1,b1=0,b2=0,a1=0,a2=0, x1=0,x2=0,y1=0,y2=0;
        void reset() { x1=x2=y1=y2=0; }
        float process (float x)
        {
            float y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2;
            x2=x1; x1=x; y2=y1; y1=y;
            if (! std::isfinite (y)) { reset(); return 0.0f; }
            return y;
        }
    };
    void setPeak (Biquad& f, float freq, float q, float gainDb);
    void setShelf (Biquad& f, float freq, float gainDb, bool high);
    void setBandpass (Biquad& f, float freq, float q);
    void finishLearn();

    double sr = 44100.0;
    Biquad eq[2][NumBands];
    Biquad ears[NumBands];           // internal analysis (the bus inside)
    float earEnv[NumBands] {};
    float sc1Env = 0, sc2Env = 0, inEnv = 0, outEnv = 0;
    float dynSmooth[NumBands] {};
    float lastGain[NumBands] { 999,999,999,999,999,999,999 };
    bool learnWasOn = false;
    double learnSignalSamples = 0, learnTotalSamples = 0;
    double learnEnergy[NumBands] {};
    float learnPeak = 0.0f;
    // LEARN TRUTH: song+preset signature. Repeat LEARN same song+preset
    // returns EXACT stored numbers/stage - no drift, no volume cut.
    struct LearnSig { bool valid=false; float rel[NumBands]{}; float peakDb=-60;
        float set[NumBands]{}; float breathe=0, stage=0; int genre=3; juce::String teacher; };
    LearnSig sigs[numPresets];
    int learnPresetAtStart = 0;
    float stageSmoothDb = 0.0f;
    float autoPeakHoldDb = -60.0f; // slow-decay peak hold: stable, no pumping
    float presFast[2] {}, presSlow[2] {};
    juce::CriticalSection teacherLock;
    juce::String teacher { "PRODUCER IN THE ROOM: auto gain-stage first, beat sits about -12, then I cut, then I season." };
    std::atomic<float>* learnParam = nullptr;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPreciseCutProcessor)
};
