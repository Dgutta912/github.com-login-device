#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"pro", 1}, "PRO",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"power", 1}, "POWER", true));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"preset", 1}, "PRESET",
        juce::StringArray{"Kitchen Vocal", "Kitchen Vocal"}, 0));
    return {p.begin(), p.end()};
}

Mp3PolisherProcessor::Mp3PolisherProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "MP3POLISHER", makeLayout()) {
    smartWorker.start([] {}); // gated worker, polled by the 50 ms timer
    startTimer(50); // message thread: publish/consume handshake
}
Mp3PolisherProcessor::~Mp3PolisherProcessor() {
    smartWorker.stop(); stopTimer();
}
juce::String Mp3PolisherProcessor::brotherGenre() const {
    const juce::ScopedLock sl(genreLock);
    return adoptedGenre;
}
void Mp3PolisherProcessor::clearSmartState() {
    // Message thread. ZERO/new LEARN: brothers go solo, no stale
    // genre/tempo identity held, worker result invalidated.
    smartGen.fetch_add(1);
    smartWorker.cancel();
    gutta_hs::retractGroup("mp3polisher");
    { const juce::ScopedLock sl(genreLock);
      adoptedGenre.clear(); adoptedGenreConf = 0.0; }
    handshakeUsed.store(false);
    srcClass.store(0);
    smartBpm.store(0.0f); smartDisplayBpm.store(0);
    smartKeyRoot.store(-1); smartKeyMinor.store(true);
    canonFpPresent.store(false);
    canonSignalSec.store(0.0);
    lastTk = {}; tempoOwnValid = false;
    publishPending.store(false);
    finalizePending.store(false);
}
void Mp3PolisherProcessor::snapshotCanon() {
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
void Mp3PolisherProcessor::publishMp3Polisher() {
    // Message thread. Own namespace only; never writes genre
    // (Precise is sole genre publisher). Adopted brother genre is
    // recorded as brotherGenre, not claimed as our read.
    if (!learnDone.load()) return;
    auto& corr = stage.corr;
    auto* o = new juce::DynamicObject();
    o->setProperty("mud", (double)corr.mudDb);
    o->setProperty("box", (double)corr.boxDb);
    o->setProperty("harsh", (double)corr.harshDb);
    o->setProperty("presence", (double)corr.presenceDb);
    o->setProperty("air", (double)corr.airDb);
    o->setProperty("body", (double)corr.bodyDb);
    o->setProperty("deess", (double)corr.deEssDb);
    o->setProperty("makeup", (double)corr.makeupDb);
    o->setProperty("inputRms", (double)corr.inputRmsDb);
    o->setProperty("srcClass", srcClass.load());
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
    gutta_hs::publishGroup("mp3polisher", o);
    // Tempo namespace: publish only our OWN valid read.
    if (tempoOwnValid && lastTk.valid && lastTk.source == 0)
        gutta_hs::setTempo(lastTk, "MP3POLISHER", fp);
}
void Mp3PolisherProcessor::consumeBrothers(const gutta::TempoKey& localTk) {
    // Message thread. Fingerprint mandatory: absent/wrong-song/
    // stale = solo. Consume never moves a LEARN number.
    auto mine = canonFingerprint();
    bool used = false;
    bool tempoFpOk = false;
    auto tempoGroup = gutta_hs::readGroup("tempo");
    if (tempoGroup.isObject())
        tempoFpOk = gutta_hs::fpMatch(mine, gutta_hs::fpFrom(tempoGroup));
    auto hs = gutta_hs::readTempo(tempoFpOk);
    auto tk = gutta::reconcileTempoKey(localTk, hs, gutta_hs::nowSec(),
                                       "MP3POLISHER");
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
void Mp3PolisherProcessor::servicePendingSmart() {
    // Message thread ONLY (timer). Audio thread queues with
    // atomics — no file IO / worker post / host notify on it.
    if (publishPending.exchange(false))
        publishMp3Polisher(); // numbers + partial-window fp, right away
    if (finalizePending.exchange(false)) {
        // Tempo analyze off-thread (gated), consume + republish
        // when the worker lands (poll below).
        smartWorker.post(tempoEar.snapshot(), tempoEar.decimatedRate(),
                         smartGen.load(), 0);
    }
    gutta::TempoKey tk; int gen = 0, tag = 0;
    if (smartWorker.takeResult(tk, gen, tag) && gen == smartGen.load()
        && learnDone.load()) {
        consumeBrothers(tk);
        publishMp3Polisher(); // full-window fp + adopted tempo/genre
    }
}

float Mp3PolisherProcessor::proAmount() const {
    return apvts.getRawParameterValue("pro")->load() / 100.0f;
}

void Mp3PolisherProcessor::prepareToPlay(double sampleRate, int) {
    extractor.prepare(sampleRate);
    stage.prepare(sampleRate);
    analyzer.prepare(sampleRate);
    canonFp.prepare(sampleRate);  // canonical fingerprint (read-only)
    tempoEar.prepare(sampleRate); // shared smart ears, whole set
    tailCapture = false;
    dryL.assign(mp3pol::VocalExtractor::kFft + 1, 0.0f);
    dryR.assign(mp3pol::VocalExtractor::kFft + 1, 0.0f);
    dryPos = 0;
    setLatencySamples(extractor.latency());
}

bool Mp3PolisherProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    auto in = layouts.getMainInputChannelSet();
    auto out = layouts.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono()
                      || in == juce::AudioChannelSet::stereo());
}

