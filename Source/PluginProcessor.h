#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>

//==============================================================================
/**
    DGUTTA RadioReady - whole-mix / master-bus processor.

    Chain (stereo only):
        Input trim
        -> Input soft clip (Run #48: gentle tanh knee at ~-1 dBFS, so a
           hot input lands in the sweet spot instead of hard-clipping)
        -> Clean stage   (35 Hz high-pass + mud cut ~300 Hz, depth = Clean)
        -> Glue comp     (Punch = threshold/ratio blend, slow attack)
        -> Presence/Air  (4 kHz presence + 10 kHz shelf, amount = Air)
        -> Pocket        (vocal groove: when the vocal shows up in the
                          presence band, the competing low-mids dip and the
                          vocal band lifts a touch, with a beat-timed
                          release read from the host tempo; amount = Pocket)
        -> Saturation    (tanh soft clip, drive tied to Loud)
        -> Maximizer     (makeup gain = Loud, linked peak limiter,
                          -1.0 dBFS ceiling, enforced again at the very end)
        -> Character     (Run #48: one-touch tilt + width, bedroom to
                          big stage; never touches any other knob's value)
        -> Gain ride     (Run #48: slow envelope follower riding level
                          toward the -14 LUFS target, max +/-3 dB)
        -> Output trim

    Listen (Auto) mode runs a filter-bank analysis over the input and adds
    slow, bounded corrections on top of the Clean / Air / Loud knob values.

    Learn Track mode is Listen's big brother: while armed it integrates
    the whole pass - a full track or a whole album, there is no time cap -
    measuring gated integrated loudness and long-term tonal balance. When
    the pass ends (minimum 4.0 s of signal, Run #29) it writes the
    result into the REAL knobs (Clean / Air / Loud, Element pattern),
    projecting the loudness onto the selected radio target
    (-14 / -13 / -16 LUFS) and nudging the balance to the same radio
    reference, with the -1.0 dBFS ceiling keeping true peak safe.
*/
class RadioReadyProcessor final : public juce::AudioProcessor
{
public:
    RadioReadyProcessor();
    ~RadioReadyProcessor() override = default;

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

    // Metering data for the editor (all linear amplitudes except GR, which
    // is in positive dB of reduction).
    float getInputLevel (int channel) const noexcept;
    float getOutputLevel (int channel) const noexcept;
    float getGainReductionDb() const noexcept { return gainReductionDb.load (std::memory_order_relaxed); }

    // Pocket readout for the editor: 0..1, how hard the vocal-groove
    // ducking is working right now, plus the host tempo it is timed to.
    float getPocketActivity() const noexcept { return pocketActivityLevel.load (std::memory_order_relaxed); }
    float getHostBpm() const noexcept { return hostBpm.load (std::memory_order_relaxed); }

    // Listen (Auto) mode readouts for the editor. Band figures are dB
    // relative to the overall signal level; loudness is dBFS RMS, smoothed.
    bool isListening() const noexcept { return listenState.load (std::memory_order_relaxed); }
    float getDetectedLoudnessDb() const noexcept { return detectedLoudnessDb.load (std::memory_order_relaxed); }
    float getMudRelativeDb() const noexcept { return mudRelativeDb.load (std::memory_order_relaxed); }
    float getPresenceRelativeDb() const noexcept { return presenceRelativeDb.load (std::memory_order_relaxed); }
    float getAirRelativeDb() const noexcept { return airRelativeDb.load (std::memory_order_relaxed); }
    float getAutoCleanPoints() const noexcept { return autoCleanPoints.load (std::memory_order_relaxed); }
    float getAutoAirPoints() const noexcept { return autoAirPoints.load (std::memory_order_relaxed); }
    float getAutoLoudPoints() const noexcept { return autoLoudPoints.load (std::memory_order_relaxed); }

