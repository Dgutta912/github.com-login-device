#include "PluginEditor.h"
#include "PressureFont.h"
#include <cmath>

static const juce::Colour bgTop { 0xff30353a }, bgBot { 0xff222428 },
    panel { 0xff14161a }, panelEdge { 0xff4a5058 }, red { 0xffe01e2b },
    gold { 0xfff2b33d }, cream { 0xfffff3d6 }, dim { 0xff9aa3ad },
    green { 0xff35d461 }, white { 0xffffffff };

static juce::Font scriptFont (float h)
{
    static juce::Typeface::Ptr face = []
    {
        juce::MemoryOutputStream mos;
        juce::Base64::convertFromBase64 (mos, pressureFontBase64);
        return juce::Typeface::createSystemTypefaceFor (mos.getData(), mos.getDataSize());
    }();
    return juce::Font (juce::FontOptions (face).withHeight (h));
}

struct GuttaPressureCookerEditor::Look : juce::LookAndFeel_V4
{
    // Black Boss cap sliding side-to-side on a line. No red circles.
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h,
                           float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider& sl) override
    {
        float cy = (float) y + h * 0.5f;
        g.setColour (juce::Colour (0xff0c0d10));
        g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) w, 4.0f, 2.0f);
        g.setColour (red.withAlpha (0.9f));
        g.fillRoundedRectangle ((float) x, cy - 2.0f, juce::jmax (0.0f, pos - (float) x), 4.0f, 2.0f);
        float r = 14.0f;
        auto cap = juce::Rectangle<float> (pos - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colour (0xff0a0a0c));
        g.fillEllipse (cap.expanded (2.0f));
        juce::ColourGradient grad (juce::Colour (0xff3a3f46), cap.getX(), cap.getY(),
                                   juce::Colour (0xff101114), cap.getX(), cap.getBottom(), false);
        g.setGradientFill (grad);
        g.fillEllipse (cap);
        g.setColour (panelEdge);
        g.drawEllipse (cap, 1.4f);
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

GuttaPressureCookerEditor::GuttaPressureCookerEditor (GuttaPressureCookerProcessor& p)
    : AudioProcessorEditor (&p), proc (p), look (std::make_unique<Look>())
{
    setOpaque (true); // paint() fills the whole face opaque
    setLookAndFeel (look.get());
    for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs; ++k)
    {
        auto& s = knobs[k];
        s.setName (GuttaPressureCookerProcessor::knobId (k));
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 16); // value + unit fits
        s.setColour (juce::Slider::textBoxTextColourId,
                     k == 5 ? red.brighter (0.3f) : cream); // static, was in paint()
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s.setDoubleClickReturnValue (false, 0.0); // double-click = take control, not reset
        s.setSliderSnapsToMousePosition (false); // click NEVER jumps the knob; drag is relative + smooth
        s.onDragStart = [this, k] { dragging[k] = true; snapCountdown[k] = 0; };
        s.onDragEnd = [this, k]
        {
            dragging[k] = false; snapCountdown[k] = 0;
            // v1.0.7: a deliberate drag IS the takeover - his spot
            // holds, no roll-back (rolled-back knobs = can't use it).
            // Double-tap still unlocks without moving. Click no-jump.
            if (proc.learnState.load() == 2 && ! proc.numbersGliding())
            { unlocked[k] = true; learnedVal[k] = (float) knobs[k].getValue(); }
        };
        s.addMouseListener (this, false); // double-tap on the knob itself reaches us
        addAndMakeVisible (s);
        att[k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            proc.apvts, GuttaPressureCookerProcessor::knobId (k), s);
        learnedVal[k] = (float) s.getValue();
    }
    // Every number labeled with its unit (no EQ here - ranges on face too).
    knobs[0].textFromValueFunction = [] (double v) { return (v >= 0 ? "+" : "") + juce::String (v, 1) + " dB"; };
    knobs[1].textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; }; // tenth truth, no rounding lie
    knobs[2].textFromValueFunction = [] (double v) { return juce::String (v, v < 10 ? 1 : 0) + ":1"; };
    knobs[3].textFromValueFunction = [] (double v) { return juce::String (v, v < 10 ? 1 : 0) + "ms"; };
    knobs[4].textFromValueFunction = [] (double v) { return juce::String (v, 0) + "ms"; };
    knobs[5].textFromValueFunction = [] (double v) { return juce::String (v >= 10 ? "SOFT " : v >= 3 ? "MED " : "HARD ") + juce::String (v, 0) + " dB"; };
    knobs[6].textFromValueFunction = [] (double v) { return (v >= 0 ? "+" : "") + juce::String (v, 1) + " dB"; };
    knobs[7].textFromValueFunction = [] (double v) { return juce::String (v, 0) + "%"; };
    knobs[8].textFromValueFunction = [] (double v) { return juce::String (v, 1) + "/10"; };
    for (auto& s : knobs) s.updateText();

    for (int i = 0; i < GuttaPressureCookerProcessor::numPresets; ++i)
        presetBox.addItem (GuttaPressureCookerProcessor::presetName (i), i + 1);
    presetBox.setColour (juce::ComboBox::textColourId, white);
    presetBox.onChange = [this]
    {
        int idx = presetBox.getSelectedId() - 1;
        // Mash any preset incl same: zero/A/red waiting, LEARN sets.
        if (idx >= 0) { lastPreset = idx; quizFace=false; quizIdx=-1; quizAnswered=-1; quizFadeKnob=-1; quizFade=1.0f;
            quizBtnA.setVisible(false); quizBtnB.setVisible(false); covered=true;
            proc.applyPreset (idx); }
    };
    lastPreset = (int) proc.apvts.getRawParameterValue ("preset")->load();
    presetBox.changeItemText (1, juce::String ("AUTO - ")
        + GuttaPressureCookerProcessor::presetName (juce::jlimit (1, 4, proc.detectedSource.load())));
    presetBox.setSelectedId (lastPreset + 1, juce::dontSendNotification);
    addAndMakeVisible (presetBox);

    auto styleBtn = [this] (juce::TextButton& btn)
    {
        btn.setColour (juce::TextButton::textColourOffId, white);
        btn.setColour (juce::TextButton::textColourOnId, white);
        addAndMakeVisible (btn);
    };
    styleBtn (aBtn); styleBtn (bBtn); styleBtn (learnBtn); styleBtn (openBtn); styleBtn (zeroBtn);
    styleBtn (quizBtnA); styleBtn (quizBtnB);
    quizBtnA.setVisible (false); quizBtnB.setVisible (false);
    quizBtnA.onClick = [this] { answerQuiz (0); };
    quizBtnB.onClick = [this] { answerQuiz (1); };
    aBtn.onClick = [this] { if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f); refreshFace(); };
    bBtn.onClick = [this] { if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f); refreshFace(); };
    learnBtn.onClick = [this]
    {
        covered = true;
        quizFace = false; quizIdx = -1; quizAnswered = -1; quizPicked = -1; quizFadeKnob = -1; quizFade = 1.0f;
        quizBtnA.setVisible (false); quizBtnB.setVisible (false);
        for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs; ++k) unlocked[k] = false;
        if (auto* par = proc.apvts.getParameter ("learn")) par->setValueNotifyingHost (1.0f);
        proc.startLearn(); refreshFace();
    };
    zeroBtn.onClick = [this]
    {
        covered = true;
        quizFace = false; quizIdx = -1; quizAnswered = -1; quizPicked = -1; quizFadeKnob = -1; quizFade = 1.0f;
        quizBtnA.setVisible (false); quizBtnB.setVisible (false);
        for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs; ++k)
        { unlocked[k] = false; dragging[k] = false; snapCountdown[k] = 0; }
        proc.zeroAll(); refreshFace();
    };
    openBtn.onClick = [this]
    {
        if (openLocked()) return; // answer first, then OPEN
        if (proc.learnState.load() == 2) { covered = ! covered; refreshFace(); }
    };
    setResizable (true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (840.0 / 525.0);
    setResizeLimits (672, 420, 1050, 656); // shrink to see DAW, grow but still fit 1280x800 + host chrome
    setSize (840, 525); // default leaves DAW visible, no dragging owed
    syncChildState();
    lastFace = makeFaceState(); faceValid = true; lastWidth = getWidth();
    // Close-all: do not start the poll in the ctor - a host may create
    // the editor hidden. Hooks start it on show.
    wasShowing = isShowing();
    if (wasShowing)
        startTimerHz (20); // poll only: repaint() below is dirty-rect, never full-face
}

