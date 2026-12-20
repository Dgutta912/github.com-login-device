#include "PluginEditor.h"
#include "FaceplateData1.h"
#include "FaceplateData2.h"
#include "FaceplateData3.h"
#include "FaceplateData4.h"
#include "PolisherGlowData.h"
#include "PolisherDimData.h"
#include <cmath>

// All coordinates are fractions of the pasted faceplate image
// (1968x1104 crop of Gutta's approved picture), measured on the picture
// itself so live controls sit exactly on the design's own controls.
namespace face {
constexpr float knobCx = 984.0f / 1968.0f;            // PRO knob centre
constexpr float knobCy = 438.0f / 1104.0f;            // true centre on picture
constexpr float discR  = 208.0f / 1968.0f;            // whole-knob radius / width
constexpr float hitR   = 0.1270f;                     // knob hit radius / width
constexpr float inMeterX = 0.2555f, outMeterX = 0.7311f, meterW = 0.0135f;
constexpr float meterY = 0.3220f, meterH = 0.3800f;
constexpr float readX = 0.3567f, readY = 0.6850f, readW = 0.2866f, readH = 0.0850f;
constexpr float learnX = 0.2598f, zeroX = 0.4472f, abX = 0.6362f;
constexpr float btnY = 0.8406f, btnH = 0.0598f;
constexpr float learnW = 0.1033f, zeroW = 0.1057f, abW = 0.1061f;
constexpr float dotX = 0.2769f, dotY = 0.8705f;       // LEARN state dot
} // namespace face

// PRO 0..100 -> pointer angle. The picture shows the pointer straight up
// at the +6.0 dB sweet spot, which is PRO 65 (where LEARN lands), so 65
// maps to 0 degrees, 0 to -135 (the -24 tick), 100 to +135 (the +24 tick).
static float proToAngleRad(float pro) {
    float deg = pro <= 65.0f ? (pro - 65.0f) / 65.0f * 135.0f
                             : (pro - 65.0f) / 35.0f * 135.0f;
    return juce::degreesToRadians(deg);
}
// v1.0.7: readout = MEASURED makeup actually applied (processor
// atomic), never a fixed picture mapping. A/ZERO/fresh read +0.0.

static juce::Image loadPngBase64(const juce::String& encoded) {
    juce::MemoryOutputStream decoded;
    juce::Base64::convertFromBase64(decoded, encoded);
    return juce::ImageFileFormat::loadFrom(decoded.getData(), decoded.getDataSize());
}

ProMicEditor::ProMicEditor(ProMicProcessor& p) : AudioProcessorEditor(&p), proc(p) {
    faceplate = loadPngBase64(juce::String(BinaryData::faceplatePart1)
                              + BinaryData::faceplatePart2
                              + BinaryData::faceplatePart3
                              + BinaryData::faceplatePart4);
    polisherGlow = loadPngBase64(BinaryData::polisherglowPart1);
    polisherDim = loadPngBase64(BinaryData::polisherdimPart1);

    {   // Pre-clip each letter P-o-l-i-s-h-e-r from the neon masks.
        static constexpr int bounds[9] = {854, 932, 968, 998, 1020,
                                          1042, 1068, 1090, 1108};
        for (int i = 0; i < 8; ++i) {
            juce::Rectangle<int> clip(bounds[i] - 840, 0,
                                      bounds[i + 1] - bounds[i], 130);
            polisherGlowLetters[i] = polisherGlow.getClippedImage(clip);
            polisherDimLetters[i] = polisherDim.getClippedImage(clip);
        }
    }

    knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob.setRotaryParameters(juce::degreesToRadians(-135.0f),
                             juce::degreesToRadians(135.0f), true);
    knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    knob.setAlpha(0.0f); // invisible: the picture's knob is the knob
    knob.setMouseDragSensitivity(180);
    addAndMakeVisible(knob);
    knobAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts, "pro", knob);
    knob.onValueChange = [this] {
        lastPro = (float) knob.getValue();
        repaintRect(tickRect());
        repaintRect(readoutRect());
    };

    auto invisible = [this](juce::TextButton& b, std::function<void()> fn) {
        b.setAlpha(0.0f); // invisible hit area over the picture's button
        b.setWantsKeyboardFocus(false);
        b.onClick = std::move(fn);
        addAndMakeVisible(b);
    };
    invisible(learnBtn, [this] { proc.armLearn(); repaintRect(dotRect()); repaintRect(lettersRect()); });
    invisible(zeroBtn,  [this] { proc.zeroAll(); repaintLive(); });
    auto setAB = [this](bool bSide) {
        if (auto* par = proc.apvts.getParameter("ab"))
            par->setValueNotifyingHost(bSide ? 1.0f : 0.0f);
        lastB = bSide; abKnown = true;
        repaintRect(abRect());
    };
    invisible(aBtn, [setAB] { setAB(false); });
    invisible(bBtn, [setAB] { setAB(true); });

    setResizable(true, true);
    if (auto* c = getConstrainer()) {
        c->setFixedAspectRatio(1968.0 / 1104.0); // the picture's own shape
        c->setSizeLimits(760, 426, 1280, 718);
    }
    setOpaque(true); // faceplate covers every pixel
    setSize(980, 550);
    // Do not start the meter timer in the ctor: a host may
    // create the editor hidden (song switch / session restore).
    // visibilityChanged/parentHierarchyChanged start it on show.
    wasShowing = isShowing();
    if (wasShowing)
        startTimerHz(15); // meters ~15Hz; repaint only what changed
}

