#pragma once
#include <JuceHeader.h>
#include "ProMicDSP.h"
#include "SmartEarTempoKey.h"
#include "SmartAnalyzeWorker.h"
#include "BundleHandshake.h"
#include "CanonicalMeasure.h"
#include <array>
#include <atomic>

// GUTTA PRO MIC DA POLISHER v1.0.9 — connected to the smart body.
// v1.0.7 law kept whole: fresh = ZERO = A red, PRO 0, dry; LEARN
// arms, captures only while the transport is playing+advancing,
// finish switches to B green by itself (message thread, never
// host-notify from the audio thread); re-LEARN same vocal = same
// numbers; readout = measured makeup; ZERO resets DSP state.
// v1.0.8 (Gutta 2026-12-19: smart/genius in ALL of them): the same
// byte-identical BundleHandshake/CanonicalMeasure/SmartEarTempoKey
// headers as the core six. Canonical fingerprint + tempo ear fed
// read-only from the raw input under the LEARN gate; polisher{}
// published (own namespace only, never genre — Precise is sole
// genre publisher); brother tempo/genre consumed ONLY fresh +
// fingerprint-matched (absent/wrong song = solo, numbers untouched
// either way: consume never moves a LEARN number). Vocal-only
// guard: a whole-mix/beat read cannot saturate harsh/air floors.
// ZERO/new LEARN retracts polisher{} so brothers go solo.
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
    std::atomic<int> learnState{0}; // 0 idle/red, 1 armed, 2 learning, 3 learned/green
    std::atomic<float> learnProgress{0.0f};
    std::atomic<float> inputPeakDb{-60.0f}, outputPeakDb{-60.0f};
    std::atomic<float> measuredMakeupDb{0.0f};
    // Smart-body state (bench + state; face unchanged in v1.0.8).
    std::atomic<bool> vocalGuard{false};
    std::atomic<int> srcClass{0}; // canonical 1 vocal 2 beat 3 bass 4 mixbus
    std::atomic<bool> handshakeUsed{false};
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
    void armLearn();
    void zeroAll();
    // Pictured preset box / power button (2026-12-19 control audit):
    // real host parameters, invisible hits on the artwork. The face
    // pictures one preset ("Kitchen Vocal"), so cycling re-selects
    // it; no other preset flavour exists and none is faked. Power
    // off = dry (amount 0, same path as A), LEARN capture paused.
    bool powerOn() const;
    void togglePower();
    void cyclePreset(int delta);
    // Message thread only: LEARN-finish PRO/B switch, polisher{}
    // publish, brother tempo/genre consume, tempo worker poll.
    void servicePendingParams();
    promic::Correction correction() const;
    void setTransportForTest(bool playing, double songSeconds);
private:
    void timerCallback() override { servicePendingParams(); }
    void updateCorrSnapshot(const promic::Correction& c);
    void snapshotCanon();   // audio thread: fp + src from canon read
    void publishPolisher(); // message thread: polisher{} (+tempo if own)
    void consumeBrothers(const gutta::TempoKey& localTk); // message thread
    void clearSmartState(); // message thread: ZERO/new LEARN
    promic::Processor dsp;
    promic::Analyzer analyzer;
    promic::Correction corr = promic::defaultCorrection();
    std::array<std::atomic<float>, 12> corrSnap; // [10]=inputRmsDb (v1.0.9 tracker read)
    std::atomic<bool> corrLearnedSnap{false};
    std::atomic<bool> armPending{false}, zeroPending{false};
    std::atomic<bool> learnFinishParamsPending{false};
    // Smart capture: fed under the LEARN gate; after the numbers
    // land (~16 voiced s) it tails on while playing until the
    // canonical 25 signal-second window completes or transport
    // stops/seeks, so the fingerprint matches the brothers'
    // full-window read instead of failing safe solo on crest
    // drift. Numbers/B green never wait for the tail.
    gutta_canon::Measure canonFp;
    gutta::SmartEarTempoKey tempoEar;
    gutta::SmartAnalyzeWorker smartWorker;
    std::atomic<int> smartGen{0};
    bool tailCapture = false; // audio thread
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
    juce::CriticalSection pendingCorrLock;
    promic::Correction pendingCorr = promic::defaultCorrection();
    std::atomic<bool> pendingCorrReady{false};
    double lastPosSec = -1.0, lastBlockDur = 0.0;
    bool wasPlaying = false;
    std::atomic<bool> testTransportOn{false}, testPlaying{false};
    std::atomic<double> testSongSec{0.0};
    double sampleRate = 48000;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProMicProcessor)
};
