// GUTTA SLICER v1.0.13 (simple) — fresh processor, written from spec 2026-12-18.
// One job, kept simple: capture the whole song, drag-mark a word, lock ONE move
// (or one preset) into that word, and it auto-fires on that exact word every
// play / restart / loop. Smart Ear suggests, the user chooses. Nothing else.
#pragma once

#include <JuceHeader.h>
#include <array>
#include <cstdint>
#include <vector>
#include "CaptionWorker.h"

// The five moves. Order is locked by spec: Riser=0.
enum class SlicerMove : int
{
    Riser   = 0, // reversed swell that finishes INTO the word (fires early)
    Chop    = 1, // stutter repeats of the word's front slice
    Double  = 2, // the word, then itself again right behind it
    Reverse = 3, // the word played backwards in its own spot
    Watery  = 4, // underwater chorus, ONLY while the locked word plays
    Screw   = 5, // screwed down: slower + pitched down, same word spot
    Spin    = 6  // spinback stutter, accelerating, same word spot
};
inline constexpr int slicerMoveCount = 7;

struct SlicerPreset
{
    const char* name;
    const char* why;        // plain-English teaching line
    const char* category;   // "VOCAL" or "BEAT"
    SlicerMove  move;
    int    repeats;         // chop/double repeat count
    double rateBeats;       // slice length in beats (chop)
    double decay;           // per-repeat gain falloff 0..1
    double reverb;          // 0..1 wet tail amount
    double watery;          // 0..1 underwater amount (truncates to word)
    bool   reverse;
    double mult;            // output gain multiplier
};

