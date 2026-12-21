#include "PluginProcessor.h"
#include "PluginEditor.h"

// v1.0.9 gain tracker + lit face (v1.0.8 connected body kept) (v1.0.7 SMART P0 law kept whole):
// fresh/ZERO = A red + PRO 0 + dry; LEARN finish = B green by itself;
// transport play-gate; no blend drift; readout = measured makeup;
// coefficient smoothing; no audio-thread host notify; ZERO resets DSP.
// Plus: canonical fingerprint + tempo ear under the LEARN gate,
// polisher{} publish, brother tempo/genre consume fp-matched only,
// vocal-only guard, ZERO/new-LEARN retract. Face untouched.
static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"pro", 1}, "PRO",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(
            [](float v, int) { return juce::String(v, 1); }))); // fresh = ZERO
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"ab", 1}, "A/B (on = B learned)", false)); // fresh = A red
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"power", 1}, "POWER", true));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"preset", 1}, "PRESET",
        juce::StringArray{"Kitchen Vocal", "Kitchen Vocal"}, 0));
    return {p.begin(), p.end()};
}

ProMicProcessor::ProMicProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "State", layout()) {
    updateCorrSnapshot(corr);
    smartWorker.start([] {}); // gated worker, polled by the 50 ms timer
    startTimer(50); // message thread: LEARN-finish PRO/B switch + handshake
}

ProMicProcessor::~ProMicProcessor() { smartWorker.stop(); stopTimer(); }

juce::String ProMicProcessor::brotherGenre() const {
    const juce::ScopedLock sl(genreLock);
    return adoptedGenre;
}

void ProMicProcessor::clearSmartState() {
    // Message thread. ZERO/new LEARN: brothers go solo, no stale
    // genre/tempo identity held, worker result invalidated.
    smartGen.fetch_add(1);
    smartWorker.cancel();
    gutta_hs::retractGroup("polisher");
    { const juce::ScopedLock sl(genreLock); adoptedGenre.clear(); adoptedGenreConf = 0.0; }
    handshakeUsed.store(false);
    vocalGuard.store(false);
    srcClass.store(0);
    smartBpm.store(0.0f); smartDisplayBpm.store(0);
    smartKeyRoot.store(-1); smartKeyMinor.store(true);
    canonFpPresent.store(false);
    canonSignalSec.store(0.0);
    lastTk = {}; tempoOwnValid = false;
    publishPending.store(false);
    finalizePending.store(false);
}

void ProMicProcessor::snapshotCanon() {
    // Audio thread at LEARN finish / tail end: canonical fp + src.
    auto r = canonFp.read();
    canonFpLow.store(r.fpLow); canonFpHigh.store(r.fpHigh);
    canonFpMud.store(r.fpMud); canonFpSide.store(r.fpSide);
    canonFpCrest.store(r.fpCrest);
    canonSignalSec.store(r.signalSec);
    srcClass.store(r.src);
    canonFpPresent.store(r.valid && r.signalSec >= 4.0
        && r.fpLow >= 0 && r.fpHigh >= 0 && r.fpMud >= 0 && r.fpSide >= 0
        && std::isfinite(r.fpCrest));
}

