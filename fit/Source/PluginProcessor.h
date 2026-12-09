#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <cmath>

//==============================================================================
/**
    DGUTTA Gutta Fit - an automatic EQ for a 2-track beat that makes
    room for the vocal.

    FIT sits on the beat bus. The vocal feeds the SIDECHAIN (the
    sidechain audio is never heard at the output - the output is the
    EQ'd beat only). Press the crown (LEARN): FIT listens to BOTH the
    beat (main input) and the vocal (sidechain) for ~3 s, works out
    where the vocal lives in the spectrum, and sets a complementary
    EQ on the beat - cutting the beat where the vocal is strong
    (masking zones), opening the top bands where a low or quiet
    vocal is genuinely present but buried (the buried branch,
    fix round 4 - the quick-fix law: LEARN makes the whole
    decision for ANY voice), a gentle fill where the beat has a
    hole and no vocal to protect, plus a level trim so the vocal
    sits at a good level against the beat.

    The EQ is four biquad bands: LOW (low shelf 120 Hz), LOW MID
    (peaking 400 Hz), PRESENCE (peaking 3000 Hz), AIR (high shelf
    9000 Hz). The band gains are user knobs; LEARN sets them. The
    FIT knob (0..100 %) scales the whole learned fit - bands and
    trim together - so FIT at 0 is flat and bit-transparent, FIT at
    100 is the full fit. There is no latency: biquads only, and when
    every effective gain is exactly zero the EQ is skipped outright,
    so the flat state passes the beat bit for bit.

    LEARN refuses what it cannot hear: if no vocal arrives on the
    sidechain (or no beat on the main input), the listen aborts at
    the 10 s timeout with a clear status and NOTHING is applied.
    LEARN moves are capped ABSOLUTE from the pre-LEARN baseline
    (bands +/-6 dB, trim +/-5 dB), the baseline re-anchors only when
    the knobs no longer hold the last LEARN result, so repeated
    presses refine inside one fixed window and can never stack
    (the family weld, blueprint section 3 clarification 2026-12-03).

    A-B: two full snapshots are kept; B is seeded from the LEARN
    result when one exists. BYPASS is bit-identical. No allocations
    on the audio thread, no shared state between instances.
*/
class FitProcessor final : public juce::AudioProcessor
{
public:
    FitProcessor();
    ~FitProcessor() override = default;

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

    // Analysis bands (display + LEARN), in band order.
    static constexpr int numBands = 4;
    static constexpr float bandCentreHz[numBands] = { 90.0f, 400.0f, 2800.0f, 10000.0f };
    static const char* bandName (int index) noexcept;

    // Display readouts (dBFS, smoothed; -90 = silence).
    float getBeatBandDb (int band) const noexcept
    { return beatBandDb[juce::jlimit (0, numBands - 1, band)].load (std::memory_order_relaxed); }
    float getVocalBandDb (int band) const noexcept
    { return vocalBandDb[juce::jlimit (0, numBands - 1, band)].load (std::memory_order_relaxed); }
    float getBeatLevelDb() const noexcept { return beatBroadDb.load (std::memory_order_relaxed); }
    float getVocalLevelDb() const noexcept { return vocalBroadDb.load (std::memory_order_relaxed); }
    float getOutputLevelDb() const noexcept { return outBroadDb.load (std::memory_order_relaxed); }
    float getInputLevel (int channel) const noexcept;
    float getOutputLevel (int channel) const noexcept;

    // Learn readouts. Status: 0 = idle, 1 = learning, 2 = applied
    // ("READY - LEARNED! FINISHED"), 3 = aborted. Abort reason:
    // 0 = none, 1 = no vocal heard, 2 = no beat heard.
    int getLearnStatus() const noexcept { return learnStatus.load (std::memory_order_relaxed); }
    int getLearnAbortReason() const noexcept { return learnAbortReason.load (std::memory_order_relaxed); }
    float getLearnVocalDb() const noexcept { return learnVocalDb.load (std::memory_order_relaxed); }
    float getLearnBeatDb() const noexcept { return learnBeatDb.load (std::memory_order_relaxed); }
    float getLearnElapsedSeconds() const noexcept { return learnElapsedSeconds.load (std::memory_order_relaxed); }
    bool consumeLearnAutoFinalized() noexcept
    {
        return learnAutoFinalized.exchange (false, std::memory_order_relaxed);
    }

    // Presets. applyPreset writes through the APVTS parameter route.
    static constexpr int numPresets = 5;
    static const char* presetName (int index) noexcept;
    void applyPreset (int index);
    int getCurrentPreset() const noexcept { return currentPreset; }

