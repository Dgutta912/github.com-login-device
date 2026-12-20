#pragma once
#include <JuceHeader.h>
#include "SmartEarTempoKey.h"
#include "BundleHandshake.h"
#include "CanonicalMeasure.h"
#include <atomic>
class BpmKeyProcessor : public juce::AudioProcessor {
public:
    BpmKeyProcessor();
    void prepareToPlay(double sr, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA BPM KEY FINDER"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    // LEARN only: arm capture, audio passes through untouched.
    void startLearn() {
        if (!powerOn()) return; // pictured power off: no capture
        ear.resetForLearn(); canonFp.reset(); fpPresent.store(false);
        learning.store(true);
    }
    void stopLearn() { learning.store(false); }
    bool isLearning() const { return learning.load(); }
    double captureSec() const { return ear.captureSec(); }
    gutta::TempoKey analyze() { return ear.analyze(); }
    // Pictured Auto Detect box + arrows / power button
    // (2026-12-19 control audit): real host parameters, invisible
    // hits on the artwork. Auto Detect ON (as pictured) = LISTEN
    // auto-reads at 25 s captured; OFF = manual finish only
    // (press LISTEN again). Power off = no capture, audio still
    // passes through untouched. The "Auto Detect" wording and
    // power colour are baked in the art and cannot change state
    // without painting over it.
    // BRAIN (2026-12-20): this plugin IS the tempo/key source.
    // On a valid LISTEN read it publishes tempo{} to the bundle
    // handshake with the canonical fingerprint of the same capture,
    // so brothers adopt only on fingerprint match. Genre is read
    // (Precise sole publisher), never written here.
    void publishBrain(const gutta::TempoKey& tk); // message thread
    void retractBrainIfOwn();
    std::atomic<bool> brainPublished { false };
    std::atomic<int> brainGenre { 0 }; // 0 none 1 RAP 2 R&B 3 ALL
    gutta_hs::Fingerprint brainFingerprint() const
    { return { fpLow.load(), fpHigh.load(), fpMud.load(),
               fpSide.load(), fpCrest.load(), fpPresent.load() }; }
    // Live meter/waveform taps (read-only; audio passthrough exact).
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    static constexpr int waveBins = 96;
    std::atomic<float> wavePeak[waveBins] {};
    std::atomic<int> waveHead { 0 };
    bool powerOn() const;
    bool autoDetectOn() const;
    void togglePower();
    void toggleAutoDetect();
    juce::AudioProcessorValueTreeState apvts;
private:
    gutta::SmartEarTempoKey ear;
    gutta_canon::Measure canonFp; // audio thread, same capture window
    double canonSr = 0.0;
    std::atomic<float> fpLow{-1}, fpHigh{-1}, fpMud{-1}, fpSide{-1}, fpCrest{0};
    std::atomic<bool> fpPresent { false };
    void snapshotCanonFp();
    std::atomic<bool> learning { false };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BpmKeyProcessor)
};
