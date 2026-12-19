#include "PluginEditor.h"
#include "PreciseFont.h"
#include <cmath>

// Final Boss gray/black/red (bundle law) — no burgundy, no yellow rings.
static const juce::Colour bgTop { 0xff30353a }, bgBot { 0xff222428 },
    panel { 0xff14161a }, panelEdge { 0xff4a5058 }, red { 0xffe01e2b },
    gold { 0xfff2b33d }, cream { 0xfffff3d6 }, dim { 0xff9aa3ad },
    green { 0xff35d461 }, white { 0xffffffff };

static juce::Font scriptFont (float h)
{
    static juce::Typeface::Ptr face = []
    {
        juce::MemoryOutputStream mos;
        juce::Base64::convertFromBase64 (mos, preciseFontBase64);
        return juce::Typeface::createSystemTypefaceFor (mos.getData(), mos.getDataSize());
    }();
    return juce::Font (juce::FontOptions (face).withHeight (h));
}

struct GuttaPreciseCutEditor::Look : juce::LookAndFeel_V4
{
    // Black Boss knob cap sliding side-to-side on a line. No arcade bars.
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h,
                           float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider& sl) override
    {
        float cy = (float) y + h * 0.5f;
        bool wide = w > 160; // BREATHE / OUTPUT long lines
        g.setColour (juce::Colour (0xff0c0d10));
        g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) w, 4.0f, 2.0f);
        if (wide) // BREATHE + OUTPUT bipolar: fill from 0 in the middle
        {
            float zx = (float) x + (float) w * (float) sl.valueToProportionOfLength (0.0);
            g.setColour (red);
            g.fillRoundedRectangle (juce::jmin (zx, pos), cy - 2.0f, std::abs (pos - zx), 4.0f, 2.0f);
            g.setColour (cream);
            g.fillRect (zx - 1.0f, cy - 7.0f, 2.0f, 14.0f); // zero seat tick, middle
        }
        else if (! wide)
        {
            float zx = (float) x + (float) w * (float) sl.valueToProportionOfLength (0.0);
            g.setColour (red.withAlpha (0.85f));
            g.fillRoundedRectangle (juce::jmin (zx, pos), cy - 2.0f, std::abs (pos - zx), 4.0f, 2.0f);
            g.setColour (dim);
            g.fillRect (zx - 1.0f, cy - 6.0f, 2.0f, 12.0f);
        }
        float r = wide ? 13.0f : 15.0f;
        auto cap = juce::Rectangle<float> (pos - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colour (0xff0a0a0c));
        g.fillEllipse (cap.expanded (2.0f));
        juce::ColourGradient grad (juce::Colour (0xff3a3f46), cap.getX(), cap.getY(),
                                   juce::Colour (0xff101114), cap.getX(), cap.getBottom(), false);
        g.setGradientFill (grad);
        g.fillEllipse (cap);
        g.setColour (red);
        g.drawEllipse (cap, 2.2f);
        // pointer line, seated like a Boss knob
        double ang = -2.35 + 4.7 * sl.valueToProportionOfLength (sl.getValue());
        g.setColour (cream);
        g.drawLine (pos, cy, pos + (float) std::sin (ang) * (r - 4.0f),
                    cy - (float) std::cos (ang) * (r - 4.0f), 2.4f);
        g.setColour (juce::Colour (0xff050506));
        g.fillEllipse (pos - 3.0f, cy - 3.0f, 6.0f, 6.0f);
    }
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int,
                       juce::ComboBox&) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f);
        g.setColour (juce::Colour (0xff191c20));
        g.fillRoundedRectangle (r, 7.0f);
        g.setColour (panelEdge);
        g.drawRoundedRectangle (r, 7.0f, 1.2f);
        juce::Path tri;
        float tx = (float) w - 22.0f, ty = h * 0.5f;
        tri.addTriangle (tx - 6.0f, ty - 3.5f, tx + 6.0f, ty - 3.5f, tx, ty + 4.5f);
        g.setColour (dim);
        g.fillPath (tri);
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override
    { return juce::Font (juce::FontOptions (15.0f, juce::Font::bold)); }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    { label.setBounds (12, 0, box.getWidth() - 40, box.getHeight()); }
};

