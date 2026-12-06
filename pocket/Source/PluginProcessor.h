#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>

//==============================================================================
/**
    DGUTTA Gutta Pocket - the simple beat-pocket processor.

    Gutta Pocket sits on the BEAT bus. The beat runs through the main
    bus; the vocal feeds the external SIDECHAIN bus only and is never
    heard at the output. The chain carves a pocket in the beat wherever
    the vocal lives, so the voice sits in front. The DSP is Gutta
    Throne's proven engine, mapped onto the simple control set from
    the approved design (header / one meter / three knobs / three
    sliders - nothing else):

        sidechain analysis (4 bands + broadband envelopes)
        -> CARVE frequency duck (the beat split into the same 4
           bands, each dipped in proportion to the vocal's energy in
           that band; presence dips most; a silent sidechain carves
           exactly nothing) - voiced MUSICAL (fix round 1: ~5-7 dB
           steady presence dip at the defaults CARVE 45 / POCKET 72,
           ~10-12 dB at CARVE 100; the v1 deep voicing drowned the
           beat in LUNA) with round-6/8 smoothness discipline and
           round-12 breathing (the pocket opens back up between
           phrases)
        -> POCKET auto-level & ride (broadband duck keyed by the
           vocal + a slow level ride toward a steady beat level,
           capped +/-3 dB)
        -> GLUE soft-knee bus compression (<= 2:1) + gentle analog
           saturation
        -> SPACE / MIX mid/side widening (centre stays clear)
        -> DE-MUD / BODY peaking sculptor (350 Hz, centre = flat)
        -> AIR / PRESENCE high shelf (centre = flat)
        -> limiter (per-sample envelope limiter, ceiling -1.0 dBFS)
           -> hard clamp at -1 dBFS. NaN firewall in front of it.

    With POCKET / CARVE / GLUE at 0 and the sliders centred (SPACE at
    0) - and on BYPASS - the output is the input, bit for bit.

    LISTEN is Throne's LEARN under the design's name: press it, play
    the track (beat through the main bus, vocal on the sidechain) for
    ~3 s, and it sets POCKET / CARVE / GLUE itself, capped ABSOLUTE
    at +/-20 points from the values held when LISTEN was pressed.
    Learned values persist in the session state; the state restore
    sanitises them (Throne build-v2 F1 fix: finite-check + clamp, and
    stale LearnedValues children are stripped so poison can never
    re-save itself).
*/
class PocketProcessor final : public juce::AudioProcessor
{
public:
    PocketProcessor();
    ~PocketProcessor() override = default;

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
    // IIR / per-sample only (no lookahead, no FFT in the audio path):
    // ZERO latency, reported honestly.
    double getTailLengthSeconds() const override { return 2.5; }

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

    float getInputLevel (int channel) const noexcept;
    float getOutputLevel (int channel) const noexcept;

    // Deepest current carve (dB, >= 0: deepest band duck + broadband
    // duck) and GLUE gain reduction (dB, >= 0), for the editor/harness.
    float getCarveReductionDb() const noexcept
    {
        return carveReductionDb.load (std::memory_order_relaxed);
    }
    float getGainReductionDb() const noexcept
    {
        return gainReductionDb.load (std::memory_order_relaxed);
    }

    // Per-band duck (dB, >= 0) for the meter's amber carve curve:
    // band index 0..3 (centres 200 / 550 / 2500 / 7000 Hz), plus the
    // broadband duck that rides on top of every band.
    float getBandDuckDb (int band) const noexcept
    {
        if (band < 0 || band >= numBands) return 0.0f;
        return bandDuckDb[band].load (std::memory_order_relaxed);
    }
    float getBroadDuckDb() const noexcept
    {
        return broadDuckDb.load (std::memory_order_relaxed);
    }

    // Listen readouts. Status: 0 = idle, 1 = listening, 2 = applied,
    // 3 = stopped too short / nothing heard.
    int getLearnStatus() const noexcept { return learnStatus.load (std::memory_order_relaxed); }
    float getLearnMeasuredLufs() const noexcept { return learnMeasuredLufs.load (std::memory_order_relaxed); }
    float getLearnElapsedSeconds() const noexcept { return learnElapsedSeconds.load (std::memory_order_relaxed); }
    bool consumeLearnAutoFinalized() noexcept
    {
        return learnAutoFinalized.exchange (false, std::memory_order_relaxed);
    }