bool Mp3PolisherProcessor::powerOn() const {
    return apvts.getRawParameterValue("power")->load() > 0.5f;
}
void Mp3PolisherProcessor::togglePower() {
    if (auto* p = apvts.getParameter("power"))
        p->setValueNotifyingHost(powerOn() ? 0.0f : 1.0f);
}
void Mp3PolisherProcessor::cyclePreset(int delta) {
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*>(
            apvts.getParameter("preset"))) {
        const int n = p->choices.size();
        const int next = ((p->getIndex() + delta) % n + n) % n;
        p->setValueNotifyingHost(p->convertTo0to1((float)next));
    }
}

void Mp3PolisherProcessor::armLearn() {
    if (!powerOn()) return;         // pictured power off: no LEARN
    clearSmartState();              // new LEARN = brothers solo till fresh
    analyzer.clear();               // relearn from start, no old numbers
    smartResetPending.store(true);  // ears reset on the audio thread
    learnDone = false;
    progress = 0.0;
    learnArmed = true;              // arms only; feed happens on play
    useB = true;
}

void Mp3PolisherProcessor::zeroAll() {
    clearSmartState();              // ZERO retracts mp3polisher{}
    smartResetPending.store(true);  // ears reset on the audio thread
    learnArmed = false;
    learnDone = false;
    progress = 0.0;
    useB = false;                   // A/red/all zero stays
    stage.setCorrection(mp3pol::zeroCorrection());
    stage.resetPending = true;
    if (auto* p = apvts.getParameter("pro")) p->setValueNotifyingHost(0.0f);
}

void Mp3PolisherProcessor::setSideB(bool b) { useB = b; }

void Mp3PolisherProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                        juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int ch = buffer.getNumChannels();
    if (ch == 0 || n == 0) return;
    float* L = buffer.getWritePointer(0);
    float* R = ch > 1 ? buffer.getWritePointer(1) : L;

    const bool powered = powerOn();
    const float amount = (useB.load() && powered) ? proAmount() : 0.0f;
    stage.setAmount(amount);

    if (smartResetPending.exchange(false)) {
        canonFp.reset(); tempoEar.resetForLearn(); tailCapture = false;
    }
    // Smart ears read the RAW file input, same gate as LEARN
    // (plus tail after the numbers land, to the canonical 25
    // signal-second window), before any DSP touches the buffer.
    // Read-only: audio/numbers/face untouched by the capture.
    if (powered && ((learnArmed.load() && !learnDone.load())
                    || tailCapture)) {
        canonFp.feed(L, ch > 1 ? R : nullptr, n);
        tempoEar.feedBlock(L, ch > 1 ? R : nullptr, n);
        if (tailCapture && canonFp.isDone()) {
            snapshotCanon(); // full canonical window, brothers' scale
            tailCapture = false;
            finalizePending.store(true);
        }
    }
    float inPeak = 0.0f, outPeak = 0.0f;
    const int drySize = (int)dryL.size();
    for (int i = 0; i < n; ++i) {
        float l = L[i], r = (ch > 1 ? R[i] : L[i]);
        inPeak = std::max(inPeak, std::max(std::abs(l), std::abs(r)));

        // 1) Read only the vocal/words out of the file.
        float vocal = extractor.processSample(l, r);

        // 2) LEARN long enough: 16 s of voiced vocal estimate.
        if (powered && learnArmed.load() && !learnDone.load()) {
            bool done = analyzer.feed(vocal);
            progress = analyzer.progress();
            if (done) {
                stage.setCorrection(analyzer.finish());
                learnDone = true;
                learnArmed = false;
                snapshotCanon();
                publishPending.store(true);  // mp3polisher{} now
                finalizePending.store(true); // tempo/key from capture
                if (!canonFp.isDone())
                    tailCapture = true; // ears keep listening to 25 s
            }
        }

        // 3) Polish the vocal only — same EQ/effects/gain as Polisher.
        float polished = stage.processSample(vocal);

        // 4) Sit it back over the music: dry file delayed to match,
        //    vocal region replaced by the polished vocal as PRO rises.
        //    At PRO 65 sweet spot the words sit right and clean; the
        //    beat underneath is the file's own, untouched in level.
        float dl = dryL[dryPos], dr = dryR[dryPos];
        dryL[dryPos] = l; dryR[dryPos] = r;
        dryPos = (dryPos + 1) % drySize;
        float blend = mp3pol::clampf(amount / 0.65f, 0.0f, 1.0f);
        float midDry = 0.5f * (dl + dr);
        float sideDry = 0.5f * (dl - dr);
        float newMid = midDry * (1.0f - blend) + polished * blend;
        float outL = newMid + sideDry * (1.0f - 0.35f * blend);
        float outR = newMid - sideDry * (1.0f - 0.35f * blend);
        L[i] = mp3pol::clampf(outL, -1.0f, 1.0f);
        if (ch > 1) R[i] = mp3pol::clampf(outR, -1.0f, 1.0f);
        outPeak = std::max(outPeak, std::max(std::abs(L[i]), std::abs(R[i])));
    }
    makeupDisp = stage.appliedMakeupDb();
    inDb = mp3pol::linToDb(inPeak);
    outDb = mp3pol::linToDb(outPeak);
}

