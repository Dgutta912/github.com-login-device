#include "PluginProcessor.h"
#include "PluginEditor.h"
#if defined(__APPLE__) || defined(__linux__)
#include <dlfcn.h>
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
    return {p.begin(), p.end()};
}

BadTakeRescueProcessor::BadTakeRescueProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "BadTakeRescue", layout()) {
    loadLicense(); startTimer(50);
    for (auto& a : waveIn) a.store(0);
    for (auto& a : waveOut) a.store(0);
}
BadTakeRescueProcessor::~BadTakeRescueProcessor() { cancelPendingUpdate(); stopTimer(); stemCache.stop(); }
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
    if (stemCache.failed.load()) { stemStateUi.store(3); stemProgressUi.store(0); }
    else if (stemCache.rendering.load() || stemCache.capturing.load()
             || stemCache.readyLatched.load()) {
        // v1.0.31 READY latches + holds (incl. long continuous
        // play streaming catch-up); never flips back to rendering.
        bool ready = stemCache.readyLatched.load()
            || stemCache.updateStreamingReady()
            || stemCache.readyAt(hostPos.load() - 1023)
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
    if (learnRequest.exchange(false)) {
        stemCache.startLearn(hostPos.load(), preparedSr > 0 ? preparedSr : 44100.0,
                             modelPath().toStdString());
        engine.startLearn(); monitor.startDeepLearn();
    }
}

// Message thread only. v1.0.2 set host parameters from the audio thread when
// LEARN finished; hosts may ignore/revert that, so knobs/numbers/A-B did not
// reliably change in LUNA. Audio thread now only stores + triggers this.
void BadTakeRescueProcessor::handleAsyncUpdate() {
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
    monitor.resetTransient();
    cacheMix = 0.0f;
    for (auto& v : prevCache) v = 0.0f;
    soloHpState[0] = soloHpState[1] = 0.0f;
    lastBlockPos = INT64_MIN; lastBlockEnd = INT64_MIN;
    wetMixInit = false;
    soloGainC = 1.0f; soloGainV = 0.0f; soloGainB = 0.0f;
    for (auto& row : dryRing) for (auto& v : row) v = 0.0f;
    dryRingPos = 0;
    fadeRequest.store(true);
}

