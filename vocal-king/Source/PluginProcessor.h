#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <array>

//==============================================================================
// Gutta Vocal Ready - a vocal chain that mixes for you:
//   CLEANUP (filter + gate + de-ess) -> TUNE (pitch correction to key/scale)
//   -> TONE (EQ) -> DYNAMICS (compression) -> SPACE (reverb + slap)
//   -> output ceiling. AUTO mode listens to the vocal and dials the
//   Tone / Dynamics / Space amounts by itself.
//==============================================================================

// Simple two-tap crossfading delay-line pitch shifter (per channel).
class PitchShifter
{
public:
    // Run #48: the shifter's window IS its delay. The two crossfaded
    // taps read d1 = phase * window and d2 = (phase + 0.5) * window,
    // each sweeping 0..window as phase cycles, so the mean signal delay
    // is window / 2 (1024 / 2 = 512 samples) while Tune is active and
    // 0 when the signal passes dry (Tune off, or a near-unity ratio).
    // getMeanLatencySamples() measures that from this code - it is not
    // a guessed 1024, and the old hard-coded 1024 latency is gone.
    static constexpr int defaultWindowSamples = 1024;
    void prepare (double sampleRate, int windowSize = defaultWindowSamples);
    void reset();
    void setRatio (float newRatio) { ratio = newRatio; }
    float processSample (float input);
    int getMeanLatencySamples() const { return window / 2; }

private:
    static constexpr int bufferSize = 16384;
    std::array<float, bufferSize> buffer {};
    int writePos = 0;
    double phase = 0.0;
    int window = defaultWindowSamples;
    float ratio = 1.0f;
    double sr = 44100.0;
};

