#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>

//==============================================================================
/**
    DGUTTA Gutta Magic Mic - vocal microphone-character processor.

    Built on the Gutta house chassis (Run #48): same crown LEARN
    standard, processor-side LEARN glide with user-grab-wins, GUTTA
    presets, A-B compare, voice-memory persistence, state XML layout.

    The mic models are original EQ voicings "in the character of" the
    Neumann TLM 103 and the Lauten Audio Atlantis FC-387 - published
    voicing traits (TLM 103: +4 dB presence lift above 5 kHz; Atlantis:
    a low peak around 75 Hz with Forward / Neutral / Gentle voicings)
    recreated with plain IIR shelves and peaks. This plugin does NOT
    claim to BE either microphone, and it works on ANY input mic:
    LEARN measures the actual input and de-boxes / balances it.

    Chain (stereo, no allocations in processBlock):
        Input trim ((input-50) * 0.48 dB)
        -> tanh soft clip (house softClipInput pattern, ~-1 dBFS)
        -> Model character EQ (in the character of TLM 103 / Atlantis)
        -> De-box peak cut ~320 Hz (depth = learned boxiness * 6 dB,
           nudged by BODY)
        -> BODY low shelf 150 Hz ((body-50) * 0.12 dB)
        -> DRIVE tanh saturation
        -> DE-ESS dynamic cut (6.5 kHz band detector -> 6.5 kHz peak)
        -> AIR high shelf 10 kHz ((air-50) * 0.14 dB)
        -> CHARACTER tilt (house updateCharacterTilt pattern)
        -> GAIN RIDE slow follower toward -14 LUFS approx, correction
           clamped +/-3 dB scaled by the RIDE knob
        -> Parallel FX bus: juce::dsp::Reverb (per reverbPreset) +
           feedback delay (host BPM dotted-1/8, fallback 321 ms,
           lowpass in the loop), bus scaled by MIX
        -> OUTPUT trim ((output-50) * 0.36 dB)
        -> Limiter (house per-sample envelope limiter, ceiling
           -1.0 dBFS) -> hard clamp at -1 dBFS.

    Voice memory (BLUEPRINT section 3): every landed LEARN pass is
    blended with the stored signature - new-measurement weight =
    0.25 + 0.65 * (VOICE MEMORY / 100) - and persisted in the session
    state, so the plugin gets closer to that voice's sound every time
    it opens. LEARN NEVER changes the mic model: the user picks the
    model, LEARN tunes the knobs to the mic that is actually plugged in.
*/
class MagicMicProcessor final : public juce::AudioProcessor
{
public:
    MagicMicProcessor();
    ~MagicMicProcessor() override = default;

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
    // Tail: the parallel FX bus rings on after the input stops (reverb
    // plus a feedback delay line up to ~1.9 s). Reporting 0.0 made hosts
    // truncate that tail on stop / offline render; 2.5 s covers it.
    // (The dry path itself is still zero-latency - see prepareToPlay.)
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

    // Metering data for the editor (linear peak amplitudes).
    float getInputLevel (int channel) const noexcept;
    float getOutputLevel (int channel) const noexcept;

    // Learn readouts for the editor (house contract). Status:
    // 0 = idle, 1 = learning, 2 = applied ("READY - LEARNED! FINISHED"),
    // 3 = stopped too short / nothing heard.
    int getLearnStatus() const noexcept { return learnStatus.load (std::memory_order_relaxed); }
    float getLearnMeasuredLufs() const noexcept { return learnMeasuredLufs.load (std::memory_order_relaxed); }
    float getLearnElapsedSeconds() const noexcept { return learnElapsedSeconds.load (std::memory_order_relaxed); }

    // True (once) when a learn pass finalized itself because the host
    // transport stopped; the editor uses it to switch the toggle back off.
    bool consumeLearnAutoFinalized() noexcept
    {
        return learnAutoFinalized.exchange (false, std::memory_order_relaxed);
    }

    // Live spectrum band level (dBFS, -70..0) for the editor's EQ panel,
    // from this instance's own IIR analysis bank on a copy of the input.
    float getSpectrumBandDb (int band) const noexcept;

