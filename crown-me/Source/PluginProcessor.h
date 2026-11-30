#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>

//==============================================================================
/**
    DGUTTA Crown Me - all three DGUTTA plugins in ONE master-bus plugin
    with ONE crown LEARN (GUTTA BLUEPRINT: Crown Me is built last, after
    Radio Ready, Vocal King and Gutta Element).

        Radio Ready's job:  clean-up, vocal pocket, radio loudness.
        Vocal King's job:   vocal presence up front.
        Element's job:      character curve, glue, width, -1 dBFS limit.

    Chain (stereo only, no allocations in processBlock, coefficients
    only on change - the Run #45 chain-safety rules):
        Input trim ((input-50)*0.48 dB)
        -> tanh soft clip (Element pattern, threshold ~-1 dBFS)
        -> CLEAN: 35 Hz highpass + 300 Hz mud peak cut, depths scaled
           by the clean knob
        -> POCKET: vocal-band (1-4 kHz) activity detector, release timed
           from the host BPM (Radio Ready pattern, via getPlayHead),
           driving a 350 Hz dip (-2.5 dB max) + 3 kHz lift (+1.5 dB max),
           scaled by the pocket knob
        -> VOCAL presence peak 3.5 kHz ((vocal-50)*0.1 dB)
        -> ELEMENT character curve (Element's fixed broad curve: low
           shelf +2, mid peak +4 scaled, gentle top), scaled by the
           element knob 0..1.5
        -> GLUE stereo-linked feed-forward compressor (Element
           BandCompressor-style, single wideband; threshold/ratio from
           the glue knob)
        -> AIR high shelf 10 kHz ((air-50)*0.14 dB)
        -> WIDTH mid/side widening concentrated in the high band
           (Element pattern), scaled by the width knob
        -> CHARACTER tilt (Element pattern: 50 flat, 0 warm/intimate,
           100 open/big stage)
        -> GAIN RIDE slow follower toward -14 LUFS approx, correction
           clamped +/-3 dB, scaled by the ride knob
        -> LIMITER (Element per-sample envelope limiter; drive from the
           limit knob; ceiling -1.0 dBFS)
        -> OUTPUT trim ((output-50)*0.36 dB)
        -> hard clamp at -1 dBFS (final safety; the soft-clip-to-ceiling
           knee of the other plugins is replaced here by the task spec's
           hard clamp because the limiter + ride already hold the level
           under the ceiling in normal use)

    Voice memory (BLUEPRINT section 3, Element Run #48 pattern): the
    values a landed LEARN pass writes are stored as the voice's
    signature (learnedValues, persisted in the session state) and the
    next pass refines from them, blended 50/50. It holds what was
    MEASURED - never a baked-in voice, key or mic.
*/
class CrownMeProcessor final : public juce::AudioProcessor
{
public:
    CrownMeProcessor();
    ~CrownMeProcessor() override = default;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==========================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    //==========================================================================
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    //==========================================================================
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    //==========================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }

    // Metering for the editor (linear peaks; GR in positive dB).
    float getInputLevel (int channel) const noexcept;
    float getOutputLevel (int channel) const noexcept;
    float getLimiterGainReductionDb() const noexcept { return limiterGrDb.load (std::memory_order_relaxed); }
    float getGlueGainReductionDb() const noexcept { return glueGrDb.load (std::memory_order_relaxed); }

    // 8-band analysis levels (dBFS, -70..0) for the editor's spectrum,
    // from this instance's own IIR analysis bank on an input copy.
    float getSpectrumBandDb (int band) const noexcept;

    // Learn readouts for the editor (Element contract).
    // Status: 0 = idle, 1 = learning, 2 = applied, 3 = too short.
    int getLearnStatus() const noexcept { return learnStatus.load (std::memory_order_relaxed); }
    float getLearnMeasuredLufs() const noexcept { return learnMeasuredLufs.load (std::memory_order_relaxed); }
    float getLearnElapsedSeconds() const noexcept { return learnElapsedSeconds.load (std::memory_order_relaxed); }
    bool consumeLearnAutoFinalized() noexcept
    {
        return learnAutoFinalized.exchange (false, std::memory_order_relaxed);
    }

