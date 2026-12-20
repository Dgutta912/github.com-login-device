#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <complex>
#if defined(__APPLE__) || defined(__linux__)
#include <dlfcn.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif


// SESSION SAME-SONG identity (100 NICCO fault, 2026-12-19): a sparse
// intro section and the full body of the SAME song measure as far
// apart as two different songs (rel RMS ~4.9, genre ALL->R&B, src
// BEAT->MIXBUS), so spectral signature alone cannot hold start
// numbers at the middle. Same instance + signature on file +
// playhead moved FORWARD in the same timeline (a song switch
// restarts/seeks back) + tempo family match within 1% (Nicco
// 113.999->113.582; Made family flip 98.684->148.026 = x1.5 exact)
// = same song, replay exact. ZERO/preset clears the session.
static bool sessionTempoMatch(float a, float b) {
    if (!(a > 0.0f) || !(b > 0.0f)) return false;
    double r = (double)b / (double)a;
    for (double t : {0.5, 2.0/3.0, 0.75, 1.0, 4.0/3.0, 1.5, 2.0})
        if (std::abs(r - t) / t <= 0.01) return true;
    return false;
}
static bool sessionPosMatch(double prevStart, double prevEnd, double curStart) {
    return prevStart >= 0.0 && curStart > prevStart + 1.0
        && curStart >= prevEnd - 2.0 && curStart - prevEnd <= 1200.0;
}

// PRESET LAW: preset = flavor only (phone/closet/1am DSP character in
// RescueDSP flavor). The old presetParams number table was dead code
// and is deleted: LEARN numbers are the song's numbers on every preset.
const char* BadTakeRescueProcessor::presetNames(int i) {
    static const char* n[] = {"GUTTA CLEAN MIC", "GUTTA PHONE TAKE", "GUTTA CLOSET BOX", "GUTTA 1AM DEMO"}; // v1.0.7 always starts CLEAN MIC
    return n[juce::jlimit(0, numPresets - 1, i)];
}

juce::AudioProcessorValueTreeState::ParameterLayout BadTakeRescueProcessor::layout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto knob = [&](const char* id, const char* name, float def) {
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id, 1}, name,
            juce::NormalisableRange<float>(-5.0f, 5.0f, 0.1f), def));
    };
    knob("clean", "CLEAN", 0.0f); // v1.0.11 start zero
    knob("debox", "DE-BOX", 0.0f);
    knob("clear", "CLEAR", 0.0f);
    knob("level", "LEVEL", 0.0f);
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"sideB", 1}, "B Rescued", false));
    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"preset", 1}, "Preset", 0, numPresets - 1, 0));
    // v1.0.12 side buttons: solo-listen after LEARN. Default OFF, so a
    // fresh insert / saved v1.0.11 session sounds exactly like v1.0.11.
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"muteBeat", 1}, "Mute Beat (hear vocals)", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"muteWords", 1}, "Mute Vocals (hear beat)", false));
    // v1.0.14 two-knobs-in-one: each stem remembers its own column.
    // Displayed knobs show the stem being worked; the other stem's
    // numbers live here hidden. Session restore remembers both.
    knob("vocalClean","Vocal CLEAN memory",0.0f); knob("vocalDebox","Vocal DE-BOX memory",0.0f);
    knob("vocalClear","Vocal CLEAR memory",0.0f); knob("vocalLevel","Vocal LEVEL memory",0.0f);
    knob("beatClean","Beat CLEAN memory",0.0f); knob("beatDebox","Beat DE-BOX memory",0.0f);
    knob("beatClear","Beat CLEAR memory",0.0f); knob("beatLevel","Beat LEVEL memory",0.0f);
    knob("baseClean","Learned baseline CLEAN",0.0f); knob("baseDebox","Learned baseline DE-BOX",0.0f);
    knob("baseClear","Learned baseline CLEAR",0.0f); knob("baseLevel","Learned baseline LEVEL",0.0f);
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"stemEngaged", 1}, "Stem memory engaged", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"presetLocked", 1}, "Preset LEARN locked", false));
    // v1.0.40 stem LATCH mask (was exclusive solo): -1/0 none,
    // bit0 vocal bit1 beat bit2 drums bit3 bass bit4 other bit5 gtr.
    // Buttons stay lit until clicked again; several together.
    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"stemSolo", 1}, "Stem Latch Mask", -1, 63, -1));
    return {p.begin(), p.end()};
}

