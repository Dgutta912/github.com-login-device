#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Overlay geometry measured off Gutta's art (1321x736 design px):
// BPM digit box {460,270,195,95}, KEY {685,270,205,95},
// Camelot {695,362,185,38}, meters x340..368 / 954..982 y214..536,
// waveform box {438,448,458,78}, buttons y618..656:
// LISTEN x355..475 TAP x580..740 LOCK x840..980,
// Auto Detect box x1008..1232 y48..86, power centre (1266,67) r22.
namespace
{
    constexpr float DW = 1321.0f, DH = 736.0f;
    // regions: 1 LISTEN 2 TAP 3 LOCK 4 AUTO box 5 AUTO prev 6 AUTO next 7 POWER
    juce::Rectangle<float> regionDesign(int r)
    {
        switch (r) {
            case 1: return { 343, 612, 140, 62 };
            case 2: return { 574, 612, 170, 62 };
            case 3: return { 834, 612, 150, 62 };
            case 4: return { 1008, 44, 172, 46 };
            case 5: return { 1180, 44, 27, 46 };
            case 6: return { 1207, 44, 27, 46 };
            case 7: return { 1240, 40, 52, 56 };
            default: return {};
        }
    }
    const char* camelotFor(int root, bool minor)
    {
        static const char* maj[12] = { "8B","3B","10B","5B","12B","7B",
                                       "2B","9B","4B","11B","6B","1B" };
        static const char* min[12] = { "5A","12A","7A","2A","9A","4A",
                                       "11A","6A","1A","8A","3A","10A" };
        if (root < 0 || root > 11) return "--";
        return minor ? min[root] : maj[root];
    }
    int meterSegs(float db)
    { return db <= -48.0f ? 0
        : (int) std::round(juce::jlimit(0.0f, 1.0f, (db + 48.0f) / 48.0f) * 24.0f); }
}
BpmKeyEditor::BpmKeyEditor(BpmKeyProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    setOpaque(true);
    face = juce::ImageCache::getFromMemory(
        BinaryData::facecanonicalgutta_jpg,
        BinaryData::facecanonicalgutta_jpgSize);
    jassert(face.isValid() && face.getWidth() == 1321
            && face.getHeight() == 736);
    setResizable(true, true);
    setResizeLimits(792, 441, 1321, 736);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio(1321.0 / 736.0);
    setSize(1056, 588);
    resized();
    startTimerHz(15); // no wasShowing gate
    lastSignature = displaySignature();
}
BpmKeyEditor::~BpmKeyEditor() { stopTimer(); if (worker.joinable()) worker.join(); }
void BpmKeyEditor::resized() {
    if (face.isValid() && getWidth() > 0 && getHeight() > 0)
        scaledFace = (getWidth() == 1321 && getHeight() == 736)
            ? face : face.rescaled(getWidth(), getHeight(),
                                   juce::Graphics::highResamplingQuality);
    requestRepaint();
}
juce::Point<float> BpmKeyEditor::design(juce::Point<float> p) const
{ return { p.x * DW / (float) juce::jmax(1, getWidth()),
           p.y * DH / (float) juce::jmax(1, getHeight()) }; }
