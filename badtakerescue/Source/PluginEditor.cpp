#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Live-overlay fix (2026-12-20): his JPG drawn first, byte-identical
// file; overlays only where the picture already shows the control:
// knob pointers + numbers, preset name, A/B, 48.0kHz/READY status,
// lifesaver LEARN ring, BEFORE/AFTER waveforms, pressed highlights.
// NOTE: no stem (VOCAL/BEAT) buttons pictured vs frozen stem layout
// — stem logic/params untouched, just no pictured hit area here.
static const char* knobIds[4] = {"clean", "debox", "clear", "level"};
static const float knobCx[4] = {256.0f, 486.0f, 794.0f, 1024.0f};
static constexpr float knobCy = 290.0f;
namespace {
juce::Colour gold()  { return juce::Colour(0xffd8b878); }
juce::Colour red()   { return juce::Colour(0xffff3b30); }
juce::Colour panel() { return juce::Colour(0xff141414); }
} // namespace
BadTakeRescueEditor::BadTakeRescueEditor(BadTakeRescueProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    face = juce::ImageCache::getFromMemory(BinaryData::facecanonicalgutta_jpg,
                                           BinaryData::facecanonicalgutta_jpgSize);
    setOpaque(true);
    setResizable(true, true);
    setResizeLimits(768, 476, 1280, 793);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(1280.0 / 793.0);
    setSize(1024, 634);
    lastSig = displaySignature();
    startTimerHz(30);
}
juce::String BadTakeRescueEditor::displaySignature() const {
    juce::String s;
    for (auto* id : knobIds) s << juce::String(getParam(id), 2) << '|';
    s << (int)getParam("preset") << '|' << (int)getParam("sideB") << '|'
      << proc.learnState.load() << '|'
      << juce::String(proc.learnProgress.load(), 3) << '|'
      << juce::String(proc.stemProgressUi.load(), 3) << '|'
      << proc.stemStateUi.load() << '|' << pressed << '|' << dragKnob << '|'
      << juce::String(proc.getSampleRate(), 0) << '|'
      << proc.wavePos.load() << '|'
      << juce::String(proc.inLevel.load(), 3) << '|'
      << juce::String(proc.outLevel.load(), 3);
    return s;
}
void BadTakeRescueEditor::timerCallback() {
    ++timerTicks;
    auto sig = displaySignature();
    if (sig != lastSig) { lastSig = sig; ++repaintReqs; repaint(); }
}
void BadTakeRescueEditor::paint(juce::Graphics& g) {
    g.drawImage(face, getLocalBounds().toFloat());
    const float sx = (float)getWidth() / 1280.0f;
    auto font = [&](float px, bool bold) {
        return juce::Font(juce::FontOptions(px * sx)
                              .withStyle(bold ? "Bold" : "Regular"));
    };
    // --- preset name (pictured preset box) ---
    {
        auto r = dr(224, 122, 378, 46);
        g.setColour(juce::Colour(0xff1a1408));
        g.fillRoundedRectangle(r, 8.0f * sx);
        if (pressed == 7) { g.setColour(red().withAlpha(0.85f));
                            g.drawRoundedRectangle(r, 8.0f * sx, 3.0f * sx); }
        g.setColour(gold()); g.setFont(font(30, true));
        g.drawText(BadTakeRescueProcessor::presetNames((int)getParam("preset")),
                   r, juce::Justification::centred, false);
    }
    // --- A / B lights (pictured buttons) ---
    for (int b = 0; b < 2; ++b) {
        auto r = dr(b ? 748 : 656, 119, 82, 52);
        const bool active = (getParam("sideB") > 0.5f) == (b == 1);
        g.setColour(active ? red() : juce::Colour(0xff8a7648));
        g.fillRoundedRectangle(r, 10.0f * sx);
        if (pressed == 5 + b) { g.setColour(juce::Colours::white);
                                g.drawRoundedRectangle(r, 10.0f * sx, 3.0f * sx); }
        g.setColour(active ? juce::Colours::white : juce::Colour(0xff241c0c));
        g.setFont(font(30, true));
        g.drawText(b ? "B" : "A", r, juce::Justification::centred, false);
    }
    // --- sample rate / status (pictured top-right) ---
    {
        auto r = dr(955, 118, 297, 36);
        g.setColour(panel()); g.fillRect(r);
        const int ls = proc.learnState.load();
        juce::String status = ls == 1 ? "LEARNING " + juce::String(
                                          juce::roundToInt(proc.learnProgress.load() * 100.0f)) + "%"
                              : ls == 2 ? "LEARNED" : "READY";
        const double sr = proc.getSampleRate();
        g.setColour(gold()); g.setFont(font(22, false));
        g.drawText((sr > 0 ? juce::String(sr / 1000.0, 1) + " kHz  " : juce::String())
                       + status,
                   r, juce::Justification::centredRight, false);
    }
    // --- knob pointers + live numbers (pictured knobs/numbers) ---
    for (int i = 0; i < 4; ++i) {
        const float v = juce::jlimit(-5.0f, 5.0f, getParam(knobIds[i]));
        auto c = dr(knobCx[i], knobCy, 0, 0).getTopLeft();
        const float rIn = 50.0f * sx;
        g.setColour(juce::Colour(0xff101010));
        g.fillEllipse(c.x - rIn, c.y - rIn, rIn * 2, rIn * 2);
        const float ang = juce::degreesToRadians(v / 5.0f * 135.0f);
        juce::Point<float> tip(c.x + std::sin(ang) * 42.0f * sx,
                               c.y - std::cos(ang) * 42.0f * sx);
        g.setColour(red());
        g.drawLine({c, tip}, 6.0f * sx);
        g.setColour(gold());
        g.fillEllipse(c.x - 7.0f * sx, c.y - 7.0f * sx, 14.0f * sx, 14.0f * sx);
        if (dragKnob == i || pressed == i) {
            g.setColour(red().withAlpha(0.9f));
            g.drawEllipse(c.x - 72.0f * sx, c.y - 72.0f * sx,
                          144.0f * sx, 144.0f * sx, 3.0f * sx);
        }
        auto nr = dr(knobCx[i] - 45, 412, 90, 30);
        g.setColour(panel()); g.fillRect(nr);
        g.setColour(gold()); g.setFont(font(28, true));
        g.drawText(juce::String(v, 1), nr, juce::Justification::centred, false);
    }
    // --- LEARN lifesaver progress ring + pressed glow ---
    {
        auto c = dr(640, 422, 0, 0).getTopLeft();
        const int ls = proc.learnState.load();
        if (ls == 1 || ls == 2 || pressed == 4) {
            const float prog = ls == 2 ? 1.0f
                               : juce::jlimit(0.0f, 1.0f, proc.learnProgress.load());
            juce::Path arc;
            arc.addCentredArc(c.x, c.y, 70.0f * sx, 70.0f * sx, 0.0f,
                              -juce::MathConstants<float>::halfPi,
                              -juce::MathConstants<float>::halfPi
                                  + prog * juce::MathConstants<float>::twoPi, true);
            g.setColour(ls == 2 ? juce::Colour(0xff37d67a) : red());
            g.strokePath(arc, juce::PathStrokeType(6.0f * sx));
        }
        if (pressed == 4) {
            g.setColour(juce::Colours::white.withAlpha(0.35f));
            g.fillEllipse(c.x - 62.0f * sx, c.y - 62.0f * sx,
                          124.0f * sx, 124.0f * sx);
        }
    }
    // --- live BEFORE / AFTER waveforms (pictured displays) ---
    for (int w = 0; w < 2; ++w) {
        auto r = dr(w ? 658 : 112, 560, 510, 128);
        g.setColour(w ? juce::Colour(0xff180505) : juce::Colour(0xff06121a));
        g.fillRoundedRectangle(r, 10.0f * sx);
        const auto& wave = w ? proc.waveOut : proc.waveIn;
        const int pos = proc.wavePos.load();
        juce::Path p;
        for (int i = 0; i < 160; ++i) {
            const float a = juce::jlimit(0.0f, 1.0f,
                                         wave[(size_t)((pos + i) % 160)].load());
            const float x = r.getX() + r.getWidth() * (float)i / 159.0f;
            const float half = a * r.getHeight() * 0.46f;
            p.startNewSubPath(x, r.getCentreY() - half);
            p.lineTo(x, r.getCentreY() + half);
        }
        g.setColour(w ? red() : juce::Colour(0xffbfe6ff));
        g.strokePath(p, juce::PathStrokeType(juce::jmax(1.0f, 2.0f * sx)));
        const bool activeSide = (getParam("sideB") > 0.5f) == (w == 1);
        if (activeSide || pressed == 8 + w) {
            g.setColour(activeSide ? red() : juce::Colours::white);
            g.drawRoundedRectangle(r, 10.0f * sx, 3.0f * sx);
        }
    }
}
juce::Rectangle<float> BadTakeRescueEditor::knobBounds(int i) const {
    static const float cx[4] = {0.200f, 0.380f, 0.620f, 0.800f};
    return scaled(cx[i] - 0.066f, 0.262f, 0.132f, 0.210f);
}
int BadTakeRescueEditor::hitAt(juce::Point<float> pos) const {
    auto lb = learnBounds();
    if (pos.getDistanceFrom(lb.getCentre()) <= lb.getWidth() * 0.5f) return 4;
    for (int i = 0; i < 4; ++i) if (knobBounds(i).contains(pos)) return i;
    if (abBounds(false).contains(pos)) return 5;
    if (abBounds(true).contains(pos)) return 6;
    if (waveBounds(false).contains(pos)) return 8;
    if (waveBounds(true).contains(pos)) return 9;
    if (presetBounds().contains(pos)) return 7;
    return -1;
}
void BadTakeRescueEditor::applyPresetPick(int idx) {
    setParam("preset", (float)idx); setParam("presetLocked", 0.0f);
    setParam("sideB", 0.0f); setParam("muteBeat", 0.0f); setParam("muteWords", 0.0f);
    setParam("stemSolo", -1.0f); setParam("stemEngaged", 0.0f);
    for (int k = 0; k < 4; ++k) setParam(knobIds[k], 0.0f);
    proc.engineCombined.cancelLearn(); proc.engineCombined.learnState = 0;
    proc.engine.cancelLearn(); proc.cancelLearnForPreset();
    repaint();
}
void BadTakeRescueEditor::setParam(const char* pid, float v) {
    if (auto* par = proc.apvts.getParameter(pid))
        par->setValueNotifyingHost(par->convertTo0to1(v));
}
void BadTakeRescueEditor::mouseMove(const juce::MouseEvent& e) {
    setMouseCursor(hitAt(e.position) >= 0 ? juce::MouseCursor::PointingHandCursor
                                          : juce::MouseCursor::NormalCursor);
}
void BadTakeRescueEditor::mouseDown(const juce::MouseEvent& e) {
    pressed = hitAt(e.position);
    repaint();
    if (pressed == 4) {
        bool holdLanded = proc.learnState.load() == 2
            && (proc.stemStateUi.load() == 1 || proc.stemStateUi.load() == 4
                || proc.stemStateUi.load() == 5);
        if (!holdLanded) {
            if (proc.learnState.load() != 1) proc.learnProgress.store(0);
            proc.learnState.store(1);
        }
        proc.learnRequest.store(true);
        return;
    }
    if (pressed >= 0 && pressed < 4) {
        dragKnob = pressed; dragStartY = e.position.y;
        dragStartVal = getParam(knobIds[pressed]); return;
    }
    if (pressed == 5 || pressed == 6) {
        setParam("sideB", pressed == 6 ? 1.0f : 0.0f); return;
    }
    if (pressed == 8 || pressed == 9) {
        setParam("sideB", pressed == 9 ? 1.0f : 0.0f); return;
    }
    if (pressed == 7) {
        juce::PopupMenu menu;
        for (int i = 0; i < BadTakeRescueProcessor::numPresets; ++i)
            menu.addItem(i + 1, BadTakeRescueProcessor::presetNames(i),
                         true, (int)getParam("preset") == i);
        juce::Component::SafePointer<BadTakeRescueEditor> self(this);
        menu.showMenuAsync(juce::PopupMenu::Options()
                               .withTargetComponent(this)
                               .withTargetScreenArea(localAreaToGlobal(
                                   presetBounds().toNearestInt())),
            [self](int picked) {
                if (self != nullptr && picked > 0)
                    self->applyPresetPick(picked - 1);
            });
    }
}
void BadTakeRescueEditor::mouseUp(const juce::MouseEvent&) {
    dragKnob = -1; pressed = -1; repaint();
}
void BadTakeRescueEditor::mouseWheelMove(const juce::MouseEvent& e,
                                         const juce::MouseWheelDetails& w) {
    for (int i = 0; i < 4; ++i) if (knobBounds(i).contains(e.position)) {
        setParam(knobIds[i], juce::jlimit(-5.0f, 5.0f,
            getParam(knobIds[i]) + (float)w.deltaY * 2.5f));
        repaint();
        return;
    }
}
void BadTakeRescueEditor::mouseDrag(const juce::MouseEvent& e) {
    if (dragKnob < 0) return;
    // Direct combined-knob write; stem-column routing of the old
    // editor is not reproduced on this artwork face.
    setParam(knobIds[dragKnob],
             juce::jlimit(-5.0f, 5.0f, dragStartVal
                 + (dragStartY - e.position.y) * 10.0f / (0.28f * (float)getHeight())));
    repaint();
}
void BadTakeRescueEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    for (int i = 0; i < 4; ++i)
        if (knobBounds(i).contains(e.position)) setParam(knobIds[i], 0.0f);
    repaint();
}
