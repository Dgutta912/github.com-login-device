#include "PluginProcessor.h"
#include "PluginEditor.h"
#if defined(__APPLE__) || defined(__linux__)
#include <dlfcn.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

const char* BadTakeRescueProcessor::presetNames(int i) {
    static const char* n[] = {"GUTTA CLEAN MIC", "GUTTA PHONE TAKE", "GUTTA CLOSET BOX", "GUTTA 1AM DEMO"}; // v1.0.7 always starts CLEAN MIC
    return n[juce::jlimit(0, numPresets - 1, i)];
}
rescue::Params BadTakeRescueProcessor::presetParams(int i) {
    switch (i) {
        case 1: return {1.2f, 1.8f, 1.2f, 0.0f};   // phone take
        case 2: return {1.0f, 2.2f, 0.6f, 0.0f};   // closet box: de-box
        case 3: return {1.4f, 1.4f, 1.0f, 0.8f};   // 1am: clean + lift, no cutout
        default: return {0.0f, 0.0f, 0.0f, 0.0f};   // v1.0.11 his order: ALL knobs start at ZERO
    }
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
    loadLicense(); startTimer(50);
    starterThread = std::thread([this]{ starterLoop(); }); // v1.0.37
    // v1.0.36 no audio-thread allocation ever: every scratch buffer
    // exists from construction (8192 cap), prepare only grows it on
    // the host thread. processChunk never calls setSize.
    scratch.setSize(2,8192); wordsBuf.setSize(2,8192); beatBuf.setSize(2,8192);
    dryBuf.setSize(2,8192); rawBuf.setSize(4,8192); altBuf.setSize(6,8192);
    wetBuf.setSize(2,8192); inBuf.setSize(2,8192);
    for (auto& a : waveIn) a.store(0);
    for (auto& a : waveOut) a.store(0);
}
BadTakeRescueProcessor::~BadTakeRescueProcessor() {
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
        if (stopOnly) { stemCache.stop(); continue; } // ZERO
        if (gen != learnGen.load()) continue; // stale: ZERO/newer LEARN won
        stemCache.startLearn(pos, sr, modelPath().toStdString());
    }
}
// v1.0.37 ZERO law (message thread, instant): A/red/all zero incl.
// stem memories, learned cleared, stays zero. LEARN after ZERO
// relearns fresh; B/new numbers only when that LEARN finishes.
void BadTakeRescueProcessor::zeroAll() {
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
    stemStateUi.store(0); stemProgressUi.store(0); stemSoloCleanUi.store(false);
    stemUiSuppressed.store(true); learnRearmed.store(true); // ZERO rearms LEARN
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
    candidates.add(userBackup);
    candidates.add(juce::File("/Library/Application Support/DGUTTA912/scnet.int8.onnx"));
    for (auto& c : candidates) {
        if (c.existsAsFile() && c.getSize() > 1000000) {
            // Keep a user App Support backup warm (message thread
            // only: modelPath is called from timerCallback).
            if (c != userBackup && !userBackup.existsAsFile()) {
                userBackup.getParentDirectory().createDirectory();
                c.copyFileTo(userBackup);
            }
            return c.getFullPathName();
        }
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
        stemStateUi.store(ready ? 2 : 1);
        stemProgressUi.store(ready ? 1.0f : stemCache.progress.load());
    }
    {   // v1.0.33 latency follows stem engagement (message thread)
        bool stems = apvts.getRawParameterValue("stemEngaged")->load() > 0.5f
            || apvts.getRawParameterValue("muteBeat")->load() > 0.5f
            || apvts.getRawParameterValue("muteWords")->load() > 0.5f;
        updateReportedLatency(stems);
    }
    if (zeroRequest.exchange(false)) zeroAll();
    transportPlayingUi.store(stemCache.transportPlaying.load());
    if (learnRequest.exchange(false)) {
        // v1.0.39 click-restart fault: LEARN clicked while learning/
        // separating/ready restarted separation from 0. Duplicate
        // LEARN holds numbers+stems exactly; ZERO/preset rearm it.
        // v1.0.40 live fault fix: hold ONLY while learning/separating.
        // v1.0.39 also held at stemState 2 (READY), so after the first
        // song LEARN was dead forever until ZERO/preset and stems for
        // a new song never started. READY + LEARN = fresh relearn.
        if (!learnRearmed.load() && !stemUiSuppressed.load()
            && (learnState.load() == 1 || stemStateUi.load() == 1)) {
            // hold: same song, same numbers, stems keep cooking
        } else {
        learnRearmed.store(false);
        // v1.0.37 message thread posts only (pinwheel fix): analysis
        // starts now, separation start (model/join/alloc) in background.
        int gen = learnGen.fetch_add(1) + 1;
        activeLearnGen.store(gen);
        stemUiSuppressed.store(false);
        engineCombined.startLearn(); engine.cancelLearn();
        producerAdvice.store(0); // fresh LEARN, fresh Producer word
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
}

// v1.0.33: transient state only -- learned numbers, per-side boxes,
// preset, LEARN state and stem background all survive. Stale
// cacheMix/prevCache/solo-HP/split buffers across a re-prepare or
// restore were the restart pop (0.570) and seek gap (399 spl).
void BadTakeRescueProcessor::resetTransientState() {
    engine.p.clean = apvts.getRawParameterValue("clean")->load();
    engine.p.debox = apvts.getRawParameterValue("debox")->load();
    engine.p.clear = apvts.getRawParameterValue("clear")->load();
    engine.p.level = apvts.getRawParameterValue("level")->load();
    engine.resetTransient();
    engineBeat.resetTransient();
    engineCombined.p = engine.p;
    engineCombined.resetTransient();
    monitor.resetTransient();
    cacheMix = 0.0f;
    for (auto& v : prevCache) v = 0.0f;
    soloHp[0].reset(); soloHp[1].reset();
    lastBlockPos = INT64_MIN; lastBlockEnd = INT64_MIN;
    wetMixInit = false;
    soloGainC = 1.0f; soloGainV = 0.0f; soloGainB = 0.0f;
    for (auto& row : dryRing) for (auto& v : row) v = 0.0f;
    dryRingPos = 0;
    fadeRequest.store(true);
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
    if (preparedSr != sr) {
        engine.prepare(sr);
        engineBeat.prepare(sr);
        engineCombined.prepare(sr);
        monitor.prepare(sr);
        preparedSr = sr;
    }
    // v1.0.33 same-rate re-prepare (stop/start, insert, bounce,
    // buffer change) resets transient state; learned numbers/boxes
    // and beat background are preserved.
    resetTransientState();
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
                        wordsBuf.getNumSamples(), altBuf.getNumSamples()});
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
        engine.zeroAll(); engineBeat.zeroAll(); engineCombined.zeroAll();
        cacheMix = 0.0f; soloGainC = 1.0f; soloGainV = 0.0f; soloGainB = 0.0f;
        for (auto& g : superGains) g = 0.0f;
        for (auto& v : prevCache) v = 0.0f;
    }
    const bool offline = isNonRealtime();
    engine.freezeDynamics = offline; // v1.0.8 bounce guard (Move On intro eaten)
    engineCombined.freezeDynamics = offline;
    if (offline && engineCombined.learning) engineCombined.freezeLearn(); // never finish/flip mid-bounce
    int64_t pos = hostPos.load(); bool isPlaying = true;
    if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) {
        if (p->getTimeInSamples()) pos = *p->getTimeInSamples();
        isPlaying = p->getIsPlaying();
    }
    pos += posOffset;
    // v1.0.32 IDLE BUZZ FIX kept: cache only sounds while playing
    // AND advancing; stopped = realtime on actual input.
    const bool advancing = offline || pos != lastBlockPos;
    const bool seekJump = !offline && lastBlockEnd != INT64_MIN
        && pos != lastBlockEnd && isPlaying
        && std::llabs(pos - lastBlockEnd) > (int64_t)std::max(4096, n * 4)
        && posOffset == 0;
    lastBlockPos = pos; lastBlockEnd = pos + n;
    const bool transportLive = offline || scnetcache::cacheUsable(isPlaying, advancing);
    hostPos.store(pos + n);
    if (fadeRequest.exchange(false)) fadeIn = 0.0f;
    if (seekJump) { // seek/loop/restart: back to clean-combined
        for (auto& v : prevCache) v = 0.0f; // hold, short fade, no
        fadeIn = std::min(fadeIn, 0.0f);     // stale stem sample
        cacheMix = 0.0f;
        soloGainC = 1.0f; soloGainV = 0.0f; soloGainB = 0.0f;
    }
    // Keep the original; capture + dry ring always primed so the
    // delayed-dry path is warm the moment stems engage.
    // v1.0.36 buffers preallocated (ctor/prepare), chunk capped: no setSize here
    for (int c = 0; c < 2; ++c)
        inBuf.copyFrom(c, 0, buffer, std::min(c, ch - 1), 0, n);
    if (!offline) {
        stemCache.capture(pos, inBuf.getReadPointer(0), inBuf.getReadPointer(1),
                          n, isPlaying && advancing);
    }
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
        // knobs) and the face says SOLO WAITING. When cache stems
        // cover the playhead they crossfade in peacefully
        // (300ms stem ramp, then 120ms solo crossfade).
        // Combined is ALWAYS the clean combined engine, so
        // stem ON->OFF returns exact clean combined with no
        // dreamy residue. Zero latency throughout.
        monitor.soloSide = 0;
        for (int c = 0; c < 2; ++c) dryBuf.copyFrom(c, 0, inBuf, c, 0, n); // undelayed clean dry
        bool cacheTarget = transportLive && !offline && stemCache.readyAt(pos);
        bool cacheReadable = false;
        if (!offline) {
            cacheReadable = true;
            for (int i = 0; i < n && cacheReadable; ++i) {
                float vL,vR,bL,bR,dL,dR;
                cacheReadable = stemCache.read(pos, i, vL, vR, bL, bR, dL, dR);
                if (cacheReadable) {
                    wordsBuf.setSample(0,i,vL); wordsBuf.setSample(1,i,vR);
                    beatBuf.setSample(0,i,bL);  beatBuf.setSample(1,i,bR);
                }
            }
        }
        if (!cacheReadable) { wordsBuf.clear(0, n); beatBuf.clear(0, n); }
        float target = (cacheTarget && cacheReadable) ? 1.0f : 0.0f;
        // Peaceful arrival (300ms) / quicker honest return to the
        // clean hold when cache is lost (80ms). Stems scale by
        // sin(mix); at mix 0 they contribute exactly nothing.
        float incUp = 1.0f / std::max(1.0, sr * 0.300);
        float incDn = 1.0f / std::max(1.0, sr * 0.080);
        float mixStart = cacheMix;
        for (int i = 0; i < n; ++i) {
            // v1.0.37 move-toward without oscillation at target
            cacheMix = target > cacheMix ? std::min(target, cacheMix + incUp)
                     : target < cacheMix ? std::max(target, cacheMix - incDn) : cacheMix;
            float a = std::sin(cacheMix * juce::MathConstants<float>::halfPi);
            wordsBuf.setSample(0,i,wordsBuf.getSample(0,i)*a);
            wordsBuf.setSample(1,i,wordsBuf.getSample(1,i)*a);
            beatBuf.setSample(0,i,beatBuf.getSample(0,i)*a);
            beatBuf.setSample(1,i,beatBuf.getSample(1,i)*a);
        }
        (void)mixStart;
        rawBuf.copyFrom(0,0,wordsBuf,0,0,n); rawBuf.copyFrom(1,0,wordsBuf,1,0,n);
        rawBuf.copyFrom(2,0,beatBuf,0,0,n); rawBuf.copyFrom(3,0,beatBuf,1,0,n);
        auto gp = [&](const char* id){ return apvts.getRawParameterValue(id)->load(); };
        // Separate boxes period (unchanged): each stem reads only
        // its own memory column; combined display never moves
        // volume/knobs. Beat box DE-BOX, vocal box MUD (face).
        rescue::Params vocalP{gp("vocalClean"),gp("vocalDebox"),gp("vocalClear"),gp("vocalLevel")};
        auto rel=[&](const char* id,const char* base){ return juce::jlimit(-5.0f,5.0f,gp(id)-gp(base)); };
        rescue::Params beatP{rel("beatClean","baseClean"),rel("beatDebox","baseDebox"),rel("beatClear","baseClear"),rel("beatLevel","baseLevel")};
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
        engineCombined.p = rescue::Params{gp("clean"),gp("debox"),gp("clear"),gp("level")};
        engineCombined.stemMode = false;
        float* combChans[2] = {altBuf.getWritePointer(0), altBuf.getWritePointer(1)};
        engineCombined.process(combChans, 2, n, false);
        const bool cacheArrived = target > 0.5f && cacheMix > 0.98f;
        stemSoloCleanUi.store(cacheArrived); // v1.0.39 hold on stop: stems ready stays ready, never blanks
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
        // Solo targets: a stem only sounds once cache has fully
        // arrived; before that combined holds at full level.
        // Offline bounce is always the full combined mix.
        const bool soloV = (muteBeatP || (stemMaskP & 1)) && !offline && cacheArrived;
        const bool soloB = (muteWordsP || (stemMaskP & 2)) && !offline && cacheArrived;
        const bool subSolo = (stemMaskP & 0x3c) && !(stemMaskP & 2) && !muteWordsP && !offline && cacheArrived;
        const float tC = (!soloV && !soloB && !subSolo) ? 1.0f : 0.0f;
        const float tV = soloV ? 1.0f : 0.0f;
        const float tB = soloB ? 1.0f : 0.0f;
        if (!wetMixInit) { soloGainC = tC; soloGainV = tV; soloGainB = tB; }
        const float soloInc = 1.0f / std::max(1.0, sr * 0.120); // 120ms peaceful
        auto moveGain = [&](float g, float t) { // v1.0.37 no oscillation at target
            return t > g ? std::min(t, g + soloInc)
                 : t < g ? std::max(t, g - soloInc) : g;
        };
        // v1.0.34b EXACT REPRO FIX (Gutta home 2026-12-16): mash
        // stem ON then OFF made the whole song dreamy. Cause
        // class: combined morphing to dry+stem-deltas while solo
        // was on, revealed on OFF. LAW NOW: combined is ALWAYS
        // the clean combined engine (the mix sound that works),
        // before/during/after solo, cache or no cache. Stem
        // boxes shape the solo stem only; regular knobs shape
        // combined. ON->OFF returns exact clean combined, no
        // mask tail, no residue. All engines run every block so
        // filter state is identical to a never-soloed instance.
        for (int i = 0; i < n; ++i) {
            soloGainC = moveGain(soloGainC, tC);
            soloGainV = moveGain(soloGainV, tV);
            soloGainB = moveGain(soloGainB, tB);
            float norm = soloGainC + soloGainV + soloGainB;
            if (norm < 1e-6f) norm = 1.0f;
            for (int c = 0; c < 2; ++c) {
                float combined = altBuf.getSample(c, i); // exact clean combined, always
                float v = (soloGainC * combined
                    + soloGainV * altBuf.getSample(4 + c, i) * rescue::kSoloVocalGain
                    + soloGainB * beatBuf.getSample(c, i) * rescue::kSoloBeatGain) / norm;
                // v1.0.37 zero combined = exact dry, no ceiling touch
                bool zeroCombined = soloGainV == 0.0f && soloGainB == 0.0f
                    && gp("clean") == 0.0f && gp("debox") == 0.0f
                    && gp("clear") == 0.0f && gp("level") == 0.0f;
                wetBuf.setSample(c, i, zeroCombined ? v
                    : rescue::flushTiny(rescue::softCeiling(v)));
            }
        }
        // v1.0.37 six-stem super solo (drums/bass/other/gtr class):
        // raw cached stem, 120ms fade through combined, hold combined
        // until cache covers playhead (SOLO WAITING truth on face).
        // v1.0.40 latched sub-stems SUM (cut instruments in/out).
        // BEAT lit = full beat already sounds, subs are its lights
        // only (no double-count). Each sub fades on its own gain.
        {
            float inc = 1.0f / std::max(1.0, sr * 0.120);
            bool anySub = false;
            for (int st = 2; st < 6; ++st) {
                bool on = subSolo && (stemMaskP & (1 << st));
                float target = on ? 1.0f : 0.0f;
                if (superGains[st] > 0.0f || target > 0.0f) anySub = true;
                (void)target;
            }
            if (anySub && !offline) {
                for (int i = 0; i < n; ++i) {
                    float sL = 0, sR = 0, gSum = 0;
                    for (int st = 2; st < 6; ++st) {
                        bool on = subSolo && (stemMaskP & (1 << st));
                        float target = on ? 1.0f : 0.0f;
                        float& g = superGains[st];
                        g = target > g ? std::min(target, g + inc)
                          : target < g ? std::max(target, g - inc) : g;
                        if (g > 0.0f) { float a=0,b=0;
                            if (stemCache.readStem(st, pos, i, a, b)) { sL += a*g; sR += b*g; gSum += g; } }
                    }
                    // fade combined/vocal bed out as subs arrive
                    float bed = 1.0f - juce::jmin(1.0f, gSum);
                    wetBuf.setSample(0,i, wetBuf.getSample(0,i)*bed + sL);
                    wetBuf.setSample(1,i, wetBuf.getSample(1,i)*bed + sR);
                }
            } else for (int st = 2; st < 6; ++st) superGains[st] = 0.0f;
        }
    } else {
        engine.stemMode = false; engineBeat.stemMode = false;
        // v1.0.34: no realtime-split priming during LEARN (CPU +
        // dreamy path gone). LEARN analysis runs on the clean
        // combined engine, same numbers every repeat.
        for (int c = 0; c < 2; ++c) wetBuf.copyFrom(c, 0, inBuf, c, 0, n);
        engineCombined.p = engine.p;
        engineCombined.stemMode = false;
        float* chans[2] = {wetBuf.getWritePointer(0), wetBuf.getWritePointer(1)};
        engineCombined.process(chans, 2, n, false);
        cacheMix = 0.0f;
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
        float sWet = std::sin(wetMix * juce::MathConstants<float>::halfPi);
        float sDry = std::cos(wetMix * juce::MathConstants<float>::halfPi);
        float gWet = sWet / (sWet + sDry);
        float gDry = sDry / (sWet + sDry);
        float gFade = std::sin(fadeIn * juce::MathConstants<float>::halfPi);
        for (int c = 0; c < ch; ++c) {
            float dry = delayedDry ? scratch.getSample(c, i) : inBuf.getSample(c, i);
            float wet = wetBuf.getSample(c, i);
            // v1.0.37 exact ends: A bit-identical, B-zero bit-identical
            float v = (fadeIn >= 1.0f && wetMix >= 1.0f) ? wet
                    : (fadeIn >= 1.0f && wetMix <= 0.0f) ? dry
                    : (gDry * dry + gWet * wet) * gFade;
            buffer.setSample(c, i, (fadeIn >= 1.0f && (wetMix >= 1.0f || wetMix <= 0.0f))
                ? v : rescue::flushTiny(v));
        }
    }
    for (int c = 0; c < ch; ++c) {
        outPeak = std::max(outPeak, buffer.getMagnitude(c, 0, n));
        double r = buffer.getRMSLevel(c, 0, n); outSq += r * r;
    }

    if (engineCombined.learnJustFinished) {
        engineCombined.learnJustFinished = false;
        pendingGen.store(activeLearnGen.load());
        pendingClean.store(engineCombined.learned.clean);
        pendingDebox.store(engineCombined.learned.debox);
        pendingClear.store(engineCombined.learned.clear);
        pendingLevel.store(engineCombined.learned.level);
        producerAdvice.store(engineCombined.producerAdvice);
        triggerAsyncUpdate();
    }
    learnState.store(engineCombined.learnState);
    learnProgress.store(engineCombined.learnProgress);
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
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, dest);
}

void BadTakeRescueProcessor::setStateInformation(const void* data, int size) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (xml && xml->hasTagName(apvts.state.getType())) {
        auto tree = juce::ValueTree::fromXml(*xml);
        engineCombined.learnState = juce::jlimit(0, 2, (int)tree.getProperty("learnState", 0));
        learnState.store(engineCombined.learnState);
        producerAdvice.store(juce::jlimit(0, 7, (int)tree.getProperty("producerAdvice", 0)));
        apvts.replaceState(tree);
        // v1.0.33 restored session: numbers/boxes exactly as saved,
        // transient state reset + fade-in (restored B used to jump
        // in with stale filters/cache = pop), latency truthful
        // before the first block sounds.
        resetTransientState();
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
