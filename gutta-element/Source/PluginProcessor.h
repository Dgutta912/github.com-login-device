#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>

//==============================================================================
/**
    DGUTTA Gutta Element - mix-bus / master-bus character processor.

    Modelled on the FUNCTION of a well-known one-knob mix-bus chain
    (researched from published reviews and third-party measurements of
    Cradle's The God Particle - see SPEC.md). All DSP here is original
    code written for DGUTTA912; no proprietary code, curves or graphics
    were copied. The measured behaviour that inspired the defaults is
    documented in SPEC.md, including where Gutta Element deliberately
    differs.

    Chain (stereo only):
        Input trim (target-zone metering)
        -> Soft clip            (tanh, threshold ~-1 dBFS - Run #48:
                                 hot inputs ease into the sweet spot
                                 instead of hitting the chain square)
        -> 3-band pre-EQ        (LOW / MID / HIGH, +/-6 dB each)
        -> Character curve      (fixed broad EQ, depth scaled by ELEMENT)
        -> 3-band multiband compression
                                (Linkwitz-Riley crossovers ~500 Hz / ~10 kHz,
                                 per-band gain-reduction meters, DYNAMICS toggle)
        -> Harmonic saturation + high-band excitation (grows with ELEMENT)
        -> Stereo widening concentrated in the high band (grows with ELEMENT)
        -> Adaptive limiter     (drive = LIMITER knob, ceiling -1.0 dBFS)
        -> Character tilt       (Run #48: CHARACTER knob, gentle low/high
                                 tilt EQ, 50 = exactly flat, downstream of
                                 the limiter - never touches another knob)
        -> Gain Ride            (Run #48: RIDE knob, slow envelope follower
                                 toward -14 dBFS RMS, max +/-3 dB, smoothed)
        -> Output trim          (final -1.0 dBFS safety clamp)

    Voice memory (BLUEPRINT §3, Run #48): LEARN does not start from
    scratch every pass. The values a landed pass writes are stored as
    the voice's signature (learnedValues, persisted in the session
    state - see getStateInformation) and the next pass REFINES from
    them: each new measurement is blended 50/50 with the stored values,
    so every LEARN pass gets closer to that voice's signature sound.
    It works for ANY voice, any singer/rapper, any mic - the memory
    holds what was measured, never a baked-in voice or key.

    ELEMENT (the Amount macro) is 0-200%, default 100%. It is a true
    macro, not a wet/dry mix: at 0% the character curve is flat, the
    multiband depth, saturation and widening all fall to zero and the
    processing is effectively out; toward 200% every stage scales up
    together.

    Deliberate differences from the reference design (see SPEC.md):
      - Limiter ceiling is -1.0 dBFS (Gutta's standing rule), not 0 dB.
      - The character curve's top end is only gently rolled off, so the
        top stays open and clear instead of dark.
      - No 21-22 kHz bandwidth ceiling: the top end is never band-limited.
*/
class GuttaElementProcessor final : public juce::AudioProcessor
{
public:
    GuttaElementProcessor();
    ~GuttaElementProcessor() override = default;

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

    // Metering data for the editor (linear amplitudes, GR in positive dB).
    float getInputLevel (int channel) const noexcept;
    float getOutputLevel (int channel) const noexcept;
    float getBandGainReductionDb (int band) const noexcept;
    float getLimiterGainReductionDb() const noexcept { return limiterGrDb.load (std::memory_order_relaxed); }

    // Learn readouts for the editor (same contract as Gutta Radio Ready's
    // LEARN TRACK). Status: 0 = idle, 1 = learning, 2 = applied
    // ("LEARN SET"), 3 = stopped too short / nothing heard.
    int getLearnStatus() const noexcept { return learnStatus.load (std::memory_order_relaxed); }
    float getLearnMeasuredLufs() const noexcept { return learnMeasuredLufs.load (std::memory_order_relaxed); }
    float getLearnElapsedSeconds() const noexcept { return learnElapsedSeconds.load (std::memory_order_relaxed); }

    // True (once) when a learn pass finalized itself because the host
    // transport stopped; the editor uses it to switch the toggle back off.
    bool consumeLearnAutoFinalized() noexcept
    {
        return learnAutoFinalized.exchange (false, std::memory_order_relaxed);
    }

