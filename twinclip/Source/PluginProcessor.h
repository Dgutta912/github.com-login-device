#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <vector>

//==============================================================================
/**
    DGUTTA Gutta Twin Clip - a dual clipper for the mix / master bus.

    Two clipping stages in series, then a locked ceiling:

        input
        -> DRIVE (0..+24 dB of input gain into the clippers)
        -> CLIP 1 SOFT (soft clipper, threshold in dB: identity
           below the threshold, the excess rounds off through tanh
           toward 0 dBFS; at its maximum (0 dB) the stage is fully
           bypassed so the all-off state is bit-identical)
        -> CLIP 2 HARD (hard clipper, threshold in dB; catches what
           the soft stage leaves, right under the ceiling)
        -> MIX (dry / wet)
        -> OUTPUT trim
        -> CEILING safety soft clamp: identity up to 3.0 dB under
           the locked ceiling (-1.0 dBFS), then a tanh rounding
           whose asymptote sits 1.0 dB under it. A hard clamp was
           measured first and overshot its own ceiling by up to
           +1.29 dB of true peak. A NaN firewall sits in front.
        -> TRUE-PEAK CATCHER: the soft clamp alone still cannot
           hold true peak on dense masters (measured +2.35 dBTP of
           reconstruction overshoot on a real track) - no
           memoryless stage can fix 1-sample transitions. The
           catcher looks 48 samples ahead, estimates the
           band-limited peak at 4x polyphase positions around each
           output sample, and rides a stereo-linked gain down just
           enough to hold the locked ceiling. When no peak
           threatens, its gain is exactly 1.0 and the stage is
           bit-transparent. Latency: 48 samples, reported honestly.

    LEARN (the crown): press it, play the track for ~3 s, and it
    sets DRIVE / CLIP 1 / CLIP 2 / MIX / OUTPUT to land near -14 LUFS
    integrated with the peaks at the ceiling. While it listens it
    also runs the dry input through two shadow copies of the clip
    chain (at the target thresholds, baseline drive and +8 dB) and
    K-weights those, so the landing is computed from what the
    chain ACTUALLY does to the real programme - an earlier
    sine-probe estimate under-predicted dense material by 4-5 LU
    and overshot every landing on music and voices. Since fix
    round 3 the targets are ABSOLUTE - computed from the
    programme alone, identical from any starting knob state, so
    repeated presses land on the same values and can never
    stack (the family law, blueprint section 3 clarification
    2026-12-03). Since fix round 4 (QUICK-FIX LAW) the five
    LEARN knobs include MIX, landed at 100. 10 s of no-signal
    while listening aborts with nothing applied.

    A-B: two full parameter snapshots are kept; one tap flips
    between the user's sound (A) and the other set (B - seeded from
    the LEARN result when one exists). Snapshots persist in the
    session state and are sanitised on restore.

    BYPASS is bit-identical to the input. The all-off state
    (DRIVE 0, CLIP 1 / CLIP 2 at max, MIX 100, OUTPUT 0, programme
    under the ceiling) is bit-identical apart from the catcher's
    48-sample delay, which the host compensates. No allocations
    on the audio thread, no shared state between instances.
*/
class TwinClipProcessor final : public juce::AudioProcessor
{
public:
    TwinClipProcessor();
    ~TwinClipProcessor() override = default;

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
    // Latency is the true-peak catcher's 48-sample lookahead,
    // set via setLatencySamples in the constructor / prepare.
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

    // Meters / readouts for the editor and the harness.
    float getInputLevel (int channel) const noexcept;
    float getOutputLevel (int channel) const noexcept;
    float getInputLufs() const noexcept { return inLufsDb.load (std::memory_order_relaxed); }
    float getOutputLufs() const noexcept { return outLufsDb.load (std::memory_order_relaxed); }
    float getOutputPeakDb() const noexcept { return outPeakDb.load (std::memory_order_relaxed); }
    float getClipReductionDb() const noexcept { return clipReductionDb.load (std::memory_order_relaxed); }

    // Learn readouts. Status: 0 = idle, 1 = learning, 2 = applied
    // ("READY - LEARNED! FINISHED"), 3 = nothing heard.
    int getLearnStatus() const noexcept { return learnStatus.load (std::memory_order_relaxed); }
    float getLearnMeasuredLufs() const noexcept { return learnMeasuredLufs.load (std::memory_order_relaxed); }
    float getLearnElapsedSeconds() const noexcept { return learnElapsedSeconds.load (std::memory_order_relaxed); }
    bool consumeLearnAutoFinalized() noexcept
    {
        return learnAutoFinalized.exchange (false, std::memory_order_relaxed);
    }

    // Presets. applyPreset writes through the APVTS parameter route
    // (the way a host drives the parameters).
    static constexpr int numPresets = 5;
    static const char* presetName (int index) noexcept;
    void applyPreset (int index);
    int getCurrentPreset() const noexcept { return currentPreset; }

