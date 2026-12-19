// GUTTA KITCHEN TIMER face v6 ONLY (2026-12-16 update): clean rebuild,
// old paint removed, no patch paint. Gray/black/red set face, crown +
// GUTTA, red script Kitchen Timer, AUTO preset box, A dry / B timed,
// red LEARN, REVERB arcs + timer dial + DELAY bars, LEVELS IN/OUT,
// five black sliding knobs SPACE/TIME/ECHO/WET/OUTPUT with red numbers,
// covered PRODUCER IN THE ROOM, Class Is In Session, OPEN right.
// LEARN clocks a full 25 seconds; dial hand sweeps the count, DING timed.
// v1.0.5 CPU only (face v6 pixels/DSP/numbers exact): dirty-rect
// repaints (levels rect + wet arcs/bars only when level hash moves,
// dial/LEARN pill on progress, main panel on knob moves, full face
// only on learnState/preset change or his tap) + clip-aware paint
// sections. Idle was 0 repaint and stays 0; playback no longer
// repaints the whole 840x525 face up to 20x/sec.
// v1.0.1 (face v6 geometry exact, text/behaviour only): ranges under
// every knob, tap knob name = SOLO that job, OPEN box tap = WHY pages,
// quiz answer fades pending then pops back right/wrong + explanation.
#include "PluginEditor.h"
#include <cmath>

namespace {
const juce::Colour bgTop { 0xff2e3339 }, bgBot { 0xff212428 },
    panel { 0xff121418 }, panelEdge { 0xff454c55 }, red { 0xffe01e2b },
    pinkRed { 0xffff5a5f }, gold { 0xfff2b33d }, cream { 0xfffff3d6 },
    dim { 0xff9aa3ad }, green { 0xff35d461 }, white { 0xffffffff },
    orange { 0xffc46a2b }, greyBtn { 0xff3a3f46 };
juce::Font scriptFont (float h)
{ return juce::Font (juce::FontOptions (juce::Font::getDefaultSerifFontName(), h,
                                        juce::Font::bold | juce::Font::italic)); }
juce::Font boldFont (float h)
{ return juce::Font (juce::FontOptions (h, juce::Font::bold)); }
} // namespace

namespace {
// v1.0.5 dirty rects in 840x525 face coords. Level moves repaint
// only the meters + the wet-lit REVERB arcs / DELAY bars (their
// alpha rides wetLevelDb, so skipping them would freeze pixels).
const juce::Rectangle<float> kArcs   { 36, 104, 204, 222 };
const juce::Rectangle<float> kBars   { 496, 104, 134, 222 };
const juce::Rectangle<float> kLevels { 644, 104, 178, 222 };
const juce::Rectangle<float> kMain   { 18, 104, 612, 222 };
const juce::Rectangle<float> kDial   { 280, 118, 168, 190 };
const juce::Rectangle<float> kLearnPill { 650, 54, 172, 40 };
const juce::Rectangle<float> kAB     { 306, 58, 70, 34 };
const juce::Rectangle<float> kLabels { 18, 330, 804, 106 };
const juce::Rectangle<float> kProducer { 18, 440, 804, 68 };
const juce::Rectangle<float> kOpenPill { 712, 457, 110, 34 };
} // namespace

void GuttaKitchenTimerEditor::requestRepaint (juce::Rectangle<float> logical)
{
    if (! wasShowing) return; // close-all: never repaint a hidden face
    float sc = getWidth() / 840.0f;
    auto r = (logical * sc).toNearestInt();
    ++repaintReqCount;
    repaintReqArea += (long long) r.getWidth() * r.getHeight();
    repaint (r);
}
void GuttaKitchenTimerEditor::requestRepaint()
{
    if (! wasShowing) return; // close-all: never repaint a hidden face
    ++repaintReqCount;
    repaintReqArea += (long long) getWidth() * getHeight();
    repaint();
}

struct GuttaKitchenTimerEditor::Look : juce::LookAndFeel_V4
{
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h,
                           float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider& sl) override
    {
        float cy = (float) y + h * 0.5f;
        g.setColour (juce::Colour (0xff8a929c));
        g.fillRoundedRectangle ((float) x, cy - 1.5f, (float) w, 3.0f, 1.5f);
        float r = 15.0f;
        auto cap = juce::Rectangle<float> (pos - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colour (0xff050506));
        g.fillEllipse (cap.expanded (2.0f));
        juce::ColourGradient grad (juce::Colour (0xff2c3036), cap.getX(), cap.getY(),
                                   juce::Colour (0xff0c0d10), cap.getX(), cap.getBottom(), false);
        g.setGradientFill (grad);
        g.fillEllipse (cap);
        g.setColour (juce::Colour (0xffc8ced6));
        g.drawEllipse (cap, 1.6f);
        double ang = -2.35 + 4.7 * sl.valueToProportionOfLength (sl.getValue());
        g.setColour (white);
        g.drawLine (pos, cy, pos + (float) std::sin (ang) * (r - 4.0f),
                    cy - (float) std::cos (ang) * (r - 4.0f), 2.6f);
        g.fillEllipse (pos - 3.0f, cy - 3.0f, 6.0f, 6.0f);
    }
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int,
                       juce::ComboBox&) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f);
        g.setColour (juce::Colour (0xff171a1e));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (panelEdge);
        g.drawRoundedRectangle (r, 8.0f, 1.2f);
        juce::Path tri;
        float tx = (float) w - 24.0f, ty = h * 0.5f;
        tri.addTriangle (tx - 7.0f, ty - 4.0f, tx + 7.0f, ty - 4.0f, tx, ty + 5.0f);
        g.setColour (white);
        g.fillPath (tri);
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return boldFont (16.0f); }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    { label.setBounds (14, 0, box.getWidth() - 44, box.getHeight()); }
};

