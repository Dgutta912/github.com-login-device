#include "PluginProcessor.h"
#include "PluginEditor.h"
BpmKeyProcessor::BpmKeyProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}
void BpmKeyProcessor::prepareToPlay(double sr, int) { ear.prepare(sr); }
bool BpmKeyProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    return l.getMainInputChannelSet() == l.getMainOutputChannelSet()
        && (l.getMainInputChannelSet() == juce::AudioChannelSet::mono()
         || l.getMainInputChannelSet() == juce::AudioChannelSet::stereo());
}
void BpmKeyProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    if (!learning.load(std::memory_order_relaxed)) return; // passthrough
    const float* l = buf.getNumChannels() > 0 ? buf.getReadPointer(0) : nullptr;
    const float* r = buf.getNumChannels() > 1 ? buf.getReadPointer(1) : nullptr;
    if (l) ear.feedBlock(l, r, buf.getNumSamples());
}
juce::AudioProcessorEditor* BpmKeyProcessor::createEditor() { return new BpmKeyEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BpmKeyProcessor(); }