BadTakeRescueProcessor::BadTakeRescueProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "BadTakeRescue", layout()) {
    loadLicense(); smartWorker.start(nullptr); startTimer(50); // timer polls worker
    starterThread = std::thread([this]{ starterLoop(); }); // v1.0.37
    // v1.0.36 no audio-thread allocation ever: every scratch buffer
    // exists from construction (8192 cap), prepare only grows it on
    // the host thread. processChunk never calls setSize.
    scratch.setSize(2,8192); wordsBuf.setSize(2,8192); beatBuf.setSize(2,8192);
    dryBuf.setSize(2,8192); rawBuf.setSize(4,8192); altBuf.setSize(6,8192);
    wetBuf.setSize(2,8192); inBuf.setSize(2,8192); gainBuf.setSize(5,8192);
    for (auto& a : waveIn) a.store(0);
    for (auto& a : waveOut) a.store(0);
}
BadTakeRescueProcessor::~BadTakeRescueProcessor() {
    smartWorker.stop();
    cancelPendingUpdate(); stopTimer();
    { std::lock_guard<std::mutex> lk(starterMutex); starterStop = true; }
    starterCv.notify_all();
    if (starterThread.joinable()) starterThread.join(); // starter may be mid-startLearn; it owns the cache then
    stemCache.stop();
}
// v1.0.37 background starter: model resolve/copy + worker join +
// cache allocation all happen HERE, never on the message thread.
void BadTakeRescueProcessor::postStarter(bool stopOnly, int gen) {
    { std::lock_guard<std::mutex> lk(starterMutex);
      starterHasJob = true; starterStopOnly = stopOnly; starterGen = gen;
      starterPos = hostPos.load();
      starterSr = preparedSr > 0 ? preparedSr : 44100.0; }
    starterCv.notify_one();
}
void BadTakeRescueProcessor::starterLoop() {
    for (;;) {
        bool stopOnly; int gen; int64_t pos; double sr;
        { std::unique_lock<std::mutex> lk(starterMutex);
          starterCv.wait(lk, [&]{ return starterStop || starterHasJob; });
          if (starterStop) return;
          stopOnly = starterStopOnly; gen = starterGen;
          pos = starterPos; sr = starterSr; starterHasJob = false; }
        if (stopOnly) { stemCache.stopAndRelease(); continue; } // ZERO frees cache + slot
        if (gen != learnGen.load()) continue; // stale: ZERO/newer LEARN won
        stemCache.startLearn(pos, sr, modelPath().toStdString());
    }
}
// v1.0.37 ZERO law (message thread, instant): A/red/all zero incl.
// stem memories, learned cleared, stays zero. LEARN after ZERO
// relearns fresh; B/new numbers only when that LEARN finishes.
void BadTakeRescueProcessor::clearSmart() {
    smartWorker.cancel();
    smartDisplayBpm.store(0); smartReady.store(false); lastTk = {};
    smartBpmUnsure.store(true); smartMemberUnsure.store(true); smartKeyUnsure.store(true);
    bpmUi.store(0); keyRootUi.store(-1); smartEarWords.clear();
    smartFeedStarted.store(false); lastSmartEstimateSec = -1; smartFinalReady = false;
    sessionFinishWaiting = false;
}
void BadTakeRescueProcessor::postSmartAnalyze(int tag) {
    smartWorker.post(smartEars.snapshot(), smartEars.decimatedRate(),
                     learnGen.load(), tag);
}
bool BadTakeRescueProcessor::pollSmart() {
    gutta::TempoKey tk; int gen = 0, tag = 0;
    if (!smartWorker.takeResult(tk, gen, tag)) return false;
    if (gen != learnGen.load()) return false; // ZERO/preset/new LEARN won
    applySmartTk(tk, tag == 0);
    return true;
}
void BadTakeRescueProcessor::applySmartTk(gutta::TempoKey tk, bool isFinal) {
    if (isFinal) smartFinalReady = true;
    // Rescue hears the original first: no upstream adoption.
    if (tk.valid)
        tk.displayBpm = gutta::lockDisplayBpm(smartDisplayBpm.load(), tk.bpm);
    lastTk = tk;
    if (tk.valid) {
        smartEarWords = tk.words();
        bpmUi.store(tk.bpm); altBpmUi.store(tk.altBpm);
        bpmScoreUi.store(tk.familyScore); bpmMarginUi.store(tk.bpmMargin);
        keyScoreUi.store(tk.keyCorr); keyMarginUi.store(tk.keyMargin);
        smartDisplayBpm.store(tk.displayBpm);
        keyRootUi.store(tk.keyUnsure ? -1 : tk.keyRoot);
        keyMinorUi.store(tk.minor);
    }
    smartBpmUnsure.store(tk.bpmUnsure); smartMemberUnsure.store(tk.memberUnsure);
    smartKeyUnsure.store(tk.keyUnsure);
    hsBpmUnsure = tk.bpmUnsure; hsMemberUnsure = tk.memberUnsure; hsKeyUnsure = tk.keyUnsure;
    smartReady.store(true);
    // During a deferred session-identity finish the engine already
    // reports Learned but numbers are not decided: this tempo is
    // the CANDIDATE song's, it must not anchor the session or
    // publish against the old read before identity decides.
    if (tk.valid && isFinal && sessionValid && learnState.load() == 2
        && !sessionFinishWaiting)
        sessionTempoBpm = tk.bpm; // final tempo anchors the session
    if (learnState.load() == 2 && isFinal && !sessionFinishWaiting)
        publishRescueHand(); // final tempo only, never provisional
}
void BadTakeRescueProcessor::normalizeLatch() {
    stemlatch::State s{juce::jmax(0, (int)apvts.getRawParameterValue("stemSolo")->load()),
        apvts.getRawParameterValue("muteBeat")->load() > 0.5f,
        apvts.getRawParameterValue("muteWords")->load() > 0.5f};
    if (stemlatch::isCanonical(s)) return;
    auto k = stemlatch::canonicalize(s);
    auto set = [&](const char* id, float v) {
        if (auto* par = apvts.getParameter(id))
            par->setValueNotifyingHost(par->convertTo0to1(v)); };
    set("stemSolo", k.mask ? (float)k.mask : -1.0f);
    set("muteBeat", k.muteBeat ? 1.0f : 0.0f);
    set("muteWords", k.muteWords ? 1.0f : 0.0f);
}
void BadTakeRescueProcessor::invalidateStems(bool rearm) {
    stemContBlockedGen.store(stemCache.captureGen.load());
    stemContGen.fetch_add(1); // audio thread quarantines old span NOW,
                              // not when the starter stops the cache
    pendingStarterGen.store(-1);
    stemUiSuppressed.store(true);
    stemStateUi.store(0); stemProgressUi.store(0); stemSoloCleanUi.store(false);
    if (rearm) learnRearmed.store(true);
    postStarter(true, learnGen.load()); // cache stop/free/slot release in background
}
void BadTakeRescueProcessor::cancelLearnForPreset() {
    pendingStarterGen.store(-1);
    learnGen.fetch_add(1);
    learnRequest.store(false);
    clearSmart();
    smartArmed.store(false); smartResetRequest.store(true);
    canonResetRequest.store(true); retractOwnHand();
    engineCombined.cancelLearn(); engine.cancelLearn();
    learnState.store(0); learnProgress.store(0); producerAdvice.store(0);
    sessionValid = false;
    learnRearmed.store(true);
}
void BadTakeRescueProcessor::retractOwnHand() {
    gutta_hs::retractGroup("rescue");
    auto t = gutta_hs::readGroup("tempo");
    if (t.isObject() && t.getProperty("src", "").toString() == "RESCUE")
        gutta_hs::retractGroup("tempo");
}
void BadTakeRescueProcessor::zeroAll() {
    stemContBlockedGen.store(stemCache.captureGen.load());
    stemContGen.fetch_add(1); // quarantine stale span (see StemContinuity.h)
    pendingStarterGen.store(-1);
    learnGen.fetch_add(1); // invalidate queued LEARN + stale finish
    learnRequest.store(false);
    auto set = [&](const char* id, float v) {
        if (auto* par = apvts.getParameter(id))
            par->setValueNotifyingHost(par->convertTo0to1(v)); };
    for (auto* id : {"clean","debox","clear","level",
                     "vocalClean","vocalDebox","vocalClear","vocalLevel",
                     "beatClean","beatDebox","beatClear","beatLevel",
                     "baseClean","baseDebox","baseClear","baseLevel"})
        set(id, 0.0f);
    set("sideB", 0.0f); set("muteBeat", 0.0f); set("muteWords", 0.0f);
    set("stemEngaged", 0.0f); set("presetLocked", 0.0f); set("preset", 0.0f);
    set("stemSolo", -1.0f);
    producerAdvice.store(0); learnState.store(0); learnProgress.store(0);
    lastCanon = {}; lastNumsValid = false; sessionValid = false;
    stemStateUi.store(0); stemProgressUi.store(0); stemSoloCleanUi.store(false);
    stemUiSuppressed.store(true); learnRearmed.store(true); // ZERO rearms LEARN
    smartArmed.store(false); smartResetRequest.store(true);
    clearSmart(); canonResetRequest.store(true); retractOwnHand();
    zeroApply.store(true); // audio thread resets engines next block
    postStarter(true, learnGen.load()); // cache stop/join in background
}
namespace {
// dladdr anchor: a plain static function, because casting a member
// function pointer (&BadTakeRescueProcessor::modelPath) to void* is
// ill-formed and fails the Mac CI compile. This function's address
// still lives in the plugin binary, so dladdr resolves the bundle.
void rescueModelAnchor() {}
} // namespace
juce::String BadTakeRescueProcessor::modelPath() const {
    // v1.0.31 MODEL-LOAD FIX (his LUNA test: vocals boxy, not clean
    // like the stems sent): currentExecutableFile inside a DAW can
    // resolve to the LUNA host, not this plugin bundle, so v1.0.28
    // looked for the model beside LUNA, missed, and silently fell
    // back to the old realtime split. Resolve from THIS binary via
    // dladdr instead, then App Support backups (user + system).
    juce::Array<juce::File> candidates;
#if defined(__APPLE__) || defined(__linux__)
    Dl_info info{};
    if (dladdr(reinterpret_cast<const void*> (&rescueModelAnchor), &info) && info.dli_fname) {
        auto bin = juce::File(juce::String::fromUTF8(info.dli_fname));
        auto dir = bin.getParentDirectory();
        candidates.add(dir.getParentDirectory().getChildFile("Resources/scnet.int8.onnx"));
        candidates.add(dir.getChildFile("Resources/scnet.int8.onnx"));
        candidates.add(dir.getParentDirectory().getParentDirectory()
                           .getChildFile("Resources/scnet.int8.onnx"));
    }
#endif
#if defined(_WIN32)
    {   // v1.0.36 Windows: resolve from THIS .vst3 module, not host exe
        HMODULE mod = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCSTR>(&rescueModelAnchor), &mod) && mod) {
            char buf[MAX_PATH] = {};
            if (GetModuleFileNameA(mod, buf, MAX_PATH) > 0) {
                auto dir = juce::File(juce::String::fromUTF8(buf)).getParentDirectory();
                candidates.add(dir.getParentDirectory().getChildFile("Resources/scnet.int8.onnx"));
                candidates.add(dir.getChildFile("Resources/scnet.int8.onnx"));
                candidates.add(dir.getChildFile("scnet.int8.onnx"));
            }
        }
    }
