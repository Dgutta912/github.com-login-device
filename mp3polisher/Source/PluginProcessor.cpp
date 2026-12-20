#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"pro", 1}, "PRO",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f));
    return {p.begin(), p.end()};
}

Mp3PolisherProcessor::Mp3PolisherProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "MP3POLISHER", makeLayout()) {}

float Mp3PolisherProcessor::proAmount() const {
    return apvts.getRawParameterValue("pro")->load() / 100.0f;
}

void Mp3PolisherProcessor::prepareToPlay(double sampleRate, int) {
    extractor.prepare(sampleRate);
    stage.prepare(sampleRate);
    analyzer.prepare(sampleRate);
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

void Mp3PolisherProcessor::armLearn() {
    analyzer.clear();               // relearn from start, no old numbers
    learnDone = false;
    progress = 0.0;
    learnArmed = true;              // arms only; feed happens on play
    useB = true;
}

void Mp3PolisherProcessor::zeroAll() {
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

    const float amount = useB.load() ? proAmount() : 0.0f;
    stage.setAmount(amount);

    float inPeak = 0.0f, outPeak = 0.0f;
    const int drySize = (int)dryL.size();
    for (int i = 0; i < n; ++i) {
        float l = L[i], r = (ch > 1 ? R[i] : L[i]);
        inPeak = std::max(inPeak, std::max(std::abs(l), std::abs(r)));

        // 1) Read only the vocal/words out of the file.
        float vocal = extractor.processSample(l, r);

        // 2) LEARN long enough: 16 s of voiced vocal estimate.
        if (learnArmed.load() && !learnDone.load()) {
            bool done = analyzer.feed(vocal);
            progress = analyzer.progress();
            if (done) {
                stage.setCorrection(analyzer.finish());
                learnDone = true;
                learnArmed = false;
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
        learnDone = c.learned;
        useB = (bool)state.getProperty("useB", false);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new Mp3PolisherProcessor();
}
