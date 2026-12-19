#include "PluginEditor.h"
#include "FaceplateData1.h"
#include "FaceplateData2.h"
#include "FaceplateData3.h"
#include "FaceplateData4.h"
#include "KnobWholeData.h"
#include "KnobCleanData.h"
#include <cmath>

// All coordinates are fractions of the pasted faceplate image
// (1968x1104 crop of Gutta's approved picture), measured on the picture
// itself so live controls sit exactly on the design's own controls.
namespace face {
constexpr float knobCx = 984.0f / 1968.0f;            // PRO knob centre
constexpr float knobCy = 438.0f / 1104.0f;            // true centre on picture
constexpr float discR  = 208.0f / 1968.0f;            // whole-knob radius / width
constexpr float cleanR = 226.0f / 1968.0f;            // clean-patch radius / width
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
// Readout gain in the picture's own readout: +6.0 dB at PRO 65,
// +0.0 at ZERO, +12.0 at full PRO.
static float proToGainDb(float pro) {
    return pro <= 65.0f ? pro / 65.0f * 6.0f
                        : 6.0f + (pro - 65.0f) / 35.0f * 6.0f;
}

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
    knobWhole = loadPngBase64(BinaryData::knobwholePart1);
    knobClean = loadPngBase64(BinaryData::knobcleanPart1);

    knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob.setRotaryParameters(juce::degreesToRadians(-135.0f),
                             juce::degreesToRadians(135.0f), true);
    knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    knob.setAlpha(0.0f); // invisible: the picture's knob is the knob
    knob.setMouseDragSensitivity(180);
    addAndMakeVisible(knob);
    knobAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts, "pro", knob);
    knob.onValueChange = [this] { repaint(); };

    auto invisible = [this](juce::TextButton& b, std::function<void()> fn) {
        b.setAlpha(0.0f); // invisible hit area over the picture's button
        b.setWantsKeyboardFocus(false);
        b.onClick = std::move(fn);
        addAndMakeVisible(b);
    };
    invisible(learnBtn, [this] { proc.armLearn(); repaint(); });
    invisible(zeroBtn,  [this] { proc.zeroAll(); repaint(); });
    auto setAB = [this](bool bSide) {
        if (auto* par = proc.apvts.getParameter("ab"))
            par->setValueNotifyingHost(bSide ? 1.0f : 0.0f);
        repaint();
    };
    invisible(aBtn, [setAB] { setAB(false); });
    invisible(bBtn, [setAB] { setAB(true); });

    setResizable(true, true);
    if (auto* c = getConstrainer()) {
        c->setFixedAspectRatio(1968.0 / 1104.0); // the picture's own shape
        c->setSizeLimits(760, 426, 1280, 718);
    }
    setSize(980, 550);
    startTimerHz(30);
}

ProMicEditor::~ProMicEditor() { stopTimer(); }

juce::Rectangle<float> ProMicEditor::rel(float x, float y, float w, float h) const {
    return {x * (float) getWidth(), y * (float) getHeight(),
            w * (float) getWidth(), h * (float) getHeight()};
}