    // House loudness standard the Learn pass aims at (ceiling stays -1).
    static constexpr float learnTargetLufs = -14.0f;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // GUTTA presets ("GUTTA Sweet Spot" 0, "GUTTA Trap King" 1,
    // "GUTTA Pimp Talk" 2, "The King Is Back" 3, "GUTTA I'm Still Here" 4).
    // applyPreset writes distinct knob sets straight into the APVTS with
    // setValueNotifyingHost (the house mechanism), so the knobs visibly
    // move and the values save with the session. The mic MODEL is never
    // touched - the user picks the model, presets and LEARN tune around it.
    void applyPreset (int index);

    // A-B compare (house applyAB pattern): applyAB (1) snapshots ALL
    // knob params, then applies the pro sound - the stored LEARN values
    // (voice memory) if a pass has landed, else the current preset's
    // values via applyPreset. applyAB (0) restores the snapshot exactly.
    // The snapshot is runtime-only; the stored LEARN values persist.
    void applyAB (int index);

    // Fixed streaming-safe ceiling: -1.0 dBFS. Never above -1 (standing rule).
    static constexpr float ceilingDb = -1.0f;

private:
    //==========================================================================
    using Filter = juce::dsp::IIR::Filter<float>;
    using FilterChain = juce::dsp::ProcessorDuplicator<Filter, juce::dsp::IIR::Coefficients<float>>;

    // Model character EQ, in the character of the chosen mic model.
    void updateModelEq (int modelIndex);
    // De-box peak (~320 Hz): depth from learned boxiness, nudged by BODY.
    void updateDebox (float bodyPoints);
    // BODY shelf, AIR shelf (update only on change).
    void updateBodyAir (float bodyPoints, float airPoints);
    // CHARACTER tilt EQ (house pattern): 50 flat, 0 intimate, 100 big stage.
    void updateCharacterTilt (float character);
    // Reverb parameters per reverbPreset (update only on change).
    void updateReverbParams (int presetIndex);

    // Live spectrum: 8-band IIR analysis bank on a copy of the input.
    void feedSpectrum (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples);

    // Learn: accumulation over the (trimmed) input while armed (band
    // balance + boxiness) and over the finished output over the same
    // blocks (loudness + band balance - the steering terms), and the
    // finalization that writes the measured result into the real params.
    // Bands: 0 body 100-250 Hz, 1 box 200-500 Hz, 2 presence 5-10 kHz,
    // 3 sibilance 6-9 kHz.
    void updateLearn (double overallBlockMs, const double bandBlockMs[4], int numSamples);
    void finalizeLearn (bool applyResults);

    // LEARN glide (house Run #46 pattern, widened to 10 slots - Magic
    // Mic glides 8 params): learned values glide from the old knob
    // position to the new one over 24 blocks (~0.5 s, smoothstepped) so
    // the jeweled knobs turn and the gold numbers count. If the user
    // grabs a knob mid-glide, their move wins and that knob stops
    // gliding. Audio-thread only.
    struct LearnGlide { const char* id; float from01; float to01; float last01; };
    static constexpr int kLearnGlideSteps = 24;
    static constexpr int kMaxLearnGlides = 10;
    LearnGlide learnGlides[kMaxLearnGlides];
    int learnGlideCount = 0;
    int learnGlideStepsLeft = 0;
    void startLearnGlide (const char* id, float to01);
    void stepLearnGlide();
    void cancelLearnGlide();
    void resetLearnAccumulators();

    // Switches the LEARN toggle itself off in the host when a pass ends
    // (house Run #45 pattern - keeps the crown honest with the editor
    // window closed).
    void turnLearnToggleOff();

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* inputParam = nullptr;
    std::atomic<float>* driveParam = nullptr;
    std::atomic<float>* bodyParam = nullptr;
    std::atomic<float>* airParam = nullptr;
    std::atomic<float>* deessParam = nullptr;
    std::atomic<float>* characterParam = nullptr;
    std::atomic<float>* rideParam = nullptr;
    std::atomic<float>* memoryParam = nullptr;
    std::atomic<float>* mixParam = nullptr;
    std::atomic<float>* reverbParam = nullptr;
    std::atomic<float>* delayParam = nullptr;
    std::atomic<float>* outputParam = nullptr;
    std::atomic<float>* modelParam = nullptr;
    std::atomic<float>* reverbPresetParam = nullptr;
    std::atomic<float>* delayPresetParam = nullptr;
    std::atomic<float>* presetParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;