ProMicEditor::~ProMicEditor() { stopTimer(); }

void ProMicEditor::handleShowingChanged(bool showing) {
    if (showing) {
        wasShowing = true;
        // Force one correct live repaint on (re-)show: hidden
        // automation may have moved PRO/LEARN/A-B meanwhile.
        lastPro = -999.0f; lastProg = -1.0f; lastLearn = -1;
        lastInSegs = lastOutSegs = lastHover = -1; abKnown = false;
        startTimerHz(15);
        ++repaintReqCount; repaint(); // ONE full clean repaint
    } else {
        // Hidden / song switched away: meter timer OFF,
        // zero repaints while hidden. Unconditional: also
        // covers created-hidden editors never shown.
        wasShowing = false;
        stopTimer();
    }
}
void ProMicEditor::visibilityChanged() {
    if (!showingForTest) handleShowingChanged(isShowing());
}
void ProMicEditor::parentHierarchyChanged() {
    if (!showingForTest) handleShowingChanged(isShowing());
}
void ProMicEditor::setEditorShowingForTest(bool showing) {
    showingForTest = showing;
    handleShowingChanged(showing);
}

juce::Rectangle<float> ProMicEditor::rel(float x, float y, float w, float h) const {
    return {x * (float) getWidth(), y * (float) getHeight(),
            w * (float) getWidth(), h * (float) getHeight()};
}

void ProMicEditor::resized() {
    if (faceplate.isValid() && getWidth() > 0 && getHeight() > 0
        && (scaledFace.getWidth() != getWidth() || scaledFace.getHeight() != getHeight()))
        // v1.0.9 lit face: high-quality resample, cached once per
        // size — the middle/neon stays sharp, not blurry/dull.
        scaledFace = faceplate.rescaled(getWidth(), getHeight(),
                                        juce::Graphics::highResamplingQuality);
    float cx = face::knobCx * (float) getWidth();
    float cy = face::knobCy * (float) getHeight();
    float r  = face::hitR * (float) getWidth();
    knob.setBounds(juce::Rectangle<float>(cx - r, cy - r, 2 * r, 2 * r).toNearestInt());
    learnBtn.setBounds(rel(face::learnX, face::btnY, face::learnW, face::btnH).toNearestInt());
    zeroBtn .setBounds(rel(face::zeroX,  face::btnY, face::zeroW,  face::btnH).toNearestInt());
    aBtn.setBounds(rel(face::abX, face::btnY, face::abW * 0.5f, face::btnH).toNearestInt());
    bBtn.setBounds(rel(face::abX + face::abW * 0.5f, face::btnY,
                       face::abW * 0.5f, face::btnH).toNearestInt());
}

