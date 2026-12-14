#include "PluginProcessor.h"
#include "PluginEditor.h"

const char* BadTakeRescueProcessor::presetNames(int i) {
    static const char* n[] = {"GUTTA PHONE TAKE", "GUTTA CLOSET", "GUTTA 1AM DEMO", "GUTTA CLEAN MIC"};
    return n[juce::jlimit(0, numPresets - 1, i)];
}
rescue::Params BadTakeRescueProcessor::presetParams(int i) {
    switch (i) {
        case 1: return {1.0f, 2.5f, 0.5f, 0.0f};   // closet: de-box, gentle clean
        case 2: return {1.5f, 1.5f, 1.0f, 1.0f};   // 1am: clean + lift, no cutout
        case 3: return {0.5f, 0.5f, 0.5f, 0.0f};   // clean mic: gentle
        default: return {0.5f, 1.0f, 0.25f, 0.0f};  // phone take gentle factory
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout BadTakeRescueProcessor::layout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto knob = [&](const char* id, const char* name, float def) {
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id, 1}, name,
            juce::NormalisableRange<float>(-5.0f, 5.0f, 0.1f), def));
    };
    knob("clean", "CLEAN", 0.5f);
    knob("debox", "DE-BOX", 1.0f);
    knob("clear", "CLEAR", 0.25f);
    knob("level", "LEVEL", 0.0f);
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"sideB", 1}, "B Rescued", true));
    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"preset", 1}, "Preset", 0, numPresets - 1, 0));
    return {p.begin(), p.end()};
}

BadTakeRescueProcessor::BadTakeRescueProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "BadTakeRescue", layout()) {
    for (auto& a : waveIn) a.store(0);
    for (auto& a : waveOut) a.store(0);
}
BadTakeRescueProcessor::~BadTakeRescueProcessor() { cancelPendingUpdate(); }

// Message thread only. v1.0.2 set host parameters from the audio thread when
// LEARN finished; hosts may ignore/revert that, so knobs/numbers/A-B did not
// reliably change in LUNA. Audio thread now only stores + triggers this.
void BadTakeRescueProcessor::handleAsyncUpdate() {
    auto set = [&](const char* id, float v) {
        if (auto* par = apvts.getParameter(id))
            par->setValueNotifyingHost(par->convertTo0to1(v));
    };
    set("clean", pendingClean.load()); set("debox", pendingDebox.load());
    set("clear", pendingClear.load()); set("level", pendingLevel.load());
    if (auto* par = apvts.getParameter("sideB"))
        par->setValueNotifyingHost(1.0f); // flip to rescued B, exclusively
}

void BadTakeRescueProcessor::prepareToPlay(double sr, int) {
    engine.prepare(sr);
    setLatencySamples(0);
}

bool BadTakeRescueProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void BadTakeRescueProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), ch = buffer.getNumChannels();
    if (learnRequest.exchange(false)) engine.startLearn();

    engine.p.clean = apvts.getRawParameterValue("clean")->load();
    engine.p.debox = apvts.getRawParameterValue("debox")->load();
    engine.p.clear = apvts.getRawParameterValue("clear")->load();
    engine.p.level = apvts.getRawParameterValue("level")->load();
    const bool sideB = apvts.getRawParameterValue("sideB")->load() > 0.5f;

    // truthful before-wave peaks
    float inPeak = 0;
    for (int c = 0; c < ch; ++c) inPeak = std::max(inPeak, buffer.getMagnitude(c, 0, n));

    float* chans[2] = {buffer.getWritePointer(0), ch > 1 ? buffer.getWritePointer(1) : nullptr};
    engine.process(chans, ch, n, !sideB);

    float outPeak = 0;
    for (int c = 0; c < ch; ++c) outPeak = std::max(outPeak, buffer.getMagnitude(c, 0, n));

    if (engine.learnJustFinished) {
        engine.learnJustFinished = false;
        pendingClean.store(engine.learned.clean);
        pendingDebox.store(engine.learned.debox);
        pendingClear.store(engine.learned.clear);
        pendingLevel.store(engine.learned.level);
        triggerAsyncUpdate(); // params applied on message thread, never here
    }
    learnState.store(engine.learnState);
    learnProgress.store(engine.learnProgress);
    inLevel.store(inPeak); outLevel.store(outPeak);

    waveAccumIn = std::max(waveAccumIn, (double)inPeak);
    waveAccumOut = std::max(waveAccumOut, (double)outPeak);
    if (++waveCount >= 6) {
        waveCount = 0;
        int pos = wavePos.load();
        waveIn[(size_t)pos].store((float)waveAccumIn);
        waveOut[(size_t)pos].store((float)waveAccumOut);
        wavePos.store((pos + 1) % 160);
        waveAccumIn = waveAccumOut = 0;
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
