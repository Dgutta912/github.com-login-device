#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"power", 1}, "POWER", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"autodetect", 1}, "AUTO DETECT", true));
    return {p.begin(), p.end()};
}

BpmKeyProcessor::BpmKeyProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "BPMKEYFINDER", makeLayout()) {}

bool BpmKeyProcessor::powerOn() const {
    return apvts.getRawParameterValue("power")->load() > 0.5f;
}
bool BpmKeyProcessor::autoDetectOn() const {
    return apvts.getRawParameterValue("autodetect")->load() > 0.5f;
}
void BpmKeyProcessor::togglePower() {
    if (auto* p = apvts.getParameter("power"))
        p->setValueNotifyingHost(powerOn() ? 0.0f : 1.0f);
    if (!powerOn()) { stopLearn(); retractBrainIfOwn(); }
}
void BpmKeyProcessor::toggleAutoDetect() {
    if (auto* p = apvts.getParameter("autodetect"))
        p->setValueNotifyingHost(autoDetectOn() ? 0.0f : 1.0f);
}

void BpmKeyProcessor::prepareToPlay(double sr, int) {
    ear.prepare(sr);
    if (canonSr != sr) { canonFp.prepare(sr); canonSr = sr; }
}
bool BpmKeyProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    return l.getMainInputChannelSet() == l.getMainOutputChannelSet()
        && (l.getMainInputChannelSet() == juce::AudioChannelSet::mono()
         || l.getMainInputChannelSet() == juce::AudioChannelSet::stereo());
}
void BpmKeyProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    // Meter/waveform taps only: samples are never written here.
    float peak = 0.0f;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        peak = juce::jmax(peak, buf.getMagnitude(ch, 0, buf.getNumSamples()));
    if (!powerOn()) peak = 0.0f;
    inPeak.store(peak); outPeak.store(peak); // passthrough: in == out
    int head = waveHead.load(std::memory_order_relaxed);
    wavePeak[head % waveBins].store(peak);
    waveHead.store(head + 1, std::memory_order_relaxed);
    if (!powerOn() || !learning.load(std::memory_order_relaxed))
        return; // passthrough, untouched either way
    const float* l = buf.getNumChannels() > 0 ? buf.getReadPointer(0) : nullptr;
    const float* r = buf.getNumChannels() > 1 ? buf.getReadPointer(1) : nullptr;
    if (l) {
        ear.feedBlock(l, r, buf.getNumSamples());
        if (canonSr > 0) canonFp.feed(l, r, buf.getNumSamples());
    }
}
void BpmKeyProcessor::snapshotCanonFp() {
    auto rd = canonFp.read();
    fpLow.store(rd.fpLow); fpHigh.store(rd.fpHigh);
    fpMud.store(rd.fpMud); fpSide.store(rd.fpSide);
    fpCrest.store(rd.fpCrest);
    fpPresent.store(rd.valid && rd.signalSec >= 4.0
        && rd.fpLow >= 0 && rd.fpHigh >= 0 && rd.fpMud >= 0 && rd.fpSide >= 0
        && std::isfinite(rd.fpCrest));
}
void BpmKeyProcessor::publishBrain(const gutta::TempoKey& tk) {
    if (!tk.valid) return;
    snapshotCanonFp();
    auto fp = brainFingerprint();
    gutta_hs::setTempo(tk, "BPMKEY", fp);
    brainPublished.store(true);
    int genre = 0; // read-only: Precise is sole genre publisher
    if (fp.present)
        if (auto pg = gutta_hs::readGroup("precise"); pg.isObject()
            && gutta_hs::fpMatch(gutta_hs::fpFrom(pg), fp)) {
            auto g = pg.getProperty("genre", "").toString();
            genre = g == "GUTTA RAP" ? 1 : g == "GUTTA R&B" ? 2
                  : g == "ALL GENRES" ? 3 : 0;
        }
    brainGenre.store(genre);
}
void BpmKeyProcessor::retractBrainIfOwn() {
    auto t = gutta_hs::readGroup("tempo");
    if (t.isObject() && t.getProperty("src", "").toString() == "BPMKEY")
        gutta_hs::retractGroup("tempo");
    brainPublished.store(false);
}
void BpmKeyProcessor::getStateInformation(juce::MemoryBlock& dest) {
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, dest);
}
void BpmKeyProcessor::setStateInformation(const void* data, int size) {
    if (auto xml = getXmlFromBinary(data, size)) {
        auto state = juce::ValueTree::fromXml(*xml);
        if (state.hasType(apvts.state.getType()))
            apvts.replaceState(state);
    }
}
juce::AudioProcessorEditor* BpmKeyProcessor::createEditor() { return new BpmKeyEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BpmKeyProcessor(); }