GuttaPreciseCutEditor::GuttaPreciseCutEditor (GuttaPreciseCutProcessor& p)
    : AudioProcessorEditor (&p), proc (p), look (std::make_unique<Look>())
{
    setOpaque (true); // paint() fills the whole face opaque
    setLookAndFeel (look.get());
    auto setupSlider = [this] (juce::Slider& s, const char* id, bool valueBelow)
    {
        s.setName (id);
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (valueBelow ? juce::Slider::TextBoxBelow : juce::Slider::TextBoxRight,
                           false, 56, 16);
        s.setColour (juce::Slider::textBoxTextColourId, cream);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (s);
    };
    for (int b = 0; b < GuttaPreciseCutProcessor::NumBands; ++b)
    {
        setupSlider (knobs[b], GuttaPreciseCutProcessor::bandId (b), true);
        knobs[b].setColour (juce::Slider::textBoxTextColourId,
                            b < 3 ? red.brighter (0.3f) : cream); // static, was in paint()
        att[b] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            proc.apvts, GuttaPreciseCutProcessor::bandId (b), knobs[b]);
    }
    setupSlider (breathe, "breathe", false);
    setupSlider (output, "output", false);
    attBreathe = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "breathe", breathe);
    attOutput  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "output", output);

    for (int i = 0; i < GuttaPreciseCutProcessor::numPresets; ++i)
        presetBox.addItem (GuttaPreciseCutProcessor::presetName (i), i + 1);
    presetBox.setColour (juce::ComboBox::textColourId, white);
    presetBox.onChange = [this]
    {
        int idx = presetBox.getSelectedId() - 1;
        // Mashing ANY preset (same one too): knobs line ZERO, A/red
        // waiting. Only LEARN sets them. Never preset-set on choice.
        if (idx >= 0) { lastPreset = idx; proc.applyPreset (idx); }
    };
    lastPreset = (int) proc.apvts.getRawParameterValue ("preset")->load();
    presetBox.setSelectedId (lastPreset + 1, juce::dontSendNotification);
    addAndMakeVisible (presetBox);

    auto styleBtn = [this] (juce::TextButton& btn)
    {
        btn.setColour (juce::TextButton::textColourOffId, white);
        btn.setColour (juce::TextButton::textColourOnId, white);
        addAndMakeVisible (btn);
    };
    styleBtn (aBtn); styleBtn (bBtn); styleBtn (zeroBtn); styleBtn (learnBtn); styleBtn (openBtn);
    styleBtn (quizBtnA); styleBtn (quizBtnB);
    quizBtnA.setVisible (false); quizBtnB.setVisible (false);
    styleBtn (producerUpBtn); styleBtn (producerDownBtn);
    producerUpBtn.setVisible (false); producerDownBtn.setVisible (false);
    producerUpBtn.onClick = [this] { scrollProducerBy (-17.0f); };
    producerDownBtn.onClick = [this] { scrollProducerBy (17.0f); };
    // SOLO each band/function like Final Boss: hear it alone, clear,
    // pop-free; solo never changes learned numbers. Pressing solo
    // flips B live and opens that move's WHY lesson.
    auto setupSolo = [this] (juce::TextButton& btn, const char* text, int soloId, int why)
    {
        btn.setButtonText (text);
        btn.setColour (juce::TextButton::textColourOffId, white);
        btn.setColour (juce::TextButton::textColourOnId, white);
        btn.onClick = [this, soloId, why]
        {
            bool clearing = proc.solo.load() == soloId;
            proc.setSolo (clearing ? -1 : soloId);
            if (! clearing)
            {
                if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
                whyIdx = why; whyTick = 0; producerScroll = 0.0f;
                if (proc.learnState.load() == 2) { covered = false; proc.editorCovered = 0; }
            }
            refreshFace();
        };
        addAndMakeVisible (btn);
    };
    for (int b = 0; b < GuttaPreciseCutProcessor::NumBands; ++b)
        setupSolo (soloBtns[b], "SOLO", b, b + 1); // WHY lessons: 0 gain, 1..7 bands
    setupSolo (breatheSoloBtn, "S", GuttaPreciseCutProcessor::SoloBreathe, 8);
    setupSolo (sc1SoloBtn, "S", GuttaPreciseCutProcessor::SoloSc1, 9);
    setupSolo (sc2SoloBtn, "S", GuttaPreciseCutProcessor::SoloSc2, 10);
    auto answerQuiz = [this] (int picked)
    {
        if (! quizFace || quizAnswered >= 0) return;
        quizPicked = picked;
        quizAnswered = (picked == quizCorrect) ? 1 : 0;
        quizReveal = 0.0f; // answer was faded/hidden pending - now it pops back
        refreshFace();
    };
    quizBtnA.onClick = [answerQuiz] { answerQuiz (0); };
    quizBtnB.onClick = [answerQuiz] { answerQuiz (1); };
    zeroBtn.onClick = [this]
    {
        // ZERO law: everything zero/A/LEARN red waiting, cover back
        // on, quiz cleared. Only LEARN sets the numbers again.
        covered = true; proc.editorCovered = 1;
        quizFace = false; quizIdx = -1; quizAnswered = -1; quizPicked = -1; quizReveal = 0.0f; whyIdx = 0;
        producerScroll = 0.0f; producerManual = false; producerDragging = false;
        quizBtnA.setVisible (false); quizBtnB.setVisible (false);
        proc.zeroAll();
        refreshFace();
    };
    aBtn.onClick = [this] { if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f); refreshFace(); };
    bBtn.onClick = [this] { if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f); refreshFace(); };
    learnBtn.onClick = [this]
    {
        covered = true; proc.editorCovered = 1; // cover goes back on while he works
        quizFace = false; quizIdx = -1; quizAnswered = -1; quizPicked = -1; quizReveal = 0.0f; whyIdx = 0;
        producerScroll = 0.0f; producerManual = false; producerDragging = false;
        quizBtnA.setVisible (false); quizBtnB.setVisible (false);
        proc.startLearn();
        if (auto* par = proc.apvts.getParameter ("learn")) par->setValueNotifyingHost (1.0f);
        refreshFace();
    };
    covered = proc.editorCovered.load() != 0; // reopen exactly as left
    openBtn.onClick = [this]
    {
        // Quiz up + no answer yet: cannot OPEN. Answer first.
        if (quizIdx >= 0 && quizAnswered < 0 && covered) return;
        if (proc.learnState.load() == 2)
        { covered = ! covered; proc.editorCovered = covered ? 1 : 0; refreshFace(); }
    };
    setResizable (true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (840.0 / 525.0);
    setResizeLimits (672, 420, 1050, 656); // shrink to see DAW, grow but still fit 1280x800 + host chrome
    setSize (840, 525); // default leaves DAW visible on 1280x800, no dragging owed
    syncChildState();
    lastFace = makeFaceState(); faceValid = true; lastWidth = getWidth();
    startTimerHz (20); // poll only: repaint() below is dirty-rect, never full-face
}

GuttaPreciseCutEditor::~GuttaPreciseCutEditor()
{ // window-fix: stopTimer() was missing here (Rescue had it) -- timer
  // first, preset popup down, then the shipped solo/look cleanup.
    stopTimer();
    presetBox.hidePopup();
    proc.setSolo (-1); setLookAndFeel (nullptr); // closing face clears solo, never saved
}

// window-fix (bench): LUNA owns the plugin window -- the editor cannot
// close itself on a song switch. What it CAN do: stop its timer, drop
// its preset popup and stop repainting the moment the host
// hides/detaches it, and come back fresh (no stale skin) when shown.
void GuttaPreciseCutEditor::syncTimerToVisibility()
{
    // Host told JUCE we are gone (own visibility off, or detached with
    // no peer): stop + drop popup. Re-show then MUST come back through
    // setVisible/attach, which fires these hooks and restarts us.
    if (! isVisible() || (getParentComponent() == nullptr && getPeer() == nullptr))
    {
        editorShowing = false;
        stopTimer();
        presetBox.hidePopup(); // preset list dies with the window
        producerDragging = false; producerDragMoved = false;
        return;
    }
    // Attached + visible flag on: timer runs; the isShowing() gate in
    // timerCallback covers peer-not-created-yet / peer-only-hidden, so
    // a later native re-show (no JUCE event) can never freeze the face.
    if (! isTimerRunning()) startTimerHz (20);
    if (isShowing() && ! editorShowing)
    {
        editorShowing = true;
        faceValid = false; // next tick: ONE full repaint, then dirty-only
    }
    else if (! isShowing())
    {
        editorShowing = false;
    }
}
void GuttaPreciseCutEditor::visibilityChanged() { syncTimerToVisibility(); }
void GuttaPreciseCutEditor::parentHierarchyChanged() { syncTimerToVisibility(); }

