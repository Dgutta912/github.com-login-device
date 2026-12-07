#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>

//==============================================================================
/**
    DGUTTA Gutta Throne - the beat-pocket processor.

    Built on the Gutta house chassis: same LEARN standard (processor-side
    glide with user-grab-wins, absolute +/-20 caps from the pre-LEARN
    baseline), GUTTA family presets, A-B compare with the snapshot
    seeded on editor open, learned-state persistence in the session
    state, chain-safety rules (no audio-thread allocations, no shared
    state between instances, true latency reporting).

    Throne lives on the BEAT bus. The beat runs through the main bus;
    the vocal feeds the external SIDECHAIN bus only and is never heard
    at the output. The chain carves a pocket in the beat wherever the
    vocal lives, so the voice sits in front:

        sidechain analysis (4 bands + broadband envelopes)
        -> POCKET dynamic carve (the beat split into the same 4 bands,
           each dipped in proportion to the vocal's energy in that
           band; presence dips most; a silent sidechain carves
           exactly nothing)
        -> KNOCK dynamic low-band emphasis keyed by the beat's own
           low-end transients (restores the punch the carve can eat)
        -> GLUE gentle feed-forward soft-knee bus compression (<= 2:1)
        -> SPACE mid/side widening (sides open, centre stays clear)
        -> AIR high-shelf presence lift
        -> RIDE slow broadband gain riding toward a steady level
           (capped +/-3 dB)
        -> limiter (per-sample envelope limiter, ceiling -1.0 dBFS)
           -> hard clamp at -1 dBFS. NaN firewall in front of it.

    With every knob at 0 - and on BYPASS - the output is the input,
    bit for bit (the house dry standard).

    LEARN is the crown on top of the face: press it, play the song
    (beat through the main bus, vocal on the sidechain) for ~3 s,
    and it sets POCKET / KNOCK / GLUE / SPACE / AIR / RIDE itself
    from the measured vocal-vs-beat balance. Learned values persist
    in the session state.
*/
class ThroneProcessor final : public juce::AudioProcessor
{
public:
    ThroneProcessor();
    ~ThroneProcessor() override = default;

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
    // The chain is IIR / per-sample only (no lookahead, no FFT in the
    // audio path), so it reports ZERO latency honestly - the true
    // latency, per the blueprint. Tail: the limiter release and the
    // followers ring briefly after the input stops; 2.5 s matches
    // the house standard.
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

    // Metering data for the editor (linear peak amplitudes, main bus).
    float getInputLevel (int channel) const noexcept;
    float getOutputLevel (int channel) const noexcept;

    // Deepest current POCKET carve depth (dB, >= 0) and GLUE gain
    // reduction (dB, >= 0), for the editor / harness.
    float getCarveReductionDb() const noexcept
    {
        return carveReductionDb.load (std::memory_order_relaxed);
    }
    float getGainReductionDb() const noexcept
    {
        return gainReductionDb.load (std::memory_order_relaxed);
    }

    // Learn readouts for the editor (house contract). Status:
    // 0 = idle, 1 = learning, 2 = applied, 3 = stopped too short /
    // nothing heard.
    int getLearnStatus() const noexcept { return learnStatus.load (std::memory_order_relaxed); }
    float getLearnMeasuredLufs() const noexcept { return learnMeasuredLufs.load (std::memory_order_relaxed); }
    float getLearnElapsedSeconds() const noexcept { return learnElapsedSeconds.load (std::memory_order_relaxed); }

    // True (once) when a learn pass finalized itself because the host
    // transport stopped; the editor uses it to switch the toggle back off.
    bool consumeLearnAutoFinalized() noexcept
    {
        return learnAutoFinalized.exchange (false, std::memory_order_relaxed);
    }

    // Live spectrum band level (dBFS, -70..0) for the editor's EQ
    // analyzer, from this instance's own IIR analysis bank on a copy
    // of the main (beat) input.
    float getSpectrumBandDb (int band) const noexcept;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Throne's own presets ("GUTTA Coronation" 0, "GUTTA Heavy Crown" 1,
    // "GUTTA Velvet Throne" 2, "GUTTA War Ready" 3, "GUTTA Still
    // Reignin'" 4) - each a full POCKET / KNOCK / GLUE / SPACE / AIR /
    // RIDE snapshot, written straight into the APVTS with
    // setValueNotifyingHost so the knobs visibly move and the values
    // save with the session.
    void applyPreset (int index);

    // A-B compare (house pattern): applyAB (1) snapshots ALL knob
    // params, then applies the pro sound - the stored LEARN values if
    // a pass has landed, else the current preset's values via
    // applyPreset. applyAB (0) restores the snapshot exactly. The
    // snapshot is runtime-only; the stored LEARN values persist.
    void applyAB (int index);