juce::Rectangle<float> ProMicEditor::meterRect(bool output) const {
    return rel(output ? face::outMeterX : face::inMeterX,
               face::meterY, face::meterW, face::meterH).expanded(2.0f);
}
juce::Rectangle<float> ProMicEditor::readoutRect() const {
    return rel(face::readX, face::readY, face::readW, face::readH).expanded(2.0f);
}
juce::Rectangle<float> ProMicEditor::lettersRect() const {
    // Letter slices on the picture: x854..1108, y355..485 of 1968x1104.
    return rel(854.0f / 1968.0f, 355.0f / 1104.0f,
               254.0f / 1968.0f, 130.0f / 1104.0f).expanded(3.0f);
}
juce::Rectangle<float> ProMicEditor::tickRect() const {
    float cx = face::knobCx * (float) getWidth();
    float cy = face::knobCy * (float) getHeight();
    float r  = face::discR * (float) getWidth() * 1.13f;
    return {cx - r, cy - r, 2.0f * r, 2.0f * r};
}
juce::Rectangle<float> ProMicEditor::dotRect() const {
    float cx = face::dotX * (float) getWidth();
    float cy = face::dotY * (float) getHeight();
    float r  = 0.0022f * (float) getWidth() * 2.2f + 2.0f;
    return {cx - r, cy - r, 2.0f * r, 2.0f * r};
}
juce::Rectangle<float> ProMicEditor::abRect() const {
    return rel(face::abX, face::btnY, face::abW, face::btnH).expanded(2.0f);
}
void ProMicEditor::repaintRect(juce::Rectangle<float> r) {
    if (!wasShowing)
        return; // single repaint gate: hidden = zero requests
    ++repaintReqCount;
    repaint(r.getSmallestIntegerContainer());
}
void ProMicEditor::repaintLive() {
    repaintRect(meterRect(false)); repaintRect(meterRect(true));
    repaintRect(readoutRect());    repaintRect(lettersRect());
    repaintRect(tickRect());       repaintRect(dotRect());
    repaintRect(abRect());
}
int ProMicEditor::litSegments(float levelDb) const {
    int lit = 0;
    for (int i = 0; i < 40; ++i) {
        float thresh = -48.0f + 48.0f * (float) i / 39.0f;
        if (levelDb >= thresh) ++lit;
    }
    return lit;
}

void ProMicEditor::timerCallback() {
    ++timerTicks;
    if (!isShowing() && !showingForTest) {
        handleShowingChanged(false);
        return;
    }
    // Dirty-rect only: idle/silent = zero repaint requests. Same pixels,
    // same meter fall speed (2.4 dB per 15Hz tick = 1.2 dB per 30Hz tick).
    inDispDb  = std::max(proc.inputPeakDb.load(),  inDispDb - 2.4f);
    outDispDb = std::max(proc.outputPeakDb.load(), outDispDb - 2.4f);
    int inSegs = litSegments(inDispDb), outSegs = litSegments(outDispDb);
    if (inSegs != lastInSegs)   { lastInSegs = inSegs;   repaintRect(meterRect(false)); }
    if (outSegs != lastOutSegs) { lastOutSegs = outSegs; repaintRect(meterRect(true)); }

    float pro = proc.apvts.getRawParameterValue("pro")->load();
    if (std::abs(pro - lastPro) > 0.005f) {
        lastPro = pro;
        repaintRect(tickRect());
        repaintRect(readoutRect());
    }

    proc.servicePendingParams(); // LEARN finish B-green lands same tick
    int learn = proc.learnState.load();
    float prog = learn == 3 ? 1.0f : proc.learnProgress.load();
    if (learn == 0) prog = 0.0f;
    prog = juce::jlimit(0.0f, 1.0f, prog);
    if (learn != lastLearn) {
        lastLearn = learn; lastProg = prog;
        repaintRect(dotRect());
        repaintRect(lettersRect());
        repaintRect(abRect());      // B green with the dot, same tick
        repaintRect(readoutRect()); // measured makeup lands with it
    } else if (std::abs(prog - lastProg) > 0.002f) {
        lastProg = prog;
        repaintRect(lettersRect());
    }

    bool bSide = proc.apvts.getRawParameterValue("ab")->load() > 0.5f;
    if (!abKnown || bSide != lastB) {
        abKnown = true; lastB = bSide;
        repaintRect(abRect());
        repaintRect(readoutRect());
    }
    float readout = proc.measuredMakeupDb.load();
    if (std::abs(readout - lastReadout) > 0.05f) {
        lastReadout = readout;
        repaintRect(readoutRect());
    }

    int hover = 0;
    juce::TextButton* btns[4] = {&learnBtn, &zeroBtn, &aBtn, &bBtn};
    for (int i = 0; i < 4; ++i)
        if (btns[i]->isMouseOverOrDragging() || btns[i]->isMouseButtonDown())
            hover |= (1 << i) | (btns[i]->isMouseButtonDown() ? (16 << i) : 0);
    if (hover != lastHover) {
        for (int i = 0; i < 4; ++i)
            if (((hover ^ lastHover) >> i) & 0x11)
                repaintRect(btns[i]->getBounds().toFloat());
        lastHover = hover;
    }
}