void GuttaPreciseCutEditor::timerCallback()
{
    // window-fix paint gate: host may hide the native window without
    // telling JUCE (peer-only hide) -- then no poll, no child mutation,
    // no repaint, no lesson/quiz advance while hidden. Do NOT
    // stopTimer() here: a peer-only re-show fires no JUCE event to
    // restart it and the face would freeze. visibilityChanged /
    // parentHierarchyChanged stop/start it when the host tells JUCE.
    if (! isShowing()) return;
    int preset = (int) proc.apvts.getRawParameterValue ("preset")->load();
    if (preset != lastPreset)
    {
        lastPreset = preset;
        presetBox.setSelectedId (preset + 1, juce::dontSendNotification);
    }
    // Pill shows the detected genre: AUTO · GUTTA RAP
    auto autoText = juce::String ("AUTO - ")
        + GuttaPreciseCutProcessor::presetName (juce::jlimit (1, 3, proc.detectedGenre.load()));
    if (presetBox.getItemText (0) != autoText)
    {
        presetBox.changeItemText (1, autoText);
        if (preset == 0) // changeItemText does not refresh closed label
            presetBox.setText (autoText, juce::dontSendNotification);
        presetBox.repaint();
    }
    if (quizAnswered >= 0 && quizReveal < 1.0f)
        quizReveal = juce::jmin (1.0f, quizReveal + 0.18f); // pops back in ~0.3s
    bool producerOpen = ! covered && proc.learnState.load() == 2;
    if (producerOpen && ! producerManual && ++whyTick >= 160)
    { whyTick = 0; whyIdx = (whyIdx + 1) % 12; producerScroll = 0.0f; }
    syncChildState();
    auto now = makeFaceState();
    if (! faceValid || getWidth() != lastWidth)
    {
        requestFullRepaint();
    }
    else
    {
        auto& o = lastFace;
        bool top = now.ab != o.ab || now.ls != o.ls || now.progressPct != o.progressPct
                || now.solo != o.solo || now.tryBlocked != o.tryBlocked;
        bool eq = now.solo != o.solo || now.sc1 != o.sc1 || now.sc2 != o.sc2;
        bool levels = now.inQ != o.inQ || now.outQ != o.outQ || now.ls != o.ls
                || now.quizFace != o.quizFace || now.quizIdx != o.quizIdx
                || now.quizAnswered != o.quizAnswered || now.quizPicked != o.quizPicked;
        bool knobsDirty = now.solo != o.solo;
        bool box = now.covered != o.covered || now.ls != o.ls || now.quizIdx != o.quizIdx
                || now.quizAnswered != o.quizAnswered || now.quizRevealQ != o.quizRevealQ
                || now.whyIdx != o.whyIdx || now.scrollQ != o.scrollQ;
        for (int b = 0; b < 7; ++b)
        {
            eq = eq || now.bandQ[b] != o.bandQ[b] || now.dynQ[b] != o.dynQ[b]
                      || now.params[b] != o.params[b];
            if (! now.covered) box = box || now.params[b] != o.params[b];
        }
        if (! now.covered) box = box || now.params[7] != o.params[7];
        if (top) requestRepaint (rect840 (0, 0, 840, 104));
        if (eq) requestRepaint (rect840 (18, 104, 612, 196));
        if (levels) requestRepaint (rect840 (644, 104, 178, 196));
        if (knobsDirty) requestRepaint (rect840 (0, 304, 840, 166));
        if (box) requestRepaint (rect840 (18, 470, 804, 55));
    }
    lastFace = now; faceValid = true; lastWidth = getWidth();
}

juce::Rectangle<int> GuttaPreciseCutEditor::rect840 (int x, int y, int w, int h) const
{
    float sc = getWidth() / 840.0f;
    return juce::Rectangle<int> ((int) (x * sc), (int) (y * sc),
                                 (int) std::ceil (w * sc), (int) std::ceil (h * sc))
               .expanded (2).getIntersection (getLocalBounds());
}
GuttaPreciseCutEditor::FaceState GuttaPreciseCutEditor::makeFaceState() const
{
    FaceState f;
    f.ab = proc.apvts.getRawParameterValue ("ab")->load() > 0.5f ? 1 : 0;
    f.ls = proc.learnState.load();
    f.progressPct = (int) (proc.learnProgress.load() * 100.0f);
    f.solo = proc.solo.load();
    f.sc1 = proc.apvts.getRawParameterValue ("sc1on")->load() > 0.5f ? 1 : 0;
    f.sc2 = proc.apvts.getRawParameterValue ("sc2on")->load() > 0.5f ? 1 : 0;
    f.covered = covered; f.quizFace = quizFace;
    f.tryBlocked = proc.tryBlocked.load();
    f.quizIdx = quizIdx; f.quizAnswered = quizAnswered; f.quizPicked = quizPicked;
    f.whyIdx = whyIdx;
    f.quizRevealQ = (int) std::round (quizReveal * 20.0f);
    f.scrollQ = (int) std::round (producerScroll);
    f.inQ = (int) std::round (proc.inLevelDb.load() * 4.0f);   // 0.25 dB meter steps
    f.outQ = (int) std::round (proc.outLevelDb.load() * 4.0f);
    for (int b = 0; b < 7; ++b)
    {
        f.bandQ[b] = (int) std::round (proc.bandLevelDb[b].load() * 2.0f); // 0.5 dB dot steps
        f.dynQ[b] = (int) std::round (proc.dynCutDb[b].load() * 10.0f);
        f.params[b] = proc.apvts.getRawParameterValue (
            GuttaPreciseCutProcessor::bandId (b))->load();
    }
    f.params[7] = proc.apvts.getRawParameterValue ("breathe")->load();
    f.params[8] = proc.apvts.getRawParameterValue ("output")->load();
    return f;
}
void GuttaPreciseCutEditor::refreshFace()
{
    syncChildState();
    requestFullRepaint(); // click-driven only, never the 20 Hz poll
    lastFace = makeFaceState(); faceValid = true; lastWidth = getWidth();
}
void GuttaPreciseCutEditor::syncChildState()
{
    bool carved = proc.apvts.getRawParameterValue ("ab")->load() > 0.5f;
    aBtn.setColour (juce::TextButton::buttonColourId, carved ? juce::Colour (0xff2a2e34) : red.darker (0.2f));
    bBtn.setColour (juce::TextButton::buttonColourId, carved ? green.darker (0.25f) : juce::Colour (0xff2a2e34));
    zeroBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a2e34));
    zeroBtn.setColour (juce::TextButton::textColourOffId, white);
    int ls = proc.learnState.load();
    int pct = (int) (proc.learnProgress.load() * 100.0f);
    if (ls != lastLearnTextState || (ls == 1 && pct != lastLearnTextPct))
    {
        lastLearnTextState = ls; lastLearnTextPct = pct;
        learnBtn.setButtonText (ls == 1 ? "LEARNING " + juce::String (pct) + "%"
                              : ls == 2 ? "LEARNED" : ls == 3 ? "NO SIGNAL" : "LEARN");
    }
    learnBtn.setColour (juce::TextButton::buttonColourId,
                        ls == 2 ? green.darker (0.3f) : ls == 1 ? juce::Colour (0xffd97a16) : red.darker (0.15f));
    auto quizColour = [this] (juce::TextButton& btn, int idx)
    {
        juce::Colour c = juce::Colour (0xff050506);
        if (quizAnswered >= 0 && quizPicked == idx)
            c = quizAnswered == 1 ? green.darker (0.35f) : red.darker (0.25f);
        btn.setColour (juce::TextButton::buttonColourId, c);
        btn.setColour (juce::TextButton::textColourOffId, white);
    };
    quizColour (quizBtnA, 0); quizColour (quizBtnB, 1);
    quizBtnA.setAlpha (quizAnswered >= 0 && quizPicked != 0 ? 0.45f : 1.0f);
    quizBtnB.setAlpha (quizAnswered >= 0 && quizPicked != 1 ? 0.45f : 1.0f);
    int curSolo = proc.solo.load();
    auto soloColour = [&] (juce::TextButton& btn, int id)
    {
        bool on = curSolo == id;
        btn.setColour (juce::TextButton::buttonColourId,
                       on ? gold.darker (0.25f) : juce::Colour (0xff2a2e34));
        btn.setColour (juce::TextButton::textColourOffId, on ? juce::Colour (0xff14161a) : dim);
    };
    for (int b = 0; b < 7; ++b) soloColour (soloBtns[b], b);
    soloColour (breatheSoloBtn, GuttaPreciseCutProcessor::SoloBreathe);
    soloColour (sc1SoloBtn, GuttaPreciseCutProcessor::SoloSc1);
    soloColour (sc2SoloBtn, GuttaPreciseCutProcessor::SoloSc2);
    bool producerOpen = ! covered && ls == 2;
    producerUpBtn.setVisible (producerOpen);
    producerDownBtn.setVisible (producerOpen);
    producerUpBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a2e34));
    producerDownBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a2e34));
    openBtn.setButtonText (! covered ? "COVER"
                           : quizIdx >= 0 && quizAnswered < 0 ? "ANSWER FIRST"
                           : quizAnswered == 0 ? "PRESS OPEN" : ls == 2 ? "OPEN!" : "OPEN");
    openBtn.setEnabled (! (quizIdx >= 0 && quizAnswered < 0 && covered));
    openBtn.setColour (juce::TextButton::buttonColourId,
                       quizIdx >= 0 && ls == 2 && covered
                           ? (quizAnswered == 1 ? green.darker (0.35f) : red.darker (0.15f))
                           : ls == 2 ? red.darker (0.15f) : juce::Colour (0xff2a2e34));
    openBtn.setColour (juce::TextButton::textColourOffId, ls == 2 ? white : dim);
}