    // Run #45: live spectrum band level (dBFS, -70..0) for the editor's
    // animated EQ bars. Reads this instance's own FFT state - the old
    // extern guttaElementSpectrumDb() bridge (shared across instances)
    // is gone.
    float getSpectrumBandDb (int band) const noexcept;

    // House loudness standard the Learn pass aims at (ceiling stays -1).
    static constexpr float learnTargetLufs = -14.0f;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Run #47: GUTTA presets ("GUTTA Sweet Spot" 0, "GUTTA Trap King" 1,
    // "GUTTA Pimp Talk" 2, "The King Is Back" 3, "GUTTA I'm Still Here" 4).
    // applyPreset cancels any LEARN glide in flight, then writes every
    // preset knob value straight into the APVTS with setValueNotifyingHost
    // (convertTo0to1, the same mechanism finalizeLearn uses), so the knobs
    // visibly move, the change saves with the session, and the values
    // stick. It sets the knobs directly rather than gliding them: the
    // presets touch 8 parameters, more than the 6-slot LEARN glide holds.
    // LEARN still works afterwards - a later finalizeLearn writes its
    // learned values over the preset, exactly as before.
    // Run #48: presets also write the two "sauce" knobs to their defaults
    // (ride 25%, character 50) UNLESS the user has explicitly set them
    // (dragged the knob in the editor - see markRideUserSet /
    // markCharacterUserSet). A preset never overrides a knob the user
    // has deliberately placed.
    void applyPreset (int index);

    // Run #48: A-B compare ("the sauce", family standard). applyAB (1)
    // snapshots ALL current knob values, then applies the pro sound -
    // the stored LEARN target values (voice memory) if a pass has
    // landed, else the current preset's values via applyPreset.
    // applyAB (0) restores the snapshot exactly. `ab` itself persists
    // in the APVTS; the snapshot is runtime-only and does not survive
    // reload (documented - after a reload, switching to A with no
    // snapshot taken this session leaves the knobs as they are). The
    // stored LEARN values DO survive reload - they are persisted in
    // the session state (see getStateInformation) - so B still recalls
    // the learned sound after a reload.
    void applyAB (int index);

    // Run #48: the editor calls these when the user DRAGS the RIDE /
    // CHARACTER knob (onDragStart - programmatic moves, presets and
    // LEARN never set them). Once set, applyPreset leaves that knob
    // alone instead of writing its default. Runtime-only, not persisted.
    void markRideUserSet() noexcept { rideUserSet.store (true, std::memory_order_relaxed); }
    void markCharacterUserSet() noexcept { characterUserSet.store (true, std::memory_order_relaxed); }

    // Fixed streaming-safe ceiling: -1.0 dBFS. Never above -1 (standing rule).
    static constexpr float ceilingDb = -1.0f;

    // Multiband crossovers (Hz), from published reviewer metering.
    static constexpr float crossoverLowHz = 500.0f;
    static constexpr float crossoverHighHz = 10000.0f;

private:
    //==========================================================================
    using Filter = juce::dsp::IIR::Filter<float>;
    using FilterChain = juce::dsp::ProcessorDuplicator<Filter, juce::dsp::IIR::Coefficients<float>>;
    using LRFilter = juce::dsp::LinkwitzRileyFilter<float>;

    void updateEqFilters (float lowDb, float midDb, float highDb, float amount01);

    // Run #48: CHARACTER tilt EQ (downstream of the limiter, before the
    // output trim). Mapping is exact and documented in the .cpp: 50 is
    // perfectly flat (0 dB both shelves); 0 is +2 dB low / -2 dB high
    // (warm, close, intimate); 100 is the mirror (-2 dB low / +2 dB
    // high - open, bright, big stage); linear in between.
    void updateCharacterTilt (float character);

    // Live spectrum (Run #42, per instance since Run #45): feeds the
    // EQ panel's animated bars from the real input signal. Copies the
    // input into a FIFO, runs a 1024-point FFT when it fills, and
    // publishes 8 smoothed band levels. Analysis only - no latency,
    // no audio change.
    void feedSpectrum (const juce::AudioBuffer<float>& buffer, int numChannels);
    void runSpectrumFft();

    // Learn: accumulation over the (trimmed) input while armed, and the
    // finalization that writes the measured starting point into the real
    // parameters (ELEMENT / LOW / MID / HIGH / LIMITER).
    void updateLearn (double overallBlockMs, const double bandBlockMs[3], int numSamples);
    void finalizeLearn (bool applyResults);

