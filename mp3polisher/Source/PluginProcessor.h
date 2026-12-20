#pragma once
#include <JuceHeader.h>
#include "Mp3PolisherDSP.h"
#include "SmartEarTempoKey.h"
#include "SmartAnalyzeWorker.h"
#include "BundleHandshake.h"
#include "CanonicalMeasure.h"
#include <atomic>

// GUTTA MP3 POLISHER v1.0.0 bench. Same Polisher, MP3/WAV version:
// reads only the vocal/words in the file, polishes them, sits them
// right and clean over the music. Gutta only — not sent/shared/sold.
// Brain connected (2026-12-20, Gutta law): same byte-identical
// BundleHandshake/CanonicalMeasure/SmartEarTempoKey headers as the
// regular Polisher/core set. Canonical fingerprint + tempo ear fed
// read-only from the raw file input under the LEARN gate (plus tail
// to the 25 signal-second canonical window); mp3polisher{}
// published (own namespace only, never genre — Precise is sole
// genre publisher); brother tempo/genre consumed ONLY fresh +
// fingerprint-matched. Consume NEVER moves a LEARN number or any
// DSP value: solo numbers = chain numbers by construction.
// ZERO/new LEARN retracts mp3polisher{} so brothers go solo.
class Mp3PolisherProcessor : public juce::AudioProcessor,
                            private juce::Timer {
public:
    Mp3PolisherProcessor();
    ~Mp3PolisherProcessor() override;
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
    // Pictured preset box / power button (2026-12-19 control audit):
    // real host parameters, invisible hits on the artwork. The face
    // pictures one preset ("Kitchen Vocal"), so cycling re-selects
    // it; no other preset flavour exists and none is faked. Power
    // off = aligned dry (amount 0, same path as A), LEARN paused.
    bool powerOn() const;
    void togglePower();
    void cyclePreset(int delta);
    bool sideB() const { return useB.load(); }
    bool learning() const { return learnArmed.load() && !learnDone.load(); }
    bool learned() const { return learnDone.load(); }
    double learnProgress() const { return progress.load(); }
    float appliedMakeupDb() const { return makeupDisp.load(); }
    float inputDb() const { return inDb.load(); }
    float outputDb() const { return outDb.load(); }
    float proAmount() const;
    // Smart-body state (bench + state; face shows LEARN/gain/meters).
    std::atomic<bool> handshakeUsed{false};
    std::atomic<int> srcClass{0}; // canonical 1 vocal 2 beat 3 bass 4 mixbus
    std::atomic<float> smartBpm{0.0f};
    std::atomic<int> smartDisplayBpm{0};
    std::atomic<int> smartKeyRoot{-1};
    std::atomic<bool> smartKeyMinor{true};
    juce::String brotherGenre() const;
    gutta_hs::Fingerprint canonFingerprint() const {
        return {canonFpLow.load(), canonFpHigh.load(), canonFpMud.load(),
                canonFpSide.load(), canonFpCrest.load(),
                canonFpPresent.load()};
    }
    // Message thread only: mp3polisher{} publish, brother
    // tempo/genre consume, tempo worker poll.
    void servicePendingSmart();

    juce::AudioProcessorValueTreeState apvts;
private:
    void timerCallback() override { servicePendingSmart(); }
    void snapshotCanon();   // audio thread: fp + src from canon read
    void publishMp3Polisher(); // message thread: mp3polisher{} (+tempo if own)
    void consumeBrothers(const gutta::TempoKey& localTk); // message thread
    void clearSmartState(); // message thread: ZERO/new LEARN
    gutta_canon::Measure canonFp;
    gutta::SmartEarTempoKey tempoEar;
    gutta::SmartAnalyzeWorker smartWorker;
    std::atomic<int> smartGen{0};
    bool tailCapture = false; // audio thread
    std::atomic<bool> smartResetPending{false}; // audio thread applies
    std::atomic<bool> publishPending{false};
    std::atomic<bool> finalizePending{false};
    std::atomic<float> canonFpLow{-1}, canonFpHigh{-1}, canonFpMud{-1},
                       canonFpSide{-1}, canonFpCrest{0};
    std::atomic<bool> canonFpPresent{false};
    std::atomic<double> canonSignalSec{0.0};
    gutta::TempoKey lastTk; // message thread
    bool tempoOwnValid = false;
    mutable juce::CriticalSection genreLock;
    juce::String adoptedGenre;
    double adoptedGenreConf = 0.0;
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
