#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <vector>

//==============================================================================
/**
    DGUTTA Gutta Golden Ears - a working channel strip with an ear
    trainer built in (Gutta's idea, 2026-12-09: "the plugin I was
    trying to make have all this in one" - one box that mixes the
    record AND trains the ears on it at the same time).

    Signal chain (stereo / mono, no sidechain):

        input
        -> TRAINER BOOST (only while a Frequency Hunt round is
           live AND the user is listening to B: a +7 dB peaking
           boost at the secret band, crossfaded so A/B flips never
           click; contributes exactly 0.0 when the round is idle,
           so the strip path is bit-transparent to the trainer)
        -> EQ: low shelf 150 Hz / peaking 900 Hz / peaking 3.2 kHz
           (three honest band gains - the BALANCE - drawn as one
           smooth curve). The face carries ONE EQ knob, exactly as
           the approved design draws it (-12..+12 printed): the
           knob scales the balance, effective = balance x
           (1 + eq/12) - centre 0 = the balance exactly as LEARN /
           presets set it, +12 = double, -12 = flat. LEARN and
           presets own the balance and land the EQ knob on 0.
        -> AIR: high shelf 10 kHz
        -> SAT: tanh saturation, blended so 0 is exactly dry
        -> COMP: feedforward compressor, FET or OPTO character
           (measurably different attack / release), auto makeup,
           a gain-reduction meter that tells the truth
        -> CLIP: soft clipper (identity at 0)
        -> OUTPUT trim
        -> CEILING safety soft clamp (identity below -4 dBFS)
        -> TRUE-PEAK CATCHER: 48-sample lookahead, polyphase
           kernel peak estimation, stereo-linked gain that is
           exactly 1.0 when no peak threatens. Latency 48 samples,
           reported honestly. The locked ceiling is -1.0 dBFS true
           peak - a CONSTANT, never a control (Twin Clip's auval
           lesson: a locked value has no business being a parameter).

    LEARN (the crown): press it, play the track ~3 s. It analyses
    the dry input (K-weighted loudness, a 4-band balance bank,
    crest, peak), computes ABSOLUTE strip settings from the
    programme alone - identical landings from any starting knob
    state, repeat presses can never stack (family law) - and
    solves OUTPUT against a shadow copy of the strip running on
    the same programme, so the trim is measured, not guessed.
    It owns every strip control it needs (QUICK-FIX LAW). It
    never switches the comp mode - the user picks the model,
    LEARN tunes it. 10 s of no signal aborts with nothing applied.

    EAR TRAINING - FREQUENCY HUNT (spec lock, Gutta 2026-12-09:
    "Build it to hit the same numbers in the video"): the trainer
    secretly boosts one of exactly four bands - 250 / 1k / 4k / 8k.
    A is the original, B is the boosted one. One guess per round,
    instant verdict. Scoring is real computed state, never painted:
      - correct answer: +100 XP. Wrong answer: +0 XP. No other
        XP source exists.
      - SCORE % = correct / answered x 100, exactly.
      - RANK ladder (Master Your Ears names, verbatim):
        Assistant Engineer (0 XP) -> Mix Engineer (300 XP) ->
        Professional Mix Engineer (800 XP) -> Senior Mix
        Engineer (1500 XP) -> Chief Audio Engineer (2500 XP).
    A fresh session starts at SCORE 0%, XP 0, Assistant Engineer.
    Trainer state persists in the session state, sanitised on
    restore like everything else.

    A-B: two full strip snapshots; B is seeded from the LEARN
    result when one exists. BYPASS is bit-identical to the input.
    The all-off state (every strip control neutral, programme
    under the ceiling) is bit-identical apart from the catcher's
    48-sample delay, which the host compensates. No allocations
    on the audio thread, no shared state between instances.
*/
class GoldenEarsProcessor final : public juce::AudioProcessor
{
public:
    GoldenEarsProcessor();
    ~GoldenEarsProcessor() override = default;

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

    // Meters / readouts for the editor and the harness.
    float getInputLufs() const noexcept { return inLufsDb.load (std::memory_order_relaxed); }
    float getOutputLufs() const noexcept { return outLufsDb.load (std::memory_order_relaxed); }
    float getOutputPeakDb() const noexcept { return outPeakDb.load (std::memory_order_relaxed); }
    float getGrDb() const noexcept { return grDb.load (std::memory_order_relaxed); }

