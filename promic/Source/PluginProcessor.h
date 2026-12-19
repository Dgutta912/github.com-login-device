#pragma once
#include <JuceHeader.h>
#include "ProMicDSP.h"
#include <array>
#include <atomic>

// GUTTA PRO MIC DA POLISHER v1.0.7 — SMART P0.
// Fresh = ZERO = A red, PRO 0, dry. LEARN arms, captures only while
// the transport is playing+advancing, finish switches to B green by
// itself (message thread, never host-notify from the audio thread).
// Re-LEARN same vocal = same numbers (no blend drift). Readout =
// measured makeup actually applied. ZERO resets DSP state.
class ProMicProcessor : public juce::AudioProcessor,
                        private juce::Timer
{
public:
    ProMicProcessor();
    ~ProMicProcessor() override;
    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GUTTA PRO MIC"; }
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

    juce::AudioProcessorValueTreeState apvts;
    // LEARN state shared with editor (atomics only, no locks on audio thread)
    std::atomic<int> learnState{0}; // 0 idle/red, 1 armed-waiting, 2 learning, 3 learned/green
    std::atomic<float> learnProgress{0.0f};
    // Meter taps for the picture's input/output meters (display only).
    std::atomic<float> inputPeakDb{-60.0f}, outputPeakDb{-60.0f};
    // Measured makeup actually applied right now (dB) — face readout.
    std::atomic<float> measuredMakeupDb{0.0f};
    void armLearn();
    void zeroAll();
    // Message thread only: apply LEARN-finish PRO/B switch. Called by
    // the processor timer and the editor timer; harness calls direct.
    void servicePendingParams();
    promic::Correction correction() const; // snapshot, any thread
    // Bench hook (harness only): fallback transport like Slicer's.
    void setTransportForTest(bool playing, double songSeconds);
private:
    void timerCallback() override { servicePendingParams(); }
    void updateCorrSnapshot(const promic::Correction& c);
    promic::Processor dsp;
    promic::Analyzer analyzer;
    promic::Correction corr = promic::defaultCorrection(); // audio-thread owned
    std::array<std::atomic<float>, 10> corrSnap;
    std::atomic<bool> corrLearnedSnap{false};
    std::atomic<bool> armPending{false}, zeroPending{false};
    std::atomic<bool> learnFinishParamsPending{false};
    // Restore: correction handed to the audio thread under a try-lock.
    juce::CriticalSection pendingCorrLock;
    promic::Correction pendingCorr = promic::defaultCorrection();
    std::atomic<bool> pendingCorrReady{false};
    // Transport tracking (audio thread): seek/song-switch resets LEARN.
    double lastPosSec = -1.0, lastBlockDur = 0.0;
    bool wasPlaying = false;
    std::atomic<bool> testTransportOn{false}, testPlaying{false};
    std::atomic<double> testSongSec{0.0};
    double sampleRate = 48000;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProMicProcessor)
};
