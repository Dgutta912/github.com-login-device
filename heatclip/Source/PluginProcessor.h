#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <cmath>
#include "BundleHandshake.h"
#include "CanonicalMeasure.h"

//==============================================================================
// GUTTA MIXTAPE - soft clipper (formerly Heat Clip; AU code/bundle kept).
//
// Signal chain (the "ceiling locked" restructure, 2026-12-09;
// BEHAVIOUR re-voiced 2026-12-10 to model the pro benchmark -
// Cymatics CHILI CLIP, Gutta's order: "y'all need to model that
// chili pepper functions"):
//   DRIVE (tapered pre-gain, see effectiveDriveDb)
//         -> oversampled soft-knee shaper at CEILING
//         -> loudness compensation (see compensationDb) + OUTPUT gain
//         -> oversampled safety shaper at CEILING (unity drive, margin
//            under) -> hard clamp -> decimation
//         -> BASEBAND SAMPLE WELD: soft shaper at CEILING (weld margin
//            under) -> hard clamp. No sample can pass after this.
//         -> TRUE-PEAK TAMER: lookahead gain stage whose 4x FIR
//            detector measures inter-sample peaks; it only turns the
//            volume down, smoothly, so the true peak lands under
//            CEILING too (final margin under).
// Decimation ringing can bounce a bounded oversampled signal back over
// the line on sharp programme, so the weld and tamer sit after it.
class GuttaHeatClipProcessor : public juce::AudioProcessor
{
public:
    GuttaHeatClipProcessor();
    ~GuttaHeatClipProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    // v1.0.2: release is a no-op on purpose. State is preserved so a
    // same-rate re-prepare (stop/start, buffer change) continues from
    // the FIFO/oversampler state instead of punching a silence hole.
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "GUTTA MIXTAPE"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // The pasted design's shaper, verbatim.
    static float shapeSample (float x, float driveLin, float ceilingLin, float knee);

    // The whole static chain (tapered drive -> shaper -> compensation
    // + output gain -> safety shaper -> weld -> tamer clamp), exactly
    // as processBlock computes it once the smoothers settle. The
    // editor draws THIS curve; the tests measure THIS curve.
    static float transferSampleDb (float x, float driveDb, float ceilingDb,
                                   float outputDb, float warmthPct = 50.0f);

    // PEPPER NUMBER LAW (Gutta head-to-head 2026-12-11): same
    // pointer spot = same number as CHILI CLIP. DRIVE top = 0.0 dB
    // (range -12..+12), WARMTH top = -11.1 dB (range -22.2..0,
    // dB not %), OUT 3 o'clock (80% of sweep) = 0.0 dB
    // (range -26..+6). DRIVE is truthful input gain in dB.
    static float effectiveDriveDb (float driveDb)
    {
        return juce::jlimit (-24.0f, 24.0f, driveDb);
    }

    // NO loudness compensation (2026-12-11 fix: compensation
    // cancelled the DRIVE knob - Gutta: "does nothing to clip").
    // Pepper-true: input gain is input gain, threshold is the
    // clip ceiling, OUT is post gain. Kept as a named zero so
    // old call sites/tests read honestly.
    static float compensationDb (float) { return 0.0f; }

    // WARMTH = pepper THRESHOLD, the actual clip ceiling in dB
    // (2026-12-11 fix; before it only nudged a knee 0.4 dB under
    // a hidden -1 ceiling, so the knob did almost nothing).
    // Range -60..0 dB, skewed taper: straight up = -11.1 dB,
    // factory -4.0 near 3 o'clock, max 0.0 (pepper video).
    // Second readout = threshold linear amplitude (pepper:
    // -11.1 dB / 0.28, -4.0 / 0.63, -51.8 / 0.00).
    static float warmthLinear (float warmthDb)
    {
        return juce::Decibels::decibelsToGain (juce::jlimit (-60.0f, 0.0f, warmthDb));
    }
    static float warmthPctFromDb (float warmthDb) // legacy helper: % of ceiling removed
    {
        return juce::jlimit (0.0f, 100.0f, (1.0f - warmthLinear (warmthDb)) * 100.0f);
    }
    static float warmthDbFromPct (float warmthPct)
    {
        return juce::Decibels::gainToDecibels (juce::jlimit (0.001f, 1.0f, 1.0f - warmthPct / 100.0f));
    }