    // Fine spectrum for the graph (Pocket standard: 32 log-spaced
    // bands, 60 Hz - 16 kHz), input tap, dB, display ballistics.
    static constexpr int numSpecBands = 32;
    static float specCentreHz (int band) noexcept
    {
        const float t = (float) juce::jlimit (0, numSpecBands - 1, band) / (float) (numSpecBands - 1);
        return 60.0f * std::pow (16000.0f / 60.0f, t);
    }
    float getSpecDb (int band) const noexcept
    { return specDb[juce::jlimit (0, numSpecBands - 1, band)].load (std::memory_order_relaxed); }

    // The honest EQ curve: magnitude response (dB) of the four EQ
    // biquads at the given gains - used by the editor to draw the
    // curve and by the harness to prove the drawn curve is the
    // heard curve (swept-sine measurement must agree).
    static float eqResponseDb (float eqlow, float eqmid, float eqhigh, float air,
                               double sampleRate, double freqHz) noexcept;

    // Learn readouts. Status: 0 = idle, 1 = learning,
    // 2 = applied ("READY - LEARNED! FINISHED"), 3 = nothing heard.
    int getLearnStatus() const noexcept { return learnStatus.load (std::memory_order_relaxed); }
    float getLearnMeasuredLufs() const noexcept { return learnMeasuredLufs.load (std::memory_order_relaxed); }
    // Peak-hold input level (9 dB/s release, same family as
    // the output peak readout) - the editor's honest "is
    // anything coming in?" gate for the LEARN headline and the
    // stall watch (fix round C).
    float getInputPeakDb() const noexcept { return inPeakDb.load (std::memory_order_relaxed); }
    float getLearnElapsedSeconds() const noexcept { return learnElapsedSeconds.load (std::memory_order_relaxed); }
    // The editor's wall clock asks LEARN to settle when the
    // host stops feeding blocks mid-listen (fix round C).
    void requestLearnAbort();
    // Wipe a finished round's verdict (display state + plaque
    // colours) without touching score/XP/history (fix round A).
    void clearTrainVerdict();
    bool consumeLearnAutoFinalized() noexcept
    { return learnAutoFinalized.exchange (false, std::memory_order_relaxed); }

    // Presets (strip settings, applied through the APVTS route).
    static constexpr int numPresets = 5;
    static const char* presetName (int index) noexcept;
    void applyPreset (int index);
    int getCurrentPreset() const noexcept { return currentPreset; }

    // A-B compare.
    void toggleAB();
    bool isShowingB() const noexcept { return abShowingB; }

    //==========================================================================
    // EAR TRAINING - Frequency Hunt. All state is real and is
    // driven through the APVTS trainer parameters by the editor;
    // the getters exist for the editor's readouts and the harness.
    static constexpr int numTrainBands = 4;
    static constexpr float trainBandHz[numTrainBands] = { 250.0f, 1000.0f, 4000.0f, 8000.0f };
    static const char* trainBandName (int band) noexcept;
    static constexpr float trainBoostDb = 7.0f;
    static constexpr int xpPerCorrect = 100;
    static constexpr int numRanks = 5;
    static constexpr int rankThresholdXp[numRanks] = { 0, 300, 800, 1500, 2500 };
    static const char* rankName (int rank) noexcept;
    static int rankForXp (int xp) noexcept
    {
        int r = 0;
        for (int i = 0; i < numRanks; ++i)
            if (xp >= rankThresholdXp[i]) r = i;
        return r;
    }

