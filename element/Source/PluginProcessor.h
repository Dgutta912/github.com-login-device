#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>

//==============================================================================
/**
    DGUTTA Gutta Element - master-bus "one big knob" processor.

    Built on the Gutta house chassis: same LEARN standard (processor-side
    glide with user-grab-wins), GUTTA family presets, A-B compare,
    learned-state persistence in the session state, chain-safety rules
    (no audio-thread allocations, no shared state between instances,
    true latency reporting, coefficients updated only on change through
    the normalised assignment proven on the house chassis).

    Element lives on the MASTER BUS (or any full mix). One big ELEMENT
    knob drives the whole chain's intensity; LOW / MID / HIGH trim the
    bands individually.

    Chain (stereo, no allocations in processBlock):
        3-band EQ (LOW low shelf 150 Hz "low warmth",
                   MID peak 1 kHz "mid focus",
                   HIGH high shelf 8 kHz "high sparkle";
                   each band = its ELEMENT character lift + its trim)
        -> 3-band compression (250 Hz / 2.5 kHz crossovers, per-band
           envelope followers, ratio and depth scale with ELEMENT)
        -> saturation (tanh blend) + high-band exciter
        -> stereo width (M/S side gain scales with ELEMENT)
        -> adaptive loudness gain (slow follower toward the -14 LUFS
           house target, correction clamped +/-4 dB, scaled by ELEMENT)
        -> limiter (per-sample envelope limiter, ceiling -1.0 dBFS)
           -> hard clamp at -1 dBFS. NaN firewall in front of it.

    ELEMENT = 0 with the band trims centred is a true bypass of the wet
    chain: the output is the input, bit for bit (the house dry standard).

    LEARN is the UFO saucer button (Element is the outer-space one):
    press it, play the programme (vocals,
    beat, everything on the bus) for ~3 s, and it sets ELEMENT / LOW /
    MID / HIGH itself from the measured loudness and band balance.
    Learned values persist in the session state, and the saucer turns
    RED AND BLACK when a pass has landed (the editor reads
    getLearnStatus()).
*/
class ElementProcessor final : public juce::AudioProcessor
{
public:
    ElementProcessor();
    ~ElementProcessor() override = default;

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
    // band followers ring briefly after the input stops; 2.5 s matches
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

    // Metering data for the editor (linear peak amplitudes).
    float getInputLevel (int channel) const noexcept;
    float getOutputLevel (int channel) const noexcept;

    // Deepest current multiband gain reduction (dB, >= 0) for the
    // editor's GR meter.
    float getGainReductionDb() const noexcept
    {
        return gainReductionDb.load (std::memory_order_relaxed);
    }

    // Learn readouts for the editor (house contract). Status:
    // 0 = idle, 1 = learning, 2 = applied (saucer turns red and black),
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

    // Live spectrum band level (dBFS, -70..0) for the editor's spectrum
    // panel, from this instance's own IIR analysis bank on a copy of
    // the input.
    float getSpectrumBandDb (int band) const noexcept;

    // House loudness standard the Learn pass aims at (ceiling stays -1).
    static constexpr float learnTargetLufs = -14.0f;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Element's own presets ("GUTTA Big Bang" 0, "GUTTA Supernova" 1,
    // "GUTTA Zero Gravity" 2, "GUTTA Meteor" 3, "GUTTA Orbit" 4) -
    // each a full ELEMENT / LOW / MID / HIGH snapshot,
    // written straight into the APVTS with setValueNotifyingHost so
    // the knobs visibly move and the values save with the session.
    void applyPreset (int index);

    // A-B compare (house pattern): applyAB (1) snapshots ALL knob
    // params, then applies the pro sound - the stored LEARN values if
    // a pass has landed, else the current preset's values via
    // applyPreset. applyAB (0) restores the snapshot exactly. The
    // snapshot is runtime-only; the stored LEARN values persist.
    void applyAB (int index);

    // Round-2 fix (2026-12-04): called by the editor on open. A
    // session restored from an older build can carry ab = 1 (B lit)
    // with NO valid A snapshot (the snapshot is runtime-only), and
    // the knobs still holding the user's saved values - so the lit
    // side was lying and his first click on A hit applyAB's silent
    // early return: lights flipped, nothing sounded different. This
    // seeds A from the restored knob values, then - if B is the lit
    // side - applies the B side for real, so from the first click
    // onward both sides exist and switching is audible and visible.
    // No-op when a snapshot already exists (normal in-session flow).
    void reconcileABOnOpen();

    // Fixed streaming-safe ceiling: -1.0 dBFS. Never above -1 (standing rule).
    static constexpr float ceilingDb = -1.0f;

private:
    //==========================================================================
    using Filter = juce::dsp::IIR::Filter<float>;
    using FilterChain = juce::dsp::ProcessorDuplicator<Filter, juce::dsp::IIR::Coefficients<float>>;