#endif
    auto exe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    candidates.add(exe.getParentDirectory().getParentDirectory()
                       .getChildFile("Resources/scnet.int8.onnx"));
    auto userBackup = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                          .getChildFile("DGUTTA912/scnet.int8.onnx");
    // v1.0.50 ONE shared model (installer payload dedupe): shared
    // system copy outranks the user backup, and resolving it never
    // copies 12.9MB on the starter path (that copy ate the first
    // play's top). Bundle candidates above stay as dev fallback.
    candidates.add(juce::File("/Library/Application Support/DGUTTA912/scnet.int8.onnx"));
    candidates.add(userBackup);
    for (auto& c : candidates) {
        if (c.existsAsFile() && c.getSize() > 1000000)
            return c.getFullPathName();
    }
    // Nothing found: return bundle candidate so the cache fails
    // truthfully (STEMS FAILED on the face), never silent fallback
    // pretending to be AI stems.
    return candidates.isEmpty() ? userBackup.getFullPathName()
                                : candidates[0].getFullPathName();
}
void BadTakeRescueProcessor::timerCallback() {
    // v1.0.31 truthful stems state (face bottom line)
    if (stemUiSuppressed.load()) { stemStateUi.store(0); stemProgressUi.store(0); }
    else if (pendingStarterGen.load() >= 0) { // v1.0.46 pushed stopped
        stemStateUi.store(6); stemProgressUi.store(0); }
    else if (stemCache.failed.load()) { stemStateUi.store(3); stemProgressUi.store(0); }
    else if (stemCache.rendering.load() || stemCache.capturing.load()
             || stemCache.readyLatched.load()) {
        // v1.0.31 READY latches + holds (incl. long continuous
        // play streaming catch-up); never flips back to rendering.
        // v1.0.35 DECOUPLE: state 2 = tail finished (READY
        // holds). Cache covering the playhead while separation
        // still runs = state 1 with its own % (solo still clean
        // via stemSoloCleanUi); LEARN finishing changes neither.
        bool ready = stemCache.readyLatched.load()
            || stemCache.caughtUp();
        // v1.0.46 state truth: 4 QUEUED (gate wait), 5 SLOW (no
        // segment finished in 3x last segment time, min 30s) --
        // dead/slow/queued no longer all read SEPARATING 72%.
        long long sinceSeg = scnetcache::StemCache::nowMs()
                           - stemCache.lastSegmentMs.load();
        long long slowAfter = std::max<long long>(30000,
                              3 * stemCache.lastSegmentDurMs.load());
        stemStateUi.store(ready ? 2
                          : stemCache.gateQueued.load() ? 4
                          : sinceSeg > slowAfter ? 5 : 1);
        stemProgressUi.store(ready ? 1.0f : stemCache.progress.load());
        // v1.0.50 ETA counts down every second between segments
        // (was frozen for a whole segment: 18/19/20/12 jumps).
        stemEtaUi.store(ready ? 0 : stemprog::etaDisplay(
            stemCache.etaSec.load(),
            scnetcache::StemCache::nowMs() - stemCache.etaUpdatedMs.load()));
    }
    {   // v1.0.33 latency follows stem engagement (message thread)
        bool stems = apvts.getRawParameterValue("stemEngaged")->load() > 0.5f
            || apvts.getRawParameterValue("muteBeat")->load() > 0.5f
            || apvts.getRawParameterValue("muteWords")->load() > 0.5f;
        updateReportedLatency(stems);
    }
    if (zeroRequest.exchange(false)) zeroAll();
    pollSmart();
    if (sessionFinishWaiting
        && (smartFinalReady
            || juce::Time::getMillisecondCounterHiRes() > sessionFinishDeadlineMs))
        triggerAsyncUpdate(); // final tempo in: finish decides now
    normalizeLatch();
    // v1.0.47 LEVEL LOCK (his law: already cleaned/leveled, no
    // turning up/boost anymore, can't play with levels): once
    // LEARN has landed, Level is fully locked at the learned
    // value in every box. Editor drags are ignored; host
    // automation/session edits snap back here so face = inside
    // = sound. Clean/De-Box/Clear stay movable (stem cleaning).
    if (learnState.load() == 2
        && apvts.getRawParameterValue("stemEngaged")->load() > 0.5f) {
        float base = apvts.getRawParameterValue("baseLevel")->load();
        for (auto* id : {"level", "vocalLevel", "beatLevel"}) {
            if (std::abs(apvts.getRawParameterValue(id)->load() - base) > 0.001f)
                if (auto* par = apvts.getParameter(id))
                    par->setValueNotifyingHost(par->convertTo0to1(base));
        }
    }
    if (stemCache.songChangedGen.load() >= 0
        && stemCache.songChangedGen.load() != seenSongChangedGen) {
        seenSongChangedGen = stemCache.songChangedGen.load();
        invalidateStems(true); // new song: old stems stop, LEARN rearmed
    }
    // v1.0.41 smart ears: estimate on message thread, first at 15s
    // heard then every 5s more song; a jump needs two agreeing
    // reads so the face never flip-flops BPM/key mid-song.
    // smartFeedStarted gate: between LEARN push and the audio
    // thread consuming the capture reset, captureSec still holds
    // the PREVIOUS song - posting then snapshots the old song
    // under the new generation (stale tempo, identity poison).
    if (smartArmed.load() && smartFeedStarted.load() && learnState.load() != 2) {
        double heard = smartEars.captureSec();
        if (heard >= 15.0 && (lastSmartEstimateSec < 0 || heard - lastSmartEstimateSec >= 10.0)) {
            lastSmartEstimateSec = heard;
            postSmartAnalyze(1); // refresh estimate on worker
        }
    }
    transportPlayingUi.store(stemCache.transportPlaying.load());
    { int pend = pendingStarterGen.load(); // v1.0.46 stems start on play
      if (pend >= 0 && transportLiveProc.load()) {
          pendingStarterGen.store(-1);
          if (pend == learnGen.load()) postStarter(false, pend);
      } }
    if (learnRequest.exchange(false)) {
        // v1.0.39 click-restart fault: LEARN clicked while learning/
        // separating/ready restarted separation from 0. Duplicate
        // LEARN holds numbers+stems exactly; ZERO/preset rearm it.
        // v1.0.40 live fault fix: hold ONLY while learning/separating.
        // v1.0.39 also held at stemState 2 (READY), so after the first
        // song LEARN was dead forever until ZERO/preset and stems for
        // a new song never started. READY + LEARN = fresh relearn.
        if (!learnRearmed.load() && !stemUiSuppressed.load()
            && (learnState.load() == 1 || stemStateUi.load() == 1
                || stemStateUi.load() == 4 || stemStateUi.load() == 5
                || stemStateUi.load() == 6)) {
            // hold: same song, same numbers, stems keep cooking.
            // v1.0.46 duplicate push still shows LEARNING while
            // learning (never flips landed numbers back).
            if (engineCombined.learning) learnState.store(1);
        } else {
        learnRearmed.store(false);
        clearSmart();
        smartArmed.store(true); smartResetRequest.store(true);
        canonResetRequest.store(true); retractOwnHand();
        // v1.0.37 message thread posts only (pinwheel fix): analysis
        // starts now, separation start (model/join/alloc) in background.
        int gen = learnGen.fetch_add(1) + 1;
        activeLearnGen.store(gen);
        stemUiSuppressed.store(false);
        // v1.0.42 bench ZERO->LEARN stuck fix: ZERO queued zeroApply
        // for next audio block; LEARN pressed while stopped then
        // play landed zeroApply AFTER startLearn and cancelled it
        // (state0/nums0 forever). LEARN wins: clear queued zero,
        // zero engines now, then start fresh.
        if (zeroApply.exchange(false)) { engine.zeroAll(); engineBeat.zeroAll(); engineCombined.zeroAll(); engineSub.zeroAll(); }
        engineCombined.startLearn(); engine.cancelLearn();
        // v1.0.46 LEARNING pops at the push, progress holds at 0
        // until play (was: label synced only in processBlock, so
        // stopped in LUNA it never said LEARNING).
        learnState.store(1); learnProgress.store(0);
        producerAdvice.store(0); // fresh LEARN, fresh Producer word
        // v1.0.50 PRIME AT THE PUSH: starter arms capture + primes
        // the session NOW, stopped or playing, so the first play's
        // top is captured from sample one (was: starter waited for
        // play detection, then model copy/alloc ate the top and
        // stems only kicked after click-back/replay). Capture still
        // records only while transport plays+advances, and LEARN
        // numbers still clock only on real play — no law moves.
        pendingStarterGen.store(-1);
        postStarter(false, gen);
        }
    }
}

