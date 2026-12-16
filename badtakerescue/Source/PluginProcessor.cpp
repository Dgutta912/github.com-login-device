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

void BadTakeRescueProcessor::prepareToPlay(double sr, int) {
    // v1.0.23 stable song switch/replay: same-rate re-prepare keeps
    // learned state, filters and beat background (resetting here was
    // static/breakup + re-learn glitch). Only a rate change resets.
    if (preparedSr != sr) {
        engine.prepare(sr);
        engineBeat.prepare(sr);
        monitor.prepare(sr);
        preparedSr = sr;
    }
    stemCache.allocate();
    setLatencySamples(1023); // v1.0.27 truthful split latency, DAW compensates
}

bool BadTakeRescueProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void BadTakeRescueProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), ch = buffer.getNumChannels();
    if (!unlocked.load()) { // LOCKED: bit-identical dry pass, truthful meters
        float pk = 0; for (int cc = 0; cc < ch; ++cc) pk = std::max(pk, buffer.getMagnitude(cc, 0, n));
        inLevel.store(pk); outLevel.store(pk); return;
    }
    const bool offline = isNonRealtime();
    engine.freezeDynamics = offline; // v1.0.8 bounce guard (Move On intro eaten)
    if (offline && engine.learning) engine.freezeLearn(); // never finish/flip mid-bounce
    // v1.0.28 LEARN start handled on message thread (timerCallback):
    // capture alloc + render thread never touch the audio thread.
    int64_t pos = hostPos.load(); bool isPlaying = true;
    if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) {
        if (p->getTimeInSamples()) pos = *p->getTimeInSamples();
        isPlaying = p->getIsPlaying();
    }
    // v1.0.32 IDLE BUZZ FIX (his picture: stopped, B green, input flat,
    // output full green bars buzzing): stopped transport freezes host
    // position, so the cache re-read the SAME slice every block -- a
    // looped buzz at block rate. Cache only sounds while playing AND
    // advancing; stopped = realtime path on actual input (silence in =
    // silence out, meters fall).
    const bool advancing = offline || pos != lastBlockPos;
    lastBlockPos = pos;
    const bool transportLive = offline || scnetcache::cacheUsable(isPlaying, advancing);
    hostPos.store(pos + n);
    if (!offline) { // capture original before any processing
        const float* cL = buffer.getReadPointer(0);
        const float* cR = ch > 1 ? buffer.getReadPointer(1) : cL;
        // v1.0.31 capture ONLY while playing: stopped/silence
        // blocks never overwrite/dirty the rendered cache.
        stemCache.capture(pos, cL, cR, n, isPlaying && advancing);
    }

    engine.p.clean = apvts.getRawParameterValue("clean")->load();
    engine.p.debox = apvts.getRawParameterValue("debox")->load();
    engine.p.clear = apvts.getRawParameterValue("clear")->load();
    engine.p.level = apvts.getRawParameterValue("level")->load();
    const bool sideB = apvts.getRawParameterValue("sideB")->load() > 0.5f
        || apvts.getRawParameterValue("muteBeat")->load() > 0.5f
        || apvts.getRawParameterValue("muteWords")->load() > 0.5f; // v1.0.16 mute lives on B even after A tap/restore (his photo: A lit + mute = original sound, worse)

    // truthful before-wave peaks
    float inPeak = 0;
    for (int c = 0; c < ch; ++c) inPeak = std::max(inPeak, buffer.getMagnitude(c, 0, n));

    // Engine always runs the rescue. On B it writes the output; on A the
    // output stays bit-identical original and the rescue runs on a scratch
    // copy so AFTER waveform/meter truthfully show what B will sound like.
    float outPeak = 0; double inSq = 0, outSq = 0;
    for (int c = 0; c < ch; ++c) inSq += buffer.getRMSLevel(c, 0, n) * buffer.getRMSLevel(c, 0, n);
    const bool muteBeatP = apvts.getRawParameterValue("muteBeat")->load() > 0.5f;
    const bool muteWordsP = apvts.getRawParameterValue("muteWords")->load() > 0.5f;
    const bool stemEngaged = apvts.getRawParameterValue("stemEngaged")->load() > 0.5f || muteBeatP || muteWordsP;
    if (sideB && stemEngaged) {
        // v1.0.14 two-knobs-in-one: split, each stem through its own
        // remembered settings, solo or summed. Bounce = summed full
        // mix with both columns holding (never a solo baked in).
        if (wordsBuf.getNumChannels() < 2 || wordsBuf.getNumSamples() < n) {
            wordsBuf.setSize(2, n, false, false, true); beatBuf.setSize(2, n, false, false, true);
        }
        float* inChans[2] = {buffer.getWritePointer(0), ch > 1 ? buffer.getWritePointer(1) : nullptr};
        monitor.soloSide = offline ? 0 : (muteBeatP ? 1 : (muteWordsP ? 2 : 0)); // v1.0.20 cut dead solo, bounce/combined untouched
        if (dryBuf.getNumChannels() < 2 || dryBuf.getNumSamples() < n) dryBuf.setSize(2, n, false, false, true);
        // v1.0.31 cache<->realtime EQUAL-POWER crossfade BOTH
        // ways with lookahead: fade down starts while cache is
        // still readable (readyAt 1s margin), realtime kept warm
        // near the boundary, no hard switch pop/beat-skip.
        bool cacheTarget = transportLive && !offline && stemCache.readyAt(pos - 1023);
        bool nearEnd = stemCache.cacheAhead(pos - 1023) < (int64_t)(getSampleRate() * 3.0);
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
        bool needAlt = true; // v1.0.32 realtime kept warm always (cold resume at cache end was a dreamy burst); split CPU is small vs render
        if (needAlt) {
            if (altBuf.getNumChannels() < 6 || altBuf.getNumSamples() < n) altBuf.setSize(6, n, false, false, true);
            monitor.split(inChans, ch, n, altBuf.getWritePointer(0), altBuf.getWritePointer(1),
                          altBuf.getWritePointer(2), altBuf.getWritePointer(3),
                          altBuf.getWritePointer(4), altBuf.getWritePointer(5));
            if (!cacheReadable) {
                // seek past cache: held cache sample decays into
                // the fade instead of a hard cut (no click).
                for (int i = 0; i < n; ++i) {
                    float dec = std::exp(-(float)i / std::max(1.0f, (float)getSampleRate() * 0.02f));
                    wordsBuf.setSample(0,i,prevCache[0]*dec); wordsBuf.setSample(1,i,prevCache[1]*dec);
                    beatBuf.setSample(0,i,prevCache[2]*dec);  beatBuf.setSample(1,i,prevCache[3]*dec);
                    dryBuf.setSample(0,i,prevCache[4]*dec);   dryBuf.setSample(1,i,prevCache[5]*dec);
                }
            }
            float inc = 1.0f / std::max(1.0, getSampleRate() * (transportLive ? 0.05 : 0.008)); // 50ms crossfade; 8ms kill on stop (no buzz tail)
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
        }
        if (cacheReadable && n > 0) {
            prevCache[0]=wordsBuf.getSample(0,n-1); prevCache[1]=wordsBuf.getSample(1,n-1);
            prevCache[2]=beatBuf.getSample(0,n-1);  prevCache[3]=beatBuf.getSample(1,n-1);
            prevCache[4]=dryBuf.getSample(0,n-1);   prevCache[5]=dryBuf.getSample(1,n-1);
        }
        // raw stems saved for residual delta (combined beat untouched)
        if (rawBuf.getNumChannels() < 4 || rawBuf.getNumSamples() < n) rawBuf.setSize(4, n, false, false, true);
        rawBuf.copyFrom(0,0,wordsBuf,0,0,n); rawBuf.copyFrom(1,0,wordsBuf,1,0,n);
        rawBuf.copyFrom(2,0,beatBuf,0,0,n); rawBuf.copyFrom(3,0,beatBuf,1,0,n);
        auto gp = [&](const char* id){ return apvts.getRawParameterValue(id)->load(); };
        // v1.0.17 SEPARATE BOXES PERIOD: stem audio reads ONLY each
        // stem's own memory column. Face knobs never feed stem sound,
        // so the combined display sum can never turn volume/knobs up.
        // Hands off his music.
        rescue::Params vocalP{gp("vocalClean"),gp("vocalDebox"),gp("vocalClear"),gp("vocalLevel")};
        // v1.0.27 baseline-relative beat: seeded numbers make NO
        // sound until he moves beat knobs from learned baseline.
        auto rel=[&](const char* id,const char* base){ return juce::jlimit(-5.0f,5.0f,gp(id)-gp(base)); };
        rescue::Params beatP{rel("beatClean","baseClean"),rel("beatDebox","baseDebox"),rel("beatClear","baseClear"),rel("beatLevel","baseLevel")};
        engine.p = vocalP; engineBeat.p = beatP;
        engine.stemMode = true; engineBeat.stemMode = true;
        engineBeat.freezeDynamics = offline;
        float* wChans[2] = {wordsBuf.getWritePointer(0), wordsBuf.getWritePointer(1)};
        float* bChans[2] = {beatBuf.getWritePointer(0), beatBuf.getWritePointer(1)};
        engine.process(wChans, 2, n, false);
        engineBeat.process(bChans, 2, n, false);
        const bool soloBeat = muteWordsP && !offline;
        const bool soloWords = muteBeatP && !offline;
        stemSoloCleanUi.store(cacheMix > 0.99f && target > 0.99f && transportLive);
        // v1.0.32 vocal-solo de-mud: HP75 on vocal stem only (kick/bass
        // bleed out, voice body stays), state runs always = no click.
        {
            float aHp = (float)std::exp(-2.0 * juce::MathConstants<double>::pi * 75.0 / getSampleRate());
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) {
                    float x = wordsBuf.getSample(c, i);
                    soloHpState[c] = aHp * soloHpState[c] + (1.0f - aHp) * x;
                    if (soloWords) wordsBuf.setSample(c, i, x - soloHpState[c]);
                }
        }
        for (int c = 0; c < ch; ++c)
            for (int i = 0; i < n; ++i) {
                // v1.0.32 solo solid gain-comp (+2.5dB vocal/+0.5dB beat)
                // through soft ceiling -- v1.0.31 hard clamp at 0.999 on
                // 1.14-peak vocals was clip buzz; below 0.92 bit-clean.
                // RESIDUAL combined: original (delayed) + only the
                // changes each stem engine made.
                float v = soloWords ? wordsBuf.getSample(c, i) * rescue::kSoloVocalGain
                        : soloBeat ? beatBuf.getSample(c, i) * rescue::kSoloBeatGain
                        : dryBuf.getSample(c, i)
                          + (wordsBuf.getSample(c, i) - rawBuf.getSample(c, i))
                          + (beatBuf.getSample(c, i) - rawBuf.getSample(c + 2, i));
                buffer.setSample(c, i, rescue::flushTiny(rescue::softCeiling(v)));
            }
        for (int c = 0; c < ch; ++c) {
            outPeak = std::max(outPeak, buffer.getMagnitude(c, 0, n));
            double r = buffer.getRMSLevel(c, 0, n); outSq += r * r;
        }
    } else if (sideB) {
        engine.stemMode = false; engineBeat.stemMode = false;
        float* chans[2] = {buffer.getWritePointer(0), ch > 1 ? buffer.getWritePointer(1) : nullptr};
        engine.process(chans, ch, n, false);
        // clean plates: dead monitor path removed; stem split above is the only mute path.
        for (int c = 0; c < ch; ++c) {
            outPeak = std::max(outPeak, buffer.getMagnitude(c, 0, n));
            double r = buffer.getRMSLevel(c, 0, n); outSq += r * r;
        }
    } else {
        engine.stemMode = false; engineBeat.stemMode = false;
        if (scratch.getNumChannels() < ch || scratch.getNumSamples() < n)
            scratch.setSize(ch, n, false, false, true);
        for (int c = 0; c < ch; ++c) scratch.copyFrom(c, 0, buffer, c, 0, n);
        float* chans[2] = {scratch.getWritePointer(0), ch > 1 ? scratch.getWritePointer(1) : nullptr};
        engine.process(chans, ch, n, false);
        for (int c = 0; c < ch; ++c) {
            outPeak = std::max(outPeak, scratch.getMagnitude(c, 0, n));
            double r = scratch.getRMSLevel(c, 0, n); outSq += r * r;
        }
    }

    if (engine.learnJustFinished) {
        engine.learnJustFinished = false;
        monitor.finishDeepLearn(); // v1.0.26 cache deep separation for replay/bounce
        pendingClean.store(engine.learned.clean);
        pendingDebox.store(engine.learned.debox);
        pendingClear.store(engine.learned.clear);
        pendingLevel.store(engine.learned.level);
        triggerAsyncUpdate(); // params applied on message thread, never here
    }
    if (!engine.learning && engine.learnState == 0 && monitor.deepLearning) monitor.cancelDeepLearn();
    learnState.store(engine.learnState);
    learnProgress.store(engine.learnProgress);
    inLevel.store(inPeak); outLevel.store(outPeak);

    // RMS history (not raw peaks): filled wave reads clean vs messy truthfully.
    // v1.0.14 wave-line fix (his photo: flat red/green lines while
    // playing): inSq is per-block mean-square, so weight by n before
    // dividing by samples. Unweighted it read ~-52dB and clamped flat.
    waveAccumIn += inSq * n; waveAccumOut += outSq * n; waveSamples += n;
    wavePeakIn = std::max(wavePeakIn, inPeak); wavePeakOut = std::max(wavePeakOut, outPeak);
    if (++waveCount >= 4) { // v1.0.23 DAW lines: faster window, hi-hat hits show
        waveCount = 0;
        int pos = wavePos.load();
        double d = std::max(1L, waveSamples);
        // ONE fixed scale both sides, thin at idle, piano subtle but
        // visible (peak blend), hi-hat/beat builds the line up.
        auto dbScale=[](double rms){ double db=20.0*std::log10(std::max(1e-6,rms)); return (float)(std::pow(std::clamp((db+60.0)/60.0,0.0,1.0),1.15)*0.88); };
        waveIn[(size_t)pos].store(std::max(dbScale(std::sqrt(waveAccumIn / d)), dbScale(wavePeakIn) * 0.45f));
        waveOut[(size_t)pos].store(std::max(dbScale(std::sqrt(waveAccumOut / d)), dbScale(wavePeakOut) * 0.45f));
        wavePos.store((pos + 1) % 160);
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