    // Live spectrum for the meter: 40 log-spaced bands, beat (main
    // input) and vocal (sidechain), dBFS -70..0.
    static constexpr int numSpecBands = 40;
    static float specCentreHz (int band) noexcept;
    float getBeatBandDb (int band) const noexcept;
    float getVocalBandDb (int band) const noexcept;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Fixed streaming-safe ceiling: -1.0 dBFS. Never above -1.
    static constexpr float ceilingDb = -1.0f;

    // The three LISTEN-set knob ids, in chain order.
    static constexpr const char* knobIds[3] = { "pocket", "carve", "glue" };

private:
    //==========================================================================
    using Filter = juce::dsp::IIR::Filter<float>;
    using FilterChain = juce::dsp::ProcessorDuplicator<Filter, juce::dsp::IIR::Coefficients<float>>;

    // Analysis / carve bands: 0 low (~100-300 Hz), 1 low-mid
    // (300 Hz-1 kHz), 2 presence (1-4 kHz), 3 air (4-10 kHz).
    static constexpr int numBands = 4;

    void updateAirShelf (float airPoints);
    void updateDemud (float demudPoints);

    // Spectrum analysis banks (beat + vocal), analysis only.
    void feedSpectrum (const juce::AudioBuffer<float>& buffer, int numChannels,
                       int numSamples, bool isVocal);

    struct BlockMeas
    {
        double scOverall = 0.0, mainOverall = 0.0;
        double scBand[numBands] {};
        double mainBand[numBands] {};
        double mainPeak = 0.0;
        double mainSide = 0.0, mainMid = 0.0;
    };
    void measureBlock (const juce::AudioBuffer<float>& mainBuf,
                       const juce::AudioBuffer<float>* scBuf, int numSamples,
                       BlockMeas& out);

    void updateLearn (const BlockMeas& meas, int numSamples);
    void finalizeLearn (bool applyResults);
    void resetLearnAccumulators();

    // LISTEN glide: learned values glide over 24 blocks (~0.5 s,
    // smoothstepped); a user grab mid-glide wins. Audio-thread only.
    struct LearnGlide { const char* id; float from01; float to01; float last01; };
    static constexpr int kLearnGlideSteps = 24;
    static constexpr int kMaxLearnGlides = 3;
    LearnGlide learnGlides[kMaxLearnGlides];
    int learnGlideCount = 0;
    int learnGlideStepsLeft = 0;
    void startLearnGlide (const char* id, float to01);
    void stepLearnGlide();
    void cancelLearnGlide();
    void turnLearnToggleOff();

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* pocketParam = nullptr;
    std::atomic<float>* carveParam = nullptr;
    std::atomic<float>* glueParam = nullptr;
    std::atomic<float>* airParam = nullptr;
    std::atomic<float>* demudParam = nullptr;
    std::atomic<float>* spaceParam = nullptr;
    std::atomic<float>* sidechainParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;

    // Carve band split on the beat (complementary LP splits at
    // 300 Hz / 1 kHz / 4 kHz: the four bands sum back to the input
    // when every band gain is unity).
    FilterChain splitLP300, splitLP1000, splitLP4000;

    // Sidechain analysis bandpass bank (200 / 550 / 2500 / 7000 Hz).
    FilterChain scFilters[numBands];

    // AIR shelf + DE-MUD peaking on the summed signal.
    FilterChain airShelfFilter, demudFilter;
    float lastAir = -999.0f, lastDemud = -999.0f;

    juce::AudioBuffer<float> bandLowBuffer, bandRest1Buffer, bandLowMidBuffer,
                             bandRest2Buffer, bandPresBuffer, bandAirBuffer;
    juce::AudioBuffer<float> mixBuffer;
    juce::AudioBuffer<float> scBandBuffer[numBands];
    juce::AudioBuffer<float> scratchBuffer;
    static constexpr int scratchSize = 8192;

    // Per-sample carve gain trajectories for the current chunk
    // (Throne fix round 6: per-sample gains, never block steps).
    juce::AudioBuffer<float> carveGainBuffer[numBands];
    juce::AudioBuffer<float> broadGainBuffer;