    bool getTrainActive() const noexcept { return trainActive.load (std::memory_order_relaxed); }
    int getTrainRound() const noexcept { return trainRoundsStarted.load (std::memory_order_relaxed); }
    int getTrainBand() const noexcept { return trainBandAtomic.load (std::memory_order_relaxed); }
    bool getTrainListeningB() const noexcept;
    // Verdict of the last answered round: 0 = none yet,
    // 1 = correct, 2 = wrong. Guess/answer bands valid when > 0.
    int getTrainVerdict() const noexcept { return trainVerdict.load (std::memory_order_relaxed); }
    int getTrainLastGuess() const noexcept { return trainLastGuess.load (std::memory_order_relaxed); }
    int getTrainLastAnswer() const noexcept { return trainLastAnswer.load (std::memory_order_relaxed); }
    int getTrainAnswered() const noexcept { return trainAnswered.load (std::memory_order_relaxed); }
    int getTrainCorrect() const noexcept { return trainCorrect.load (std::memory_order_relaxed); }
    int getTrainXp() const noexcept { return trainXp.load (std::memory_order_relaxed); }
    int getScorePercent() const noexcept
    {
        const int a = getTrainAnswered();
        return a > 0 ? (getTrainCorrect() * 100) / a : 0;
    }
    int getRank() const noexcept { return rankForXp (getTrainXp()); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // The strip controls, in chain order: A-B snapshots and the
    // LEARN landing set cover all of these (comp mode rides along
    // in the snapshot as a float; LEARN never touches it). "eq"
    // is the face's single EQ knob: a scale on the three balance
    // bands (see the class comment), not a fourth band.
    static constexpr int numStripParams = 10;
    static constexpr const char* stripIds[numStripParams] =
        { "eq", "eqlow", "eqmid", "eqhigh", "air", "comp", "sat", "clip", "output", "compmode" };
    static constexpr int numLearnKnobs = 9;
    static constexpr const char* learnKnobIds[numLearnKnobs] =
        { "eqlow", "eqmid", "eqhigh", "air", "comp", "sat", "clip", "output", "eq" };
    // EQ knob scale law: effective band gain = balance x this.
    static float eqScale (float eq) noexcept { return 1.0f + eq / 12.0f; }

    // The ceiling is LOCKED at -1.0 dBFS true peak: a constant,
    // never a parameter (see the class comment).
    static constexpr float lockedCeilingDb = -1.0f;
    static constexpr int catcherLatency = 48;

private:
    //==========================================================================
    // One RBJ biquad, Direct Form I, float state (FIT's recipe).
    // Coefficient makers compute in double and normalise by a0.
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
        // Sets this biquad as an exact pass-through (used when a
        // band's gain is exactly 0, so the all-off state is
        // bit-identical - a 0 dB RBJ peaking/shelf is an allpass
        // in floating point, NOT an identity).
        void setIdentity() noexcept { b0 = 1.0f; b1 = b2 = a1 = a2 = 0.0f; }
        bool isIdentity() const noexcept { return b1 == 0.0f && b2 == 0.0f && a1 == 0.0f && a2 == 0.0f && b0 == 1.0f; }
        static void lowShelf  (Biquad&, double sr, double fc, double slope, double gainDb);
        static void highShelf (Biquad&, double sr, double fc, double slope, double gainDb);
        static void peaking   (Biquad&, double sr, double fc, double q, double gainDb);
        static void bandpass  (Biquad&, double sr, double fc, double q);
        static float magnitudeDb (const Biquad&, double sr, double freqHz) noexcept;
    };