    // A-B compare.
    void toggleAB();
    bool isShowingB() const noexcept { return abShowingB; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // The parameters LEARN sets, and the full set A-B snapshots.
    // Fix round 2: LEARN also lands the FIT knob itself (it never
    // used to - the knob just sat wherever it was, usually pinned
    // at the 100 default). The learned FIT landing is capped at
    // kLearnFitCap so a learned fit always leaves headroom in the
    // user's hand; band/trim targets are compensated by
    // 100/landing so the effective carve is unchanged.
    static constexpr int numLearnKnobs = 6;
    static constexpr const char* learnKnobIds[numLearnKnobs] =
        { "low", "lowmid", "presence", "air", "fit", "trim" };
    // Absolute caps from the pre-LEARN baseline, in EFFECTIVE
    // (post-FIT) space (bands +/-6 dB, trim +/-5 dB - the
    // blueprint loudness cap; the FIT entry is unused).
    static constexpr float learnCap[numLearnKnobs] = { 6.0f, 6.0f, 6.0f, 6.0f, 100.0f, 5.0f };
    static constexpr float kLearnFitCap = 85.0f;

    // Fine spectrum for the graph (Pocket standard: 40 log-spaced
    // bands, 60 Hz - 16 kHz). Display only - LEARN keeps its own
    // 4-band analysis.
    static constexpr int numSpecBands = 40;
    static float specCentreHz (int band) noexcept
    {
        const float t = (float) juce::jlimit (0, numSpecBands - 1, band) / (float) (numSpecBands - 1);
        return 60.0f * std::pow (16000.0f / 60.0f, t);
    }
    float getSpecBeatDb (int band) const noexcept
    { return specBeatDb[juce::jlimit (0, numSpecBands - 1, band)].load (std::memory_order_relaxed); }
    float getSpecVocalDb (int band) const noexcept
    { return specVocalDb[juce::jlimit (0, numSpecBands - 1, band)].load (std::memory_order_relaxed); }
    static constexpr int numSnapshotParams = 6;
    static constexpr const char* snapshotIds[numSnapshotParams] =
        { "low", "lowmid", "presence", "air", "fit", "trim" };

private:
    //==========================================================================
    // One RBJ biquad, Direct Form I, float state. Coefficient makers
    // compute in double and normalise by a0.
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
        void reset() noexcept { x1 = x2 = y1 = y2 = 0.0f; }
        float process (float x) noexcept
        {
            const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
        static void lowShelf  (Biquad&, double sr, double fc, double slope, double gainDb);
        static void highShelf (Biquad&, double sr, double fc, double slope, double gainDb);
        static void peaking   (Biquad&, double sr, double fc, double q, double gainDb);
        static void bandpass  (Biquad&, double sr, double fc, double q);
    };

    // Analysis bank for one bus: one bandpass per band per channel.
    struct BandBank
    {
        // Two cascaded bandpass sections per band per channel:
        // one 2nd-order bandpass's skirt is only ~12 dB/oct, so a
        // loud neighbour band leaks into the reading and LEARN
        // carved bands the vocal never touched (suite run 3).
        // Cascading squares the skirt rejection.
        Biquad bp[numBands][2][2];
        void prepare (double sr);
        void reset();
        // Returns the selective (two-section) reading; wideOut
        // receives the one-section tap. The carve GATE uses the
        // selective reading (is the vocal really centred here?);
        // the carve MASK uses the wide tap (a fair energy
        // comparison across the region the EQ bell works on -
        // a narrow reading penalises the wider source).
        float process (int band, int ch, float x, float& wideOut)
        {
            wideOut = bp[band][ch][0].process (x);
            return bp[band][ch][1].process (wideOut);
        }
    };

    void updateLearnEdges();
    void finalizeLearn (bool applyResults);
    void resetLearnAccumulators();
    void captureLearnBaselineIfNeeded();
    void turnLearnToggleOff();

    // LEARN glide: learned values glide over ~0.5 s of programme
    // (smoothstepped); a user grab mid-glide wins. Audio-thread
    // only. The step count is derived from the block size at
    // finalize time (fix round 2): a fixed 24 blocks is 0.26 s at
    // 512-sample blocks but over 2 s at 4096-sample blocks, which
    // left the knobs visibly still travelling long after LEARN
    // had finished at large host buffer sizes.
    struct LearnGlide { const char* id; float from01; float to01; float last01; };
    static constexpr int kLearnGlideSteps = 24;
    LearnGlide learnGlides[numLearnKnobs];
    int learnGlideCount = 0;
    int learnGlideStepsLeft = 0;
    int learnGlideStepsTotal = kLearnGlideSteps;
    int lastBlockSize = 512;
    void startLearnGlide (const char* id, float to01);
    void stepLearnGlide();
    void cancelLearnGlide();

    void snapshotCurrent (float* dest) const;
    void applySnapshot (const float* src);
    static bool snapshotSane (const float* v) noexcept;

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* lowParam = nullptr;
    std::atomic<float>* lowmidParam = nullptr;
    std::atomic<float>* presenceParam = nullptr;
    std::atomic<float>* airParam = nullptr;
    std::atomic<float>* fitParam = nullptr;
    std::atomic<float>* trimParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;

    // EQ state: four bands per channel (max 2 channels processed),
    // coefficients interpolated per sample toward block targets.
    Biquad eqBand[numBands][2];
    float eqCur[numBands][5] {};   // b0 b1 b2 a1 a2 currently in use
    float eqLastGain[numBands] {}; // effective gains the targets were built from
    bool eqCoeffsValid = false;
    juce::SmoothedValue<float> trimGainSmooth;

    // Analysis banks (raw input taps: main = beat, sidechain = vocal).
    BandBank mainBank, scBank;

    // Fine spectrum bank for the graph: one bandpass per spec band
    // per channel (Pocket's recipe, Q 1.2).
    struct SpecBank
    {
        Biquad bp[numSpecBands][2];
        void prepare (double sr)
        {
            for (int band = 0; band < numSpecBands; ++band)
                for (int ch = 0; ch < 2; ++ch)
                {
                    const double fc = juce::jmin ((double) specCentreHz (band), sr * 0.45);
                    Biquad::bandpass (bp[band][ch], sr, fc, 1.2);
                    bp[band][ch].reset();
                }
        }
        void reset()
        {
            for (int band = 0; band < numSpecBands; ++band)
                for (int ch = 0; ch < 2; ++ch)
                    bp[band][ch].reset();
        }
        float process (int band, int ch, float x) { return bp[band][ch].process (x); }
    };
    SpecBank specMain, specSc;

    // Display metering (smoothed per block, time-based ballistics;
    // the vocal readouts hold through phrase gaps - fix round 2).
    std::atomic<float> beatBandDb[numBands] {};
    std::atomic<float> vocalBandDb[numBands] {};
    std::atomic<float> beatBroadDb { -90.0f };
    std::atomic<float> vocalBroadDb { -90.0f };
    std::atomic<float> outBroadDb { -90.0f };
    std::atomic<float> specBeatDb[numSpecBands] {};
    std::atomic<float> specVocalDb[numSpecBands] {};
    std::atomic<float> inputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> outputLevel[2] { 0.0f, 0.0f };
    float dispBeatBand[numBands];
    float dispVocalBand[numBands];
    float dispSpecBeat[numSpecBands];
    float dispSpecVocal[numSpecBands];
    float dispBeatBroad = -90.0f, dispVocalBroad = -90.0f, dispOutBroad = -90.0f;
    double vocalHoldSec = 0.0;   // time since the sidechain last sounded

    // Preset + A-B state (persisted, sanitised on restore).
    int currentPreset = 0;
    bool abShowingB = false;
    bool abInitialised = false;
    float abSlotA[numSnapshotParams] {};
    float abSlotB[numSnapshotParams] {};

    // Learned values + the fixed pre-LEARN baseline (persisted).
    float learnedValues[numLearnKnobs] {};
    float learnBaseline[numLearnKnobs] {};
    bool hasLearnedValues = false;
    bool hasLearnBaseline = false;

    // Learn accumulation (audio thread).
    bool learnArmed = false;
    bool learnPrevParam = false;
    double learnBandSumMain[numBands] {};
    double learnBandSumSc[numBands] {};
    double learnBandWideMain[numBands] {};
    double learnBandWideSc[numBands] {};
    double learnBroadMain = 0.0, learnBroadSc = 0.0;
    double learnSampleCount = 0.0;   // per-channel samples
    int learnMainCh = 2, learnScCh = 0;
    double learnElapsed = 0.0;
    double learnVocalHeardSec = 0.0, learnBeatHeardSec = 0.0;
    float learnBaseAtPress[numLearnKnobs] {};

    std::atomic<int> learnStatus { 0 };
    std::atomic<int> learnAbortReason { 0 };
    std::atomic<float> learnVocalDb { -90.0f };
    std::atomic<float> learnBeatDb { -90.0f };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };

    bool prepared = false;
    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FitProcessor)
};