void ProMicEditor::resized() {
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

void ProMicEditor::timerCallback() {
    inDispDb  = std::max(proc.inputPeakDb.load(),  inDispDb - 1.2f);
    outDispDb = std::max(proc.outputPeakDb.load(), outDispDb - 1.2f);
    repaint();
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
    g.fillAll(juce::Colours::black);
    // The approved picture itself, pasted in whole. Nothing redrawn.
    g.drawImage(faceplate, getLocalBounds().toFloat(),
                juce::RectanglePlacement::stretchToFit);

    float pro = proc.apvts.getRawParameterValue("pro")->load();
    bool bSide = proc.apvts.getRawParameterValue("ab")->load() > 0.5f;
    int learn = proc.learnState.load();

    // Live knob: clean patch erases the knob printed in the picture, then
    // the picture's WHOLE knob (knurled ring + gold ring + disc + pointer,
    // one piece) rotates on its true centre. No static knob underneath,
    // so it stays whole at every value (ZERO spin included).
    {
        float cx = face::knobCx * (float) getWidth();
        float cy = face::knobCy * (float) getHeight();
        float cr = face::cleanR * (float) getWidth();
        g.drawImage(knobClean, juce::Rectangle<float>(cx - cr, cy - cr, 2 * cr, 2 * cr),
                    juce::RectanglePlacement::stretchToFit);
        float r  = face::discR * (float) getWidth();
        juce::Graphics::ScopedSaveState save(g);
        g.addTransform(juce::AffineTransform::rotation(proToAngleRad(pro), cx, cy));
        g.drawImage(knobWhole, juce::Rectangle<float>(cx - r, cy - r, 2 * r, 2 * r),
                    juce::RectanglePlacement::stretchToFit);
    }

    // Polisher inside the big knob: connected neon cursive, dim at zero,
    // fills letter-by-letter with LEARN progress, full neon when learned.
    {
        float cx = face::knobCx * (float) getWidth();
        float cy = face::knobCy * (float) getHeight();
        float r  = face::discR * (float) getWidth();
        { // no long red pointer: mask it, leave only a short outer tick
            float a = proToAngleRad(pro) - juce::MathConstants<float>::halfPi;
            g.setColour(juce::Colour(0xff141518));
            g.drawLine(cx, cy, cx + std::cos(a) * r * 0.99f, cy + std::sin(a) * r * 0.99f, r * 0.045f);
            g.setColour(juce::Colour(0xffe01e2b));
            g.drawLine(cx + std::cos(a) * r * 0.97f, cy + std::sin(a) * r * 0.97f,
                       cx + std::cos(a) * r * 1.09f, cy + std::sin(a) * r * 1.09f, r * 0.03f);
        }
        float prog = learn == 3 ? 1.0f : proc.learnProgress.load();
        if (learn == 0) prog = 0.0f;
        const char* word = "Polisher";
        auto font = juce::Font(juce::FontOptions(r * 0.35f).withStyle("Bold Italic"));
        g.setFont(font);
        float totalW = juce::GlyphArrangement::getStringWidth(font, word) * 0.92f + r * 0.028f;
        float x = cx - totalW * 0.5f + r * 0.045f; // centred: P and R equal from circle edges
        float y = cy + r * 0.30f; // lower, below pointer, not middle
        for (int i = 0; i < 8; ++i) {
            juce::String ch = juce::String::charToString(word[i]);
            float w = juce::GlyphArrangement::getStringWidth(font, ch) * 0.92f; // letters touch closer
            float lit = juce::jlimit(0.0f, 1.0f, prog * 8.0f - float(i));
            // colour journey: dim red -> orange -> gold -> green when ready
            auto col = juce::Colour(0xff3a2226)
                .interpolatedWith(juce::Colour(0xffe01e2b), lit)
                .interpolatedWith(juce::Colour(0xfff2b33d), lit * prog * 0.55f)
                .interpolatedWith(juce::Colour(0xff2ee66b), prog >= 1.0f ? lit : 0.0f);
            if (lit > 0.0f) { // neon glow
                g.setColour(col.withAlpha(0.35f * lit));
                for (auto off : { -2.0f, 2.0f })
                    g.drawText(ch, juce::Rectangle<float>(x + off, y, w + 4, r * 0.36f),
                               juce::Justification::centredLeft);
            }
            g.setColour(col);
            g.drawText(ch, juce::Rectangle<float>(x, y, w + 4, r * 0.36f),
                       juce::Justification::centredLeft);
            x += w + (i >= 5 ? r * 0.014f : 0.0f); // ER a little more room right
        }
    }

    // Live meters inside the picture's meter housings.
    drawMeter(g, rel(face::inMeterX,  face::meterY, face::meterW, face::meterH), inDispDb);
    drawMeter(g, rel(face::outMeterX, face::meterY, face::meterW, face::meterH), outDispDb);

    // Live readout value inside the picture's readout box (GAIN label kept).
    {
        auto r = rel(face::readX, face::readY, face::readW, face::readH);
        juce::ColourGradient grad(juce::Colour(0xff060606), r.getX(), r.getY(),
                                  juce::Colour(0xff160708), r.getX(), r.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(r, r.getHeight() * 0.18f);
        g.setColour(juce::Colour(0xfff5ead6));
        auto main = juce::String::formatted("%+.1f", proToGainDb(pro));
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
    {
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
    if (bSide) {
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
        juce::ColourGradient red(juce::Colour(0xffc01420), bHalf.getX(), bHalf.getY(),
                                 juce::Colour(0xff6d0a12), bHalf.getX(), bHalf.getBottom(), false);
        g.setGradientFill(red);
        g.fillPath(bPath);
        g.setFont(juce::Font(juce::FontOptions(ab.getHeight() * 0.42f)));
        g.setColour(juce::Colour(0xffd8c9a8));
        g.drawText("A", aHalf, juce::Justification::centred);
        g.setColour(juce::Colours::white);
        g.drawText("B", bHalf, juce::Justification::centred);
    }

    // Press feedback on the picture's buttons (only while touched).
    for (auto* b : {&learnBtn, &zeroBtn, &aBtn, &bBtn}) {
        if (b->isMouseOverOrDragging() || b->isMouseButtonDown()) {
            g.setColour(juce::Colours::white.withAlpha(b->isMouseButtonDown() ? 0.14f : 0.06f));
            auto r = b->getBounds().toFloat();
            g.fillRoundedRectangle(r, r.getHeight() * 0.5f);
        }
    }
}