// Message thread only. v1.0.2 set host parameters from the audio thread when
// LEARN finished; hosts may ignore/revert that, so knobs/numbers/A-B did not
// reliably change in LUNA. Audio thread now only stores + triggers this.
void BadTakeRescueProcessor::handleAsyncUpdate() {
    if (pendingGen.load() != learnGen.load()) return; // v1.0.37 ZERO/newer LEARN won: no instant B/old numbers
    auto set = [&](const char* id, float v) {
        if (auto* par = apvts.getParameter(id))
            par->setValueNotifyingHost(par->convertTo0to1(v));
    };
    // Same-song section replay: canonical identity (fp loose +
    // rel corr/RMS, wrong-song separated) holds exact numbers
    // start->middle instead of drifting a tenth.
    if (lastNumsValid && lastCanon.valid && canonSnap.valid) {
        double rmsD = 0, ma = 0, mb = 0; float maxDiff = 0;
        for (int b = 0; b < 7; ++b) { double e = canonSnap.rel[b] - lastCanon.rel[b];
            rmsD += e * e; ma += lastCanon.rel[b]; mb += canonSnap.rel[b];
            maxDiff = std::max(maxDiff, std::abs(canonSnap.rel[b] - lastCanon.rel[b])); }
        rmsD = std::sqrt(rmsD / 7); ma /= 7; mb /= 7;
        double cov = 0, va = 0, vb = 0;
        for (int b = 0; b < 7; ++b) { cov += (lastCanon.rel[b]-ma)*(canonSnap.rel[b]-mb);
            va += (lastCanon.rel[b]-ma)*(lastCanon.rel[b]-ma);
            vb += (canonSnap.rel[b]-mb)*(canonSnap.rel[b]-mb); }
        double corr = (va > 0 && vb > 0) ? cov / std::sqrt(va * vb) : 0;
        bool sameSong = std::abs(lastCanon.fpLow - canonSnap.fpLow) <= 0.10f
            && std::abs(lastCanon.fpHigh - canonSnap.fpHigh) <= 0.04f
            && std::abs(lastCanon.fpMud - canonSnap.fpMud) <= 0.05f
            && std::abs(lastCanon.fpSide - canonSnap.fpSide) <= 0.03f
            && std::abs(lastCanon.fpCrest - canonSnap.fpCrest) <= 3.0f
            && corr >= 0.95 && rmsD <= 1.25 && maxDiff <= 2.0f;
        // Session identity: intro-vs-body sections of one song can
        // fail every spectral term above (100 NICCO). Forward
        // playhead + tempo family + signature on file = same song.
        // Provisional tempo can family-match a wrong song (Daija
        // provisional 76 unsure = Nicco 114 x 2/3): session
        // candidate with no sure tempo waits for the final
        // full-capture tempo (max 3 s, timer retriggers finish).
        if (!sameSong && sessionValid && !smartFinalReady
            && sessionPosMatch(sessionStartSec, sessionEndSec,
                               learnStartPosSec.load())
            && (bpmUi.load() <= 0.0f || smartBpmUnsure.load()))
        {
            if (!sessionFinishWaiting)
            {
                sessionFinishWaiting = true;
                sessionFinishDeadlineMs =
                    juce::Time::getMillisecondCounterHiRes() + 3000.0;
                postSmartAnalyze(0);
                return;
            }
            if (juce::Time::getMillisecondCounterHiRes()
                    < sessionFinishDeadlineMs)
                return;
        }
        sessionFinishWaiting = false;
        if (!sameSong && sessionValid
            && sessionPosMatch(sessionStartSec, sessionEndSec,
                               learnStartPosSec.load())
            && sessionTempoMatch(sessionTempoBpm, bpmUi.load()))
            sameSong = true;
        if (sameSong) {
            pendingClean.store(lastNums[0]); pendingDebox.store(lastNums[1]);
            pendingClear.store(lastNums[2]); pendingLevel.store(lastNums[3]);
            canonSnap = lastCanon; // publish the song read, not section drift
        }
    }
    // Anchor/extend the session: earliest start stays, end and
    // tempo refresh. A fresh (non-replay) learn re-anchors start.
    {
        double curStart = learnStartPosSec.load();
        double curEnd = preparedSr > 0 ? (double)hostPos.load() / preparedSr
                                       : curStart;
        if (sessionValid && sessionStartSec >= 0.0
            && curStart > sessionStartSec + 1.0
            && sessionTempoMatch(sessionTempoBpm, bpmUi.load()))
            sessionEndSec = std::max(sessionEndSec, curEnd);
        else
        {
            sessionStartSec = curStart;
            sessionEndSec = curEnd;
        }
        sessionValid = true;
        if (bpmUi.load() > 0.0f) sessionTempoBpm = bpmUi.load();
    }
    lastCanon = canonSnap;
    lastNums[0] = pendingClean.load(); lastNums[1] = pendingDebox.load();
    lastNums[2] = pendingClear.load(); lastNums[3] = pendingLevel.load();
    lastNumsValid = true;
    publishRescueHand();
    // LEARN lands on the VOCAL column; if he is working the beat
    // solo, beat numbers on the face stay put, vocal memory updates.
    set("vocalClean", pendingClean.load()); set("vocalDebox", pendingDebox.load());
    set("vocalClear", pendingClear.load()); set("vocalLevel", pendingLevel.load());
    // v1.0.24 numbers NEVER go zero on mute: LEARN seeds BOTH boxes
    // with the learned numbers; each box then adjusts separately
    // and holds through mute/unmute (unmute display adds, hands-off).
    set("beatClean", pendingClean.load()); set("beatDebox", pendingDebox.load());
    set("beatClear", pendingClear.load()); set("beatLevel", pendingLevel.load());
    set("baseClean", pendingClean.load()); set("baseDebox", pendingDebox.load());
    set("baseClear", pendingClear.load()); set("baseLevel", pendingLevel.load());
    if (auto* par = apvts.getParameter("stemEngaged")) par->setValueNotifyingHost(1.0f);
    // v1.0.27 regular knobs = learned numbers, locked there.
    set("clean", pendingClean.load()); set("debox", pendingDebox.load());
    set("clear", pendingClear.load()); set("level", pendingLevel.load());
    if (auto* par = apvts.getParameter("sideB"))
        par->setValueNotifyingHost(1.0f); // flip to rescued B, exclusively
    // v1.0.23 preset LEARN lock: LEARN learns the picked preset and
    // it stays locked (name/color never flip back) until he picks
    // another preset and LEARNs again.
    if (auto* par = apvts.getParameter("presetLocked"))
        par->setValueNotifyingHost(1.0f);
    postSmartAnalyze(0); // final words/tempo on worker
}

// HANDSHAKE v2 rescue{} (SMART P0): canonical read + fingerprint +
// confidence, NO genre (Precise is sole genre publisher), own group
// only. Tempo published only from the final smart read.
void BadTakeRescueProcessor::publishRescueHand() {
    const auto& rd = lastCanon;
    if (!rd.valid) return;
    auto* o = new juce::DynamicObject();
    gutta_hs::Fingerprint fp;
    fp.low = rd.fpLow; fp.high = rd.fpHigh; fp.mud = rd.fpMud;
    fp.side = rd.fpSide; fp.crest = rd.fpCrest; fp.present = true;
    o->setProperty("fp", gutta_hs::fpVar(fp));
    o->setProperty("conf", rd.conf);
    juce::Array<juce::var> orig, nums;
    for (int b = 0; b < 7; ++b) orig.add(rd.rel[b]);
    nums.add(pendingClean.load()); nums.add(pendingDebox.load());
    nums.add(pendingClear.load()); nums.add(pendingLevel.load());
    o->setProperty("origRel", orig);
    o->setProperty("numbers", nums);
    o->setProperty("crest", (double)rd.crest);
    o->setProperty("origCrest", (double)rd.origCrest);
    o->setProperty("crestDyn", (double)rd.crest);
    o->setProperty("sideR", (double)rd.sideR);
    o->setProperty("lowRatio", (double)rd.lowRatio);
    o->setProperty("zcr", (double)rd.zcr);
    o->setProperty("zcrPerSec", (double)rd.zcrPerSec);
    o->setProperty("transPerSec", (double)rd.transPerSec);
    o->setProperty("detP95Staged", (double)rd.detP95Staged);
    o->setProperty("peakDb", (double)rd.peakDb);
    o->setProperty("rmsDb", (double)rd.rmsDb);
    o->setProperty("srcClass", rd.src);
    o->setProperty("signalSec", rd.signalSec);
    gutta_hs::publishGroup("rescue", o);
    if (smartFinalReady && lastTk.valid) gutta_hs::setTempo(lastTk, "RESCUE", fp);
}

// v1.0.33: transient state only -- learned numbers, per-side boxes,
// preset, LEARN state and stem background all survive.
// v1.0.50 addendum: stem gains/latch and the insert fade reset
// ONLY on a hard reset (SR change / restore). A same-rate
// re-prepare (host stop/start, buffer change) must NOT snap
// latched stems back to combined or re-arm the fade — that was
// stems popping out/in on every restart.
void BadTakeRescueProcessor::resetTransientState(bool hardStemReset) {
    engine.p.clean = apvts.getRawParameterValue("clean")->load();
    engine.p.debox = apvts.getRawParameterValue("debox")->load();
    engine.p.clear = apvts.getRawParameterValue("clear")->load();
    engine.p.level = apvts.getRawParameterValue("level")->load();
    engine.resetTransient();
    engineBeat.resetTransient();
    engineCombined.p = engine.p;
    engineCombined.resetTransient();
    engineSub.resetTransient();
    monitor.resetTransient();
    soloHp[0].reset(); soloHp[1].reset();
    lastBlockPos = INT64_MIN; lastBlockEnd = INT64_MIN;
    for (auto& row : dryRing) for (auto& v : row) v = 0.0f;
    dryRingPos = 0;
    if (hardStemReset) {
        stemCont.hardReset(); // quarantine survives until fresh LEARN
        wetMixInit = false;
        fadeRequest.store(true);
    }
    // else: latched stem gains + fadeIn + wetMix hold exactly —
    // restart sounds stems on the first sample, no dip.
}