void GuttaPreciseCutEditor::resized()
{
    float s = getWidth() / 840.0f;
    auto R = [s] (int x, int y, int w, int h)
    { return juce::Rectangle<int> ((int) (x * s), (int) (y * s), (int) (w * s), (int) (h * s)); };
    presetBox.setBounds (R (18, 58, 272, 34));
    aBtn.setBounds (R (306, 58, 34, 34));
    bBtn.setBounds (R (342, 58, 34, 34));
    zeroBtn.setBounds (R (546, 58, 88, 34)); // ZERO law, clear of A/B text and LEARN
    learnBtn.setBounds (R (650, 54, 172, 40));
    // 7 sliding knobs in LEARN order, one row, lines on paper
    for (int b = 0; b < GuttaPreciseCutProcessor::NumBands; ++b)
    {
        knobs[b].setBounds (R (18 + b * 116, 354, 104, 46));
        soloBtns[b].setBounds (R (18 + b * 116 + 30, 402, 44, 18)); // centered under its knob
    }
    breatheSoloBtn.setBounds (R (96, 424, 28, 34)); // right by BREATHE, clear of OUTPUT
    sc1SoloBtn.setBounds (R (138, 114, 22, 22));
    sc2SoloBtn.setBounds (R (488, 114, 22, 22));
    breathe.setBounds (R (128, 424, 244, 34));
    output.setBounds (R (492, 424, 262, 34));
    openBtn.setBounds (R (712, 478, 110, 34));
    producerUpBtn.setBounds (R (682, 473, 24, 19));
    producerDownBtn.setBounds (R (682, 493, 24, 19));
    quizBtnA.setBounds (R (658, 226, 150, 27)); // centered in quiz panel
    quizBtnB.setBounds (R (658, 258, 150, 27));
}


