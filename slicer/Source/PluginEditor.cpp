#include "PluginEditor.h"
#include <cmath>
using P = GuttaSlicerProcessor;
static const juce::Colour panel {0xff262a30}, deck {0xff0c0c0e}, header {0xff1b1e23},
    red {0xffe81e2b}, darkRed {0xff8f1220}, gold {0xffd4a020}, amber {0xfff2a71b},
    white {0xfff4f4f5}, gray {0xff9aa0a8}, ringGray {0xff7d838d}, outline {0xff3a3f46},
    green {0xff1fae4e}, silver {0xffc9cdd2};

struct GuttaSlicerEditor::BlenderLookAndFeel : public juce::LookAndFeel_V4
{
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                           float pos, float startAngle, float endAngle,
                           juce::Slider&) override
    {
        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h)
                          .reduced (2.0f);
        float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        auto centre = bounds.getCentre();
        // gray ring + black body (v7: gray rings, gray/black outline)
        g.setColour (deck); g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2, radius * 2);
        g.setColour (ringGray); g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2, radius * 2, 3.0f);
        g.setColour (juce::Colours::black);
        g.drawEllipse (centre.x - radius - 1.5f, centre.y - radius - 1.5f, (radius + 1.5f) * 2, (radius + 1.5f) * 2, 1.2f);
        // tick arc
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius - 4.0f, radius - 4.0f, 0.0f,
                           startAngle, startAngle + pos * (endAngle - startAngle), true);
        g.setColour (gray.withAlpha (0.8f)); g.strokePath (arc, juce::PathStrokeType (2.0f));
        // 4 curved silver blender blades, rotating with the knob
        float base = startAngle + pos * (endAngle - startAngle);
        for (int i = 0; i < 4; ++i)
        {
            float a = base + i * juce::MathConstants<float>::halfPi;
            auto dir = juce::Point<float> (std::sin (a), -std::cos (a));
            auto perp = juce::Point<float> (-dir.y, dir.x);
            auto tip = centre + dir * (radius * 0.82f);
            auto mid1 = centre + dir * (radius * 0.45f) + perp * (radius * 0.30f);
            auto mid2 = centre + dir * (radius * 0.40f) - perp * (radius * 0.16f);
            juce::Path blade;
            blade.startNewSubPath (centre + perp * (radius * 0.10f));
            blade.quadraticTo (mid1, tip);
            blade.quadraticTo (mid2, centre - perp * (radius * 0.10f));
            blade.closeSubPath();
            g.setColour (silver); g.fillPath (blade);
            g.setColour (juce::Colour (0xff6b7078)); g.strokePath (blade, juce::PathStrokeType (1.0f));
            if (i == 0) // red tip = pointer blade
            { g.setColour (red); g.fillEllipse (tip.x - 3.2f, tip.y - 3.2f, 6.4f, 6.4f); }
        }
        // gold hub
        g.setColour (gold); g.fillEllipse (centre.x - radius * 0.20f, centre.y - radius * 0.20f,
                                           radius * 0.40f, radius * 0.40f);
        g.setColour (juce::Colours::black);
        g.fillEllipse (centre.x - 2.0f, centre.y - 2.0f, 4.0f, 4.0f);
    }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                               const juce::Colour& bg, bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (down ? bg.brighter (0.25f) : highlighted ? bg.brighter (0.12f) : bg);
        g.fillRoundedRectangle (r, 7.0f);
        g.setColour (outline); g.drawRoundedRectangle (r, 7.0f, 1.2f);
    }
};

static void styleBtn (juce::TextButton& b, juce::Colour bg, juce::Colour fg)
{
    b.setColour (juce::TextButton::buttonColourId, bg);
    b.setColour (juce::TextButton::buttonOnColourId, bg);
    b.setColour (juce::TextButton::textColourOffId, fg);
    b.setColour (juce::TextButton::textColourOnId, fg);
}
static juce::Font kitchenScript (float h)
{ return juce::Font (juce::FontOptions (h, juce::Font::bold | juce::Font::italic)); }
static juce::Font boldFont (float h)
{ return juce::Font (juce::FontOptions (h)).boldened(); }