void BadTakeRescueProcessor::updateReportedLatency(bool) {
    // v1.0.34 CONSTANT ZERO latency, always. The realtime split
    // (the only 1023-delay stage) no longer sounds at all: solo
    // plays position-keyed offline cache stems or holds the clean
    // combined mix, both undelayed. Flipping reported latency
    // mid-song (v1.0.33) made the host re-compensate the whole
    // chain = pop/change/cut in Precise+Cooker+Boss. Never again.
    int lat = 0;
    stemLatencyOn.store(false);
    if (lat != reportedLatency) {
        reportedLatency = lat;
        setLatencySamples(lat);
    }
}

void BadTakeRescueProcessor::prepareToPlay(double sr, int samplesPerBlock) {
    preparedBlock = samplesPerBlock;
    const bool srChanged = preparedSr != 0 && preparedSr != sr;
    if (srChanged)
        invalidateStems(true); // SR change: resident cache invalid
    if (preparedSr != sr) {
        engine.prepare(sr);
        engineBeat.prepare(sr);
        engineCombined.prepare(sr);
        engineSub.prepare(sr);
        smartEars.prepare(sr); canon.prepare(sr); lastBlockEnd = INT64_MIN;
        monitor.prepare(sr);
        preparedSr = sr;
    }
    // v1.0.33 same-rate re-prepare (stop/start, insert, bounce,
    // buffer change) resets engine transient state; learned
    // numbers/boxes and beat background are preserved.
    // v1.0.50 addendum: latched stem gains survive it (hard stem
    // reset only when the sample rate actually changed).
    resetTransientState(srChanged);
    // Preallocate every scratch buffer here (message/host thread),
    // never on the audio thread; oversize blocks are chunked.
    int cap = std::max(8192, samplesPerBlock);
    scratch.setSize(2, cap, false, false, true);
    wordsBuf.setSize(2, cap, false, false, true);
    beatBuf.setSize(2, cap, false, false, true);
    dryBuf.setSize(2, cap, false, false, true);
    rawBuf.setSize(4, cap, false, false, true);
    altBuf.setSize(6, cap, false, false, true);
    wetBuf.setSize(2, cap, false, false, true);
    inBuf.setSize(2, cap, false, false, true);
    gainBuf.setSize(5, cap, false, false, true);
    // v1.0.33 NO stemCache.allocate() here: zeroing ~334MB on first
    // prepare was a 229-784ms insert freeze. Allocation happens at
    // LEARN click on the message thread (timerCallback/startLearn).
    bool stems = apvts.getRawParameterValue("stemEngaged")->load() > 0.5f
        || apvts.getRawParameterValue("muteBeat")->load() > 0.5f
        || apvts.getRawParameterValue("muteWords")->load() > 0.5f;
    updateReportedLatency(stems);
}

bool BadTakeRescueProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void BadTakeRescueProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    // v1.0.33 oversize-block safety: never exceed preallocated
    // scratch; chunk internally (hosts/bounce can hand bigger
    // blocks than announced).
    int n = buffer.getNumSamples(), ch = buffer.getNumChannels();
    int cap = std::min({wetBuf.getNumSamples(), inBuf.getNumSamples(),
                        wordsBuf.getNumSamples(), altBuf.getNumSamples(),
                        gainBuf.getNumSamples()});
    if (cap <= 0) return; // never allocate on audio thread
    if (n <= cap) { processChunk(buffer, 0); return; }
    for (int off = 0; off < n; off += cap) {
        int m = std::min(cap, n - off);
        float* ptrs[2] = {buffer.getWritePointer(0) + off,
                          ch > 1 ? buffer.getWritePointer(1) + off : nullptr};
        juce::AudioBuffer<float> chunk(ptrs, ch, m);
        processChunk(chunk, off);
    }
}