    // 3-band EQ coefficients from the current knob values.
    void updateBandEq (float elementPoints, float lowPoints, float midPoints, float highPoints);

    // Live spectrum: 8-band IIR analysis bank on a copy of the input.
    void feedSpectrum (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples);

    // Learn: accumulation over the input while armed, and the
    // finalization that writes the measured result into the real params.
    // Bands: 0 low ~120 Hz, 1 mid ~800 Hz, 2 high ~6 kHz.
    void updateLearn (double overallBlockMs, const double bandBlockMs[3], int numSamples);
    void finalizeLearn (bool applyResults);

    // LEARN glide (house pattern): learned values glide from the old
    // knob position to the new one over 24 blocks (~0.5 s, smoothstepped)
    // so the knobs turn in front of the user. If the user grabs a knob
    // mid-glide, their move wins and that knob stops gliding.
    // Audio-thread only.
    struct LearnGlide { const char* id; float from01; float to01; float last01; };
    static constexpr int kLearnGlideSteps = 24;
    static constexpr int kMaxLearnGlides = 4;
    LearnGlide learnGlides[kMaxLearnGlides];
    int learnGlideCount = 0;
    int learnGlideStepsLeft = 0;
    void startLearnGlide (const char* id, float to01);
    void stepLearnGlide();
    void cancelLearnGlide();
    void resetLearnAccumulators();

    // Switches the LEARN toggle itself off in the host when a pass ends
    // (house pattern - keeps the saucer honest with the editor closed).
    void turnLearnToggleOff();

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* elementParam = nullptr;
    std::atomic<float>* lowParam = nullptr;
    std::atomic<float>* midParam = nullptr;
    std::atomic<float>* highParam = nullptr;
    std::atomic<float>* presetParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;

    // 3-band EQ stages.
    FilterChain lowShelfFilter;    // LOW  - low shelf 150 Hz
    FilterChain midPeakFilter;     // MID  - peak 1 kHz
    FilterChain highShelfFilter;   // HIGH - high shelf 8 kHz

    // Multiband crossover stages (fixed frequencies, set at prepare).
    FilterChain splitLowLP;        // lowpass 250 Hz  -> low band
    FilterChain splitRestHP;       // highpass 250 Hz -> rest (for mid/high)
    FilterChain splitHighHP;       // highpass 2.5 kHz -> high band
    FilterChain exciterHP;         // highpass 6 kHz for the exciter tap

    // Band scratch buffers (prepared, chunk-free - sized generously).
    juce::AudioBuffer<float> bandLowBuffer;
    juce::AudioBuffer<float> bandRestBuffer;
    juce::AudioBuffer<float> bandMidBuffer;
    juce::AudioBuffer<float> bandHighBuffer;
    juce::AudioBuffer<float> exciterBuffer;
    juce::AudioBuffer<float> scratchBuffer;   // shared analysis scratch copy
    static constexpr int scratchSize = 8192;

    // Multiband compressor state: per-band linked envelope (linear)
    // and smoothed gain (linear). Bands: 0 low, 1 mid, 2 high.
    float bandEnv[3] {};
    float bandGain[3] { 1.0f, 1.0f, 1.0f };

    // Cached EQ knob values so coefficients only update on change.
    float lastElement = -999.0f, lastLow = -999.0f, lastMid = -999.0f, lastHigh = -999.0f;

    // Adaptive loudness state (house pattern): slow envelope follower
    // toward the -14 dBFS house target; correction gain smoothed so
    // the ride can never pump or zipper.
    static constexpr float loudTargetDb = -14.0f;
    float loudLevelDb = loudTargetDb;
    juce::SmoothedValue<float> loudGainSmooth;

    // Limiter state (stereo-linked, per-sample - house pattern).
    float limiterEnvelope = 0.0f;
    float limiterGain = 1.0f;

    //==========================================================================
    // A-B snapshot (runtime-only) + learned values. learnedValues is
    // the programme signature the last landed LEARN pass wrote,
    // PERSISTED in the session state ("LearnedValues" child) so the
    // A-B B-side still recalls the learned sound after a reload.
    struct ABSnapshot
    {
        float element = 50.0f, low = 50.0f, mid = 50.0f, high = 50.0f;
        bool valid = false;
    };
    ABSnapshot abSnapshot;

    struct LearnedValues
    {
        float element = 50.0f, low = 50.0f, mid = 50.0f, high = 50.0f;
        int passes = 0;         // how many LEARN passes landed
    };
    LearnedValues learnedValues;
    bool hasLearnedValues = false;

    // Meters
    std::atomic<float> inputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> outputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> gainReductionDb { 0.0f };

    //==========================================================================
    // Learn state (audio thread, except the published readouts).
    FilterChain learnFilters[3];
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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElementProcessor)
};