class VocalReadyProcessor : public juce::AudioProcessor,
                            private juce::AudioProcessorValueTreeState::Listener
{
public:
    VocalReadyProcessor();
    ~VocalReadyProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.2; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getParams() { return apvts; }

    // Readouts for the editor
    float getDetectedMidi() const { return detectedMidi.load(); }

    // Learn readouts for the editor (same contract as Gutta Radio Ready's
    // LEARN TRACK). Status: 0 = idle, 1 = learning, 2 = applied
    // ("LEARN SET"), 3 = stopped too short / nothing heard. The applied
    // values are the starting point Learn wrote into the real parameters.
    int getLearnStatus() const { return learnStatus.load(); }
    float getLearnElapsedSeconds() const { return learnElapsedSeconds.load(); }
    float getLearnAppliedCleanup() const { return learnAppliedCleanup.load(); }
    float getLearnAppliedTone() const { return learnAppliedTone.load(); }
    float getLearnAppliedDyn() const { return learnAppliedDyn.load(); }
    float getLearnAppliedSpace() const { return learnAppliedSpace.load(); }
    float getLearnMeasuredLufs() const { return learnMeasuredLufs.load(); }

    // True (once) when a learn pass finalized itself because the host
    // transport stopped; the editor uses it to switch the toggle back off.
    bool consumeLearnAutoFinalized()
    {
        return learnAutoFinalized.exchange (false);
    }

    // Peak level (linear) of the processed output since the last call.
    // Metering tap only - reads the final samples, never alters them.
    float fetchOutputPeak() { return outPeak.exchange (0.0f); }
    float getTargetMidi() const { return targetMidi.load(); }
    bool getAutoActive() const { return autoActive.load(); }
    float getAutoTone() const { return autoTone.load(); }
    float getAutoDyn() const { return autoDyn.load(); }
    float getAutoSpace() const { return autoSpace.load(); }

    // Live spectrum for the editor (Run #42): 8 band levels in dBFS,
    // -70..0, published by the audio thread from a real FFT of the
    // input signal. Analysis only - it never touches the audio.
    static constexpr int spectrumNumBands = 8;
    float getSpectrumBandDb (int band) const
    {
        if (band < 0 || band >= spectrumNumBands) return -70.0f;
        return spectrumBandDb[band].load();
    }

    // Key the last LEARN pass detected on its own (Run #42): -1 means
    // no clear winner was heard yet; otherwise 0..11 (C..B), with
    // scale 0 = Major, 1 = Minor, 2 = Chromatic.
    int getLearnDetectedKey() const { return learnDetectedKey.load(); }
    int getLearnDetectedScale() const { return learnDetectedScale.load(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Run #48: GUTTA presets ("GUTTA Sweet Spot" 0, "GUTTA Trap King" 1,
    // "GUTTA Pimp Talk" 2, "The King Is Back" 3, "GUTTA I'm Still Here" 4).
    // applyPreset cancels any LEARN glide in flight,
    // then writes every preset knob value straight into the APVTS with
    // setValueNotifyingHost (convertTo0to1, the same mechanism
    // finalizeLearn uses), so the knobs visibly move, the change saves
    // with the session, and the values stick. It sets the knobs
    // directly rather than gliding them: the five presets touch 10
    // parameters (plus ride / character), more than the 6-slot LEARN
    // glide holds. Tune stays 0 (OFF) in every preset - no robotic
    // sound. Key / Scale here are only defaults; LEARN still
    // auto-detects the singer's key, and a later finalizeLearn writes
    // its learned values over the preset.
    void applyPreset (int index);

    // Run #48: A-B compare (see PluginProcessor.cpp). A = the user's
    // current settings, B = the learned / preset pro sound. Switching to
    // B snapshots every knob into per-instance storage and applies the
    // learned target (if a LEARN pass has landed, this session or a
    // remembered one - voice memory) or the current preset's values;
    // switching back to A restores the snapshot exactly. The `ab` choice
    // itself persists in the APVTS, and the learned target persists too
    // (voice memory); the A snapshot does NOT persist across reload -
    // after a reload, A has nothing to restore until B is pressed again.
    void setAB (int index);
    int getAB() const { return abCurrent.load(); }

private:
    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float>* cleanupParam = nullptr;
    std::atomic<float>* tuneParam = nullptr;
    std::atomic<float>* keyParam = nullptr;
    std::atomic<float>* scaleParam = nullptr;
    std::atomic<float>* retuneParam = nullptr;
    std::atomic<float>* toneParam = nullptr;
    std::atomic<float>* dynParam = nullptr;
    std::atomic<float>* spaceParam = nullptr;
    std::atomic<float>* autoParam = nullptr;
    std::atomic<float>* outputParam = nullptr;
    std::atomic<float>* learnParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;
    std::atomic<float>* trimParam = nullptr;
    std::atomic<float>* rideParam = nullptr;
    std::atomic<float>* abParam = nullptr;
    std::atomic<float>* characterParam = nullptr;

    double currentSampleRate = 44100.0;

    using Filter = juce::dsp::StateVariableTPTFilter<float>;
    Filter hpf;
    juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>> lowShelf, presence, airShelf, deessBand;

    juce::dsp::Compressor<float> compressor;
    juce::dsp::Reverb reverb;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> slapDelay { 48000 };

    PitchShifter shifterL, shifterR;

    // Pitch detection
    static constexpr int detectSize = 2048;
    std::array<float, detectSize> detectBuffer {};
    int detectPos = 0;
    float smoothedMidi = -1.0f;
    float currentRatio = 1.0f;

    // Gate / de-ess envelopes
    float gateEnv = 0.0f;
    float gateGain = 1.0f;
    float deessEnv = 0.0f;

    // AUTO analysis
    double analysisTimer = 0.0;
    float accRms = 0.0f, accHigh = 0.0f, accPeak = 0.0f, accSib = 0.0f;
    int accCount = 0;
    juce::AudioBuffer<float> scratchA, scratchB;
    float effTone = 50.0f, effDyn = 45.0f, effSpace = 25.0f;

    // Run #45: chain-safety state (audio thread only).
    bool wasBypassed = false;         // flush wet FX once on bypass entry
    bool spaceWasOn = false;          // flush reverb/slap once on Space rising edge
    bool tuneLatencyReported = false; // last latency figure told to the host

    // Run #48: family-standard state (audio thread only, except where noted).
    float rideGainDb = 0.0f;            // smoothed gain-ride correction, clamped to +/-3 dB
    float charLpL = 0.0f, charLpR = 0.0f; // CHARACTER air-tilt one-pole states
    int detectSkip = 0;               // pitch detection runs every 2nd fill
    float lastDetectedMidi = -1.0f;   // returned on skipped detections
    float lastTone01 = -1.0f;         // tone coefficients update only on change

    std::atomic<float> outPeak { 0.0f };

    std::atomic<float> detectedMidi { -1.0f }, targetMidi { -1.0f };
    std::atomic<bool> autoActive { false };
    std::atomic<float> autoTone { 0.0f }, autoDyn { 0.0f }, autoSpace { 0.0f };

    float detectPitch (const float* mono, int numSamples);
    float quantizeToScale (float midiNote, int root, int scaleType);
    void updateAuto (float rms, float highRatio, float crestDb, double blockSeconds);

    // Learn (crown standard): while armed it integrates the same per-block
    // analysis AUTO MIX uses; when the pass ends it writes a starting
    // point into the real CLEANUP / TONE / DYNAMICS / SPACE parameters.
    void updateLearn (float rms, float highRatio, float crestDb, double blockSeconds);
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

    // Live spectrum analysis (Run #42): feeds the EQ display's animated
    // bars from the real input signal. Copies the input into a FIFO,
    // runs a 1024-point FFT when it fills, and publishes 8 smoothed
    // band levels. Analysis only - no latency, no audio change.
    void feedSpectrum (const juce::AudioBuffer<float>& buffer, int numChannels);
    void runSpectrumFft();

    // Learn state (audio thread, except the published readouts)
    bool learnArmed = false;
    bool learnPrevParam = false;
    bool learnWasPlaying = true;
    double learnSignalSeconds = 0.0;
    double learnSilenceSeconds = 0.0;   // consecutive silence while armed (Run #39)
    double learnRmsSum = 0.0, learnHighSum = 0.0, learnCrestSum = 0.0;
    int learnBlocks = 0;
    float learnFloorRms = 0.0f;   // quietest present block (room tone), 0 = none heard

    std::atomic<int> learnStatus { 0 };
    std::atomic<float> learnElapsedSeconds { 0.0f };
    std::atomic<bool> learnAutoFinalized { false };
    std::atomic<float> learnAppliedCleanup { 0.0f }, learnAppliedTone { 0.0f },
                       learnAppliedDyn { 0.0f }, learnAppliedSpace { 0.0f };
    std::atomic<float> learnMeasuredLufs { 0.0f };

    // Key auto-detection (Run #42, listen-only): while a LEARN pass is
    // armed, every detected pitch votes for its pitch class. finalizeLearn
    // picks the root + scale whose notes cover the most votes and writes
    // them into the Key / Scale parameters - it never retunes the vocal
    // itself. No votes, or no clear winner, leaves Key / Scale alone.
    float learnPitchHist[12] {};
    int learnPitchVotes = 0;
    std::atomic<int> learnDetectedKey { -1 };
    std::atomic<int> learnDetectedScale { 1 };

    // Run #48: LEARN target kept for A-B's B side and for VOICE MEMORY
    // (BLUEPRINT §3). Written by finalizeLearn on the audio thread,
    // read by setAB on the UI thread, hence atomics. It IS persisted
    // across reload (VoiceMemory in the state XML, see
    // getStateInformation / setStateInformation), so the memory - and
    // the 50/50 refinement in finalizeLearn - works across sessions.
    // learnPassCount counts landed LEARN passes remembered for this voice.
    std::atomic<bool> hasLearnedTarget { false };
    std::atomic<int> learnPassCount { 0 };
    std::atomic<float> learnedCleanup { 0.0f }, learnedTone { 0.0f },
                       learnedDyn { 0.0f }, learnedSpace { 0.0f },
                       learnedOutput { 0.0f };
    std::atomic<int> learnedKey { 9 };
    std::atomic<int> learnedScale { 1 };

    // Run #48: A-B snapshot (UI thread only - setAB is called from the
    // editor - and never persisted: see setAB above).
    struct ABSnapshot
    {
        float cleanup = 0.0f, tune = 0.0f, key = 9.0f, scale = 1.0f,
              retune = 70.0f, tone = 50.0f, dynamics = 45.0f, space = 25.0f,
              autoMix = 1.0f, output = 0.0f, trim = 0.0f, ride = 25.0f,
              character = 50.0f, preset = 0.0f;
    };
    ABSnapshot abSnapshot {};
    bool abHasSnapshot = false;
    std::atomic<int> abCurrent { 0 };

    // Run #48: true while the user has explicitly moved RIDE /
    // CHARACTER (tracked by parameterChanged, below). applyPreset only
    // writes their 25 / 50 defaults while the matching flag is false.
    // internalParamWrite is set while applyPreset / finalizeLearn /
    // restoreABSnapshot write parameters themselves, so those system
    // writes are never mistaken for a user move.
    std::atomic<bool> rideUserSet { false };
    std::atomic<bool> characterUserSet { false };
    std::atomic<bool> internalParamWrite { false };

    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void writeParamValue (const char* id, float value);
    float readParamValue (const char* id);
    void snapshotAB();
    void restoreABSnapshot();
    void applyLearnedTarget();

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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalReadyProcessor)
};