void GuttaPreciseCutEditor::mouseDown (const juce::MouseEvent& ev)
{
    float s = getWidth() / 840.0f;
    // SC1/SC2 pills are buttons: mash them, they light up and work.
    auto sc1R = juce::Rectangle<float> (30 * s, 114 * s, 104 * s, 22 * s);
    auto sc2R = juce::Rectangle<float> (514 * s, 114 * s, 104 * s, 22 * s);
    auto toggle = [this] (const char* id)
    {
        if (auto* par = proc.apvts.getParameter (id))
            par->setValueNotifyingHost (par->getValue() > 0.5f ? 0.0f : 1.0f);
        refreshFace();
    };
    if (sc1R.contains (ev.position)) { toggle ("sc1on"); return; }
    if (sc2R.contains (ev.position)) { toggle ("sc2on"); return; }
    auto boxR = juce::Rectangle<float> (18 * s, 470 * s, 660 * s, 44 * s);
    if (! covered && proc.learnState.load() == 2 && boxR.contains (ev.position))
    {
        producerDragging = true; producerDragMoved = false;
        producerDragStartY = ev.position.y / s;
        producerDragStartScroll = producerScroll;
        return;
    }
    auto dot = juce::Rectangle<float> (788 * s, 110 * s, 30 * s, 30 * s);
    if (! dot.contains (ev.position) || proc.learnState.load() != 2) return;
    if (quizFace) { quizFace = false; quizBtnA.setVisible (false); quizBtnB.setVisible (false); refreshFace(); return; }
    quizFace = true;
    // Teacher quiz: RANDOM question, fits this song/genre/move truthfully.
    // Every question is about an EQ move LEARN actually made/taught here.
    // Correct side shuffled too. No genre-guess, no fixed order.
    {
        auto& rng = juce::Random::getSystemRandom();
        int next = quizIdx;
        while (next == quizIdx) next = rng.nextInt (6);
        quizIdx = next;
    }
    quizAnswered = -1; quizPicked = -1; quizReveal = 0.0f; // answer faded/hidden pending, no answer on front page
    covered = true; proc.editorCovered = 1;
    auto val = [this] (int b)
    { return proc.apvts.getRawParameterValue (GuttaPreciseCutProcessor::bandId (b))->load(); };
    int heard = juce::jlimit (1, 3, proc.detectedGenre.load());
    juce::String genre = GuttaPreciseCutProcessor::presetName (heard);
    int bigCut = 0; for (int b = 1; b < 3; ++b) if (val (b) < val (bigCut)) bigCut = b;
    int bigBoost = 3; for (int b = 4; b < 7; ++b) if (val (b) > val (bigBoost)) bigBoost = b;
    auto freqText = [] (int b)
    {
        float f = GuttaPreciseCutProcessor::bandFreq (b);
        return f >= 1000.0f ? juce::String (f / 1000.0f, 1) + " kHz"
                            : juce::String ((int) f) + " Hz";
    };
    juce::String right, wrong, why;
    if (quizIdx == 0)
    {
        int other = (bigCut + 1) % 3;
        quizQ = "QUIZ: which one did I cut the most?";
        right = GuttaPreciseCutProcessor::bandName (bigCut);
        wrong = GuttaPreciseCutProcessor::bandName (other);
        why = right + " at " + juce::String (val (bigCut), 1) + " - I cut first, always.";
    }
    else if (quizIdx == 1)
    {
        quizQ = "QUIZ: did I turn AIR up before I cut MUD?";
        right = "NO"; wrong = "YES";
        why = "never. Rule 1 - cut first, then turn up.";
    }
    else if (quizIdx == 2)
    {
        int other = (bigCut + 1) % 3;
        quizQ = "QUIZ: what frequency did we cut in this genre?";
        right = freqText (bigCut);
        wrong = freqText (other);
        why = right + " (" + GuttaPreciseCutProcessor::bandName (bigCut) + " "
            + juce::String (val (bigCut), 1) + ") in " + genre + ".";
    }
    else if (quizIdx == 3)
    {
        int other = 3 + (bigBoost - 3 + 1) % 4;
        quizQ = "QUIZ: after cutting, which one did I turn up most?";
        right = GuttaPreciseCutProcessor::bandName (bigBoost);
        wrong = GuttaPreciseCutProcessor::bandName (other);
        why = right + " at +" + juce::String (val (bigBoost), 1)
            + " in " + genre + " - turn up last, taste it.";
    }
    else if (quizIdx == 4)
    {
        float breathe = proc.apvts.getRawParameterValue ("breathe")->load();
        float decoy = breathe >= 5.0f ? breathe - 4.0f : breathe + 4.0f;
        quizQ = "QUIZ: how much BREATHE did I set? Look at the knob.";
        right = juce::String (breathe, 1);
        wrong = juce::String (decoy, 1);
        why = "BREATHE " + right + " - fits this song, not maxed out.";
    }
    else
    {
        quizQ = "QUIZ: what did I do first, before the EQ?";
        right = "Turned peak down to about -12";
        wrong = "Turned peak up to 0";
        why = "peak " + juce::String (proc.learnPeakDb.load(), 1) + " staged "
            + juce::String (proc.stageDb.load(), 1) + " first, then I cut, then I turned up.";
    }
    // Shuffle which side is right; answer text names the true side.
    quizCorrect = juce::Random::getSystemRandom().nextBool() ? 1 : 0;
    quizChoiceA = quizCorrect == 0 ? right : wrong;
    quizChoiceB = quizCorrect == 1 ? right : wrong;
    quizA = juce::String ("ANSWER: ") + (quizCorrect == 0 ? "A" : "B") + " - " + why;
    quizBtnA.setButtonText ("A: " + quizChoiceA);
    quizBtnB.setButtonText ("B: " + quizChoiceB);
    quizBtnA.setVisible (true); quizBtnB.setVisible (true);
    refreshFace();
}


juce::String GuttaPreciseCutEditor::producerPageText()
{
    if (proc.learnState.load() != 2) return proc.teacherLine();
    auto lessons = proc.whyLessons();
    int idx = juce::jlimit (0, lessons.size() - 1, whyIdx);
    juce::String page = lessons[idx] + "  [WHY " + juce::String (idx + 1) + "/"
        + juce::String (lessons.size()) + " - scratch/scroll to read, tap box for next]";
    if (quizIdx >= 0 && quizAnswered >= 0)
        page = (quizAnswered == 1 ? "RIGHT! " : "WRONG - ") + quizA + " | " + page;
    return page;
}
float GuttaPreciseCutEditor::producerTextHeight()
{
    juce::AttributedString as;
    as.setJustification (juce::Justification::topLeft);
    as.append (producerPageText(), juce::Font (juce::FontOptions (producerFontHeight())), juce::Colours::white);
    juce::TextLayout layout;
    layout.createLayout (as, 632.0f);
    return layout.getHeight();
}
void GuttaPreciseCutEditor::scrollProducerBy (float delta)
{
    if (covered || proc.learnState.load() != 2) return;
    float maxScroll = juce::jmax (0.0f, producerTextHeight() - 22.0f);
    producerScroll = juce::jlimit (0.0f, maxScroll, producerScroll + delta);
    producerManual = true;
    whyTick = 0;
    syncChildState();
    requestRepaint (rect840 (18, 470, 804, 55));
    lastFace = makeFaceState(); faceValid = true;
}
void GuttaPreciseCutEditor::mouseDrag (const juce::MouseEvent& ev)
{
    if (! producerDragging) return;
    float s = getWidth() / 840.0f;
    float dy = ev.position.y / s - producerDragStartY;
    if (std::abs (dy) > 4.0f) producerDragMoved = true;
    if (producerDragMoved)
    {
        float target = producerDragStartScroll - dy;
        scrollProducerBy (target - producerScroll);
    }
}
void GuttaPreciseCutEditor::mouseUp (const juce::MouseEvent&)
{
    if (! producerDragging) return;
    producerDragging = false;
    if (! producerDragMoved && ! covered && proc.learnState.load() == 2)
    { whyIdx = (whyIdx + 1) % 12; whyTick = 0; producerScroll = 0.0f; refreshFace(); }
}
void GuttaPreciseCutEditor::mouseWheelMove (const juce::MouseEvent& ev, const juce::MouseWheelDetails& wheel)
{
    float s = getWidth() / 840.0f;
    auto boxR = juce::Rectangle<float> (18 * s, 470 * s, 688 * s, 44 * s);
    if (! covered && proc.learnState.load() == 2 && boxR.contains (ev.position))
        scrollProducerBy (-wheel.deltaY * 42.0f);
    else
        AudioProcessorEditor::mouseWheelMove (ev, wheel);
}