    // Called by the editor on open (Element round-2 lesson): a
    // restored session can carry ab = 1 (B lit) with NO valid A
    // snapshot (the snapshot is runtime-only), so the first click on
    // A would flip lights only. This seeds A from the current knob
    // values, then - if B is the lit side - applies the B side for
    // real, so from the first click onward both sides exist and
    // switching is audible and visible. No-op when a snapshot
    // already exists (normal in-session flow).
    void reconcileABOnOpen();

    // Fixed streaming-safe ceiling: -1.0 dBFS. Never above -1 (standing rule).
    static constexpr float ceilingDb = -1.0f;

    // The six knob parameter ids, in chain order.
    static constexpr const char* knobIds[6] = { "pocket", "knock", "glue",
                                                "space", "air", "ride" };

private:
    //==========================================================================
    using Filter = juce::dsp::IIR::Filter<float>;
    using FilterChain = juce::dsp::ProcessorDuplicator<Filter, juce::dsp::IIR::Coefficients<float>>;

    // Analysis / carve bands: 0 low (~100-300 Hz), 1 low-mid
    // (300 Hz-1 kHz), 2 presence (1-4 kHz), 3 air (4-10 kHz).
    static constexpr int numBands = 4;

    // AIR shelf coefficients from the current knob value.
    void updateAirShelf (float airPoints);

    // Live spectrum: 8-band IIR analysis bank on a copy of the input.
    void feedSpectrum (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples);

    // Per-block measurements feeding LEARN (mean-square values).
    struct BlockMeas
    {
        double scOverall = 0.0, mainOverall = 0.0;
        double scBand[numBands] {};
        double mainBand[numBands] {};
        double mainPeak = 0.0;      // linear peak of the block
        double mainSide = 0.0, mainMid = 0.0;   // M/S mean-square
    };
    void measureBlock (const juce::AudioBuffer<float>& mainBuf,
                       const juce::AudioBuffer<float>* scBuf, int numSamples,
                       BlockMeas& out);

    // Learn: accumulation over the pass, and the finalization that
    // writes the measured result into the real params, capped at
    // +/-20 points from the baseline snapshotted when LEARN was
    // pressed (absolute caps - repeated presses never stack past
    // the cap measured from each press).
    void updateLearn (const BlockMeas& meas, int numSamples);
    void finalizeLearn (bool applyResults);
    void resetLearnAccumulators();

    // LEARN glide (house pattern): learned values glide from the old
    // knob position to the new one over 24 blocks (~0.5 s,
    // smoothstepped) so the knobs turn in front of the user. If the
    // user grabs a knob mid-glide, their move wins and that knob
    // stops gliding. Audio-thread only.
    struct LearnGlide { const char* id; float from01; float to01; float last01; };
    static constexpr int kLearnGlideSteps = 24;
    static constexpr int kMaxLearnGlides = 6;
    LearnGlide learnGlides[kMaxLearnGlides];
    int learnGlideCount = 0;
    int learnGlideStepsLeft = 0;
    void startLearnGlide (const char* id, float to01);
    void stepLearnGlide();
    void cancelLearnGlide();

    // Switches the LEARN toggle itself off in the host when a pass
    // ends (house pattern - keeps the crown honest with the editor
    // closed).
    void turnLearnToggleOff();

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* pocketParam = nullptr;
    std::atomic<float>* knockParam = nullptr;
    std::atomic<float>* glueParam = nullptr;
    std::atomic<float>* spaceParam = nullptr;
    std::atomic<float>* airParam = nullptr;
    std::atomic<float>* rideParam = nullptr;
    std::atomic<float>* presetParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;

    // Carve band split on the beat (complementary LP splits at
    // 300 Hz / 1 kHz / 4 kHz: the four bands sum back to the input
    // when every band gain is unity).
    FilterChain splitLP300;        // lowpass 300 Hz  -> low band
    FilterChain splitLP1000;       // lowpass 1 kHz on (x - low) -> low-mid
    FilterChain splitLP4000;       // lowpass 4 kHz on the rest -> presence

    // Sidechain analysis bandpass bank (200 / 550 / 2500 / 7000 Hz).
    FilterChain scFilters[numBands];

    // AIR high shelf on the summed signal.
    FilterChain airShelfFilter;
    float lastAir = -999.0f;

    // Band / mix scratch buffers (prepared, chunk-free).
    juce::AudioBuffer<float> bandLowBuffer, bandRest1Buffer, bandLowMidBuffer,
                             bandRest2Buffer, bandPresBuffer, bandAirBuffer;
    juce::AudioBuffer<float> mixBuffer;
    juce::AudioBuffer<float> scBandBuffer[numBands];
    juce::AudioBuffer<float> scratchBuffer;
    static constexpr int scratchSize = 8192;

    // Per-sample carve gain trajectories for the current chunk
    // (fix round 6): the analysis pass writes the gain for EVERY
    // sample here and the wet pass applies them sample by sample.
    // Before round 6 the wet pass applied the single end-of-block
    // gain to the whole block, so every detector move landed as one
    // hard step at a block boundary - the "cutting out" gulp.
    juce::AudioBuffer<float> carveGainBuffer[numBands];
    juce::AudioBuffer<float> broadGainBuffer;

