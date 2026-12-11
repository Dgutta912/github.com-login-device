#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <cmath>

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
        return juce::jlimit (-12.0f, 12.0f, driveDb);
    }

    // Loudness compensation: positive drive adds density, not a
    // loudness leap. Negative drive is plain input trim.
    static float compensationDb (float driveDb)
    {
        const float eff = juce::jmax (0.0f, effectiveDriveDb (driveDb));
        return 12.0f * eff / (eff + 10.0f);
    }

    // WARMTH knob reads threshold-style dB; internally it is the
    // 0..100 knee/bias character (top of knob = 50%). THRESHOLD
    // SEMANTICS (Gutta live, 2026-12-11): lower dB = more bend,
    // so turning WARMTH BACKWARD (counterclockwise, more
    // negative) raises the character % and makes the face;
    // forward (toward 0) is fine. Pepper out-of-box threshold
    // -4.0 dB near 3 o'clock = our factory WARMTH -4.0 (18%).
    static float warmthPctFromDb (float warmthDb)
    {
        return juce::jlimit (0.0f, 100.0f, -warmthDb / 22.2f * 100.0f);
    }
    static float warmthDbFromPct (float warmthPct)
    {
        return -juce::jlimit (0.0f, 100.0f, warmthPct) / 100.0f * 22.2f;
    }

    // MIXTAPE face (Gutta, 2026-12-10: "Mixtape is the heat
    // clip"): the middle knob is WARMTH - knee/threshold
    // character. Warmth 0 = hard, late bend at the ceiling;
    // warmth 100 = wide soft knee, shaper threshold 0.4 dB under
    // the ceiling, rounds early like tape. The weld/tamer
    // ceiling (the THRESHOLD promise) never moves with warmth.
    static float kneeForWarmth (float warmthPct, float driveDb = 0.0f)
    {
        // Base knee grows with drive (the pepper re-voice law);
        // WARMTH scales it: 0 = 65% of base (hard), 100 = 145%
        // (wide soft). Factory warmth 40 sits near the old face.
        const float base = juce::jlimit (0.30f, 0.75f, 0.30f + (juce::jlimit (0.0f, 12.0f, driveDb) / 12.0f) * 0.45f);
        const float scale = 0.65f + 0.80f * juce::jlimit (0.0f, 100.0f, warmthPct) / 100.0f;
        return juce::jlimit (0.12f, 0.80f, base * scale);
    }
    static float thresholdDb (float ceilingDb, float warmthPct)
    {
        return ceilingDb - 0.4f * juce::jlimit (0.0f, 100.0f, warmthPct) / 100.0f;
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

    // MIXTAPE FACES (Gutta 2026-12-11, pepper face photos): the
    // mascot FACE reacts in five states like the pepper ladder,
    // driven by the same measured distortion activity:
    //   1 COOL grin (baked art; factory / silence / bypass)
    //   2 OH              (getting warm, still right)
    //   3 TEETH CLENCHED, eyes squeezed (too hot begins)
    //   4 WORRIED / SIDE-EYE (hotter still)
    //   5 FIRE / TERRIBLE (flames + glow ONLY here)
    // Edges sit inside the three fire readings: RIGHT splits
    // cool/oh at 0.04, TOO HOT splits clenched/worried
    // at 0.25, TERRIBLE (0.48) is the fire face. Downward
    // hysteresis 0.02 in updateMeter so faces never flicker.
    static constexpr float faceEdge[4] = { 0.04f, fireRightMax, 0.25f, fireHotMax };
    static int faceStateForActivity (float a)
    {
        return a < faceEdge[0] ? 1 : a < faceEdge[1] ? 2
             : a < faceEdge[2] ? 3 : a < faceEdge[3] ? 4 : 5;
    }
    float getClipActivity() const { return clipActivity.load(); }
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
    std::atomic<int> faceState { 1 }; // 1 cool .. 5 fire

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
    static constexpr float safetyKnee     = 0.12f;
    static constexpr float weldKnee       = 0.12f;

    // True-peak tamer tuning: frozen to the measured-best value from
    // the workshop variant sweep (see REPORT.md).
    static constexpr float finalMarginDb = 0.65f;

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParams();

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
    int meterFace = 1;             // mascot face 1 cool .. 5 fire
    double meterSilenceSecs = 0.0; // time since the input last had signal
    void updateMeter (float blockActivity, float inputPeak, int numSamples);

    Fifo dlyL, dlyR, reqGain;      // delayed audio + required-gain stream
    juce::dsp::Oversampling<float> weldOversampler { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple };
    juce::AudioBuffer<float> detScratch; // detector copy of the welded block
    int tamerDelay = 50;           // detector latency + lookahead, set in prepare
    int tamerLookahead = 48;       // ~1 ms, set in prepare
    float tamerGain = 1.0f;
    float tamerCeiling = 0.0f;     // finalC of the most recent block

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipProcessor)
};