void ProMicProcessor::publishPolisher() {
    // Message thread. Own namespace only; never writes genre
    // (Precise is sole genre publisher). Adopted brother genre is
    // recorded as brotherGenre, not claimed as our read.
    auto c = correction();
    if (!c.learned) return;
    auto* o = new juce::DynamicObject();
    o->setProperty("mud", (double)c.mudDb);
    o->setProperty("box", (double)c.boxDb);
    o->setProperty("harsh", (double)c.harshDb);
    o->setProperty("presence", (double)c.presenceDb);
    o->setProperty("air", (double)c.airDb);
    o->setProperty("body", (double)c.bodyDb);
    o->setProperty("deess", (double)c.deEssDb);
    o->setProperty("thresh", (double)c.compThreshDb);
    o->setProperty("ratio", (double)c.compRatio);
    o->setProperty("makeup", (double)c.makeupDb);
    o->setProperty("inputRms", (double)c.inputRmsDb); // v1.0.9 tracker read
    o->setProperty("srcClass", srcClass.load());
    o->setProperty("vocalGuard", vocalGuard.load());
    o->setProperty("canonSignalSec", canonSignalSec.load());
    o->setProperty("bpm", (double)smartBpm.load());
    o->setProperty("displayBpm", smartDisplayBpm.load());
    o->setProperty("keyRoot", smartKeyRoot.load());
    o->setProperty("keyMinor", smartKeyMinor.load());
    { const juce::ScopedLock sl(genreLock);
      if (adoptedGenre.isNotEmpty()) {
          o->setProperty("brotherGenre", adoptedGenre);
          o->setProperty("brotherGenreConf", adoptedGenreConf);
      } }
    auto fp = canonFingerprint();
    if (fp.present) o->setProperty("fp", gutta_hs::fpVar(fp));
    gutta_hs::publishGroup("polisher", o);
    // Tempo namespace: publish only our OWN valid read. An adopted
    // brother tempo already stands in tempo{}; never overwrite it
    // with our name on it.
    if (tempoOwnValid && lastTk.valid && lastTk.source == 0)
        gutta_hs::setTempo(lastTk, "POLISHER", fp);
}

void ProMicProcessor::consumeBrothers(const gutta::TempoKey& localTk) {
    // Message thread. Fingerprint mandatory: absent/wrong-song/
    // stale = solo. Consume never moves a LEARN number.
    auto mine = canonFingerprint();
    bool used = false;
    bool tempoFpOk = false;
    auto tempoGroup = gutta_hs::readGroup("tempo");
    if (tempoGroup.isObject())
        tempoFpOk = gutta_hs::fpMatch(mine, gutta_hs::fpFrom(tempoGroup));
    auto hs = gutta_hs::readTempo(tempoFpOk);
    auto tk = gutta::reconcileTempoKey(localTk, hs, gutta_hs::nowSec(), "POLISHER");
    lastTk = tk;
    tempoOwnValid = localTk.valid;
    if (tk.valid) {
        smartBpm.store(tk.bpm);
        smartDisplayBpm.store(tk.displayBpm);
        smartKeyRoot.store(tk.keyUnsure ? -1 : tk.keyRoot);
        smartKeyMinor.store(tk.minor);
        if (tk.source == 1) used = true;
    }
    auto preciseGroup = gutta_hs::readGroup("precise");
    if (preciseGroup.isObject()
        && gutta_hs::fpMatch(mine, gutta_hs::fpFrom(preciseGroup))) {
        const double conf = (double)preciseGroup.getProperty("genreConf", 1.0);
        auto genre = preciseGroup.getProperty("genre", "").toString();
        if (genre.isNotEmpty() && std::isfinite(conf) && conf >= 0.5) {
            const juce::ScopedLock sl(genreLock);
            adoptedGenre = genre;
            adoptedGenreConf = conf;
            used = true;
        }
    }
    handshakeUsed.store(used);
}

bool ProMicProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo())
        && in == out;
}

void ProMicProcessor::updateCorrSnapshot(const promic::Correction& c) {
    corrSnap[0].store(c.mudDb);      corrSnap[1].store(c.boxDb);
    corrSnap[2].store(c.harshDb);    corrSnap[3].store(c.presenceDb);
    corrSnap[4].store(c.airDb);      corrSnap[5].store(c.bodyDb);
    corrSnap[6].store(c.deEssDb);    corrSnap[7].store(c.compThreshDb);
    corrSnap[8].store(c.makeupDb);   corrSnap[9].store(c.compRatio);
    corrSnap[10].store(c.inputRmsDb); corrSnap[11].store(c.gainCompDb);
    corrLearnedSnap.store(c.learned);
}

promic::Correction ProMicProcessor::correction() const {
    promic::Correction c;
    c.mudDb = corrSnap[0].load();      c.boxDb = corrSnap[1].load();
    c.harshDb = corrSnap[2].load();    c.presenceDb = corrSnap[3].load();
    c.airDb = corrSnap[4].load();      c.bodyDb = corrSnap[5].load();
    c.deEssDb = corrSnap[6].load();    c.compThreshDb = corrSnap[7].load();
    c.makeupDb = corrSnap[8].load();   c.compRatio = corrSnap[9].load();
    c.inputRmsDb = corrSnap[10].load(); c.gainCompDb = corrSnap[11].load();
    c.learned = corrLearnedSnap.load();
    return c;
}