juce::AudioProcessorEditor* Mp3PolisherProcessor::createEditor() {
    return new Mp3PolisherEditor(*this);
}

void Mp3PolisherProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto state = apvts.copyState();
    state.setProperty("learnDone", learnDone.load(), nullptr);
    state.setProperty("useB", useB.load(), nullptr);
    state.setProperty("makeupDb", stage.corr.makeupDb, nullptr);
    state.setProperty("inputRmsDb", stage.corr.inputRmsDb, nullptr);
    state.setProperty("mudDb", stage.corr.mudDb, nullptr);
    state.setProperty("boxDb", stage.corr.boxDb, nullptr);
    state.setProperty("presenceDb", stage.corr.presenceDb, nullptr);
    state.setProperty("airDb", stage.corr.airDb, nullptr);
    state.setProperty("bodyDb", stage.corr.bodyDb, nullptr);
    state.setProperty("harshDb", stage.corr.harshDb, nullptr);
    state.setProperty("deEssDb", stage.corr.deEssDb, nullptr);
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
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, dest);
}

void Mp3PolisherProcessor::setStateInformation(const void* data, int size) {
    if (auto xml = getXmlFromBinary(data, size)) {
        auto state = juce::ValueTree::fromXml(*xml);
        apvts.replaceState(state);
        mp3pol::Correction c = mp3pol::zeroCorrection();
        c.makeupDb = (float)state.getProperty("makeupDb", 0.0);
        c.inputRmsDb = (float)state.getProperty("inputRmsDb", -60.0);
        c.mudDb = (float)state.getProperty("mudDb", 0.0);
        c.boxDb = (float)state.getProperty("boxDb", 0.0);
        c.presenceDb = (float)state.getProperty("presenceDb", 0.0);
        c.airDb = (float)state.getProperty("airDb", 0.0);
        c.bodyDb = (float)state.getProperty("bodyDb", 0.0);
        c.harshDb = (float)state.getProperty("harshDb", 0.0);
        c.deEssDb = (float)state.getProperty("deEssDb", 0.0);
        c.learned = (bool)state.getProperty("learnDone", false);
        if (c.learned) { c.compRatio = 2.5f; c.compThreshDb =
            mp3pol::clampf(c.inputRmsDb + 4.0f, -30.0f, -8.0f); }
        stage.setCorrection(c);
        stage.snap();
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
        juce::String restoredGenre =
            state.getProperty("brotherGenre", "").toString();
        { const juce::ScopedLock sl(genreLock);
          adoptedGenre = restoredGenre; }
        handshakeUsed.store(restoredGenre.isNotEmpty());
        learnDone = c.learned;
        useB = (bool)state.getProperty("useB", false);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new Mp3PolisherProcessor();
}