int BpmKeyEditor::regionAtForTest(juce::Point<int> pos) const
{
    auto d = design(pos.toFloat());
    for (int r = 1; r <= 7; ++r)
        if (regionDesign(r).contains(d)) return r;
    return -1;
}
void BpmKeyEditor::requestRepaint()
{ ++repaintReqCount; lastSignature = displaySignature(); repaint(); }
juce::String BpmKeyEditor::displaySignature()
{
    juce::String s;
    s << bpmText << '|' << keyText << '|' << camelotText << '|'
      << (locked ? 1 : 0) << (proc.isLearning() ? 1 : 0)
      << (proc.powerOn() ? 1 : 0) << (proc.autoDetectOn() ? 1 : 0)
      << '|' << pressedRegion << '|' << meterSegs(meterDbIn)
      << '|' << meterSegs(meterDbOut) << '|' << proc.waveHead.load()
      << '|' << (proc.isLearning() ? (timerTicks / 4) % 2 : 0)
      << '|' << (int) proc.captureSec();
    return s;
}
void BpmKeyEditor::timerCallback() {
    ++timerTicks;
    // Meter decay (display only).
    float inDb = juce::Decibels::gainToDecibels(proc.inPeak.load(), -60.0f);
    float outDb = juce::Decibels::gainToDecibels(proc.outPeak.load(), -60.0f);
    meterDbIn = juce::jmax(inDb, meterDbIn - 1.5f);
    meterDbOut = juce::jmax(outDb, meterDbOut - 1.5f);
    if (proc.isLearning()) {
        status = "Listening... " + juce::String((int) proc.captureSec()) + "s captured";
        if (proc.autoDetectOn() && proc.captureSec() >= 25.0)
            finishLearn();
    }
    if (displaySignature() != lastSignature) requestRepaint();
}
void BpmKeyEditor::mouseMove(const juce::MouseEvent& e)
{ setMouseCursor(regionAtForTest(e.getPosition()) >= 0
                      ? juce::MouseCursor::PointingHandCursor
                      : juce::MouseCursor::NormalCursor); }
