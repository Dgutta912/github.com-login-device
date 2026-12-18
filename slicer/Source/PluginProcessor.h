#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <vector>

// GUTTA SLICER v1.0.1 - Gutta's idea: chop/stutter that READS the
// vocal or beat. Waveform across the screen, click/drag the exact
// word, CHOP / DOUBLE CHOP / REVERSE it right there. Kitchen-set
// face (v7 blender-blade knobs). Own code, no other plugin's code.
// Laws: start zero / A / LEARN red, gain-stage -12 first, preset
// mash waits zero/A/red and only LEARN (25s) sets the knobs,
// numbered what+why teaching, centered readable face, slide-resize
// 672x420..1050x656, A dry exact (never reversed) / B chopped,
// AU+VST3 Mac + VST3 Windows, owner copy no lock.
class GuttaSlicerProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    GuttaSlicerProcessor();
    ~GuttaSlicerProcessor() override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA SLICER"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    enum Knob { Rate=0, Repeats, Mix, Length, Decay, Output, NumKnobs };
    static const char* knobId (int k);
    static const char* knobName (int k);
    static const char* knobSub (int k);
    static const char* knobRangeText (int k);
    static const char* rateName (int idx);
    static double rateBeats (int idx);

    static constexpr int numPresets = 20;
    static const char* presetName (int i);
    static const char* presetCategory (int i);
    static const char* presetWhy (int i);
    void applyPreset (int index);
    int currentPreset() const;

    static constexpr double captureSeconds = 16.0;
    static constexpr int numBins = 512;
    float peakBin (int i) const
    { int b = juce::jlimit (0, numBins-1, i);
      return wordLocked.load() ? frozenBins[(size_t) b].load()
                               : bins[(size_t) b].load(); }
    bool isFrozen() const { return frozen.load(); }
    bool isWordLocked() const { return wordLocked.load(); }
    float lockedWordStart() const { return lockedStartFrac.load(); }
    float lockedWordLengthMs() const { return lockedLengthMs.load(); }
    void freezeAndSelect (float startFrac, float lengthMs);
    // One capture at mouse-down; drag only moves the highlight
    // inside that frozen capture, mouse-up locks that exact word.
    void beginWordSelect (float startFrac, float lengthMs);
    void updateWordSelect (float startFrac, float lengthMs);
    void endWordSelect();
    void unfreeze();
    bool transportStopped() const { return transportKnown.load() && ! transportPlaying.load(); }
    void setTransportForTest (bool playing)
    { transportOverride.store (playing ? 1 : 0); }
    void triggerChop (int repeatMultiplier = 1);
    void triggerDoubleChop();
    bool chopActive() const { return playing.load(); }
    float chopProgress() const;
    int lastRepeatCount() const { return lastRepeats.load(); }
    bool lastChopReversed() const { return lastReversed.load(); }
    void setSoloChop (bool on);
    bool soloChopOn() const;
    void setReverse (bool on);
    bool reverseOn() const;
    // UNDO last chop: restores the prior chop + settings exactly.
    bool undoLastChop();
    int chopHistorySize() const { return (int) chopHistory.size(); }
    // Beat-grid snap: selection start/length snap to the RATE
    // division grid at the song tempo.
    void setSnap (bool on);
    bool snapOn() const;
    double gridMs() const; // current snap grid in ms
    // Smart Ear modes: 0 freestyle manual (best presets),
    // 1 whole song listens + suggests, 2 specific words + suggests.
    enum SmartMode { Freestyle=0, SmartSong, SmartWords };
    void setMode (int mode);
    int currentMode() const;
    static const char* modeName (int mode);
    static const char* modeWhy (int mode);
    double songHeardSeconds() const { return songSignal / sr; }

    struct Suggestion { juce::String title, why; int action = 0; };
    enum SuggestionAction { AddReverse=0, AddDouble, AddReverb, AddWatery, AddLockWord };
    std::vector<Suggestion> suggestions() const;
    juce::String applySuggestion (int index);
    juce::String smartEarStatus() const;
    juce::String lastSmartEarAction() const;
    int smartEarActionCount() const { return smartActionCount.load(); }
    juce::String applyAutoReverbTrick();
    juce::String applyWateryTrick();
    juce::String producerLine() const;

    enum class LearnState { Idle, Learning, Learned, NoSignal };
    std::atomic<int> learnState { (int) LearnState::Idle };
    std::atomic<float> learnProgress { 0.0f };
    std::atomic<float> stageDb { 0.0f }, bpm { 90.0f };
    std::atomic<float> inLevelDb { -60.0f }, outLevelDb { -60.0f };
    void startLearn();
    // ZERO law: A/red/all knobs zero, learned + selection cleared,
    // stays zero; LEARN after ZERO is fresh (no instant B/old numbers).
    void zeroAll();
    // LEARN-lock: learned knobs snap back until double-tap takeover;
    // a taken-over knob is the user's and sticks.
    void takeOverKnob (int knob);
    bool knobLocked (int knob) const;
    float matchGainDb() const { return matchDb.load(); }
    void completeLearnForTest (double hitsPerSec);
    juce::StringArray whySteps() const;
    void resetAllForTest();