    // Learn Track readouts for the editor. Status: 0 = idle, 1 = learning,
    // 2 = applied ("LEARN SET"), 3 = stopped too short / nothing heard.
    int getLearnStatus() const noexcept { return learnStatus.load (std::memory_order_relaxed); }
    float getLearnMeasuredLufs() const noexcept { return learnMeasuredLufs.load (std::memory_order_relaxed); }
    float getLearnTargetLufs() const noexcept { return learnTargetLufs.load (std::memory_order_relaxed); }
    float getLearnElapsedSeconds() const noexcept { return learnElapsedSeconds.load (std::memory_order_relaxed); }

    // Live spectrum for the editor (Run #42): 8 band levels in dBFS,
    // -70..0, published by the audio thread from a real FFT of the
    // input signal. Analysis only - it never touches the audio.
    static constexpr int spectrumNumBands = 8;
    float getSpectrumBandDb (int band) const noexcept
    {
        if (band < 0 || band >= spectrumNumBands) return -70.0f;
        return spectrumBandDb[band].load (std::memory_order_relaxed);
    }

    // True (once) when a learn pass finalized itself because the host
    // transport stopped; the editor uses it to switch the toggle back off.
    bool consumeLearnAutoFinalized() noexcept
    {
        return learnAutoFinalized.exchange (false, std::memory_order_relaxed);
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Run #47: GUTTA presets ("GUTTA Sweet Spot" 0, "GUTTA Trap King" 1,
    // "GUTTA Pimp Talk" 2, "The King Is Back" 3, "GUTTA I'm Still Here" 4). applyPreset cancels any LEARN glide in flight,
    // then writes every preset knob value straight into the APVTS with
    // setValueNotifyingHost (convertTo0to1, the same mechanism
    // finalizeLearn uses), so the knobs visibly move, the change saves
    // with the session, and the values stick. It sets the knobs
    // directly rather than gliding them: the presets touch 10
    // parameters, more than the 6-slot LEARN glide holds. LEARN still
    // works afterwards - a later finalizeLearn writes its learned
    // values over the preset, exactly as before.
    // Run #48: a preset also resets ride to 25 and character to 50
    // (their defaults) - a preset is a whole sound, sauce included.
    void applyPreset (int index);

    // Run #48: A-B. A = the user's current settings, B = the learned /
    // preset pro sound. Switching to B snapshots ALL current knob values
    // (input, clean, punch, air, pocket, loud, output, ride, character,
    // learn target) into per-instance storage, then applies the B sound:
    // the stored learned values when a LEARN pass has landed (see
    // hasLearnedValues), otherwise the current preset's values via
    // applyPreset. Switching back to A restores the snapshot exactly.
    // The `ab` choice itself is plain APVTS state and survives reload;
    // the snapshot does NOT persist across reload (documented): after a
    // reload, B re-derives from the stored learned values / preset, and
    // A is whatever the knobs hold. Neither set is lost while switching
    // in-session: the snapshot is only overwritten on a fresh A -> B
    // switch, and the B sound is always re-derivable.
    void applyAB (int index);

    // Fixed radio/streaming ceiling: -1.0 dBFS.
    static constexpr float ceilingDb = -1.0f;

private:
    //==========================================================================
    using Filter = juce::dsp::IIR::Filter<float>;
    using FilterChain = juce::dsp::ProcessorDuplicator<Filter, juce::dsp::IIR::Coefficients<float>>;

    void updateCleanFilters (float clean01);
    void updateAirFilters (float air01);
    void updatePocketFilters (float crowdDb, float liftDb);
    // Run #48: Character tilt filters (low shelf + high shelf, see
    // updateCharacterFilters in the .cpp for the exact mapping).
    void updateCharacterFilters (float character01);

    // Listen mode: run the analysis filters over a copy of the (trimmed)
    // input, update the smoothed band/loudness estimates and, when Listen
    // is on, the automatic correction amounts.
    void runAnalysis (const juce::AudioBuffer<float>& buffer, int numChannels);

    // Learn Track mode: state management + accumulation (called from
    // runAnalysis with the block's overall mean square), finalization,
    // and the gated integrated-loudness read of the histogram.
    void updateLearn (double overallBlockMs, int numSamples);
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
    double computeLearnIntegratedLoudness() const;
    void resetLearnAccumulators();

    // Run #45: switches the LEARN toggle itself off in the host when a
    // pass ends (landed or too short). The editor timer only runs while
    // the window is open; doing it here keeps the crown honest even if
    // LEARN auto-finalized with the window closed. Same
    // setValueNotifyingHost mechanism finalizeLearn already uses for
    // the knobs, called once per pass, never per block.
    void turnLearnToggleOff();

    // Live spectrum analysis (Run #42): feeds the EQ panel's animated
    // bars from the real input signal. Copies the input into a FIFO,
    // runs a 1024-point FFT when it fills, and publishes 8 smoothed
    // band levels. Analysis only - no latency, no audio change.
    void feedSpectrum (const juce::AudioBuffer<float>& buffer, int numChannels);
    void runSpectrumFft();

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* inputGainParam = nullptr;
    std::atomic<float>* cleanParam = nullptr;
    std::atomic<float>* punchParam = nullptr;
    std::atomic<float>* airParam = nullptr;
    std::atomic<float>* pocketParam = nullptr;
    std::atomic<float>* loudParam = nullptr;
    std::atomic<float>* outputGainParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;
    std::atomic<float>* listenParam = nullptr;
    std::atomic<float>* learnTrackParam = nullptr;
    std::atomic<float>* learnTargetParam = nullptr;
    // Run #48 (appended after `preset` in the layout - see
    // createParameterLayout): gain ride, A-B, character.
    std::atomic<float>* rideParam = nullptr;
    std::atomic<float>* abParam = nullptr;
    std::atomic<float>* characterParam = nullptr;

    // DSP stages
    FilterChain highPassFilter;    // 35 Hz clean-up
    FilterChain mudFilter;         // ~300 Hz peaking cut, depth from Clean
    FilterChain presenceFilter;    // ~4 kHz peaking boost, from Air
    FilterChain airShelfFilter;    // ~10 kHz high shelf, from Air
    FilterChain pocketCrowdFilter; // ~350 Hz dynamic dip, from Pocket
    FilterChain pocketLiftFilter;  // ~3 kHz dynamic lift, from Pocket
    juce::dsp::Compressor<float> glueCompressor;
    // Run #48: Character tilt shelves (200 Hz low shelf + 8 kHz high
    // shelf), a separate downstream stage - never written into any
    // other knob's value.
    FilterChain characterLowShelf;
    FilterChain characterHighShelf;

    // Per-sample maximizer state (stereo-linked)
    float limiterEnvelope = 0.0f;
    float limiterGain = 1.0f;

    // Run #45: tracks whether the previous block was bypassed, so the
    // wet state (glue compressor + limiter) can be flushed once on
    // bypass entry instead of bursting stale audio back into the chain.
    bool wasBypassed = false;

    //==========================================================================
    // Run #48: the "sauce" - gain ride, Character, A-B, voice memory.
    // All per-instance state (Run #45 rule: no shared state between
    // instances, no statics holding audio state). Nothing here allocates
    // on the audio thread.
    //
    // Gain ride: slow envelope follower on the post-limiter level.
    // rideEnvelopeDb tracks the block RMS with a ~300 ms attack and a
    // ~800 ms release; the correction is clamped to +/-3 dB, scaled by
    // the ride knob (ride 25 = at most +/-0.75 dB), and applied through
    // the smoothed rideGainSmooth before the output trim, so it can
    // never pump and never clip (the -1 dBFS ceiling still runs after
    // the output trim). rideSumSquares is the per-block accumulator,
    // filled inside the limiter loop - no extra pass over the buffer.
    juce::SmoothedValue<float> rideGainSmooth;
    double rideEnvelopeDb = -14.0;
    double rideSumSquares = 0.0;

    // Character: cached knob value so the tilt coefficients only update
    // on change (Run #45 rule: coefficient updates only on change).
    float lastCharacter = -1.0f;

    // A-B snapshot: every knob value as it was on the A side, taken on
    // a fresh A -> B switch. Restored exactly on B -> A. In-memory only
    // (see applyAB) - it does not persist across reload.
    struct ABSnapshot
    {
        float inputGain = 0.0f, clean = 30.0f, punch = 35.0f, air = 30.0f;
        float pocket = 30.0f, loud = 40.0f, outputGain = 0.0f;
        float ride = 25.0f, character = 50.0f, learnTarget = 0.0f;
    };
    ABSnapshot abSnapshot;
    bool abSnapshotValid = false;

    // Voice memory (BLUEPRINT section 3 - the stand-out): the learned
    // values from the last landed LEARN pass. They are written into the
    // real knobs by finalizeLearn, so they survive reload as plain
    // APVTS state (plus the LearnApplied flag), AND they are kept here
    // so the NEXT pass can blend with them instead of starting over.
    // hasLearnedValues is false until the first pass lands (a fresh
    // plugin, or a session with no learned result, starts from the
    // measurement alone). Works for ANY voice, any singer/rapper, any
    // mic: the memory is of what was measured, never of one person.
    // Persisted in the state XML as a <LearnedValues> child (see
    // getStateInformation / setStateInformation) so the memory survives
    // reload even if the knobs were moved to a preset afterwards.
    float learnedClean = 30.0f, learnedAir = 30.0f;
    float learnedLoud = 40.0f, learnedPunch = 35.0f;
    bool hasLearnedValues = false;

    // Knob values at the moment the current LEARN pass was armed, and
    // whether a learned result was already on record then. finalizeLearn
    // builds its fresh targets from these start values (not from
    // whatever the knobs hold at finalize time) so the 50/50 voice-memory
    // blend has a well-defined base.
    float learnStartClean = 30.0f, learnStartAir = 30.0f;
    float learnStartLoud = 40.0f, learnStartPunch = 35.0f;
    bool learnStartHadLearned = false;

    // Smoothed gain values (linear)
    juce::SmoothedValue<float> inputGainSmooth;
    juce::SmoothedValue<float> outputGainSmooth;
    juce::SmoothedValue<float> loudDriveSmooth;   // makeup gain into limiter
    float saturationDriveSmooth = 1.0f;           // one-pole smoothed tanh drive

    // Cached knob values so filter coefficients only update on change
    float lastClean = -1.0f;
    float lastAir = -1.0f;
    float lastPocketCrowdDb = 999.0f;
    float lastPocketLiftDb = 999.0f;

    //==========================================================================
    // Pocket (vocal groove): a fast vocal-presence envelope derived from
    // the analysis filter bank's per-block band energies. When the vocal
    // band is active against the full mix, pocketActivity rises quickly
    // and falls with a beat-timed release (host tempo when available).
    float pocketActivity = 0.0f;                     // audio thread only
    float currentBpm = 0.0f;                         // audio thread only
    std::atomic<float> pocketActivityLevel { 0.0f }; // editor readout
    std::atomic<float> hostBpm { 0.0f };             // editor readout

    // Meters
    std::atomic<float> inputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> outputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> gainReductionDb { 0.0f };
    float gainReductionSmooth = 0.0f;

    //==========================================================================
    // Listen (Auto) analysis: a small filter bank run over a copy of the
    // input. Band energies are tracked as mean-square estimates smoothed
    // over a few seconds, then compared against a fixed radio-balance
    // reference to derive gentle, bounded corrections.
    enum class Band { sub = 0, mud, mids, presence, air, numBands };
    static constexpr int numAnalysisBands = (int) Band::numBands;

    FilterChain analysisFilters[numAnalysisBands]; // low/band/high-pass per band
    juce::AudioBuffer<float> analysisBuffer;       // scratch copy of the input
    double bandMeanSquare[numAnalysisBands] {};    // slow-smoothed energies
    double blockBandMeanSquare[numAnalysisBands] {}; // current block only
    double overallMeanSquare = 0.0;                // slow-smoothed full-band energy
    double momentaryMeanSquare = 0.0;              // faster loudness estimate
    float peakEnvelope = 0.0f;                     // for crest estimation

    // Automatic corrections (in knob points, 0-100 scale), heavily smoothed.
    // They are added on top of the user's knob settings while Listen is on
    // and decay back to zero when it is switched off.
    float cleanCorrection = 0.0f;
    float airCorrection = 0.0f;
    float loudCorrection = 0.0f;

    // Readouts published for the editor.
    std::atomic<bool> listenState { false };
    std::atomic<float> detectedLoudnessDb { -70.0f };
    std::atomic<float> mudRelativeDb { 0.0f };
    std::atomic<float> presenceRelativeDb { 0.0f };
    std::atomic<float> airRelativeDb { 0.0f };
    std::atomic<float> autoCleanPoints { 0.0f };
    std::atomic<float> autoAirPoints { 0.0f };
    std::atomic<float> autoLoudPoints { 0.0f };

    //==========================================================================
    // Learn Track state (audio thread, except where noted).
    //
    // Run #29 (Element pattern): a finalized Learn result lives in the
    // real knobs - finalizeLearn writes Clean / Air / Loud with
    // setValueNotifyingHost, so it is saved as plain APVTS state and
    // there is no hidden learn*Points layer any more. Nothing here is
    // tied to one song: the plugin can sit on the master bus of every
    // track and learn each one fresh.

    bool learnArmed = false;
    bool learnPrevParam = false;
    bool learnWasPlaying = true;

    // Loudness histogram: 0.1 LU bins from -90 to +30 LUFS. Folding the
    // measurement into a histogram keeps memory constant no matter how
    // long the pass runs - a whole album integrates exactly like a single
    // track, with no time cap and no per-block storage.
    static constexpr double learnHistMin = -90.0;
    static constexpr double learnHistStep = 0.1;
    static constexpr int learnHistBins = 1200;
    double learnHistogram[learnHistBins] {};

    // 100 ms sub-buckets feeding overlapping 400 ms measurement windows.
    double learnSubSum = 0.0;
    double learnSubSamples = 0.0;
    double learnRingSum[4] {};
    double learnRingSamples[4] {};
    int learnRingSlot = 0;
    int learnRingCount = 0;

    // Long-term tonal balance over the pass (double-precision sums of
    // per-block mean squares) and the amount of actual signal heard.
    double learnBandSum[numAnalysisBands] {};
    double learnOverallSum = 0.0;
    double learnSignalSamples = 0.0;
    double learnSilenceSeconds = 0.0;   // consecutive silence while armed

    // Readouts published for the editor.
    std::atomic<int> learnStatus { 0 };
    std::atomic<float> learnMeasuredLufs { 0.0f };
    std::atomic<float> learnTargetLufs { -14.0f };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };

    // Live spectrum state (audio thread only, except the published
    // atomics the editor reads). 1024-point FFT, Hann window, 8
    // log-spaced bands from 40 Hz to 20 kHz.
    static constexpr int spectrumFftOrder = 10;
    static constexpr int spectrumFftSize = 1 << spectrumFftOrder;
    juce::dsp::FFT spectrumFft { spectrumFftOrder };
    std::array<float, spectrumFftSize> spectrumFifo {};
    int spectrumFifoPos = 0;
    std::array<float, 2 * spectrumFftSize> spectrumFftData {};
    std::atomic<float> spectrumBandDb[spectrumNumBands] {};

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RadioReadyProcessor)
};