void BadTakeRescueProcessor::processChunk(juce::AudioBuffer<float>& buffer, int64_t posOffset) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), ch = buffer.getNumChannels();
    const double sr = getSampleRate() > 0 ? getSampleRate() : 44100.0;
    if (!unlocked.load()) { // LOCKED: bit-identical dry pass, truthful meters
        float pk = 0; for (int cc = 0; cc < ch; ++cc) pk = std::max(pk, buffer.getMagnitude(cc, 0, n));
        inLevel.store(pk); outLevel.store(pk); return;
    }
    if (zeroApply.exchange(false)) { // v1.0.37 ZERO lands on audio thread
        engine.zeroAll(); engineBeat.zeroAll(); engineCombined.zeroAll(); engineSub.zeroAll();
        stemCont.hardReset();
    }
    { int gen = stemContGen.load(); // song-switch/ZERO/SR/restore quarantine
      if (gen != stemContSeenGen) {
          stemContSeenGen = gen;
          stemCont.invalidate(stemContBlockedGen.load());
      } }
    const bool offline = isNonRealtime();
    engine.freezeDynamics = offline; // v1.0.8 bounce guard (Move On intro eaten)
    engineCombined.freezeDynamics = offline;
    int64_t pos = hostPos.load(); bool isPlaying = offline;
    bool havePos = offline;
    if (!offline) {
        isPlaying = false; // no playhead = not playing
        if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) {
            isPlaying = p->getIsPlaying();
            if (p->getTimeInSamples()) { pos = *p->getTimeInSamples(); havePos = true; }
            else if (p->getTimeInSeconds()) { pos = (int64_t)(*p->getTimeInSeconds() * sr); havePos = true; }
        }
    }
    pos += posOffset;
    // v1.0.32 IDLE BUZZ FIX kept: cache only sounds while playing
    // AND advancing; stopped = realtime on actual input.
    // v1.0.50 addendum: the transport START edge counts as
    // advancing even when play resumes at the exact stopped
    // position — otherwise the first restart block read as
    // frozen and stems dropped out for one block.
    const bool playEdge = !offline && isPlaying && !wasPlaying;
    if (!offline) wasPlaying = isPlaying;
    const bool advancing = offline
        || (havePos && (pos != lastBlockPos || playEdge));
    lastBlockPos = pos; lastBlockEnd = pos + n;
    const bool transportLive = offline || scnetcache::cacheUsable(isPlaying, advancing);
    // v1.0.46 LEARN hold law: armed on push, clock runs ONLY
    // while transport truly plays+advances (was: unfrozen every
    // non-offline block, so LEARN ran stopped/on bleed/silence).
    // Stop holds the count, play resumes it, bounce stays frozen.
    engineCombined.learnFrozen = !isPlaying || !advancing; // offline bounce capture allowed
    transportLiveProc.store(!offline && isPlaying && advancing);
    hostPos.store(pos + n);
    if (fadeRequest.exchange(false)) fadeIn = 0.0f;
    // v1.0.50 addendum: seek/loop/restart touches NOTHING here.
    // It used to snap cacheMix to 0 and reset fadeIn (a silence
    // dip + 300ms/120ms re-arrival = stems popping out/in on
    // every restart). Latched gains hold; per-sample readability
    // in the stem branch crossfades only if the new position is
    // genuinely outside the rendered span. See StemContinuity.h.
    // Keep the original; capture + dry ring always primed so the
    // delayed-dry path is warm the moment stems engage.
    // v1.0.36 buffers preallocated (ctor/prepare), chunk capped: no setSize here
    for (int c = 0; c < 2; ++c)
        inBuf.copyFrom(c, 0, buffer, std::min(c, ch - 1), 0, n);
    if (!offline) {
        stemCache.capture(pos, inBuf.getReadPointer(0), inBuf.getReadPointer(1),
                          n, isPlaying && advancing);
    }
    // TRANSPORT LEARN: discontinuity >0.5s either direction while
    // learning resets capture cleanly (seek/loop/song-switch).
    if (!offline && posOffset == 0 && isPlaying && havePos
        && engineCombined.learning && lastPlayPos != INT64_MIN
        && std::llabs(pos - (lastPlayPos + n)) > (int64_t)(0.5 * sr)) {
        engineCombined.startLearn(); engine.cancelLearn();
        learnState.store(1); learnProgress.store(0);
        smartResetRequest.store(true); canonResetRequest.store(true);
    }
    if (posOffset == 0) lastPlayPos = pos;
    if (canonResetRequest.exchange(false)) {
        canon.reset();
        if (posOffset == 0 && havePos) learnStartPosSec.store((double)pos / sr);
    }
    if (engineCombined.learning && isPlaying && advancing)
        canon.feed(inBuf.getReadPointer(0), inBuf.getReadPointer(1), n);
    if (smartResetRequest.exchange(false)) { smartEars.resetForLearn(); smartFeedStarted.store(false); }
    if (smartArmed.load() && learnState.load() != 2 && isPlaying && advancing) {
        float pk = std::max(inBuf.getMagnitude(0, 0, n), inBuf.getMagnitude(1, 0, n));
        if (pk > 1.0e-6f) smartFeedStarted.store(true);
        if (smartFeedStarted.load())
            smartEars.feedBlock(inBuf.getReadPointer(0), inBuf.getReadPointer(1), n);
    }
    { int fl = juce::jlimit(0, 3, (int)apvts.getRawParameterValue("preset")->load());
      engine.flavor = engineBeat.flavor = engineCombined.flavor = engineSub.flavor = fl; }
    // v1.0.34 zero latency: no delayed-dry ring in the path.

    engine.p.clean = apvts.getRawParameterValue("clean")->load();
    engine.p.debox = apvts.getRawParameterValue("debox")->load();
    engine.p.clear = apvts.getRawParameterValue("clear")->load();
    engine.p.level = apvts.getRawParameterValue("level")->load();
    const bool muteBeatP = apvts.getRawParameterValue("muteBeat")->load() > 0.5f;
    const bool muteWordsP = apvts.getRawParameterValue("muteWords")->load() > 0.5f;
    const int stemMaskP = juce::jmax(0, (int)apvts.getRawParameterValue("stemSolo")->load());
    const bool stemSoloP = stemMaskP != 0;
    const bool sideB = apvts.getRawParameterValue("sideB")->load() > 0.5f
        || muteBeatP || muteWordsP || stemSoloP; // v1.0.16 mute lives on B
    const bool stemEngaged = apvts.getRawParameterValue("stemEngaged")->load() > 0.5f
        || muteBeatP || muteWordsP || stemSoloP;

    float inPeak = 0; double inSq = 0;
    for (int c = 0; c < ch; ++c) {
        inPeak = std::max(inPeak, buffer.getMagnitude(c, 0, n));
        double r = buffer.getRMSLevel(c, 0, n); inSq += r * r;
    }

    // Wet (B) sound into wetBuf; A/B crossfade below decides what
    // is heard. On A the wet still runs so AFTER meter/wave truth.
    if (stemEngaged) {
        // ===== v1.0.34 STEMS FIX (his LUNA v1.0.33 verdict) =====
        // Solo/mute NEVER plays the realtime mask split again.
        // That rough/dreamy realtime stem (-4.9/-4.7dB bleed) is
        // OUT of the audible path entirely -- monitor.split() is
        // not called here, which also frees its FFT/20-pass CPU
        // from the chain (Precise+Cooker+Boss pop/cut suspect).
        // Until the offline cache covers the playhead, solo HOLDS
        // the clean combined rescued mix (v1.0.11 engine, regular
        // knobs) and the face says SOLO WAITING.
        // v1.0.50 addendum CONTINUITY: readability is PER SAMPLE
        // (was per block: one unreadable sample cleared the whole
        // block = dropout; span-edge blocks flipped whole).
        // Unreadable while PLAYING (pre-roll/gap/past tail): the
        // first selected stem buffer carries the dry combined
        // signal as fallback, so stem-gain + combined-gain sum
        // stays 1 through the 60ms walk — no silence dip while
        // combined fades back in, no pop when stems return.
        // (Silence fill there was a 60ms dropout at every span
        // edge: stem gone instantly, combined gain still 0.)
        // No 300ms cache ramp scaling the stem engines' input
        // any more — engines always hear raw rendered stems,
        // state settled before the gain arrives. Stopped/frozen:
        // stem buffers silent (no frozen buzz), gains freeze
        // latched, so restart at a rendered position sounds
        // stems on sample 1. Quarantined old span still reads
        // into the buffers; its gain walks out over 60ms.
        // Combined is ALWAYS the clean combined engine, so
        // stem ON->OFF returns exact clean combined with no
        // dreamy residue. Zero latency throughout.
        monitor.soloSide = 0;
        for (int c = 0; c < 2; ++c) dryBuf.copyFrom(c, 0, inBuf, c, 0, n); // undelayed clean dry
        // selection + fallback carrier (first selected stem)
        stemlatch::State latch0{stemMaskP, muteBeatP, muteWordsP};
        const bool fbVocal = stemlatch::vocalOn(latch0);
        const bool fbBeat = stemlatch::beatOn(latch0);
        int fbSub = -1;
        for (int st = 2; st < 6; ++st)
            if ((stemMaskP & (1 << st)) && !fbBeat && fbSub < 0) fbSub = st;
        const int fallback = fbVocal ? 0 : fbBeat ? 1 : fbSub >= 0 ? 2 : -1;
        // Predictive span edge: controller sees readable only
        // with >=60ms rendered ahead (cache-domain samples), so
        // the walk to combined completes AT the rendered end
        // and arrival never flaps at the live edge.
        const double ahead0 = (double)stemCache.cacheAhead(pos);
        const double aheadStep = 44100.0 / sr;
        const double fadeAhead = 44100.0 * stemcont::kCrossfadeSec;
        bool lastReadable = false;
        for (int i = 0; i < n; ++i) {
            float vL = 0, vR = 0, bL = 0, bR = 0, dL = 0, dR = 0;
            bool readable = transportLive && !offline
                && stemCache.read(pos, i, vL, vR, bL, bR, dL, dR);
            bool effReadable = readable
                && (ahead0 - (double)i * aheadStep) >= fadeAhead;
            const bool fb = !readable && transportLive && !offline;
            wordsBuf.setSample(0, i, readable ? vL
                : (fb && fallback == 0) ? inBuf.getSample(0, i) : 0.0f);
            wordsBuf.setSample(1, i, readable ? vR
                : (fb && fallback == 0) ? inBuf.getSample(1, i) : 0.0f);
            beatBuf.setSample(0, i, readable ? bL
                : (fb && fallback == 1) ? inBuf.getSample(0, i) : 0.0f);
            beatBuf.setSample(1, i, readable ? bR
                : (fb && fallback == 1) ? inBuf.getSample(1, i) : 0.0f);
            gainBuf.setSample(3, i, readable ? 1.0f : 0.0f);
            gainBuf.setSample(4, i, effReadable ? 1.0f : 0.0f);
            lastReadable = effReadable;
        }
        rawBuf.copyFrom(0,0,wordsBuf,0,0,n); rawBuf.copyFrom(1,0,wordsBuf,1,0,n);
        rawBuf.copyFrom(2,0,beatBuf,0,0,n); rawBuf.copyFrom(3,0,beatBuf,1,0,n);
        auto gp = [&](const char* id){ return apvts.getRawParameterValue(id)->load(); };
        // Separate boxes period (unchanged): each stem reads only
        // its own memory column; combined display never moves
        // volume/knobs. Beat box DE-BOX, vocal box MUD (face).
        // v1.0.47 LEVEL locked at learned base in the sound
        // itself (not just the knob): vocal absolute = base,
        // beat relative = 0, no boost path exists after LEARN.
        rescue::Params vocalP{gp("vocalClean"),gp("vocalDebox"),gp("vocalClear"),gp("baseLevel")};
        auto rel=[&](const char* id,const char* base){ return juce::jlimit(-5.0f,5.0f,gp(id)-gp(base)); };
        rescue::Params beatP{rel("beatClean","baseClean"),rel("beatDebox","baseDebox"),rel("beatClear","baseClear"),0.0f};
        engine.p = vocalP; engineBeat.p = beatP;
        engine.stemMode = true; engineBeat.stemMode = true;
        engineBeat.freezeDynamics = offline;
        float* wChans[2] = {wordsBuf.getWritePointer(0), wordsBuf.getWritePointer(1)};
        float* bChans[2] = {beatBuf.getWritePointer(0), beatBuf.getWritePointer(1)};
        engine.process(wChans, 2, n, false);
        engineBeat.process(bChans, 2, n, false);
        // Clean combined rescued mix (regular knobs) into altBuf
        // ch0/1: the SOLO WAITING hold + combined before cache.
        for (int c = 0; c < 2; ++c) altBuf.copyFrom(c, 0, inBuf, c, 0, n);
        engineCombined.p = rescue::Params{gp("clean"),gp("debox"),gp("clear"),
            learnState.load() == 2 ? gp("baseLevel") : gp("level")}; // v1.0.47 level lock
        engineCombined.stemMode = false;
        float* combChans[2] = {altBuf.getWritePointer(0), altBuf.getWritePointer(1)};
        engineCombined.process(combChans, 2, n, false);
        // Vocal-solo de-mud HP75 on the CACHE vocal only, state
        // runs always so engage has no step. HP copy in altBuf 4/5.
        {
            // v1.0.35 NO solo HP filter: measured acapella corr
            // 0.998 -> 0.840 with HP60 biquad (11-sample phase
            // smear = dreamy). Model LF bleed cut + stem engine
            // already de-mud; solo vocal stays clean solid.
            for (int c = 0; c < 2; ++c)
                altBuf.copyFrom(4 + c, 0, wordsBuf, c, 0, n);
        }
        // v1.0.41 LATCH MIX (mash-quit root fix, bench-proven on
        // v1.0.40: VOC+BEAT each came out HALF level from the
        // norm divide, and VOC+DRM killed the vocal outright --
        // the sub bed fade multiplied the vocal bed to zero).
        // Law now: every latched selection sounds at FULL level,
        // many together; combined is its own gain that leaves
        // when any selection arrives and returns when the last
        // one leaves. No norm divide, no bed kill.
        // v1.0.50 addendum: ONE 60ms per-sample walk in
        // stemCont (StemContinuity.h) replaces the stacked
        // 300ms cache ramp + 120ms solo fade. Gains freeze
        // latched on stop/frozen playhead, hold across seek/
        // restart inside the rendered span, walk only on
        // genuine arrival/departure (span edge, song-switch
        // quarantine, selection change). Offline bounce uses
        // local full-combined gains WITHOUT stepping the latch,
        // so returning to realtime never re-fades stems in.
        stemlatch::State latch{stemMaskP, muteBeatP, muteWordsP};
        const bool vocalSel = stemlatch::vocalOn(latch);
        const bool beatSel = stemlatch::beatOn(latch);
        bool subSel[6] = {};
        bool anySubSel = false;
        for (int st = 2; st < 6; ++st) {
            // BEAT lit = full beat sounds; subs are its lights
            // only, never double-counted on top of the beat.
            subSel[st] = (stemMaskP & (1 << st)) && !beatSel;
            anySubSel = anySubSel || subSel[st];
        }
        const bool anySel = vocalSel || beatSel || anySubSel;
        // Pass 1: walk every gain per sample, sum latched subs
        // (raw cache) into altBuf 2/3. Combined is ALWAYS the
        // clean combined engine (v1.0.34 law), so ON->OFF
        // returns it exact.
        float maxSubGain = 0.0f;
        for (int i = 0; i < n; ++i) {
            const bool readable = gainBuf.getSample(3, i) > 0.5f;
            const bool effReadable = gainBuf.getSample(4, i) > 0.5f;
            const stemcont::Gains gg = offline ? stemcont::Gains{}
                : stemCont.step(transportLive, effReadable,
                                vocalSel, beatSel, subSel, sr,
                                stemCache.captureGen.load());
            gainBuf.setSample(0, i, gg.c);
            gainBuf.setSample(1, i, gg.v);
            gainBuf.setSample(2, i, gg.b);
            float sL = 0.0f, sR = 0.0f;
            for (int st = 2; st < 6; ++st) {
                maxSubGain = std::max(maxSubGain, gg.sub[st]);
                if (gg.sub[st] > 0.0f && readable && !offline) {
                    float a = 0, b = 0;
                    if (stemCache.readStem(st, pos, i, a, b)) {
                        sL += a * gg.sub[st]; sR += b * gg.sub[st];
                    }
                } else if (!readable && transportLive && !offline
                           && fallback == 2 && st == fbSub) {
                    // sub-only fallback carrier (see read loop):
                    // dry through the first selected sub's gain
                    sL += inBuf.getSample(0, i) * gg.sub[st];
                    sR += inBuf.getSample(1, i) * gg.sub[st];
                }
            }
            altBuf.setSample(2, i, sL);
            altBuf.setSample(3, i, sR);
        }
        // Face truth: latched stems hold READY across stop
        // (never blank on stop/restart), clear only when the
        // latch genuinely leaves or nothing is selected.
        stemSoloCleanUi.store(!offline && anySel && stemCont.latched
                              && (lastReadable || !transportLive));
        // Latched subs hear the BEAT box (relative numbers, same
        // as full beat): a knob drag while subs sound is audible
        // and the face shows the beat column. Zero beat numbers =
        // transparent, exact raw sum.
        engineSub.p = beatP; engineSub.stemMode = true;
        engineSub.freezeDynamics = offline;
        if (maxSubGain > 0.0f || anySubSel) {
            float* subChans[2] = {altBuf.getWritePointer(2), altBuf.getWritePointer(3)};
            engineSub.process(subChans, 2, n, false);
        } else {
            // No sub sounding: altBuf 2/3 is exact silence; keep
            // the knob glide parked on the beat numbers so the
            // first sub fade-in is already knob-true, skip CPU.
            engineSub.pSm = beatP;
        }
        // Pass 2: full-level sum of whatever is latched.
        // GLITCH FIX 2026-12-20 (tap-tap jumping in LUNA): hoist
        // param lookups OUT of the per-sample loop — gp() string
        // lookups 8x/sample/block starved his 2017 Air audio thread.
        const bool zeroKnobs = gp("clean") == 0.0f && gp("debox") == 0.0f
            && gp("clear") == 0.0f && gp("level") == 0.0f;
        for (int i = 0; i < n; ++i) {
            float gC = gainBuf.getSample(0, i);
            float gV = gainBuf.getSample(1, i);
            float gB = gainBuf.getSample(2, i);
            for (int c = 0; c < 2; ++c) {
                float v = gC * altBuf.getSample(c, i)
                        + gV * altBuf.getSample(4 + c, i) * rescue::kSoloVocalGain
                        + gB * beatBuf.getSample(c, i) * rescue::kSoloBeatGain
                        + altBuf.getSample(2 + c, i);
                bool zeroCombined = gV == 0.0f && gB == 0.0f && maxSubGain == 0.0f
                    && zeroKnobs;
                wetBuf.setSample(c, i, zeroCombined ? v
                    : rescue::flushTiny(rescue::softCeiling(v)));
            }
        }
    } else {
        engine.stemMode = false; engineBeat.stemMode = false; engineSub.stemMode = false;
        // v1.0.34: no realtime-split priming during LEARN (CPU +
        // dreamy path gone). LEARN analysis runs on the clean
        // combined engine, same numbers every repeat.
        for (int c = 0; c < 2; ++c) wetBuf.copyFrom(c, 0, inBuf, c, 0, n);
        engineCombined.p = engine.p;
        if (learnState.load() == 2)
            engineCombined.p.level = apvts.getRawParameterValue("baseLevel")->load();
        engineCombined.stemMode = false;
        float* chans[2] = {wetBuf.getWritePointer(0), wetBuf.getWritePointer(1)};
        engineCombined.process(chans, 2, n, false);
        // v1.0.50 addendum: stem gains stay latched while
        // disengaged (was cacheMix snap to 0); re-engaging the
        // same song sounds stems immediately, a song-switch
        // quarantine still walks them out honestly.
        stemSoloCleanUi.store(false);
    }

    // ---- output: A/B crossfade + insert fade. A is the undelayed
    // original (bit-identical after fade), B undelayed rescued:
    // always time-aligned, host never re-compensates the chain.
    const float wetTarget = sideB ? 1.0f : 0.0f;
    if (!wetMixInit) { wetMix = wetTarget; wetMixInit = true; }
    const float wetInc = 1.0f / std::max(1.0, sr * 0.060); // 60ms A/B
    const float fadeInc = 1.0f / std::max(1.0, sr * 0.010); // v1.0.34 insert fade, zero latency
    const bool delayedDry = false; // v1.0.34 A = undelayed original, always aligned
    float outPeak = 0; double outSq = 0;
    for (int i = 0; i < n; ++i) {
        wetMix = wetTarget > wetMix ? std::min(wetTarget, wetMix + wetInc)
               : wetTarget < wetMix ? std::max(wetTarget, wetMix - wetInc) : wetMix; // v1.0.37
        fadeIn = juce::jlimit(0.0f, 1.0f, fadeIn + fadeInc);
        // Equal-power shaped, sum-normalised: A/B are correlated,
        // raw sin/cos overshot the ceiling to 1.22 mid-fade on a
        // delayed kick (measured pop delta 1.09). Sum=1 keeps the
        // fade smooth and the ceiling honest.
        // GLITCH FIX: no trig per sample once settled (steady B
        // playback was sin+cos+sin every sample for nothing).
        const bool settled = fadeIn >= 1.0f && (wetMix >= 1.0f || wetMix <= 0.0f);
        float gWet = 0.0f, gDry = 0.0f, gFade = 1.0f;
        if (!settled) {
            float sWet = std::sin(wetMix * juce::MathConstants<float>::halfPi);
            float sDry = std::cos(wetMix * juce::MathConstants<float>::halfPi);
            gWet = sWet / (sWet + sDry);
            gDry = sDry / (sWet + sDry);
            gFade = std::sin(fadeIn * juce::MathConstants<float>::halfPi);
        }
        for (int c = 0; c < ch; ++c) {
            float dry = delayedDry ? scratch.getSample(c, i) : inBuf.getSample(c, i);
            float wet = wetBuf.getSample(c, i);
            // v1.0.37 exact ends: A bit-identical, B-zero bit-identical
            float v = (fadeIn >= 1.0f && wetMix >= 1.0f) ? wet
                    : (fadeIn >= 1.0f && wetMix <= 0.0f) ? dry
                    : (gDry * dry + gWet * wet) * gFade;
            buffer.setSample(c, i, settled ? v : rescue::flushTiny(v));
        }
    }
    for (int c = 0; c < ch; ++c) {
        outPeak = std::max(outPeak, buffer.getMagnitude(c, 0, n));
        double r = buffer.getRMSLevel(c, 0, n); outSq += r * r;
    }

    if (engineCombined.learnJustFinished) {
        engineCombined.learnJustFinished = false;
        canonSnap = canon.read();
        pendingGen.store(activeLearnGen.load());
        pendingClean.store(engineCombined.learned.clean);
        pendingDebox.store(engineCombined.learned.debox);
        pendingClear.store(engineCombined.learned.clear);
        pendingLevel.store(engineCombined.learned.level);
        producerAdvice.store(engineCombined.producerAdvice);
        triggerAsyncUpdate();
    }
    if (!learnRequest.load()) { // v1.0.46 push pop never flickers back
        learnState.store(engineCombined.learnState);
        learnProgress.store(engineCombined.learnProgress);
    }
    inLevel.store(inPeak); outLevel.store(outPeak);

    waveAccumIn += inSq * n; waveAccumOut += outSq * n; waveSamples += n;
    wavePeakIn = std::max(wavePeakIn, inPeak); wavePeakOut = std::max(wavePeakOut, outPeak);
    if (++waveCount >= 4) {
        waveCount = 0;
        int wpos = wavePos.load();
        double d = std::max(1L, waveSamples);
        auto dbScale=[](double rms){ double db=20.0*std::log10(std::max(1e-6,rms)); return (float)(std::pow(std::clamp((db+60.0)/60.0,0.0,1.0),1.15)*0.88); };
        waveIn[(size_t)wpos].store(std::max(dbScale(std::sqrt(waveAccumIn / d)), dbScale(wavePeakIn) * 0.45f));
        waveOut[(size_t)wpos].store(std::max(dbScale(std::sqrt(waveAccumOut / d)), dbScale(wavePeakOut) * 0.45f));
        wavePos.store((wpos + 1) % 160);
        waveAccumIn = waveAccumOut = 0; waveSamples = 0; wavePeakIn = wavePeakOut = 0;
    }
}