    // Main-chain filter stages (block-based IIR, coefficients updated
    // only on change through allocation-free ArrayCoefficients writes).
    FilterChain modelLowPeakFilter;   // Atlantis-style low peak ~75 Hz
    FilterChain modelHighShelfFilter; // presence shelf 5 kHz (TLM 103 character)
    FilterChain deboxFilter;          // peak cut ~320 Hz
    FilterChain bodyShelfFilter;      // BODY low shelf 150 Hz
    FilterChain deessFilter;          // dynamic peak 6.5 kHz
    FilterChain deessBandFilter;      // sidechain bandpass 6.5 kHz (analysis)
    FilterChain airShelfFilter;       // AIR high shelf 10 kHz
    FilterChain charTiltLowFilter;    // CHARACTER tilt, low shelf 200 Hz
    FilterChain charTiltHighFilter;   // CHARACTER tilt, high shelf 6 kHz

    // Parallel FX bus.
    juce::dsp::Reverb reverb;
    juce::AudioBuffer<float> fxReverbBuffer;  // chunked reverb scratch
    juce::AudioBuffer<float> fxDelayBuffer;   // chunked delay-wet scratch
    static constexpr int fxChunkSize = 8192;

    // Feedback delay line (own circular buffers, prepared in
    // prepareToPlay; lowpass one-pole inside the loop per channel).
    std::vector<float> delayLine[2];
    int delayWritePos = 0;
    float delaySamplesSmooth = 0.0f;  // smoothed delay time, samples
    float delayLpState[2] { 0.0f, 0.0f };

    // De-ess detector state: smoothed gain reduction (dB, >= 0).
    float deessGrDb = 0.0f;
    float lastDeessGainDb = 999.0f;   // force coefficient update first block

    // Smoothed gains (linear)
    juce::SmoothedValue<float> inputGainSmooth;
    juce::SmoothedValue<float> outputGainSmooth;

    // Set at the end of prepareToPlay; processBlock is a safe no-op
    // until then (scratch/FX buffers are empty until sized there).
    bool prepared = false;

    // Limiter state (stereo-linked, per-sample - house pattern)
    float limiterEnvelope = 0.0f;
    float limiterGain = 1.0f;

    // Cached values so coefficients only update on change
    int lastModel = -1;
    int lastReverbPreset = -1;
    float lastBody = -999.0f, lastAir = -999.0f;
    float lastCharacter = -1.0f;
    float lastDeboxBody = -999.0f;

    // Gain Ride state (house Run #48 pattern): slow envelope follower
    // toward the -14 dBFS house target; correction gain smoothed so the
    // ride can never pump or zipper.
    static constexpr float rideTargetDb = -14.0f;
    float rideLevelDb = rideTargetDb;
    juce::SmoothedValue<float> rideGainSmooth;

    //==========================================================================
    // A-B snapshot (runtime-only) + voice memory. learnedValues is the
    // voice's signature: the values the last landed LEARN pass wrote,
    // PERSISTED in the session state ("LearnedValues" child) so the
    // memory survives reload and the A-B B-side still recalls the
    // learned sound. It holds what was MEASURED - never a baked-in
    // voice or mic - so it works for ANY voice on ANY mic.
    struct ABSnapshot
    {
        float input = 50.0f, drive = 35.0f, body = 50.0f, air = 50.0f,
              deess = 30.0f, character = 50.0f, ride = 25.0f, memory = 50.0f,
              mix = 25.0f, reverb = 20.0f, delay = 15.0f, output = 50.0f;
        int reverbPreset = 0, delayPreset = 0;
        bool valid = false;
    };
    ABSnapshot abSnapshot;

    struct LearnedValues
    {
        float drive = 35.0f, body = 50.0f, air = 50.0f, deess = 30.0f,
              output = 50.0f, reverb = 20.0f, delay = 15.0f, mix = 25.0f;
        float boxiness = 0.0f;  // measured 200-500 Hz boxiness, 0..1
        int passes = 0;         // how many LEARN passes built this memory
    };
    LearnedValues learnedValues;
    bool hasLearnedValues = false;

