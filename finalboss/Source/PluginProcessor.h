#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include "SmartEarTempoKey.h"
#include "SmartAnalyzeWorker.h"
#include "BundleHandshake.h"
#include "CanonicalMeasure.h"

// GUTTA FINAL BOSS v2 — GOD MODE blueprint engine:
// 1 MASTER ENGINEER  2 MIXING ENGINEER  3 PRODUCER  4 FINAL MASTER
// LEARN listens, solves, knobs glide. Cryo benchmark: ceiling -0.8, loudness ~-13 LUFS.
class FinalBossProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    static constexpr const char* version = "3.3.31";
    FinalBossProcessor();
    ~FinalBossProcessor() override;
    // Message-thread service: applies LEARN result + knob glide.
    // Audio thread NEVER calls setValueNotifyingHost (host automation
    // flood / LUNA freeze in v3.1.0). Timer calls this; tests call it.
    void serviceLearn();
    std::array<size_t,5> capCapacitiesForTest() const;
    void prepareToPlay (double, int) override;
    void releaseResources() override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA FINAL BOSS"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void applyPreset (int idx);
    // v3.3.27 bench PRESET LAW: manual preset = FLAVOR ONLY. Picking
    // one zeroes A/red/all knobs and waits; LEARN then sets the same
    // song numbers as auto, flavor only colours internal pocket/
    // weight/color on the learned B side. -1 = no flavor held.
    std::atomic<int> flavorPreset{-1};
    // SMART P0 handshake v2 (v3.3.31, connections only): Precise is
    // sole genre publisher in precise{ts,genre,genreConf,fp}; Boss
    // consumes it only fresh+confident+fingerprint-matched, exact
    // genre strings, and publishes boss{}+tempo only. Absent/stale/
    // mismatched = solo read, numbers unchanged. DSP/solve untouched.
    static juce::File bundleHandshakeFile();
    void pollBundleHandshake();   // message thread only
    void publishBundleHandshake();// message thread only, at flip
    bool tryLateGenreRelock();    // message thread: late precise genre
                                  // before flip re-locks same solve
    std::atomic<int> handshakeGenre{-1}; // 1=RAP 3=R&B, -1 none/stale
    std::atomic<float> handshakeCrest{-1}; // precise song crest
    std::atomic<bool> handshakeUsed{false}; // genre came hand-to-hand
    std::atomic<float> learnProgress{0}; // 0 armed/stopped, 1 learned
    std::atomic<bool> transportPlaying{false};
    // capture delivery features (same read as genre/words/lights)
    std::atomic<float> reportOnset{0}, reportVoxPeak{0}, reportFluxCV{0},
                       reportSideMove{0}, reportCrestStd{0}, reportModSyll{0};
    // TAKE CONTROL (goal pictures 2026-12-12): quick twist after LEARN
    // rolls home (LEARN-LOCK), but double-clicking a face knob keeps
    // THAT knob at the spot he put it. faceKnob 0..4 = TONE..PUSH.
    bool takeControlKnob (int faceKnob);
    bool knobTakenControl (int faceKnob) const;
    void startLearn(); void failLearn(); int prevLearnState=0; bool prevAb=false; int listenWallTicks=0;
    // ZERO restart (Gutta 2026-12-17): A/red/all knobs zero incl
    // TASTE/TESTER, learned memory cleared, stays zero. LEARN after
    // ZERO relearns fresh: no instant B, no old numbers, B only
    // when LEARN finishes.
    void zeroAll();
    std::atomic<bool> relearnFromZero{false};
    // PRODUCER IN THE ROOM (v3.2.2): plain-English report of what
    // LEARN actually heard and did, shown in the red FINISH box.
    // Lines are built ONLY from the stored analysis values below
    // (truth rule: no fake findings). Before LEARN / after a preset
    // pick it says so plainly instead of claiming LEARN did it.
    juce::StringArray producerReportLines() const;
    std::atomic<bool> reportValid{false};
    std::atomic<int> reportPresetPick{-1}; // preset he picked himself
    std::atomic<float> reportInLufs{-90}, reportLowR{0}, reportMudR{0},
                       reportHighR{0}, reportSideR{0}, reportPeak{0}, reportBLufs{-90}, reportAimDb{-12}, reportInIntDb{-90};
    // v3.3.5 VOLUME ONLY: internal learned makeup (dB) after limiter,
    // auto-trimmed to integrated aim. No new knob, face untouched.
    std::atomic<float> learnGainDb{0}, trimMeasDb{-90}; std::atomic<int> learnDelivery{0};
    // Smart ear tempo/key (bench): fed while LISTENING, analyzed on
    // message thread in serviceLearn (never audio thread).
    std::atomic<float> smartBpm{0}, smartAltBpm{0}, smartBpmConf{0};
    std::atomic<int> smartKeyRoot{-1}; std::atomic<bool> smartKeyMinor{true};
    std::atomic<float> smartKeyCorr{0}, smartKeyMargin{0};
    std::atomic<int> smartDisplayBpm{0};
    std::atomic<bool> smartBpmUnsure{true}, smartMemberUnsure{true}, smartKeyUnsure{true};
    std::atomic<bool> smartReady{false};
    gutta::SmartAnalyzeWorker smartWorker;
    juce::String smartEarLine() const;
    // live state for editor
    std::atomic<float> outLevel{-90}, grDb{0}, lufs{-90}; // inLevel removed: dead, never read
    std::atomic<int> learnState{0}; //0 idle 1 listening 2 learned 3 no-signal
    std::atomic<float> confidence{-1};
    std::array<std::atomic<float>, 24> bands; // before
    std::array<std::atomic<float>, 24> outBands; // after
    std::atomic<int> qcCount{0}; // idle = 0, silence is not a fault (v3.2.9)
    std::atomic<bool> audioActive{false};
    // learn targets: pocket punch weight color push ceiling tone width clip
    // (processor glides to these even with editor closed; editor mirrors)
    std::array<std::atomic<float>,9> learnTarget;
    std::atomic<bool> learnReady{false};
    std::atomic<bool> learnStartPending{false}; // audio thread resets capture
    std::atomic<bool> learnApplyPending{false}; // message thread applies result
    // v3.3.10 measure-before-flip: after knobs land (still hearing
    // A), audio thread measures the real B chain ~4s (v3311 turtle) so makeup
    // is set to settled level BEFORE B pops on (no loud grab,
    // no cool-off walk). Results via atomics, message thread flips.
    std::atomic<bool> measActive{false}, measResetPending{false}, trimResetPending{false}, snapGainPending{false};
    std::atomic<float> measBDb{-90}, measInDb{-90};
    std::atomic<int> measSamples{0};
    std::atomic<bool> learnMeasuring{false}; int measWallTicks=0; // measWallTicks message thread only
    std::atomic<int> learnAutoPreset{0}, learnAutoProfile{0};

    // GUTTA sound presets: FLAVOR ONLY (preset law 2026-12-18).
    // Picking one zeroes and waits for LEARN; it never sets numbers.
    // presetVals below now only derive the small internal flavor
    // offsets (pocket/weight/color) heard on learned B.
    static constexpr const char* presetNames[7] = {
        "GUTTA HEAVY 808","GUTTA RAP","GUTTA TRAP","GUTTA R&B",
        "GUTTA RADIO","GUTTA CLUB","GUTTA SWEET SPOT" };
    // pocket punch weight color push ceiling tone width clip
    static constexpr float presetVals[7][9] = {
        {6.2f,6.8f,7.1f,4.5f,5.4f,-0.8f, 1.0f, 92.0f,3.2f},
        {6.5f,6.0f,5.5f,5.0f,5.8f,-0.8f, 1.4f,100.0f,2.8f},
        {7.0f,7.5f,8.0f,4.0f,6.5f,-0.8f, 0.8f, 96.0f,3.8f},
        {5.0f,4.0f,4.5f,6.5f,4.5f,-0.8f, 1.8f,118.0f,1.8f},
        {6.0f,5.5f,5.0f,5.5f,6.0f,-0.8f, 2.2f,104.0f,3.0f},
        {6.8f,8.0f,8.5f,5.0f,8.0f,-0.3f, 1.0f,110.0f,4.2f},
        {5.5f,5.0f,5.5f,5.0f,5.4f,-0.8f, 1.2f,112.0f,2.8f} };
    std::array<std::atomic<bool>,9> knobUnlocked{}; // taken-control knobs
    // v3.2.8 take-control usability: lock never fights his hand and
    // waits out a double-click window after a twist before rolling.
    std::atomic<int> dragFaceKnob{-1};
    std::array<std::atomic<double>,9> lockGraceUntilMs{};
    void knobReleased (int faceKnob){ const int idx[5]={6,1,7,8,4};
        if(faceKnob>=0&&faceKnob<5) lockGraceUntilMs[idx[faceKnob]].store(
            juce::Time::getMillisecondCounterHiRes()+3000.0); }