    // MIXTAPE face (Gutta, 2026-12-10: "Mixtape is the heat
    // clip"): the middle knob is WARMTH - knee/threshold
    // character. Warmth 0 = hard, late bend at the ceiling;
    // warmth 100 = wide soft knee, shaper threshold 0.4 dB under
    // the ceiling, rounds early like tape. The weld/tamer
    // ceiling (the THRESHOLD promise) never moves with warmth.
    // Knee widens as threshold drops (pepper curve bends hard
    // and round when THRESHOLD is dragged down; near 0 dB it is
    // a tighter, later shave).
    static float kneeForWarmth (float warmthDb, float driveDb = 0.0f)
    {
        const float depth = juce::jlimit (0.0f, 1.0f, -warmthDb / 30.0f);
        const float push  = juce::jlimit (0.0f, 1.0f, juce::jmax (0.0f, driveDb) / 24.0f);
        return juce::jlimit (0.15f, 0.75f, 0.22f + 0.38f * depth + 0.15f * push);
    }
    // The threshold IS the clip point (pepper semantics).
    static float thresholdDb (float warmthDb)
    {
        return juce::jlimit (-60.0f, 0.0f, warmthDb);
    }
    // AUDIBLE FLOOR (Gutta LUNA 2026-12-11: middle knob turned
    // back, "sound cut out" - cap was WARMTH+OUT, so -60
    // capped output at -60 dB = silence). Below WARMTH -14
    // the shaper still squashes at the threshold (burnt face
    // at the end unchanged) but makeup gain lifts the result
    // back to a -14 dB peak floor: crushed and audible, never
    // dead. Above -14 pepper behaviour is untouched.
    static float warmthMakeupDb (float warmthDb)
    {
        return juce::jmax (0.0f, -14.0f - thresholdDb (warmthDb));
    }
    // OUT AUDIBLE FLOOR (Gutta LUNA 2026-12-11: OUT turned
    // all the way back, sound cut out - "not part of the
    // design"). OUT range is now -12..+6 dB (skew taper keeps
    // 3 o'clock = 0.0), and a combined peak floor at -18 dB
    // means WARMTH-end + OUT-end together still cannot kill
    // the sound: makeup lifts only the part below the floor.
    static float effectiveOutputDb (float outputDb)
    {
        return juce::jlimit (-12.0f, 6.0f, outputDb);
    }
    static float floorMakeupDb (float warmthDb, float outputDb)
    {
        const float base = juce::jmax (thresholdDb (warmthDb), -14.0f)
                         + effectiveOutputDb (outputDb);
        return juce::jmax (0.0f, -18.0f - base);
    }
    static float capDb (float warmthDb, float outputDb)
    {
        return juce::jmin (0.0f, juce::jmax (thresholdDb (warmthDb), -14.0f)
                                 + effectiveOutputDb (outputDb)
                                 + floorMakeupDb (warmthDb, outputDb));
    }

    //==========================================================================
    // Mascot readout (the cassette IS the meter - Gutta's Chili-Clip
    // law). clipActivity is a smoothed DISTORTION RATIO: RMS of what
    // the shapers removed, relative to RMS of the signal itself -
    // real audible clipping amount on programme, not raw drive.
    // (Before 2026-12-10 it was worst-sample bend, which saturated
    // on any hot programme: "mine's on fire and that chili still
    // sitting over there cool as hell.") The fire reads THREE ways
    // only (Gutta - "right, too hot or just terrible"), each zone
    // wearing one cassette face:
    //   zone 0 IDLE (silence)   sprite 0
    //   zone 1 RIGHT            sprite 2 (WARM - small hand flame)
    //   zone 2 TOO HOT          sprite 5 (HOT - flames up)
    //   zone 3 TERRIBLE         sprite 7 (SLAMMED - fully on fire)
    // Zone edges on the distortion ratio (measured on Gutta's
    // masters + sine THD, see REPORT.md section 11):
    static constexpr float fireRightMax = 0.10f; // RIGHT below this
    static constexpr float fireHotMax   = 0.48f; // recalibrated 2026-12-10 MIXTAPE warmth knee // TERRIBLE at/above this