    // Run #46 LEARN glide: finalizeLearn used to jump every knob to its
    // learned value in one block, so the knobs never visibly turned and
    // the numbers never counted. Learned values now glide from the old
    // knob position to the new one over 24 blocks (~0.5 s, smoothstepped)
    // so the jeweled knobs turn and the gold numbers count up in front
    // of the user. If the user grabs a knob mid-glide, their move wins
    // and that knob stops gliding. A new LEARN pass or a re-prepare
    // cancels any glide in flight. Audio-thread only.
    struct LearnGlide { const char* id; float from01; float to01; float last01; };
    static constexpr int kLearnGlideSteps = 24;
    LearnGlide learnGlides[6];
    int learnGlideCount = 0;
    int learnGlideStepsLeft = 0;
    void startLearnGlide (const char* id, float to01);
    void stepLearnGlide();
    void cancelLearnGlide();
    void resetLearnAccumulators();

    // Run #45: switches the LEARN toggle itself off in the host when a
    // pass ends (landed or too short). The editor timer only runs while
    // the window is open; doing it here keeps the crown honest even if
    // LEARN auto-finalized with the window closed. Same
    // setValueNotifyingHost mechanism finalizeLearn already uses for
    // the knobs, called once per pass, never per block.
    void turnLearnToggleOff();

    // One stereo-linked feed-forward band compressor, per-sample.
    struct BandCompressor
    {
        float thresholdDb = -18.0f;
        float ratio = 2.5f;
        float attackCoef = 0.0f;   // envelope, per sample
        float releaseCoef = 0.0f;
        float gainAttackCoef = 0.0f;
        float gainReleaseCoef = 0.0f;
        float envelope = 0.0f;
        float gain = 1.0f;

        void prepare (double sampleRate, float attackMs, float releaseMs,
                      float gainAttackMs, float gainReleaseMs);
        void reset();
        // Processes one stereo sample pair in place; returns GR in dB (>= 0).
        float process (float& left, float& right);
    };

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* inputGainParam = nullptr;
    std::atomic<float>* elementParam = nullptr;
    std::atomic<float>* lowEqParam = nullptr;
    std::atomic<float>* midEqParam = nullptr;
    std::atomic<float>* highEqParam = nullptr;
    std::atomic<float>* limiterParam = nullptr;
    std::atomic<float>* dynamicsParam = nullptr;
    std::atomic<float>* outputGainParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* rideParam = nullptr;      // Run #48
    std::atomic<float>* characterParam = nullptr; // Run #48

    // Pre-EQ + character curve stages (block-based IIR)
    FilterChain lowShelfFilter;     // user LOW  (low shelf, 120 Hz)
    FilterChain midPeakFilter;      // user MID  (peak, 800 Hz)
    FilterChain highShelfFilter;    // user HIGH (high shelf, 8 kHz)
    FilterChain charLowFilter;      // character low boost (shelf, 100 Hz)
    FilterChain charMidFilter;      // character mid rise (wide peak, 650 Hz)
    FilterChain charHighFilter;     // character gentle top roll-off (shelf, 13 kHz)
    FilterChain charTiltLowFilter;  // Run #48: CHARACTER tilt, low shelf 200 Hz
    FilterChain charTiltHighFilter; // Run #48: CHARACTER tilt, high shelf 6 kHz

    // Multiband crossovers: one Linkwitz-Riley filter per channel per
    // split, using its dual-output processSample (complementary low/high
    // pair from a single state, so the bands sum back to the input).
    LRFilter crossSplitLow[2];      // 500 Hz split  -> low band + rest
    LRFilter crossSplitHigh[2];     // 10 kHz split  -> mid band + high band
    BandCompressor bandComp[3];     // low / mid / high

    // High-band widening extractor (10 kHz high-pass per channel)
    LRFilter widthHighPass[2];

    // Limiter state (stereo-linked, per-sample)
    float limiterEnvelope = 0.0f;
    float limiterGain = 1.0f;

    // Smoothed gains (linear)
    juce::SmoothedValue<float> inputGainSmooth;
    juce::SmoothedValue<float> outputGainSmooth;
    juce::SmoothedValue<float> limiterDriveSmooth;
    float saturationDriveSmooth = 1.0f;
    float widthSmooth = 1.0f;

