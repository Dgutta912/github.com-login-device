#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <complex>
#if defined(__APPLE__) || defined(__linux__)
#include <dlfcn.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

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
    wetBuf.setSize(2,8192); inBuf.setSize(2,8192); gainBuf.setSize(3,8192);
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
    smartFeedStarted.store(false); lastSmartEstimateSec = -1;
}
void BadTakeRescueProcessor::postSmartAnalyze(int tag) {
    smartWorker.post(smartEars.snapshot(), smartEars.decimatedRate(),
                     learnGen.load(), tag);
}
bool BadTakeRescueProcessor::pollSmart() {
    gutta::TempoKey tk; int gen = 0, tag = 0;
    if (!smartWorker.takeResult(tk, gen, tag)) return false;
    if (gen != learnGen.load()) return false; // ZERO/preset/new LEARN won
    applySmartTk(tk);
    return true;
}
void BadTakeRescueProcessor::applySmartTk(gutta::TempoKey tk) {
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
    if (learnState.load() == 2) publishHandshake(); // words+tempo hand-to-hand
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
    tapResetRequest.store(true); tap.active.store(false); tapPublished.store(false);
    engineCombined.cancelLearn(); engine.cancelLearn();
    learnState.store(0); learnProgress.store(0); producerAdvice.store(0);
    learnRearmed.store(true);
}
void BadTakeRescueProcessor::tapReset() {
    tap.signal = tap.sumSq = tap.lowSq = 0;
    tap.peak = tap.detEnvSq = tap.prevEnv = tap.prevSample = 0;
    tap.lowL = tap.lowR = 0; tap.trans = tap.zc = 0; tap.armed = true;
    for (auto& b : tap.hist) b = 0;
    tap.crestSignal = tap.crestMonoE = tap.crestEnergySamples = 0;
    tap.crestPeak = 0; tap.chunkFill = 0;
    tap.chunkPeakMono = tap.chunkRawPeak = 0; tap.chunkMonoE = 0;
    tap.crestDb = -1; tap.done.store(false); tap.active.store(true);
}
void BadTakeRescueProcessor::tapFeed(const float* L, const float* R, int n, double sr) {
    if (!tap.active.load() || tap.done.load()) return;
    const float detAtk = 1.0f - std::exp(-1.0f / (0.008f * (float)sr));
    const float detRel = 1.0f - std::exp(-1.0f / (0.040f * (float)sr));
    const float lowA = 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * 200.0f / (float)sr);
    for (int i = 0; i < n; ++i) {
        float rawL = L[i], rawR = R ? R[i] : L[i];
        if (!std::isfinite(rawL)) rawL = 0;
        if (!std::isfinite(rawR)) rawR = 0;
        float rawMax = juce::jmax(std::abs(rawL), std::abs(rawR));
        float mono = 0.5f * (rawL + rawR);
        // Precise origCrest: canonical 512 chunks, energy every chunk,
        // signal clock peak-relative (mirror Precise solo definition).
        tap.chunkMonoE += (double)mono * mono;
        tap.chunkPeakMono = juce::jmax(tap.chunkPeakMono, std::abs(mono));
        tap.chunkRawPeak = juce::jmax(tap.chunkRawPeak, rawMax);
        if (++tap.chunkFill >= 512) {
            tap.crestPeak = juce::jmax(tap.crestPeak, tap.chunkRawPeak);
            float sigGate = juce::jmax(1.0e-6f, tap.crestPeak * 3.1623e-5f);
            tap.crestMonoE += tap.chunkMonoE; tap.crestEnergySamples += 512;
            if (tap.chunkPeakMono > sigGate) tap.crestSignal += 512;
            tap.chunkFill = 0; tap.chunkMonoE = 0;
            tap.chunkPeakMono = tap.chunkRawPeak = 0;
        }
        // Pressure dynamics: mirror Pressure solo capture exactly.
        if (rawMax > 0.003f || tap.signal > 0) {
            tap.signal += 1;
            tap.sumSq += 0.5 * ((double)rawL * rawL + (double)rawR * rawR);
            tap.lowL += lowA * (rawL - tap.lowL);
            tap.lowR += lowA * (rawR - tap.lowR);
            tap.lowSq += 0.5 * ((double)tap.lowL * tap.lowL + (double)tap.lowR * tap.lowR);
            tap.peak = juce::jmax(tap.peak, rawMax);
            float detSq = rawMax * rawMax;
            tap.detEnvSq += (detSq > tap.detEnvSq ? detAtk : detRel) * (detSq - tap.detEnvSq);
            if (!std::isfinite(tap.detEnvSq) || tap.detEnvSq < 1e-12f) tap.detEnvSq = 0;
            float detDb = juce::Decibels::gainToDecibels(std::sqrt(tap.detEnvSq), -80.0f);
            int bin = juce::jlimit(0, 160, (int)std::round((detDb + 80.0f) * 2.0f));
            ++tap.hist[bin];
            tap.prevEnv += 0.02f * (rawMax - tap.prevEnv);
            float armHi = 0.45f * tap.peak, armLo = 0.22f * tap.peak;
            if (tap.armed && tap.prevEnv > armHi) { ++tap.trans; tap.armed = false; }
            else if (!tap.armed && tap.prevEnv < armLo) tap.armed = true;
            if ((rawL >= 0) != (tap.prevSample >= 0)) ++tap.zc;
            tap.prevSample = rawL;
        }
        if (tap.signal >= 25.0 * sr && tap.crestSignal >= 25.0 * sr) {
            tap.done.store(true);
            break;
        }
    }
}
void BadTakeRescueProcessor::publishTap() {
    if (!tap.done.load() || tapPublished.load()) return;
    double sr = preparedSr > 0 ? preparedSr : 44100.0;
    double n = juce::jmax(1.0, tap.signal);
    float rmsDb = (float)(10.0 * std::log10(tap.sumSq / n + 1e-12));
    float peakDb = juce::Decibels::gainToDecibels(tap.peak, -60.0f);
    float crest = peakDb - rmsDb;
    float lowRatio = (float)(tap.lowSq / juce::jmax(1e-12, tap.sumSq));
    float zcr = (float)(tap.zc / juce::jmax(1.0, n));
    float transPerSec = (float)(tap.trans / juce::jmax(0.1, n / sr));
    int src = 1;
    bool dynamicFullMix = crest > 16.0f && crest <= 26.0f
                       && lowRatio >= 0.12f && lowRatio <= 0.88f && zcr > 0.006f;
    bool steadyFullMix = crest >= 7.0f && crest <= 17.0f
                       && lowRatio > 0.40f && zcr > 0.006f;
    bool broadbandLowMix = zcr > 0.02f && crest >= 7.0f && lowRatio > 0.55f;
    if (dynamicFullMix || steadyFullMix || broadbandLowMix) src = 4;
    else if (lowRatio > 0.55f) src = 3;
    else if (crest > 12.0f || transPerSec > 4.0f) src = 2;
    else if (crest < 7.0f && lowRatio > 0.25f && zcr > 0.006f) src = 4;
    float stage = std::round(juce::jlimit(-18.0f, 18.0f, -12.0f - peakDb) * 10.0f) / 10.0f;
    long total = 0; for (auto b : tap.hist) total += b;
    float detP95 = -40.0f;
    if (total > 0) {
        double want = 0.95 * (double)total; long acc = 0;
        for (int i = 0; i < 161; ++i) {
            if (acc + tap.hist[i] >= want) {
                double frac = tap.hist[i] > 0
                    ? juce::jlimit(0.0, 1.0, (want - (double)acc) / (double)tap.hist[i]) : 0.0;
                detP95 = -80.0f + 0.5f * (float)i - 0.25f + 0.5f * (float)frac + stage;
                break;
            }
            acc += tap.hist[i];
        }
    }
    // Precise crest: peak vs mono RMS over signal samples.
    float crestRmsDb = (float)(10.0 * std::log10(
        tap.crestMonoE / juce::jmax(1.0, tap.crestSignal) + 1e-18));
    float origCrest = juce::Decibels::gainToDecibels(tap.crestPeak, -90.0f) - crestRmsDb;
    tap.crestDb = origCrest;
    juce::DynamicObject* obj = nullptr;
    auto v = gutta_hs::loadForPublish(obj);
    auto* po = new juce::DynamicObject();
    po->setProperty("crest", crest); po->setProperty("lowRatio", lowRatio);
    po->setProperty("zcr", zcr); po->setProperty("transPerSec", transPerSec);
    po->setProperty("detP95Staged", detP95); po->setProperty("peakDb", peakDb);
    po->setProperty("rmsDb", rmsDb);
    po->setProperty("bpm", lastTk.valid ? lastTk.bpm : 0.0f);
    po->setProperty("src", src);
    obj->setProperty("pressureOrig", juce::var(po));
    obj->setProperty("pressureTs", gutta_hs::nowSec());
    obj->setProperty("origCrest", origCrest);
    gutta_hs::save(v);
    tapPublished.store(true);
}
void BadTakeRescueProcessor::zeroAll() {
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
    stemStateUi.store(0); stemProgressUi.store(0); stemSoloCleanUi.store(false);
    stemUiSuppressed.store(true); learnRearmed.store(true); // ZERO rearms LEARN
    smartArmed.store(false); smartResetRequest.store(true);
    clearSmart(); tapResetRequest.store(true); tap.active.store(false);
    tapPublished.store(false);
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
        stemEtaUi.store(ready ? 0 : stemCache.etaSec.load()); // v1.0.47
    }
    {   // v1.0.33 latency follows stem engagement (message thread)
        bool stems = apvts.getRawParameterValue("stemEngaged")->load() > 0.5f
            || apvts.getRawParameterValue("muteBeat")->load() > 0.5f
            || apvts.getRawParameterValue("muteWords")->load() > 0.5f;
        updateReportedLatency(stems);
    }
    if (zeroRequest.exchange(false)) zeroAll();
    pollSmart();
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
    if (tap.done.load() && !tapPublished.load() && learnState.load() == 2)
        publishTap();
    // v1.0.41 smart ears: estimate on message thread, first at 15s
    // heard then every 5s more song; a jump needs two agreeing
    // reads so the face never flip-flops BPM/key mid-song.
    if (smartArmed.load() && learnState.load() != 2) {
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
        tapResetRequest.store(true); tapPublished.store(false);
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
        // v1.0.46 separation starter waits for real play: pushed
        // stopped, nothing runs until transport moves.
        if (transportLiveProc.load()) postStarter(false, gen);
        else pendingStarterGen.store(gen);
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
    publishHandshake();
    postSmartAnalyze(0); // final words/tempo on worker
    if (tap.done.load()) publishTap();
}