    // MIXTAPE FACES (Gutta 2026-12-11: SIX faces, pepper video):
    //   1 COOL grin   2 OH   3 TEETH CLENCHED   4 WORRIED
    //   5 SPIRAL/DIZZY (threshold dragged way down)
    //   6 FIRE / TERRIBLE (flames ONLY here)
    // Face reacts EARLY, pepper-style: knob heat (DRIVE minus
    // WARMTH threshold) drives it the instant a knob moves -
    // factory 0.0/-4.0 = heat 4.0 COOL, slightest touch past
    // straight-up squinches to OH, teeth ~heat 10 (pepper:
    // THRESH -12.4 teeth), worried ~16 (INPUT 14.3), fire
    // ~25.5 (INPUT 22.2 on fire). WARMTH under -28 = SPIRAL
    // (pepper THRESH -51.8 spiral eyes) unless drive is also
    // slammed into fire. OUT never moves the face (pepper).
    // Face = KNOB HEAT ONLY (Gutta video 2026-12-11 17:41:
    // factory 0.0/-4.0/+0.0 danced cool<->OH on programme
    // peaks when activity could raise it). Activity still
    // drives fire zone/meter, never the mascot face.
    static int faceForKnobs (float driveDb, float warmthDb)
    {
        const float heat = driveDb - warmthDb;
        // Gutta six-face order: 1 cool thumbs-up, 2 smirk,
        // 3 OH (new), 4 grin flames, 5 angry fire,
        // 6 burnt spiral (2nd knob WARMTH to end ONLY).
        if (warmthDb < -28.0f) return 6; // burnt spiral
        return heat < 4.3f ? 1 : heat < 8.0f ? 2 : heat < 11.5f ? 3
             : heat < 16.0f ? 4 : 5;
    }
    static constexpr float faceEdge[5] = { 0.05f, 0.15f, 0.30f, 0.50f, 0.65f };
    static int faceStateForActivity (float a)
    {
        return a < 0.05f ? 1 : a < 0.12f ? 2 : a < 0.20f ? 3
             : a < 0.35f ? 4 : 5; // 6 burnt is knob-only
    }
    float getClipActivity() const { return clipActivity.load(); }
    bool getSignalPresent() const { return signalPresent.load(); }
    int getMascotState() const { return mascotState.load(); }
    int getFireZone() const { return fireZone.load(); }
    int getFaceState() const { return faceState.load(); }

    std::atomic<float> clipActivity { 0.0f };
    // Live graph dot: last block in/out peaks (linear).
    std::atomic<float> inLevel { 0.0f }, outLevel { 0.0f };
    float getInLevel() const { return inLevel.load(); }
    float getOutLevel() const { return outLevel.load(); }
    std::atomic<int> mascotState { 0 };
    std::atomic<int> fireZone { 0 };
    std::atomic<int> faceState { 1 }; // 1 cool .. 6 fire
    std::atomic<bool> signalPresent { false }; // idle silence = cool, no dancing

    static float safetyCeilingLin (float ceilingLin)
    {
        return ceilingLin * juce::Decibels::decibelsToGain (-safetyMarginDb);
    }

    static float weldCeilingLin (float ceilingLin)
    {
        return ceilingLin * juce::Decibels::decibelsToGain (-weldMarginDb);
    }

    static float finalCeilingLin (float ceilingLin)
    {
        return ceilingLin * juce::Decibels::decibelsToGain (-finalMarginDb);
    }

    static constexpr float safetyMarginDb = 0.15f;  // oversampled safety stage
    static constexpr float weldMarginDb   = 0.15f;  // baseband sample weld
    static constexpr float safetyKnee     = 0.02f;
    static constexpr float weldKnee       = 0.02f;

    // True-peak tamer tuning: frozen to the measured-best value from
    // the workshop variant sweep (see REPORT.md).
    static constexpr float finalMarginDb = 0.65f;

    juce::AudioProcessorValueTreeState apvts;

