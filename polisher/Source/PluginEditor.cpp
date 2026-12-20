#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Live overlays only (see header). Pictured geometry measured on
// his 1311x736 JPG. Palette gold/red/green/white, no blue.
namespace {
constexpr float kDW = 1311.0f;
const juce::Rectangle<float> kKnobC{655.0f, 268.0f, 0, 0};
const juce::Rectangle<float> kTickCover{648.0f, 148.0f, 14.0f, 44.0f};
const juce::Rectangle<float> kMeterIn{322.0f, 204.0f, 42.0f, 338.0f}, kMeterOut{944.0f, 204.0f, 42.0f, 338.0f};
const juce::Rectangle<float> kGain{462.0f, 502.0f, 386.0f, 68.0f};
const juce::Rectangle<float> kLearn{340.0f, 618.0f, 135.0f, 45.0f}, kZero{590.0f, 618.0f, 135.0f, 45.0f};
const juce::Rectangle<float> kA{836.0f, 616.0f, 62.0f, 49.0f}, kB{898.0f, 616.0f, 74.0f, 49.0f};
const juce::Rectangle<float> kPreset{1000.0f, 52.0f, 170.0f, 34.0f};
const juce::Rectangle<float> kPrev{1170.0f, 52.0f, 25.0f, 34.0f}, kNext{1195.0f, 52.0f, 25.0f, 34.0f};
const juce::Point<float> kPower{1255.0f, 68.0f};
constexpr float kPowerR = 23.0f;
const juce::Point<float> kLearnDot{363.0f, 640.0f};
const juce::Point<float> kZeroDot{611.0f, 640.0f};
juce::Colour gold() { return juce::Colour(0xffffd24a); }
juce::Colour redC() { return juce::Colour(0xffff3b30); }
juce::Colour greenC() { return juce::Colour(0xff37d67a); }
juce::Colour panel() { return juce::Colour(0xff0d0a06); }
int meterSegs(float db) { // -48..0 dB -> 0..24 segments
    return juce::jlimit(0, 24, juce::roundToInt((db + 48.0f) / 48.0f * 24.0f));
}
} // namespace
namespace {
int learnStateOf(ProMicProcessor& p) { return p.learnState.load(); }
float learnProgOf(ProMicProcessor& p) { return p.learnProgress.load(); }
bool sideBOf(ProMicProcessor& p) {
    return p.apvts.getRawParameterValue("ab")->load() > 0.5f;
}
float gainDb(ProMicProcessor& p) { return p.measuredMakeupDb.load(); }
float inDb(ProMicProcessor& p) { return p.inputPeakDb.load(); }
float outDb(ProMicProcessor& p) { return p.outputPeakDb.load(); }
} // namespace

