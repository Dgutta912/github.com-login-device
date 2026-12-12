#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

// GUTTA FINAL BOSS — stereo-first mastering shop proof.
// Truth rules: no fake stems, no fake AI confidence. Pocket/sub ducking are
// measured from the stereo mix itself. Meters read real state.
class FinalBossProcessor : public juce::AudioProcessor
{
public:
    FinalBossProcessor();
    ~FinalBossProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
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
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Meters (real, written on audio thread)
    std::atomic<float> meterGrDb { 0.0f };       // limiter gain reduction, <= 0
    std::atomic<float> meterPeakDb { -90.0f };   // output sample peak L (TP meter, sample-peak)
    std::atomic<float> meterPeakDbR { -90.0f };  // output sample peak R
    std::atomic<float> meterLufs { -70.0f };     // momentary RMS-based approx L
    std::atomic<float> meterLufsR { -70.0f };    // momentary RMS-based approx R
    std::atomic<float> learnConfidence { -1.0f }; // -1 = not learned yet ('--'), else real 0..100
    std::atomic<float> meterPocketDb { 0.0f };   // current pocket duck amount
    std::atomic<float> meterSubDb { 0.0f };      // current sub duck amount
    std::atomic<float> balSub { 0.0f }, balMid { 0.0f }, balHigh { 0.0f }; // % energy

    // Spectrum ring (mono, post-input) for the editor FFT
    static constexpr int fftSize = 2048;
    std::array<float, fftSize> scopeRing {};
    std::atomic<int> scopeWrite { 0 };

    // LEARN: capture on audio thread into atomics, solve on message thread.
    enum class LearnPhase { Idle, Listening, Ready, NoSignal };
    std::atomic<int> learnPhase { (int) LearnPhase::Idle };
    void startLearn();
    struct LearnResult { bool ok; float pocket, punch, weight, color, push, ceiling;
                         float rmsDb, crestDb, subPct, midPct, highPct; float confidence; };
    LearnResult finishLearn(); // message thread only

    // A/B snapshots (message thread)
    void toggleAB();
    bool isOnB() const { return onB; }

private:
    struct Biquad
    {
        float b0=1,b1=0,b2=0,a1=0,a2=0, x1=0,x2=0,y1=0,y2=0;
        void reset() { x1=x2=y1=y2=0; }
        float process (float x) noexcept
        {
            float y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2;
            x2=x1; x1=x; y2=y1; y1=y; return y;
        }
        void setLowpass (double sr, double f, double q);
        void setHighpass (double sr, double f, double q);
        void setBandpass (double sr, double f, double q);
        void setLowShelf (double sr, double f, double gainDb);
        void setHighShelf (double sr, double f, double gainDb);
    };

    double sr = 48000.0;
    // per-channel filters
    Biquad midBand[2], subBand[2], weightShelf[2], phoneHp[2], phoneLp[2], carShelf[2], stemMid[2];
    Biquad analysisSub, analysisMid, analysisHigh; // mono analysis
    float subEnv=0, midEnv=0, highEnv=0, fastEnv=0, slowEnv=0, limitEnv=0;
    float pocketDuckSm=0, subDuckSm=0, punchGainSm=1, loudMatchGain=1;
    double inRmsSm=0, outRmsSm=0, outPowSm=0, outPowSmR=0;
    float lastWeightDb = 999.0f;
    juce::SmoothedValue<float> smPocket, smPunch, smWeight, smColor, smPush, smCeiling;
    bool onB = false;
    std::array<float,6> snapA { 6.2f,6.8f,7.1f,4.5f,5.4f,-1 }, snapB { 6.2f,6.8f,7.1f,4.5f,5.4f,-1 };
    bool snapBValid = false;

    // LEARN accumulators
    std::atomic<double> learnSumSq {0}, learnSub {0}, learnMid {0}, learnHigh {0};
    std::atomic<float> learnPeak {0};
    std::atomic<long long> learnFrames {0};
    std::atomic<long long> learnActive {0}, learnSubActive {0}, learnMidActive {0}, learnHighActive {0};

    std::atomic<float>* pPocket; std::atomic<float>* pPunch; std::atomic<float>* pWeight;
    std::atomic<float>* pColor; std::atomic<float>* pPush; std::atomic<float>* pCeiling;
    std::atomic<float>* pLoudMatch; std::atomic<float>* pMonitor; std::atomic<float>* pDelivery; std::atomic<float>* pStemPass;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FinalBossProcessor)
};
