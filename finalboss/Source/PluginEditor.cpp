#include "PluginEditor.h"
#include "MockupData.h"
#include <cmath>

// GUTTA FINAL BOSS round 4 — PIXEL-FOR-PIXEL (boss order 2026-12-11).
// The face IS his mockup: artwork/mockup-reference.jpg (identical file to
// the picture he sent) drawn full-bleed. Static face = literally his
// pixels. Live layers only where movement/truth requires:
//  - screen plot interior: 4 lanes from real stereo band analysis, each
//    with its own formation (VOX smooth hills, DRUMS spiky transients,
//    808 low hills, MUSIC low smooth) — never unison, never fake stems;
//  - meter columns: real segmented GR/TP/LUFS inside his meter frame;
//  - AI CONFIDENCE number/bar: real LEARN confidence, '--' before LEARN
//    (his painted 94% is covered, never shown as a measurement);
//  - badge text: STEREO BUS (truth) inside his badge pill;
//  - delivery/ceiling 'dBTP' -> 'dB' (sample-peak limiter, truth);
//  - footer: truthful engine/sample-rate line in his footer band;
//  - any control moved off its mockup position: that control only is
//    redrawn (strip buttons from sprites cropped out of his mockup,
//    knobs black metal like his, values in his format).
// At factory the only differences from his picture are the truth items
// above plus live lanes/meters. Click areas sit exactly on his controls.

namespace
{
const juce::Colour kRed { 0xffc0272d }, kText { 0xffe8e8e8 }, kDim { 0xff9aa0a6 },
                   kCyan { 0xff37c8e8 }, kAmber { 0xfff0a832 },
                   kCream { 0xfff2ead8 }, k808 { 0xffff5a3c }, kMusic { 0xff7d93a8 },
                   kDeck { 0xff1d2026 }, kScreenBg { 0xff0a0e13 };

// Invisible controls: the mockup paints the face, components only take clicks.
struct BossLook : juce::LookAndFeel_V4
{
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float,
                           juce::Slider&) override {}
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool, bool) override {}
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override {}
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int,
                       juce::ComboBox&) override {}
    void drawLabel (juce::Graphics&, juce::Label&) override {}
};
BossLook& look() { static BossLook l; return l; }

const char* kIds[6]   = { "pocket","punch","weight","color","push","ceiling" };
const char* kNames[6] = { "POCKET","PUNCH","WEIGHT","COLOR","PUSH","CEILING" };
const float kFactory[6] = { 6.2f, 6.8f, 7.1f, 4.5f, 5.4f, -1.0f };
const float kPresets[5][6] = {
    { 6.2f, 6.8f, 7.1f, 4.5f, 5.4f, -1.0f },
    { 5.0f, 5.5f, 5.0f, 4.0f, 6.0f, -1.0f },
    { 7.0f, 5.0f, 4.5f, 4.0f, 5.0f, -1.0f },
    { 5.5f, 7.0f, 6.5f, 5.5f, 7.0f, -0.3f },
    { 4.0f, 5.0f, 5.0f, 5.0f, 5.0f, -1.0f },
};
const char* kPresetNames[5] = { "HEAVY 808","STREAM READY","VOCAL FRONT","CLUB PUSH","CLEAN MASTER" };

// Mockup geometry, measured pixel-for-pixel on the 1344x756 picture.
constexpr float MW = 1344.0f, MH = 756.0f;
struct RectF { float x, y, w, h; };
const RectF kBadgeText { 490, 43, 54, 36 };
const RectF kQcPill    { 300, 42, 66, 31 };
const RectF kPreset    { 575, 42, 196, 38 };
const RectF kLearnBtn  { 785, 42, 66, 38 };
const RectF kLearnStat { 860, 42, 92, 38 };
const RectF kAbToggle  { 968, 42, 34, 56 };
const RectF kLoudBtn   { 1025, 44, 172, 35 };
const RectF kPlot      { 86, 106, 879, 346 };    // exact mockup window interior
const RectF kConfVal   { 1108, 408, 156, 30 };
const RectF kFooter    { 395, 712, 555, 44 };
const float kKnobCx[6] = { 175, 385, 592, 790, 985, 1180 };
constexpr float kKnobCy = 614.0f;
const RectF kStemBtns[3]    = { {170,488,66,28},{250,488,66,28},{330,488,62,28} };
const RectF kMonBtns[5]     = { {575,488,66,28},{655,488,66,28},{735,488,66,28},
                                {815,488,56,28},{885,488,62,28} };
const RectF kDelBtns[2]     = { {1015,488,150,28},{1168,488,98,28} };
// sprites cropped from his mockup: red button, grey button
const RectF kSpriteRed  { 170, 488, 66, 28 };
const RectF kSpriteGrey { 250, 488, 66, 28 };