ProMicEditor::ProMicEditor(ProMicProcessor& p) : AudioProcessorEditor(&p), proc(p) {
    setOpaque(true);
    faceImage = juce::ImageCache::getFromMemory(BinaryData::FaceArt_jpg,
                                               BinaryData::FaceArt_jpgSize);
    jassert(faceImage.isValid() && faceImage.getWidth() == 1311
            && faceImage.getHeight() == 736);
    setResizable(true, true);
    setResizeLimits(787, 441, 1311, 736);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio(1311.0 / 736.0);
    setSize(1049, 588);
    lastSig = displaySignature();
    startTimerHz(30); // unconditional: no showing gate
}
juce::String ProMicEditor::displaySignature() const {
    juce::String s;
    s << juce::String(pro(), 1) << '|' << juce::String(gainDb(proc), 1)
      << '|' << meterSegs(inDb(proc)) << '|' << meterSegs(outDb(proc))
      << '|' << learnStateOf(proc) << '|'
      << juce::String(learnProgOf(proc), 2) << '|' << (int)sideBOf(proc)
      << '|' << (int)proc.powerOn() << '|'
      << (int)proc.apvts.getRawParameterValue("preset")->load()
      << '|' << pressed << '|' << (int)draggingKnob;
    return s;
}
void ProMicEditor::timerCallback() {
    ++timerTicks;
    auto sig = displaySignature();
    if (sig != lastSig) { lastSig = sig; ++repaintReqs; repaint(); }
}
void ProMicEditor::setPro(float v) {
    if (auto* par = proc.apvts.getParameter("pro"))
        par->setValueNotifyingHost(par->convertTo0to1(
            juce::jlimit(0.0f, 100.0f, v)));
    repaint();
}
int ProMicEditor::hitAt(juce::Point<float> pos) const {
    auto inD = [&](juce::Rectangle<float> r) { return dr(r).contains(pos); };
    if (pos.getDistanceFrom(dr(kPower.x, kPower.y, 0, 0).getTopLeft())
            <= kPowerR * getWidth() / kDW) return 8;
    if (inD(kPrev)) return 6;
    if (inD(kNext)) return 7;
    if (inD(kPreset)) return 5;
    if (inD(kLearn)) return 1;
    if (inD(kZero)) return 2;
    if (inD(kA)) return 3;
    if (inD(kB)) return 4;
    if (pos.getDistanceFrom(dr(kKnobC).getTopLeft())
            <= 178.0f * getWidth() / kDW) return 0;
    return -1;
}
void ProMicEditor::mouseMove(const juce::MouseEvent& e) {
    setMouseCursor(hitAt(e.position) >= 0
        ? juce::MouseCursor::PointingHandCursor
        : juce::MouseCursor::NormalCursor);
}
void ProMicEditor::mouseDown(const juce::MouseEvent& e) {
    pressed = hitAt(e.position);
    repaint();
    switch (pressed) {
        case 0: draggingKnob = true; dragStartY = e.position.y;
                dragStartVal = pro(); break;
        case 1: proc.armLearn(); break;
        case 2: proc.zeroAll(); break;
        case 3: if (auto* par = proc.apvts.getParameter("ab")) par->setValueNotifyingHost(false ? 1.0f : 0.0f); break;
        case 4: if (auto* par = proc.apvts.getParameter("ab")) par->setValueNotifyingHost(true ? 1.0f : 0.0f); break;
        case 5: proc.cyclePreset(0); break;
        case 6: proc.cyclePreset(-1); break;
        case 7: proc.cyclePreset(1); break;
        case 8: proc.togglePower(); break;
        default: break;
    }
    repaint();
}
void ProMicEditor::mouseDrag(const juce::MouseEvent& e) {
    if (!draggingKnob) return;
    setPro(dragStartVal + (dragStartY - e.position.y) * 100.0f
           / (0.34f * (float)getHeight()));
}
void ProMicEditor::mouseUp(const juce::MouseEvent&) {
    draggingKnob = false; pressed = -1; repaint();
}
void ProMicEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    if (hitAt(e.position) == 0) setPro(0.0f); // knob home; ZERO = all zero
}
void ProMicEditor::mouseWheelMove(const juce::MouseEvent& e,
                            const juce::MouseWheelDetails& w) {
    if (hitAt(e.position) == 0)
        setPro(pro() + (float)w.deltaY * 10.0f);
}
void ProMicEditor::paint(juce::Graphics& g) {
    g.drawImage(faceImage, getLocalBounds().toFloat(),
                juce::RectanglePlacement::stretchToFit);
    const float sx = (float)getWidth() / kDW;
    auto font = [&](float px) {
        return juce::Font(juce::FontOptions(px * sx).withStyle("Bold"));
    };
    auto outline = [&](juce::Rectangle<float> r, juce::Colour c, float rad) {
        g.setColour(c); g.drawRoundedRectangle(dr(r), rad * sx, 3.0f * sx);
    };
    // --- INPUT / OUTPUT meters (pictured columns) ---
    for (int m = 0; m < 2; ++m) {
        auto r = dr(m ? kMeterOut : kMeterIn);
        g.setColour(panel()); g.fillRoundedRectangle(r, 8.0f * sx);
        const int lit = meterSegs(m ? outDb(proc) : inDb(proc));
        const float segH = r.getHeight() / 24.0f;
        for (int i = 0; i < lit; ++i) {
            const float db = -48.0f + (i + 1) * 2.0f;
            g.setColour(db > -6.0f ? redC()
                        : db > -14.0f ? juce::Colour(0xffffc400) : greenC());
            g.fillRect(r.getX() + 4.0f * sx,
                       r.getBottom() - (i + 1) * segH + 1.5f * sx,
                       r.getWidth() - 8.0f * sx, segH - 3.0f * sx);
        }
    }
    // --- knob pointer (pictured tick ring; baked tick covered) ---
    {
        g.setColour(juce::Colour(0xf21a1208));
        g.fillRoundedRectangle(dr(kTickCover), 6.0f * sx);
        auto c = dr(kKnobC).getTopLeft();
        const float ang = juce::degreesToRadians(
            -135.0f + juce::jlimit(0.0f, 100.0f, pro()) / 100.0f * 270.0f);
        juce::Point<float> dir(std::sin(ang), -std::cos(ang));
        g.setColour(redC());
        g.drawLine({c + dir * 136.0f * sx, c + dir * 164.0f * sx},
                   8.0f * sx);
        g.setColour(gold());
        g.fillEllipse(c.x + dir.x * 164.0f * sx - 5.0f * sx,
                      c.y + dir.y * 164.0f * sx - 5.0f * sx,
                      10.0f * sx, 10.0f * sx);
        if (pressed == 0 || draggingKnob) {
            g.setColour(gold().withAlpha(0.9f));
            g.drawEllipse(c.x - 172.0f * sx, c.y - 172.0f * sx,
                          344.0f * sx, 344.0f * sx, 3.0f * sx);
        }
    }
    // --- gain readout (pictured GAIN box) ---
    {
        auto r = dr(kGain);
        g.setColour(panel()); g.fillRoundedRectangle(r, 14.0f * sx);
        const float v = gainDb(proc);
        g.setColour(gold()); g.setFont(font(44));
        g.drawText((v >= 0 ? "+" : "") + juce::String(v, 1) + " dB",
                   r, juce::Justification::centred, false);
    }
    // --- preset name + arrows (pictured box) ---
    {
        auto r = dr(kPreset);
        g.setColour(panel()); g.fillRoundedRectangle(r, 7.0f * sx);
        juce::String name = "Kitchen Vocal";
        if (auto* pc = dynamic_cast<juce::AudioParameterChoice*>(
                proc.apvts.getParameter("preset")))
            name = pc->getCurrentChoiceName();
        g.setColour(gold()); g.setFont(font(19));
        g.drawText(name, r.reduced(10.0f * sx, 0),
                   juce::Justification::centredLeft, false);
        g.drawText("v", r.reduced(8.0f * sx, 0),
                   juce::Justification::centredRight, false);
        if (pressed == 5) outline(kPreset, juce::Colours::white, 7);
        g.setFont(font(20));
        g.setColour(pressed == 6 ? juce::Colours::white : gold());
        g.drawText("<", dr(kPrev), juce::Justification::centred, false);
        g.setColour(pressed == 7 ? juce::Colours::white : gold());
        g.drawText(">", dr(kNext), juce::Justification::centred, false);
        if (pressed == 6) outline(kPrev, juce::Colours::white, 7);
        if (pressed == 7) outline(kNext, juce::Colours::white, 7);
    }
    // --- power (pictured button) ---
    {
        auto c = dr(kPower.x, kPower.y, 0, 0).getTopLeft();
        const float r = kPowerR * sx;
        g.setColour(panel());
        g.fillEllipse(c.x - r - 3.0f * sx, c.y - r - 3.0f * sx,
                      (r + 3.0f * sx) * 2, (r + 3.0f * sx) * 2);
        g.setColour(proc.powerOn() ? greenC() : redC());
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, r * 0.58f, r * 0.58f, 0.0f,
                          juce::degreesToRadians(40.0f),
                          juce::degreesToRadians(320.0f), true);
        g.strokePath(arc, juce::PathStrokeType(3.5f * sx));
        g.drawLine(juce::Line<float>({c.x, c.y - r * 0.72f},
                                     {c.x, c.y - r * 0.08f}),
                   3.5f * sx);
        if (pressed == 8) {
            g.setColour(juce::Colours::white);
            g.drawEllipse(c.x - r, c.y - r, r * 2, r * 2, 3.0f * sx);
        }
    }
    // --- LEARN / ZERO lights + progress (pictured buttons) ---
    {
        const int ls = learnStateOf(proc);
        auto dot = [&](juce::Point<float> dpos, juce::Colour col) {
            auto c = dr(dpos.x, dpos.y, 0, 0).getTopLeft();
            g.setColour(panel());
            g.fillEllipse(c.x - 10.0f * sx, c.y - 10.0f * sx,
                          20.0f * sx, 20.0f * sx);
            g.setColour(col);
            g.fillEllipse(c.x - 6.0f * sx, c.y - 6.0f * sx,
                          12.0f * sx, 12.0f * sx);
        };
        dot(kLearnDot, ls == 3 ? greenC()
                       : ls >= 1 ? juce::Colour(0xffffc400)
                                 : juce::Colour(0xff6b5518));
        if (ls == 1 || ls == 2) { // progress line inside LEARN button
            auto r = dr(kLearn);
            g.setColour(gold());
            g.fillRect(r.getX() + 14.0f * sx, r.getBottom() - 7.0f * sx,
                       (r.getWidth() - 28.0f * sx)
                           * juce::jlimit(0.0f, 1.0f, learnProgOf(proc)),
                       3.5f * sx);
        }
        const bool zeroed = pro() < 0.05f && !sideBOf(proc) && ls == 0;
        dot(kZeroDot, zeroed ? redC() : juce::Colour(0xff555555));
        if (pressed == 1) outline(kLearn, juce::Colours::white, 22);
        else if (ls >= 1) outline(kLearn, ls == 3 ? greenC() : gold(), 22);
        if (pressed == 2) outline(kZero, juce::Colours::white, 22);
    }
    // --- A / B lights (pictured COMPARE; A red, B green) ---
    for (int b = 0; b < 2; ++b) {
        auto r = dr(b ? kB : kA).reduced(2.0f * sx);
        const bool active = sideBOf(proc) == (b == 1);
        g.setColour(active ? (b ? greenC() : redC()) : panel());
        g.fillRoundedRectangle(r, 20.0f * sx);
        g.setColour(active ? (b ? juce::Colours::black
                                : juce::Colours::white)
                           : juce::Colour(0xff9a8a68));
        g.setFont(font(24));
        g.drawText(b ? "B" : "A", r, juce::Justification::centred, false);
        if (pressed == 3 + b)
            outline(b ? kB : kA, juce::Colours::white, 22);
    }
}