void BpmKeyEditor::mouseDown(const juce::MouseEvent& e)
{
    pressedRegion = regionAtForTest(e.getPosition());
    requestRepaint(); // pressed light under the finger
}
void BpmKeyEditor::mouseUp(const juce::MouseEvent& e)
{
    int up = regionAtForTest(e.getPosition());
    if (up == pressedRegion && up > 0) {
        if (up == 7) proc.togglePower();
        else if (up >= 4 && up <= 6) { if (proc.powerOn()) proc.toggleAutoDetect(); }
        else if (up == 3) {
            if (proc.powerOn()) { locked = !locked;
                status = locked ? "Locked - read frozen" : "Unlocked"; }
        }
        else if (up == 2) { if (!locked && proc.powerOn()) tapTempo(); }
        else if (up == 1) {
            if (!locked && proc.powerOn()) {
                if (proc.isLearning()) finishLearn();
                else {
                    proc.retractBrainIfOwn(); // new read: old tempo dies
                    proc.startLearn();
                    bpmText = "--.-"; keyText = "--"; camelotText = "--";
                    hasRead = false;
                    status = "Listening... play at least 12 seconds, then press LISTEN again";
                }
            }
        }
    }
    pressedRegion = -1;
    requestRepaint();
}
void BpmKeyEditor::mouseWheelMove(const juce::MouseEvent& e,
                                  const juce::MouseWheelDetails& wheel)
{
    int r = regionAtForTest(e.getPosition());
    if (r >= 4 && r <= 6 && wheel.deltaY != 0.0f && proc.powerOn())
    { proc.toggleAutoDetect(); pressedRegion = r; requestRepaint(); }
}
void BpmKeyEditor::tapTempo() {
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (!tapTimesMs.isEmpty() && now - tapTimesMs.getLast() > 2000.0)
        tapTimesMs.clearQuick();
    tapTimesMs.add(now);
    if (tapTimesMs.size() > 8) tapTimesMs.remove(0);
    if (tapTimesMs.size() >= 2) {
        const double span = tapTimesMs.getLast() - tapTimesMs.getFirst();
        tapBpm = 60000.0 * (tapTimesMs.size() - 1) / span;
        bpmText = juce::String(tapBpm, 1);
        hasRead = true;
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
            if (!tk.valid) {
                bpmText = "--.-"; keyText = "--"; camelotText = "--";
                status = "UNSURE - no clear read, your ear is boss";
            } else {
                bpmText = juce::String((double) tk.displayBpm, 1)
                        + (tk.bpmUnsure ? "?" : "");
                keyText = juce::String(tk.keyName())
                        + (tk.minor ? " MIN" : " MAJ")
                        + (tk.keyUnsure ? "?" : "");
                camelotText = camelotFor(tk.keyRoot, tk.minor);
                hasRead = true;
                status = "Confidence BPM " + juce::String((int) std::lround(tk.bpmConf01 * 100))
                       + "%  Key " + juce::String((int) std::lround(tk.keyConf01 * 100)) + "%";
                proc.publishBrain(tk); // tempo{} + fingerprint to brothers
            }
            requestRepaint();
        });
    });
}
void BpmKeyEditor::paint(juce::Graphics& g) {
    if (scaledFace.isValid()) g.drawImageAt(scaledFace, 0, 0);
    else if (face.isValid())
        g.drawImage(face, getLocalBounds().toFloat(),
                    juce::RectanglePlacement::stretchToFit);
    paintLive(g);
}
void BpmKeyEditor::paintLive(juce::Graphics& g)
{
    const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
    auto R = [&](juce::Rectangle<float> d)
    { return juce::Rectangle<float> { d.getX() * sx, d.getY() * sy,
                                      d.getWidth() * sx, d.getHeight() * sy }; };
    const bool power = proc.powerOn();
    auto coverBox = [&](juce::Rectangle<float> box) {
        // Dark glass matching the pictured display, digit box only.
        juce::ColourGradient grad(juce::Colour(0xff2a1f10), R(box).getTopLeft(),
                                  juce::Colour(0xff0b0805), R(box).getBottomLeft(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(R(box), 10.0f * sx);
    };
    auto text = [&](juce::Rectangle<float> box, const juce::String& t,
                    float px, juce::Colour c) {
        g.setColour(c);
        g.setFont(juce::Font(juce::FontOptions(px * sx, juce::Font::bold)));
        g.drawText(t, R(box).toNearestInt(), juce::Justification::centred, false);
    };
    const auto gold = juce::Colour(0xffffd98a);
    const auto dimGold = juce::Colour(0x66ffd98a);

    // Live readouts covering baked 128.0 / F# MIN / 8B in digit boxes only.
    coverBox({ 462, 284, 192, 66 });
    coverBox({ 688, 284, 200, 66 });
    coverBox({ 702, 350, 172, 30 });
    text({ 462, 284, 192, 66 }, power ? bpmText : "--.-", 62.0f,
         power && hasRead ? gold : dimGold);
    text({ 688, 284, 200, 66 }, power ? keyText : "--", 52.0f,
         power && hasRead ? gold : dimGold);
    text({ 702, 350, 172, 30 },
         (power ? camelotText : juce::String("--")) + " \xe2\x80\xa2 CAMELOT",
         24.0f, power && hasRead ? gold : dimGold);

    // Live meters over pictured INPUT/OUTPUT segment columns.
    auto meter = [&](float x0, float db) {
        juce::Rectangle<float> col { x0, 212, 38, 324 };
        g.setColour(juce::Colour(0xff0a0d08));
        g.fillRoundedRectangle(R(col), 6.0f * sx);
        int segs = power ? meterSegs(db) : 0;
        const int total = 24;
        float segH = col.getHeight() / (float) total;
        for (int i = 0; i < segs; ++i) {
            float frac = (float) (i + 1) / (float) total;
            g.setColour(frac > 0.92f ? juce::Colour(0xffff3b1f)
                      : frac > 0.78f ? juce::Colour(0xffffff3c)
                                     : juce::Colour(0xff39ff4d));
            juce::Rectangle<float> seg { col.getX() + 3, col.getBottom() - segH * (i + 1) + 1.5f,
                                         col.getWidth() - 6, segH - 3.0f };
            g.fillRoundedRectangle(R(seg), 2.0f * sx);
        }
    };
    meter(328.0f, meterDbIn);
    meter(956.0f, meterDbOut);

    // Live waveform in its pictured box.
    {
        juce::Rectangle<float> box { 446, 456, 438, 72 };
        coverBox(box);
        if (power) {
            int head = proc.waveHead.load();
            const int bins = BpmKeyProcessor::waveBins;
            float bw = box.getWidth() / (float) bins;
            g.setColour(juce::Colour(0xd9e8b45a));
            for (int i = 0; i < bins; ++i) {
                float pk = proc.wavePeak[(head - bins + i + bins * 1024) % bins].load();
                float h = pk <= 0.001f ? 0.0f : juce::jmax(2.0f, juce::jlimit(0.0f, 1.0f, pk) * (box.getHeight() - 8.0f));
                juce::Rectangle<float> bar { box.getX() + i * bw + 0.5f,
                                             box.getCentreY() - h / 2.0f, bw - 1.0f, h };
                g.fillRect(R(bar));
            }
        }
    }

    // Pictured control state lights.
    auto pillGlow = [&](juce::Rectangle<float> pill, juce::Colour c, float w) {
        g.setColour(c);
        g.drawRoundedRectangle(R(pill), pill.getHeight() * 0.5f * sy, w * sx);
    };
    const juce::Rectangle<float> listenPill { 355, 618, 120, 40 },
        tapPill { 580, 618, 160, 40 }, lockPill { 840, 618, 140, 40 };
    if (proc.isLearning()) {
        bool blink = ((timerTicks / 4) % 2) == 0;
        pillGlow(listenPill, blink ? juce::Colour(0xffffb347)
                                   : juce::Colour(0x66ffb347), 3.0f);
        g.setColour(blink ? juce::Colour(0xffffd27a) : juce::Colour(0xff7a4d12));
        g.fillEllipse(R({ 368, 630, 16, 16 }));
    } else if (!power) {
        g.setColour(juce::Colour(0x99000000));
        g.fillRoundedRectangle(R(listenPill), 20.0f * sy);
    }
    if (pressedRegion == 1) pillGlow(listenPill, juce::Colour(0xffffe6a3), 4.0f);
    if (pressedRegion == 2) pillGlow(tapPill, juce::Colour(0xffffe6a3), 4.0f);
    if (!power) {
        g.setColour(juce::Colour(0x99000000));
        g.fillRoundedRectangle(R(tapPill), 20.0f * sy);
        g.fillRoundedRectangle(R(lockPill), 20.0f * sy);
    } else if (locked) {
        g.setColour(juce::Colour(0x5539ff4d));
        g.fillRoundedRectangle(R(lockPill), 20.0f * sy);
        pillGlow(lockPill, juce::Colour(0xff39ff4d), 3.5f);
        text(lockPill, "LOCK", 24.0f, juce::Colour(0xffeaffea));
    } else {
        // Baked green = locked look; dim it when unlocked.
        g.setColour(juce::Colour(0xb3000000));
        g.fillRoundedRectangle(R(lockPill), 20.0f * sy);
        text(lockPill, "LOCK", 24.0f, dimGold);
    }
    if (pressedRegion == 3) pillGlow(lockPill, juce::Colour(0xffffffff), 4.0f);

    // Auto Detect pictured box: OFF reads Manual in the same box.
    if (!proc.autoDetectOn() || !power) {
        juce::Rectangle<float> box { 1012, 50, 150, 34 };
        g.setColour(juce::Colour(0xff100d08));
        g.fillRoundedRectangle(R(box), 6.0f * sx);
        text({ 1012, 50, 120, 34 }, power ? "Manual" : "Auto Detect",
             20.0f, power ? gold : dimGold);
    }
    if (pressedRegion >= 4 && pressedRegion <= 6)
        pillGlow({ 1008, 48, 226, 38 }, juce::Colour(0xffffe6a3), 3.0f);

    // Power pictured icon.
    if (power) {
        g.setColour(juce::Colour(0xccffd98a));
        g.drawEllipse(R({ 1246, 47, 40, 40 }), 3.0f * sx);
    } else {
        g.setColour(juce::Colour(0xc2000000));
        g.fillEllipse(R({ 1244, 45, 44, 44 }));
        text({ 1244, 45, 44, 44 }, "I", 22.0f, dimGold);
    }
    if (pressedRegion == 7) {
        g.setColour(juce::Colour(0xffffe6a3));
        g.drawEllipse(R({ 1242, 43, 48, 48 }), 4.0f * sx);
    }
}