GuttaSlicerEditor::GuttaSlicerEditor (P& p) : AudioProcessorEditor (&p), proc (p)
{
    lnf = std::make_unique<BlenderLookAndFeel>();
    setLookAndFeel (lnf.get());
    setResizable (true, true);
    setResizeLimits (672, 420, 1050, 656); // blueprint max, fits 1280x800 + host chrome
    setSize (840, 525);

    for (int i = 0; i < P::numPresets; ++i)
        presetBox.addItem (juce::String (P::presetName (i)) + "  \xc2\xb7  " + P::presetCategory (i), i + 1);
    presetBox.setSelectedId (proc.currentPreset() + 1, juce::dontSendNotification);
    presetBox.setColour (juce::ComboBox::backgroundColourId, deck);
    presetBox.setColour (juce::ComboBox::textColourId, white);
    presetBox.setColour (juce::ComboBox::outlineColourId, ringGray);
    presetBox.setColour (juce::ComboBox::arrowColourId, gray);
    presetBox.onChange = [this]
    { int id = presetBox.getSelectedId(); if (id > 0) proc.applyPreset (id - 1); refreshButtons(); };
    addAndMakeVisible (presetBox);
    for (int i = 0; i < 3; ++i) modeBox.addItem (P::modeName (i), i + 1);
    modeBox.setSelectedId (proc.currentMode() + 1, juce::dontSendNotification);
    modeBox.setColour (juce::ComboBox::backgroundColourId, deck);
    modeBox.setColour (juce::ComboBox::textColourId, gold);
    modeBox.setColour (juce::ComboBox::outlineColourId, ringGray);
    modeBox.setColour (juce::ComboBox::arrowColourId, gray);
    modeBox.onChange = [this]
    { int id = modeBox.getSelectedId(); if (id > 0) proc.setMode (id - 1); refreshButtons(); };
    addAndMakeVisible (modeBox);

    for (int k = 0; k < P::NumKnobs; ++k)
    {
        knobs[k].setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knobs[k].setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        // Double-tap = takeover: frees a LEARN-locked knob so the
        // user's hand sticks. (ZERO button is the all-zero reset.)
        knobs[k].setDoubleClickReturnValue (false, 0.0);
        knobs[k].onDoubleTap = [this, k] { proc.takeOverKnob (k); };
        addAndMakeVisible (knobs[k]);
        atts[k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                      (proc.apvts, P::knobId (k), knobs[k]);
        knobLabels[k].setText (P::knobName (k), juce::dontSendNotification);
        knobSubs[k].setText (P::knobSub (k), juce::dontSendNotification);
        knobRanges[k].setText (P::knobRangeText (k), juce::dontSendNotification);
        for (auto* l : { &knobLabels[k], &knobSubs[k], &knobValues[k], &knobRanges[k] })
        { l->setJustificationType (juce::Justification::centred); addAndMakeVisible (*l); }
        knobLabels[k].setColour (juce::Label::textColourId, white);
        knobSubs[k].setColour (juce::Label::textColourId, gray);
        knobValues[k].setColour (juce::Label::textColourId, red);
        knobRanges[k].setColour (juce::Label::textColourId, gray);
    }
    auto mkBtn = [this] (juce::TextButton& b, juce::Colour bg, juce::Colour fg)
    { styleBtn (b, bg, fg); addAndMakeVisible (b); };
    mkBtn (aBtn, ringGray, white); mkBtn (bBtn, header, white);
    mkBtn (zeroBtn, header, red);
    mkBtn (learnBtn, red, white);
    mkBtn (freezeBtn, header, white); mkBtn (doubleBtn, darkRed, white);
    mkBtn (chopBtn, red, white); mkBtn (reverseBtn, header, gray);
    mkBtn (soloBtn, darkRed, white); mkBtn (autoBtn, header, white);
    mkBtn (openBtn, red, white); mkBtn (addBtn, header, gold);
    mkBtn (reverbBtn, header, white); mkBtn (wateryBtn, header, white);
    mkBtn (textMinusBtn, header, gray); mkBtn (textPlusBtn, header, gray);
    mkBtn (undoBtn, header, gold); mkBtn (snapBtn, gold, juce::Colours::black);
    for (auto& b : addBtns) { mkBtn (b, darkRed, white); b.setVisible (false); }

    auto setP = [this] (const char* id, float v)
    { auto* par = proc.apvts.getParameter (id);
      par->setValueNotifyingHost (par->convertTo0to1 (v)); };
    aBtn.onClick = [setP] { setP ("ab", 0); };
    bBtn.onClick = [setP] { setP ("ab", 1); };
    zeroBtn.onClick = [this] { quizState = 0;
        knobValues[P::Rate].setAlpha (1.0f);
        proc.zeroAll(); refreshButtons(); };
    learnBtn.onClick = [this] { quizState = 0; proc.startLearn(); };
    freezeBtn.onClick = [this]
    { if (proc.isWordLocked()) proc.unfreeze();
      else proc.freezeAndSelect (proc.apvts.getRawParameterValue ("start")->load(),
                                 juce::jmax (25.0f, proc.apvts.getRawParameterValue ("length")->load()));
      refreshButtons(); };
    doubleBtn.onClick = [this] { proc.triggerDoubleChop(); };
    chopBtn.onClick = [this] { proc.triggerChop(); };
    reverseBtn.onClick = [this] { proc.setReverse (! proc.reverseOn()); refreshButtons(); };
    soloBtn.onClick = [this] { proc.setSoloChop (! proc.soloChopOn()); refreshButtons(); };
    autoBtn.onClick = [this, setP]
    { int m = ((int) std::round (proc.apvts.getRawParameterValue ("auto")->load()) + 1) % 3;
      setP ("auto", (float) m); };
    openBtn.onClick = [this] { setProducerOpen (! open); };
    addBtn.onClick = [this] { proc.applySuggestion (0); refreshButtons(); };
    for (int i = 0; i < 3; ++i)
        addBtns[i].onClick = [this, i] { proc.applySuggestion (i); refreshButtons(); };
    undoBtn.onClick = [this] { proc.undoLastChop(); refreshButtons(); };
    snapBtn.onClick = [this] { proc.setSnap (! proc.snapOn()); refreshButtons(); };
    reverbBtn.onClick = [this] { proc.applyAutoReverbTrick(); refreshButtons(); };
    wateryBtn.onClick = [this] { proc.applyWateryTrick(); refreshButtons(); };
    textMinusBtn.onClick = [this, setP]
    { setP ("textsize", juce::jmax (80.0f, proc.apvts.getRawParameterValue ("textsize")->load() - 10.0f)); resized(); };
    textPlusBtn.onClick = [this, setP]
    { setP ("textsize", juce::jmin (140.0f, proc.apvts.getRawParameterValue ("textsize")->load() + 10.0f)); resized(); };

    classLabel.setText ("Class Is In Session", juce::dontSendNotification);
    classLabel.setJustificationType (juce::Justification::centred);
    classLabel.setColour (juce::Label::textColourId, red);
    classLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (classLabel);
    teacher.setJustificationType (juce::Justification::topLeft);
    teacher.setColour (juce::Label::textColourId, white);
    addAndMakeVisible (teacher);
    quizA.setButtonText ("A: on the beat"); quizB.setButtonText ("B: anywhere");
    mkBtn (quizA, header, gold); mkBtn (quizB, header, white);
    auto answer = [this] (bool right)
    { quizState = 2; quizA.setVisible (false); quizB.setVisible (false);
      knobValues[P::Rate].setAlpha (1.0f);
      teacher.setText (proc.producerLine()
          + (right ? " QUIZ RIGHT: rate lands repeats on the beat."
                   : " QUIZ: rate lands repeats ON the beat. That is the lesson."),
          juce::dontSendNotification); };
    quizA.onClick = [answer] { answer (true); };
    quizB.onClick = [answer] { answer (false); };
    quizA.setVisible (false); quizB.setVisible (false);
    refreshButtons();
    startTimerHz (30);
}
GuttaSlicerEditor::~GuttaSlicerEditor() { stopTimer(); setLookAndFeel (nullptr); }

float GuttaSlicerEditor::textScaleForTest() const
{ return (float) getWidth() / 840.0f
       * proc.apvts.getRawParameterValue ("textsize")->load() / 100.0f; }
void GuttaSlicerEditor::setProducerOpen (bool o)
{
    open = o;
    for (int k = 0; k < P::NumKnobs; ++k)
    { knobs[k].setVisible (! open); knobLabels[k].setVisible (! open);
      knobSubs[k].setVisible (! open); knobValues[k].setVisible (! open);
      knobRanges[k].setVisible (! open); }
    for (auto* b : { &freezeBtn, &doubleBtn, &chopBtn, &reverseBtn, &soloBtn, &autoBtn })
        b->setVisible (! open);
    for (auto& b : addBtns) b.setVisible (open);
    openBtn.setButtonText (open ? "CLOSE v" : "OPEN ^");
    resized(); repaint();
}
float GuttaSlicerEditor::xToFrac (int x) const
{ auto w = waveArea(); return juce::jlimit (0.0f, 1.0f, (float) (x - w.getX()) / (float) juce::jmax (1, w.getWidth())); }
void GuttaSlicerEditor::mouseDown (const juce::MouseEvent& e)
{ if (waveArea().contains (e.getPosition())) { dragging = true; dragStartFrac = xToFrac (e.x);
    proc.beginWordSelect (dragStartFrac,
        juce::jmax (25.0f, proc.apvts.getRawParameterValue ("length")->load()));
    refreshButtons(); repaint(); } }
void GuttaSlicerEditor::mouseDrag (const juce::MouseEvent& e)
{ if (! dragging) return;
  float end = xToFrac (e.x);
  float lenMs = juce::jlimit (25.0f, 1000.0f,
      std::abs (end - dragStartFrac) * (float) P::captureSeconds * 1000.0f);
  proc.updateWordSelect (juce::jmin (dragStartFrac, end), lenMs); repaint(); }
void GuttaSlicerEditor::mouseUp (const juce::MouseEvent&)
{ if (! dragging) return; dragging = false; proc.endWordSelect(); refreshButtons(); repaint(); }

void GuttaSlicerEditor::resized()
{
    auto r = getLocalBounds();
    float W = (float) r.getWidth(), H = (float) r.getHeight();
    float s = textScaleForTest();
    int m = (int) (W * 0.022f);
    // preset / A B / LEARN row
    int rowY = (int) (H * 0.108f), rowH = (int) (H * 0.066f);
    presetBox.setBounds (m, rowY, (int) (W * 0.270f), rowH);
    modeBox.setBounds (m + (int) (W * 0.282f), rowY, (int) (W * 0.200f), rowH);
    int abW = (int) (W * 0.052f), abX = m + (int) (W * 0.494f);
    aBtn.setBounds (abX, rowY, abW, rowH);
    bBtn.setBounds (abX + abW + 6, rowY, abW, rowH);
    zeroBtn.setBounds ((int) (W * 0.665f), rowY, (int) (W * 0.085f), rowH);
    learnBtn.setBounds ((int) (W * 0.760f), rowY, r.getWidth() - m - (int) (W * 0.760f), rowH);
    // waveform + levels
    int waveY = (int) (H * 0.192f), waveH = (int) (H * 0.252f);
    waveRect = { m, waveY, (int) (W * 0.745f), waveH };
    levelsRect = { waveRect.getRight() + (int) (W * 0.016f), waveY,
                   r.getWidth() - m - waveRect.getRight() - (int) (W * 0.016f), waveH };
    // knobs
    int kw = (r.getWidth() - 2 * m) / P::NumKnobs;
    for (int k = 0; k < P::NumKnobs; ++k)
    {
        int x = m + k * kw;
        knobLabels[k].setFont (boldFont (16.0f * s));
        knobLabels[k].setBounds (x, (int) (H * 0.478f), kw, (int) (H * 0.034f));
        knobSubs[k].setFont (juce::Font (juce::FontOptions (11.5f * s)));
        knobSubs[k].setBounds (x, (int) (H * 0.510f), kw, (int) (H * 0.028f));
        int kd = juce::jmin (kw - 18, (int) (H * 0.135f));
        knobs[k].setBounds (x + (kw - kd) / 2, (int) (H * 0.540f), kd, kd);
        knobValues[k].setFont (boldFont (17.0f * s));
        knobValues[k].setBounds (x, (int) (H * 0.680f), kw, (int) (H * 0.036f));
        knobRanges[k].setFont (juce::Font (juce::FontOptions (10.5f * s)));
        knobRanges[k].setBounds (x, (int) (H * 0.714f), kw, (int) (H * 0.026f));
    }
    // push-button row, centered: FREEZE DOUBLE CHOP REVERSE SOLO AUTO
    int by = (int) (H * 0.748f), bh = (int) (H * 0.068f);
    float widths[6] = { 0.135f, 0.205f, 0.150f, 0.150f, 0.150f, 0.135f };
    int total = 0; for (float f : widths) total += (int) (W * f) + 8;
    int bx = (r.getWidth() - total + 8) / 2;
    juce::TextButton* row[6] = { &freezeBtn, &doubleBtn, &chopBtn, &reverseBtn, &soloBtn, &autoBtn };
    for (int i = 0; i < 6; ++i)
    { int bw = (int) (W * widths[i]); row[i]->setBounds (bx, by, bw, bh); bx += bw + 8; }
    // producer box
    producerRect = { m, (int) (H * 0.832f), r.getWidth() - 2 * m, (int) (H * 0.152f) };
    classLabel.setFont (kitchenScript (16.5f * s));
    classLabel.setBounds ((int) (W * 0.475f), producerRect.getY() + 7,
                          (int) (W * 0.300f), (int) (H * 0.054f));
    openBtn.setBounds (producerRect.getRight() - (int) (W * 0.150f) - 10,
                       producerRect.getY() + 8, (int) (W * 0.150f), (int) (H * 0.058f));
    int chipY = producerRect.getBottom() - (int) (H * 0.048f) - 6;
    int chipH = (int) (H * 0.048f);
    addBtn.setBounds (producerRect.getX() + 14, chipY, (int) (W * 0.235f), chipH);
    undoBtn.setBounds (addBtn.getRight() + 8, chipY, (int) (W * 0.095f), chipH);
    snapBtn.setBounds (undoBtn.getRight() + 8, chipY, (int) (W * 0.105f), chipH);
    reverbBtn.setBounds (snapBtn.getRight() + 8, chipY, (int) (W * 0.125f), chipH);
    wateryBtn.setBounds (reverbBtn.getRight() + 8, chipY, (int) (W * 0.125f), chipH);
    textMinusBtn.setBounds (wateryBtn.getRight() + 8, chipY, (int) (W * 0.070f), chipH);
    textPlusBtn.setBounds (textMinusBtn.getRight() + 6, chipY, (int) (W * 0.070f), chipH);
    quizA.setBounds (addBtn.getRight() + 8, chipY, (int) (W * 0.170f), chipH);
    quizB.setBounds (quizA.getRight() + 8, chipY, (int) (W * 0.170f), chipH);
    teacher.setFont (juce::Font (juce::FontOptions ((open ? 9.5f : 11.5f) * s)));
    if (open)
    {
        teacher.setBounds (m + 14, (int) (H * 0.482f), r.getWidth() - 2 * m - 28, (int) (H * 0.292f));
        int aw = (int) (W * 0.300f);
        for (int i = 0; i < 3; ++i)
            addBtns[i].setBounds (m + 14 + i * (aw + 10), (int) (H * 0.782f), aw, (int) (H * 0.044f));
    }
    else
    {
        teacher.setBounds (producerRect.getX() + 14, producerRect.getY() + (int) (H * 0.038f),
                           (int) (W * 0.440f), (int) (H * 0.072f));
        for (int i = 0; i < 3; ++i)
            addBtns[i].setBounds (m + 14, chipY, (int) (W * 0.200f), chipH);
    }
    for (auto* b : { &aBtn, &bBtn, &zeroBtn, &learnBtn, &freezeBtn, &doubleBtn, &chopBtn,
                     &reverseBtn, &soloBtn, &autoBtn, &openBtn, &addBtn,
                     &reverbBtn, &wateryBtn, &textMinusBtn, &textPlusBtn, &undoBtn, &snapBtn, &quizA, &quizB })
        b->setSize (b->getWidth(), b->getHeight()); // keep bounds, font via lnf default
    presetBox.setTextWhenNothingSelected ("AUTO");
}

void GuttaSlicerEditor::refreshButtons()
{
    bool isB = proc.apvts.getRawParameterValue ("ab")->load() > 0.5f;
    styleBtn (aBtn, isB ? header : ringGray, white);
    styleBtn (bBtn, isB ? green : header, white);
    int ls = proc.learnState.load();
    styleBtn (learnBtn, ls == (int) P::LearnState::Learned ? green
                      : ls == (int) P::LearnState::Learning ? amber : red, white);
    learnBtn.setButtonText (ls == (int) P::LearnState::Learning
        ? "LEARNING " + juce::String ((int) (proc.learnProgress.load() * 100)) + "%"
        : ls == (int) P::LearnState::Learned ? "LEARNED"
        : ls == (int) P::LearnState::NoSignal ? "NO SIGNAL - LEARN" : "LEARN");
    freezeBtn.setButtonText (proc.isWordLocked()
        ? "WORD LOCKED " + juce::String ((int) std::round (proc.lockedWordLengthMs())) + "ms"
        : "FREEZE WORD");
    styleBtn (freezeBtn, proc.isWordLocked() ? green : header, white);
    bool rev = proc.reverseOn();
    reverseBtn.setButtonText (rev ? "REVERSE ON" : "REVERSE OFF");
    styleBtn (reverseBtn, rev ? amber : header, rev ? juce::Colours::black : gray);
    soloBtn.setButtonText (proc.soloChopOn() ? "SOLO ON" : "SOLO CHOP");
    styleBtn (soloBtn, proc.soloChopOn() ? red : darkRed, white);
    int am = (int) std::round (proc.apvts.getRawParameterValue ("auto")->load());
    autoBtn.setButtonText (am == 0 ? "AUTO: OFF" : am == 1 ? "AUTO: 1 BAR" : "AUTO: 2 BARS");
    reverbBtn.setButtonText ("REVERB " + juce::String ((int) proc.apvts.getRawParameterValue ("reverb")->load()) + "%");
    wateryBtn.setButtonText ("WATERY " + juce::String ((int) proc.apvts.getRawParameterValue ("watery")->load()) + "%");
    auto sug = proc.suggestions();
    if (! sug.empty())
    {
        juce::String t = "ADD: " + sug[0].title;
        if (t != lastAddText) { lastAddText = t; addBtn.setButtonText (t); }
        for (int i = 0; i < 3 && i < (int) sug.size(); ++i)
            addBtns[i].setButtonText ("ADD " + juce::String (i + 1) + ": "
                + sug[(size_t) i].title + " - " + sug[(size_t) i].why);
        styleBtn (addBtn, proc.isWordLocked() ? gold : header,
                  proc.isWordLocked() ? juce::Colours::black : gray);
    }
    snapBtn.setButtonText (proc.snapOn() ? "SNAP ON" : "SNAP OFF");
    styleBtn (snapBtn, proc.snapOn() ? gold : header,
              proc.snapOn() ? juce::Colours::black : gray);
    if (modeBox.getSelectedId() != proc.currentMode() + 1)
        modeBox.setSelectedId (proc.currentMode() + 1, juce::dontSendNotification);
    if (presetBox.getSelectedId() != proc.currentPreset() + 1)
        presetBox.setSelectedId (proc.currentPreset() + 1, juce::dontSendNotification);
    // knob values, red, readable
    auto v = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    knobValues[P::Rate].setText (P::rateName ((int) std::round (v ("rate"))), juce::dontSendNotification);
    knobValues[P::Repeats].setText (juce::String ((int) std::round (v ("repeats"))), juce::dontSendNotification);
    knobValues[P::Mix].setText (juce::String ((int) std::round (v ("mix"))) + "%", juce::dontSendNotification);
    knobValues[P::Length].setText (juce::String ((int) std::round (v ("length"))) + "ms", juce::dontSendNotification);
    knobValues[P::Decay].setText (juce::String ((int) std::round (v ("decay"))) + "%", juce::dontSendNotification);
    knobValues[P::Output].setText ((v ("output") >= 0 ? "+" : "") + juce::String (v ("output"), 1), juce::dontSendNotification);
}
void GuttaSlicerEditor::timerCallback()
{
    refreshButtons();
    bool learned = proc.learnState.load() == (int) P::LearnState::Learned;
    if (learned && quizState == 0 && ! open)
    {
        quizState = 1; knobValues[P::Rate].setAlpha (0.12f);
        teacher.setText (proc.smartEarStatus().upToFirstOccurrenceOf (" - ADD", false, false)
                         + "\nTEACHER QUIZ: why RATE 1/8, 1/4? Pick one. ADD still plays proof.",
                         juce::dontSendNotification);
        quizA.setVisible (true); quizB.setVisible (true); addBtn.setVisible (true);
        for (auto* b : { &undoBtn, &snapBtn, &reverbBtn, &wateryBtn, &textMinusBtn, &textPlusBtn })
            b->setVisible (false);
    }
    if (open && quizState == 1)
    {   // OPEN drawer wins over quiz display; quiz returns on close
        quizA.setVisible (false); quizB.setVisible (false);
    }
    else if (quizState == 1)
    { quizA.setVisible (true); quizB.setVisible (true); }
    if (quizState != 1 || open)
    {
        if (quizState != 1)
            for (auto* b : { &addBtn, &undoBtn, &snapBtn, &reverbBtn, &wateryBtn, &textMinusBtn, &textPlusBtn })
                b->setVisible (true);
            quizA.setVisible (false); quizB.setVisible (false);
        juce::String text;
        if (open)
        {
            text = proc.smartEarStatus() + "\n" + proc.whySteps().joinIntoString ("\n");
            auto sug = proc.suggestions();
            text += "\nSMART EAR SUGGESTS (ADD plays proof):";
            for (int i = 0; i < (int) sug.size(); ++i)
                text += "\n" + juce::String (i + 1) + ". " + sug[(size_t) i].title
                      + " - why: " + sug[(size_t) i].why + ".";
        }
        else
        { auto sug = proc.suggestions();
          text = proc.smartEarStatus() + "\n" + proc.producerLine();
          if (! sug.empty())
              text += "\nADD 1: " + sug[0].title + " - why: " + sug[0].why + "."; }
        if (teacher.getText() != text) teacher.setText (text, juce::dontSendNotification);
    }
    repaint();
}
void GuttaSlicerEditor::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    float W = r.getWidth(), H = r.getHeight(), s = textScaleForTest();
    g.setColour (panel); g.fillRect (r);
    g.setColour (outline); g.drawRoundedRectangle (r.reduced (3.0f), 12.0f, 2.0f);
    g.setColour (juce::Colours::black);
    g.drawRoundedRectangle (r.reduced (1.5f), 13.0f, 1.2f);
    // header: gold crown + GUTTA (bold) Slicer (kitchen script, red)
    float hx = W * 0.022f, hy = H * 0.018f;
    juce::Path crown;
    float cw = 34.0f * s, chh = 20.0f * s;
    crown.startNewSubPath (hx, hy + chh);
    crown.lineTo (hx, hy + chh * 0.35f); crown.lineTo (hx + cw * 0.28f, hy + chh * 0.70f);
    crown.lineTo (hx + cw * 0.50f, hy); crown.lineTo (hx + cw * 0.72f, hy + chh * 0.70f);
    crown.lineTo (hx + cw, hy + chh * 0.35f); crown.lineTo (hx + cw, hy + chh);
    crown.closeSubPath();
    g.setColour (gold); g.fillPath (crown);
    g.setColour (white); g.setFont (boldFont (30.0f * s));
    g.drawText ("GUTTA", (int) (hx + cw + 8), (int) hy - 4, (int) (W * 0.20f), (int) (H * 0.070f),
                juce::Justification::centredLeft);
    g.setColour (red); g.setFont (kitchenScript (36.0f * s));
    g.drawText ("Slicer", (int) (hx + cw + W * 0.155f), (int) hy - 8, (int) (W * 0.20f), (int) (H * 0.080f),
                juce::Justification::centredLeft);
    g.setColour (white); g.setFont (boldFont (15.0f * s));
    g.drawText ("CHOP THE EXACT WORD", (int) (W * 0.60f), (int) hy, (int) (W * 0.378f), (int) (H * 0.036f),
                juce::Justification::centredRight);
    g.setColour (gray); g.setFont (juce::Font (juce::FontOptions (12.5f * s)));
    g.drawText ("stutter + reverse - 2056", (int) (W * 0.60f), (int) (hy + H * 0.036f),
                (int) (W * 0.378f), (int) (H * 0.032f), juce::Justification::centredRight);
    // A/B loudness-matched (manual + Producer step 8 say it)
    // waveform deck: black, gray outline, red wave, white word in dark-red block
    auto w = waveRect.toFloat();
    g.setColour (deck); g.fillRoundedRectangle (w, 10.0f);
    g.setColour (outline); g.drawRoundedRectangle (w, 10.0f, 1.6f);
    {   // beat grid: lines on the exact tempo divisions SNAP uses
        double gridFrac = proc.gridMs() / (P::captureSeconds * 1000.0);
        if (gridFrac > 0.002)
            for (double f = gridFrac; f < 1.0; f += gridFrac)
            { float x = w.getX() + (float) f * w.getWidth();
              g.setColour (gray.withAlpha (proc.snapOn() ? 0.30f : 0.14f));
              g.fillRect (x, w.getY() + 4, 1.0f, w.getHeight() - 8); }
    }
    float startFrac = proc.isWordLocked() ? proc.lockedWordStart()
                    : proc.apvts.getRawParameterValue ("start")->load();
    float lenFrac = (proc.isWordLocked() ? proc.lockedWordLengthMs()
                    : proc.apvts.getRawParameterValue ("length")->load())
                    / ((float) P::captureSeconds * 1000.0f);
    juce::Rectangle<float> sel;
    if (proc.isFrozen())
    {
        float selW = juce::jmax (26.0f, lenFrac * w.getWidth());
        float selX = juce::jlimit (w.getX(), w.getRight() - selW,
                                   w.getX() + startFrac * w.getWidth() - (selW - lenFrac * w.getWidth()) * 0.5f);
        sel = { selX, w.getY() + 6, selW, w.getHeight() - 12 };
        g.setColour (juce::Colour (0xff6d0d18)); g.fillRect (sel);
    }
    float mid = w.getCentreY();
    for (int i = 0; i < P::numBins; ++i)
    {
        float x = w.getX() + 6 + (w.getWidth() - 12) * i / P::numBins;
        float h = juce::jlimit (1.0f, w.getHeight() * 0.40f,
                                std::sqrt (proc.peakBin (i)) * w.getHeight() * 0.62f);
        bool inSel = proc.isFrozen() && x >= sel.getX() && x <= sel.getRight();
        g.setColour (inSel ? white : red.withAlpha (0.92f));
        g.drawVerticalLine ((int) x, mid - h, mid + h);
    }
    if (proc.isWordLocked()) { g.setColour (gold); g.drawRect (sel, 2.5f); }
    if (proc.chopActive())
    { g.setColour (white); float x = w.getX() + proc.chopProgress() * w.getWidth();
      g.fillRect (x - 1.5f, w.getY() + 4, 3.0f, w.getHeight() - 8); }
    // CHOP / REVERSE inside the waveform control
    g.setColour (red); g.setFont (boldFont (14.0f * s));
    g.drawText ("CHOP", waveRect.getX() + (int) (W * 0.13f), waveRect.getY() + 6,
                (int) (W * 0.12f), (int) (H * 0.032f), juce::Justification::centred);
    g.setColour (gray); g.setFont (juce::Font (juce::FontOptions (11.5f * s)));
    g.drawText ("the exact word", waveRect.getX() + (int) (W * 0.13f), waveRect.getY() + 6 + (int) (H * 0.032f),
                (int) (W * 0.12f), (int) (H * 0.028f), juce::Justification::centred);
    g.setColour (red); g.setFont (boldFont (14.0f * s));
    g.drawText ("REVERSE", waveRect.getRight() - (int) (W * 0.16f), waveRect.getY() + 6,
                (int) (W * 0.14f), (int) (H * 0.032f), juce::Justification::centred);
    g.setColour (gray); g.setFont (juce::Font (juce::FontOptions (11.5f * s)));
    g.drawText ("flip it back", waveRect.getRight() - (int) (W * 0.16f), waveRect.getY() + 6 + (int) (H * 0.032f),
                (int) (W * 0.14f), (int) (H * 0.028f), juce::Justification::centred);
    g.setColour (gray); g.setFont (juce::Font (juce::FontOptions (11.5f * s)));
    g.drawText (proc.isWordLocked()
                    ? "WORD LOCKED " + juce::String ((int) std::round (proc.lockedWordLengthMs()))
                      + "ms - CHOP does just this word"
                    : "click / drag the exact word - let go to lock it, then CHOP",
                waveRect.getX() + 10, waveRect.getBottom() - (int) (H * 0.034f),
                waveRect.getWidth() - 20, (int) (H * 0.030f), juce::Justification::centredLeft);
    // levels
    auto lv = levelsRect.toFloat();
    g.setColour (deck); g.fillRoundedRectangle (lv, 10.0f);
    g.setColour (outline); g.drawRoundedRectangle (lv, 10.0f, 1.6f);
    g.setColour (amber); g.setFont (boldFont (14.0f * s));
    g.drawText ("LEVELS", levelsRect.getX(), levelsRect.getY() + 6,
                levelsRect.getWidth(), (int) (H * 0.034f), juce::Justification::centred);
    float levels[2] = { proc.inLevelDb.load(), proc.outLevelDb.load() };
    const char* levelNames[2] = { "IN", "OUT" };
    for (int c = 0; c < 2; ++c)
    {
        float bx = lv.getX() + lv.getWidth() * (c == 0 ? 0.16f : 0.58f);
        float bw2 = lv.getWidth() * 0.26f;
        float top = lv.getY() + H * 0.052f, bot = lv.getBottom() - H * 0.052f;
        int segs = 22;
        for (int i = 0; i < segs; ++i)
        {
            float segDb = -24.0f + 24.0f * i / (segs - 1);
            float y = bot - (bot - top) * i / segs;
            bool lit = levels[c] >= segDb;
            g.setColour (! lit ? juce::Colour (0xff3d434b)
                         : segDb > -3.0f ? red : segDb > -7.0f ? amber : green);
            g.fillRoundedRectangle (bx, y - (bot - top) / segs * 0.62f, bw2,
                                    (bot - top) / segs * 0.62f, 2.0f);
        }
        g.setColour (white); g.setFont (boldFont (13.0f * s));
        g.drawText (levelNames[c], (int) bx - 8, levelsRect.getBottom() - (int) (H * 0.042f),
                    (int) bw2 + 16, (int) (H * 0.034f), juce::Justification::centred);
    }
    g.setColour (gray); g.setFont (juce::Font (juce::FontOptions (10.5f * s)));
    for (auto db : { 0, -6, -12, -24 })
    {
        float y = (lv.getBottom() - H * 0.052f)
                - ((lv.getBottom() - H * 0.052f) - (lv.getY() + H * 0.052f)) * (db + 24) / 24.0f;
        g.drawText (juce::String (db), levelsRect.getX() + 2, (int) y - 7, 26, 14,
                    juce::Justification::centredRight);
    }

    if (! open)
    {
        g.setColour (red); g.setFont (boldFont (14.0f * s));
        g.drawText ("SET THE CHOP", (int) (W * 0.022f), (int) (H * 0.450f),
                    (int) (W * 0.25f), (int) (H * 0.030f), juce::Justification::centredLeft);
        g.setColour (gray); g.setFont (juce::Font (juce::FontOptions (11.5f * s)));
        g.drawText ("double-tap a knob to take control", (int) (W * 0.62f), (int) (H * 0.450f),
                    (int) (W * 0.358f), (int) (H * 0.030f), juce::Justification::centredRight);
        int kw = (getWidth() - 2 * (int) (W * 0.022f)) / P::NumKnobs;
        g.setColour (gray.withAlpha (0.45f));
        for (int k = 1; k < P::NumKnobs; ++k)
        { int x = (int) (W * 0.022f) + k * kw;
          g.fillRect ((float) x, H * 0.482f, 1.0f, H * 0.248f); }
    }
    else
    {
        auto ov = juce::Rectangle<float> (W * 0.022f, H * 0.450f, W * 0.956f, H * 0.372f);
        g.setColour (header); g.fillRoundedRectangle (ov, 10.0f);
        g.setColour (outline); g.drawRoundedRectangle (ov, 10.0f, 1.6f);
        g.setColour (red); g.setFont (boldFont (14.0f * s));
        g.drawText ("CLASS IS IN SESSION - NUMBERED WHY", (int) ov.getX() + 14, (int) ov.getY() + 4,
                    (int) ov.getWidth() - 28, (int) (H * 0.030f), juce::Justification::centredLeft);
    }
    // producer box
    auto pr = producerRect.toFloat();
    g.setColour (header); g.fillRoundedRectangle (pr, 10.0f);
    g.setColour (outline); g.drawRoundedRectangle (pr, 10.0f, 1.6f);
    g.setColour (red); g.fillRect (pr.getX(), pr.getY() + 6, 5.0f, pr.getHeight() - 12);
    g.setColour (white); g.setFont (boldFont (15.0f * s));
    g.drawText ("PRODUCER IN THE ROOM", producerRect.getX() + 14, producerRect.getY() + 5,
                (int) (W * 0.38f), (int) (H * 0.034f), juce::Justification::centredLeft);
    auto pill = juce::Rectangle<float> (W * 0.475f, producerRect.getY() + 7,
                                        W * 0.300f, H * 0.054f);
    g.setColour (deck); g.fillRoundedRectangle (pill, pill.getHeight() * 0.45f);
    g.setColour (ringGray); g.drawRoundedRectangle (pill, pill.getHeight() * 0.45f, 1.2f);
}