void ProMicProcessor::prepareToPlay(double sr, int) {
    sampleRate = sr;
    dsp.setCorrection(corr);
    dsp.prepare(sr); // resets state, snaps smoothed values to target
    analyzer.prepare(sr); // clears: no stale energy across a rate change
    canonFp.prepare(sr);  // canonical fingerprint measure (read-only)
    tempoEar.prepare(sr); // shared smart ears, whole set
    tailCapture = false;
    lastPosSec = -1.0; wasPlaying = false;
    if (learnState.load() == 1 || learnState.load() == 2) {
        learnState.store(1); // re-arm, never stuck, relearn clean
        learnProgress.store(0.0f);
    }
}

bool ProMicProcessor::powerOn() const {
    return apvts.getRawParameterValue("power")->load() > 0.5f;
}
void ProMicProcessor::togglePower() {
    if (auto* p = apvts.getParameter("power"))
        p->setValueNotifyingHost(powerOn() ? 0.0f : 1.0f);
}
void ProMicProcessor::cyclePreset(int delta) {
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*>(
            apvts.getParameter("preset"))) {
        const int n = p->choices.size();
        const int next = ((p->getIndex() + delta) % n + n) % n;
        p->setValueNotifyingHost(p->convertTo0to1((float)next));
    }
}

void ProMicProcessor::armLearn() {
    if (!powerOn()) return; // pictured power off: no LEARN
    // Message thread: retract own group (new LEARN = brothers solo
    // until we publish fresh), flag the audio-thread capture clear.
    clearSmartState();
    armPending.store(true);
    learnProgress.store(0.0f);
    learnState.store(1); // armed: waits for play, learns nothing yet
}

void ProMicProcessor::zeroAll() {
    // Message thread: face + params now, DSP reset on the audio
    // thread, polisher{} retracted so brothers go solo.
    clearSmartState();
    zeroPending.store(true);
    learnState.store(0);
    learnProgress.store(0.0f);
    measuredMakeupDb.store(0.0f);
    updateCorrSnapshot(promic::defaultCorrection());
    if (auto* pro = apvts.getParameter("pro"))
        pro->setValueNotifyingHost(pro->convertTo0to1(0.0f));
    if (auto* ab = apvts.getParameter("ab"))
        ab->setValueNotifyingHost(0.0f); // ZERO returns to A red
}

void ProMicProcessor::servicePendingParams() {
    // Message thread ONLY (timer/editor/harness). LEARN finish queued
    // this from the audio thread with atomics — no RT host notify,
    // no file IO or worker post on the audio thread.
    if (learnFinishParamsPending.exchange(false)) {
        if (auto* pro = apvts.getParameter("pro"))
            pro->setValueNotifyingHost(pro->convertTo0to1(65.0f)); // sweet spot
        if (auto* ab = apvts.getParameter("ab"))
            ab->setValueNotifyingHost(1.0f); // LEARN lands on B green itself
    }
    if (publishPending.exchange(false))
        publishPolisher(); // numbers + partial-window fp, right away
    if (finalizePending.exchange(false)) {
        // Tail capture complete: tempo analyze off-thread (gated),
        // consume + republish when the worker lands (poll below).
        smartWorker.post(tempoEar.snapshot(), tempoEar.decimatedRate(),
                         smartGen.load(), 0);
    }
    gutta::TempoKey tk; int gen = 0, tag = 0;
    if (smartWorker.takeResult(tk, gen, tag) && gen == smartGen.load()
        && learnState.load() == 3) {
        consumeBrothers(tk);
        publishPolisher(); // full-window fp + adopted tempo/genre
    }
}

void ProMicProcessor::setTransportForTest(bool playing, double songSeconds) {
    testTransportOn.store(true);
    testPlaying.store(playing);
    testSongSec.store(songSeconds);
}

void ProMicProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    // 4-pillars: clear unused output channels at top (mono/stereo safe).
    for (auto i = getTotalNumInputChannels(); i < getTotalNumOutputChannels(); ++i)
        buf.clear(i, 0, buf.getNumSamples());
    const int n = buf.getNumSamples();
    const int ch = buf.getNumChannels();
    if (ch == 0 || n == 0) return;
    float* L = buf.getWritePointer(0);
    float* R = ch > 1 ? buf.getWritePointer(1) : L;
    const double blockDur = (double)n / sampleRate;

    // --- message-thread requests, applied by the audio thread ---
    if (armPending.exchange(false)) {
        analyzer.clear();
        canonFp.reset();
        tempoEar.resetForLearn();
        tailCapture = false;
        lastPosSec = -1.0;
    }
    if (zeroPending.exchange(false)) {
        corr = promic::defaultCorrection();
        dsp.setCorrection(corr);
        dsp.requestStateReset(); // clears when the fade reaches dry
        analyzer.clear();
        canonFp.reset();
        tempoEar.resetForLearn();
        tailCapture = false;
    }
    if (pendingCorrReady.load()) {
        const juce::ScopedTryLock tryLock(pendingCorrLock);
        if (tryLock.isLocked()) {
            corr = pendingCorr;
            dsp.setCorrection(corr);
            pendingCorrReady.store(false);
        }
    }

    // --- transport: LEARN captures ONLY while playing+advancing.
    // No playhead = not playing. Seek/loop/song-switch (>0.5 s jump)
    // resets the capture cleanly. ---
    bool playing = false;
    double blockSec = lastPosSec;
    if (auto* playHead = getPlayHead()) {
        if (auto pos = playHead->getPosition()) {
            playing = pos->getIsPlaying();
            if (auto t = pos->getTimeInSeconds()) blockSec = *t;
        }
    } else if (testTransportOn.load()) {
        playing = testPlaying.load();
        blockSec = testSongSec.load();
    }

    int state = learnState.load();
    if (playing && wasPlaying && lastPosSec >= 0.0
        && (state == 1 || state == 2 || tailCapture)
        && std::abs(blockSec - (lastPosSec + lastBlockDur)) > 0.5) {
        if (tailCapture && state == 3) {
            // Seek/song-switch after the numbers landed: finalize
            // with the capture-so-far (it belongs to that song),
            // never stitch two songs into one fingerprint.
            snapshotCanon();
            tailCapture = false;
            finalizePending.store(true);
        } else {
            analyzer.clear();
            canonFp.reset();
            tempoEar.resetForLearn();
            tailCapture = false;
            learnProgress.store(0.0f);
            learnState.store(1);
            state = 1;
        }
    }
    if (!playing && wasPlaying && tailCapture && state == 3) {
        // Transport stopped in the tail: finalize with what we have.
        snapshotCanon();
        tailCapture = false;
        finalizePending.store(true);
    }

    const bool powered = powerOn();
    if (playing && powered && (state == 1 || state == 2 || tailCapture)) {
        // Smart ears read the RAW input, same gate as LEARN, before
        // any DSP touches the buffer. Read-only: audio/numbers/face
        // untouched by the capture itself.
        canonFp.feed(L, ch > 1 ? R : nullptr, n);
        tempoEar.feedBlock(L, ch > 1 ? R : nullptr, n);
        if (tailCapture && canonFp.isDone()) {
            snapshotCanon(); // full canonical window, brothers' scale
            tailCapture = false;
            finalizePending.store(true);
        }
    }

    if (playing && powered && (state == 1 || state == 2)) {
        bool done = false;
        for (int i = 0; i < n && !done; ++i) {
            float mono = ch > 1 ? 0.5f * (L[i] + R[i]) : L[i];
            done = analyzer.feed(mono); // voiced frames only; silence teaches nothing
        }
        learnProgress.store(float(analyzer.progress()));
        if (analyzer.progress() > 0.0f && state == 1) learnState.store(2);
        if (done) {
            // Vocal-only guard from our own canonical read. Measured
            // separation (2026-12-19 bench): whole mix Made src4
            // lowRatio .72 / NICCO side .14-.26; vocals synthetic
            // src4 lowRatio .47 side 0, synth-vocal file src2 low
            // .38 side 0, stem vocal src2 low .05 side .03. So:
            // mixbus class WITH bass-heavy low share, or wide-
            // stereo non-vocal. A vocal read is unguarded =
            // v1.0.7 numbers exact (src4 alone would cap a
            // sustained vocal's presence/air — bench caught it).
            snapshotCanon();
            auto canonRead = canonFp.read();
            bool guard = canonRead.valid
                && ((canonRead.src == 4 && canonRead.lowRatio > 0.55f)
                    || (canonRead.sideR > 0.08f && canonRead.src != 1));
            vocalGuard.store(guard);
            // No blend memory: the measured correction replaces the
            // old one whole. Same vocal, re-LEARN = same numbers,
            // solo or chain (same vocal at the same level).
            corr = analyzer.finish(guard);
            dsp.setCorrection(corr);
            updateCorrSnapshot(corr);
            learnProgress.store(1.0f);
            learnState.store(3);
            learnFinishParamsPending.store(true); // PRO 65 + B green, message thread
            publishPending.store(true);           // polisher{} now (partial fp)
            if (canonFp.isDone()) {
                finalizePending.store(true);      // window already full
            } else {
                tailCapture = true; // ears keep listening to 25 signal-s
            }
        }
    }

    float pro = apvts.getRawParameterValue("pro")->load() / 100.0f;
    bool bSide = apvts.getRawParameterValue("ab")->load() > 0.5f;
    dsp.setAmount(bSide && corr.learned && powered ? pro : 0.0f); // A/power-off = original; B pre-LEARN = dry, no hidden default

    // Meter taps (display only; audio unchanged).
    float inPeak = 0.0f;
    for (int i = 0; i < n; ++i)
        inPeak = std::max(inPeak, std::max(std::abs(L[i]), ch > 1 ? std::abs(R[i]) : 0.0f));
    dsp.process(L, R, n, ch == 1);
    measuredMakeupDb.store(dsp.appliedMakeupDb()); // readout truth
    float outPeak = 0.0f;
    for (int i = 0; i < n; ++i)
        outPeak = std::max(outPeak, std::max(std::abs(L[i]), ch > 1 ? std::abs(R[i]) : 0.0f));
    auto tap = [](std::atomic<float>& slot, float peak) {
        float db = promic::linToDb(peak);
        float cur = slot.load();
        slot.store(std::max(db, cur - 0.4f));
    };
    tap(inputPeakDb, inPeak);
    tap(outputPeakDb, outPeak);

    lastPosSec = blockSec;
    lastBlockDur = blockDur;
    wasPlaying = playing;
}

