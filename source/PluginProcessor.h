// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
// juce_dsp (SIMD headers) stays in the .cpp only: including it here
// broke the Mac universal test-target compile (SIMD_CHECK error).
#include <atomic>
#include <memory>
#include <array>
#include <vector>
// FRESH BUILD 2026-12-28: only the two things Gutta sent --
// (1) his C++ reference card (APVTS + live FIR buffer + attachments +
// z-order click-through + FlexBox layout), (2) his technical
// requirements picture. Old Slicer set aside backed up, not deleted.
// CC captions added 2026-12-28 on his order ("CC supposed to be in
// the code"): words roll through the black box first go on play,
// LEARN optional, no typing. His exact face put back 2026-12-28, pictured controls wired.
class GuttaSlicerAudioProcessor : public juce::AudioProcessor,
                                  private juce::AudioProcessorValueTreeState::Listener,
                                  private juce::Timer
{
public:
    GuttaSlicerAudioProcessor();
    ~GuttaSlicerAudioProcessor() override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA SLICER"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Supplied reference: APVTS for thread-safe parameters.
    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> inputLevel { 0 }, outputLevel { 0 }; // meters, audio->editor

    // CC captions: embedded whisper.cpp base.en-q5_1 reads the vocal
    // centre on play, word timestamps roll through the black box.
    // First go on play, LEARN optional, no typing ever.
    struct HeardWord { juce::String text; double start = 0, end = 0; };
    std::vector<HeardWord> heardWords() const;
    void setHeardWords (std::vector<HeardWord>); // state restore / tests
    void startLearn(); // optional: re-read on next audible play
    bool learnIsArmed() const { return learnArmed.load(); }
    bool isLearning() const { return learning.load(); }
    double playPosition() const { return lastPos.load(); }
    std::atomic<int> wordStatus { 0 }; // 0 idle 1 reading 2 words ready 3 not read
    std::atomic<bool> hasWords { false };
    std::atomic<int> wordVersion { 0 }; // editor refetches once per change
    // Paint-on-words: tap effect, tap/drag word. Mark fires its
    // effect on the vocal centre when the playhead crosses it.
    // Beat (stereo side) stays dry; only DOUBLE doubles.
    struct Mark { std::atomic<double> pos { -1.0 }; std::atomic<int> move { -1 }; std::atomic<double> dur { 0.0 }; };
    std::array<Mark, 256> marks;
    std::atomic<int> markCount { 0 }, markVersion { 0 };
    void addMark (double pos, int move, double dur = 0.0);
    void eraseMarkAt (double pos);
    void clearMarks();
    int activeMoveNow() const { return activeMove.load(); }
    void pollTranscribe();       // message thread: apply deferred work
    void maybeChunkTranscribe(); // message thread: 3s first, 6s chunks

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParams();
    void parameterChanged (const juce::String&, float) override; // cutoff: message thread
    void designFir (float cutoffHz);
    void timerCallback() override { maybeChunkTranscribe(); }
    // Supplied reference: FIR + slice ring buffer, preallocated in
    // prepareToPlay, zero allocations in processBlock. The slice/FIR
    // path runs on the vocal centre (mid) only; the stereo side
    // (beat) passes dry, sample-exact.
    struct FirState; // juce_dsp FIR, defined in .cpp (SIMD pimpl)
    std::unique_ptr<FirState> fir;
    juce::AudioBuffer<float> sliceBuffer;
    int writePos = 0, readPos = 0;
    double currentSampleRate = 44100.0;
    // Cached raw pointers: audio thread loads only, never looks up.
    std::atomic<float>* pSliceLen = nullptr;
    std::atomic<float>* pCutoff = nullptr;
    std::atomic<float>* pMix = nullptr;
    std::atomic<float>* pFreeze = nullptr;
    // Pictured-face controls (his plate wired, 2026-12-28):
    std::atomic<float>* pRate = nullptr;    // RATE knob
    std::atomic<float>* pRepeats = nullptr; // REPEATS knob
    std::atomic<float>* pDecay = nullptr;   // DECAY knob
    std::atomic<float>* pOutput = nullptr;  // OUTPUT knob dB
    std::atomic<float>* pAb = nullptr;      // A dry / B effected
    double readPosF = 0.0;                  // fractional slice read
    float decayState = 0.0f;                // DECAY feedback state
    // Effect engine: preallocated vocal-centre capture + snapshot.
    juce::AudioBuffer<float> fxBuffer, snapBuffer;
    int fxWrite = 0, snapLen = 0, fxRemaining = 0, fxElapsed = 0;
    struct PendingFire { int move = -1; int delay = 0; double dur = 0.0; };
    std::array<PendingFire, 16> pendingFires {};
    int pendingFireCount = 0;
    bool restoringState = false;
    std::atomic<int> activeMove { -1 };
    double fxWindowSec = 0.5, pitchPhase = 0.0, autoRatio = 1.0;
    float bpX1 = 0, bpX2 = 0, bpY1 = 0, bpY2 = 0;   // phone/tin biquad
    float lpState = 0.0f, echoState = 0.0f;
    void fireMove (int move, double windowSec);
    float ringDelay (double delaySec) const;
    float snapAt (double frac) const;
    float pitchShift (float mid, double ratio);
    float fxSample (float mid, float& sideAdd, float decayFb, float sliceSec);
    // Caption capture: mono centre resampled to 16k into a preallocated
    // 120s ring on the audio thread (no alloc/lock/IO/thread spawn;
    // it only raises flags the message thread services).
    mutable juce::CriticalSection wordsLock;
    std::vector<HeardWord> words;
    std::vector<float> captionAudio;
    std::atomic<int> captionCount { 0 };
    double captionStartPos = 0.0, captionPhase = 0.0;
    std::atomic<bool> learning { false }, learnArmed { false };
    std::atomic<bool> transcribing { false };
    std::atomic<int> chunkDone { 0 };
    std::atomic<int> learnGeneration { 0 }; // invalidates stale jobs
    std::atomic<bool> pendingWordsClear { false }, pendingTranscribe { false };
    std::atomic<int> pendingFrom { 0 }, pendingGen { 0 };
    std::atomic<bool> pendingAppend { false };
    std::atomic<double> lastPos { -1.0 }, playClock { 0.0 };
    bool wasPlaying = false;
    // Detached whisper job: owns its PCM snapshot + result, never
    // touches this processor. Removal/SR change orphans it by
    // generation instead of join()ing (which hung the host).
    struct TranscribeJob
    {
        std::atomic<bool> done { false }, cancelled { false };
        bool append = false;
        int gen = 0;
        std::vector<HeardWord> clean;
    };
    std::shared_ptr<TranscribeJob> pendingJob;
    void launchTranscribe (int fromSample, bool append);
    void cancelTranscribe();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerAudioProcessor)
};
// DO NOT TOUCH