    static constexpr float learnTargetLufs = -14.0f;
    static constexpr float ceilingDb = -1.0f;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // GUTTA presets (blueprint section 4): writes all 12 knob values
    // straight into the APVTS (Element applyPreset pattern).
    void applyPreset (int index);

    // A-B compare (Element applyAB pattern): applyAB (1) snapshots ALL
    // current knob values, then applies the pro sound - the stored
    // LEARN values if a pass has landed, else the current preset.
    // applyAB (0) restores the snapshot exactly. The snapshot is
    // runtime-only; the learned values persist in the session state.
    void applyAB (int index);

private:
    //==========================================================================
    using Filter = juce::dsp::IIR::Filter<float>;
    using FilterChain = juce::dsp::ProcessorDuplicator<Filter, juce::dsp::IIR::Coefficients<float>>;
    using LRFilter = juce::dsp::LinkwitzRileyFilter<float>;

    void updateCleanFilters (float clean);
    void updatePocketFilters (float dipDb, float liftDb);
    void updateStaticFilters (float vocal, float element, float air, float character);

    // 8-band IIR analysis bank on an input copy (editor spectrum).
    void feedAnalysis (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples);

    // Learn: 3-band + overall analysis of the trimmed input.
    void updateLearn (double overallBlockMs, const double bandBlockMs[3], int numSamples);
    void finalizeLearn (bool applyResults);
    void resetLearnAccumulators();
    void turnLearnToggleOff();

    // LEARN glide (Element Run #46 pattern, widened to 8 slots: Crown
    // Me's finalizeLearn writes element/clean/air/limit/output plus
    // pocket/vocal nudges = 7 parameters).
    struct LearnGlide { const char* id; float from01; float to01; float last01; };
    static constexpr int kLearnGlideSteps = 24;
    LearnGlide learnGlides[8];
    int learnGlideCount = 0;
    int learnGlideStepsLeft = 0;
    void startLearnGlide (const char* id, float to01);
    void stepLearnGlide();
    void cancelLearnGlide();

    // One stereo-linked feed-forward compressor, per-sample
    // (Element BandCompressor pattern, single wideband = GLUE).
    struct GlueCompressor
    {
        float thresholdDb = -18.0f;
        float ratio = 2.5f;
        float attackCoef = 0.0f;
        float releaseCoef = 0.0f;
        float gainAttackCoef = 0.0f;
        float gainReleaseCoef = 0.0f;
        float envelope = 0.0f;
        float gain = 1.0f;

        void prepare (double sampleRate, float attackMs, float releaseMs,
                      float gainAttackMs, float gainReleaseMs);
        void reset();
        float process (float& left, float& right); // returns GR dB (>= 0)
    };

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* inputParam = nullptr;
    std::atomic<float>* cleanParam = nullptr;
    std::atomic<float>* pocketParam = nullptr;
    std::atomic<float>* vocalParam = nullptr;
    std::atomic<float>* elementParam = nullptr;
    std::atomic<float>* glueParam = nullptr;
    std::atomic<float>* airParam = nullptr;
    std::atomic<float>* widthParam = nullptr;
    std::atomic<float>* characterParam = nullptr;
    std::atomic<float>* rideParam = nullptr;
    std::atomic<float>* limitParam = nullptr;
    std::atomic<float>* outputParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;