GuttaPressureCookerEditor::~GuttaPressureCookerEditor()
{
    stopTimer(); // explicit: no poll outlives the editor
    presetBox.hidePopup(); // preset menu is a desktop window: never leave it up
    setLookAndFeel (nullptr);
}

// Close-all window law (mirrors MIXTAPE5/Timer): hidden /
// parent-hidden / created-hidden = timer stopped, preset popup
// dismissed, zero repaint requests, zero paint. Re-show = ONE full
// repaint from a clean surface (old paint removed).
void GuttaPressureCookerEditor::handleShowingChanged (bool showing)
{
    if (showing)
    {
        wasShowing = true;
        faceValid = false; // state may have moved while hidden: full refresh
        startTimerHz (20);
        requestFullRepaint();
    }
    else
    {
        wasShowing = false; // unconditional: also covers created-hidden
        stopTimer();
        presetBox.hidePopup(); // preset menu dies with the window
    }
}
void GuttaPressureCookerEditor::visibilityChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaPressureCookerEditor::parentHierarchyChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaPressureCookerEditor::setEditorShowingForTest (bool showing)
{ showingForTest = showing; handleShowingChanged (showing); }

void GuttaPressureCookerEditor::timerCallback()
{
    ++timerTicks;
    // Ancestor/peer hide fires neither JUCE hook: self-stop here.
    if (! isShowing() && ! showingForTest) { handleShowingChanged (false); return; }
    int preset = (int) proc.apvts.getRawParameterValue ("preset")->load();
    if (preset != lastPreset)
    {
        lastPreset = preset;
        presetBox.setSelectedId (preset + 1, juce::dontSendNotification);
    }
    auto autoText = juce::String ("AUTO - ")
        + GuttaPressureCookerProcessor::presetName (juce::jlimit (1, 4, proc.detectedSource.load()));
    if (presetBox.getItemText (0) != autoText)
    {
        presetBox.changeItemText (1, autoText);
        // Task C eye-proof: changeItemText does NOT refresh closed label.
        if (preset == 0)
            presetBox.setText (autoText, juce::dontSendNotification);
        presetBox.repaint();
    }
    int ls = proc.learnState.load();
    int prevLs = lastLearnState;
    if (ls == 2 && prevLs != 2) // just learned: lock exact taught targets
        for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs; ++k)
        { learnedVal[k] = (k < GuttaPressureCookerProcessor::NumKnobs - 1 && proc.learnedTargetValid.load())
                              ? proc.learnedTargetFor (k) : (float) knobs[k].getValue();
          unlocked[k] = (k == GuttaPressureCookerProcessor::Taste); snapCountdown[k] = 0; }
    lastLearnState = ls;
    if (ls == 2 && proc.numbersGliding())
    {
        // Numbers still counting gradual to the lesson: home is the
        // EXACT taught target, never a mid-glide knob reading.
        // (Following the knob landed Attack 44.9 vs taught 45:
        // glide finished between editor ticks, snapback then held
        // the 39/40-step reading forever. Same thief took
        // threshold/release/knee/mix a step short.)
        for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs - 1; ++k)
            if (! unlocked[k]) learnedVal[k] = proc.learnedTargetFor (k);
    }
    else if (ls == 2)
    {
        // Re-home exact, then snapback actually runs.
        for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs - 1; ++k)
            if (! unlocked[k] && proc.learnedTargetValid.load())
                learnedVal[k] = proc.learnedTargetFor (k);
        snapbackTick();
    }
    // Quiz fade: answer knob fades OUT while pending, pops back on answer.
    bool quizPending = quizIdx >= 0 && quizAnswered < 0;
    quizFade = quizPending ? juce::jmax (0.08f, quizFade - 0.09f) : 1.0f;
    for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs; ++k)
    {
        bool faded = quizPending && k == quizFadeKnob;
        float alpha = faded ? quizFade : 1.0f;
        if (std::abs (knobs[k].getAlpha() - alpha) > 0.001f) knobs[k].setAlpha (alpha);
        if (knobs[k].isEnabled() == faded) knobs[k].setEnabled (! faded);
    }
    // WHY producer page covers the quiz face; buttons return when covered.
    quizBtnA.setVisible (quizFace && covered);
    quizBtnB.setVisible (quizFace && covered);
    syncChildState();
    auto now = makeFaceState();
    if (! faceValid || getWidth() != lastWidth)
    {
        requestFullRepaint();
    }
    else
    {
        auto& o = lastFace;
        bool top = now.ab != o.ab || now.ls != o.ls || now.progressPct != o.progressPct;
        bool big = now.grQ != o.grQ || now.markQ != o.markQ
                || now.pressureState != o.pressureState || now.inQ != o.inQ
                || now.ls != o.ls || now.progressPct != o.progressPct
                || now.gainmatch != o.gainmatch || now.delta != o.delta
                || now.covered != o.covered || now.quizFadeQ != o.quizFadeQ
                || now.params[1] != o.params[1] || now.params[2] != o.params[2]
                || now.params[5] != o.params[5];
        bool levels = now.inQ != o.inQ || now.outQ != o.outQ || now.quizFace != o.quizFace
                || now.quizIdx != o.quizIdx || now.quizAnswered != o.quizAnswered
                || now.quizPicked != o.quizPicked || now.covered != o.covered;
        bool knobsDirty = now.solo != o.solo || now.quizFadeQ != o.quizFadeQ
                || now.quizIdx != o.quizIdx || now.quizAnswered != o.quizAnswered;
        bool box = now.covered != o.covered || now.ls != o.ls || now.quizIdx != o.quizIdx
                || now.quizAnswered != o.quizAnswered;
        if (! now.covered) // WHY page over big+levels: teacher words/numbers
        {
            big = big || now.smartAnalyzed != o.smartAnalyzed
                      || now.quizAnswered != o.quizAnswered;
            levels = levels || now.smartAnalyzed != o.smartAnalyzed;
            for (int k = 0; k < 9; ++k)
            { big = big || now.params[k] != o.params[k];
              levels = levels || now.params[k] != o.params[k]; }
        }
        if (top) requestRepaint (rect840 (0, 0, 840, 104));
        if (big) requestRepaint (rect840 (18, 104, 612, 196));
        if (levels) requestRepaint (rect840 (644, 104, 178, 196));
        if (knobsDirty) requestRepaint (rect840 (0, 304, 840, 166));
        if (box) requestRepaint (rect840 (18, 470, 804, 55));
    }
    lastFace = now; faceValid = true; lastWidth = getWidth();
}