GuttaKitchenTimerEditor::GuttaKitchenTimerEditor (GuttaKitchenTimerProcessor& p)
    : AudioProcessorEditor (&p), proc (p), look (std::make_unique<Look>())
{
    setLookAndFeel (look.get());
    for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k)
    {
        auto& s = knobs[k];
        s.setName (GuttaKitchenTimerProcessor::knobId (k));
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 18);
        s.setColour (juce::Slider::textBoxTextColourId, pinkRed); // v6 red numbers
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s.setDoubleClickReturnValue (false, 0.0);
        s.setSliderSnapsToMousePosition (false);
        s.onDragStart = [this, k] { dragging[k] = true; snapCountdown[k] = 0; };
        s.onDragEnd = [this, k]
        {
            dragging[k] = false; snapCountdown[k] = 0;
            if (unlocked[k]) learnedVal[k] = (float) knobs[k].getValue();
        };
        s.addMouseListener (this, false);
        addAndMakeVisible (s);
        att[k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            proc.apvts, GuttaKitchenTimerProcessor::knobId (k), s);
        learnedVal[k] = (float) s.getValue();
    }
    knobs[0].textFromValueFunction = [] (double v) { return juce::String (v, 0) + "%"; };
    knobs[1].textFromValueFunction = [] (double v)
        { return juce::String (GuttaKitchenTimerProcessor::timeName ((int) std::round (v))); };
    knobs[2].textFromValueFunction = [] (double v) { return juce::String (v, 0) + "%"; };
    knobs[3].textFromValueFunction = [] (double v) { return juce::String (v, 0) + "%"; };
    knobs[4].textFromValueFunction = [] (double v)
        { return (v >= 0 ? "+" : "") + juce::String (v, 1) + "dB"; };
    for (auto& s : knobs) s.updateText();

    for (int i = 0; i < GuttaKitchenTimerProcessor::numPresets; ++i)
        presetBox.addItem (GuttaKitchenTimerProcessor::presetName (i), i + 1);
    presetBox.setColour (juce::ComboBox::textColourId, white);
    presetBox.onChange = [this]
    {
        int idx = presetBox.getSelectedId() - 1;
        if (idx >= 0) { lastPreset = idx; resetQuizFace(); quizIdx=-1;
            covered=true; whyPage=0;
            proc.applyPreset (idx); }
    };
    lastPreset = (int) proc.apvts.getRawParameterValue ("preset")->load();
    presetBox.changeItemText (1, juce::String ("AUTO  .  ")
        + GuttaKitchenTimerProcessor::presetName (juce::jlimit (1, 4, proc.detectedSource.load())));
    presetBox.setSelectedId (lastPreset + 1, juce::dontSendNotification);
    addAndMakeVisible (presetBox);

    auto styleBtn = [this] (juce::TextButton& btn)
    {
        btn.setColour (juce::TextButton::textColourOffId, white);
        btn.setColour (juce::TextButton::textColourOnId, white);
        btn.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        btn.setColour (juce::TextButton::buttonOnColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (btn);
    };
    styleBtn (aBtn); styleBtn (bBtn); styleBtn (learnBtn); styleBtn (openBtn);
    styleBtn (quizBtnA); styleBtn (quizBtnB);
    quizBtnA.setVisible (false); quizBtnB.setVisible (false);
    quizBtnA.onClick = [this] { answerQuiz (0); };
    quizBtnB.onClick = [this] { answerQuiz (1); };
    aBtn.onClick = [this] { if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f); requestRepaint (kAB); };
    bBtn.onClick = [this] { if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f); requestRepaint (kAB); };
    learnBtn.onClick = [this]
    {
        covered = true; whyPage = 0;
        resetQuizFace(); quizIdx = -1;
        for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k) unlocked[k] = false;
        if (auto* par = proc.apvts.getParameter ("learn")) par->setValueNotifyingHost (1.0f);
        proc.startLearn(); requestRepaint(); // his tap: whole face resets
    };
    openBtn.onClick = [this]
    {
        if (openLocked()) return;
        if (proc.learnState.load() == 2) { covered = ! covered; requestRepaint (kProducer); }
    };
    setResizable (true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (840.0 / 525.0);
    setResizeLimits (672, 420, 1050, 656); // shrink to see DAW, grow but still fit 1280x800 + host chrome
    setSize (840, 525); // default leaves DAW visible, no dragging owed
    setOpaque (true);
    // Close-all: no ctor timer - a host may create the editor hidden
    // (created-hidden hole). Hooks start it on show.
    wasShowing = isShowing();
    if (wasShowing)
        startTimerHz (20);
}
GuttaKitchenTimerEditor::~GuttaKitchenTimerEditor()
{
    stopTimer(); presetBox.hidePopup(); setLookAndFeel (nullptr);
}

