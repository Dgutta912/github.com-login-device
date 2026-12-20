#include "PluginEditor.h"

// Gutta canonical artwork: Resources/face-canonical-gutta.jpg
// (1321x736, sha256 824ded34371c4c65a6a8e665b8d379da0e52f585afad158344205afecbc00ab9)
// drawn exactly as supplied. Nothing is painted over it.
BpmKeyEditor::BpmKeyEditor(BpmKeyProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    setOpaque(true);
    face = juce::ImageCache::getFromMemory(
        BinaryData::facecanonicalgutta_jpg,
        BinaryData::facecanonicalgutta_jpgSize);
    jassert(face.isValid() && face.getWidth() == 1321
            && face.getHeight() == 736);

    for (auto* b : {&listenBtn, &tapBtn, &lockBtn}) {
        b->setAlpha(0.0f); // hit area over pictured button only
        addAndMakeVisible(*b);
    }
    // LISTEN = the LEARN pass: press, play, press again to read
    // (auto-reads at 25 s captured, same as before).
    listenBtn.onClick = [this] {
        if (locked) return; // LOCK freezes the read
        if (proc.isLearning()) { finishLearn(); }
        else { proc.startLearn(); bpmText = "--"; keyText = "--";
               status = "Listening... play at least 12 seconds, then press LISTEN again"; }
    };
    tapBtn.onClick = [this] { if (!locked) tapTempo(); };
    lockBtn.onClick = [this] {
        locked = !locked;
        status = locked ? "Locked - read frozen" : "Unlocked";
    };

    // Artwork aspect locked; native size is the maximum, opens at
    // 1056x588 (0.8x) for the 1280x800 laptop, min 792x441 (0.6x).
    setResizable(true, true);
    setResizeLimits(792, 441, 1321, 736);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio(1321.0 / 736.0);
    setSize(1056, 588);
    startTimerHz(4);
}

BpmKeyEditor::~BpmKeyEditor() { if (worker.joinable()) worker.join(); }

void BpmKeyEditor::tapTempo() {
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (!tapTimesMs.isEmpty() && now - tapTimesMs.getLast() > 2000.0)
        tapTimesMs.clearQuick(); // stale taps start a fresh count
    tapTimesMs.add(now);
    if (tapTimesMs.size() > 8) tapTimesMs.remove(0);
    if (tapTimesMs.size() >= 2) {
        const double span = tapTimesMs.getLast() - tapTimesMs.getFirst();
        tapBpm = 60000.0 * (tapTimesMs.size() - 1) / span;
        bpmText = juce::String(tapBpm, 1) + " BPM (tap)";
        status = "Tap tempo";
    }
}

void BpmKeyEditor::finishLearn() {
    proc.stopLearn();
    if (proc.captureSec() < 12.0) {
        status = "UNSURE - need 12+ seconds of play"; return;
    }
    status = "Reading...";
    if (worker.joinable()) worker.join();
    worker = std::thread([this] {
        gutta::TempoKey tk = proc.analyze();
        juce::MessageManager::callAsync([this, tk] {
            if (!tk.valid) { status = "UNSURE - no clear read, your ear is boss"; }
            else {
                bpmText = juce::String(tk.displayBpm) + " BPM"
                        + (tk.bpmUnsure ? " (unsure)" : "");
                keyText = juce::String(tk.keyName()) + (tk.minor ? " minor" : " major")
                        + (tk.keyUnsure ? " (unsure)" : "");
                status = "Confidence BPM " + juce::String((int)std::lround(tk.bpmConf01 * 100))
                       + "%  Key " + juce::String((int)std::lround(tk.keyConf01 * 100)) + "%";
            }
        });
    });
}

void BpmKeyEditor::timerCallback() {
    if (proc.isLearning()) {
        status = "Listening... " + juce::String((int)proc.captureSec()) + "s captured";
        if (proc.captureSec() >= 25.0) finishLearn();
    }
}

void BpmKeyEditor::resized() {
    // Fractions measured on the 1321x736 canonical artwork.
    auto at = [this](float x, float y, float w, float h) {
        return juce::Rectangle<int>(
            int(x * getWidth()), int(y * getHeight()),
            int(w * getWidth()), int(h * getHeight()));
    };
    listenBtn.setBounds(at(0.260f, 0.840f, 0.102f, 0.075f));
    tapBtn.setBounds   (at(0.428f, 0.840f, 0.113f, 0.075f));
    lockBtn.setBounds  (at(0.625f, 0.840f, 0.109f, 0.075f));
}

void BpmKeyEditor::paint(juce::Graphics& g) {
    // Exact artwork, full bounds, aspect locked so no distortion.
    // No text, meters, waveform or state overlays are added on top.
    g.drawImage(face, getLocalBounds().toFloat(),
                juce::RectanglePlacement::stretchToFit);
}