    float scEnv[numBands] {};
    float scBroadEnv = 0.0f;
    float carveGain[numBands] { 1.0f, 1.0f, 1.0f, 1.0f };
    float carveBroadGain = 1.0f;

    // Musical detector state (Throne round 6/8/12): dB-domain duck
    // smoothing with a 150 ms hold; round-12 breathing timers.
    float duckSmoothDb[numBands] {};
    int carveHold[numBands] {};
    float broadDuckSmoothDb = 0.0f;
    int broadHold = 0;
    int duckFallTime[numBands] {};
    int broadFallTime = 0;
    // Pocket breathing: ONE global gap state driven by the vocal's
    // overall level (see the broadband section of processBlock).
    // The detector norm's -46..-20 dB window keeps the duck target
    // high for ~350 ms after a phrase ends (the envelope needs that
    // long to fall through the window), so a confirmed gap bleeds
    // every TARGET toward zero at 40 ms and waives the gain holds
    // instead of waiting for the envelope. Snaps back the moment
    // the vocal returns.
    float gapBleedScale = 1.0f;
    int gapArmCount = 0;
    bool gapConfirmedNow = false;
    float gapEnvFast = 0.0f;

    // GLUE state: linked envelope + smoothed gain + makeup tracking.
    float glueEnv = 0.0f, glueGain = 1.0f, glueGrSmoothDb = 0.0f;

    // POCKET ride state: slow level follower, correction clamped
    // +/-3 dB and scaled by POCKET.
    static constexpr float rideTargetDb = -16.0f;
    float rideLevelDb = rideTargetDb;
    juce::SmoothedValue<float> rideGainSmooth;

    // Limiter state (stereo-linked, per-sample).
    float limiterEnvelope = 0.0f;
    float limiterGain = 1.0f;

    // Learned values (persisted in the session state).
    struct KnobSet
    {
        float v[3] { 72.0f, 45.0f, 60.0f };
        bool valid = false;
    };
    KnobSet learnedValues;
    bool hasLearnedValues = false;

    // Meters
    std::atomic<float> inputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> outputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> carveReductionDb { 0.0f };
    std::atomic<float> gainReductionDb { 0.0f };
    std::atomic<float> bandDuckDb[numBands] {};
    std::atomic<float> broadDuckDb { 0.0f };

    //==========================================================================
    // Learn state (audio thread, except the published readouts).
    FilterChain learnScFilters[numBands];
    FilterChain learnMainFilters[numBands];
    bool learnArmed = false;
    bool learnPrevParam = false;
    bool learnWasPlaying = true;

    double learnScBandSum[numBands] {};
    double learnMainBandSum[numBands] {};
    double learnScOverallSum = 0.0, learnMainOverallSum = 0.0;
    double learnMainPeakMax = 0.0;
    double learnMainSideSum = 0.0, learnMainMidSum = 0.0;
    float learnMainRmsMinDb = 1.0e9f, learnMainRmsMaxDb = -1.0e9f;
    double learnSignalSamples = 0.0;

    // Vocal-active gating (Throne fix round 1): the presence ratio
    // is measured only while the vocal is actually present.
    double learnScBandGateSum[numBands] {}, learnMainBandGateSum[numBands] {};
    double learnGateSamples = 0.0;
    double learnSlowLevelMs = 0.0;
    bool learnSlowPrimed = false;
    float learnBase[3] {};   // knob values when LISTEN was pressed

    std::atomic<int> learnStatus { 0 };
    std::atomic<float> learnMeasuredLufs { 0.0f };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };

    // Live spectrum state: 40-band IIR banks + smoothed levels.
    FilterChain specBeatFilters[numSpecBands];
    FilterChain specScFilters[numSpecBands];
    std::atomic<float> specBeatDb[numSpecBands] {};
    std::atomic<float> specVocalDb[numSpecBands] {};
    float specBeatSmooth[numSpecBands] {};
    float specVocalSmooth[numSpecBands] {};

    bool prepared = false;
    double learnSilenceSeconds = 0.0;
    bool wasBypassed = false;
    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PocketProcessor)
};