    // DSP filter stages (block-based IIR, stereo duplicated)
    FilterChain cleanHighPass;      // 35 Hz
    FilterChain cleanMudPeak;       // 300 Hz cut, depth from clean
    FilterChain pocketDip;          // 350 Hz dynamic dip
    FilterChain pocketLift;         // 3 kHz dynamic lift
    FilterChain vocalPeak;          // 3.5 kHz presence
    FilterChain charLowFilter;      // Element curve: low shelf 100 Hz
    FilterChain charMidFilter;      // Element curve: mid peak 650 Hz
    FilterChain charHighFilter;     // Element curve: gentle top 13 kHz
    FilterChain airShelf;           // 10 kHz
    FilterChain charTiltLowFilter;  // CHARACTER tilt low shelf 200 Hz
    FilterChain charTiltHighFilter; // CHARACTER tilt high shelf 6 kHz

    // POCKET detector: bandpass copy of the input (1-4 kHz vocal band)
    FilterChain pocketDetectFilter;
    juce::AudioBuffer<float> pocketBuffer;
    float pocketEnvelope = 0.0f;
    float pocketDipSmoothDb = 0.0f;
    float pocketLiftSmoothDb = 0.0f;

    // WIDTH high-band extractor (10 kHz high-pass per channel, Element)
    LRFilter widthHighPass[2];
    float widthSmooth = 1.0f;

    GlueCompressor glueComp;

    // Limiter state (stereo-linked, per-sample, Element pattern)
    float limiterEnvelope = 0.0f;
    float limiterGain = 1.0f;

    // Smoothed gains (linear)
    juce::SmoothedValue<float> inputGainSmooth;
    juce::SmoothedValue<float> outputGainSmooth;
    juce::SmoothedValue<float> limiterDriveSmooth;

    // Cached coefficient values - coefficients only update on change
    float lastClean = -1.0f;
    float lastPocketDipDb = 999.0f, lastPocketLiftDb = 999.0f;
    float lastVocal = -1.0f, lastElement = -1.0f, lastAir = -1.0f, lastCharacter = -1.0f;

    // Gain Ride state (Element Run #48 pattern)
    static constexpr float rideTargetDb = -14.0f;
    float rideLevelDb = rideTargetDb;
    juce::SmoothedValue<float> rideGainSmooth;

    // A-B snapshot (runtime-only) + voice memory (persisted)
    struct KnobSet
    {
        float input = 50.0f, clean = 40.0f, pocket = 45.0f, vocal = 50.0f,
              element = 65.0f, glue = 40.0f, air = 50.0f, width = 45.0f,
              character = 50.0f, ride = 25.0f, limit = 45.0f, output = 50.0f;
    };
    KnobSet abSnapshot;
    bool abSnapshotValid = false;

    // Voice memory: only the parameters LEARN writes.
    struct LearnedValues
    {
        float element = 65.0f, clean = 40.0f, air = 50.0f, limit = 45.0f,
              output = 50.0f, pocket = 45.0f, vocal = 50.0f;
    };
    LearnedValues learnedValues;
    bool hasLearnedValues = false;

    // Meters
    std::atomic<float> inputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> outputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> limiterGrDb { 0.0f };
    std::atomic<float> glueGrDb { 0.0f };
    float limiterGrSmooth = 0.0f;
    float glueGrSmooth = 0.0f;

    // 8-band analysis bank (per instance, input copy)
    FilterChain analysisFilters[8];
    juce::AudioBuffer<float> analysisBuffer;
    std::atomic<float> spectrumBandDb[8] {};

    //==========================================================================
    // Learn state (audio thread, except the published readouts).
    FilterChain learnFilters[3];
    juce::AudioBuffer<float> learnBuffer;

    bool learnArmed = false;
    bool learnPrevParam = false;
    bool learnWasPlaying = true;

    double learnBandSum[3] {};
    double learnOverallSum = 0.0;
    double learnSignalSamples = 0.0;
    double learnSilenceSeconds = 0.0;

    std::atomic<int> learnStatus { 0 };
    std::atomic<float> learnMeasuredLufs { 0.0f };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };

    bool wasBypassed = false;
    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrownMeProcessor)
};