    // A-B compare.
    void toggleAB();
    bool isShowingB() const noexcept { return abShowingB; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // The parameters LEARN sets, in chain order, and the full set
    // A-B snapshots (every continuous control).
    static constexpr int numLearnKnobs = 5;
    static constexpr const char* learnKnobIds[numLearnKnobs] = { "drive", "clip1", "clip2", "mix", "output" };
    static constexpr int numSnapshotParams = 5;
    static constexpr const char* snapshotIds[numSnapshotParams] =
        { "drive", "clip1", "clip2", "mix", "output" };

    // AUTO CEILING (Gutta's order, 2026-12-07): the ceiling is
    // LOCKED at -1.0 dBFS true peak, and it is a CONSTANT, not a
    // control. The user never dials it: LEARN lands the peaks at
    // it, and even with LEARN never pressed the final safety
    // stage always enforces it, no matter how the knobs are set.
    // The DSP reads this constant directly.
    //
    // The first build ALSO carried a "ceiling" APVTS parameter,
    // pinned back to -1.0 on prepare/restore - and Apple's auval
    // caught it: a host-set value did not survive initialization
    // ("Parameter did not retain set value when Initialized"),
    // AU VALIDATION FAILED. A locked value has no business being
    // a parameter at all, so the parameter was removed outright
    // (2026-12-08). States saved by the first build may carry an
    // orphaned ceiling entry; setStateInformation drops it.
    static constexpr float lockedCeilingDb = -1.0f;

private:
    //==========================================================================
    // ITU-R BS.1770 K-weighting (shelf + RLB high-pass), one stereo
    // pair of biquad chains per measurement path. Coefficients are
    // computed from the published filter definitions at prepare.
    struct KWeight
    {
        void prepare (double sampleRate);
        void reset();
        // Process one sample for one channel, return weighted sample.
        float process (int channel, float x) noexcept
        {
            const int ch = juce::jlimit (0, 1, channel);
            // Shelf then high-pass, Direct Form I.
            const float y1 = b0s * x + b1s * x1[ch] + b2s * x2[ch]
                           - a1s * y1a[ch] - a2s * y2a[ch];
            x2[ch] = x1[ch]; x1[ch] = x;
            y2a[ch] = y1a[ch]; y1a[ch] = y1;
            const float y = b0h * y1 + b1h * y1b[ch] + b2h * y2b[ch]
                          - a1h * y1c[ch] - a2h * y2c[ch];
            y2b[ch] = y1b[ch]; y1b[ch] = y1;
            y2c[ch] = y1c[ch]; y1c[ch] = y;
            return y;
        }
        float b0s=1, b1s=0, b2s=0, a1s=0, a2s=0;
        float b0h=1, b1h=0, b2h=0, a1h=0, a2h=0;
        float x1[2]{}, x2[2]{}, y1a[2]{}, y2a[2]{}, y1b[2]{}, y2b[2]{}, y1c[2]{}, y2c[2]{};
    };

    static float shadowChainSample (float x, float driveGain, float t1, float t2);
    void buildCatcherKernel();
    float catcherRingAt (int ch, long idx) const;
    void updateLearn (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples);
    void finalizeLearn (bool applyResults);
    void resetLearnAccumulators();
    void captureLearnBaselineIfNeeded();
    void turnLearnToggleOff();

    // LEARN glide: learned values glide over 24 blocks (~0.5 s,
    // smoothstepped); a user grab mid-glide wins. Audio-thread only.
    struct LearnGlide { const char* id; float from01; float to01; float last01; };
    static constexpr int kLearnGlideSteps = 24;
    LearnGlide learnGlides[numLearnKnobs];
    int learnGlideCount = 0;
    int learnGlideStepsLeft = 0;
    void startLearnGlide (const char* id, float to01);
    void stepLearnGlide();
    void cancelLearnGlide();

    void snapshotCurrent (float* dest) const;
    void applySnapshot (const float* src);
    static bool snapshotSane (const float* v) noexcept;

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* driveParam = nullptr;
    std::atomic<float>* clip1Param = nullptr;
    std::atomic<float>* clip2Param = nullptr;
    std::atomic<float>* mixParam = nullptr;
    std::atomic<float>* outputParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;

    juce::SmoothedValue<float> driveGainSmooth, outputGainSmooth;

    // Display metering (always-on K-weighted block measurement).
    KWeight inK, outK;
    std::atomic<float> inputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> outputLevel[2] { 0.0f, 0.0f };
    std::atomic<float> inLufsDb { -70.0f };
    std::atomic<float> outLufsDb { -70.0f };
    std::atomic<float> outPeakDb { -70.0f };
    std::atomic<float> clipReductionDb { 0.0f };

    // Display ballistics (fix round 2, 2026-12-07 LUNA findings).
    // The first build published the RAW per-block (10.7 ms) values:
    // the LUFS readouts swung ~5 dB block to block, the PEAK
    // readout plunged tens of dB between blocks, and the CLIP
    // figure jittered - in LUNA the numbers "jumped wild" and the
    // user stopped trusting the plugin ("if they lying to me then
    // they're not working"). The published figures are now proper
    // ballistics: LUFS is a ~3 s short-term K-weighted level (leaky
    // integrator, tau 1 s on block energies), PEAK attacks at once
    // and releases at 9 dB/s, CLIP is smoothed both ways (fast
    // attack, slow release - a gain-reduction meter's ballistics).
    // Audio thread only; reset in prepareToPlay.
    double dispInMs = 0.0, dispOutMs = 0.0;
    float dispPeakDbF = -70.0f;
    float dispClipDbF = 0.0f;
    void updateDisplayMeters (double inBlockMs, double outBlockMs,
                              float blockPeakLin, float blockClipDb,
                              int numSamples);

    // Preset + A-B state (persisted, sanitised on restore).
    int currentPreset = 0;
    bool abShowingB = false;
    bool abInitialised = false;
    float abSlotA[numSnapshotParams] {};
    float abSlotB[numSnapshotParams] {};

    // Learned values + the fixed pre-LEARN baseline (persisted
    // for state compatibility; since fix round 3 the LEARN targets
    // are ABSOLUTE - parked thresholds, a fixed reference drive,
    // an output trim solved from the blended measurement - and no
    // longer derive from the baseline, so repeat presses land on
    // the same values from any starting point and cannot stack).
    float learnedValues[numLearnKnobs] {};
    float learnBaseline[numLearnKnobs] {};
    bool hasLearnedValues = false;
    bool hasLearnBaseline = false;

    // Learn state (audio thread, except the published readouts).
    KWeight learnK;
    // Shadow measurement state (see finalizeLearn). Three probes:
    // a FIXED reference drive (6 dB, the factory default - fix
    // round 3; it was the baseline drive, which dragged the solve
    // with the starting knob positions), +8 dB, -8 dB - the LUFS
    // slope is measured in BOTH directions, because backing drive
    // out of heavy clipping falls faster than pushing into it (an
    // upward-only probe over-cut loud masters by ~4 LU, measured
    // on real songs).
    KWeight learnKShadowA, learnKShadowB, learnKShadowC;
    double learnShadowSumA = 0.0, learnShadowSumB = 0.0, learnShadowSumC = 0.0;
    float shadowDriveRefDb = 0.0f, shadowT1Gain = 1.0f, shadowT2Gain = 1.0f;
    // Fix round 3: the same three probes BLENDED with the dry
    // signal - what actually leaves the plugin - so OUTPUT can
    // trim the real output to the target. Fix round 4 (QUICK-FIX
    // LAW): the blend is at the LANDING MIX, which is 100% -
    // LEARN owns MIX now and sets it as part of the landing, so
    // the blended probes and the wet probes measure the same
    // thing, and the trim is solved for the sound that will
    // actually play.
    KWeight learnKShadowMixA, learnKShadowMixB, learnKShadowMixC;
    double learnShadowMixSumA = 0.0, learnShadowMixSumB = 0.0, learnShadowMixSumC = 0.0;
    float shadowMixFrac = 1.0f;

    // True-peak catcher state (audio thread). The kernel spans
    // +-32 samples - the same support as the validated harness
    // meter; a +-16 kernel was measured under-reading square-ish
    // overshoot and under-correcting on real masters.
    static constexpr int catcherLookahead = 48;
    static constexpr int catcherKernelHalf = 32;
    static constexpr int catcherMaxCh = 8;
    static constexpr float catcherTargetDb = lockedCeilingDb - 0.30f;
    float catcherKernel[4][2 * catcherKernelHalf] {};
    std::vector<float> catcherRing[catcherMaxCh];
    int catcherRingMask = 0;
    std::vector<float> catcherIntervalGain;
    long catcherInCount = 0, catcherBlockStart = 0;
    float catcherEnv = 1.0f;
    float catcherAttackCoeff = 0.0f, catcherReleaseCoeff = 0.0f;

    bool learnArmed = false;
    bool learnPrevParam = false;
    double learnWeightedSum = 0.0;   // sum of K-weighted squares, all channels
    double learnSampleCount = 0.0;   // samples per channel
    double learnPeak = 0.0;
    double learnSignalSeconds = 0.0; // time with signal above -60 dBFS
    double learnElapsedTotal = 0.0;  // wall time since the press
    float learnBaseAtPress[numLearnKnobs] {}; // baseline chosen at the press

    std::atomic<int> learnStatus { 0 };
    std::atomic<float> learnMeasuredLufs { 0.0f };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };

    bool prepared = false;
    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TwinClipProcessor)
};