private:
    void timerCallback() override { serviceLearn(); }
    struct Biquad {
        double b0=1,b1=0,b2=0,a1=0,a2=0,x1=0,x2=0,y1=0,y2=0;
        void set (double B0,double B1,double B2,double A1,double A2){b0=B0;b1=B1;b2=B2;a1=A1;a2=A2;}
        void reset(){x1=x2=y1=y2=0;}
        float tick (float x){ double y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2; x2=x1;x1=x;y2=y1;y1=y; return (float)y; }
    };
    static void peaking (Biquad&, double sr,double f,double q,double gainDb);
    static void shelf (Biquad&, double sr,double f,double gainDb,bool high);
    static void lowpass (Biquad&, double sr,double f,double q=0.707);
    static void highpass (Biquad&, double sr,double f,double q=0.707);
    static void bandpass (Biquad&, double sr,double f,double q);
    double sr=44100;
    gutta::SmartEarTempoKey tempoEar;
    std::atomic<int> smartGen{0};
    std::atomic<bool> smartFeedStarted{false};
    std::atomic<bool> learnProgrammeSeen{false};
    std::atomic<bool> pendingFail{false};
    gutta::TempoKey lastTk; juce::String smartWords;
    bool smartFingerprintOk=false;
    int64_t lastPlayPos=INT64_MIN; bool wasStopped=false;
    void clearSmart(); void postSmartAnalyze(); bool pollSmart(); void applySmartTk(gutta::TempoKey tk);
    // per-channel filters [2]
    Biquad hpf[2], mud[2], harsh[2], presence[2], weightF[2], air[2];
    Biquad lowLP[2], midBP[2], voxBP[2], toneLP[2]; // phoneBP removed: dead, never ticked (monPhoneBP is the monitor one)
    Biquad stemBP[2], monPhoneBP[2], monLowLP[2]; // dedicated: never re-tick chain filters
    Biquad mudBP[2]; // dynamic mud detector 200-300Hz
    Biquad ringBP[4][2]; float ringEnv[4]={}; // Cryo ringing detectors 926/138/186/249Hz
    Biquad monoLP[2], monoLP2[2], monoHP[2], monoHP2[2], harshBP[2]; // LR crossover mono bass <90Hz
    float tpHist[2][3]{}; // true-peak-style intersample estimation history
    Biquad bandF[24]; Biquad bandFout[24]; // mono analysis: second channel was dead pile
    float glueEnv=0, limEnv=0, transEnv=0, voxEnv=0, mudEnv=0, harshEnv=0;
    float haasBuf[64]={}; int haasPos=0;
    // TASTE space state (his knob only, LEARN never touches)
    std::vector<float> tasteComb[2][4], tasteAp[2][2], tasteDelay[2];
    int tasteCombPos[2][4]={}, tasteApPos[2][2]={}, tasteDelayPos[2]={};
    float tasteCombLp[2][4]={}, tasteDelayLp[2]={}, tasteSm=0;
    float lastVals[6]={-99,-99,-99,-99,-99,-99};
    void updateFilters (const float v[6]);
    // learn capture
    int learnSamples=0, learnLoudSamples=0, learnTotalSamples=0; double learnSq=0, learnLoudSq=0, learnBSq=0, learnBIntSq=0, learnLow=0, learnMid=0, learnHigh=0, learnMud=0, learnPeak=0, learnSide=0, learnMidS=0;
    // v3.3.27 gain-invariant gates: programme/loud/total accumulators
    // at 7 octave gate levels; solve picks the level scaled to the
    // capture peak, so a -12dB staging picks gates 4x lower and the
    // exact same samples count (crest/gap/timing cannot drift).
    static constexpr int kGateLevels=7;
    double gateSq[kGateLevels]={}, gateLoudSq[kGateLevels]={};
    long gateCnt[kGateLevels]={}, gateLoudCnt[kGateLevels]={}, gateTotCnt[kGateLevels]={};
    double learnBandE[24]={}; // capture band energies, handshake origRel
    // delivery series (block rate): flux/vox at half-block rate
    std::vector<float> capFlux, capVoxEnv, capBlockRmsDb, capBlockPeakDb, capSideR;
    // v3.3.29 CPU: LEARN solve scratch, reserved in prepareToPlay and
    // reused every solve (was fresh vectors + growth allocs inside
    // processBlock at LEARN finish: 45 allocs in the solve block on
    // bench). Same math, same order, identical numbers. Solve stays
    // on the audio thread on purpose: deferring it would let capture
    // keep accumulating past the solve point (numbers could move a
    // tenth), race the plain trim members the audio trim servo owns,
    // and break the quiet-capture reset + bounce-freeze paths.
    // Preallocation removes every audio-thread allocation instead.
    struct SolveCand { float h; int i; };
    std::vector<SolveCand> solveCands;
    std::vector<int> solveTaken;
    std::vector<double> solveSecSide, solveSecCrest;
    float prevBandAmp[24]={}; bool capPrevValid=false;
    int hsPollTicks=0; juce::int64 lastAudioWallMs=0;
    float hsFpLow=-1, hsFpHigh=-1, hsFpMud=-1, hsFpSide=-1, hsFpCrest=0;
    bool hsFpPresent=false; float hsGenreConf=-1; double hsPreciseTs=0;
    // INTEGRATION (SMART P0): THE fingerprint definition is the trio
    // CanonicalMeasure.h maths (byte-identical copy in this folder):
    // 7-band BP shares, fpLow = fourth-root low share, fpHigh/fpMud
    // band shares, fpSide side share, fpCrest origCrest. Boss feeds
    // the canonical measure read-only from its own LEARN capture
    // (same transport gate, same raw input) and snapshots the fp at
    // solve; handshake match/publish/tempo use ONLY that snapshot.
    // Boss's own lowR/highR/mudR/sideR/crestRaw still drive the
    // solve/genre/numbers exactly as before (DSP/solve untouched) -
    // they are simply no longer the handshake fingerprint (their
    // scale, low 0.369 on Made, never matched Precise's canonical
    // low 0.889, so Boss fail-safed solo instead of locking).
    gutta_canon::Measure canonFp; // audio thread only
    std::atomic<float> canonFpLow{-1}, canonFpHigh{-1}, canonFpMud{-1},
                       canonFpSide{-1}, canonFpCrest{0};
    std::atomic<bool> canonFpPresent{false};
    gutta_hs::Fingerprint canonFingerprint() const {
        return { canonFpLow.load(), canonFpHigh.load(), canonFpMud.load(),
                 canonFpSide.load(), canonFpCrest.load(),
                 canonFpPresent.load() };
    }
    // Solved-capture snapshot (message thread) for late-genre re-lock.
    // snapLow/snapSide keep Boss-ratio scale (re-lock number logic);
    // snapFp* is the canonical fingerprint used only for matching.
    std::atomic<bool> solvedSnapValid{false};
    float snapLow=0, snapHigh=0, snapMud=0, snapSide=0, snapCrest=0;
    float snapFpLow=-1, snapFpHigh=-1, snapFpMud=-1, snapFpSide=-1, snapFpCrest=0;
    bool snapFpPresent=false;
    int snapGenre=-1; int lastBlockN=0;
    int learnTimeout=0; int learnQuiet=0; // samples since last gated (loud) learn sample
    double learnRecentSq=0; // ~3s EMA mean-square: is the song still building?
    double learnRecent1Sq=0; // ~1s EMA: beat-drop/building detector
    bool learnDelayLatch=false; // v335 quiet building/sparse/rising delay, latched
    float smoothPush=1, smoothCeil=0.912f, limGainSm=1; float abMatchDb=0;
    float limTrimDb=0; float learnGainSm=1, prevLearnGainDb=0;
    double trimSq=0, trimRecentSq=0, trimCnt=0; double measBSq=0, measInSq=0; long measCnt=0; long trimEvalCnt=0; float trimInitGainDb=0, trimUpCapDb=1.0f, trimAimOffsetDb=0.35f; int trimAdjusts=0; int bandBlockCounter=0; // v332 // v3.3.0 GR servo: slow pre-limiter trim so limiter GR stays gentle 1-2dB
    // v3.1.4 anti-pop: A/B is a 20ms audio-thread crossfade (0=A, 1=B),
    // never a hard branch switch. aGainLin is the smoothed A loudmatch
    // gain; during LISTEN its target is exactly 1 (true original level).
    float abFade=0; float aGainLin=1; double abInEma=0, abBEma=0; int restartFade=0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FinalBossProcessor)
};
