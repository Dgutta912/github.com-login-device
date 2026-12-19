#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"pro", 1}, "PRO",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 65.0f));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"ab", 1}, "A/B (on = B learned)", false)); // fresh/ZERO starts on A (red); LEARN flips to B (green)
    return {p.begin(), p.end()};
}

ProMicProcessor::ProMicProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "State", layout()) {}

bool ProMicProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo())
        && in == out;
}

void ProMicProcessor::prepareToPlay(double sr, int) {
    sampleRate = sr;
    dsp.prepare(sr);
    dsp.setCorrection(corr);
    analyzer.prepare(sr);
    if (learnState.load() == 2) learnState.store(1); // re-arm, never stuck
}

void ProMicProcessor::armLearn() {
    analyzer.clear();
    learnProgress.store(0.0f);
    learnState.store(1); // armed: waits for play/voice, learns nothing yet
}

void ProMicProcessor::zeroAll() {
    corr = promic::defaultCorrection();
    dsp.setCorrection(corr);
    learnState.store(0);
    learnProgress.store(0.0f);
    if (auto* pro = apvts.getParameter("pro"))
        pro->setValueNotifyingHost(pro->convertTo0to1(0.0f));
    if (auto* ab = apvts.getParameter("ab"))
        ab->setValueNotifyingHost(0.0f); // ZERO back to A (red), B dark
}

void ProMicProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buf.getNumSamples();
    const int ch = buf.getNumChannels();
    if (ch == 0 || n == 0) return;
    float* L = buf.getWritePointer(0);
    float* R = ch > 1 ? buf.getWritePointer(1) : L;

    int state = learnState.load();
    if (state == 1 || state == 2) {
        bool done = false;
        for (int i = 0; i < n && !done; ++i) {
            float mono = ch > 1 ? 0.5f * (L[i] + R[i]) : L[i];
            done = analyzer.feed(mono); // voiced frames only; silence teaches nothing
        }
        learnProgress.store(float(analyzer.progress()));
        if (analyzer.progress() > 0.0f && state == 1) learnState.store(2);
        if (done) {
            auto fresh = analyzer.finish();
            if (corr.learned) { // memory under hood: each use locks better
                auto blend = [](float oldV, float newV) { return oldV * 0.25f + newV * 0.75f; };
                fresh.mudDb = blend(corr.mudDb, fresh.mudDb);
                fresh.boxDb = blend(corr.boxDb, fresh.boxDb);
                fresh.harshDb = blend(corr.harshDb, fresh.harshDb);
                fresh.presenceDb = blend(corr.presenceDb, fresh.presenceDb);
                fresh.airDb = blend(corr.airDb, fresh.airDb);
                fresh.bodyDb = blend(corr.bodyDb, fresh.bodyDb);
                fresh.deEssDb = blend(corr.deEssDb, fresh.deEssDb);
                fresh.makeupDb = blend(corr.makeupDb, fresh.makeupDb);
            }
            corr = fresh;
            dsp.setCorrection(corr);
            learnState.store(3);
            if (auto* pro = apvts.getParameter("pro"))
                pro->setValueNotifyingHost(pro->convertTo0to1(65.0f)); // sweet spot
                if (auto* ab = apvts.getParameter("ab"))
                    ab->setValueNotifyingHost(1.0f); // LEARN done: auto-flip to B (green), A dark
        }
    }

    float pro = apvts.getRawParameterValue("pro")->load() / 100.0f;
    bool bSide = apvts.getRawParameterValue("ab")->load() > 0.5f;
    dsp.setAmount(bSide ? pro : 0.0f); // A = original, B = learned

    // Meter taps (display only; audio unchanged).
    float inPeak = 0.0f;
    for (int i = 0; i < n; ++i)
        inPeak = std::max(inPeak, std::max(std::abs(L[i]), ch > 1 ? std::abs(R[i]) : 0.0f));
    dsp.process(L, R, n, ch == 1);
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
}

juce::AudioProcessorEditor* ProMicProcessor::createEditor() {
    return new ProMicEditor(*this);
}

void ProMicProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto state = apvts.copyState();
    state.setProperty("mud", corr.mudDb, nullptr);
    state.setProperty("box", corr.boxDb, nullptr);
    state.setProperty("harsh", corr.harshDb, nullptr);
    state.setProperty("presence", corr.presenceDb, nullptr);
    state.setProperty("air", corr.airDb, nullptr);
    state.setProperty("body", corr.bodyDb, nullptr);
    state.setProperty("deess", corr.deEssDb, nullptr);
    state.setProperty("thresh", corr.compThreshDb, nullptr);
    state.setProperty("makeup", corr.makeupDb, nullptr);
    state.setProperty("learned", corr.learned, nullptr);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, dest);
}

void ProMicProcessor::setStateInformation(const void* data, int size) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (!xml) return;
    auto state = juce::ValueTree::fromXml(*xml);
    apvts.replaceState(state);
    corr.mudDb = float(state.getProperty("mud", corr.mudDb));
    corr.boxDb = float(state.getProperty("box", corr.boxDb));
    corr.harshDb = float(state.getProperty("harsh", corr.harshDb));
    corr.presenceDb = float(state.getProperty("presence", corr.presenceDb));
    corr.airDb = float(state.getProperty("air", corr.airDb));
    corr.bodyDb = float(state.getProperty("body", corr.bodyDb));
    corr.deEssDb = float(state.getProperty("deess", corr.deEssDb));
    corr.compThreshDb = float(state.getProperty("thresh", corr.compThreshDb));
    corr.makeupDb = float(state.getProperty("makeup", corr.makeupDb));
    corr.learned = bool(state.getProperty("learned", false));
    dsp.setCorrection(corr);
    learnState.store(corr.learned ? 3 : 0);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ProMicProcessor(); }
