#pragma once
#include <JuceHeader.h>
#include "Mp3PolisherDSP.h"

// GUTTA MP3 POLISHER v1.0.0 bench. Same Polisher, MP3/WAV version:
// reads only the vocal/words in the file, polishes them, sits them
// right and clean over the music. Gutta only — not sent/shared/sold.
class Mp3PolisherProcessor : public juce::AudioProcessor {
public:
    Mp3PolisherProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA MP3 POLISHER"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // Face / control surface
    void armLearn();          // LEARN arms; learns only while audio plays
    void zeroAll();           // ZERO = A/red/all zero, relearn from start
    void setSideB(bool b);    // A = dry file, B = polished vocal
    bool sideB() const { return useB.load(); }
    bool learning() const { return learnArmed.load() && !learnDone.load(); }
    bool learned() const { return learnDone.load(); }
    double learnProgress() const { return progress.load(); }
    float appliedMakeupDb() const { return makeupDisp.load(); }
    float inputDb() const { return inDb.load(); }
    float outputDb() const { return outDb.load(); }
    float proAmount() const;

    juce::AudioProcessorValueTreeState apvts;
private:
    mp3pol::VocalExtractor extractor;
    mp3pol::PolisherStage stage;
    mp3pol::Analyzer analyzer;
    std::atomic<bool> learnArmed{false}, learnDone{false}, useB{false};
    std::atomic<double> progress{0.0};
    std::atomic<float> makeupDisp{0.0f}, inDb{-60.0f}, outDb{-60.0f};
    // Dry delay to line the file up with the extractor latency, so the
    // polished vocal sits on the beat, not behind it.
    std::vector<float> dryL, dryR;
    int dryPos = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Mp3PolisherProcessor)
};