private:
    void timerCallback() override;
    void finishLearn();
    void captureFrozen();
    void selectFromFrozen (float startFrac, float lengthMs);
    void clearChopAndTails();
    juce::String wordReadout() const;
    void setParam (const char* id, float v);
    void setProducer (const juce::String& s);
    double sr = 44100.0;
    std::vector<float> ring[2];
    int ringSize = 0, writePos = 0;
    std::atomic<float> bins[numBins];
    std::atomic<float> frozenBins[numBins];
    std::vector<float> frozenBuf[2];
    std::atomic<bool> frozen { false };
    std::atomic<bool> wordLocked { false };
    std::atomic<float> lockedStartFrac { 0.5f }, lockedLengthMs { 0.0f };
    bool selectingWord = false;
    std::atomic<bool> transportKnown { false }, transportPlaying { false };
    std::atomic<int> transportOverride { -1 };
    bool wasTransportPlaying = false;
    juce::CriticalSection sliceLock;
    std::vector<float> slice[2];
    float sliceLenMs = 0.0f;
    std::vector<float> playBuf[2];
    std::atomic<bool> playing { false };
    std::atomic<int> lastRepeats { 0 };
    std::atomic<bool> lastReversed { false };
    long long playPos = 0, playTotal = 0;
    int chunkLen = 0, playWordLen = 0, repeatCount = 0;
    float playMix = 0.0f, playDecay = 1.0f, playWatery = 0.0f, mixSmooth = 0.0f;
    struct Comb { std::vector<float> buf; int idx = 0; float lp = 0; };
    struct Allpass { std::vector<float> buf; int idx = 0; };
    Comb combs[2][4]; Allpass allpasses[2][2];
    std::vector<float> wateryBuf[2]; int wateryPos = 0; double lfoPhase = 0;
    double stageSmoothDb = 0, peakHoldDb = -60;
    float abFade = 0, inEnv = 0, outEnv = 0, prevEnv = 0;
    double learnSignal = 0, learnSumSq = 0, learnPeak = 0;
    long learnTransients = 0; bool learnArmed = true;
    long long autoCounter = 0;
    mutable juce::CriticalSection producerLock;
    juce::String producer;
    std::atomic<float>* pRate=nullptr; std::atomic<float>* pRepeats=nullptr;
    std::atomic<float>* pMix=nullptr; std::atomic<float>* pLength=nullptr;
    std::atomic<float>* pDecay=nullptr; std::atomic<float>* pOutput=nullptr;
    std::atomic<float>* pAb=nullptr; std::atomic<float>* pLearn=nullptr;
    std::atomic<float>* pStart=nullptr; std::atomic<float>* pAuto=nullptr;
    std::atomic<float>* pReverse=nullptr; std::atomic<float>* pSolo=nullptr;
    std::atomic<float>* pReverb=nullptr; std::atomic<float>* pWatery=nullptr;
    std::atomic<float>* pPreset=nullptr; std::atomic<float>* pTextSize=nullptr;
    std::atomic<float>* pSnap=nullptr; std::atomic<float>* pMode=nullptr;
    struct ChopState { float rate,repeats,mix,length,decay,output,reverb,watery,start,preset;
                       bool reverse,solo,ab,frozen,wordLocked; int lastRepeats; bool lastReversed;
                       std::vector<float> slice[2], frozenBuf[2]; float sliceLenMs;
                       float frozenBin[numBins]; };
    std::vector<ChopState> chopHistory;
    ChopState captureChopState() const;
    void restoreChopState (const ChopState& s);
    double songSignal = 0; long songTransients = 0; bool songArmed = true;
    float songPeak = 0;
    mutable juce::CriticalSection smartLock;
    juce::String smartLastAction;
    std::atomic<int> smartActionCount { 0 };
    // LEARN-lock state + A/B loudness match
    float learnedVals[NumKnobs] = {0,1,0,25,0,0};
    bool hasLearned = false;
    bool takenOver[NumKnobs] = {false,false,false,false,false,false};
    double dryEnv = 0, wetEnv = 0, matchGain = 1.0;
    std::atomic<float> matchDb { 0.0f };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerProcessor)
};