class GuttaSlicerAudioProcessor : public juce::AudioProcessor,
                                  private juce::Timer
{
public:
    GuttaSlicerAudioProcessor();
    ~GuttaSlicerAudioProcessor() override;

    //======================================================================
    // Editor-facing interface (the simple face talks only to this)
    //======================================================================

    // Remembered slices (max 32). Each one: audio + song second + move + preset.
    int         rememberedCount() const;
    double      rememberedSongSeconds (int index) const;
    int         rememberedMove        (int index) const; // SlicerMove, or -1 = none locked yet
    double      rememberedLengthMs    (int index) const; // word length, for drawing its box
    int         rememberedPreset      (int index) const; // 0..19, or -1 = none
    juce::String rememberedLabel      (int index) const;
    void        selectRemembered      (int index);       // make it the marked word
    // Caption words: REAL words read by the Whisper base-q5_1
    // multilingual model on a background thread (any language, as
    // sung, never translated), progressive 30 s windows that keep
    // reading past LEARN's 40 s. Until real words land — or if the
    // shared model file is missing — boxes honestly read WORD 01,
    // WORD 02, ... timing from segmentation, never fake lyrics.
    int         captionCount() const;
    int         captionWindowStart() const; // first of the 16 boxes shown
    double      captionSongSeconds (int index) const;
    double      captionLengthMs    (int index) const;
    juce::String captionLabel      (int index) const;
    int         captionRememberedIndex (int index) const; // locked/picked entry or -1
    void        pickCaptionWord    (int index); // MOVE 1: pick -> yellow
    bool        captionReading() const;         // background word reader busy
    double      captionReadProgress() const;    // 0..1 of captured song read
    bool        captionModelMissing() const;    // honest fallback state
    juce::String captionLanguage() const;       // auto-detected, e.g. "en"
    juce::String captionSource() const;         // "whisper" / "timing" / ""
    void        setCaptionModelFileForTest (const juce::File& file);
    void        unlockRemembered   (int index); // MOVE 3: double-click unlock
    void        unlockMarkedWord();
    juce::String moveTag (int move) const;      // REV / RR^ / CHOP / UNDR ...
    int         lockedCount() const;
    juce::String keyText() const;               // e.g. "F MAJOR", "" until locked
    bool        keyLocked() const;
    bool        keyWasUnsure() const;           // honest: closest key locked

    // Timeline of the captured song.
    double timelineStartSeconds()    const;
    double timelineEndSeconds()      const;
    double timelineDurationSeconds() const;
    double playheadSeconds()         const;
    float  peakAtSongTime (double songSeconds) const;    // 0..1, for drawing bins

    juce::String producerLine() const;                   // one plain teaching line

    // LEARN: listens to ~25 s of real signal, then predicts. Never overwrites
    // a move the user already locked (user-owned stays user-owned).
    void   startLearn();
    static constexpr double learnSignalTargetSeconds = 40.0; // slow read
    int    learnState()    const;  // 0 = idle, 1 = listening, 2 = learned
    double learnProgress() const;  // 0..1
    double bpm()           const;  // AUDIO only: LEARN estimate, 0 until LEARN reads it. Host BPM never used.

    float inLevelDb()  const;
    float outLevelDb() const;

    void zeroAll();          // ZERO: every slice/move/learn cleared, brain kept
    void undoLastChop();     // restores the remembered list from before last change

    // Smart Ear: predicts a move for the marked word and says why.
    // It only suggests — applySuggestion() is the user's choice to lock it.
    juce::String suggestionText() const;
    juce::String suggestionWhy()  const;
    int          suggestedMove()  const; // SlicerMove, or -1
    void         applySuggestion();

    int    markedIndex()    const; // index into remembered, or -1
    bool   isWordLocked()   const; // a word is marked/remembered and ready
    double lockedLengthMs() const;

    int brainUses() const;                       // total locked moves+presets, all time
    int brainMoveUses   (int move)   const;
    int brainPresetUses (int preset) const;

    //======================================================================
    // Marking + locking (drag on the timeline, then pick a move/preset)
    //======================================================================

    // Drag-mark a word at a song time. rememberNow=true commits it straight
    // into the remembered list; false stages it until commitWordSelection().
    void selectWordAtSongTime (double songSeconds, double lengthMs, bool rememberNow);
    void commitWordSelection();

    // Locks the move into the marked word and previews it once.
    // Preset buttons themselves never lock anything — only these two calls do.
    void applyMoveToMarkedWord   (int move);
    void applyPresetToMarkedWord (int presetIndex);

    // The 20 presets: 10 VOCAL + 10 BEAT. Reading these changes nothing.
    static constexpr int presetCount = 24; // 12 VOCAL + 12 BEAT
    static const SlicerPreset& preset (int index);
    juce::String presetName     (int index) const;
    juce::String presetWhy      (int index) const;
    juce::String presetCategory (int index) const;

    // A/B: A = original song untouched, B = learned/locked version.
    void setListenB (bool listenToB);
    bool listeningB() const;

    //======================================================================
    // Silver-face controls (2026-12-19 art): every pictured knob/button
    // is real. Pictured values ARE the fresh-insert defaults:
    // RATE 1/8, REPEATS 4, MIX 65%, LENGTH 250ms, DECAY 85%, OUTPUT +0.0.
    // Rate/Repeats/Length/Decay re-render locked chop-family voices;
    // Mix is the dry/wet crossfade under a firing voice; Output is the
    // final trim. Nothing here touches caption reading.
    //======================================================================
    void   setRateDivision (int index);   // 0=1/32 1=1/16 2=1/8 3=1/4 4=1/2 5=1/1
    int    rateDivision() const;
    double rateBeats() const;             // slice length in beats
    juce::String rateText() const;        // "1/8" etc.
    void   setRepeats (int repeats);      // 1..16
    int    repeats() const;
    void   setMixPercent (double percent);    // 0..100, wet share
    double mixPercent() const;
    void   setKnobLengthMs (double ms);       // 50..1000, word size cap
    double knobLengthMs() const;
    void   setDecayPercent (double percent);  // 0..100, per-repeat falloff
    double decayPercent() const;
    void   setOutputDb (double db);           // -12..+12 final trim
    double outputDb() const;
    void   resetKnobsToPictured();            // double-tap-a-knob law

    // Preset box (AUTO - VOCAL dropdown): click cycles AUTO -> presets
    // -> AUTO. Closed (OPEN off) cycles the 12 VOCAL presets only, as
    // pictured; OPEN on cycles all 24 (VOCAL + BEAT). Cycling with a
    // word marked locks that preset into the word (AUTO locks the
    // Smart Ear suggestion); cycling with no word marked arms the
    // preset so the next marked word locks it. Shift/right-click in
    // the editor cycles backwards.
    int  cyclePresetBox (bool forward = true); // returns selected index, -1 = AUTO
    int  selectedPresetIndex() const;          // -1 = AUTO
    juce::String presetBoxText() const;        // "AUTO - VOCAL" / preset name

    // FREEZE: loops the marked word's locked chop (or its raw front
    // slice at LENGTH if nothing is locked) until pushed again.
    // Needs a marked word; returns the new frozen state.
    bool toggleFreeze();
    bool frozen() const;
    // SOLO CHOP: while on, a firing chop ducks the dry song to silence
    // and plays at full level (Mix bypassed). Pushing it with a marked
    // word previews the chop solo; a marked-but-unlocked word locks
    // CHOP first. Returns the new solo state.
    bool toggleSoloChop();
    bool soloChop() const;
    // AUTO: pictured AUTO: OFF. While on, every newly marked word
    // auto-locks the Smart Ear suggestion (an armed preset still wins)
    // and LEARN finishing auto-locks the marked word. Turning it on
    // with a marked unlocked word locks the suggestion right away.
    bool toggleAutoMode();
    bool autoMode() const;
    // OPEN: opens the full preset box (all 24 cycle, BEAT included)
    // and the expanded Class Is In Session producer steps. Closed =
    // VOCAL-only cycle + short producer line, as pictured.
    bool toggleOpenMode();
    bool openMode() const;

    int activeVoiceCount() const; // queued/playing auto-fire + preview voices
    juce::String handshakeGenre() const; // read-only brother genre (fp/fresh), "" = solo
    bool handshakeTempoUsed() const;     // LEARN adopted brother tempo (fp/fresh)
    int rememberedRenderedFrames (int index) const; // baked voice length, bench/face truth

    //======================================================================
    // Bench/test hooks (harness only; the editor never calls these)
    //======================================================================
    void setTransportForTest (double songSeconds, bool playing, double hostBpm = 0.0);
    // Bench hook: canonical capture fingerprint {low,high,mud,side,
    // crest} (trio CanonicalMeasure maths) as LEARN computes it, so a
    // harness can publish a brother handshake for the same song (or a
    // wrong one) exactly like a brother plugin would.
    bool captureFingerprintForTest (double out[5]) const;
    void setBrainFileForTest (const juce::File& file);
    void flushBrain(); // load-merge + save the shared brain file right now

    //======================================================================
    // AudioProcessor
    //======================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "GUTTA SLICER"; }
    bool acceptsMidi()  const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    struct Remembered
    {
        double songSec = 0.0;
        double lenMs   = 0.0;
        int    move    = -1;   // SlicerMove or -1
        int    preset  = -1;   // 0..19 or -1
        juce::String label;
        std::vector<int16_t> audio;    // interleaved stereo int16, the word itself
        std::vector<float>   rendered; // interleaved stereo float, move/preset baked in
        int    duckFrames = 0;         // dry is ducked for this many frames of the voice
    };

    struct Voice
    {
        int    rememberedIndex = -1;
        size_t posFrames = 0;          // into Remembered::rendered
        int    delayFrames = 0;        // frames to wait inside this block (exact crossing)
        bool   preview = false;
        float  gain = 1.0f;            // pop fade: A/stop ramps this to 0, never a hard cut
        bool   dying = false;
        bool   freezeLoop = false;     // FREEZE voice: loops freezeRendered
    };

    struct Snapshot
    {
        std::vector<Remembered> remembered;
        int marked = -1;
    };

    // --- capture (whole song, int16 stereo, 8-minute cap) ---
    // CPU law v1.0.5: capacity reserved once in prepareToPlay, so the
    // audio thread never allocates growing it; capture runs only when
    // LEARN is listening or the block is new song a word can be marked
    // from (already-captured loop/restart blocks skip capture entirely).
    static constexpr double maxCaptureSeconds = 8.0 * 60.0;
    static constexpr int    binFrames = 1024; // one timeline peak bin
    std::vector<int16_t> capture;             // interleaved stereo
    std::vector<float>   bins;                // peak per binFrames
    double captureStartSec = -1.0;            // song second of capture frame 0
    double nextCaptureSec  = -1.0;            // song second expected next block

    void captureBlock (const juce::AudioBuffer<float>& buffer, double blockStartSec);
    bool extractWordAudio (double songSec, double lenMs, std::vector<int16_t>& out) const;

    struct CaptionWord { double songSec = 0.0; double lenMs = 0.0; juce::String label; };
    std::vector<CaptionWord> captions;
    void buildCaptionsFromCapture(); // timing fallback, caller holds lock
    // --- real-words reader state (v1.0.13) ---
    CaptionWorker captionWorker;
    std::atomic<int> captionGeneration { 0 };
    std::atomic<double> captionProgressAtomic { 0.0 };
    double captionNextWindowSec = -1.0;  // song second to read next (-1 = unset)
    double captionCoveredEndSec = -1.0;  // song second read up to
    double captionWindowEndSec = -1.0;   // end of the window in flight
    double captionCaptureSeenEndSec = -1.0;
    int captionStableTicks = 0;
    bool captionModelMissingFlag = false;
    bool captionWhisperHeardWords = false;
    juce::String captionLang;
    juce::String captionSourceText;      // "whisper" / "timing" / ""
    void resetCaptionReader (bool clearCaptions); // caller holds lock
    void scheduleCaptionWindow();        // message thread (timer)
    void mergeCaptionResult (const CaptionJobResult& result); // worker thread
    int  rememberedIndexAtTime (double songSec) const; // caller holds lock
    std::atomic<bool> transportPlaying { false };
    std::atomic<int>  lockedKeyRoot { -1 };   // 0=C..11=B, -1 = not locked yet
    std::atomic<bool> lockedKeyMinor { false };
    std::atomic<bool> lockedKeyUnsure { false };

    // --- remembered slices ---
    static constexpr size_t maxRemembered = 32;
    std::vector<Remembered> remembered;
    int marked = -1;
    double pendingSec = -1.0, pendingLenMs = 0.0; // staged drag-mark
    std::vector<Snapshot> undoStack;
    void pushUndo();
    void renderRemembered (Remembered& r) const;
    void queueVoice (int rememberedIndex, bool preview);

    // --- transport / auto-fire ---
    double sampleRate = 44100.0;
    double prevSongSec = -1.0;
    bool   wasPlaying = false;
    std::atomic<double> playheadSec { 0.0 };
    // Fallback transport when the host gives no playhead (standalone/harness).
    bool   testTransportOn = false;
    double testSongSec = 0.0;
    bool   testPlaying = false;
    std::vector<Voice> voices;

    // --- LEARN / Smart Ear ---
    std::atomic<int>    learnStateAtomic { 0 };
    std::atomic<bool>   learnFinishPending { false }; // audio -> message thread
    int brainTickCount = 0; // brain file sync stays ~2 s on the 100 ms timer
    std::atomic<double> learnProgressAtomic { 0.0 };
    std::atomic<double> learnSignalSeconds { 0.0 }; // audio counts, message resets
    juce::String brotherGenre;      // handshake read-only, fp+fresh checked
    bool brotherTempoUsed = false;
    float duckGainCur = 1.0f;       // smoothed dry duck (no one-sample step)
    double prevBlockDur = 0.0;
    std::atomic<double> learnedBpm { 0.0 };
    int    suggestionMove = -1;
    juce::String suggestionWhyText;
    void refreshSuggestion();
    double estimateBpmFromCapture() const;
    bool captureFingerprint (double out[5]) const; // caller holds lock
    void fadeVoicesOut (bool previewsToo);          // caller holds lock

    // --- silver-face controls: pictured defaults, atomics read live ---
    std::atomic<int>    knobRateIdx { 2 };        // 1/8
    std::atomic<int>    knobRepeats { 4 };
    std::atomic<double> knobMixPct { 65.0 };
    std::atomic<double> knobLengthMsVal { 250.0 };
    std::atomic<double> knobDecayPct { 85.0 };
    std::atomic<double> knobOutputDbVal { 0.0 };
    double outputGainCur = 1.0;                   // smoothed final trim
    int  selectedPreset = -1;                     // -1 = AUTO (caller holds lock)
    std::atomic<bool> freezeOn { false };
    std::atomic<bool> soloChopOn { false };
    std::atomic<bool> autoModeOn { false };
    std::atomic<bool> openModeOn { false };
    std::vector<float> freezeRendered;            // interleaved stereo loop
    void rerenderAllLocked();                     // caller holds lock
    void stopFreezeLocked();                      // caller holds lock
    void maybeAutoLockMarked();                   // caller holds lock

    // --- levels / A-B ---
    std::atomic<float> inDb { -100.0f }, outDb { -100.0f };
    // ZERO/fresh law v1.0.7: A (original) lit, B dark, nothing fires.
    // B lights only when the user pushes B or locks a move/preset.
    std::atomic<bool>  listenB { false };

    // --- brain: move/preset use counts, in state + shared DGUTTA912 file ---
    std::array<int, 7>  brainMoves {};
    std::array<int, 24> brainPresets {};
    bool brainDirty = false;
    juce::File brainFile;
    juce::int64 brainFileSeenMtime = 0;
    void timerCallback() override; // message thread: LEARN finish + brain load/save
    void syncBrainFile();

    mutable juce::CriticalSection lock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerAudioProcessor)
};