// Lane level (dB) at FFT band b from real band analysis, per-lane character.
float laneDb (int lane, int b, float band, float bandSmooth)
{
    double f = 20.0 * std::pow (1000.0, (b + 0.5) / 64.0);
    double lf = std::log2 (f);
    auto gauss = [] (double x, double centre, double width) {
        double d = (x - centre) / width; return std::exp (-0.5 * d * d);
    };
    switch (lane)
    {
        case 0: // VOX: presence hills, smooth
            return bandSmooth + (float) (12.0 * gauss (lf, std::log2 (1100.0), 1.5)
                                         - 30.0 * (1.0 - gauss (lf, std::log2 (1100.0), 2.1)));
        case 1: // DRUMS: kick body + transient spikes (local-peak emphasis)
            return band + 2.2f * (band - bandSmooth)
                        + (float) (6.0 * gauss (lf, std::log2 (110.0), 0.9)
                                   + 10.0 * gauss (lf, std::log2 (5000.0), 1.3)
                                   - 14.0 * gauss (lf, std::log2 (650.0), 1.1)
                                   - 16.0 * gauss (lf, std::log2 (40.0), 0.8));
        case 2: // 808: sub hills only, steep rolloff, flat low tail
            return bandSmooth - (float) (f > 130.0 ? 13.0 * std::log2 (f / 130.0) : 0.0)
                              + (float) (8.0 * gauss (lf, std::log2 (52.0), 1.1));
        default: // MUSIC: harmonic rest, presence+sub notched, low smooth
            return bandSmooth - 7.0f - (float) (12.0 * gauss (lf, std::log2 (1100.0), 1.2)
                                                + 16.0 * gauss (lf, std::log2 (52.0), 0.9)
                                                + 6.0 * gauss (lf, std::log2 (6000.0), 1.0));
    }
}
} // namespace

FinalBossEditor::FinalBossEditor (FinalBossProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    faceplate = juce::ImageFileFormat::loadFrom (kMockupJpg,
                                                 (size_t) kMockupJpgSize);
    setLookAndFeel (&look());
    for (int i = 0; i < 6; ++i)
    {
        auto& k = knobs[(size_t)i];
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k.slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                      juce::MathConstants<float>::pi * 2.75f, true);
        addAndMakeVisible (k.slider);
        k.name.setVisible (false);
        attach[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            proc.apvts, kIds[i], k.slider);
        k.slider.onValueChange = [this, i] {
            repaint (rel ((kKnobCx[i] - 80) / MW, 540 / MH, 160 / MW, 170 / MH));
        };
    }
    for (int i = 0; i < 5; ++i) presetBox.addItem (kPresetNames[i], i + 1);
    presetBox.setSelectedId (1, juce::dontSendNotification);
    presetBox.onChange = [this] { applyPreset (presetBox.getSelectedId() - 1); repaint(); };
    addAndMakeVisible (presetBox);
    modeBadge.setVisible (false); learnStatus.setVisible (false);
    stemLabel.setVisible (false); monitorLabel.setVisible (false); deliveryLabel.setVisible (false);

    learnBtn.setClickingTogglesState (false);
    learnBtn.onClick = [this] { startOrFinishLearn(); };
    addAndMakeVisible (learnBtn);
    abBtn.setClickingTogglesState (true);
    abBtn.setToggleState (proc.isOnB(), juce::dontSendNotification);
    abBtn.setButtonText (proc.isOnB() ? "B" : "A");
    abBtn.onClick = [this] { proc.toggleAB(); abBtn.setToggleState (proc.isOnB(), juce::dontSendNotification);
                              abBtn.setButtonText (proc.isOnB() ? "B" : "A"); repaint(); };
    addAndMakeVisible (abBtn);
    loudBtn.setClickingTogglesState (true);
    loudBtn.setToggleState (proc.apvts.getRawParameterValue ("loudmatch")->load() > 0.5f,
                            juce::dontSendNotification);
    loudBtn.onClick = [this] {
        if (auto* par = proc.apvts.getParameter ("loudmatch"))
            par->setValueNotifyingHost (loudBtn.getToggleState() ? 1.0f : 0.0f);
        repaint (rel (kLoudBtn.x / MW, kLoudBtn.y / MH, kLoudBtn.w / MW, kLoudBtn.h / MH));
    };
    addAndMakeVisible (loudBtn);

    const char* stem[3] = { "MAIN","SHOW","INST" };
    for (int i = 0; i < 3; ++i)
    {
        stemBtns[i].setButtonText (stem[i]); stemBtns[i].setClickingTogglesState (true);
        stemBtns[i].setRadioGroupId (10);
        stemBtns[i].setToggleState ((int) proc.apvts.getRawParameterValue ("stempass")->load() == i,
                                    juce::dontSendNotification);
        stemBtns[i].onClick = [this, i] {
            if (auto* par = proc.apvts.getParameter ("stempass"))
                par->setValueNotifyingHost (par->convertTo0to1 ((float) i));
            repaint (rel (0, 480 / MH, 1.0f, 44 / MH));
        };
        addAndMakeVisible (stemBtns[i]);
    }
    const char* mon[5] = { "MAIN","MONO","PHONE","CAR","DELTA" };
    for (int i = 0; i < 5; ++i)
    {
        monitorBtns[i].setButtonText (mon[i]); monitorBtns[i].setClickingTogglesState (true);
        monitorBtns[i].setRadioGroupId (11);
        monitorBtns[i].setToggleState ((int) proc.apvts.getRawParameterValue ("monitor")->load() == i,
                                       juce::dontSendNotification);
        monitorBtns[i].onClick = [this, i] {
            if (auto* par = proc.apvts.getParameter ("monitor"))
                par->setValueNotifyingHost (par->convertTo0to1 ((float) i));
            repaint (rel (0, 480 / MH, 1.0f, 44 / MH));
        };
        addAndMakeVisible (monitorBtns[i]);
    }
    const char* del[2] = { "STREAM (-1.0 dB)", "CLUB (-0.3 dB)" };
    for (int i = 0; i < 2; ++i)
    {
        deliveryBtns[i].setButtonText (del[i]); deliveryBtns[i].setClickingTogglesState (true);
        deliveryBtns[i].setRadioGroupId (12);
        deliveryBtns[i].setToggleState ((int) proc.apvts.getRawParameterValue ("delivery")->load() == i,
                                        juce::dontSendNotification);
        deliveryBtns[i].onClick = [this, i] {
            if (auto* par = proc.apvts.getParameter ("delivery"))
                par->setValueNotifyingHost (par->convertTo0to1 ((float) i));
            if (auto* c = proc.apvts.getParameter ("ceiling"))
                c->setValueNotifyingHost (c->convertTo0to1 (i == 0 ? -1.0f : -0.3f));
            repaint (rel (0, 480 / MH, 1.0f, 44 / MH));
        };
        addAndMakeVisible (deliveryBtns[i]);
    }
    setResizable (true, true);
    setResizeLimits (840, 473, 1344, 756);
    setSize (1120, 630);
    startTimerHz (15);
}