    // LEARN baseline (BLUEPRINT section 3, clarified 2026-12-03 after
    // Gutta's v4 LUNA test): the LEARN caps are ABSOLUTE from the
    // values in place when LEARN was first pressed - never per-press
    // relative. finalizeLearn used to cap each pass at +/-20 from the
    // CURRENT knob, so repeated presses stacked: the band-error terms
    // barely move within one pass, so every press re-applied nearly
    // the full correction (measured in the MMCaps harness on v4 code:
    // BODY 60 -> 44.5 -> 30.7 -> 17.1, AIR 55 -> 87, DE-ESS 35 -> 0.2,
    // OUTPUT +14.7 points past the +/-5 dB loudness cap - and on
    // Gutta's own material the same walk ran BODY up to 91.3 and
    // OUTPUT to 93.2, slamming the limiter so every other knob felt
    // dead). The baseline is captured on the LEARN rising edge; it
    // re-anchors only when the knobs no longer hold the last LEARN
    // result (the user, a preset or an A-B flip made a new sound).
    // Persisted in the session state so a restored session keeps the
    // same anchor.
    struct LearnBaseline
    {
        float drive = 35.0f, body = 50.0f, air = 50.0f, deess = 30.0f,
              output = 50.0f, reverb = 20.0f, delay = 15.0f, mix = 25.0f;
        bool valid = false;
    };
    LearnBaseline learnBaseline;
    // Legacy anchor bookkeeping: when the baseline was SYNTHESISED
    // for a pre-v5 state (see setStateInformation), the re-anchor
    // rule must not fire - the restored knobs can differ from the
    // stored learned values (he may have touched a knob after
    // learning, in the old build) and re-anchoring would anchor on
    // the mash again. The flag clears once a pass lands under the
    // synthesised anchor; legacyPreset tracks which preset the
    // anchor was synthesised from, so a preset change re-synthesises.
    bool learnBaselineLegacy = false;
    int learnBaselineLegacyPreset = -1;
    void captureLearnBaselineIfNeeded();
    // The LEARN cap anchor synthesised from a preset's factory
    // defaults (the 8 LEARN knobs exactly as applyPreset sets them) -
    // used for legacy states that carry learned values but no
    // baseline (see setStateInformation).
    static LearnBaseline learnBaselineForPreset (int presetIndex);

    // Boxiness the de-box stage is currently cutting (learned; starts
    // mild so a boxy input mic gets some help before the first pass).
    float currentBoxiness = 0.25f;

    // Meters
    std::atomic<float> inputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> outputLevel[2] { 0.0f, 0.0f };

    //==========================================================================
    // Learn state (audio thread, except the published readouts).
    FilterChain learnFilters[4];
    // Second analysis bank fed with the chain's OUTPUT (post-limiter).
    // finalizeLearn steers by the output-referenced errors: the knobs
    // act on the output, so an input-referenced error is re-applied in
    // full on every pass and LEARN walks instead of converging (the
    // 2026-12-03 host-route triage proved the walk: +7.2 output points
    // per pass, sailing through the -14 target). The input bank still
    // runs: boxiness is a property of the mic itself, measured at the
    // input and assigned absolutely, so it stays input-referenced.
    FilterChain learnOutFilters[4];
    juce::AudioBuffer<float> scratchBuffer;   // shared analysis/FX scratch copy

    bool learnArmed = false;
    bool learnPrevParam = false;
    bool learnWasPlaying = true;

    double learnBandSum[4] {};
    double learnOverallSum = 0.0;
    double learnSignalSamples = 0.0;
    double learnOutBandSum[4] {};
    double learnOutputSum = 0.0;
    double learnOutputSamples = 0.0;
    bool learnBlockWasSignal = false;

    std::atomic<int> learnStatus { 0 };
    std::atomic<float> learnMeasuredLufs { 0.0f };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };

    // Live spectrum state, per instance: 8-band IIR bank + smoothed levels.
    FilterChain spectrumFilters[8];
    std::atomic<float> spectrumBandDb[8] {};
    float spectrumSmooth[8] {};

    double learnSilenceSeconds = 0.0;
    bool wasBypassed = false;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MagicMicProcessor)
};