    // ITU-R BS.1770 K-weighting (Twin Clip's recipe).
    struct KWeight
    {
        void prepare (double sampleRate);
        void reset();
        float process (int channel, float x) noexcept
        {
            const int ch = juce::jlimit (0, 1, channel);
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

    //==========================================================================
    // The channel strip as a self-contained DSP unit, so LEARN can
    // run a shadow copy on the same programme and MEASURE what a
    // candidate setting does instead of guessing. Settings are in
    // real units; coefficients are rebuilt by the owner when the
    // smoothed settings move, and interpolated per sample.
    struct StripSettings
    {
        float eqlow = 0.0f, eqmid = 0.0f, eqhigh = 0.0f, air = 0.0f; // dB
        float comp = 25.0f;      // 0..100
        int compMode = 0;        // 0 = FET, 1 = OPTO
        float sat = 10.0f;       // 0..100
        float clip = 20.0f;      // 0..100
        float output = 0.0f;     // dB
    };

    struct StripDSP
    {
        void prepare (double sr);
        void reset();
        void resetToFactory(); // states + smoothed settings back to factory (LEARN's shadow starts every press from the same place)
        void setSettings (const StripSettings& s); // rebuild targets
        void beginFrame(); // advance smoothed settings + coefficients one sample frame
        // Process one sample of one channel (max 2 channels).
        float process (int ch, float x) noexcept;
        float grDbNow = 0.0f; // gain reduction (positive = reducing)

        double sampleRate = 48000.0;
        StripSettings cur;                 // smoothed settings in use
        StripSettings target;
        // Biquads: 0 low shelf, 1 mid peak, 2 high peak, 3 air shelf.
        Biquad eq[4][2];
        float eqCoefCur[4][5] {};          // coefficients in use, per band
        float eqCoefTgt[4][5] {};
        float lastBuiltGains[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; // gains the targets were built from
        bool eqIdentity[4] {};
        bool coefValid = false;
        // Compressor state per channel.
        float detEnv[2] {};                // detector envelope (linear)
        float grEnv[2] {};                 // smoothed gain reduction (dB, >= 0)
        float grAvg = 0.0f;                // slow average GR for makeup
        // Output gain smoothing.
        float outGainCur = 1.0f;
        void rebuildCoefTargets();
        float compGainDb (int ch, float x) noexcept;
    };

    // Fine spectrum bank for the graph: one bandpass per band per
    // channel (Pocket's recipe, Q 1.2, two cascaded sections for a
    // cleaner shape).
    struct SpecBank
    {
        Biquad bp[numSpecBands][2];
        void prepare (double sr);
        void reset();
        float process (int band, int ch, float x) { return bp[band][ch].process (x); }
    };

    // LEARN balance bank: 4 wide bands (two cascaded bandpasses
    // each, FIT's recipe - one section's skirt leaks neighbours).
    struct BalanceBank
    {
        static constexpr int numBands = 4;
        static constexpr float centreHz[numBands] = { 150.0f, 700.0f, 3000.0f, 10000.0f };
        Biquad bp[numBands][2][2];
        void prepare (double sr);
        void reset();
        float process (int band, int ch, float x)
        {
            return bp[band][ch][1].process (bp[band][ch][0].process (x));
        }
    };

    // True-peak catcher (Twin Clip's design): +-32-sample Kaiser
    // kernel, 4 polyphase phases, 48-sample lookahead, stereo
    // linked. Gain is exactly 1.0 when nothing threatens.
    struct Catcher
    {
        void prepare (double sr, int maxBlockSize);
        void reset();
        // Push one frame (up to 2 channels); returns the delayed
        // frame. ch0/ch1 are in/out.
        void processFrame (float& ch0, float& ch1, int numChannels) noexcept;
        double kernel[4][64] {};
        static constexpr int half = 32;
        static constexpr int lookahead = catcherLatency;
        static constexpr float targetDb = lockedCeilingDb - 0.35f;
        std::vector<float> ring[2];
        std::vector<float> reqGain; // per absolute frame index (ring)
        int ringMask = 0;
        long inCount = 0;
        float env = 1.0f;
        float atkCoeff = 0.1f, relCoeff = 0.001f;
        float peakEstFrame (int ch, long centre) const noexcept;
    };

    //==========================================================================
    void updateLearn (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples);
    void finalizeLearn (bool applyResults);
    void resetLearnAccumulators();
    void computeLearnCandidate(); // from the running accumulators
    void turnLearnToggleOff();
    void resetTrainCommandParams();

    // LEARN glide (sibling recipe): learned values glide over
    // ~0.5 s of programme; a user grab mid-glide wins.
    struct LearnGlide { const char* id; float from01; float to01; float last01; };
    LearnGlide learnGlides[numLearnKnobs];
    int learnGlideCount = 0;
    int learnGlideStepsLeft = 0;
    int learnGlideStepsTotal = 24;
    int lastBlockSize = 512;
    void startLearnGlide (const char* id, float to01);
    void stepLearnGlide();
    void cancelLearnGlide();

    void snapshotCurrent (float* dest) const;
    void applySnapshot (const float* src);
    static bool snapshotSane (const float* v) noexcept;
    void startTrainRound();
    void consumeTrainGuess (int guessBand);
    void consumeTrainStartParam();
    void eatTrainCommands(); // bypass path: consume the momentary trainer commands without acting (fix round 2)

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* eqParam = nullptr;
    std::atomic<float>* eqlowParam = nullptr;
    std::atomic<float>* eqmidParam = nullptr;
    std::atomic<float>* eqhighParam = nullptr;
    std::atomic<float>* airParam = nullptr;
    std::atomic<float>* compParam = nullptr;
    std::atomic<float>* compmodeParam = nullptr;
    std::atomic<float>* satParam = nullptr;
    std::atomic<float>* clipParam = nullptr;
    std::atomic<float>* outputParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;
    std::atomic<float>* trainStartParam = nullptr;
    std::atomic<float>* trainAbParam = nullptr;
    std::atomic<float>* trainGuessParam = nullptr;

    StripDSP strip;        // the live chain
    StripDSP shadowStrip;  // LEARN's measuring copy (dry input)
    StripSettings smoothed; // smoothed live settings (audio thread)
    StripSettings lastBuilt; // settings the live coefficients were built from

    Catcher catcher;
    SpecBank specBank;
    BalanceBank balanceBank;
    Biquad trainBoost[2];       // trainer peaking boost, per channel
    float trainBoostMix = 0.0f;  // crossfade 0 = A, 1 = B
    float trainBoostGainDbCur = 0.0f;

    // Display metering (Twin Clip round-2 ballistics: ~3 s
    // short-term LUFS, peak hold with 9 dB/s release).
    KWeight inK, outK;
    std::atomic<float> inLufsDb { -70.0f };
    std::atomic<float> outLufsDb { -70.0f };
    std::atomic<float> outPeakDb { -70.0f };
    std::atomic<float> inPeakDb { -70.0f };
    // Set by the editor when LEARN stalls (fix round C).
    std::atomic<bool> learnAbortRequested { false };
    std::atomic<float> grDb { 0.0f };
    std::atomic<float> specDb[numSpecBands] {};
    double dispInMs = 0.0, dispOutMs = 0.0;
    float dispPeakDbF = -70.0f;
    float dispInPeakDbF = -70.0f;
    float specSmooth[numSpecBands] {};
    void updateDisplayMeters (double inBlockMs, double outBlockMs, float blockPeakLin,
                              int numSamples, double blockDurSec);

    // Preset + A-B state (persisted, sanitised on restore).
    int currentPreset = 0;
    bool abShowingB = false;
    bool abInitialised = false;
    float abSlotA[numStripParams] {};
    float abSlotB[numStripParams] {};

    // LEARN state.
    KWeight learnK, shadowK, shadowInK;
    double learnWeightedSum = 0.0, learnSampleCount = 0.0;
    double shadowWeightedSum = 0.0, shadowSampleCount = 0.0;
    double shadowInputSum = 0.0; // dry input over the shadow's own window (chain-gain solve)
    double learnBandMs[BalanceBank::numBands] {}; // mean-square sums
    double learnPeakLin = 0.0, learnRmsSum = 0.0;
    double learnSignalSeconds = 0.0, learnElapsedTotal = 0.0;
    bool learnArmed = false;
    bool learnPrevParam = false;
    bool shadowRunning = false;
    StripSettings learnCandidate {};
    bool hasLearnedValues = false;
    float learnedValues[numLearnKnobs] {};
    std::atomic<int> learnStatus { 0 };
    std::atomic<float> learnMeasuredLufs { 0.0f };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };

    // Trainer state. Atomics publish to the editor; the plain
    // members are audio-thread working state.
    std::atomic<bool> trainActive { false };
    std::atomic<int> trainBandAtomic { 0 };
    std::atomic<int> trainRoundsStarted { 0 };
    std::atomic<int> trainAnswered { 0 };
    std::atomic<int> trainCorrect { 0 };
    std::atomic<int> trainXp { 0 };
    std::atomic<int> trainVerdict { 0 };
    std::atomic<int> trainLastGuess { -1 };
    std::atomic<int> trainLastAnswer { -1 };
    bool trainPrevStart = false;
    int trainPrevGuess = 0;
    int lastBoostBand = -1;
    juce::Random trainRng;

    bool prepared = false;
    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GoldenEarsProcessor)
};