juce::AudioProcessorEditor* BadTakeRescueProcessor::createEditor() {
    return new BadTakeRescueEditor(*this);
}

void BadTakeRescueProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto state = apvts.copyState();
    state.setProperty("learnState", engineCombined.learnState, nullptr);
    state.setProperty("producerAdvice", producerAdvice.load(), nullptr);
    state.setProperty("sigVer", 48, nullptr);
    state.setProperty("sigValid", engineCombined.sigValid, nullptr);
    state.setProperty("sigClean", engineCombined.sigLearned.clean, nullptr);
    state.setProperty("sigDebox", engineCombined.sigLearned.debox, nullptr);
    state.setProperty("sigClear", engineCombined.sigLearned.clear, nullptr);
    state.setProperty("sigLevel", engineCombined.sigLearned.level, nullptr);
    state.setProperty("sigBox", engineCombined.sigBox, nullptr);
    state.setProperty("sigHarsh", engineCombined.sigHarsh, nullptr);
    state.setProperty("sigBright", engineCombined.sigBright, nullptr);
    state.setProperty("sigNoiseRel", engineCombined.sigNoiseRel, nullptr);
    state.setProperty("sigCrest", engineCombined.sigCrest, nullptr);
    state.setProperty("smartWords", smartEarWords, nullptr);
    state.setProperty("smartBpm", bpmUi.load(), nullptr);
    state.setProperty("smartDisplayBpm", smartDisplayBpm.load(), nullptr);
    state.setProperty("smartKeyRoot", keyRootUi.load(), nullptr);
    state.setProperty("smartKeyMinor", keyMinorUi.load(), nullptr);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, dest);
}

