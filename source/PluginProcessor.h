#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

// MASTER AI (native rebuild). Real DSP in processBlock. No image anywhere.
class MasterAIProcessor : public juce::AudioProcessor
{
public:
    MasterAIProcessor();
    ~MasterAIProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "MASTER AI"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& dest) override;
    void setStateInformation (const void* data, int size) override;

    juce::AudioProcessorValueTreeState apvts;
    // Live meters for editor (written in processBlock, read on UI timer)
    std::atomic<float> mInPeak{0}, mOutPeak{0}, mOutRms{0}, mGrDb{0}, mCorr{0}, mCrestDb{0}, mLearned{0};
    std::atomic<float> mSpectrum[24]{}; std::atomic<float> mWaveL[128]{}; std::atomic<float> mWaveR[128]{};
    // LEARN: 0 idle (opens at zero), 1 armed waiting for play, 2 analyzing, 3 done
    std::atomic<int> mLearnState{0};
    std::atomic<float> mLearnProgress{0}, mLearnRemain{25.0f};
    std::atomic<float> mMeasRmsDb{-60.0f}, mMeasPeakDb{-60.0f}, mMeasCrestDb{0};
    std::atomic<float> mMeasLowPct{0}, mMeasMidPct{0}, mMeasHighPct{0}, mMeasSidePct{0};
    void requestLearn (bool on); // UI thread: arm/disarm, progress resets to zero
    void resetToDefault();       // DEFAULT: every knob clean zero, LEARN off at zero
    void applyPreset (int index); // preset click: knobs + sound move immediately
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    std::atomic<float>* pLowCut = nullptr;   std::atomic<float>* pAir = nullptr;
    std::atomic<float>* pHiCut = nullptr;    std::atomic<float>* pThreshold = nullptr;
    std::atomic<float>* pRatio = nullptr;    std::atomic<float>* pAttack = nullptr;
    std::atomic<float>* pRelease = nullptr;  std::atomic<float>* pMakeup = nullptr;
    std::atomic<float>* pDriveAmt = nullptr; std::atomic<float>* pDriveMix = nullptr;
    std::atomic<float>* pWidth = nullptr;    std::atomic<float>* pMonoXover = nullptr;
    std::atomic<float>* pLimThr = nullptr;   std::atomic<float>* pCeiling = nullptr;
    std::atomic<float>* pLimRelease = nullptr; std::atomic<float>* pBypass = nullptr;
    std::atomic<float>* pInGain=nullptr; std::atomic<float>* pOutGain=nullptr;
    std::atomic<float>* pAiMatch=nullptr; std::atomic<float>* pIntensity=nullptr;
    std::atomic<float>* pBass=nullptr; std::atomic<float>* pMid=nullptr;
    std::atomic<float>* pSoftClip=nullptr; std::atomic<float>* pBalance=nullptr;
    std::atomic<float>* pTubeTape=nullptr; std::atomic<float>* pProfile=nullptr; std::atomic<float>* pPreset=nullptr;
    std::atomic<float>* pLearn=nullptr;
    // LEARN analysis accumulators (audio thread)
    std::atomic<bool> learnResetReq{false}, learnDisarmReq{false};
    bool learnWasOn=false; double learnSamples=0, lSumSq=0, lPeak=0, lLowSq=0, lMidSq=0, lHighSq=0, lSideSq=0, lMidStereoSq=0;
    float learnLowState=0, learnHighLpState=0; int learnMoveCounter=0;
    float learnStart[24]{}; // start values for knob interpolation
    void resetLearnAccum(); void analyzeLearn (const juce::AudioBuffer<float>&, bool playing);
    void applyLearnTargets (float blend);

    double sr = 44100.0;
    // juce::dsp IIR filters, per channel (max 2)
    juce::dsp::IIR::Filter<float> lowCutF[2], airF[2], hiCutF[2], bassF[2], midF[2];
    float lastLowCut=-1,lastAir=-999,lastHiCut=-1,lastBass=-999,lastMid=-999; double activeSamples=0;
    float compEnv = 0.0f;      // compressor envelope (linear peak)
    float compGainSmooth = 1.0f; // smoothed comp gain: no pumping/harsh steps
    float driveOsState[2] = {0,0}, softOsState[2] = {0,0};
    float widthMidPow=0, widthSidePow=0; // level-match width: wider, not louder // 4x oversample anti-alias states
    float smLowCut=20, smAir=0, smHiCut=20000, smBass=0, smMid=0; // smoothed EQ params
    int lastPreset = -1;
    float limEnv = 0.0f;       // limiter envelope (linear peak)
    float monoLowState[2] = { 0.0f, 0.0f }; // one-pole low split for mono crossover
    void updateFilters (float,float,float,float,float);
};
