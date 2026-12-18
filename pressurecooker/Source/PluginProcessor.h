#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>

// GUTTA DA PRESSURE COOKER v1.0.6 - compression teacher, Class Is In Session.
// v1.0.5: deeper WHY per move (tied to the learned numbers), SOLO each
// function alone (crossfaded, no pop), quiz answer fades out while
// pending and pops back right/wrong with the why. No answers front page.
// TIMER (v1.0.4 law kept): LEARN listens at least 25 seconds of signal, start or
// middle on the hard part, never half a song. Learned RELEASE capped 220ms and
// learned MIX always 100. SLOW COOK (v1.0.2): learned
// attack/release/ratio/makeup are gentler, detector + gain reduction are
// smoothed so it never pumps or cuts in/out, gain-stage and gain-match
// glide slow instead of jumping, A/B fades instead of switching hard,
// and LEARN finishing happens on the message thread, never the audio
// thread. Gain-match A/B, double-click a knob to take control, holds
// after LEARN, ceiling -1. Optional sidechain ear; click the pressure
// gauge to hear only the squeeze.
class GuttaPressureCookerProcessor : public juce::AudioProcessor,
                                     private juce::AsyncUpdater, private juce::Timer
{
public:
    GuttaPressureCookerProcessor();
    ~GuttaPressureCookerProcessor() override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA DA PRESSURE COOKER"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; } // release tail, no hard cut
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    enum Knob { Input=0, Threshold, Ratio, Attack, Release, Knee, Makeup, Mix, Taste, NumKnobs };
    static const char* knobId (int k);
    static const char* knobName (int k);
    void applyPreset (int index);
    void zeroAll(); // ZERO law: A/red/all zero incl TASTE, learned memory cleared
    static const char* presetName (int i);
    static constexpr int numPresets = 5; // AUTO VOCAL BEAT BASS MIX BUS
    static constexpr double learnSeconds = 25.0; // v1.0.4 law: at least 25s signal, start/middle hard part

    enum class LearnState { Idle, Learning, Learned, NoSignal };
    std::atomic<int> learnState { (int) LearnState::Idle };
    std::atomic<float> learnProgress { 0.0f };
    std::atomic<float> inLevelDb { -60.0f }, outLevelDb { -60.0f };
    std::atomic<float> grDb { 0.0f };              // gain reduction, <= 0
    // RED PRESSURE MARK (Gutta law): peak-hold of where the red arc
    // landed. The hand/needle returns with live GR; the red mark
    // stays put, never disappears. Clears only on ZERO/preset/LEARN.
    std::atomic<float> pressureMarkFrac { 0.0f };
    std::atomic<int> detectedSource { 1 };          // 1 VOCAL 2 BEAT 3 BASS 4 MIX BUS
    std::atomic<float> stageDb { 0.0f };            // GAIN STAGE first: peak to about -12
    std::atomic<float> learnPeakDb { -60.0f };
    // SOLO (v1.0.5): 0 = full cook, 1..9 = knob+1 heard alone.
    int soloMode() const { return pSolo ? juce::jlimit (0, 9, (int) pSolo->load()) : 0; }
    static const char* soloWhy (int mode); // plain-English what solo hears
    juce::String teacherLine();
    void startLearn();
    void finishLearnNowForTest() { finishLearn(); }
    bool numbersGliding() const { return gliding.load(); } // knob numbers counting to the lesson
    void startNumberGlide (const float target[8]); // every LEARN glides from zero
    void resetAllForTest(); // fresh-insert state for harness isolation

private:
    void handleAsyncUpdate() override;
    void timerCallback() override;
    std::atomic<bool> gliding { false };
    float glideFrom[8] {}, glideTo[8] {}; int glideStep = 0;
    static constexpr int glideSteps = 40; // 40 x 40ms = 1.6s gradual numbers
    void finishLearn();
    void resetLearnCounters(); // audio thread only
    void snapSmoothToParams();
    double sr = 44100.0;
    bool preparedOnce = false;
    float grSmoothDb = 0.0f;                        // smoothed gain reduction (positive amount)
    float grStage1Db = 0.0f;                       // 2nd-order GR: slope ramps, never pops
    float inGainLin = 1.0f, makeupGainLin = 1.0f, matchGainLin = 1.0f; // per-sample gain glide
    float stageGainLin = 1.0f; // gain-stage alone (solo baseline, no INPUT trim)
    // Solo GR envelopes per mode (0 full uses grSmoothDb/grStage1Db above);
    // incoming solo inherits the outgoing GR so switching never pops.
    float soloGrDb[10] {}, soloGrStage1Db[10] {};
    float detEnvSqSolo = 0.0f; // detector on staged signal (solo baseline)
    int soloCur = 0, soloPrev = 0; float soloCross = 1.0f; // crossfade prev->cur
    float soloAmt = 0.0f; // 0 full .. 1 solo (gain-match rides out)
    float detEnvSq = 0.0f;                          // smoothed detector (no waveform grabbing)
    float inEnv = 0, outEnv = 0, grEnv = 0;
    float rmsIn = 0, rmsOut = 0, matchCompDb = 0;   // gain-match servo (slow, rate-limited)
    float lowState = 0, lowStateR = 0; // stereo ears (v1.0.6)
    float autoPeakHoldDb = -60.0f, stageSmoothDb = 0.0f;
    float abFade = 0.0f, deltaFade = 0.0f;          // no hard switching clicks/cuts
    // per-block parameter smoothing (zipper/cut killer)
    float smInput=0, smThr=0, smRatio=1, smAttack=0.1f, smRelease=10, smKnee=0, smMakeup=0, smMix=0;
    int learnPresetAtStart = 0;
    bool learnWasOn = false;
    std::atomic<bool> learnResetRequest { false };
    std::atomic<bool> pendingFinish { false };
    std::atomic<bool> pendingNoSignal { false };
    std::atomic<bool> pendingTeacherStart { false };
    // LEARN TRUTH: song+preset signature, repeat = exact same numbers.
    struct LearnSig { bool valid=false; float peakDb=-60, stage=0, crest=0, lowRatio=0, transPerSec=0;
                      int src=1; float set[8] {}; juce::String teacher; };
    LearnSig sigs[5];
    double learnSignal = 0, learnTotal = 0, learnSumSq = 0, learnLowSq = 0;
    float learnPeak = 0, prevEnv = 0;
    float learnDetEnvSq = 0;              // raw detector ear for histogram
    long detHist[161] {};                 // detector dB bins -80..0 step 0.5
    long learnTransients = 0, learnZeroCross = 0; bool learnArmed = true;
    float prevSample = 0;
    juce::CriticalSection teacherLock;
    juce::String teacher { "GAIN STAGE first: peak sits about -12 before any squeeze. Hit LEARN, I slow-cook it for at least 25 seconds and teach every move." };
    // cached parameter pointers: no string lookups on the audio thread
    std::atomic<float>* pInput=nullptr; std::atomic<float>* pThr=nullptr;
    std::atomic<float>* pRatio=nullptr; std::atomic<float>* pAttack=nullptr;
    std::atomic<float>* pRelease=nullptr; std::atomic<float>* pKnee=nullptr;
    std::atomic<float>* pMakeup=nullptr; std::atomic<float>* pMix=nullptr;
    std::atomic<float>* pTaste=nullptr; std::atomic<float>* pPreset=nullptr;
    std::atomic<float>* pAb=nullptr; std::atomic<float>* pLearn=nullptr;
    std::atomic<float>* pGainMatch=nullptr; std::atomic<float>* pDelta=nullptr;
    std::atomic<float>* pSolo=nullptr;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaPressureCookerProcessor)
};