    // BRAIN (2026-12-20): handshake read/adopt only. Canonical
    // fingerprint measured read-only off the raw input; tempo/key
    // adopted from the bundle handshake and genre from Precise
    // (sole genre publisher) ONLY on fingerprint match. Adoption
    // never moves a knob or touches DSP: solo sound is identical
    // with or without brothers in the chain.
    void checkBrainAdoption(); // message thread (editor timer)
    std::atomic<bool> brainAdopted { false };
    std::atomic<int> brainBpm { 0 }, brainKeyRoot { -1 };
    std::atomic<bool> brainKeyMinor { true }, brainUnsure { true };
    std::atomic<int> brainGenre { 0 }; // 0 none 1 RAP 2 R&B 3 ALL
    juce::String brainGenreName() const
    { return brainGenre.load() == 1 ? "GUTTA RAP"
           : brainGenre.load() == 2 ? "GUTTA R&B"
           : brainGenre.load() == 3 ? "ALL GENRES" : ""; }
    gutta_hs::Fingerprint brainFingerprint() const
    { return { fpLow.load(), fpHigh.load(), fpMud.load(),
               fpSide.load(), fpCrest.load(), fpPresent.load() }; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParams();
    gutta_canon::Measure canonFp; // audio thread only, read-only tap
    double canonSr = 0.0;
    long long canonSnapSamples = 0, silenceSamples = 0;
    std::atomic<float> fpLow{-1}, fpHigh{-1}, fpMud{-1}, fpSide{-1}, fpCrest{0};
    std::atomic<bool> fpPresent { false };
    void snapshotCanonFp();

    // FIR halfband oversampling: the IIR polyphase variant rings several
    // dB past the bound on square/hot programme when it decimates; the
    // FIR equiripple's step response is far tamer (measured, see REPORT).
    juce::dsp::Oversampling<float> oversampler { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple };
    juce::SmoothedValue<float> driveSmoothed, ceilingSmoothed, outputSmoothed, threshSmoothed;
    juce::SmoothedValue<float> ceilingBaseSmoothed; // baseband rate, sample weld

    //--- True-peak tamer (stage D) state -----------------------------------
    // Sample-stream FIFOs (preallocated in prepareToPlay, memmove
    // compaction, zero allocation in processBlock).
    struct Fifo
    {
        std::vector<float> data;
        int head = 0, count = 0;
        void reset (int capacity) { data.assign ((size_t) capacity, 0.0f); head = 0; count = 0; }
        void clear() { head = 0; count = 0; }
        int size() const { return count; }
        float at (int i) const { return data[(size_t) (head + i)]; }
        void push (float v)
        {
            if (data.empty()) return; // never write out of bounds
            if (count >= (int) data.size()) // full: drop oldest, never overflow
            {
                ++head; --count;
                if (count == 0) head = 0;
            }
            if (head + count >= (int) data.size()) // compact
            {
                std::memmove (data.data(), data.data() + head, sizeof (float) * (size_t) count);
                head = 0;
            }
            data[(size_t) (head + count)] = v;
            ++count;
        }
        float pop()
        {
            float v = data[(size_t) head];
            ++head; --count;
            if (count == 0) head = 0;
            return v;
        }
    };
    //--- Mascot meter state (audio thread writes, editor reads) ------------
    // Per-block distortion-ratio accumulators (error vs signal power
    // at the main shaper and the safety shaper), accumulated inside
    // the existing loops (no extra passes, no allocation).
    // updateMeter() turns them into the smoothed activity envelope
    // + the hysteresis state machine.
    double meterErr2 = 0.0, meterSig2 = 0.0;     // main shaper
    double meterErr2B = 0.0, meterSig2B = 0.0;   // safety shaper
    float meterEnv = 0.0f;         // smoothed activity 0..1
    int meterState = 0;            // current mascot sprite 0/2/5/7
    int meterZone = 0;             // fire zone 0 IDLE 1 RIGHT 2 TOO HOT 3 TERRIBLE
    int meterFace = 1;             // mascot face 1 cool .. 6 fire
    int faceCandidate = 1;         // pending face (hold timer)
    double faceCandidateSecs = 0.0; // sustained time before switching
    double meterSilenceSecs = 0.0; // time since the input last had signal
    void updateMeter (float blockActivity, float inputPeak, int numSamples);

    Fifo dlyL, dlyR, reqGain;      // delayed audio + required-gain stream
    juce::dsp::Oversampling<float> weldOversampler { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple };
    juce::AudioBuffer<float> detScratch; // detector copy of the welded block
    juce::AudioBuffer<float> dryScratch; // dry copy for the insert fade
    int tamerDelay = 50;           // detector latency + lookahead, set in prepare
    int tamerLookahead = 48;       // ~1 ms, set in prepare
    float tamerGain = 1.0f;
    float tamerCeiling = 0.0f;     // finalC of the most recent block

    //--- v1.0.2 restart-hole + oversize-crash fix state -------------------
    // preparedMaxBlock is the largest block the oversamplers/scratch
    // are sized for; processBlock chunks anything bigger down to it,
    // so an oversize/variable block can never overrun a buffer.
    // A same-rate re-prepare preserves ALL DSP state (oversamplers,
    // FIFO, smoothers, meter): stop/start continues the stream with
    // no zero-primed silence hole. A fresh insert / rate change has
    // no history to preserve, so it arms a latency-length dry->wet
    // fade: the first samples are the (ceiling-clamped) dry signal,
    // crossfading to the wet path as its FIFO fills. No hole, no pop.
    double preparedSampleRate = 0.0;
    int preparedMaxBlock = 0;
    int insertFadeTotal = 0;       // samples; 0 = no fade armed
    int insertFadePos = 0;         // samples of fade already played
    void processChunk (juce::AudioBuffer<float>& buffer);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipProcessor)
};