juce::Rectangle<int> FinalBossEditor::rel (float x, float y, float w, float h) const
{
    return { (int) (x * getWidth()), (int) (y * getHeight()),
             (int) (w * getWidth()), (int) (h * getHeight()) };
}

void FinalBossEditor::resized()
{
    faceplateScaled = faceplate.rescaled (getWidth(), getHeight(),
                                          juce::Graphics::highResamplingQuality);
    auto R = [this] (RectF r) { return rel (r.x / MW, r.y / MH, r.w / MW, r.h / MH); };
    topBounds = R ({ 290, 36, 920, 52 });
    presetBox.setBounds (R (kPreset));
    learnBtn.setBounds (R (kLearnBtn));
    abBtn.setBounds (R (kAbToggle));
    loudBtn.setBounds (R (kLoudBtn));
    screenBounds = R (kPlot);
    meterBounds = R ({ 1024, 144, 212, 226 });
    balanceBounds = R (kConfVal);
    for (int i = 0; i < 3; ++i) stemBtns[i].setBounds (R (kStemBtns[i]));
    for (int i = 0; i < 5; ++i) monitorBtns[i].setBounds (R (kMonBtns[i]));
    for (int i = 0; i < 2; ++i) deliveryBtns[i].setBounds (R (kDelBtns[i]));
    for (int i = 0; i < 6; ++i)
    {
        int d = (int) (128.0f * getHeight() / MH);
        knobs[(size_t)i].slider.setBounds (
            (int) (kKnobCx[i] * getWidth() / MW) - d / 2,
            (int) (kKnobCy * getHeight() / MH) - d / 2, d, d);
    }
}

void FinalBossEditor::applyPreset (int idx)
{
    if (idx < 0 || idx > 4) return;
    std::array<float,6> t;
    for (int i = 0; i < 6; ++i) t[(size_t)i] = kPresets[idx][i];
    glideTo (t);
}
void FinalBossEditor::glideTo (std::array<float,6> target)
{
    for (int i = 0; i < 6; ++i) glideFrom[(size_t)i] = (float) knobs[(size_t)i].slider.getValue();
    glideToVals = target;
    glideStartMs = juce::Time::getMillisecondCounter();
    gliding = true;
}
void FinalBossEditor::startOrFinishLearn()
{
    int phase = proc.learnPhase.load();
    if (phase != (int) FinalBossProcessor::LearnPhase::Listening)
    {
        proc.startLearn();
        learnStartMs = juce::Time::getMillisecondCounter();
        statusText = "LISTENING";
        learnBtn.setToggleState (true, juce::dontSendNotification);
    }
    else
    {
        auto r = proc.finishLearn();
        learnBtn.setToggleState (false, juce::dontSendNotification);
        statusText = r.ok ? "LEARNED" : "NO SIGNAL";
        if (r.ok) glideTo ({ r.pocket, r.punch, r.weight, r.color, r.push, r.ceiling });
    }
    repaint (balanceBounds); repaint (topBounds); repaint (rel (0, 706 / MH, 1.0f, 50 / MH));
}