juce::Rectangle<int> GuttaPressureCookerEditor::rect840 (int x, int y, int w, int h) const
{
    float sc = getWidth() / 840.0f;
    return juce::Rectangle<int> ((int) (x * sc), (int) (y * sc),
                                 (int) std::ceil (w * sc), (int) std::ceil (h * sc))
               .expanded (2).getIntersection (getLocalBounds());
}
GuttaPressureCookerEditor::FaceState GuttaPressureCookerEditor::makeFaceState() const
{
    FaceState f;
    f.ab = proc.apvts.getRawParameterValue ("ab")->load() > 0.5f ? 1 : 0;
    f.ls = proc.learnState.load();
    f.progressPct = (int) (proc.learnProgress.load() * 100.0f);
    f.solo = proc.soloMode();
    f.covered = covered; f.quizFace = quizFace;
    f.gainmatch = proc.apvts.getRawParameterValue ("gainmatch")->load() > 0.5f;
    f.delta = proc.apvts.getRawParameterValue ("delta")->load() > 0.5f;
    f.quizIdx = quizIdx; f.quizAnswered = quizAnswered; f.quizPicked = quizPicked;
    f.quizFadeQ = (int) std::round (quizFade * 20.0f);
    f.grQ = (int) std::round (proc.grDb.load() * 10.0f);        // 0.1 dB gauge steps
    f.markQ = (int) std::round (proc.pressureMarkFrac.load() * 1000.0f);
    f.pressureState = proc.pressureState.load();
    f.inQ = (int) std::round (proc.inLevelDb.load() * 4.0f);    // 0.25 dB meter steps
    f.outQ = (int) std::round (proc.outLevelDb.load() * 4.0f);
    f.smartAnalyzed = proc.smartReady.load() ? 1 : 0;
    for (int k = 0; k < 9; ++k)
        f.params[k] = proc.apvts.getRawParameterValue (
            GuttaPressureCookerProcessor::knobId (k))->load();
    return f;
}
void GuttaPressureCookerEditor::refreshFace()
{
    syncChildState();
    requestFullRepaint(); // click-driven only, never the 20 Hz poll
    lastFace = makeFaceState(); faceValid = true; lastWidth = getWidth();
}
void GuttaPressureCookerEditor::syncChildState()
{
    bool cooked = proc.apvts.getRawParameterValue ("ab")->load() > 0.5f;
    aBtn.setColour (juce::TextButton::buttonColourId, cooked ? juce::Colour (0xff2a2e34) : red.darker (0.2f));
    bBtn.setColour (juce::TextButton::buttonColourId, cooked ? green.darker (0.25f) : juce::Colour (0xff2a2e34));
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
        juce::Colour c = juce::Colour (0xff2a2e34);
        if (quizAnswered >= 0 && quizPicked == idx)
            c = quizAnswered == 1 ? green.darker (0.35f) : red.darker (0.25f);
        btn.setColour (juce::TextButton::buttonColourId, c);
    };
    quizColour (quizBtnA, 0); quizColour (quizBtnB, 1);
    openBtn.setButtonText (! covered ? "COVER" : openLocked() ? "ANSWER FIRST"
                           : quizAnswered == 0 ? "PRESS OPEN" : "OPEN");
    openBtn.setEnabled (! openLocked());
    openBtn.setColour (juce::TextButton::buttonColourId,
                       ls == 2 ? red.darker (0.15f) : juce::Colour (0xff2a2e34));
    openBtn.setColour (juce::TextButton::textColourOffId, ls == 2 ? white : dim);
}