    // Sidechain envelope state (linear), per band + broadband, and
    // the smoothed carve gains (linear, 1.0 = no carve).
    float scEnv[numBands] {};
    float scEnvPeak[numBands] {};   // round 12: slow-decay envelope peaks (gap reference for the breathing stages)
    float normSmooth[numBands] {};  // round 12: one-poled detector norms (flutter absorption)
    float scBroadEnv = 0.0f;
    float scBroadEnvPeak = 0.0f;
    float broadNormSmooth = 0.0f;
    int silenceTime = 0;            // round 12: consecutive near-silent raw-sidechain samples
    float gapFade = 1.0f;           // round 12: confirmed-silence duck-target fade (1 = carve armed)
    float carveGain[numBands] { 1.0f, 1.0f, 1.0f, 1.0f };
    float carveBroadGain = 1.0f;

    // Musical detector state (fix round 6): the duck target is
    // smoothed in the dB domain and HELD through syllable nulls and
    // stop closures, so the pocket holds steady while the vocal is
    // present and breathes out smoothly in the gaps. The raw law is
    // unchanged, so the steady-state depth (pockettest) is unchanged.
    float duckSmoothDb[numBands] {};
    int carveHold[numBands] {};
    float broadDuckSmoothDb = 0.0f;
    int broadHold = 0;

    // Round 12 breathing: continuous-fall timers for the duck
    // smoothers. A fall sustained past ~100 ms is a real phrase gap,
    // not a syllable null, so the release accelerates and the pocket
    // audibly opens back up between phrases; short in-phrase falls
    // keep the proven round-8 release, so in-phrase smoothness is
    // untouched.
    int duckFallTime[numBands] {};
    int broadFallTime = 0;

    // KNOCK state: fast/slow envelopes on the beat's low band and
    // the smoothed boost gain.
    float knockFast = 0.0f, knockSlow = 0.0f, knockGain = 1.0f;

    // GLUE state: linked envelope + smoothed gain.
    float glueEnv = 0.0f, glueGain = 1.0f, glueGrSmoothDb = 0.0f;

    // RIDE state: slow level follower toward a steady beat level,
    // correction clamped +/-3 dB and scaled by RIDE (blueprint
    // loudness-cap pattern), smoothed so it can never pump.
    static constexpr float rideTargetDb = -16.0f;
    float rideLevelDb = rideTargetDb;
    juce::SmoothedValue<float> rideGainSmooth;

    // Limiter state (stereo-linked, per-sample - house pattern).
    float limiterEnvelope = 0.0f;
    float limiterGain = 1.0f;

    //==========================================================================
    // A-B snapshot (runtime-only) + learned values. learnedValues is
    // the signature the last landed LEARN pass wrote, PERSISTED in
    // the session state ("LearnedValues" child) so the A-B B-side
    // still recalls the learned sound after a reload.
    struct KnobSet
    {
        float v[6] { 55.0f, 45.0f, 40.0f, 45.0f, 50.0f, 40.0f };
        bool valid = false;
    };
    KnobSet abSnapshot;
    KnobSet learnedValues;
    bool hasLearnedValues = false;

    // Meters
    std::atomic<float> inputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> outputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> carveReductionDb { 0.0f };
    std::atomic<float> gainReductionDb { 0.0f };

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

    // Fix round 1 (his LUNA verdict): the POCKET ratio is measured
    // ONLY while the vocal is actually present (block sidechain RMS
    // above -45 dBFS) - the whole-pass average let phrase gaps drag
    // the vocal's presence down and pin POCKET at its clamp.
    double learnScBandGateSum[4] {}, learnMainBandGateSum[4] {};
    double learnGateSamples = 0.0;
    // RIDE's spread comes from a slow (300 ms) level follower's
    // min/max, not per-block RMS min/max - at 128-sample blocks the
    // block min/max measures transient gaps, not level wander, and
    // slammed RIDE to its cap on every pass.
    double learnSlowLevelMs = 0.0;
    bool learnSlowPrimed = false;
    float learnBase[6] {};   // knob values when LEARN was pressed (the cap anchor)

    std::atomic<int> learnStatus { 0 };
    std::atomic<float> learnMeasuredLufs { 0.0f };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };

    // Live spectrum state, per instance: 8-band IIR bank + smoothed levels.
    FilterChain spectrumFilters[8];
    std::atomic<float> spectrumBandDb[8] {};
    float spectrumSmooth[8] {};
    // Set at the end of prepareToPlay; processBlock is a safe no-op
    // until then (a host may call process before prepare on scan /
    // flush paths, and the scratch buffers are empty until sized).
    bool prepared = false;

    double learnSilenceSeconds = 0.0;
    bool wasBypassed = false;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThroneProcessor)
};