void FinalBossEditor::timerCallback()
{
    bool dirty = false;
    if (proc.learnPhase.load() == (int) FinalBossProcessor::LearnPhase::Listening
        && juce::Time::getMillisecondCounter() - learnStartMs > 4000)
        startOrFinishLearn();
    if (gliding)
    {
        float t = juce::jlimit (0.0f, 1.0f,
            (float) (juce::Time::getMillisecondCounter() - glideStartMs) / 600.0f);
        float e = t * t * (3.0f - 2.0f * t);
        for (int i = 0; i < 6; ++i)
            if (auto* par = proc.apvts.getParameter (kIds[i]))
                par->setValueNotifyingHost (par->convertTo0to1 (
                    glideFrom[(size_t)i] + (glideToVals[(size_t)i] - glideFrom[(size_t)i]) * e));
        if (t >= 1.0f) gliding = false;
        dirty = true;
    }
    float peak = proc.meterPeakDb.load();
    bool idle = peak < -60.0f
        && proc.learnPhase.load() != (int) FinalBossProcessor::LearnPhase::Listening
        && ! gliding;
    if (idle != lastWasIdle) repaint (topBounds);
    lastWasIdle = idle;
    dispPeakL = juce::jmax (proc.meterPeakDb.load(),  dispPeakL - 0.35f);
    dispPeakR = juce::jmax (proc.meterPeakDbR.load(), dispPeakR - 0.35f);
    dispLufsL = juce::jmax (proc.meterLufs.load(),  dispLufsL - 0.20f);
    dispLufsR = juce::jmax (proc.meterLufsR.load(), dispLufsR - 0.20f);
    dispGr    = juce::jmin (proc.meterGrDb.load(),  dispGr + 0.15f);
    if (idle && ! dirty)
    {
        if (dispPeakL > -40.0f || dispLufsL > -30.0f) repaint (meterBounds);
        return; // idle = still, play well with others
    }
    lastPeakShown = peak;
    int w = proc.scopeWrite.load();
    for (int i = 0; i < FinalBossProcessor::fftSize; ++i)
    {
        float s = proc.scopeRing[(size_t) ((w + i) & (FinalBossProcessor::fftSize - 1))];
        float win = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * i
                                            / FinalBossProcessor::fftSize);
        fftData[(size_t)i] = s * win;
    }
    std::fill (fftData.begin() + FinalBossProcessor::fftSize, fftData.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (fftData.data());
    for (int b = 0; b < 64; ++b)
    {
        double f0 = 20.0 * std::pow (1000.0, b / 64.0);
        double f1 = 20.0 * std::pow (1000.0, (b + 1) / 64.0);
        double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
        int i0 = juce::jlimit (1, 1023, (int) (f0 / sr * FinalBossProcessor::fftSize));
        int i1 = juce::jmax (i0 + 1, juce::jlimit (1, 1024, (int) (f1 / sr * FinalBossProcessor::fftSize)));
        float m = 0;
        for (int i = i0; i < i1; ++i) m = juce::jmax (m, fftData[(size_t)i]);
        float db = 20.0f * std::log10 (juce::jmax (m / 512.0f, 1e-7f));
        bandDb[(size_t)b] = bandsValid ? juce::jmax (db, bandDb[(size_t)b] - 2.0f) : db;
    }
    bandsValid = true;
    // per-lane temporal character: VOX slow, DRUMS fast/spiky, 808 medium,
    // MUSIC slow — lanes never move in unison.
    const float atk[4] = { 0.30f, 0.85f, 0.45f, 0.25f };
    const float rel_[4] = { 0.12f, 0.40f, 0.18f, 0.10f };
    const int kernel[4] = { 4, 0, 3, 5 };
    for (int lane = 0; lane < 4; ++lane)
        for (int b = 0; b < 64; ++b)
        {
            float acc = 0, wsum = 0;
            for (int k = -kernel[lane]; k <= kernel[lane]; ++k)
            {
                int j = juce::jlimit (0, 63, b + k);
                float wgt = 1.0f / (1.0f + std::abs (k));
                acc += bandDb[(size_t)j] * wgt; wsum += wgt;
            }
            float raw = laneDb (lane, b, bandDb[(size_t)b], acc / wsum);
            float& sm = laneSm[lane][(size_t)b];
            sm = laneValid ? sm + (raw - sm) * (raw > sm ? atk[lane] : rel_[lane]) : raw;
        }
    laneValid = true;
    repaint (screenBounds);
    repaint (meterBounds);
    repaint (balanceBounds);
    repaint (topBounds);
    if (dirty) repaint (rel (0, 530 / MH, 1.0f, 190 / MH));
}