void BadTakeRescueProcessor::updateReportedLatency(bool stemsEngaged) {
    // v1.0.33 fresh A/zero latency-transparent: 0 until stems engage
    // (LEARN done or BEAT/VOCAL solo), then the true 1023 split
    // delay. Reporting 1023 on a dry fresh insert made the host
    // delay-comp shift the track = pop/cut on insert, others off.
    int lat = stemsEngaged ? 1023 : 0;
    stemLatencyOn.store(stemsEngaged);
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
    int cap = wetBuf.getNumSamples() > 0 ? wetBuf.getNumSamples() : 512;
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
    const bool offline = isNonRealtime();
    engine.freezeDynamics = offline; // v1.0.8 bounce guard (Move On intro eaten)
    if (offline && engine.learning) engine.freezeLearn(); // never finish/flip mid-bounce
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
    if (seekJump) { // v1.0.33 seek/loop/restart: kill stale held
        for (auto& v : prevCache) v = 0.0f; // cache sample, short fade
        fadeIn = std::min(fadeIn, 0.0f);
    }
    // Keep the original; capture + dry ring always primed so the
    // delayed-dry path is warm the moment stems engage.
    if (inBuf.getNumChannels() < 2 || inBuf.getNumSamples() < n)
        inBuf.setSize(2, n, false, false, true);
    for (int c = 0; c < 2; ++c)
        inBuf.copyFrom(c, 0, buffer, std::min(c, ch - 1), 0, n);
    if (!offline) {
        stemCache.capture(pos, inBuf.getReadPointer(0), inBuf.getReadPointer(1),
                          n, isPlaying && advancing);
    }
    // Delayed dry (1023) into scratch; undelayed dry is inBuf.
    if (scratch.getNumChannels() < 2 || scratch.getNumSamples() < n)
        scratch.setSize(2, n, false, false, true);
    for (int i = 0; i < n; ++i) {
        dryRing[0][dryRingPos] = inBuf.getSample(0, i);
        dryRing[1][dryRingPos] = inBuf.getSample(1, i);
        int rp = (dryRingPos - 1023 + 2048) & 2047;
        scratch.setSample(0, i, dryRing[0][rp]);
        scratch.setSample(1, i, dryRing[1][rp]);
        dryRingPos = (dryRingPos + 1) & 2047;
    }

    engine.p.clean = apvts.getRawParameterValue("clean")->load();
    engine.p.debox = apvts.getRawParameterValue("debox")->load();
    engine.p.clear = apvts.getRawParameterValue("clear")->load();
    engine.p.level = apvts.getRawParameterValue("level")->load();
    const bool muteBeatP = apvts.getRawParameterValue("muteBeat")->load() > 0.5f;
    const bool muteWordsP = apvts.getRawParameterValue("muteWords")->load() > 0.5f;
    const bool sideB = apvts.getRawParameterValue("sideB")->load() > 0.5f
        || muteBeatP || muteWordsP; // v1.0.16 mute lives on B
    const bool stemEngaged = apvts.getRawParameterValue("stemEngaged")->load() > 0.5f
        || muteBeatP || muteWordsP;

    float inPeak = 0; double inSq = 0;
    for (int c = 0; c < ch; ++c) {
        inPeak = std::max(inPeak, buffer.getMagnitude(c, 0, n));
        double r = buffer.getRMSLevel(c, 0, n); inSq += r * r;
    }

    // Wet (B) sound into wetBuf; A/B crossfade below decides what
    // is heard. On A the wet still runs so AFTER meter/wave truth.
    if (wetBuf.getNumChannels() < 2 || wetBuf.getNumSamples() < n)
        wetBuf.setSize(2, n, false, false, true);
    if (stemEngaged) {
        if (wordsBuf.getNumChannels() < 2 || wordsBuf.getNumSamples() < n) {
            wordsBuf.setSize(2, n, false, false, true); beatBuf.setSize(2, n, false, false, true);
        }
        float* inChans[2] = {inBuf.getWritePointer(0), inBuf.getWritePointer(1)};
        // RT solo mask blends in/out over 80ms inside the split
        // (soloBlend); output gains crossfade 50ms below.
        monitor.soloSide = offline ? 0 : (muteBeatP ? 1 : (muteWordsP ? 2 : 0));
        if (dryBuf.getNumChannels() < 2 || dryBuf.getNumSamples() < n) dryBuf.setSize(2, n, false, false, true);
        bool cacheTarget = transportLive && !offline && stemCache.readyAt(pos - 1023);
        bool cacheReadable = false;
        if (!offline) {
            cacheReadable = true;
            for (int i = 0; i < n && cacheReadable; ++i) {
                float vL,vR,bL,bR,dL,dR;
                cacheReadable = stemCache.read(pos - 1023, i, vL, vR, bL, bR, dL, dR);
                if (cacheReadable) {
                    wordsBuf.setSample(0,i,vL); wordsBuf.setSample(1,i,vR);
                    beatBuf.setSample(0,i,bL);  beatBuf.setSample(1,i,bR);
                    dryBuf.setSample(0,i,dL);   dryBuf.setSample(1,i,dR);
                }
            }
        }
        float target = (cacheTarget && cacheReadable) ? 1.0f : 0.0f;
        // v1.0.32 realtime kept warm always (cold resume burst)
        if (altBuf.getNumChannels() < 6 || altBuf.getNumSamples() < n) altBuf.setSize(6, n, false, false, true);
        monitor.split(inChans, 2, n, altBuf.getWritePointer(0), altBuf.getWritePointer(1),
                      altBuf.getWritePointer(2), altBuf.getWritePointer(3),
                      altBuf.getWritePointer(4), altBuf.getWritePointer(5));
        if (!cacheReadable) {
            for (int i = 0; i < n; ++i) {
                float dec = std::exp(-(float)i / std::max(1.0f, (float)sr * 0.02f));
                wordsBuf.setSample(0,i,prevCache[0]*dec); wordsBuf.setSample(1,i,prevCache[1]*dec);
                beatBuf.setSample(0,i,prevCache[2]*dec);  beatBuf.setSample(1,i,prevCache[3]*dec);
                dryBuf.setSample(0,i,prevCache[4]*dec);   dryBuf.setSample(1,i,prevCache[5]*dec);
            }
        }
        float inc = 1.0f / std::max(1.0, sr * (transportLive ? 0.05 : 0.008));
        for (int i = 0; i < n; ++i) {
            cacheMix = juce::jlimit(0.0f, 1.0f,
                cacheMix + (target > cacheMix ? inc : -inc));
            float a = std::sin(cacheMix * juce::MathConstants<float>::halfPi);
            float b = std::cos(cacheMix * juce::MathConstants<float>::halfPi);
            wordsBuf.setSample(0,i,wordsBuf.getSample(0,i)*a+altBuf.getSample(0,i)*b);
            wordsBuf.setSample(1,i,wordsBuf.getSample(1,i)*a+altBuf.getSample(1,i)*b);
            beatBuf.setSample(0,i,beatBuf.getSample(0,i)*a+altBuf.getSample(2,i)*b);
            beatBuf.setSample(1,i,beatBuf.getSample(1,i)*a+altBuf.getSample(3,i)*b);
            dryBuf.setSample(0,i,dryBuf.getSample(0,i)*a+altBuf.getSample(4,i)*b);
            dryBuf.setSample(1,i,dryBuf.getSample(1,i)*a+altBuf.getSample(5,i)*b);
        }
        if (cacheReadable && n > 0) {
            prevCache[0]=wordsBuf.getSample(0,n-1); prevCache[1]=wordsBuf.getSample(1,n-1);
            prevCache[2]=beatBuf.getSample(0,n-1);  prevCache[3]=beatBuf.getSample(1,n-1);
            prevCache[4]=dryBuf.getSample(0,n-1);   prevCache[5]=dryBuf.getSample(1,n-1);
        }
        if (rawBuf.getNumChannels() < 4 || rawBuf.getNumSamples() < n) rawBuf.setSize(4, n, false, false, true);
        rawBuf.copyFrom(0,0,wordsBuf,0,0,n); rawBuf.copyFrom(1,0,wordsBuf,1,0,n);
        rawBuf.copyFrom(2,0,beatBuf,0,0,n); rawBuf.copyFrom(3,0,beatBuf,1,0,n);
        auto gp = [&](const char* id){ return apvts.getRawParameterValue(id)->load(); };
        // v1.0.17 SEPARATE BOXES PERIOD (unchanged): each stem reads
        // only its own memory column; combined display never moves
        // volume/knobs.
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
        stemSoloCleanUi.store(cacheMix > 0.99f && target > 0.99f && transportLive);
        // v1.0.32 vocal-solo de-mud HP75, state runs always
        {
            float aHp = (float)std::exp(-2.0 * juce::MathConstants<double>::pi * 75.0 / sr);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) {
                    float x = wordsBuf.getSample(c, i);
                    soloHpState[c] = aHp * soloHpState[c] + (1.0f - aHp) * x;
                    altBuf.setSample(c, i, x - soloHpState[c]); // HP copy for solo; combined delta stays raw (v1.0.32 sound)
                }
        }
        // v1.0.33 solo engage/disengage crossfade (was a hard
        // switch = pop). Gains move 50ms, equal-power shaped but
        // normalised by their SUM: combined/solo are correlated,
        // sqrt-normalised equal-power overshot to 1.2 (measured
        // delta 0.167 on tone, ceiling broken mid-fade).
        const float tC = (!muteBeatP && !muteWordsP) || offline ? 1.0f : 0.0f;
        const float tV = (muteBeatP && !offline) ? 1.0f : 0.0f;
        const float tB = (muteWordsP && !offline) ? 1.0f : 0.0f;
        if (!wetMixInit) { soloGainC = tC; soloGainV = tV; soloGainB = tB; }
        const float soloInc = 1.0f / std::max(1.0, sr * 0.050);
        auto moveGain = [&](float g, float t) {
            return juce::jlimit(0.0f, 1.0f, g + (t > g ? soloInc : -soloInc));
        };
        // Gains move per SAMPLE (both channels together): moving
        // them inside the channel loop stepped the right channel
        // once per block = pop at every block boundary (measured).
        for (int i = 0; i < n; ++i) {
            soloGainC = moveGain(soloGainC, tC);
            soloGainV = moveGain(soloGainV, tV);
            soloGainB = moveGain(soloGainB, tB);
            float norm = soloGainC + soloGainV + soloGainB;
            if (norm < 1e-6f) norm = 1.0f;
            for (int c = 0; c < 2; ++c) {
                float combined = dryBuf.getSample(c, i)
                    + (wordsBuf.getSample(c, i) - rawBuf.getSample(c, i))
                    + (beatBuf.getSample(c, i) - rawBuf.getSample(c + 2, i));
                float v = (soloGainC * combined
                    + soloGainV * altBuf.getSample(c, i) * rescue::kSoloVocalGain
                    + soloGainB * beatBuf.getSample(c, i) * rescue::kSoloBeatGain) / norm;
                wetBuf.setSample(c, i, rescue::flushTiny(rescue::softCeiling(v)));
            }
        }
    } else {
        engine.stemMode = false; engineBeat.stemMode = false;
        // v1.0.33 prime the split during LEARN so stems are warm
        // (no zeroed-OLA jump) when LEARN flips to B.
        if (engine.learning && !offline) {
            if (altBuf.getNumChannels() < 6 || altBuf.getNumSamples() < n) altBuf.setSize(6, n, false, false, true);
            float* inChans[2] = {inBuf.getWritePointer(0), inBuf.getWritePointer(1)};
            monitor.soloSide = 0;
            monitor.split(inChans, 2, n, altBuf.getWritePointer(0), altBuf.getWritePointer(1),
                          altBuf.getWritePointer(2), altBuf.getWritePointer(3),
                          altBuf.getWritePointer(4), altBuf.getWritePointer(5));
        }
        for (int c = 0; c < 2; ++c) wetBuf.copyFrom(c, 0, inBuf, c, 0, n);
        float* chans[2] = {wetBuf.getWritePointer(0), wetBuf.getWritePointer(1)};
        engine.process(chans, 2, n, false);
    }

    // ---- v1.0.33 output: A/B equal-power crossfade + insert fade.
    // Dry side is time-aligned with wet: delayed 1023 once stems
    // engage, undelayed (bit-identical after fade) when fresh.
    const float wetTarget = sideB ? 1.0f : 0.0f;
    if (!wetMixInit) { wetMix = wetTarget; wetMixInit = true; }
    const float wetInc = 1.0f / std::max(1.0, sr * 0.060); // 60ms A/B
    const float fadeInc = 1.0f / std::max(1.0, sr * (stemLatencyOn.load() ? 0.025 : 0.010));
    const bool delayedDry = stemLatencyOn.load();
    float outPeak = 0; double outSq = 0;
    for (int i = 0; i < n; ++i) {
        wetMix = juce::jlimit(0.0f, 1.0f, wetMix + (wetTarget > wetMix ? wetInc : -wetInc));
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
            float v = (gDry * dry + gWet * wetBuf.getSample(c, i)) * gFade;
            buffer.setSample(c, i, rescue::flushTiny(v));
        }
    }
    for (int c = 0; c < ch; ++c) {
        outPeak = std::max(outPeak, buffer.getMagnitude(c, 0, n));
        double r = buffer.getRMSLevel(c, 0, n); outSq += r * r;
    }

    if (engine.learnJustFinished) {
        engine.learnJustFinished = false;
        monitor.finishDeepLearn();
        pendingClean.store(engine.learned.clean);
        pendingDebox.store(engine.learned.debox);
        pendingClear.store(engine.learned.clear);
        pendingLevel.store(engine.learned.level);
        triggerAsyncUpdate();
    }
    if (!engine.learning && engine.learnState == 0 && monitor.deepLearning) monitor.cancelDeepLearn();
    learnState.store(engine.learnState);
    learnProgress.store(engine.learnProgress);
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
    state.setProperty("learnState", engine.learnState, nullptr);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, dest);
}

void BadTakeRescueProcessor::setStateInformation(const void* data, int size) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (xml && xml->hasTagName(apvts.state.getType())) {
        auto tree = juce::ValueTree::fromXml(*xml);
        engine.learnState = juce::jlimit(0, 2, (int)tree.getProperty("learnState", 0));
        learnState.store(engine.learnState);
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