// v1.0.6 window law: LUNA owns the host window; our side leaves no
// reason for it to stay - hidden = timer stopped, preset desktop
// popup dismissed, zero repaint/state mutation. Re-show = full
// repaint so no stale skin survives a song switch.
void GuttaKitchenTimerEditor::handleShowingChanged (bool showing)
{
    if (showing)
    {
        wasShowing = true;
        lastFaceHash = lastLevelHash = lastLearnHash = LLONG_MIN;
        lastKnobHash = lastWetHash = LLONG_MIN; // no stale skin
        startTimerHz (20);
        requestRepaint(); // ONE full clean repaint
    }
    else
    {
        wasShowing = false; // unconditional: also covers created-hidden
        stopTimer();
        presetBox.hidePopup(); // preset menu dies with the window
    }
}
void GuttaKitchenTimerEditor::visibilityChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaKitchenTimerEditor::parentHierarchyChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaKitchenTimerEditor::setEditorShowingForTest (bool showing)
{ showingForTest = showing; handleShowingChanged (showing); }

void GuttaKitchenTimerEditor::timerCallback()
{
    ++timerTicks;
    // Ancestor/peer hide fires neither JUCE hook: self-stop here so
    // timer + preset popup + repaints all die within one tick.
    if (! isShowing() && ! showingForTest) { handleShowingChanged (false); return; }
    int preset = (int) proc.apvts.getRawParameterValue ("preset")->load();
    if (preset != lastPreset)
    {
        lastPreset = preset;
        presetBox.setSelectedId (preset + 1, juce::dontSendNotification);
    }
    auto autoText = juce::String ("AUTO  .  ")
        + GuttaKitchenTimerProcessor::presetName (juce::jlimit (1, 4, proc.detectedSource.load()));
    if (presetBox.getItemText (0) != autoText)
    {
        presetBox.changeItemText (1, autoText);
        presetBox.repaint();
    }
    int ls = proc.learnState.load();
    if (ls == 2 && lastLearnState != 2)
        for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k)
        { learnedVal[k] = (float) knobs[k].getValue(); unlocked[k] = false; snapCountdown[k] = 0; }
    lastLearnState = ls;
    if (ls == 2 && proc.numbersGliding())
    {
        for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k)
            if (! unlocked[k]) learnedVal[k] = (float) knobs[k].getValue();
    }
    else if (ls == 2) snapbackTick();
    quizTick();
    // v1.0.5 dirty-rect poll: same quantized state as v1.0.4, split
    // by rect. covered/quiz changes repaint their own rects at the
    // tap (preset/LEARN taps still land here as face changes).
    long long levelHash = (int)(proc.inLevelDb.load() * 4) * 131
        + (int)(proc.outLevelDb.load() * 4) * 137;
    long long wetHash = (int)(proc.wetLevelDb.load() * 4) * 139;
    long long learnHash = ls * 1000003LL + (int)(proc.learnProgress.load() * 100);
    long long knobHash = 0;
    for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k)
        knobHash += (long long)(knobs[k].getValue() * 10) * (167 + k);
    long long faceHash = ls * 1000003LL + preset * 149;
    bool faceMoved = faceHash != lastFaceHash;
    lastFaceHash = faceHash;
    if (faceMoved) requestRepaint(); // learnState/preset: whole face
    else
    {
        if (learnHash != lastLearnHash)
        { requestRepaint (kDial); requestRepaint (kLearnPill); }
        if (knobHash != lastKnobHash) requestRepaint (kMain);
        if (wetHash != lastWetHash)
        { requestRepaint (kArcs); requestRepaint (kBars); }
        if (levelHash != lastLevelHash) requestRepaint (kLevels);
    }
    lastLearnHash = learnHash; lastKnobHash = knobHash;
    lastLevelHash = levelHash; lastWetHash = wetHash;
}
void GuttaKitchenTimerEditor::snapbackTick()
{
    for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k)
    {
        if (unlocked[k] || dragging[k] || knobs[k].isMouseButtonDown())
        { snapCountdown[k] = 0; continue; }
        float v = (float) knobs[k].getValue();
        float diff = learnedVal[k] - v;
        if (std::abs (diff) > 0.001f)
        {
            if (++snapCountdown[k] > 24)
            {
                float step = diff * 0.15f;
                float land = (float) juce::jmax (0.35, knobs[k].getInterval() * 4.0);
                knobs[k].setValue (std::abs (diff) < land ? learnedVal[k] : v + step,
                                   juce::sendNotificationSync);
            }
        }
        else snapCountdown[k] = 0;
    }
}
void GuttaKitchenTimerEditor::unlockKnob (int k)
{
    if (proc.learnState.load() != 2) return;
    unlocked[k] = true;
    snapCountdown[k] = 0;
    learnedVal[k] = (float) knobs[k].getValue();
    requestRepaint (kLabels); // YOURS tag only
}
void GuttaKitchenTimerEditor::resized()
{
    float s = getWidth() / 840.0f;
    auto R = [s] (int x, int y, int w, int h)
    { return juce::Rectangle<int> ((int) (x * s), (int) (y * s), (int) (w * s), (int) (h * s)); };
    presetBox.setBounds (R (18, 58, 272, 34));
    aBtn.setBounds (R (306, 58, 34, 34));
    bBtn.setBounds (R (342, 58, 34, 34));
    learnBtn.setBounds (R (650, 54, 172, 40));
    for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k)
        knobs[k].setBounds (R (18 + k * 162, 386, 148, 48));
    openBtn.setBounds (R (712, 457, 110, 34)); // centered in producer box, never dipping out
    quizBaseA = R (658, 212, 150, 27); // centered in quiz panel, not low/dipping
    quizBaseB = R (658, 244, 150, 27);
    applyQuizButtonBounds();
}
void GuttaKitchenTimerEditor::mouseDown (const juce::MouseEvent& ev)
{
    float s = getWidth() / 840.0f;
    auto p = ev.position / s;
    if (juce::Rectangle<float> (644, 104, 178, 30).contains (p)
        && proc.learnState.load() == 2) { toggleQuiz(); return; }
    // Tap a knob NAME = SOLO that one job, tap again = off. Same v6 face.
    for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k)
        if (juce::Rectangle<float> (18.0f + k * 162.0f, 348, 148, 40).contains (p))
        { toggleSolo (k); return; }
    if (juce::Rectangle<float> (68, 110, 140, 40).contains (p))
    { toggleSolo (GuttaKitchenTimerProcessor::Space); return; }  // REVERB = room only
    if (juce::Rectangle<float> (498, 110, 140, 40).contains (p))
    { toggleSolo (GuttaKitchenTimerProcessor::Echo); return; }   // DELAY = repeats only
    // OPEN box: tap walks lesson -> WHY each knob -> reverb vs delay.
    if (! covered && juce::Rectangle<float> (18, 440, 686, 68).contains (p))
    { cycleWhyPage(); return; }
}
void GuttaKitchenTimerEditor::toggleSolo (int knob)
{
    int mode = knob + 1;
    proc.setSolo (proc.soloMode() == mode ? 0 : mode);
    requestRepaint (kMain); requestRepaint (kLabels); // SOLO headers + tag
}
void GuttaKitchenTimerEditor::cycleWhyPage()
{
    whyPage = (whyPage + 1) % 7;
    requestRepaint (kProducer);
}
void GuttaKitchenTimerEditor::resetQuizFace()
{
    quizFace = false; quizAnswered = -1; quizPicked = -1;
    quizPending = false; quizRevealed = false;
    quizFade = 1.0f; quizRevealTicks = 0; quizPopTicks = 0;
    quizBtnA.setVisible (false); quizBtnB.setVisible (false);
    quizBtnA.setAlpha (1.0f); quizBtnB.setAlpha (1.0f);
    quizBtnA.setColour (juce::TextButton::textColourOffId, white);
    quizBtnB.setColour (juce::TextButton::textColourOffId, white);
    applyQuizButtonBounds();
}
void GuttaKitchenTimerEditor::applyQuizButtonBounds()
{
    int pop = quizPopTicks > 0 ? quizPopTicks : 0; // pops back a touch bigger, settles
    quizBtnA.setBounds (quizBaseA.expanded (pop, pop / 2));
    quizBtnB.setBounds (quizBaseB.expanded (pop, pop / 2));
}
void GuttaKitchenTimerEditor::quizTick()
{
    if (quizPending)
    {
        // Answer fades out while it locks in (~0.9s at 20Hz), no peeking.
        quizFade = juce::jmax (0.06f, quizFade - 1.0f / 12.0f);
        quizBtnA.setAlpha (quizFade); quizBtnB.setAlpha (quizFade);
        if (--quizRevealTicks <= 0)
        {
            quizPending = false; quizRevealed = true;
            quizFade = 1.0f; quizPopTicks = 6;
            quizBtnA.setAlpha (1.0f); quizBtnB.setAlpha (1.0f);
            quizBtnA.setColour (juce::TextButton::textColourOffId,
                                quizCorrect == 0 ? green : (quizPicked == 0 ? red : white));
            quizBtnB.setColour (juce::TextButton::textColourOffId,
                                quizCorrect == 1 ? green : (quizPicked == 1 ? red : white));
            applyQuizButtonBounds();
        }
        requestRepaint (kLevels); requestRepaint (kOpenPill);
    }
    else if (quizPopTicks > 0)
    {
        --quizPopTicks;
        applyQuizButtonBounds();
        requestRepaint (kLevels); requestRepaint (kOpenPill);
    }
}
void GuttaKitchenTimerEditor::mouseDoubleClick (const juce::MouseEvent& ev)
{
    if (proc.learnState.load() != 2) return;
    for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k)
        if (ev.eventComponent == &knobs[k]
            || knobs[k].getBounds().contains (ev.getEventRelativeTo (this).getPosition()))
            unlockKnob (k);
}
void GuttaKitchenTimerEditor::answerQuiz (int picked)
{
    if (! quizFace || quizAnswered >= 0) return;
    quizPicked = picked;
    quizAnswered = (picked == quizCorrect) ? 1 : 0;
    quizPending = true; quizRevealed = false;
    quizFade = 1.0f; quizRevealTicks = 18; quizPopTicks = 0;
    requestRepaint (kLevels); requestRepaint (kOpenPill);
}
void GuttaKitchenTimerEditor::toggleQuiz()
{
    if (quizFace) { bool wasRevealed = quizRevealed; int keepIdx = quizIdx;
        resetQuizFace(); quizIdx = keepIdx; quizRevealed = wasRevealed;
        requestRepaint (kLevels); requestRepaint (kProducer); return; }
    resetQuizFace();
    quizFace = true; covered = true;
    auto& rng = juce::Random::getSystemRandom();
    int next = quizIdx; while (next == quizIdx) next = rng.nextInt (10);
    quizIdx = next;
    int timeIdx = (int) std::round (proc.apvts.getRawParameterValue ("time")->load());
    juce::String right, wrong, why;
    if (quizIdx == 0) { quizQ="QUIZ: what did I do first, before the space?";
        right="Gain staged peak to about -12"; wrong="Turned WET up first";
        why="peak "+juce::String(proc.learnPeakDb.load(),1)+" staged "
           +juce::String(proc.stageDb.load(),1)+" first. GAIN STAGE top lesson."; }
    else if (quizIdx == 1) { quizQ="QUIZ: pre-delay does what?";
        right="Gap before the room, words upfront"; wrong="How long the room rings";
        why="pre-delay "+juce::String(proc.predelayMs.load(),0)+"ms = gap before the room."; }
    else if (quizIdx == 2) { quizQ="QUIZ: decay / SPACE does what?";
        right="How long the room rings"; wrong="How many echoes";
        why="decay "+juce::String(proc.decaySec.load(),1)+"s, done before the next line."; }
    else if (quizIdx == 3) { quizQ="QUIZ: damping + filters do what?";
        right="Tail dark and clean, no mud"; wrong="Make the voice louder";
        why="damping kills hiss first, filters cut mud out the tail."; }
    else if (quizIdx == 4) { quizQ="QUIZ: what echo time did I set?";
        right=juce::String (GuttaKitchenTimerProcessor::timeName (timeIdx))+" synced to tempo";
        wrong="Free time, off the beat";
        why="TIME "+juce::String (GuttaKitchenTimerProcessor::timeName (timeIdx))
           +" at "+juce::String(proc.bpm.load(),0)+" BPM, on the grid."; }
    else if (quizIdx == 5) { quizQ="QUIZ: ECHO / feedback does what?";
        right="How many echoes"; wrong="Size of the room";
        why="ECHO "+juce::String(proc.apvts.getRawParameterValue("echo")->load(),0)
           +"% = about 2-3 repeats then dies; way more is a cave."; }
    else if (quizIdx == 6) { quizQ="QUIZ: DUCK does what?";
        right="Space dips under your voice"; wrong="Voice dips under the space";
        why="duck "+juce::String(proc.duckDb.load(),1)+"dB keeps you upfront, blooms in gaps."; }
    else if (quizIdx == 7) { quizQ="QUIZ: how long does LEARN clock?";
        right="Full 25 seconds"; wrong="Half the song, quick";
        why="25 seconds from start or middle hard part, turtle catches it."; }
    else if (quizIdx == 8) { quizQ="QUIZ: WET does what?";
        right="Balance: dry voice vs space"; wrong="Size of the room";
        why="WET "+juce::String(proc.apvts.getRawParameterValue("wet")->load(),0)
           +"% keeps you upfront; words washing out, pull WET down first."; }
    else { quizQ="QUIZ: reverb vs delay, which is which?";
        right="Reverb wash, delay repeats"; wrong="Reverb repeats, delay wash";
        why="SPACE "+juce::String(proc.apvts.getRawParameterValue("space")->load(),0)
           +"% room glues, TIME/ECHO repeats answer on tempo. Solo each, hear it."; }
    quizCorrect = rng.nextBool() ? 1 : 0;
    quizBtnA.setButtonText ("A: " + (quizCorrect==0?right:wrong));
    quizBtnB.setButtonText ("B: " + (quizCorrect==1?right:wrong));
    quizA = juce::String ("ANSWER: ") + (quizCorrect==0?"A":"B") + " - " + why;
    quizBtnA.setVisible (true); quizBtnB.setVisible (true);
    requestRepaint (kLevels); requestRepaint (kProducer);
}