void ProMicEditor::drawMeter(juce::Graphics& g, juce::Rectangle<float> r,
                             float levelDb) const {
    g.setColour(juce::Colour(0xff0a0a0a));
    g.fillRoundedRectangle(r, 2.0f);
    constexpr int segs = 40;
    float segH = r.getHeight() / (float) segs;
    for (int i = 0; i < segs; ++i) {
        float thresh = -48.0f + 48.0f * (float) i / (float) (segs - 1);
        bool lit = levelDb >= thresh;
        juce::Colour c = !lit ? juce::Colour(0xff1d1d1d)
            : thresh > -11.0f  ? juce::Colour(0xffe62e1b)
            : thresh > -19.0f ? juce::Colour(0xfff2c41c)
                              : juce::Colour(0xff37e637);
        g.setColour(c);
        float y = r.getBottom() - (float) (i + 1) * segH;
        g.fillRect(r.getX(), y + segH * 0.18f, r.getWidth(), segH * 0.64f);
    }
}

void ProMicEditor::paint(juce::Graphics& g) {
    if (!wasShowing)
        return; // paint gate: host has us hidden (song switch)
    auto clip = g.getClipBounds().toFloat();
    g.fillAll(juce::Colours::black);
    // The approved picture itself, pasted in whole. Nothing redrawn.
    // Pre-scaled once in resized(): a 1:1 blit of the dirty rect only.
    if (scaledFace.isValid())
        g.drawImageAt(scaledFace, 0, 0);
    else
        g.drawImage(faceplate, getLocalBounds().toFloat(),
                    juce::RectanglePlacement::stretchToFit);

    float pro = proc.apvts.getRawParameterValue("pro")->load();
    bool bSide = proc.apvts.getRawParameterValue("ab")->load() > 0.5f;
    int learn = proc.learnState.load();

    // Approved perfect face pasted exact: Polisher neon baked centred,
    // short red tick at knob edge. Live: letters fill one by one in order
    // P-o-l-i-s-h-e-r like water pouring into a tube, on the same timer as
    // LEARN; full word pretty bright (not too bright) when learned/polished.
    if (clip.intersects(lettersRect()) || clip.intersects(tickRect())) {
        float cx = face::knobCx * (float) getWidth();
        float cy = face::knobCy * (float) getHeight();
        float r  = face::discR * (float) getWidth();
        float prog = learn == 3 ? 1.0f : proc.learnProgress.load();
        if (learn == 0) prog = 0.0f;
        prog = juce::jlimit(0.0f, 1.0f, prog);
        // Letter slices measured on the approved picture (1968x1104);
        // mask images crop x840..1122, y355..485 of that picture.
        static constexpr float bounds[9] = {854, 932, 968, 998, 1020,
                                            1042, 1068, 1090, 1108};
        float sx = (float) getWidth() / 1968.0f;
        float sy = (float) getHeight() / 1104.0f;
        // v1.0.9 lit knob: the pictured disc read faded/washed.
        // Brighten it fresh over the clean faceplate blit (no
        // paint-over accumulation), BEFORE the neon letters so
        // Polisher stays on top: warm radial lift on the disc,
        // lit gold outer ring, red-orange inner ring, top arc
        // highlight. Same face/layout, knob sharp and lit.
        if (clip.intersects(tickRect())) {
            juce::ColourGradient disc(juce::Colours::white.withAlpha(0.20f),
                                      cx - r * 0.35f, cy - r * 0.45f,
                                      juce::Colours::transparentBlack,
                                      cx + r * 0.55f, cy + r * 0.65f, true);
            g.setGradientFill(disc);
            g.fillEllipse(cx - r * 0.86f, cy - r * 0.86f, r * 1.72f, r * 1.72f);
            g.setColour(juce::Colour(0xffe8a83e).withAlpha(0.60f));
            g.drawEllipse(cx - r * 0.99f, cy - r * 0.99f, r * 1.98f, r * 1.98f,
                          r * 0.035f);
            g.setColour(juce::Colour(0xffe64a1e).withAlpha(0.42f));
            g.drawEllipse(cx - r * 0.87f, cy - r * 0.87f, r * 1.74f, r * 1.74f,
                          r * 0.022f);
            juce::Path arc;
            arc.addArc(cx - r * 0.93f, cy - r * 0.93f, r * 1.86f, r * 1.86f,
                       juce::degreesToRadians(-155.0f),
                       juce::degreesToRadians(-25.0f), true);
            g.setColour(juce::Colour(0xffffd9a0).withAlpha(0.55f));
            g.strokePath(arc, juce::PathStrokeType(r * 0.028f,
                         juce::PathStrokeType::curved,
                         juce::PathStrokeType::rounded));
        }
        for (int i = 0; clip.intersects(lettersRect()) && i < 8; ++i) {
            float fill = juce::jlimit(0.0f, 1.0f, prog * 8.0f - (float) i);
            juce::Rectangle<float> dst(bounds[i] * sx, 355.0f * sy,
                                       (bounds[i + 1] - bounds[i]) * sx, 130.0f * sy);
            if (fill < 1.0f) { // unfilled letter stays dim/off
                // v1.0.9: dim at 0.55 (was 0.88) so lit letters pop
                // against the unlit ones — contrast, not dull wash.
                g.setOpacity(0.55f * (1.0f - fill));
                g.drawImage(polisherDimLetters[i], dst,
                            juce::RectanglePlacement::stretchToFit);
            }
            if (fill > 0.0f) { // filled letter glows; full word = polished
                // v1.0.9: full-strength glow (was 0.80 "not too
                // bright" = dull), double-draw kept. Clean paint:
                // faceplate blit above restarts every paint, so
                // nothing accumulates paint-over-paint.
                g.setOpacity(1.0f * fill);
                g.drawImage(polisherGlowLetters[i], dst,
                            juce::RectanglePlacement::stretchToFit);
                g.drawImage(polisherGlowLetters[i], dst,
                            juce::RectanglePlacement::stretchToFit);
            }
        }
        g.setOpacity(1.0f);
        if (clip.intersects(tickRect())) {
        float a = proToAngleRad(pro) - juce::MathConstants<float>::halfPi;
        // Short tick, gap from word, lit red/neon: glow pass + core.
        g.setColour(juce::Colour(0xffff202e).withAlpha(0.45f));
        g.drawLine(cx + std::cos(a) * r * 0.97f, cy + std::sin(a) * r * 0.97f,
                   cx + std::cos(a) * r * 1.09f, cy + std::sin(a) * r * 1.09f, r * 0.060f);
        g.setColour(juce::Colour(0xffff202e));
        g.drawLine(cx + std::cos(a) * r * 0.97f, cy + std::sin(a) * r * 0.97f,
                   cx + std::cos(a) * r * 1.09f, cy + std::sin(a) * r * 1.09f, r * 0.034f);
        }
    }

    // Live meters inside the picture's meter housings.
    if (clip.intersects(meterRect(false)))
        drawMeter(g, rel(face::inMeterX,  face::meterY, face::meterW, face::meterH), inDispDb);
    if (clip.intersects(meterRect(true)))
        drawMeter(g, rel(face::outMeterX, face::meterY, face::meterW, face::meterH), outDispDb);

    // Live readout value inside the picture's readout box (GAIN label kept).
    if (clip.intersects(readoutRect())) {
        auto r = rel(face::readX, face::readY, face::readW, face::readH);
        juce::ColourGradient grad(juce::Colour(0xff060606), r.getX(), r.getY(),
                                  juce::Colour(0xff160708), r.getX(), r.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(r, r.getHeight() * 0.18f);
        g.setColour(juce::Colour(0xfff5ead6));
        auto main = juce::String::formatted("%+.1f", proc.measuredMakeupDb.load());
        g.setFont(juce::Font(juce::FontOptions(r.getHeight() * 0.72f)));
        float mainW = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), main);
        float x = r.getCentreX() - mainW * 0.5f - r.getHeight() * 0.22f;
        g.drawText(main, juce::Rectangle<float>(x, r.getY(), mainW, r.getHeight()),
                   juce::Justification::centredLeft);
        g.setFont(juce::Font(juce::FontOptions(r.getHeight() * 0.36f)));
        g.drawText("dB", juce::Rectangle<float>(x + mainW + r.getHeight() * 0.08f,
                   r.getY() + r.getHeight() * 0.28f, r.getHeight() * 0.6f, r.getHeight() * 0.6f),
                   juce::Justification::centredLeft);
    }

    // LEARN state dot over the picture's dot: red idle (as pictured),
    // orange while armed/learning, green learned.
    if (clip.intersects(dotRect())) {
        float cx = face::dotX * (float) getWidth();
        float cy = face::dotY * (float) getHeight();
        float r  = 0.0022f * (float) getWidth();
        juce::Colour c = learn == 3 ? juce::Colour(0xff37e637)
                       : learn == 0 ? juce::Colour(0xffe62e1b)
                                    : juce::Colour(0xfff28c1c);
        g.setColour(c.withAlpha(0.35f));
        g.fillEllipse(cx - r * 2.2f, cy - r * 2.2f, r * 4.4f, r * 4.4f);
        g.setColour(c);
        g.fillEllipse(cx - r, cy - r, r * 2, r * 2);
    }

    // A/B active side. Picture shows A lit; only overlay when B is active.
    if (bSide && clip.intersects(abRect())) {
        auto ab = rel(face::abX, face::btnY, face::abW, face::btnH).reduced(1.5f);
        auto aHalf = ab.withWidth(ab.getWidth() * 0.5f);
        auto bHalf = ab.withTrimmedLeft(ab.getWidth() * 0.5f);
        float rad = ab.getHeight() * 0.5f;
        juce::Path aPath, bPath;
        aPath.addRoundedRectangle(aHalf.getX(), aHalf.getY(), aHalf.getWidth(),
                                  aHalf.getHeight(), rad, rad, true, false, true, false);
        bPath.addRoundedRectangle(bHalf.getX(), bHalf.getY(), bHalf.getWidth(),
                                  bHalf.getHeight(), rad, rad, false, true, false, true);
        g.setColour(juce::Colour(0xff17181a));
        g.fillPath(aPath);
        juce::ColourGradient green(juce::Colour(0xff37e637), bHalf.getX(), bHalf.getY(),
                                   juce::Colour(0xff1a7a2e), bHalf.getX(), bHalf.getBottom(), false);
        g.setGradientFill(green); // B green, set-wide law (was red)
        g.fillPath(bPath);
        g.setFont(juce::Font(juce::FontOptions(ab.getHeight() * 0.42f)));
        g.setColour(juce::Colour(0xffd8c9a8));
        g.drawText("A", aHalf, juce::Justification::centred);
        g.setColour(juce::Colours::white);
        g.drawText("B", bHalf, juce::Justification::centred);
    }

    // v1.0.9: small version on the face (none before), bottom-right
    // on the black border. Drawn fresh over the faceplate blit each
    // paint (clean surface); dirty-rect clip limits the cost, and
    // no timer repaint is spent on it.
    {
        auto vr = rel(0.795f, 0.942f, 0.070f, 0.040f); // empty strip, clear of picture text
        if (clip.intersects(vr)) {
            g.setColour(juce::Colour(0xfff5ead6).withAlpha(0.92f));
            g.setFont(juce::Font(juce::FontOptions(vr.getHeight() * 0.72f)));
            g.drawText("v1.0.9", vr, juce::Justification::centredRight);
        }
    }

    // Press feedback on the picture's buttons (only while touched).
    for (auto* b : {&learnBtn, &zeroBtn, &aBtn, &bBtn}) {
        if (clip.intersects(b->getBounds().toFloat())
            && (b->isMouseOverOrDragging() || b->isMouseButtonDown())) {
            g.setColour(juce::Colours::white.withAlpha(b->isMouseButtonDown() ? 0.14f : 0.06f));
            auto r = b->getBounds().toFloat();
            g.fillRoundedRectangle(r, r.getHeight() * 0.5f);
        }
    }
}
