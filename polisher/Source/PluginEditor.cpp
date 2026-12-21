#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// Geometry measured off Gutta's art (1311x736): knob centre
// (655,268), his red pointer at top, gold tick ring, meters
// x322..364 / 944..986, GAIN box (462,502,386,68), LEARN/ZERO/
// A/B pills y616..665, preset (1000,52), power (1255,68).
// HIS PIXELS ONLY in paint().
namespace {
constexpr float kDW = 1311.0f, kCx = 655.0f, kCy = 268.0f;
const juce::Rectangle<float> kMeterIn{322.0f, 204.0f, 42.0f, 338.0f},
                             kMeterOut{944.0f, 204.0f, 42.0f, 338.0f};
const juce::Rectangle<float> kGain{462.0f, 502.0f, 386.0f, 68.0f};
const juce::Rectangle<float> kLearn{340.0f, 618.0f, 135.0f, 45.0f},
                             kZero{590.0f, 618.0f, 135.0f, 45.0f};
const juce::Rectangle<float> kA{836.0f, 616.0f, 62.0f, 49.0f},
                             kB{898.0f, 616.0f, 74.0f, 49.0f};
const juce::Rectangle<float> kPreset{1000.0f, 52.0f, 170.0f, 34.0f};
const juce::Rectangle<float> kPrev{1170.0f, 52.0f, 25.0f, 34.0f},
                             kNext{1195.0f, 52.0f, 25.0f, 34.0f};
const juce::Point<float> kPower{1255.0f, 68.0f};
float angDiff(float a, float b)
{ return std::fmod(a - b + 540.0f, 360.0f) - 180.0f; }
float proAngle(float pro) // PRO 0..100 across his tick ring
{ return -135.0f + juce::jlimit(0.0f, 100.0f, pro) * 2.7f; }
int meterSegs(float db)
{ return std::isfinite(db) ? juce::jlimit(0, 30, juce::roundToInt((db + 48.0f) / 48.0f * 30.0f)) : 0; }
juce::Colour scaleC(juce::Colour c, float r, float g, float b)
{ return juce::Colour((juce::uint8)juce::jmin(255.0f, c.getRed() * r),
                      (juce::uint8)juce::jmin(255.0f, c.getGreen() * g),
                      (juce::uint8)juce::jmin(255.0f, c.getBlue() * b)); }
juce::Colour bright(juce::Colour c) { return scaleC(c, 1.45f, 1.4f, 1.25f); }
juce::Colour dim(juce::Colour c) { return scaleC(c, 0.22f, 0.22f, 0.22f); }
// Tight pretty red glow: his own pixels pushed red, no wide blur.
juce::Colour redGlow(juce::Colour c)
{ return juce::Colour((juce::uint8)juce::jmin(255.0f, c.getRed() * 1.7f + 60.0f),
                      (juce::uint8)juce::jmin(255.0f, c.getGreen() * 0.75f + 12.0f),
                      (juce::uint8)juce::jmin(255.0f, c.getBlue() * 0.6f + 8.0f)); }
int learnStateOf(ProMicProcessor& p) { return p.learnState.load(); }
bool sideBOf(ProMicProcessor& p)
{ return p.apvts.getRawParameterValue("ab")->load() > 0.5f; }
} // namespace