// BUNDLE HAND-TO-HAND (own plugins only, local temp file, no audio
// leaves the machine): publish the ORIGINAL song's 7-band shape and
// the shape after Rescue's learned EQ, so Precise downstream can
// compute from the original song (chain numbers = solo supposed,
// honestly -- it knows what upstream did). Plus the shared BPM/key
// read and the learned numbers. Message thread only.
void BadTakeRescueProcessor::publishHandshake() {
    // Fresh shared read at publish: face/words/handshake one estimate,
    // never a stale 15 s read racing the LEARN finish.
    // Words/tempo arrive via worker applySmartTk; publish merges.
    auto& e = engineCombined;
    if (e.learnBandSamples < 44100) return; // no real capture, publish nothing
    double sr = preparedSr > 0 ? preparedSr : 44100.0;
    float origDb[7], sorted[7];
    for (int b = 0; b < 7; ++b) {
        double mean = e.learnBandEnergy[b] / (double)e.learnBandSamples;
        origDb[b] = (float)(10.0 * std::log10(std::max(1e-12, mean)));
        sorted[b] = origDb[b];
    }
    std::sort(sorted, sorted + 7); float mid = sorted[3];
    // Rescue EQ response at the band homes (learned knobs, dyn=0):
    // HP blend + box peak + harsh peak + presence peak + air shelf.
    rescue::Params lp{pendingClean.load(), pendingDebox.load(),
                      pendingClear.load(), pendingLevel.load()};
    auto biquadDb = [](const double c[5], double sr_, double f) {
        double w = 2 * M_PI * f / sr_;
        std::complex<double> z1 = std::exp(std::complex<double>(0, -w));
        std::complex<double> z2 = z1 * z1;
        std::complex<double> H = (c[0] + c[1] * z1 + c[2] * z2)
                               / (1.0 + c[3] * z1 + c[4] * z2);
        return 20.0 * std::log10(std::max(1e-9, std::abs(H)));
    };
    double c[5]; float postDb[7];
    float cleanPos = std::clamp(lp.clean, 0.0f, 5.0f);
    float boxGain = lp.debox < 0 ? -lp.debox
                                 : -std::min(3.0f, std::clamp(lp.debox, 0.0f, 5.0f) * 1.1f);
    for (int b = 0; b < 7; ++b) {
        double f = rescue::Engine::bandFreq7[b]; double g = 0;
        rescue::coeffsHP(sr, 2 + cleanPos * 8.0, 0.707, c);
        double blend = std::clamp(lp.clean * 2.0f, 0.0f, 1.0f);
        g += 20.0 * std::log10(std::max(1e-9,
            (1.0 - blend) + blend * std::pow(10.0, biquadDb(c, sr, f) / 20.0)));
        rescue::coeffsPeak(sr, e.flavor == 2 ? 260 : 300, 0.6, boxGain, c);
        g += biquadDb(c, sr, f);
        rescue::coeffsPeak(sr, 3400, 1.1, -cleanPos * 0.35, c);
        g += biquadDb(c, sr, f);
        rescue::coeffsPeak(sr, 6000, 0.8, lp.clear * 2.4, c);
        g += biquadDb(c, sr, f);
        rescue::coeffsHighShelf(sr, 10500, lp.clear * 0.8, c);
        g += biquadDb(c, sr, f);
        postDb[b] = origDb[b] + (float)g;
    }
    float postSorted[7]; for (int b = 0; b < 7; ++b) postSorted[b] = postDb[b];
    std::sort(postSorted, postSorted + 7); float postMid = postSorted[3];
    juce::DynamicObject* obj = nullptr;
    auto rootVar = gutta_hs::loadForPublish(obj); // preserve brothers
    obj->setProperty("v", 1);
    obj->setProperty("ts", juce::Time::currentTimeMillis() / 1000.0);
    juce::Array<juce::var> orig, post, nums;
    for (int b = 0; b < 7; ++b) { orig.add(origDb[b] - mid); post.add(postDb[b] - postMid); }
    nums.add(lp.clean); nums.add(lp.debox); nums.add(lp.clear); nums.add(lp.level);
    obj->setProperty("origRel", orig);
    obj->setProperty("postRel", post);
    obj->setProperty("genre", "UNKNOWN"); // Rescue reads no genre; never fake one
    obj->setProperty("bpm", bpmUi.load());
    obj->setProperty("altBpm", altBpmUi.load());
    obj->setProperty("bpmWords", smartEarWords);
    obj->setProperty("keyRoot", keyRootUi.load());
    if (keyRootUi.load() >= 0) obj->setProperty("minor", keyMinorUi.load());
    obj->setProperty("numbers", nums);
    obj->setProperty("bpmUnsure", hsBpmUnsure); obj->setProperty("memberUnsure", hsMemberUnsure);
    obj->setProperty("keyUnsure", hsKeyUnsure);
    obj->setProperty("src", "RESCUE");
    if (lastTk.valid) gutta_hs::setTempo(obj, lastTk, "RESCUE");
    gutta_hs::save(rootVar);
    if (tap.done.load()) publishTap();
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
    engineSub.resetTransient();
    for (auto& g : superGains) g = 0.0f; // v1.0.41 no stale sub gain across restore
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
    if (preparedSr != 0 && preparedSr != sr)
        invalidateStems(true); // SR change: resident cache invalid
    if (preparedSr != sr) {
        engine.prepare(sr);
        engineBeat.prepare(sr);
        engineCombined.prepare(sr);
        engineSub.prepare(sr);
        smartEars.prepare(sr); // sr change only: transport restart keeps the read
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
    gainBuf.setSize(3, cap, false, false, true);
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
        cacheMix = 0.0f; soloGainC = 1.0f; soloGainV = 0.0f; soloGainB = 0.0f;
        for (auto& g : superGains) g = 0.0f;
        for (auto& v : prevCache) v = 0.0f;
    }
    const bool offline = isNonRealtime();
    engine.freezeDynamics = offline; // v1.0.8 bounce guard (Move On intro eaten)
    engineCombined.freezeDynamics = offline;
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
    // v1.0.46 LEARN hold law: armed on push, clock runs ONLY
    // while transport truly plays+advances (was: unfrozen every
    // non-offline block, so LEARN ran stopped/on bleed/silence).
    // Stop holds the count, play resumes it, bounce stays frozen.
    engineCombined.learnFrozen = offline || !isPlaying || !advancing;
    transportLiveProc.store(!offline && isPlaying && advancing);
    hostPos.store(pos + n);
    if (fadeRequest.exchange(false)) fadeIn = 0.0f;
    if (seekJump) { // seek/loop/restart: back to clean-combined
        for (auto& v : prevCache) v = 0.0f; // hold, short fade, no
        fadeIn = std::min(fadeIn, 0.0f);     // stale stem sample
        cacheMix = 0.0f;
        // v1.0.41 latch gains WALK to their targets after a seek,
        // never snap: selections stay latched across stop/seek/
        // replay and return when the cache covers the playhead.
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
    // v1.0.41 smart ears feed (audio thread owns detector): mono
    // mix, only while armed at LEARN and the transport truly plays.
    // Stop -> restart song -> play mid-LEARN = recapture fresh.
    if (!offline && posOffset == 0) {
        if (!isPlaying) wasStopped = true;
        else {
            if (wasStopped && engineCombined.learning && !engineCombined.learnFrozen
                && lastPlayPos != INT64_MIN && pos < lastPlayPos - (int64_t)(2.0 * sr)) {
                engineCombined.startLearn(); engine.cancelLearn();
                learnState.store(1); learnProgress.store(0);
                smartResetRequest.store(true); tapResetRequest.store(true);
                tapPublished.store(false);
            }
            wasStopped = false;
        }
        lastPlayPos = pos;
    }
    if (tapResetRequest.exchange(false)) tapReset();
    if (!offline && isPlaying && advancing)
        tapFeed(inBuf.getReadPointer(0), inBuf.getReadPointer(1), n, sr);
    if (smartResetRequest.exchange(false)) { smartEars.resetForLearn(); smartFeedStarted.store(false); }
    if (smartArmed.load() && learnState.load() != 2 && !offline && isPlaying && advancing) {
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
        // v1.0.41 LATCH MIX (mash-quit root fix, bench-proven on
        // v1.0.40: VOC+BEAT each came out HALF level from the
        // norm divide, and VOC+DRM killed the vocal outright --
        // the sub bed fade multiplied the vocal bed to zero).
        // Law now: every latched selection sounds at FULL level,
        // many together, each with its own 120ms fade; combined
        // is its own gain that leaves when any selection arrives
        // and returns when the last one leaves. No norm divide,
        // no bed kill, no gain snap on cache loss/stop/seek --
        // targets change, gains walk. Offline bounce = full mix.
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
        const bool selLive = cacheArrived && !offline;
        const float tV = (vocalSel && selLive) ? 1.0f : 0.0f;
        const float tB = (beatSel && selLive) ? 1.0f : 0.0f;
        const float tC = (tV > 0.0f || tB > 0.0f || (anySubSel && selLive)) ? 0.0f : 1.0f;
        if (offline) { // bounce law: full combined mix, no solo leak
            soloGainC = 1.0f; soloGainV = 0.0f; soloGainB = 0.0f;
            for (auto& g : superGains) g = 0.0f;
        }
        const float soloInc = 1.0f / std::max(1.0, sr * 0.120); // 120ms peaceful
        auto moveGain = [&](float g, float tg) {
            return tg > g ? std::min(tg, g + soloInc)
                 : tg < g ? std::max(tg, g - soloInc) : g;
        };
        // Pass 1: walk every gain, sum latched subs (raw cache)
        // into altBuf 2/3. Combined is ALWAYS the clean combined
        // engine (v1.0.34 law), so ON->OFF returns it exact.
        float maxSubGain = 0.0f;
        for (int i = 0; i < n; ++i) {
            soloGainC = moveGain(soloGainC, tC);
            soloGainV = moveGain(soloGainV, tV);
            soloGainB = moveGain(soloGainB, tB);
            gainBuf.setSample(0, i, soloGainC);
            gainBuf.setSample(1, i, soloGainV);
            gainBuf.setSample(2, i, soloGainB);
            float sL = 0.0f, sR = 0.0f;
            for (int st = 2; st < 6; ++st) {
                float tg = (subSel[st] && selLive) ? 1.0f : 0.0f;
                float& g = superGains[st];
                g = moveGain(g, tg);
                maxSubGain = std::max(maxSubGain, g);
                if (g > 0.0f) { float a = 0, b = 0;
                    if (stemCache.readStem(st, pos, i, a, b)) { sL += a * g; sR += b * g; } }
            }
            altBuf.setSample(2, i, sL);
            altBuf.setSample(3, i, sR);
        }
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
                    && gp("clean") == 0.0f && gp("debox") == 0.0f
                    && gp("clear") == 0.0f && gp("level") == 0.0f;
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