    // Cached EQ values so coefficients only update on change
    float lastLowDb = 999.0f, lastMidDb = 999.0f, lastHighDb = 999.0f;
    float lastAmount01 = -1.0f;
    float lastCharacter = -1.0f; // Run #48: force tilt update on first block

    // Run #48: Gain Ride state (see processBlock). rideLevelDb is the
    // slow envelope follower's level estimate (dBFS RMS); the target is
    // the -14 dBFS house standard (rideTargetDb). rideGainSmooth eases
    // the correction gain itself so the ride can never pump or zipper.
    static constexpr float rideTargetDb = -14.0f;
    float rideLevelDb = rideTargetDb;
    juce::SmoothedValue<float> rideGainSmooth;

    // Run #48: A-B snapshot (runtime-only, see applyAB) + voice memory.
    // learnedValues is the voice's signature: the values the last landed
    // LEARN pass wrote. It is PERSISTED in the session state (see
    // getStateInformation / setStateInformation, "LearnedValues" child)
    // so the memory survives reload, and the A-B B-side still recalls
    // the learned sound after a reload. It holds what was MEASURED -
    // never a baked-in voice, key or mic - so it works for ANY voice.
    struct ABSnapshot
    {
        float inputGain = 0.0f, element = 100.0f, lowEq = 0.0f, midEq = 0.0f,
              highEq = 0.0f, limiter = 5.0f, outputGain = 0.0f, ride = 25.0f,
              character = 50.0f;
        bool dynamics = true;
        bool valid = false;
    };
    ABSnapshot abSnapshot;

    struct LearnedValues { float element = 100.0f, lowEq = 0.0f, midEq = 0.0f,
                            highEq = 0.0f, limiter = 5.0f; };
    LearnedValues learnedValues;
    bool hasLearnedValues = false;

    // Run #48: set only by a real user drag of the knob (see
    // markRideUserSet / markCharacterUserSet). Presets and LEARN
    // never set these flags.
    std::atomic<bool> rideUserSet { false };
    std::atomic<bool> characterUserSet { false };

    // Meters
    std::atomic<float> inputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> outputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> bandGrDb[3] { 0.0f, 0.0f, 0.0f };
    std::atomic<float> limiterGrDb { 0.0f };
    float bandGrSmooth[3] { 0.0f, 0.0f, 0.0f };
    float limiterGrSmooth = 0.0f;

    //==========================================================================
    // Learn state (audio thread, except the published readouts).
    //
    // A small 3-band analysis (low < 500 Hz, broad mid, high > 10 kHz -
    // the same splits as the multiband chain) runs over a copy of the
    // trimmed input. While Learn is armed, per-block energies accumulate
    // (signal blocks only, so gaps between songs do not drag the
    // measurement). When the pass ends, finalizeLearn converts the
    // whole-pass loudness and band balance into new values for the real
    // parameters, so a learned setting is just the knobs themselves -
    // it saves with the session and rides along in presets for free.
    FilterChain learnFilters[3];
    juce::AudioBuffer<float> learnBuffer;   // scratch copy of the input

    bool learnArmed = false;
    bool learnPrevParam = false;
    bool learnWasPlaying = true;

    double learnBandSum[3] {};
    double learnOverallSum = 0.0;
    double learnSignalSamples = 0.0;

    std::atomic<int> learnStatus { 0 };
    std::atomic<float> learnMeasuredLufs { 0.0f };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };

    // Run #45: live spectrum state, per instance. Until Run #44 this
    // lived as file-scope statics in PluginProcessor.cpp (the header
    // was not in the upload set), so two Element instances in one
    // session - a chain, or two tracks - shared one FFT/FIFO and one
    // LEARN silence timer and corrupted each other's EQ bars and LEARN
    // timing. The header is in the Run #45 upload set now, so the
    // state lives here, one copy per instance.
    juce::dsp::FFT spectrumFft { 10 };
    float spectrumFifo[1024] {};
    int spectrumFifoPos = 0;
    float spectrumFftData[2048] {};
    std::atomic<float> spectrumBandDb[8] {};
    double learnSilenceSeconds = 0.0; // was a function-local static in updateLearn
    bool wasBypassed = false;         // flush wet state once on bypass entry
    bool dynamicsWasOn = false;       // flush band comps once on Dynamics rising edge

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaElementProcessor)
};