void GuttaPressureCookerEditor::snapbackTick()
{
    // LEARN-lock roll-home: NEVER while his hand is on the knob (that
    // fight was the jumping back/forth), only after he lets go, and
    // then smooth + monotonic, landing exact. Double-tapped knobs hold.
    for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs; ++k)
    {
        if (unlocked[k] || dragging[k] || knobs[k].isMouseButtonDown())
        { snapCountdown[k] = 0; continue; }
        float v = (float) knobs[k].getValue();
        float diff = learnedVal[k] - v;
        if (std::abs (diff) > 0.001f)
        {
            if (++snapCountdown[k] > 24) // hear it mess up, then roll home
            {
                float step = diff * 0.15f;
                // Land exact once within a few parameter intervals:
                // interval snapping otherwise sticks it just short.
                float land = (float) juce::jmax (0.35, knobs[k].getInterval() * 4.0);
                knobs[k].setValue (std::abs (diff) < land ? learnedVal[k] : v + step,
                                   juce::sendNotificationSync);
            }
        }
        else snapCountdown[k] = 0;
    }
}

void GuttaPressureCookerEditor::unlockKnob (int k)
{
    if (proc.learnState.load() != 2) return;
    unlocked[k] = true;
    snapCountdown[k] = 0;
    learnedVal[k] = (float) knobs[k].getValue();
    refreshFace();
}

void GuttaPressureCookerEditor::resized()
{
    float s = getWidth() / 840.0f;
    auto R = [s] (int x, int y, int w, int h)
    { return juce::Rectangle<int> ((int) (x * s), (int) (y * s), (int) (w * s), (int) (h * s)); };
    presetBox.setBounds (R (18, 58, 272, 34));
    aBtn.setBounds (R (306, 58, 34, 34));
    bBtn.setBounds (R (342, 58, 34, 34));
    zeroBtn.setBounds (R (542, 58, 96, 34));
    learnBtn.setBounds (R (650, 54, 172, 40));
    for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs; ++k)
        knobs[k].setBounds (R (18 + k * 91, 356, 84, 52));
    openBtn.setBounds (R (712, 478, 110, 34));
    quizBtnA.setBounds (R (658, 226, 150, 27)); // centered in quiz panel
    quizBtnB.setBounds (R (658, 258, 150, 27));
}

void GuttaPressureCookerEditor::toggleSolo (int k)
{
    int cur = proc.soloMode();
    int next = (cur == k + 1) ? 0 : k + 1; // click again = full cook back
    if (auto* par = proc.apvts.getParameter ("solo"))
        par->setValueNotifyingHost (par->convertTo0to1 ((float) next));
    refreshFace();
}
void GuttaPressureCookerEditor::mouseDown (const juce::MouseEvent& ev)
{
    float s = getWidth() / 840.0f;
    auto p = ev.position / s;
    // SOLO pills under the knobs: hear that move alone, click again = full.
    for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs; ++k)
        if (juce::Rectangle<float> (18.0f + k * 91.0f, 410, 84, 19).contains (p))
        { toggleSolo (k); return; }
    if (juce::Rectangle<float> (644, 104, 178, 30).contains (p)
        && proc.learnState.load() == 2) { toggleQuiz(); return; }
    // GAIN MATCH knob above the gauge: click toggles same-loudness A/B.
    if (juce::Rectangle<float> (492, 104, 116, 30).contains (p))
    {
        bool on = proc.apvts.getRawParameterValue ("gainmatch")->load() > 0.5f;
        if (auto* par = proc.apvts.getParameter ("gainmatch"))
            par->setValueNotifyingHost (on ? 0.0f : 1.0f);
        refreshFace(); return;
    }
    // Pressure gauge: click to hear only what's squeezed (delta).
    if (juce::Rectangle<float> (492, 140, 116, 128).contains (p))
    {
        bool on = proc.apvts.getRawParameterValue ("delta")->load() > 0.5f;
        if (auto* par = proc.apvts.getParameter ("delta"))
            par->setValueNotifyingHost (on ? 0.0f : 1.0f);
        refreshFace();
    }
}

void GuttaPressureCookerEditor::mouseDoubleClick (const juce::MouseEvent& ev)
{
    // Double-tap a knob after LEARN = take control, it holds your spot.
    // Heard via MouseListener on each knob: the slider eats the event,
    // so the editor alone never saw it (takeover never unlocked).
    if (proc.learnState.load() != 2) return;
    for (int k = 0; k < GuttaPressureCookerProcessor::NumKnobs; ++k)
        if (ev.eventComponent == &knobs[k]
            || knobs[k].getBounds().contains (ev.getEventRelativeTo (this).getPosition()))
            unlockKnob (k);
}