void GuttaPreciseCutEditor::paint (juce::Graphics& g)
{
    ++paintCount; paintClipArea += (long long) g.getClipBounds().getWidth() * g.getClipBounds().getHeight();
    float s = getWidth() / 840.0f;
    g.addTransform (juce::AffineTransform::scale (s));
    auto full = juce::Rectangle<float> (0, 0, 840, 525);
    juce::ColourGradient bg (bgTop, 0, 0, bgBot, 0, 525, false);
    g.setGradientFill (bg);
    g.fillRect (full);
    g.setColour (red);
    g.fillRect (0.0f, 7.0f, 840.0f, 2.0f);
    g.setColour (panelEdge);
    g.drawRect (full.reduced (1.0f), 1.5f);

    // Crown + GUTTA even with crown, Precise Cut script down inside the box
    juce::Path crown;
    crown.startNewSubPath (18, 44); crown.lineTo (18, 24); crown.lineTo (28, 34);
    crown.lineTo (36, 18); crown.lineTo (44, 34); crown.lineTo (54, 24);
    crown.lineTo (54, 44); crown.closeSubPath();
    g.setColour (gold); g.fillPath (crown);
    g.fillRect (18.0f, 46.0f, 36.0f, 4.0f);
    g.setColour (white);
    g.setFont (juce::Font (juce::FontOptions (29.0f, juce::Font::bold)));
    g.drawText ("GUTTA", juce::Rectangle<float> (60, 16, 118, 34), juce::Justification::centredLeft);
    g.setColour (red);
    g.setFont (scriptFont (38.0f));
    g.drawText ("Precise Cut", juce::Rectangle<float> (180, 8, 170, 44), juce::Justification::centredLeft);
    g.setColour (white);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("CUT FIRST  -  THEN SEASON", juce::Rectangle<float> (560, 12, 262, 16), juce::Justification::centredRight);
    g.setColour (dim);
    g.setFont (juce::Font (juce::FontOptions (11.5f)));
    g.drawText (juce::String ("simple learning EQ  -  v") + GuttaPreciseCutProcessor::version, juce::Rectangle<float> (560, 30, 262, 15), juce::Justification::centredRight);
    if (GuttaPreciseCutProcessor::isTryCopy()) // try variant only; owner face frozen
    {
        g.setColour (gold); g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        g.drawText (proc.tryBlocked.load() ? "TRY COPY BLOCKED - talk to Gutta"
                                           : "TRY COPY - Javonta Cooper - no share",
                    juce::Rectangle<float> (360, 45, 282, 13), juce::Justification::centredRight);
    }
    g.drawText ("A original - B carved", juce::Rectangle<float> (384, 66, 150, 18), juce::Justification::centredLeft);

    // A / B / LEARN states (notes from the working plugins: red fresh,
    // orange learning, green learned and staying green)
    int ls = proc.learnState.load(); // child state synced in syncChildState(), paint draws only

    // ---- Dots-only 2078 EQ: dots jump truthfully with the real bands ----
    auto eq = juce::Rectangle<float> (18, 104, 612, 196);
    g.setColour (panel); g.fillRoundedRectangle (eq, 10.0f);
    g.setColour (panelEdge); g.drawRoundedRectangle (eq, 10.0f, 1.2f);
    static const int order[] = { 4, 3, 0, 1, 2, 5, 6 }; // PUNCH WARMTH MUD BOXY HARSH PRESENCE AIR
    const int cols = 34, rows = 9;
    for (int cx = 0; cx < cols; ++cx)
    {
        float t = cx / (float) (cols - 1);
        float lvl = 0.0f;
        for (int li = 0; li < 7; ++li)
        {
            int b = order[li];
            float bt = li / 6.0f;
            float w = std::exp (-std::pow ((t - bt) * 3.2f, 2.0f));
            float band = juce::jlimit (0.0f, 1.0f, (proc.bandLevelDb[b].load() + 52.0f) / 46.0f);
            // knob gain lifts/drops its dots too — dots never lie
            band = juce::jlimit (0.0f, 1.0f, band + proc.apvts.getRawParameterValue (
                        GuttaPreciseCutProcessor::bandId (b))->load() * 0.03f);
            lvl = juce::jmax (lvl, w * band);
        }
        for (int ry = 0; ry < rows; ++ry)
        {
            float x = eq.getX() + 26.0f + t * (eq.getWidth() - 52.0f);
            float y = eq.getY() + 34.0f + ry * 15.5f;
            float frac = 1.0f - ry / (float) (rows - 1); // 1 top .. 0 bottom
            bool lit = frac <= lvl * 1.05f;
            juce::Colour c = frac < 0.34f ? red : frac < 0.72f ? gold : cream;
            if (lit)
            {
                g.setColour (c.withAlpha (0.28f)); // 2078 glow
                g.fillEllipse (x - 6.0f, y - 6.0f, 12.0f, 12.0f);
                g.setColour (c);
                g.fillEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f);
                g.setColour (white.withAlpha (0.85f));
                g.fillEllipse (x - 1.2f, y - 1.2f, 2.4f, 2.4f);
            }
            else
            {
                g.setColour (juce::Colour (0xff2c3036));
                g.fillEllipse (x - 2.2f, y - 2.2f, 4.4f, 4.4f);
            }
        }
    }
    // SC pills + BASS BASE + band names (names teach, no frequency numbers)
    auto pill = [&g] (juce::Rectangle<float> r, const char* text, bool on)
    {
        // Mashed = lit up green, clear as day. Off = dim.
        g.setColour (on ? green.darker (0.45f) : juce::Colour (0xff1d2025));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (on ? green : panelEdge);
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, on ? 1.8f : 1.0f);
        if (on) { g.setColour (green.withAlpha (0.35f));
                  g.fillRoundedRectangle (r.expanded (3.0f), r.getHeight() * 0.5f); }
        g.setColour (on ? green.brighter (0.4f) : dim);
        g.fillEllipse (r.getX() + 9.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setColour (white); g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
        g.drawText (juce::String (text) + (on ? " ON" : ""), r.withTrimmedLeft (22.0f),
                    juce::Justification::centredLeft);
    };
    pill ({ eq.getX() + 12, eq.getY() + 10, 104, 22 }, "SC1 VOCAL",
          proc.apvts.getRawParameterValue ("sc1on")->load() > 0.5f);
    pill ({ eq.getRight() - 116, eq.getY() + 10, 104, 22 }, "SC2 KICK",
          proc.apvts.getRawParameterValue ("sc2on")->load() > 0.5f);
    // SC carve meters: bar under each pill moves with the actual cut
    // (dB), so working is visible, not just audible.
    auto scMeter = [&] (juce::Rectangle<float> r, float cutDb, bool on)
    {
        auto bar = juce::Rectangle<float> (r.getX() + 10, r.getBottom() + 3, r.getWidth() - 20, 4);
        g.setColour (juce::Colour (0xff1d2025)); g.fillRoundedRectangle (bar, 2.0f);
        float frac = on ? juce::jlimit (0.0f, 1.0f, -cutDb / 6.0f) : 0.0f;
        if (frac > 0.01f) { g.setColour (green); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 2.0f); }
    };
    scMeter ({ eq.getX() + 12, eq.getY() + 10, 104, 22 }, proc.dynCutDb[5].load(),
             proc.apvts.getRawParameterValue ("sc1on")->load() > 0.5f);
    scMeter ({ eq.getRight() - 116, eq.getY() + 10, 104, 22 }, proc.dynCutDb[0].load(),
             proc.apvts.getRawParameterValue ("sc2on")->load() > 0.5f);
    auto bass = juce::Rectangle<float> (eq.getX() + 12, eq.getBottom() - 72, 104, 26);
    g.setColour (juce::Colour (0xff1d2025)); g.fillRoundedRectangle (bass, 6.0f);
    g.setColour (panelEdge); g.drawRoundedRectangle (bass, 6.0f, 1.0f);
    g.setColour (gold); g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("BASS BASE", bass.withTrimmedLeft (9).withHeight (15), juce::Justification::bottomLeft);
    g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (10.0f)));
    g.drawText ("low end holds", bass.withTrimmedLeft (9).withTrimmedTop (15), juce::Justification::topLeft);
    for (int li = 0; li < 7; ++li)
    {
        float x = eq.getX() + 26.0f + (li / 6.0f) * (eq.getWidth() - 52.0f);
        int b = order[li];
        bool soloed = proc.solo.load() == b;
        // EQ numbers + range per band RIGHT ABOVE its name (Jay Cooper
        // idea), matching the DSP home exactly; names stay put below.
        g.setFont (juce::Font (juce::FontOptions (9.0f, juce::Font::bold)));
        g.setColour (soloed ? gold : dim);
        static const char* compactRange[] = { "300 | 200-450 Hz", "800 | 550-1.2k",
            "4.5k | 3.5-5.8k", "160 | 90-280 Hz", "90 | 55-150 Hz",
            "3.0k | 1.8-5.0k", "14k | 10k up" }; // same DSP numbers, fits its column
        g.drawText (compactRange[b],
                    juce::Rectangle<float> (juce::jlimit (eq.getX() + 2.0f, eq.getRight() - 112.0f, x - 55.0f),
                                            eq.getBottom() - 33, 110, 12), juce::Justification::centred);
        g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
        g.setColour (soloed ? gold : li >= 2 && li <= 4 ? red.brighter (0.2f) : white);
        g.drawText (GuttaPreciseCutProcessor::bandName (b),
                    juce::Rectangle<float> (x - 42, eq.getBottom() - 20, 84, 15), juce::Justification::centred);
    }

    // ---- LEVELS IN/OUT like Da Kitchen, peak tick inside the well ----
    auto lv = juce::Rectangle<float> (644, 104, 178, 196);
    g.setColour (panel); g.fillRoundedRectangle (lv, 10.0f);
    g.setColour (panelEdge); g.drawRoundedRectangle (lv, 10.0f, 1.2f);
    g.setColour (gold); g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText ("L E V E L S", lv.withHeight (24).translated (0, 6), juce::Justification::centred);
    // Little circle dot in the corner, like the LEARN dot:
    // red before, green when learned. Click flips meter to questions.
    {
        auto dotR = juce::Rectangle<float> (lv.getRight() - 24, lv.getY() + 8, 14, 14);
        g.setColour (ls == 2 ? green : red);
        g.fillEllipse (dotR);
        g.setColour (white.withAlpha (0.9f));
        g.fillEllipse (dotR.reduced (4.5f));
        if (quizFace && ls == 2)
        {
            g.setColour (gold); g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
            g.drawText ("TEACHER QUIZ", lv.withHeight (24).translated (0, 30), juce::Justification::centred);
            g.setColour (cream); g.setFont (juce::Font (juce::FontOptions (14.0f)));
            g.drawFittedText (quizQ, juce::Rectangle<int> ((int) lv.getX() + 14, (int) lv.getY() + 56,
                              (int) lv.getWidth() - 28, 72), juce::Justification::centred, 4, 0.9f);
            // A/B press buttons: colours/alpha synced in syncChildState().
        }
    }
    g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (10.0f)));
    g.drawText ("dB", juce::Rectangle<float> (lv.getRight() - 26, lv.getY() + 34, 20, 12), juce::Justification::centred);
    static const char* marks[] = { "0", "-3", "-6", "-12", "-24" };
    static const float markDb[] = { 0, -3, -6, -12, -24 };
    auto meter = [&g, &lv] (float x, float db, const char* label)
    {
        auto well = juce::Rectangle<float> (x, lv.getY() + 36, 30, 128);
        g.setColour (juce::Colour (0xff0c0d10)); g.fillRoundedRectangle (well, 4.0f);
        g.setColour (panelEdge); g.drawRoundedRectangle (well, 4.0f, 1.0f);
        const int segs = 22;
        for (int i = 0; i < segs; ++i)
        {
            float segDb = -30.0f + (i / (float) (segs - 1)) * 30.0f;
            float y = well.getBottom() - 4.0f - (i + 1) * ((well.getHeight() - 8.0f) / segs);
            juce::Colour c = segDb > -3.0f ? red : segDb > -9.0f ? gold : green;
            g.setColour (db >= segDb ? c : c.withAlpha (0.16f));
            g.fillRect (well.getX() + 3.0f, y, well.getWidth() - 6.0f, 3.4f);
        }
        float tickDb = juce::jlimit (-30.0f, 0.0f, db);
        float ty = well.getBottom() - 4.0f - ((tickDb + 30.0f) / 30.0f) * (well.getHeight() - 8.0f);
        g.setColour (white);
        g.fillRect (well.getX() + 2.0f, ty - 1.0f, well.getWidth() - 4.0f, 2.0f); // inside the well
        g.setColour (white); g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        g.drawText (label, juce::Rectangle<float> (x - 6, well.getBottom() + 5, 42, 15), juce::Justification::centred);
    };
    for (int i = 0; i < 5 && ! quizFace; ++i)
    {
        float y = lv.getY() + 36 + (1.0f - (markDb[i] + 30.0f) / 30.0f) * 128.0f;
        g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (10.0f)));
        g.drawText (marks[i], juce::Rectangle<float> (lv.getX() + 14, y - 6, 26, 12), juce::Justification::centredRight);
    }
    if (! quizFace)
    {
        meter (lv.getX() + 52, proc.inLevelDb.load(), "IN");
        meter (lv.getX() + 104, proc.outLevelDb.load(), "OUT");
    }

    // ---- Knob names: CUT FIRST (red) then THEN SEASON ----
    g.setColour (red.brighter (0.25f));
    g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText ("CUT FIRST", juce::Rectangle<float> (18, 312, 140, 16), juce::Justification::centredLeft);
    g.setColour (white);
    g.drawText ("THEN SEASON", juce::Rectangle<float> (366, 312, 160, 16), juce::Justification::centredLeft);
    static const char* sub[] = { "mud out", "box out", "harsh out", "warm up", "hit up", "words up", "shine up" };
    for (int b = 0; b < 7; ++b)
    {
        float x = 18.0f + b * 116.0f;
        g.setColour (b < 3 ? red.brighter (0.25f) : white);
        g.setFont (juce::Font (juce::FontOptions (14.5f, juce::Font::bold)));
        g.drawText (GuttaPreciseCutProcessor::bandName (b),
                    juce::Rectangle<float> (x, 328, 104, 17), juce::Justification::centred);
        g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (10.5f)));
        g.drawText (juce::String (sub[b]) + " " + GuttaPreciseCutProcessor::bandFreqLabel (b),
                    juce::Rectangle<float> (x, 344, 104, 14), juce::Justification::centred);
        // value colour: cuts red, season cream (set once in ctor)
    }
    g.setColour (white); g.setFont (juce::Font (juce::FontOptions (13.5f, juce::Font::bold)));
    g.drawText ("BREATHE", juce::Rectangle<float> (18, 426, 76, 16), juce::Justification::centredLeft);
    g.drawText ("OUTPUT", juce::Rectangle<float> (414, 426, 76, 16), juce::Justification::centredLeft);
    g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ("dynamics", juce::Rectangle<float> (18, 442, 76, 14), juce::Justification::centredLeft);
    g.drawText ("trim", juce::Rectangle<float> (414, 442, 76, 14), juce::Justification::centredLeft);
    // Bipolar labels: - left, 0 middle, + right (both rows).
    // Row width = slider track only: bounds minus the 56px value box on
    // the right, so each printed 0 sits dead under the white zero tick.
    g.setColour (cream); g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    for (auto row : { juce::Rectangle<float> (128, 452, 244 - 56, 14),
                      juce::Rectangle<float> (492, 452, 262 - 56, 14) })
    {
        g.drawText ("-", row.withWidth (20), juce::Justification::centredLeft);
        g.drawText ("0", row, juce::Justification::centred);
        g.drawText ("+", row.withTrimmedLeft (row.getWidth() - 20), juce::Justification::centredRight);
    }

    // SOLO buttons lit gold when active, clear at a glance.
    {
        int curSolo = proc.solo.load(); // solo button colours synced in syncChildState()
        if (curSolo >= 0)
        {
            g.setColour (gold); g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
            juce::String who = curSolo < 7 ? GuttaPreciseCutProcessor::bandName (curSolo)
                             : curSolo == 7 ? "BREATHE" : curSolo == 8 ? "SC1 VOCAL" : "SC2 KICK";
            g.drawText ("SOLO: " + who + " alone",
                        juce::Rectangle<float> (384, 66, 156, 18), juce::Justification::centredLeft);
        }
    }

    // ---- Producer box: covered by default, Class Is In Session centered ----
    auto box = juce::Rectangle<float> (18, 470, 804, 44);
    juce::Colour boxColour = juce::Colour (0xff191c20);
    if (quizIdx >= 0 && ls == 2) // box stays RED; wrong stays red, right turns green
        boxColour = quizAnswered == 1 ? green.darker (0.55f) : red.darker (0.45f);
    g.setColour (boxColour); g.fillRoundedRectangle (box, 8.0f);
    g.setColour (panelEdge); g.drawRoundedRectangle (box, 8.0f, 1.2f);
    g.setColour (red); g.fillRoundedRectangle (box.withWidth (6.0f), 3.0f);
    g.setColour (white); g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText ("PRODUCER IN THE ROOM", juce::Rectangle<float> (36, 476, 190, 16), juce::Justification::centredLeft);
    if (covered)
    {
        auto tag = juce::Rectangle<float> (228, 477, 66, 15);
        g.setColour (panelEdge); g.drawRoundedRectangle (tag, 7.0f, 1.0f);
        g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (9.5f, juce::Font::bold)));
        g.drawText ("COVERED", tag, juce::Justification::centred);
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText (quizAnswered == 0 ? "Wrong - press OPEN to check the answer"
                    : quizAnswered == 1 ? "Right! Press OPEN to see it"
                    : quizIdx >= 0 ? "Press A or B to answer"
                    : ls == 2 ? "tap OPEN - cover back anytime"
                            : "after LEARN, tap OPEN - cover back anytime",
                    juce::Rectangle<float> (36, 493, 262, 15), juce::Justification::centredLeft);
        if (quizAnswered >= 0)
        {
            // Answer was faded/hidden while pending (never on the
            // front page); now it pops back right/wrong + explanation.
            float a = juce::jlimit (0.0f, 1.0f, quizReveal);
            g.setColour (cream.withAlpha (a));
            g.setFont (juce::Font (juce::FontOptions (11.0f + 3.0f * a, juce::Font::bold)));
            g.drawFittedText ((quizAnswered == 1 ? "RIGHT! " : "WRONG - ") + quizA,
                              juce::Rectangle<int> (300, 472, 404, 40),
                              juce::Justification::centred, 2, 0.85f);
        }
        else
        {
            // Class Is In Session right in the middle of the closed box
            auto pillR = juce::Rectangle<float> (420 - 118, 474, 236, 36);
            g.setColour (juce::Colour (0xff101216)); g.fillRoundedRectangle (pillR, 18.0f);
            g.setColour (gold.withAlpha (0.55f)); g.drawRoundedRectangle (pillR, 18.0f, 1.2f);
            g.setColour (red.brighter (0.15f));
            g.setFont (scriptFont (30.0f));
            g.drawText ("Class Is In Session", pillR, juce::Justification::centred);
        }
    }
    else
    {
        auto view = juce::Rectangle<float> (36, 491, 632, 22);
        juce::AttributedString as;
        as.setJustification (juce::Justification::topLeft);
        as.append (producerPageText(), juce::Font (juce::FontOptions (producerFontHeight())), cream);
        juce::TextLayout layout;
        layout.createLayout (as, view.getWidth());
        float maxScroll = juce::jmax (0.0f, layout.getHeight() - view.getHeight());
        float effScroll = juce::jlimit (0.0f, maxScroll, producerScroll); // paint mutates nothing
        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (view.toNearestInt());
            layout.draw (g, view.translated (0.0f, -effScroll));
        }
        if (maxScroll > 0.5f)
        {
            auto track = juce::Rectangle<float> (672, 474, 5, 36);
            g.setColour (juce::Colour (0xff2a2e34));
            g.fillRoundedRectangle (track, 2.5f);
            float thumbH = juce::jmax (10.0f, track.getHeight() * view.getHeight() / layout.getHeight());
            float thumbY = track.getY() + (track.getHeight() - thumbH) * (effScroll / maxScroll);
            g.setColour (gold);
            g.fillRoundedRectangle ({ track.getX(), thumbY, track.getWidth(), thumbH }, 2.5f);
        }
    }
    // OPEN button state synced in syncChildState().
}