void GuttaKitchenTimerEditor::paint (juce::Graphics& g)
{
    // Face v6, boxes first: header / preset+A/B+LEARN / main+levels /
    // five sliders / producer box. 840x525 opens right on 1280x800.
    // v1.0.5 clip-aware: sections outside the dirty clip skip their
    // text/gradient layout entirely (Boss pattern). Same pixels:
    // every section's ink bounds are inside its guard rect, and the
    // bg/border underlay always paints (raster is clip-bound).
    if (! wasShowing) return; // paint gate: never paint a hidden face
    ++paintCount;
    float s = getWidth() / 840.0f;
    auto clip = g.getClipBounds().toFloat() / s;
    clip.expand (2.0f, 2.0f);
    auto vis = [&clip] (juce::Rectangle<float> r) { return clip.intersects (r); };
    g.addTransform (juce::AffineTransform::scale (s));
    juce::ColourGradient bg (bgTop, 0, 0, bgBot, 0, 525, false);
    g.setGradientFill (bg);
    g.fillRect (juce::Rectangle<float> (0, 0, 840, 525));
    g.setColour (panelEdge);
    g.drawRoundedRectangle (4.5f, 4.5f, 831.0f, 516.0f, 14.0f, 1.2f);
    g.setColour (red); g.fillRect (18.0f, 8.0f, 804.0f, 2.5f);

    int ls = proc.learnState.load();
    bool timed = proc.apvts.getRawParameterValue ("ab")->load() > 0.5f;
    float space = proc.apvts.getRawParameterValue ("space")->load();
    int timeIdx = (int) std::round (proc.apvts.getRawParameterValue ("time")->load());
    float echo = proc.apvts.getRawParameterValue ("echo")->load();
    float bpm = proc.bpm.load();
    float delayMs = GuttaKitchenTimerProcessor::timeBeats (timeIdx) * 60000.0f / juce::jmax (40.0f, bpm);
    auto pill = [&g] (juce::Rectangle<float> r, juce::Colour c, const juce::String& t, float fs, float trimL = 0.0f)
    {
        g.setColour (c); g.fillRoundedRectangle (r, 8.0f);
        g.setColour (white); g.setFont (boldFont (fs));
        g.drawText (t, r.withTrimmedLeft (trimL), juce::Justification::centred);
    };

    // Crown + GUTTA + red script title
    if (vis ({ 0, 0, 840, 54 }))
    {
        juce::Path crown;
        crown.startNewSubPath (18, 42); crown.lineTo (18, 22); crown.lineTo (28, 32);
        crown.lineTo (36, 16); crown.lineTo (44, 32); crown.lineTo (54, 22);
        crown.lineTo (54, 42); crown.closeSubPath();
        g.setColour (gold); g.fillPath (crown);
    g.setColour (white); g.setFont (boldFont (30.0f));
    g.drawText ("GUTTA", 62, 12, 130, 36, juce::Justification::centredLeft);
    g.setColour (red); g.setFont (scriptFont (34.0f));
    g.drawText ("Kitchen Timer", 192, 10, 280, 38, juce::Justification::centredLeft);
    g.setColour (white); g.setFont (boldFont (15.0f));
    g.drawText ("SPACE  .  ON TIME", 620, 10, 202, 20, juce::Justification::centredRight);
    g.setColour (dim); g.setFont (boldFont (12.0f));
    g.drawText ("reverb + delay  .  v1.0.1", 620, 30, 202, 18, juce::Justification::centredRight);
    }

    // A dry / B timed, LEARN red fresh, orange timing 25s, green learned
    if (vis ({ 290, 50, 540, 48 }))
    {
    pill ({306,58,34,34}, timed ? greyBtn : red, "A", 16.0f);
    pill ({342,58,34,34}, timed ? green : greyBtn, "B", 16.0f);
    g.setColour (dim); g.setFont (boldFont (12.0f));
    g.drawText ("A dry  .  B timed", 384, 66, 130, 18, juce::Justification::centredLeft);
    juce::Colour learnCol = ls == 2 ? green : ls == 1 ? juce::Colour (0xfff28c28) : red;
    juce::String learnTxt = ls == 2 ? "LEARNED" : ls == 1
        ? "TIMING " + juce::String ((int) std::round (proc.learnProgress.load() * 25.0f)) + "/25s"
        : ls == 3 ? "NO SIGNAL" : "LEARN";
    pill ({650,54,172,40}, learnCol, learnTxt, 19.0f, 24.0f); // text centered beside the dot, no overlap
    g.setColour (white); g.fillEllipse (672, 68, 12, 12);
    }

    // Main panel v6: REVERB arcs | timer dial | DELAY bars
    auto mainPanel = juce::Rectangle<float> (18, 104, 612, 222);
    if (vis (kMain))
    {
        g.setColour (panel); g.fillRoundedRectangle (mainPanel, 10.0f);
        g.setColour (panelEdge); g.drawRoundedRectangle (mainPanel, 10.0f, 1.2f);
    }
    int solo = proc.soloMode();
    float wet01 = juce::jlimit (0.0f, 1.0f, (proc.wetLevelDb.load() + 48.0f) / 48.0f);
    if (vis (kArcs))
    {
        g.setFont (boldFont (14.0f));
        g.setColour (solo == 1 ? gold : red);
        g.drawText (solo == 1 ? "REVERB SOLO" : "REVERB", 68, 114, 140, 18, juce::Justification::centred);
        g.setColour (dim); g.setFont (boldFont (11.0f));
        g.drawText ("the room", 78, 132, 120, 15, juce::Justification::centred);
    }
    if (vis ({ 496, 104, 142, 222 }))
    {
        g.setFont (boldFont (14.0f));
        g.setColour (solo == 3 || solo == 2 ? gold : red);
        g.drawText (solo == 3 ? "DELAY SOLO" : solo == 2 ? "TIME SOLO" : "DELAY",
                    498, 114, 140, 18, juce::Justification::centred);
        g.setColour (dim); g.setFont (boldFont (11.0f));
        g.drawText ("the echo", 508, 132, 110, 15, juce::Justification::centred);
    }
    if (vis (kArcs))
    {
        float cx = 138, cy = 220;
        for (int i = 0; i < 4; ++i)
        {
            float r = 24.0f + i * 20.0f + space * 0.10f;
            float alpha = 0.25f + 0.75f * wet01 * (1.0f - i * 0.16f);
            g.setColour ((i < 2 ? red : orange).withAlpha (alpha));
            juce::Path arc;
            arc.addCentredArc (cx, cy, r, r, 0.0f, -1.12f, 1.12f, true);
            g.strokePath (arc, juce::PathStrokeType (3.0f));
            juce::Path arc2;
            arc2.addCentredArc (cx, cy, r, r, 0.0f, juce::MathConstants<float>::pi - 1.12f,
                                juce::MathConstants<float>::pi + 1.12f, true);
            g.strokePath (arc2, juce::PathStrokeType (3.0f));
        }
        g.setColour (white); g.fillEllipse (cx - 9, cy - 9, 18, 18);
        g.setFont (boldFont (15.0f));
        g.drawText ("SPACE " + juce::String ((int) std::round (space)) + "%",
                    68, 298, 140, 19, juce::Justification::centred);
    }
    if (vis (kDial))
    {
        float cx = 364, cy = 220, r = 82;
        g.setColour (juce::Colour (0xff0c0d10)); g.fillEllipse (cx - r, cy - r, r * 2, r * 2);
        g.setColour (white); g.drawEllipse (cx - r, cy - r, r * 2, r * 2, 2.0f);
        g.setColour (red); g.fillRoundedRectangle (cx - 24, cy - r - 17, 48, 16, 5.0f);
        for (int i = 0; i < 24; ++i)
        {
            float a = i * juce::MathConstants<float>::pi / 12.0f;
            float inner = (i % 6 == 0) ? r - 10.0f : r - 6.0f;
            g.setColour (i % 6 == 0 ? white : dim);
            g.drawLine (cx + std::sin (a) * inner, cy - std::cos (a) * inner,
                        cx + std::sin (a) * (r - 2), cy - std::cos (a) * (r - 2),
                        i % 6 == 0 ? 2.4f : 1.4f);
        }
        g.setColour (white); g.setFont (boldFont (16.0f));
        g.drawText ("0",  (int) cx - 12, (int) (cy - r + 12), 24, 19, juce::Justification::centred);
        g.drawText ("15", (int) (cx + r - 36), (int) cy - 10, 32, 19, juce::Justification::centred);
        g.drawText ("30", (int) cx - 15, (int) (cy + r - 32), 30, 19, juce::Justification::centred);
        g.drawText ("45", (int) (cx - r + 5), (int) cy - 10, 32, 19, juce::Justification::centred);
        float hand01 = ls == 1 ? proc.learnProgress.load()
                     : ls == 2 ? juce::jlimit (0.0f, 1.0f, delayMs / 1000.0f) : 0.0f;
        float a = hand01 * juce::MathConstants<float>::twoPi;
        juce::Path arc;
        arc.addCentredArc (cx, cy, r - 13, r - 13, 0.0f, 0.0f, a, true);
        g.setColour (red);
        g.strokePath (arc, juce::PathStrokeType (7.0f));
        g.drawLine (cx, cy, cx + std::sin (a) * (r - 24), cy - std::cos (a) * (r - 24), 4.0f);
        g.setColour (white); g.fillEllipse (cx - 8, cy - 8, 16, 16);
        g.setColour (gold); g.setFont (boldFont (16.0f));
        g.drawText (ls == 2 ? "DING" : ls == 1 ? "TIMING" : "SET ME",
                    (int) cx - 45, (int) cy + 28, 90, 20, juce::Justification::centred);
    }
    if (vis ({ 496, 104, 142, 222 }))
    {
        for (int i = 0; i < 5; ++i)
        {
            float h = i == 0 ? 96.0f
                    : 96.0f * std::pow (juce::jmax (0.06f, echo / 100.0f), (float) i);
            float alpha = 0.30f + 0.70f * wet01;
            g.setColour ((i == 0 ? red : i < 3 ? orange : dim).withAlpha (alpha));
            g.fillRoundedRectangle (516.0f + i * 23.0f, 266.0f - h, 7.0f, h, 3.0f);
        }
        g.setColour (white); g.setFont (boldFont (16.0f));
        g.drawText (juce::String (GuttaKitchenTimerProcessor::timeName (timeIdx)) + "  .  "
                    + juce::String ((int) std::round (delayMs)) + "ms",
                    498, 290, 126, 21, juce::Justification::centred);
    }

    // LEVELS v6 (tap header after LEARN = quiz)
    if (vis (kLevels))
    {
    auto lvl = juce::Rectangle<float> (644, 104, 178, 222);
    g.setColour (panel); g.fillRoundedRectangle (lvl, 10.0f);
    g.setColour (quizFace ? (quizPending ? gold
                             : quizRevealed ? (quizAnswered == 1 ? green : red) : red)
                          : panelEdge);
    g.drawRoundedRectangle (lvl, 10.0f, quizFace ? 2.4f : 1.2f);
    g.setColour (gold); g.setFont (boldFont (15.0f));
    g.drawText (quizFace ? "CLASS QUIZ" : "LEVELS", 644, 112, 178, 20, juce::Justification::centred);
    if (quizFace)
    {
        g.setColour (white); g.setFont (boldFont (14.0f));
        g.drawFittedText (quizQ, 656, 138, 154, 68, juce::Justification::centred, 4);
        if (quizPending)
        {
            g.setColour (gold); g.setFont (boldFont (12.5f));
            g.drawText ("LOCKING IN...", 656, 278, 154, 18, juce::Justification::centred);
        }
        else if (quizRevealed)
        {
            g.setColour (quizAnswered == 1 ? green : red);
            g.setFont (boldFont (12.5f));
            g.drawFittedText ((quizAnswered == 1 ? "RIGHT! " : "WRONG. ") + quizA,
                              656, 274, 154, 34, juce::Justification::centred, 3);
        }
        else
        {
            g.setColour (dim); g.setFont (boldFont (11.0f));
            g.drawText ("answer to unlock OPEN", 656, 280, 154, 16, juce::Justification::centred);
        }
    }
    else
    {
        auto meter = [&g] (float x, float db, const juce::String& label)
        {
            int segs = 24;
            float lit = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f) * segs;
            for (int i = 0; i < segs; ++i)
            {
                float y = 292.0f - i * 6.2f;
                juce::Colour c = i > 20 ? red : i > 16 ? gold : green;
                g.setColour (i < lit ? c : juce::Colour (0xff2c3138));
                g.fillRoundedRectangle (x, y, 34.0f, 4.4f, 2.0f);
            }
            g.setColour (white); g.setFont (boldFont (13.0f));
            g.drawText (label, (int) x - 8, 300, 50, 18, juce::Justification::centred);
        };
        meter (682, proc.inLevelDb.load(), "IN");
        meter (744, proc.outLevelDb.load(), "OUT");
        g.setColour (dim); g.setFont (boldFont (10.0f));
        g.drawText ("0",   656, 140, 20, 13, juce::Justification::centredRight);
        g.drawText ("-3",  656, 162, 20, 13, juce::Justification::centredRight);
        g.drawText ("-6",  656, 184, 20, 13, juce::Justification::centredRight);
        g.drawText ("-12", 652, 214, 24, 13, juce::Justification::centredRight);
        g.drawText ("-24", 652, 262, 24, 13, juce::Justification::centredRight);
        g.drawText ("dB",  790, 140, 24, 13, juce::Justification::centredLeft);
        if (ls == 2)
            g.drawText ("tap LEVELS = quiz", 656, 312, 154, 13, juce::Justification::centred);
    }
    }

    // Five sliders v6: SPACE TIME ECHO WET OUTPUT
    if (vis (kLabels))
    {
    static const char* sub[5] = {"room size 0-100%","echo 1/8 to 1/2","repeats 0-70%",
                                 "how much 0-60%","trim -12..+6dB"};
    g.setColour (red); g.setFont (boldFont (13.0f));
    g.drawText ("SET THE TIMER", 18, 334, 160, 18, juce::Justification::centredLeft);
    g.setColour (dim); g.setFont (boldFont (11.0f));
    g.drawText ("tap name = SOLO job  .  double-tap slider = take control",
                400, 334, 422, 16, juce::Justification::centredRight);
    for (int k = 0; k < GuttaKitchenTimerProcessor::NumKnobs; ++k)
    {
        float x = 18.0f + k * 162.0f;
        if (k > 0) { g.setColour (panelEdge); g.fillRect (x - 8.0f, 356.0f, 1.0f, 66.0f); }
        g.setColour (white); g.setFont (boldFont (16.0f));
        g.drawText (GuttaKitchenTimerProcessor::knobName (k), (int) x, 352, 148, 20,
                    juce::Justification::centred);
        g.setColour (dim); g.setFont (boldFont (11.0f));
        g.drawText (sub[k], (int) x, 372, 148, 15, juce::Justification::centred);
        if (solo == k + 1)
        {
            g.setColour (gold); g.setFont (boldFont (10.0f));
            g.drawText ("SOLO", (int) x + 96, 354, 52, 13, juce::Justification::centredRight);
        }
        else if (unlocked[k])
        {
            g.setColour (gold); g.setFont (boldFont (10.0f));
            g.drawText ("YOURS", (int) x + 96, 354, 52, 13, juce::Justification::centredRight);
        }
    }
    }

    // Producer box covered, Class Is In Session, OPEN
    if (vis (kProducer))
    {
    auto prod = juce::Rectangle<float> (18, 440, 804, 68);
    g.setColour (panel); g.fillRoundedRectangle (prod, 10.0f);
    g.setColour (panelEdge); g.drawRoundedRectangle (prod, 10.0f, 1.2f);
    g.setColour (red); g.fillRect (18.0f, 440.0f, 5.0f, 68.0f);
    if (covered)
    {
        g.setColour (white); g.setFont (boldFont (15.0f));
        g.drawText ("PRODUCER IN THE ROOM", 36, 450, 240, 20, juce::Justification::centredLeft);
        g.setColour (dim);
        g.drawRoundedRectangle (276, 450, 76, 20, 10.0f, 1.0f);
        g.setFont (boldFont (10.0f));
        g.drawText ("COVERED", 276, 453, 76, 15, juce::Justification::centred);
        g.setFont (boldFont (12.0f));
        g.drawText (ls == 2 ? "after LEARN, tap OPEN - cover back anytime"
                            : "hit LEARN first, then OPEN the lesson",
                    36, 478, 320, 17, juce::Justification::centredLeft);
        g.setColour (panelEdge);
        g.drawRoundedRectangle (372, 452, 300, 44, 22.0f, 1.2f);
        g.setColour (red); g.setFont (scriptFont (27.0f));
        g.drawText ("Class Is In Session", 372, 458, 300, 34, juce::Justification::centred);
    }
    else
    {
        static const char* pageName[7] = {"LESSON","WHY SPACE","WHY TIME","WHY ECHO",
                                          "WHY WET","WHY OUTPUT","REVERB vs DELAY"};
        juce::String body = whyPage == 0 ? proc.teacherLine()
                          : whyPage <= 5 ? proc.whyLine (whyPage - 1)
                                         : proc.reverbVsDelayLine();
        g.setColour (gold); g.setFont (boldFont (11.0f));
        g.drawText (pageName[whyPage], 36, 444, 200, 15, juce::Justification::centredLeft);
        g.setColour (dim);
        g.drawText ("tap box = WHY " + juce::String (whyPage + 1) + "/7",
                    560, 444, 140, 15, juce::Justification::centredRight);
        g.setColour (white); g.setFont (boldFont (13.0f));
        g.drawFittedText (body, 36, 460, 664, 44,
                          juce::Justification::centredLeft, 3);
    }
    pill ({712,457,110,34}, openLocked() ? greyBtn : red,
          covered ? "OPEN  ^" : "COVER", 15.0f);
    }
}