ProMicEditor::ProMicEditor(ProMicProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    setOpaque(true);
    face = juce::ImageCache::getFromMemory(BinaryData::FaceArt_jpg,
                                           BinaryData::FaceArt_jpgSize)
               .convertedToFormat(juce::Image::ARGB);
    if (!face.isValid() || face.getWidth() != 1311 || face.getHeight() != 736)
        face = juce::Image(juce::Image::ARGB, 1311, 736, true); // BinaryData guard (release-safe)
    // Image prep ONCE (glitch/CPU: paint is blits/clips/text only).
    cleanFace = face; cleanFace.duplicateIfShared();
    auto px = [&](juce::Image& img, int x, int y) {
        return img.getPixelAt(juce::jlimit(0, 1310, x), juce::jlimit(0, 735, y));
    };
    // Erase his baked pointer (top) blending his knob pixels at the
    // sector edges, same radius: no remnant, no double pointer.
    for (int y = 123; y < 215; ++y)
        for (int x = 615; x < 695; ++x) {
            float dx = x - kCx, dy = y - kCy;
            float r = std::sqrt(dx * dx + dy * dy);
            if (r < 60.0f || r > 140.0f) continue;
            float ang = juce::radiansToDegrees(std::atan2(dx, -dy));
            if (std::abs(ang) >= (r < 105.0f ? 9.0f : 6.0f)) continue;
            auto sample = [&](float deg) {
                float a = juce::degreesToRadians(deg);
                return px(face, (int)std::round(kCx + r * std::sin(a)),
                          (int)std::round(kCy - r * std::cos(a)));
            };
            float t = juce::jlimit(0.0f, 1.0f, (ang + 14.0f) / 28.0f);
            cleanFace.setPixelAt(x, y, sample(-14.0f).interpolatedWith(sample(14.0f), t));
        }
    // Erase baked gain digits with his GAIN-box pixels (vertical blend).
    for (int y = 507; y < 560; ++y) {
        auto left = px(face, 530, y), right = px(face, 795, y);
        for (int x = 535; x < 790; ++x)
            cleanFace.setPixelAt(x, y, left.interpolatedWith(right, (float)(x - 530) / 265.0f));
    }
    // Dim pictured meters + B green + LEARN dot in the clean face;
    // bright sprites reveal them live. A stays his dark pill.
    auto dimRect = [&](juce::Rectangle<float> r, float f = 0.22f) {
        for (int y = (int)r.getY(); y < (int)r.getBottom(); ++y)
            for (int x = (int)r.getX(); x < (int)r.getRight(); ++x)
                cleanFace.setPixelAt(x, y, scaleC(px(face, x, y), f, f, f));
    };
    dimRect(kMeterIn, 0.10f); dimRect(kMeterOut, 0.10f); dimRect(kB);
    for (int y = 632; y < 652; ++y)
        for (int x = 352; x < 375; ++x)
            cleanFace.setPixelAt(x, y, dim(px(face, x, y)));
    // Sprites: only his pixels, transformed in place.
    auto sprite = [&](juce::Rectangle<float> r, auto fn) {
        juce::Image img(juce::Image::ARGB, 1311, 736, true);
        for (int y = (int)r.getY(); y < (int)r.getBottom(); ++y)
            for (int x = (int)r.getX(); x < (int)r.getRight(); ++x)
                img.setPixelAt(x, y, fn(px(face, x, y), x, y));
        return img;
    };
    meterInImg = sprite(kMeterIn, [](juce::Colour c, int, int) { return bright(c); });
    meterOutImg = sprite(kMeterOut, [](juce::Colour c, int, int) { return bright(c); });
    // Button sprites masked to his pictured pill shape (no square corners).
    auto pill = [&](juce::Rectangle<float> r, auto fn) {
        return sprite(r, [&](juce::Colour c, int x, int y) {
            float cx = juce::jlimit(r.getX() + r.getHeight() / 2.0f,
                                    r.getRight() - r.getHeight() / 2.0f, (float)x);
            float dx = x - cx, dy = y - r.getCentreY();
            float d = std::sqrt(dx * dx + dy * dy);
            if (d > r.getHeight() / 2.0f) return juce::Colours::transparentBlack;
            return fn(c);
        });
    };
    bBrightImg = pill(kB, [](juce::Colour c) { return bright(c); });
    aRedImg = pill(kA, [](juce::Colour c) { return redGlow(c); });
    learnImg = pill(kLearn, [](juce::Colour c) { return bright(c); });
    zeroImg = pill(kZero, [](juce::Colour c) { return redGlow(c); });
    presetImg = sprite(kPreset, [](juce::Colour c, int, int) { return bright(c); });
    powerDimImg = sprite({1229.0f, 42.0f, 52.0f, 52.0f},
        [](juce::Colour c, int x, int y) {
            float dx = x - 1255.0f, dy = y - 68.0f;
            if (dx * dx + dy * dy > 26.0f * 26.0f)
                return juce::Colours::transparentBlack;
            return dim(c);
        });
    // His pointer sprite (orange tick pixels) + his tick-ring sprite.
    pointerImg = juce::Image(juce::Image::ARGB, 360, 360, true);
    tickImg = juce::Image(juce::Image::ARGB, 1311, 736, true);
    for (int y = 90; y < 450; ++y)
        for (int x = 475; x < 840; ++x) {
            float dx = x - kCx, dy = y - kCy;
            float r = std::sqrt(dx * dx + dy * dy);
            float ang = juce::radiansToDegrees(std::atan2(dx, -dy));
            auto c = px(face, x, y);
            // His inner red glass pointer (r73..93 at top).
            bool orange = c.getRed() > 140 && c.getGreen() < 110
                          && (int)c.getRed() - (int)c.getGreen() > 70;
            if (orange && r >= 70.0f && r <= 98.0f && std::abs(ang) < 3.5f)
                pointerImg.setPixelAt(x - 475, y - 90, redGlow(c));
            bool goldTick = c.getRed() > 120 && c.getGreen() > 80 && c.getBlue() < 130;
            if (goldTick && r >= 140.0f && r <= 174.0f && std::abs(ang) <= 140.0f)
                tickImg.setPixelAt(x, y, bright(c));
        }
    setResizable(true, true);
    setResizeLimits(787, 441, 1311, 736);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio(1311.0 / 736.0);
    setSize(1049, 588);
    lastSig = displaySignature();
    startTimerHz(30); // golden-rule loop, repaint-on-change only
}
juce::String ProMicEditor::displaySignature() const {
    juce::String s;
    s << juce::String(pro(), 1) << '|' << juce::String(proc.measuredMakeupDb.load(), 1)
      << '|' << meterSegs(proc.inputPeakDb.load()) << '|' << meterSegs(proc.outputPeakDb.load())
      << '|' << learnStateOf(proc) << '|'
      << juce::String(proc.learnProgress.load(), 2) << '|'
      << (int)sideBOf(proc) << '|' << (int)proc.powerOn() << '|'
      << pressed << '|' << (int)draggingKnob << '|' << (int)showWhy;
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
void ProMicEditor::setSideB(bool b) {
    if (auto* par = proc.apvts.getParameter("ab"))
        par->setValueNotifyingHost(b ? 1.0f : 0.0f);
    repaint();
}
int ProMicEditor::hitAt(juce::Point<float> pos) const {
    auto inD = [&](juce::Rectangle<float> r) { return dr(r).contains(pos); };
    if (pos.getDistanceFrom(dr(kPower.x, kPower.y, 0, 0).getTopLeft())
            <= 23.0f * getWidth() / kDW) return 8;
    if (inD(kPrev)) return 6;
    if (inD(kNext)) return 7;
    if (inD(kPreset)) return 5;
    if (inD(kLearn)) return 1;
    if (inD(kZero)) return 2;
    if (inD(kA)) return 3;
    if (inD(kB)) return 4;
    if (inD(kGain)) return 9;
    if (pos.getDistanceFrom(dr(kCx, kCy, 0, 0).getTopLeft())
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
    switch (pressed) {
        case 0: draggingKnob = true; dragStartY = e.position.y;
                dragStartVal = pro(); break;
        case 1: proc.armLearn(); break;
        case 2: proc.zeroAll(); showWhy = false; break;
        case 3: setSideB(false); break;
        case 4: setSideB(true); break;
        case 5: proc.cyclePreset(0); break;
        case 6: proc.cyclePreset(-1); break;
        case 7: proc.cyclePreset(1); break;
        case 8: proc.togglePower(); break;
        case 9: showWhy = !showWhy; break;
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
    if (hitAt(e.position) == 0) setPro(0.0f);
}
void ProMicEditor::mouseWheelMove(const juce::MouseEvent& e,
                            const juce::MouseWheelDetails& w) {
    if (hitAt(e.position) == 0)
        setPro(pro() + (float)w.deltaY * 10.0f);
}
void ProMicEditor::paint(juce::Graphics& g) {
    const float sx = (float)getWidth() / kDW;
    auto full = getLocalBounds().toFloat();
    g.drawImage(cleanFace, full);
    auto blit = [&](const juce::Image& img) { g.drawImage(img, full); };
    // Meters: his pictured segments revealed bottom-up by level.
    for (int m = 0; m < 2; ++m) {
        auto r = dr(m ? kMeterOut : kMeterIn);
        float frac = meterSegs(m ? proc.outputPeakDb.load() : proc.inputPeakDb.load()) / 30.0f;
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(juce::Rectangle<int>(
            (int)r.getX(), (int)(r.getBottom() - r.getHeight() * frac),
            (int)r.getWidth() + 1, (int)(r.getHeight() * frac) + 1));
        blit(m ? meterOutImg : meterInImg);
    }
    // Tick ring: his gold ticks lit up to the knob value.
    {
        juce::Path pie;
        auto c = dr(kCx, kCy, 0, 0).getTopLeft();
        pie.addPieSegment(c.x - 180.0f * sx, c.y - 180.0f * sx,
                          360.0f * sx, 360.0f * sx,
                          juce::degreesToRadians(-135.0f),
                          juce::degreesToRadians(proAngle(pro())), 0.0f);
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(pie);
        blit(tickImg);
    }
    // His pointer, rotated to the live value. No second pointer.
    {
        auto c = dr(kCx, kCy, 0, 0).getTopLeft();
        auto t = juce::AffineTransform::translation(-180.0f, -178.0f)
                     .rotated(juce::degreesToRadians(proAngle(pro())))
                     .scaled(sx)
                     .translated(c.x, c.y);
        g.drawImageTransformed(pointerImg, t);
    }
    // Pictured buttons lit/dimmed inside their own spots.
    const int ls = learnStateOf(proc);
    if (ls >= 1) { // LEARN progress reveals his bright button L->R
        auto r = dr(kLearn);
        float frac = ls == 3 ? 1.0f
                     : juce::jlimit(0.08f, 1.0f, proc.learnProgress.load());
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(juce::Rectangle<int>(
            (int)r.getX(), (int)r.getY(),
            (int)(r.getWidth() * frac) + 1, (int)r.getHeight() + 1));
        blit(learnImg);
    } else if (pressed == 1) blit(learnImg);
    const bool zeroed = pro() < 0.05f && !sideBOf(proc) && ls == 0;
    if (zeroed || pressed == 2) blit(zeroImg);
    if (!sideBOf(proc)) blit(aRedImg); else blit(bBrightImg);
    if (pressed == 5 || pressed == 6 || pressed == 7) blit(presetImg);
    if (!proc.powerOn()) blit(powerDimImg);
    // Live text ONLY in his big GAIN box: gain, or producer what+why.
    auto r = dr(kGain).reduced(18.0f * sx, 4.0f * sx);
    g.setColour(juce::Colour(0xffffd98a));
    if (showWhy) {
        g.setFont(juce::Font(juce::FontOptions(21.0f * sx).withStyle("Bold")));
        juce::String why = "LEARN reads your voice + room\n"
                           "PRO polishes - presence, air, level\n"
                           "A original - B learned polish";
        g.drawFittedText(why, r.toNearestInt(),
                         juce::Justification::centred, 3);
    } else {
        const float v = proc.measuredMakeupDb.load();
        g.setFont(juce::Font(juce::FontOptions(44.0f * sx).withStyle("Bold")));
        g.drawText((v >= 0 ? "+" : "") + juce::String(v, 1) + " dB",
                   r, juce::Justification::centred, false);
    }
}
