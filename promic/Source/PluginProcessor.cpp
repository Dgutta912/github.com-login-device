#include "PluginProcessor.h"
#include "PluginEditor.h"

// v1.0.7 SMART P0 (v6 A/B law reapplied first, then P0):
// fresh/ZERO = A red + PRO 0 + dry; LEARN finish = B green by itself;
// transport play-gate; no blend drift; readout = measured makeup;
// coefficient smoothing; no audio-thread host notify; ZERO resets DSP.
static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"pro", 1}, "PRO",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f)); // fresh = ZERO
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"ab", 1}, "A/B (on = B learned)", false)); // fresh = A red
    return {p.begin(), p.end()};
}

ProMicProcessor::ProMicProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "State", layout()) {
    updateCorrSnapshot(corr);
    startTimer(50); // message thread: LEARN-finish PRO/B switch
}

ProMicProcessor::~ProMicProcessor() { stopTimer(); }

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
    corrLearnedSnap.store(c.learned);
}

promic::Correction ProMicProcessor::correction() const {
    promic::Correction c;
    c.mudDb = corrSnap[0].load();      c.boxDb = corrSnap[1].load();
    c.harshDb = corrSnap[2].load();    c.presenceDb = corrSnap[3].load();
    c.airDb = corrSnap[4].load();      c.bodyDb = corrSnap[5].load();
    c.deEssDb = corrSnap[6].load();    c.compThreshDb = corrSnap[7].load();
    c.makeupDb = corrSnap[8].load();   c.compRatio = corrSnap[9].load();
    c.learned = corrLearnedSnap.load();
    return c;
}

void ProMicProcessor::prepareToPlay(double sr, int) {
    sampleRate = sr;
    dsp.setCorrection(corr);
    dsp.prepare(sr); // resets state, snaps smoothed values to target
    analyzer.prepare(sr); // clears: no stale energy across a rate change
    lastPosSec = -1.0; wasPlaying = false;
    if (learnState.load() == 1 || learnState.load() == 2) {
        learnState.store(1); // re-arm, never stuck, relearn clean
        learnProgress.store(0.0f);
    }
}

void ProMicProcessor::armLearn() {
    // Message thread: flag only. The audio thread clears the analyser
    // at the top of the next block (single writer, no torn state).
    armPending.store(true);
    learnProgress.store(0.0f);
    learnState.store(1); // armed: waits for play, learns nothing yet
}

void ProMicProcessor::zeroAll() {
    // Message thread: face + params now, DSP reset on the audio thread.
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
    // this from the audio thread with an atomic — no RT host notify.
    if (!learnFinishParamsPending.exchange(false)) return;
    if (auto* pro = apvts.getParameter("pro"))
        pro->setValueNotifyingHost(pro->convertTo0to1(65.0f)); // sweet spot
    if (auto* ab = apvts.getParameter("ab"))
        ab->setValueNotifyingHost(1.0f); // LEARN lands on B green itself
}

void ProMicProcessor::setTransportForTest(bool playing, double songSeconds) {
    testTransportOn.store(true);
    testPlaying.store(playing);
    testSongSec.store(songSeconds);
}

void ProMicProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buf.getNumSamples();
    const int ch = buf.getNumChannels();
    if (ch == 0 || n == 0) return;
    float* L = buf.getWritePointer(0);
    float* R = ch > 1 ? buf.getWritePointer(1) : L;
    const double blockDur = (double)n / sampleRate;

    // --- message-thread requests, applied by the audio thread ---
    if (armPending.exchange(false)) {
        analyzer.clear();
        lastPosSec = -1.0;
    }
    if (zeroPending.exchange(false)) {
        corr = promic::defaultCorrection();
        dsp.setCorrection(corr);
        dsp.requestStateReset(); // clears when the fade reaches dry
        analyzer.clear();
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
        && (state == 1 || state == 2)
        && std::abs(blockSec - (lastPosSec + lastBlockDur)) > 0.5) {
        analyzer.clear();
        learnProgress.store(0.0f);
        learnState.store(1);
        state = 1;
    }

    if (playing && (state == 1 || state == 2)) {
        bool done = false;
        for (int i = 0; i < n && !done; ++i) {
            float mono = ch > 1 ? 0.5f * (L[i] + R[i]) : L[i];
            done = analyzer.feed(mono); // voiced frames only; silence teaches nothing
        }
        learnProgress.store(float(analyzer.progress()));
        if (analyzer.progress() > 0.0f && state == 1) learnState.store(2);
        if (done) {
            // No blend memory: the measured correction replaces the
            // old one whole. Same vocal, re-LEARN = same numbers,
            // solo or chain (same vocal at the same level).
            corr = analyzer.finish();
            dsp.setCorrection(corr);
            updateCorrSnapshot(corr);
            learnProgress.store(1.0f);
            learnState.store(3);
            learnFinishParamsPending.store(true); // PRO 65 + B green, message thread
        }
    }

    float pro = apvts.getRawParameterValue("pro")->load() / 100.0f;
    bool bSide = apvts.getRawParameterValue("ab")->load() > 0.5f;
    dsp.setAmount(bSide && corr.learned ? pro : 0.0f); // A = original; B pre-LEARN = dry, no hidden default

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
    state.setProperty("version", "1.0.7", nullptr);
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
    c.learned = bool(state.getProperty("learned", false));
    updateCorrSnapshot(c);
    {
        const juce::ScopedLock sl(pendingCorrLock);
        pendingCorr = c;
        pendingCorrReady.store(true); // audio thread applies, smoothed
    }
    learnState.store(c.learned ? 3 : 0);
    learnProgress.store(c.learned ? 1.0f : 0.0f);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ProMicProcessor(); }