void BadTakeRescueProcessor::setStateInformation(const void* data, int size) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (xml && xml->hasTagName(apvts.state.getType())) {
        auto tree = juce::ValueTree::fromXml(*xml);
        int savedLs = juce::jlimit(0, 2, (int)tree.getProperty("learnState", 0));
        if (savedLs == 1) savedLs = 0; // mid-LEARN restore: idle/red rearmed, never stuck
        engineCombined.learnState = savedLs;
        engineCombined.learning = false; engineCombined.learnFrozen = false;
        learnState.store(savedLs);
        learnRearmed.store(true);
        producerAdvice.store(juce::jlimit(0, 7, (int)tree.getProperty("producerAdvice", 0)));
        if ((int)tree.getProperty("sigVer", 0) == 48 && (bool)tree.getProperty("sigValid", false)) {
            auto cl = [](double v, double lo, double hi) {
                return std::isfinite(v) ? juce::jlimit(lo, hi, v) : lo; };
            engineCombined.sigValid = true;
            engineCombined.sigLearned.clean = (float)cl((double)tree.getProperty("sigClean", 0.0), -5, 5);
            engineCombined.sigLearned.debox = (float)cl((double)tree.getProperty("sigDebox", 0.0), -5, 5);
            engineCombined.sigLearned.clear = (float)cl((double)tree.getProperty("sigClear", 0.0), -5, 5);
            engineCombined.sigLearned.level = (float)cl((double)tree.getProperty("sigLevel", 0.0), -5, 5);
            engineCombined.sigBox = cl((double)tree.getProperty("sigBox", 0.0), 0, 5);
            engineCombined.sigHarsh = cl((double)tree.getProperty("sigHarsh", 0.0), 0, 5);
            engineCombined.sigBright = cl((double)tree.getProperty("sigBright", 0.0), 0, 5);
            engineCombined.sigNoiseRel = cl((double)tree.getProperty("sigNoiseRel", -80.0), -120, 20);
            engineCombined.sigCrest = cl((double)tree.getProperty("sigCrest", 0.0), 0, 60);
        }
        smartEarWords = tree.getProperty("smartWords", "").toString();
        bpmUi.store(juce::jlimit(0.0f, 300.0f, (float)tree.getProperty("smartBpm", 0.0)));
        smartDisplayBpm.store(juce::jlimit(0, 300, (int)tree.getProperty("smartDisplayBpm", 0)));
        keyRootUi.store(juce::jlimit(-1, 11, (int)tree.getProperty("smartKeyRoot", -1)));
        keyMinorUi.store((bool)tree.getProperty("smartKeyMinor", false));
        apvts.replaceState(tree);
        // v1.0.33 restored session: numbers/boxes exactly as saved,
        // transient state reset + fade-in (restored B used to jump
        // in with stale filters/cache = pop), latency truthful
        // before the first block sounds.
        resetTransientState();
        normalizeLatch();
        invalidateStems(true); // restored cache is stale: never sound it
        bool stems = apvts.getRawParameterValue("stemEngaged")->load() > 0.5f
            || apvts.getRawParameterValue("muteBeat")->load() > 0.5f
            || apvts.getRawParameterValue("muteWords")->load() > 0.5f;
        updateReportedLatency(stems);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new BadTakeRescueProcessor();
}

// ---- v1.0.9 machine lock ----
static juce::File licenseFile() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("DGUTTA912");
    dir.createDirectory();
    return dir.getChildFile("bad-take-rescue.license");
}
void BadTakeRescueProcessor::loadLicense() {
#ifdef DGUTTA_OWNER_UNLOCKED
    unlocked.store(true); // Gutta's own copy: no lock, no code, ever.
    return;
#endif
    machineCodeText = rescue_lock::machineCode(
        juce::SystemStats::getUniqueDeviceID().toStdString());
    auto f = licenseFile();
    if (f.existsAsFile())
        unlocked.store(rescue_lock::codeValid(machineCodeText.toStdString(),
                                              f.loadFileAsString().toStdString()));
}
bool BadTakeRescueProcessor::tryUnlock(const juce::String& code) {
    if (!rescue_lock::codeValid(machineCodeText.toStdString(), code.toStdString()))
        return false;
    licenseFile().replaceWithText(code.trim().toUpperCase());
    unlocked.store(true);
    return true;
}