juce::AudioProcessorEditor* ProMicProcessor::createEditor() {
    return new ProMicEditor(*this);
}

void ProMicProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto state = apvts.copyState();
    auto c = correction(); // snapshot: safe from any thread
    state.setProperty("version", "1.0.10", nullptr);
    state.setProperty("vocalGuard", vocalGuard.load(), nullptr);
    state.setProperty("srcClass", srcClass.load(), nullptr);
    state.setProperty("canonFpLow", canonFpLow.load(), nullptr);
    state.setProperty("canonFpHigh", canonFpHigh.load(), nullptr);
    state.setProperty("canonFpMud", canonFpMud.load(), nullptr);
    state.setProperty("canonFpSide", canonFpSide.load(), nullptr);
    state.setProperty("canonFpCrest", canonFpCrest.load(), nullptr);
    state.setProperty("canonFpPresent", canonFpPresent.load(), nullptr);
    state.setProperty("smartBpm", smartBpm.load(), nullptr);
    state.setProperty("smartDisplayBpm", smartDisplayBpm.load(), nullptr);
    state.setProperty("smartKeyRoot", smartKeyRoot.load(), nullptr);
    state.setProperty("smartKeyMinor", smartKeyMinor.load(), nullptr);
    state.setProperty("brotherGenre", brotherGenre(), nullptr);
    state.setProperty("mud", c.mudDb, nullptr);
    state.setProperty("box", c.boxDb, nullptr);
    state.setProperty("harsh", c.harshDb, nullptr);
    state.setProperty("presence", c.presenceDb, nullptr);
    state.setProperty("air", c.airDb, nullptr);
    state.setProperty("body", c.bodyDb, nullptr);
    state.setProperty("deess", c.deEssDb, nullptr);
    state.setProperty("thresh", c.compThreshDb, nullptr);
    state.setProperty("ratio", c.compRatio, nullptr);
    state.setProperty("makeup", c.makeupDb, nullptr);
    state.setProperty("inputRms", c.inputRmsDb, nullptr);
    state.setProperty("gainComp", c.gainCompDb, nullptr);
    state.setProperty("learned", c.learned, nullptr);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, dest);
}

