#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <cmath>

//==============================================================================
// GUTTA HEAT CLIP - soft/hard clipper.
//
// Signal chain (the "ceiling locked" restructure, 2026-12-09):
//   DRIVE -> oversampled soft-knee shaper at CEILING -> OUTPUT gain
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

    const juce::String getName() const override { return JucePlugin_Name; }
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

    // The whole static chain (shaper -> output gain -> safety shaper ->
    // clamp), exactly as processBlock computes it once the smoothers
    // settle. The editor draws THIS curve; the tests measure THIS curve.
    static float transferSample (float x, float driveLin, float ceilingLin,
                                 float outputLin, float knee);

    static float kneeForDrive (float driveDb)
    {
        return juce::jlimit (0.08f, 0.65f, 0.12f + (driveDb / 24.0f) * 0.45f);
    }

    //==========================================================================
    // Presets (the FINAL face's four buttons, mid row). Each recalls a
    // DRIVE / CEILING / OUTPUT landing; the knobs stay live afterwards.
    // CEILING is -1.0 on all four - the welded ceiling is the point of
    // the plugin; the names argue about heat, not about the wall.
    static const char* presetName (int idx)
    {
        switch (idx)
        {
            case 1: return "TRAP KING";
            case 2: return "PIMP TALK";
            case 3: return "THE KING IS BACK";
            case 4: return "I'M STILL HERE";
            default: return "";
        }
    }

    static void presetLanding (int idx, float& driveDb, float& ceilingDb, float& outputDb)
    {
        switch (idx)
        {
            case 1:  driveDb = 18.0f; ceilingDb = -1.0f; outputDb =  2.0f; break; // TRAP KING - hottest
            case 2:  driveDb =  7.0f; ceilingDb = -1.0f; outputDb =  0.0f; break; // PIMP TALK - smoothest
            case 3:  driveDb = 13.0f; ceilingDb = -1.0f; outputDb =  1.0f; break; // THE KING IS BACK - bold/front
            case 4:  driveDb =  4.0f; ceilingDb = -1.0f; outputDb =  0.0f; break; // I'M STILL HERE - gentlest
            default: driveDb = 18.0f; ceilingDb = -1.0f; outputDb =  2.0f; break;
        }
    }

    // Which preset (1..4) the given knob settings match, 0 = none.
    // The editor's lit button is COMPUTED from the live knob values
    // through this, so the light can never lie: turn any knob off the
    // landing and the light goes out on its own.
    static int presetForSettings (float driveDb, float ceilingDb, float outputDb)
    {
        for (int idx = 1; idx <= 4; ++idx)
        {
            float d, c, o;
            presetLanding (idx, d, c, o);
            if (std::abs (driveDb - d) < 0.06f && std::abs (ceilingDb - c) < 0.06f
                && std::abs (outputDb - o) < 0.06f)
                return idx;
        }
        return 0;
    }

    //==========================================================================
    // Mascot readout (the cassette IS the meter - Gutta's Chili-Clip
    // law). clipActivity is a smoothed 0..1 bend envelope with honest
    // ballistics (fast attack, slow release, no wild jumping);
    // mascotState maps it to the 8 sheet states with hysteresis:
    //   0 IDLE (no signal)  1 CLEAN   2 WARM    3 DRIVE
    //   4 CRUNCH            5 HOT     6 CLIP    7 SLAMMED
    float getClipActivity() const { return clipActivity.load(); }
    int getMascotState() const { return mascotState.load(); }

    std::atomic<float> clipActivity { 0.0f };
    std::atomic<int> mascotState { 0 };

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
    juce::SmoothedValue<float> driveSmoothed, ceilingSmoothed, outputSmoothed;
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
    // Per-block max of the normalised bend the shapers actually did,
    // accumulated inside the existing loops (no extra passes, no
    // allocation). updateMeter() turns it into the smoothed activity
    // envelope + the hysteresis state machine.
    float meterBend = 0.0f;        // max bend this block (normalised)
    float meterEnv = 0.0f;         // smoothed activity 0..1
    int meterState = 0;            // current mascot state 0..7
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