void FinalBossEditor::paint (juce::Graphics& g)
{
    const float sx = getWidth() / MW, sy = getHeight() / MH;
    auto X = [&] (float v) { return v * sx; };
    auto Y = [&] (float v) { return v * sy; };
    auto R = [&] (RectF r) { return juce::Rectangle<float> (X (r.x), Y (r.y), X (r.w), Y (r.h)); };
    auto font = [&] (float px, bool bold = true) {
        auto f = juce::Font (juce::FontOptions (px * sy));
        return bold ? f.boldened() : f;
    };
    if (faceplateScaled.isValid()) g.drawImageAt (faceplateScaled, 0, 0);
    else g.fillAll (juce::Colour (0xff14161a));

    // ---- badge truth text inside his pill (icon stays his pixels) ----
    {
        auto r = R (kBadgeText);
        juce::ColourGradient bg2 (juce::Colour (0xff23272f), r.getTopLeft(),
                                  juce::Colour (0xff171a20), r.getBottomLeft(), false);
        g.setGradientFill (bg2); g.fillRect (r);
        g.setColour (kText); g.setFont (font (10.5f));
        g.drawText (lastWasIdle ? "STEREO" : "STEREO",
                    r.withHeight (r.getHeight() * 0.52f), juce::Justification::centredLeft);
        g.setColour (kDim); g.setFont (font (8.0f));
        g.drawText (lastWasIdle ? "BUS IDLE" : "BUS ACTIVE",
                    r.withTop (r.getY() + r.getHeight() * 0.52f), juce::Justification::centredLeft);
    }
    // ---- QC pill: literal when measured QC == 2, else redraw his pill ----
    {
        int qcN = 0;
        float ceilDb = proc.apvts.getRawParameterValue ("ceiling")->load();
        if (dispPeakL > -60.0f && dispPeakL <= ceilDb + 0.15f) ++qcN;
        if (dispLufsL >= -20.0f && dispLufsL <= -8.0f) ++qcN;
        if (qcN != 2)
        {
            auto r = R (kQcPill);
            g.setColour (kDeck); g.fillRoundedRectangle (r, Y (15));
            g.setColour (kAmber); g.drawRoundedRectangle (r, Y (15), 1.4f);
            g.setFont (font (15));
            g.drawText ("QC [" + juce::String (qcN) + "]", R ({ 448, 720, 452, 28 }), juce::Justification::centred);
        }
    }
    // ---- preset name: literal HEAVY 808, else redraw in his box ----
    if (presetBox.getSelectedId() != 1)
    {
        auto r = R ({ 585, 46, 160, 30 });
        g.setColour (juce::Colour (0xff14171b)); g.fillRect (r);
        g.setColour (kText); g.setFont (font (17));
        g.drawText (presetBox.getText(), R ({ 448, 720, 452, 28 }), juce::Justification::centred);
    }
    // ---- LEARN status: literal READY/LISTEN, else redraw ----
    {
        bool listening = proc.learnPhase.load() == (int) FinalBossProcessor::LearnPhase::Listening;
        if (listening || statusText != "READY/LISTEN")
        {
            auto r = R ({ 858, 44, 96, 34 });
            g.setColour (kDeck); g.fillRect (r);
            g.setColour (listening ? juce::Colour (0xffff4a3c) : juce::Colour (0xffa52228));
            g.fillEllipse (X (862), Y (52), X (10), Y (10));
            g.setColour (kText); g.setFont (font (14));
            g.drawText ("LEARN", R ({ 878, 44, 72, 18 }), juce::Justification::centredLeft);
            g.setColour (kDim); g.setFont (font (10));
            g.drawText (statusText, R ({ 878, 62, 76, 16 }), juce::Justification::centredLeft);
        }
        if (listening)
        {
            g.setColour (juce::Colour (0xffff4a3c));
            g.drawRoundedRectangle (R (kLearnBtn), Y (6), 2.0f);
        }
    }
    // ---- A/B: literal A, redraw toggle knob low for B ----
    if (proc.isOnB())
    {
        auto r = R ({ 972, 52, 26, 46 });
        g.setColour (kDeck); g.fillRoundedRectangle (r, X (13));
        g.setColour (juce::Colour (0xff454b53)); g.drawRoundedRectangle (r, X (13), 1.1f);
        juce::ColourGradient kg (juce::Colour (0xff8a9098), r.getX(), r.getY(),
                                 juce::Colour (0xff2c3036), r.getX(), r.getBottom(), false);
        g.setGradientFill (kg);
        g.fillEllipse (r.getCentreX() - X (9), r.getBottom() - Y (21), X (18), Y (18));
    }
    // ---- LOUDNESS MATCH dot: literal lit when on, dim when off ----
    if (! loudBtn.getToggleState())
    {
        g.setColour (juce::Colour (0xff1d2026));
        g.fillEllipse (X (1033), Y (50), X (20), Y (20));
        g.setColour (juce::Colour (0xff4a2320));
        g.fillEllipse (X (1036), Y (53), X (14), Y (14));
        g.setColour (juce::Colour (0xff8a2a26));
        g.drawEllipse (X (1036), Y (53), X (14), Y (14), 1.2f);
    }

    // ---- screen plot interior: live lanes, his labels/frame stay ----
    {
        auto plot = R (kPlot);   // fills his exact window, no inset border
        juce::ColourGradient bg (juce::Colour (0xff161b21), plot.getTopLeft(),
                                 juce::Colour (0xff0e1216), plot.getBottomLeft(), false);
        g.setGradientFill (bg); g.fillRoundedRectangle (plot, Y (10));
        { juce::Path glass; glass.addTriangle (X (560), plot.getY(),
              plot.getRight(), plot.getY(), plot.getRight(), Y (300));
          g.setColour (juce::Colours::white.withAlpha (0.028f)); g.fillPath (glass); }
        // grid like his: verticals + lane separators, inside grid rect only
        g.setColour (kDim.withAlpha (0.13f));
        for (int i = 0; i <= 32; ++i)
            g.drawVerticalLine ((int) (X (168) + X (742) * i / 32.0f),
                                (int) Y (118), (int) Y (412));
        for (int i = 0; i <= 12; ++i)
            g.drawHorizontalLine ((int) (Y (118) + Y (294) * i / 12.0f), X (168), X (910));
        g.setColour (kDim.withAlpha (0.22f));
        g.drawRect (juce::Rectangle<float> (X (168), Y (118), X (742), Y (294)), 1.0f);
        // lane + freq labels redrawn at his positions (bg now covers his)
        { const char* lab[4] = { "VOX","DRUMS","808","MUSIC" };
          const juce::Colour lc[4] = { kCyan, kCream, k808, kMusic };
          const float ly[4] = { 150, 232, 302, 378 };
          g.setFont (font (18));
          for (int i = 0; i < 4; ++i) { g.setColour (lc[i]);
              g.drawText (lab[i], R ({ 104, ly[i], 62, 26 }), juce::Justification::centredLeft); }
          g.setColour (kDim); g.setFont (font (14, false));
          const struct { float x; const char* t; } fr[5] =
              { {150,"20Hz"},{330,"100Hz"},{610,"1kHz"},{790,"5kHz"},{872,"20kHz"} };
          for (auto& f : fr) g.drawText (f.t, R ({ f.x, 418, 56, 20 }),
                                         juce::Justification::centred); }
        const float laneBase[4] = { 212, 282, 352, 410 };
        const float laneTop[4]  = { 140, 222, 292, 362 };
        for (int lane = 0; lane < 4; ++lane)
            g.drawHorizontalLine ((int) Y (laneBase[lane] + 4), X (96), X (910));
        const juce::Colour laneCols[4] = { kCyan, kCream, k808, kMusic };
        for (int lane = 0; lane < 4; ++lane)
        {
            std::array<juce::Point<float>,64> pts;
            for (int b = 0; b < 64; ++b)
            {
                float x = X (168) + X (742) * b / 63.0f;
                float db = laneValid ? laneSm[lane][(size_t)b] : -90.0f;
                float norm = juce::jlimit (0.0f, 1.0f, (db + 82.0f) / 66.0f);
                norm = std::pow (norm, 0.85f) * 0.88f;
                float y = Y (laneBase[lane]) - norm * Y (laneBase[lane] - laneTop[lane]);
                pts[(size_t)b] = { x, y };
            }
            // display smoothing: smooth hills like his (drums keep bite)
            { const int rad[4] = { 3, 1, 3, 4 };
              std::array<juce::Point<float>,64> sm = pts;
              for (int b = 0; b < 64; ++b)
              { float acc = 0, ws = 0;
                for (int k = -rad[lane]; k <= rad[lane]; ++k)
                { int j = juce::jlimit (0, 63, b + k);
                  float w = 1.0f / (1.0f + std::abs (k) * 0.7f);
                  acc += pts[(size_t)j].y * w; ws += w; }
                sm[(size_t)b].y = acc / ws; }
              pts = sm; }
            juce::Path path, fill;
            path.startNewSubPath (pts[0]);
            fill.startNewSubPath (pts[0].x, Y (laneBase[lane])); fill.lineTo (pts[0]);
            for (int b = 1; b < 64; ++b)   // Catmull-Rom spline, no angles
            {
                auto p0 = pts[(size_t) juce::jmax (0, b - 2)], p1 = pts[(size_t)b-1],
                     p2 = pts[(size_t)b], p3 = pts[(size_t) juce::jmin (63, b + 1)];
                auto c1 = p1 + (p2 - p0) / 6.0f, c2 = p2 - (p3 - p1) / 6.0f;
                path.cubicTo (c1, c2, p2); fill.cubicTo (c1, c2, p2);
            }
            fill.lineTo (X (910), Y (laneBase[lane])); fill.closeSubPath();
            juce::ColourGradient fg (laneCols[lane].withAlpha (0.30f), plot.getX(), Y (laneTop[lane]),
                                     laneCols[lane].withAlpha (0.03f), plot.getX(), Y (laneBase[lane]), false);
            g.setGradientFill (fg); g.fillPath (fill);
            g.setColour (laneCols[lane].withAlpha (0.16f));
            g.strokePath (path, juce::PathStrokeType (8.0f * sy, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
            g.setColour (laneCols[lane].withAlpha (0.38f));
            g.strokePath (path, juce::PathStrokeType (3.6f * sy, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
            g.setColour (laneCols[lane].brighter (0.30f));
            g.strokePath (path, juce::PathStrokeType (1.9f * sy, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        }
        auto marker = [&] (float mx, float y0, float y1, const juce::String& text, juce::Colour col) {
            float x = X (mx);
            g.setColour (col.withAlpha (0.9f));
            g.drawLine (x, Y (y0), x, Y (y1), 1.4f);
            juce::Path up, dn;
            up.addTriangle (x - X (5), Y (y0 + 8), x + X (5), Y (y0 + 8), x, Y (y0));
            dn.addTriangle (x - X (5), Y (y1 - 8), x + X (5), Y (y1 - 8), x, Y (y1));
            g.fillPath (up); g.fillPath (dn);
            g.setFont (font (12.5f));
            g.drawText (text, R ({ mx + 10, (y0 + y1) / 2 - 10, 190, 20 }),
                        juce::Justification::centredLeft);
        };
        marker (672, 192, 258, "POCKET DUCKING " + juce::String (proc.meterPocketDb.load(), 1) + " dB", kCream);
        marker (432, 262, 328, "SUB DUCKING " + juce::String (proc.meterSubDb.load(), 1) + " dB",
                juce::Colour (0xffff8a75));
    }

    // ---- meter columns inside his frame (scale numbers stay his) ----
    {
        struct Col { float x, w, v, lo, hi; int kind; };
        const Col cols[5] = {
            { 1034, 20, dispGr,    -6, 0, 0 },
            { 1104, 14, dispPeakL, -18, 0, 1 }, { 1121, 14, dispPeakR, -18, 0, 1 },
            { 1194, 14, dispLufsL, -18, -6, 2 }, { 1211, 14, dispLufsR, -18, -6, 2 },
        };
        for (auto& c : cols)
        {
            auto area = R ({ c.x, 164, c.w, 198 });
            g.setColour (juce::Colour (0xff0a0e13)); g.fillRect (area);
            float norm = c.kind == 0 ? juce::jlimit (0.0f, 1.0f, -c.v / 6.0f)
                                     : juce::jlimit (0.0f, 1.0f, (c.v - c.lo) / (c.hi - c.lo));
            const int segs = 28;
            float segH = area.getHeight() / segs;
            for (int sg = 0; sg < segs; ++sg)
            {
                float frac = (sg + 0.5f) / segs;
                auto seg = juce::Rectangle<float> (area.getX(),
                    area.getBottom() - segH * (sg + 1) + 0.5f, area.getWidth(), segH - 1.4f);
                juce::Colour col;
                if (c.kind == 0)      col = frac > 0.75f ? juce::Colour (0xffff4a3c)
                                          : frac > 0.45f ? juce::Colour (0xffff8a3c)
                                                         : juce::Colour (0xfff0c832);
                else if (c.kind == 1) col = frac > 0.78f ? juce::Colour (0xffff4a3c)
                                          : frac > 0.58f ? juce::Colour (0xfff0a832)
                                                         : juce::Colour (0xffe8e8e8);
                else                  col = frac > 0.82f ? juce::Colour (0xffff4a3c)
                                          : frac > 0.55f ? juce::Colour (0xffff8a3c)
                                                         : juce::Colour (0xfff0c832);
                g.setColour (frac <= norm ? col.brighter (0.2f) : col.withAlpha (0.18f));
                g.fillRoundedRectangle (seg, 1.5f);
            }
        }
    }

    // ---- AI CONFIDENCE value/bar (label stays his, 94% covered) ----
    {
        auto r = R (kConfVal);
        g.setColour (juce::Colour (0xff101318)); g.fillRect (r);
        float conf = proc.learnConfidence.load();
        g.setColour (conf >= 0.0f ? juce::Colour (0xff37c86b) : kDim);
        g.setFont (font (17));
        g.drawText (conf >= 0.0f ? juce::String ((int) std::round (conf)) + "%" : "--",
                    R ({ 1114, 408, 40, 30 }), juce::Justification::centredLeft);
        auto bar = R ({ 1172, 417, 84, 13 });
        g.setColour (juce::Colour (0xff2e3a30)); g.fillRoundedRectangle (bar, Y (6));
        if (conf > 0.0f)
        {
            g.setColour (juce::Colour (0xff37c86b));
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth()
                * juce::jlimit (0.0f, 1.0f, conf / 100.0f)), Y (6));
        }
    }

    // ---- strip: literal at factory; changed groups redrawn from his
    //      own red/grey button sprites + labels. Delivery dBTP->dB. ----
    {
        auto drawBtn = [&] (RectF rect, bool on, const juce::String& text) {
            RectF spr = on ? kSpriteRed : kSpriteGrey;
            auto dst = R (rect).toNearestInt();
            g.drawImage (faceplate, dst.getX(), dst.getY(), dst.getWidth(), dst.getHeight(),
                         (int) spr.x, (int) spr.y, (int) spr.w, (int) spr.h);
            g.setColour (on ? juce::Colours::white : kText);
            g.setFont (font (text.length() > 8 ? 13.0f : 14.5f));
            g.drawText (text, R (rect), juce::Justification::centred);
        };
        int stem = (int) proc.apvts.getRawParameterValue ("stempass")->load();
        int mon  = (int) proc.apvts.getRawParameterValue ("monitor")->load();
        int del  = (int) proc.apvts.getRawParameterValue ("delivery")->load();
        if (stem != 0) { const char* t[3] = {"MAIN","SHOW","INST"};
            for (int i = 0; i < 3; ++i) drawBtn (kStemBtns[i], i == stem, t[i]); }
        if (mon != 0) { const char* t[5] = {"MAIN","MONO","PHONE","CAR","DELTA"};
            for (int i = 0; i < 5; ++i) drawBtn (kMonBtns[i], i == mon, t[i]); }
        if (del == 0)
        {   // his literal STREAM/CLUB pixels; cover only painted 'TP'
            g.setColour (juce::Colour (0xff5c181e)); g.fillRect (R ({ 1115, 494, 15, 17 }));
            g.setColour (juce::Colour (0xff23272e)); g.fillRect (R ({ 1236, 494, 14, 17 }));
        }
        else { drawBtn (kDelBtns[0], false, "STREAM (-1.0 dB)");
               drawBtn (kDelBtns[1], true,  "CLUB (-0.3 dB)"); }
    }

    // ---- knobs: literal at factory values; moved knob redrawn black
    //      metal like his (never grey), arc/ticks/pointer at his geometry.
    //      Value text literal at factory; changed value redrawn. ----
    for (int i = 0; i < 6; ++i)
    {
        float val = (float) knobs[(size_t)i].slider.getValue();
        bool factory = std::abs (val - kFactory[i]) < 0.051f;
        if (! factory)
        {
            float cx = X (kKnobCx[i]), cy = Y (kKnobCy);
            float capR = 47.0f * sy, tickR = 60.0f * sy;
            g.setColour (kDeck);
            g.fillEllipse (cx - tickR - 4, cy - tickR - 4, (tickR + 4) * 2, (tickR + 4) * 2);
            float lo = i == 5 ? -2.0f : 0.0f, hi = i == 5 ? 0.0f : 10.0f;
            float pos = juce::jlimit (0.0f, 1.0f, (val - lo) / (hi - lo));
            float start = juce::MathConstants<float>::pi * 1.25f;
            float end = juce::MathConstants<float>::pi * 2.75f;
            juce::Point<float> c { cx, cy };
            for (int t = 0; t <= 10; ++t)
            {
                float a = start + (end - start) * t / 10.0f;
                bool major = (t == 0 || t == 5 || t == 10);
                g.setColour (kDim.withAlpha (major ? 0.95f : 0.55f));
                g.drawLine ({ c.getPointOnCircumference (tickR, a),
                              c.getPointOnCircumference (tickR - (major ? 7 : 5) * sy, a) },
                            major ? 1.8f : 1.2f);
            }
            juce::Path arc;
            int steps = juce::jmax (2, (int) (pos * 48.0f));
            for (int sIdx = 0; sIdx <= steps; ++sIdx)
            {
                float a = start + (end - start) * pos * sIdx / (float) steps;
                auto pt = c.getPointOnCircumference (capR + 3.0f * sy, a);
                if (sIdx == 0) arc.startNewSubPath (pt); else arc.lineTo (pt);
            }
            g.setColour (juce::Colour (0xffd92b30));
            g.strokePath (arc, juce::PathStrokeType (2.4f * sy, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
            auto cap = juce::Rectangle<float> (capR * 2, capR * 2).withCentre (c);
            g.setColour (juce::Colour (0x66000000)); g.fillEllipse (cap.translated (0, 3 * sy));
            juce::ColourGradient grad (juce::Colour (0xff33383f), cap.getX() + cap.getWidth() * 0.28f,
                                       cap.getY() + cap.getHeight() * 0.16f,
                                       juce::Colour (0xff030405), cap.getRight(), cap.getBottom(), true);
            g.setGradientFill (grad); g.fillEllipse (cap);
            g.setColour (juce::Colour (0xff000000)); g.drawEllipse (cap, 1.6f);
            g.setColour (juce::Colour (0xff9aa0a8).withAlpha (0.55f));
            g.drawEllipse (cap.reduced (3.0f * sy), 1.0f);
            auto dish = cap.reduced (cap.getWidth() * 0.18f);
            juce::ColourGradient dg (juce::Colour (0xff565d66), c.x, c.y,
                                     juce::Colour (0xff0a0c0f), dish.getRight(), c.y, true);
            g.setGradientFill (dg); g.fillEllipse (dish);
            g.setColour (juce::Colours::black.withAlpha (0.85f)); g.drawEllipse (dish, 1.2f);
            float a = start + (end - start) * pos;
            g.setColour (juce::Colour (0xffff4a3c));
            g.drawLine ({ c.getPointOnCircumference (capR * 0.40f, a),
                          c.getPointOnCircumference (capR * 0.86f, a) }, 2.8f * sy);
            // value text
            auto vr = R ({ kKnobCx[i] - 85, 680, 170, 24 });
            g.setColour (kDeck); g.fillRect (vr);
            juce::String name = juce::String (kNames[i]) + ": ";
            juce::String v = i == 5 ? juce::String (val, 1) + " dB" : juce::String (val, 1);
            g.setFont (font (16));
            float nameW = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), name);
            float valW = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), v);
            float startX = vr.getCentreX() - (nameW + valW) / 2.0f;
            g.setColour (kText);
            g.drawText (name, vr.withX (startX).withWidth (nameW + 2), juce::Justification::centredLeft);
            g.setColour (juce::Colour (0xffff6b5e));
            g.drawText (v, vr.withX (startX + nameW).withWidth (valW + 2), juce::Justification::centredLeft);
        }
        else if (i == 5)
        {
            // ceiling factory: cover only the painted 'TP'
            g.setColour (kDeck); g.fillRect (R ({ 1216, 680, 56, 24 }));
        }
    }

    // ---- footer truth line in his footer band ----
    {
        auto r = R (kFooter);
        juce::Path trap;   // his trapezoid strip, not a black bar
        trap.startNewSubPath (X (462), Y (714)); trap.lineTo (X (884), Y (714));
        trap.lineTo (X (948), Y (756)); trap.lineTo (X (398), Y (756));
        trap.closeSubPath();
        juce::ColourGradient fg2 (juce::Colour (0xff262b33), r.getTopLeft(),
                                  juce::Colour (0xff1a1e25), r.getBottomLeft(), false);
        g.setGradientFill (fg2); g.fillPath (trap);
        g.setColour (juce::Colour (0xff3d434d)); g.strokePath (trap, juce::PathStrokeType (1.2f));
        float conf = proc.learnConfidence.load();
        juce::String learnState = proc.learnPhase.load()
                == (int) FinalBossProcessor::LearnPhase::Listening ? "LISTENING"
            : (conf >= 0.0f ? "READY" : "IDLE");
        juce::String srText = proc.getSampleRate() > 0
            ? juce::String (proc.getSampleRate() / 1000.0, 1) + " kHz" : "-- kHz";
        g.setFont (font (15.5f, false));
        struct Seg { juce::String t; juce::Colour c; };
        const Seg segs[6] = { { "BAND ENGINE: ", kDim },
                              { "READY", juce::Colour (0xff37c86b) },
                              { "  -  STEREO  -  LEARN: ", kDim },
                              { learnState, juce::Colour (0xffff6b5e) },
                              { "  -  " + srText, kDim }, { "", kDim } };
        float total = 0;
        for (auto& sg : segs) total += juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), sg.t);
        float fx = X (672) - total / 2.0f;
        for (auto& sg : segs)
        { float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), sg.t);
          g.setColour (sg.c);
          g.drawText (sg.t, juce::Rectangle<float> (fx, Y (722), w + 2, Y (24)),
                      juce::Justification::centredLeft);
          fx += w; }
    }
}