void ProMicProcessor::setStateInformation(const void* data, int size) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (!xml) return;
    auto state = juce::ValueTree::fromXml(*xml);
    apvts.replaceState(state); // saved A/B + PRO restored as saved
    promic::Correction c = promic::defaultCorrection();
    c.mudDb = float(state.getProperty("mud", c.mudDb));
    c.boxDb = float(state.getProperty("box", c.boxDb));
    c.harshDb = float(state.getProperty("harsh", c.harshDb));
    c.presenceDb = float(state.getProperty("presence", c.presenceDb));
    c.airDb = float(state.getProperty("air", c.airDb));
    c.bodyDb = float(state.getProperty("body", c.bodyDb));
    c.deEssDb = float(state.getProperty("deess", c.deEssDb));
    c.compThreshDb = float(state.getProperty("thresh", c.compThreshDb));
    c.compRatio = float(state.getProperty("ratio", c.compRatio));
    c.makeupDb = float(state.getProperty("makeup", c.makeupDb));
    c.inputRmsDb = float(state.getProperty("inputRms", c.inputRmsDb));
    c.gainCompDb = float(state.getProperty("gainComp", 0.0f));
    c.learned = bool(state.getProperty("learned", false));
    // v1.0.9 makeup is the applied-at-PRO-65 number; a pre-1.0.9
    // session stored it pre-x0.65, so convert once to keep the
    // restored landing identical until the next LEARN re-reads.
    auto stateVer = state.getProperty("version", "").toString();
    if (stateVer != "1.0.9" && stateVer != "1.0.10")
        c.makeupDb *= 0.65f;
    updateCorrSnapshot(c);
    {
        const juce::ScopedLock sl(pendingCorrLock);
        pendingCorr = c;
        pendingCorrReady.store(true); // audio thread applies, smoothed
    }
    vocalGuard.store(bool(state.getProperty("vocalGuard", false)));
    srcClass.store(int(state.getProperty("srcClass", 0)));
    canonFpLow.store(float(state.getProperty("canonFpLow", -1.0f)));
    canonFpHigh.store(float(state.getProperty("canonFpHigh", -1.0f)));
    canonFpMud.store(float(state.getProperty("canonFpMud", -1.0f)));
    canonFpSide.store(float(state.getProperty("canonFpSide", -1.0f)));
    canonFpCrest.store(float(state.getProperty("canonFpCrest", 0.0f)));
    canonFpPresent.store(bool(state.getProperty("canonFpPresent", false))
        && std::isfinite(canonFpLow.load()) && canonFpLow.load() >= 0
        && std::isfinite(canonFpHigh.load()) && canonFpHigh.load() >= 0
        && std::isfinite(canonFpMud.load()) && canonFpMud.load() >= 0
        && std::isfinite(canonFpSide.load()) && canonFpSide.load() >= 0
        && std::isfinite(canonFpCrest.load()));
    smartBpm.store(float(state.getProperty("smartBpm", 0.0f)));
    smartDisplayBpm.store(int(state.getProperty("smartDisplayBpm", 0)));
    smartKeyRoot.store(int(state.getProperty("smartKeyRoot", -1)));
    smartKeyMinor.store(bool(state.getProperty("smartKeyMinor", true)));
    juce::String restoredGenre = state.getProperty("brotherGenre", "").toString();
    { const juce::ScopedLock sl(genreLock); adoptedGenre = restoredGenre; }
    handshakeUsed.store(restoredGenre.isNotEmpty());
    learnState.store(c.learned ? 3 : 0);
    learnProgress.store(c.learned ? 1.0f : 0.0f);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ProMicProcessor(); }