void GuttaPressureCookerEditor::answerQuiz (int picked)
{
    if (! quizFace || quizAnswered >= 0) return;
    quizPicked = picked;
    quizAnswered = (picked == quizCorrect) ? 1 : 0;
    quizFade = 1.0f; // right or wrong, the answer pops back up
    refreshFace();
}
void GuttaPressureCookerEditor::toggleQuiz()
{
    if (quizFace) { quizFace=false; quizBtnA.setVisible(false); quizBtnB.setVisible(false); refreshFace(); return; }
    quizFace = true; covered = true; // no answers on the front page
    auto& rng = juce::Random::getSystemRandom();
    int next = quizIdx; while (next == quizIdx) next = rng.nextInt (12);
    quizIdx = next; quizAnswered = -1; quizPicked = -1; // red start
    quizFade = 1.0f; // then fades out while pending (timer)
    auto val = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    float ratio = val ("ratio"), thr = val ("threshold"), atk = val ("attack"),
          rel = val ("release"), knee = val ("knee"), makeup = val ("makeup"), mix = val ("mix");
    juce::String right, wrong, why;
    // quizFadeKnob: whatever the question asks about fades off the face
    // until answered - reading the answer off a knob is cheating.
    if (quizIdx == 0) { quizQ="QUIZ: what did I do first, before the squeeze?"; quizFadeKnob=0;
        right="Gain staged peak to about -12"; wrong="Turned makeup up first";
        why="peak "+juce::String(proc.learnPeakDb.load(),1)+" dB staged "
           +juce::String(proc.stageDb.load(),1)+" dB first, so the squeeze starts from the same line every song. GAIN STAGE top lesson."; }
    else if (quizIdx == 1) { quizQ="QUIZ: threshold does what?"; quizFadeKnob=1;
        right="Where it grabs"; wrong="How hard it squeezes";
        why="threshold "+juce::String(thr,1)+" dB = where it grabs (the line), ratio = how hard it squeezes past that line."; }
    else if (quizIdx == 2) { quizQ="QUIZ: what ratio did I set, and why that hard?"; quizFadeKnob=2;
        right=juce::String(ratio,1)+":1 - gentle leveling"; wrong=juce::String(ratio>=6?ratio-4:ratio+4,1)+":1 - hard limiting";
        why="RATIO "+juce::String(ratio,1)+":1 - for every "+juce::String(ratio,1)
           +" dB over the threshold line only 1 dB gets past. Gentle, never flattening."; }
    else if (quizIdx == 3) { quizQ="QUIZ: attack does what?"; quizFadeKnob=3;
        right="Lets the punch through"; wrong="Lets go after the squeeze";
        why="attack "+juce::String(atk,0)+"ms waits so the punch gets through before the squeeze closes; release lets go after."; }
    else if (quizIdx == 4) { quizQ="QUIZ: makeup does what?"; quizFadeKnob=6;
        right="Brings the level back"; wrong="Wins A/B by being louder";
        why=juce::String("makeup ")+(makeup>=0?"+":"")+juce::String(makeup,1)
           +" dB brings back about what the squeeze took; gain-match keeps A/B same loudness, louder ain't better."; }
    else if (quizIdx == 5) { quizQ="QUIZ: how much squeeze is cooking?"; quizFadeKnob=-2; // GR pill fades
        right="About 2-4 dB"; wrong="12 dB or more";
        why="2-4 dB of GR is cooking, way more is overcooked - watch the GR pill and pressure gauge."; }
    else if (quizIdx == 6) { quizQ="QUIZ: why is release capped short after LEARN?"; quizFadeKnob=4;
        right="Lets go between words/hits"; wrong="Holds squeeze to get louder";
        why="release "+juce::String(rel,0)+"ms (LEARN cap 220ms) lets go in time between words and hits; slower holds too long and pumps."; }
    else if (quizIdx == 7) { quizQ="QUIZ: why a soft knee?"; quizFadeKnob=5;
        right="Grab eases in smooth"; wrong="Soft knee turns squeeze off";
        why="knee "+juce::String(knee,0)+" dB eases the grab in around threshold "+juce::String(thr,1)
           +" dB instead of switching on hard - smooth, not obvious."; }
    else if (quizIdx == 8) { quizQ="QUIZ: why MIX lands full after LEARN?"; quizFadeKnob=7;
        right="Hear the whole lesson"; wrong="Full mix is just louder";
        why="MIX "+juce::String(mix,0)+"% = full cooked so you hear every move; blending dry back (parallel) is your hand, double-tap MIX."; }
    else if (quizIdx == 9) { quizQ="QUIZ: why did INPUT trim stay at zero?"; quizFadeKnob=0;
        right="Gain stage already set level"; wrong="INPUT knob does nothing";
        why="gain stage already pulled peak to about -12, so INPUT 0 dB keeps that line; trim is your hand after."; }
    else if (quizIdx == 10) { quizQ="QUIZ: why does threshold sit at the body, not buried low?"; quizFadeKnob=1;
        right="Catches body, tails pass"; wrong="Lower is always cleaner";
        why="threshold "+juce::String(thr,1)+" dB sits at the staged body: loud body over the line gets caught, quiet tails under it pass clean. Buried low squashes everything."; }
    else { quizQ="QUIZ: why that makeup amount, not more?"; quizFadeKnob=6;
        right="Replaces what squeeze took"; wrong="More makeup = more pro";
        why=juce::String("makeup ")+(makeup>=0?"+":"")+juce::String(makeup,1)
           +" dB replaces about the squeeze taken (2-4 dB cooking); more just wins loudness, and gain-match exposes that."; }
    quizCorrect = rng.nextBool() ? 1 : 0;
    quizBtnA.setButtonText ("A: " + (quizCorrect==0?right:wrong));
    quizBtnB.setButtonText ("B: " + (quizCorrect==1?right:wrong));
    quizA = juce::String ("ANSWER: ") + (quizCorrect==0?"A":"B") + " - " + why;
    quizBtnA.setVisible (true); quizBtnB.setVisible (true);
    refreshFace();
}
void GuttaPressureCookerEditor::paint (juce::Graphics& g)
{
    if (! wasShowing) return; // paint gate: never paint a hidden face
    ++paintCount; paintClipArea += (long long) g.getClipBounds().getWidth() * g.getClipBounds().getHeight();
    float s = getWidth() / 840.0f;
    g.addTransform (juce::AffineTransform::scale (s));
    auto full = juce::Rectangle<float> (0, 0, 840, 525);
    juce::ColourGradient bg (bgTop, 0, 0, bgBot, 0, 525, false);
    g.setGradientFill (bg);
    g.fillRect (full);
    g.setColour (panelEdge);
    g.drawRect (full.reduced (1.0f), 1.5f);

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
    g.setFont (scriptFont (40.0f));
    // Seated down, back off the A (v7).
    g.drawText ("Da Pressure Cooker", juce::Rectangle<float> (180, 10, 280, 42), juce::Justification::centredLeft);
    g.setColour (white);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText ("TEACHES COMPRESSION", juce::Rectangle<float> (560, 12, 262, 16), juce::Justification::centredRight);
    g.setColour (dim);
    g.setFont (juce::Font (juce::FontOptions (11.5f)));
    g.drawText (juce::String ("stop all the guessing - v") + GuttaPressureCookerProcessor::version, juce::Rectangle<float> (560, 30, 262, 15), juce::Justification::centredRight);
    g.drawText ("A original - B cooked", juce::Rectangle<float> (384, 66, 150, 18), juce::Justification::centredLeft);

    int ls = proc.learnState.load(); // child state synced in syncChildState(), paint draws only

    // ---- IN-OUT curve + pressure gauge in one big box ----
    auto big = juce::Rectangle<float> (18, 104, 612, 196);
    g.setColour (panel); g.fillRoundedRectangle (big, 10.0f);
    g.setColour (panelEdge); g.drawRoundedRectangle (big, 10.0f, 1.2f);
    auto curve = juce::Rectangle<float> (42, 128, 392, 128);
    g.setColour (juce::Colour (0xff101216)); g.fillRoundedRectangle (curve, 8.0f);
    g.setColour (panelEdge); g.drawRoundedRectangle (curve, 8.0f, 1.0f);
    g.setColour (dim);
    for (int i = 1; i < 4; ++i)
    {
        float y = curve.getY() + i * curve.getHeight() / 4.0f;
        g.setColour (juce::Colour (0xff262a30));
        g.drawLine (curve.getX() + 8, y, curve.getRight() - 8, y, 1.0f);
    }
    float thr = proc.apvts.getRawParameterValue ("threshold")->load();
    float ratio = juce::jmax (1.0f, proc.apvts.getRawParameterValue ("ratio")->load());
    float knee = proc.apvts.getRawParameterValue ("knee")->load();
    auto xForDb = [&curve] (float db) { return curve.getX() + 18 + (db + 48.0f) / 48.0f * (curve.getWidth() - 36); };
    auto yForDb = [&curve] (float db) { return curve.getBottom() - 14 - (db + 48.0f) / 48.0f * (curve.getHeight() - 28); };
    // threshold dashed line, contained inside the box, silver
    {
        float tx = xForDb (thr);
        g.setColour (dim);
        for (float y = curve.getY() + 22; y < curve.getBottom() - 24; y += 9.0f)
            g.fillRect (tx - 0.75f, y, 1.5f, 5.0f);
        g.setColour (red.brighter (0.2f));
        g.setFont (juce::Font (juce::FontOptions (10.5f)));
        g.drawText ("threshold", juce::Rectangle<float> (tx - 34, curve.getBottom() - 18, 68, 13), juce::Justification::centred);
    }
    juce::Path line;
    for (float db = -48.0f; db <= 0.0f; db += 1.0f)
    {
        float over = db - thr, gr;
        if (knee > 0.1f && over > -knee * 0.5f && over < knee * 0.5f)
        { float t = over + knee * 0.5f; gr = (1.0f - 1.0f / ratio) * t * t / (2.0f * knee); }
        else gr = over > 0 ? over * (1.0f - 1.0f / ratio) : 0.0f;
        float x = xForDb (db), y = yForDb (db - gr);
        if (db == -48.0f) line.startNewSubPath (x, y); else line.lineTo (x, y);
    }
    g.setColour (red);
    g.strokePath (line, juce::PathStrokeType (2.4f));
    float dotDb = juce::jlimit (-48.0f, 0.0f, proc.inLevelDb.load() + proc.stageDb.load()
                                + proc.apvts.getRawParameterValue ("input")->load()); // staged level the curve actually hears
    float dotOver = dotDb - thr;
    float dotGr = dotOver > 0 ? dotOver * (1.0f - 1.0f / ratio) : 0.0f;
    g.setColour (cream);
    g.fillEllipse (xForDb (dotDb) - 4, yForDb (dotDb - dotGr) - 4, 8, 8);
    g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("IN - OUT", curve.translated (12, 8).withHeight (15), juce::Justification::topLeft);
    float gr = proc.grDb.load();
    auto grPill = juce::Rectangle<float> (curve.getRight() - 104, curve.getY() + 8, 92, 20);
    float grAlpha = (quizIdx >= 0 && quizAnswered < 0 && quizFadeKnob == -2) ? quizFade : 1.0f;
    g.setColour (juce::Colour (0xff1d2025).withAlpha (grAlpha)); g.fillRoundedRectangle (grPill, 10.0f);
    g.setColour ((gr < -8.0f ? red : cream).withAlpha (grAlpha));
    g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    g.drawText (gr < -8.0f ? "OVERCOOKED" : "GR " + juce::String (gr, 1) + " dB",
                grPill, juce::Justification::centred);
    g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (10.5f)));
    g.drawText ("squeeze only what needs it", juce::Rectangle<float> (42, 262, 392, 14), juce::Justification::centred);

    // GAIN MATCH above the gauge
    bool gm = proc.apvts.getRawParameterValue ("gainmatch")->load() > 0.5f;
    bool delta = proc.apvts.getRawParameterValue ("delta")->load() > 0.5f;
    g.setColour (white); g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    g.drawText ("GAIN MATCH", juce::Rectangle<float> (452, 112, 92, 15), juce::Justification::centredRight);
    g.setColour (gm ? green : dim);
    g.fillEllipse (552, 114, 9, 9);
    g.drawText (gm ? "ON" : "OFF", juce::Rectangle<float> (565, 112, 36, 15), juce::Justification::centredLeft);
    // little black knob right above the circle
    {
        auto cap = juce::Rectangle<float> (538, 128, 24, 24);
        g.setColour (juce::Colour (0xff0a0a0c)); g.fillEllipse (cap.expanded (1.5f));
        juce::ColourGradient grad (juce::Colour (0xff3a3f46), cap.getX(), cap.getY(),
                                   juce::Colour (0xff101114), cap.getX(), cap.getBottom(), false);
        g.setGradientFill (grad); g.fillEllipse (cap);
        g.setColour (panelEdge); g.drawEllipse (cap, 1.2f);
        g.setColour (cream);
        g.drawLine (550, 140, 550, 131, 2.2f);
    }
    // Pressure gauge, words reading around the outside
    {
        float cx = 550, cy = 216, r = 56;
        g.setColour (juce::Colour (0xff101216)); g.fillEllipse (cx - r, cy - r, r * 2, r * 2);
        g.setColour (panelEdge); g.drawEllipse (cx - r, cy - r, r * 2, r * 2, 2.0f);
        // RED LEARNING LINE (restored repeat): while LEARN cooks the
        // red arc ticks around the gauge with progress, every LEARN;
        // learned, it settles at the right pressure (squeeze amount).
        bool learningNow = proc.learnState.load() == 1;
        // RED MARK LAW: red arc stays where it landed (peak-hold),
        // only the hand/needle goes back down with live pressure.
        // While LEARN cooks the red ticks around with progress.
        float needleFrac = learningNow
            ? juce::jlimit (0.0f, 1.0f, proc.learnProgress.load())
            : juce::jlimit (0.0f, 1.0f, -gr / 12.0f);
        float markNow = proc.pressureMarkFrac.load();
        float frac = learningNow ? needleFrac
            : markNow > 0.001f ? markNow : needleFrac; // Task C: red arc stays at mark
        juce::Path arc;
        arc.addCentredArc (cx, cy, r - 7, r - 7, 0, -2.35f, -2.35f + 4.7f * frac, true);
        g.setColour (red);
        g.strokePath (arc, juce::PathStrokeType (5.0f));
        float markFrac = proc.pressureMarkFrac.load();
        if (! learningNow && markFrac > 0.001f) // landed tick AT THE MARK, stays put while hand moves
        {
            float ma = -2.35f + 4.7f * markFrac;
            g.setColour (red.brighter (0.45f));
            g.drawLine (cx + std::sin (ma) * (r - 13), cy - std::cos (ma) * (r - 13),
                        cx + std::sin (ma) * (r - 2),  cy - std::cos (ma) * (r - 2), 3.4f);
        }
        for (int i = 0; i <= 10; ++i)
        {
            float a = -2.35f + 4.7f * i / 10.0f;
            g.setColour (learningNow && i / 10.0f <= frac ? red.brighter (0.3f) : dim);
            g.drawLine (cx + std::sin (a) * (r - 14), cy - std::cos (a) * (r - 14),
                        cx + std::sin (a) * (r - 9), cy - std::cos (a) * (r - 9), 1.4f);
        }
        float na = -2.35f + 4.7f * needleFrac; // hand returns, red stays
        g.setColour (red.brighter (0.25f));
        g.drawLine (cx, cy, cx + std::sin (na) * (r - 18), cy - std::cos (na) * (r - 18), 3.2f);
        g.setColour (cream); g.fillEllipse (cx - 5, cy - 5, 10, 10);
        g.setColour (white); g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        g.drawText (learningNow ? "COOKING" : delta ? "SQUEEZE ONLY" : "PRESSURE",
                    juce::Rectangle<float> (cx - 52, cy + 24, 104, 14), juce::Justification::centred);
        auto word = [&g, cx, cy] (const char* t, float ang, juce::Colour c, float rot)
        {
            float wx = cx + std::sin (ang) * 74.0f, wy = cy - std::cos (ang) * 74.0f;
            g.setColour (c); g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            g.saveState();
            g.addTransform (juce::AffineTransform::rotation (rot, wx, wy));
            g.drawText (t, juce::Rectangle<float> (wx - 44, wy - 8, 88, 16), juce::Justification::centred);
            g.restoreState();
        };
        // State words POP: the live state lights red+bold, rest dim.
        // SIMMER pops at 0.3-3dB squeeze, SQUEEZE 3-8, COOK over 8,
        // SERVE when the hand rests. (Was: all static, simmer dead.)
        int ps = learningNow ? -1 : proc.pressureState.load();
        auto stateWord = [&] (const char* t, float ang, float rot, int state) {
            bool on = ps == state;
            float wx = cx + std::sin (ang) * 74.0f, wy = cy - std::cos (ang) * 74.0f;
            if (on) { g.setColour (red); g.fillEllipse (wx - 4, wy - 20, 8, 8); }
            word (t, ang, on ? red.brighter (0.35f) : dim, rot);
        };
        stateWord ("SIMMER", -0.95f, -0.95f, 1);
        stateWord ("SQUEEZE", 0.95f, 0.95f, 2);
        stateWord ("COOK", 2.25f, 2.25f - 3.14159f, 3);
        stateWord ("SERVE", -2.25f, -2.25f + 3.14159f, 0);
        g.setColour (red); g.fillEllipse (cx - 82, cy - 3, 6, 6); g.fillEllipse (cx + 76, cy - 3, 6, 6);
    }

    // ---- LEVELS IN/OUT ----
    auto lv = juce::Rectangle<float> (644, 104, 178, 196);
    g.setColour (panel); g.fillRoundedRectangle (lv, 10.0f);
    g.setColour (panelEdge); g.drawRoundedRectangle (lv, 10.0f, 1.2f);
    g.setColour (gold); g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText (quizFace ? "TEACHER QUIZ" : "LEVELS", lv.withHeight (24).translated (0, 6), juce::Justification::centred);
    if (quizFace)
    {
        g.setColour (cream); g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawFittedText (quizQ, juce::Rectangle<int> ((int)lv.getX()+14,(int)lv.getY()+36,150,84),
                          juce::Justification::centred, 5, 0.85f);
        // quiz button colours synced in syncChildState().
    }
    g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (10.0f)));
    g.drawText ("dB", juce::Rectangle<float> (lv.getRight() - 26, lv.getY() + 34, 20, 12), juce::Justification::centred);
    static const char* marks[] = { "0", "-3", "-6", "-12", "-24" };
    static const float markDb[] = { 0, -3, -6, -12, -24 };
    for (int i = 0; i < 5 && ! quizFace; ++i)
    {
        float y = lv.getY() + 36 + (1.0f - (markDb[i] + 30.0f) / 30.0f) * 128.0f;
        g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (10.0f)));
        g.drawText (marks[i], juce::Rectangle<float> (lv.getX() + 14, y - 6, 26, 12), juce::Justification::centredRight);
    }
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
        g.fillRect (well.getX() + 2.0f, ty - 1.0f, well.getWidth() - 4.0f, 2.0f);
        g.setColour (white); g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        g.drawText (label, juce::Rectangle<float> (x - 6, well.getBottom() + 5, 42, 15), juce::Justification::centred);
    };
    if (! quizFace) { meter (lv.getX() + 52, proc.inLevelDb.load(), "IN");
    meter (lv.getX() + 104, proc.outLevelDb.load(), "OUT"); }

    // ---- Knob names ----
    g.setColour (red.brighter (0.25f));
    g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText ("SET THE PRESSURE", juce::Rectangle<float> (18, 312, 180, 16), juce::Justification::centredLeft);
    g.setColour (dim); g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ("drag or double-tap a knob - your spot holds", juce::Rectangle<float> (560, 312, 262, 16), juce::Justification::centredRight);
    static const char* sub[] = { "trim in", "where it grabs", "how hard it squeezes", "catch speed",
                                 "let go", "soft / hard", "bring it back", "dry + cooked", "seasoning" };
    static const char* rangeMin[] = { "-12dB", "-40dB", "1:1", "0.1ms", "10ms", "0dB", "-6dB", "0%", "0" };
    static const char* rangeMax[] = { "+12dB", "0dB", "20:1", "100ms", "1000ms", "24dB", "+18dB", "100%", "10" };
    bool quizPending = quizIdx >= 0 && quizAnswered < 0;
    for (int k = 0; k < 9; ++k)
    {
        float x = 18.0f + k * 91.0f;
        float a = (quizPending && k == quizFadeKnob) ? quizFade : 1.0f; // answer faded off face
        g.setColour (white.withAlpha (a));
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        g.drawText (GuttaPressureCookerProcessor::knobName (k),
                    juce::Rectangle<float> (x - 4, 328, 92, 17), juce::Justification::centred);
        g.setColour (dim.withAlpha (a)); g.setFont (juce::Font (juce::FontOptions (10.5f)));
        g.drawText (sub[k], k == 2 ? juce::Rectangle<float> (x - 16, 344, 116, 14)
                                   : juce::Rectangle<float> (x - 4, 344, 92, 14),
                    juce::Justification::centred);
        // Range labels at both ends of every slider (numbers + ranges).
        g.setFont (juce::Font (juce::FontOptions (8.0f)));
        g.drawText (rangeMin[k], juce::Rectangle<float> (x, 358, 42, 10), juce::Justification::centredLeft);
        g.drawText (rangeMax[k], juce::Rectangle<float> (x + 42, 358, 42, 10), juce::Justification::centredRight);
        // knob textbox colour set once in ctor
        // SOLO pill under each knob.
        auto pill = juce::Rectangle<float> (x + 14, 410, 56, 19);
        bool soloOn = proc.soloMode() == k + 1;
        g.setColour (soloOn ? red.darker (0.15f) : juce::Colour (0xff1d2025));
        g.fillRoundedRectangle (pill, 9.0f);
        g.setColour (soloOn ? red.brighter (0.3f) : panelEdge);
        g.drawRoundedRectangle (pill, 9.0f, 1.0f);
        g.setColour (soloOn ? white : dim);
        g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        g.drawText ("SOLO", pill, juce::Justification::centred);
    }
    g.setColour (proc.soloMode() != 0 ? cream : dim);
    g.setFont (juce::Font (juce::FontOptions (11.5f, proc.soloMode() != 0 ? juce::Font::bold : juce::Font::plain)));
    g.drawText (proc.soloMode() != 0
                  ? juce::String ("SOLO ") + GuttaPressureCookerProcessor::knobName (proc.soloMode() - 1)
                        + " - " + GuttaPressureCookerProcessor::soloWhy (proc.soloMode())
                        + " - click SOLO again for full cook"
                  : juce::String ("click SOLO under a knob to hear that move alone"),
                juce::Rectangle<float> (18, 433, 804, 16), juce::Justification::centred);

    // ---- WHY producer page (open): readable, covers curve/levels ----
    if (! covered)
    {
        auto page = juce::Rectangle<float> (18, 104, 804, 196);
        g.setColour (panel); g.fillRoundedRectangle (page, 10.0f);
        g.setColour (gold.withAlpha (0.6f)); g.drawRoundedRectangle (page, 10.0f, 1.4f);
        g.setColour (red); g.fillRoundedRectangle (page.withWidth (6.0f), 3.0f);
        g.setColour (white); g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        g.drawText ("PRODUCER IN THE ROOM - WHY EACH MOVE",
                    juce::Rectangle<float> (36, 112, 700, 20), juce::Justification::centredLeft);
        g.setColour (cream); g.setFont (juce::Font (juce::FontOptions (11.5f)));
        g.drawFittedText (proc.teacherLine() + (quizIdx >= 0 && quizAnswered >= 0 ? " | " + quizA : juce::String()),
                          juce::Rectangle<int> (36, 136, 768, 158),
                          juce::Justification::topLeft, 13, 0.85f);
    }

    // ---- Producer box covered, Class centered ----
    auto box = juce::Rectangle<float> (18, 470, 804, 44);
    // Quiz box stays RED, wrong stays red, right turns GREEN.
    juce::Colour boxColour = juce::Colour (0xff191c20);
    if (quizIdx >= 0 && ls == 2)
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
        g.drawText (quizAnswered == 0 ? "Wrong - press OPEN to check"
                    : quizAnswered == 1 ? "Right! Press OPEN to see it"
                    : quizIdx >= 0 ? "Press A or B - answer faded off the face"
                    : ls == 2 ? "tap OPEN - cover back anytime"
                            : "after LEARN, tap OPEN - cover back anytime",
                    juce::Rectangle<float> (36, 493, 262, 15), juce::Justification::centredLeft);
        auto pillR = juce::Rectangle<float> (420 - 118, 474, 236, 36);
        g.setColour (juce::Colour (0xff101216)); g.fillRoundedRectangle (pillR, 18.0f);
        g.setColour (gold.withAlpha (0.55f)); g.drawRoundedRectangle (pillR, 18.0f, 1.2f);
        g.setColour (red.brighter (0.15f));
        g.setFont (scriptFont (30.0f));
        g.drawText ("Class Is In Session", pillR, juce::Justification::centred);
    }
    else
    {
        g.setColour (cream); g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText (quizAnswered == 1 ? "Right! WHY page open above - COVER to go back"
                    : quizAnswered == 0 ? "Wrong - answer + why on the page above - COVER to go back"
                    : "WHY page open above - COVER to go back",
                    juce::Rectangle<float> (36, 493, 520, 15), juce::Justification::centredLeft);
    }
    // OPEN button state synced in syncChildState().
}
