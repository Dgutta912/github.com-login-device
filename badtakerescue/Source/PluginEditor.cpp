#include "PluginEditor.h"
#include <cmath>

// Boxes first (1000x620 design space, scaled to window), artwork around them.
// Gold crown ONLY by the GUTTA name. Center LEARN = lifesaver / life-raft badge.
namespace {
const juce::Colour gold{0xffd9a441}, red{0xffd8232a}, cream{0xfff2e3c2},
                   panel{0xff14161a}, panel2{0xff1b1e23}, grey{0xff9a958c};
const char* knobIds[4] = {"clean", "debox", "clear", "level"};
const char* knobNames[4] = {"CLEAN", "DE-BOX", "CLEAR", "LEVEL"};
const char* knobSub[4] = {"noise down", "box out", "words clear", "level steady"};

void drawCrown(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    juce::Path p;
    float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    p.startNewSubPath(x, y + h * 0.85f);
    p.lineTo(x, y + h * 0.25f); p.lineTo(x + w * 0.28f, y + h * 0.55f);
    p.lineTo(x + w * 0.5f, y);  p.lineTo(x + w * 0.72f, y + h * 0.55f);
    p.lineTo(x + w, y + h * 0.25f); p.lineTo(x + w, y + h * 0.85f);
    p.closeSubPath();
    g.setColour(c); g.fillPath(p);
    g.fillRect(x, y + h * 0.9f, w, h * 0.1f);
}

void drawLifesaver(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour state, float progress) {
    auto c = r.getCentre();
    float R = r.getWidth() * 0.5f;
    // state glow ring
    g.setColour(state.withAlpha(0.85f));
    g.drawEllipse(r.expanded(3), 4.0f);
    if (progress > 0 && progress < 1) {
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, R + 8, R + 8, 0, -juce::MathConstants<float>::halfPi,
                          -juce::MathConstants<float>::halfPi + progress * juce::MathConstants<float>::twoPi, true);
        g.setColour(state); g.strokePath(arc, juce::PathStrokeType(5.0f));
    }
    // ring buoy: white ring, red segments, rope ticks, gold hub
    g.setColour(juce::Colours::white); g.fillEllipse(r);
    for (int i = 0; i < 4; ++i) {
        float a0 = i * juce::MathConstants<float>::halfPi - 0.42f;
        juce::Path seg;
        seg.addCentredArc(c.x, c.y, R * 0.78f, R * 0.78f, 0, a0, a0 + 0.85f, true);
        g.setColour(red);
        g.strokePath(seg, juce::PathStrokeType(R * 0.44f));
    }
    g.setColour(juce::Colour(0xff8a6a3b));
    for (int i = 0; i < 4; ++i) {
        float a = i * juce::MathConstants<float>::halfPi + 0.36f;
        juce::Point<float> p1(c.x + std::cos(a) * R * 0.55f, c.y + std::sin(a) * R * 0.55f);
        juce::Point<float> p2(c.x + std::cos(a) * R * 1.0f, c.y + std::sin(a) * R * 1.0f);
        g.drawLine({p1, p2}, 3.0f);
    }
    // shading: top-left light, bottom shade, rope shadow
    g.setColour(juce::Colours::white.withAlpha(0.35f));
    g.fillEllipse(r.reduced(R*0.18f).translated(-R*0.12f,-R*0.18f));
    g.setColour(juce::Colours::black.withAlpha(0.28f));
    g.drawEllipse(r.reduced(2.0f), R*0.16f);
    auto hub = juce::Rectangle<float>(R * 0.72f, R * 0.72f).withCentre(c);
    juce::ColourGradient hg(juce::Colour(0xfff3cd7a), hub.getTopLeft(), juce::Colour(0xff9a6b1e), hub.getBottomRight(), false);
    g.setGradientFill(hg); g.fillEllipse(hub);
    g.setColour(gold); g.drawEllipse(hub, 2.0f);
    g.drawEllipse(r, 2.5f);
}
} // namespace

BadTakeRescueEditor::BadTakeRescueEditor(BadTakeRescueProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    setOpaque(true); // v1.0.41 paint fillAll is opaque: no host bleed-through lines at dirty-region edges
    setResizable(true, true);
    setResizeLimits(672, 417, 1050, 651); // shrink to see DAW, grow but still fit 1280x800 + host chrome
    setSize(840, 521); // default leaves DAW visible, no dragging owed
    getConstrainer()->setFixedAspectRatio(1000.0 / 620.0);
    unlockBox.setTextToShowWhenEmpty("ENTER UNLOCK CODE", juce::Colours::grey);
    unlockBox.setJustification(juce::Justification::centred);
    addChildComponent(unlockBox); addChildComponent(unlockBtn);
    unlockBtn.onClick = [this] {
        if (proc.tryUnlock(unlockBox.getText())) { unlockBox.setVisible(false); unlockBtn.setVisible(false); requestRepaint(); }
        else unlockBox.setText("WRONG CODE FOR THIS MAC", false);
    };
    // Close-all: no ctor timer - a host may create the editor hidden
    // (created-hidden hole). Hooks start it on show.
    wasShowing = isShowing();
    if (wasShowing)
        startTimerHz (20);
}
BadTakeRescueEditor::~BadTakeRescueEditor() {
    stopTimer();
    juce::PopupMenu::dismissAllActiveMenus(); // window-fix: preset menu never hangs on screen after us
}

// Close-all window law (mirrors MIXTAPE5/Timer): LUNA owns the plugin
// window; we cannot close it on a song change. What we own: hidden /
// parent-hidden / created-hidden = timer stopped, preset menu
// dismissed, zero repaint requests, zero paint. Re-show = caches
// reset + ONE full repaint from a clean surface (old paint removed).
void BadTakeRescueEditor::handleShowingChanged (bool showing) {
    if (showing) {
        wasShowing = true;
        // Back on screen: reset every cached readout so the next tick
        // dirty-repaints anything that changed while hidden.
        lastLearnState = -1; lastProgress = -1; lastSideB = -1;
        lastPreset = -1; lastMute = -1; lastStemState = -1;
        lastStemProg = -1; lastSoloClean = -1; lastStemSolo = -99;
        lastSmartTag = -99;
        for (auto& v : lastKnob) v = 999.0f;
        wasUnlocked = !proc.unlocked.load(); // force unlock-box resync
        startTimerHz (20);
        requestRepaint(); // ONE full clean repaint
    } else {
        wasShowing = false; // unconditional: also covers created-hidden
        stopTimer();
        juce::PopupMenu::dismissAllActiveMenus(); // preset menu dies with window
        dragKnob = -1; learnArmed = false; // no stuck drag/LEARN across songs
    }
}
void BadTakeRescueEditor::visibilityChanged()
{ if (!showingForTest) handleShowingChanged (isShowing()); }
void BadTakeRescueEditor::parentHierarchyChanged()
{ if (!showingForTest) handleShowingChanged (isShowing()); }
void BadTakeRescueEditor::setEditorShowingForTest (bool showing)
{ showingForTest = showing; handleShowingChanged (showing); }

// design-space (1000x620) boxes, scaled
static juce::Rectangle<float> scaled(juce::Rectangle<float> r, float sx, float sy) {
    return {r.getX() * sx, r.getY() * sy, r.getWidth() * sx, r.getHeight() * sy};
}
juce::Rectangle<float> BadTakeRescueEditor::knobBounds(int i) const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    const float cx[4] = {200, 380, 620, 800};
    return scaled({cx[i] - 62, 168, 124, 124}, sx, sy);
}
juce::Rectangle<float> BadTakeRescueEditor::knobCellBounds(int i) const {
    // Whole cell: 0 tick (y~138) through name/number/sub (y~366).
    // v1.0.2 repaint box ended at y322, but the number sits at
    // y326-348, so numbers NEVER redrew in LUNA.
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    const float cx[4] = {200, 380, 620, 800};
    return scaled({cx[i] - 84, 134, 168, 236}, sx, sy);
}
juce::Rectangle<float> BadTakeRescueEditor::lifesaverBounds() const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({440, 252, 120, 120}, sx, sy); // v1.0.23 v1.0.11 gold face exact
}
juce::Rectangle<float> BadTakeRescueEditor::presetBounds() const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({170, 92, 305, 42}, sx, sy);
}
juce::Rectangle<float> BadTakeRescueEditor::abBounds(bool b) const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({b ? 585.0f : 512.0f, 92, 64, 42}, sx, sy);
}
juce::Rectangle<float> BadTakeRescueEditor::zeroBounds() const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({662, 92, 70, 42}, sx, sy); // v1.0.37 beside A/B, face otherwise frozen
}
juce::Rectangle<float> BadTakeRescueEditor::stemBounds(int i) const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({742.0f + (i % 3) * 76.0f, 88.0f + (i / 3) * 24.0f, 72, 21}, sx, sy);
}
juce::Rectangle<float> BadTakeRescueEditor::waveBounds(bool after) const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({after ? 508.0f : 82.0f, 434, 408, 104}, sx, sy);
}

juce::Rectangle<float> BadTakeRescueEditor::muteBounds(bool words) const {
    // v1.0.23 (his order): symbols DELETED. Only two little buttons
    // over the meter boxes on the v1.0.11 gold face, nothing else.
    // Left BEAT over IN meter, right VOCAL over OUT meter.
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({words ? 904.0f : 32.0f, 372, 64, 24}, sx, sy);
}

float BadTakeRescueEditor::knobValue(int i) const {
    return proc.apvts.getRawParameterValue(knobIds[i])->load();
}
// v1.0.41 knob truth: face column = stemlatch::knobColumn, the
// same state the audio mix hears. Vocal-only shows/writes the
// vocal box, beat/subs-only the beat box, both-or-neither the
// regular combined numbers (drag moves both boxes, difference
// preserved). Inside = knob = words, checked 2-3x in harness.
static stemlatch::State latchState(BadTakeRescueProcessor& proc) {
    int mask = juce::jmax(0, (int)proc.apvts.getRawParameterValue("stemSolo")->load());
    // Paint from canonical state: split-brain params can never
    // light one door and sound another.
    return stemlatch::canonicalize({mask,
            proc.apvts.getRawParameterValue("muteBeat")->load() > 0.5f,
            proc.apvts.getRawParameterValue("muteWords")->load() > 0.5f});
}
float BadTakeRescueEditor::displayValue(int i) const {
    const char* vocalIds[4] = {"vocalClean","vocalDebox","vocalClear","vocalLevel"};
    const char* beatIds[4] = {"beatClean","beatDebox","beatClear","beatLevel"};
    int col = stemlatch::knobColumn(latchState(proc));
    if (col == 1) return proc.apvts.getRawParameterValue(vocalIds[i])->load();
    if (col == 2) return proc.apvts.getRawParameterValue(beatIds[i])->load();
    return knobValue(i); // regular combined, locked
}
void BadTakeRescueEditor::setKnob(int i, float v) {
    const char* vocalIds[4] = {"vocalClean","vocalDebox","vocalClear","vocalLevel"};
    const char* beatIds[4] = {"beatClean","beatDebox","beatClear","beatLevel"};
    auto getP = [&](const char* pid){ return proc.apvts.getRawParameterValue(pid)->load(); };
    auto setP = [&](const char* pid, float val){
        if (auto* par = proc.apvts.getParameter(pid))
            par->setValueNotifyingHost(par->convertTo0to1(juce::jlimit(-5.0f, 5.0f, val))); };
    int col = stemlatch::knobColumn(latchState(proc));
    bool engaged = getP("stemEngaged") > 0.5f;
    // v1.0.48 LEVEL fully locked after LEARN (his law: already
    // cleaned/leveled, no boost, can't play with levels). Drag
    // and double-click both land here and do nothing; the
    // learned Level number stays exactly where LEARN put it.
    if (i == 3 && (proc.learnState.load() == 2 || engaged)) return;
    if (col == 1) {
        // v1.0.48 Clean/De-Box/Clear stem cleaning STAYS: the
        // vocal box keeps the full adjustment, and the regular
        // combined knob moves by half the delta (combined =
        // average of the two boxes, the same invariant the
        // combined drag maintains), so taking the vocal
        // selection off keeps the cleaning audible + visible
        // instead of snapping back to the old combined numbers.
        float delta = v - getP(vocalIds[i]);
        setP(vocalIds[i], v);
        if (engaged) setP(knobIds[i], getP(knobIds[i]) + delta * 0.5f);
    } else if (col == 2) {
        float delta = v - getP(beatIds[i]); // same stay law, beat box
        setP(beatIds[i], v);
        if (engaged) setP(knobIds[i], getP(knobIds[i]) + delta * 0.5f);
    } else if (engaged) {
        // Combined drag: regular knob moves where he puts it and
        // locks there; both boxes move by the same delta so solo
        // work/difference is preserved, never reset (v1.0.27).
        float delta = v - displayValue(i);
        float vocal = getP(vocalIds[i]), beat = getP(beatIds[i]);
        rescue::applyCombinedDelta(vocal, beat, delta * 2.0f);
        setP(vocalIds[i], vocal); setP(beatIds[i], beat);
        setP(knobIds[i], v);
    } else {
        setP(knobIds[i], v);
    }
    requestRepaint(knobCellBounds(i).toNearestInt()); // includes the number
}

void BadTakeRescueEditor::timerCallback() {
    ++timerTicks;
    // Ancestor/peer hide fires neither JUCE hook: self-stop here so
    // timer + preset menu + repaints all die within one tick
    // (close-all law, same as MIXTAPE5/Polisher).
    if (!isShowing() && !showingForTest) { handleShowingChanged (false); return; }
    bool un = proc.unlocked.load();
    if (un != wasUnlocked) { wasUnlocked = un; unlockBox.setVisible(!un); unlockBtn.setVisible(!un); requestRepaint(); }
    smoothIn = std::max(proc.inLevel.load(), smoothIn * 0.82f);
    smoothOut = std::max(proc.outLevel.load(), smoothOut * 0.82f);
    int ls = proc.learnState.load();
    float pr = proc.learnProgress.load();
    // dirty regions only — play well with others, idle sits still
    if ((smoothIn > 0.001f || smoothOut > 0.001f) && (++waveTick & 1) == 0) { // wave 10Hz
        // Whole wave row only (y404-542): old expanded region sliced
        // through BEFORE/AFTER/IN/OUT and bottom status letters =
        // letters jumping/flickering in his LUNA test.
        // v1.0.41 dirty box covers the wave panel AND its drop
        // shadow (bottom 545) without slicing status text (552).
        requestRepaint(juce::Rectangle<int>(0, (int)(400 * getHeight() / 620.0f),
                                     getWidth(), (int)(148 * getHeight() / 620.0f)));
    }
    if (ls != lastLearnState || std::abs(pr - lastProgress) > 0.02f) {
        lastLearnState = ls; lastProgress = pr;
        requestRepaint(juce::Rectangle<int>((int)(400 * getWidth() / 1000.0f), (int)(240 * getHeight() / 620.0f), (int)(200 * getWidth() / 1000.0f), (int)(172 * getHeight() / 620.0f))); // whole LEARN row, no sliced letters
        for (int i = 0; i < 4; ++i) requestRepaint(knobCellBounds(i).toNearestInt());
        requestRepaint(abBounds(false).expanded(10).toNearestInt());
        requestRepaint(abBounds(true).expanded(10).toNearestInt());
        requestRepaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                     getWidth(), (int)(78 * getHeight() / 620.0f))); // v1.0.41 to the frame edge, no sliced border
    }
    // Poll every displayed value: host automation, LEARN, preset, A/B clicks
    // all redraw their own cell. Nothing on the face can freeze stale.
    for (int i = 0; i < 4; ++i) {
        float v = displayValue(i);
        if (std::abs(v - lastKnob[i]) > 0.001f) {
            lastKnob[i] = v;
            requestRepaint(knobCellBounds(i).toNearestInt());
        }
    }
    int sideB = proc.apvts.getRawParameterValue("sideB")->load() > 0.5f ? 1 : 0;
    if (sideB != lastSideB) {
        lastSideB = sideB;
        requestRepaint(abBounds(false).expanded(10).toNearestInt());
        requestRepaint(abBounds(true).expanded(10).toNearestInt());
    }
    int mute = (proc.apvts.getRawParameterValue("muteBeat")->load() > 0.5f ? 1 : 0)
             + (proc.apvts.getRawParameterValue("muteWords")->load() > 0.5f ? 2 : 0);
    if (mute != lastMute) {
        lastMute = mute;
        requestRepaint(muteBounds(false).expanded(8).toNearestInt());
        requestRepaint(muteBounds(true).expanded(8).toNearestInt());
        requestRepaint(juce::Rectangle<int>((int)(736 * getWidth() / 1000.0f),
                                     (int)(84 * getHeight() / 620.0f),
                                     (int)(232 * getWidth() / 1000.0f),
                                     (int)(52 * getHeight() / 620.0f))); // v1.0.41 pills share the light
        for (int i = 0; i < 4; ++i) requestRepaint(knobCellBounds(i).toNearestInt()); // MUD/DE-BOX label
        requestRepaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                     getWidth(), (int)(78 * getHeight() / 620.0f))); // v1.0.41 to the frame edge, no sliced border
    }
    // v1.0.31 stems truth on the face: rendering / ready / failed
    int stemState = proc.stemStateUi.load();
    float stemProg = proc.stemProgressUi.load();
    int soloClean = proc.stemSoloCleanUi.load() ? 1 : 0;
    int stemEta = proc.stemEtaUi.load();
    // v1.0.50 repaint on the ETA second too (was: seconds froze
    // until % moved half a point, then jumped 18/19/20/12).
    if (stemState != lastStemState || soloClean != lastSoloClean || stemEta != lastStemEta || std::abs(stemProg - lastStemProg) > 0.005f) {
        lastStemState = stemState; lastStemProg = stemProg; lastSoloClean = soloClean; lastStemEta = stemEta;
        requestRepaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                     getWidth(), (int)(78 * getHeight() / 620.0f))); // v1.0.41 to the frame edge, no sliced border
    }
    int stemSolo = (int)proc.apvts.getRawParameterValue("stemSolo")->load();
    if (stemSolo != lastStemSolo) { lastStemSolo = stemSolo;
        // v1.0.41 height 52 ends at y136, above the kHz text
        // (56 sliced its letters = jumping lines). Corner lights,
        // knob column, A/B and status share this state: repaint
        // every box it touches, never the whole face on a mash.
        requestRepaint(juce::Rectangle<int>((int)(736 * getWidth() / 1000.0f),
                                     (int)(84 * getHeight() / 620.0f),
                                     (int)(232 * getWidth() / 1000.0f),
                                     (int)(52 * getHeight() / 620.0f)));
        requestRepaint(muteBounds(false).expanded(8).toNearestInt());
        requestRepaint(muteBounds(true).expanded(8).toNearestInt());
        for (int i = 0; i < 4; ++i) requestRepaint(knobCellBounds(i).toNearestInt());
        requestRepaint(abBounds(false).expanded(10).toNearestInt());
        requestRepaint(abBounds(true).expanded(10).toNearestInt());
        requestRepaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                     getWidth(), (int)(78 * getHeight() / 620.0f))); }
    // v1.0.41 smart ears readout changes repaint the bottom strip
    int smartTag = (int)(proc.bpmUi.load() * 10) * 100 + (proc.keyRootUi.load() + 1) * 2
                 + (proc.keyMinorUi.load() ? 1 : 0) + (proc.smartArmed.load() ? 100000 : 0);
    if (smartTag != lastSmartTag) { lastSmartTag = smartTag;
        requestRepaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                     getWidth(), (int)(78 * getHeight() / 620.0f))); }
    int preset = (int)proc.apvts.getRawParameterValue("preset")->load()
               + (proc.apvts.getRawParameterValue("presetLocked")->load() > 0.5f ? 100 : 0);
    if (preset != lastPreset) {
        lastPreset = preset;
        requestRepaint(presetBounds().expanded(10).toNearestInt());
        requestRepaint(knobCellBounds(0).toNearestInt()); // preset box edge slices knob-0 tick label
        requestRepaint(zeroBounds().expanded(10).toNearestInt());
    }
}

void BadTakeRescueEditor::mouseDown(const juce::MouseEvent& e) {
    if (!proc.unlocked.load()) return; // locked face: only unlock box works
    auto pos = e.position;
    // v1.0.11 LEARN jump fix: knobs FIRST, lifesaver hit = exact circle
    // only (was expanded square overlapping DE-BOX/CLEAR knob cells, so a
    // knob grab could start LEARN, pop green + flip B untouched). LEARN
    // now needs press AND release inside the lifesaver (a real click).
    // v1.0.12 side mute buttons first (side margins, never a knob grab).
    // Toggle one, the other clears (solo one side at a time). Pressing a
    // mute also flips to B rescued, where the solo listen lives.
    // v1.0.41 ONE latch law for corner BEAT/VOCAL + six pills
    // (stemlatch::State): stays lit until clicked again, many
    // together, corner and pill are two doors to the same light.
    // First engage seeds both stem boxes + baseline from the
    // regular numbers (v1.0.17: memories are the truth after).
    auto applyLatch = [&](stemlatch::State sIn) { auto s = stemlatch::canonicalize(sIn);
        auto getP = [&](const char* pid){ return proc.apvts.getRawParameterValue(pid)->load(); };
        auto setP = [&](const char* pid, float v){
            if (auto* par = proc.apvts.getParameter(pid))
                par->setValueNotifyingHost(par->convertTo0to1(v)); };
        if (getP("stemEngaged") <= 0.5f && stemlatch::anyOn(s)) {
            const char* vocalIds[4] = {"vocalClean","vocalDebox","vocalClear","vocalLevel"};
            const char* beatIds[4] = {"beatClean","beatDebox","beatClear","beatLevel"};
            const char* baseIds[4] = {"baseClean","baseDebox","baseClear","baseLevel"};
            // v1.0.48 seed ONLY a fresh box: existing stem
            // memories (his Clean/De-Box/Clear cleaning, restored
            // session, preset change) are never overwritten by
            // re-engaging a selection.
            bool fresh = true;
            for (int k = 0; k < 4; ++k)
                if (getP(vocalIds[k]) != 0.0f || getP(beatIds[k]) != 0.0f
                    || getP(baseIds[k]) != 0.0f) fresh = false;
            if (fresh)
                for (int k = 0; k < 4; ++k) { setP(vocalIds[k], getP(knobIds[k])); setP(beatIds[k], getP(knobIds[k])); setP(baseIds[k], getP(knobIds[k])); }
        }
        setP("stemSolo", s.mask ? (float)s.mask : -1.0f);
        setP("muteBeat", s.muteBeat ? 1.0f : 0.0f);
        setP("muteWords", s.muteWords ? 1.0f : 0.0f);
        if (stemlatch::anyOn(s)) { setP("stemEngaged", 1.0f); setP("sideB", 1.0f); }
        // Dirty boxes only -- a mash never repaints the whole face.
        requestRepaint(juce::Rectangle<int>((int)(736 * getWidth() / 1000.0f),
                                     (int)(84 * getHeight() / 620.0f),
                                     (int)(232 * getWidth() / 1000.0f),
                                     (int)(52 * getHeight() / 620.0f)));
        requestRepaint(muteBounds(false).expanded(8).toNearestInt());
        requestRepaint(muteBounds(true).expanded(8).toNearestInt());
        for (int k = 0; k < 4; ++k) requestRepaint(knobCellBounds(k).toNearestInt());
        requestRepaint(abBounds(false).expanded(10).toNearestInt());
        requestRepaint(abBounds(true).expanded(10).toNearestInt());
        requestRepaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                     getWidth(), (int)(78 * getHeight() / 620.0f)));
    };
    for (int side = 0; side < 2; ++side) if (muteBounds(side==1).expanded(6).contains(pos)) {
        // side 0 = corner BEAT (hear beat), side 1 = corner VOCAL
        applyLatch(side == 0 ? stemlatch::toggleBeat(latchState(proc))
                             : stemlatch::toggleVocal(latchState(proc)));
        return;
    }
    for (int i = 0; i < 6; ++i) if (stemBounds(i).contains(pos)) {
        applyLatch(stemlatch::togglePill(latchState(proc), i));
        return;
    }
    if (zeroBounds().contains(pos)) { // v1.0.37 ZERO law
        proc.zeroRequest.store(true);
        // v1.0.41 dirty boxes, not a full-face repaint
        for (int k = 0; k < 4; ++k) requestRepaint(knobCellBounds(k).toNearestInt());
        requestRepaint(abBounds(false).expanded(10).toNearestInt());
        requestRepaint(abBounds(true).expanded(10).toNearestInt());
        requestRepaint(zeroBounds().expanded(10).toNearestInt());
        requestRepaint(presetBounds().expanded(10).toNearestInt());
        requestRepaint(juce::Rectangle<int>((int)(736 * getWidth() / 1000.0f),
                                     (int)(84 * getHeight() / 620.0f),
                                     (int)(232 * getWidth() / 1000.0f),
                                     (int)(52 * getHeight() / 620.0f)));
        requestRepaint(muteBounds(false).expanded(8).toNearestInt());
        requestRepaint(muteBounds(true).expanded(8).toNearestInt());
        requestRepaint(juce::Rectangle<int>((int)(400 * getWidth() / 1000.0f), (int)(240 * getHeight() / 620.0f), (int)(200 * getWidth() / 1000.0f), (int)(172 * getHeight() / 620.0f)));
        requestRepaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                     getWidth(), (int)(78 * getHeight() / 620.0f)));
        return;
    }
    // v1.0.48 push = pop: exact lifesaver circle hit-tested
    // BEFORE knobs (DE-BOX/CLEAR boxes overlap the ring top, a
    // push up top grabbed a knob) and LEARN fires on mouseDown
    // (was press+release inside circle; slight drag cancelled).
    // Knob grabs outside the ring are untouched.
    { auto lb = lifesaverBounds();
      if (pos.getDistanceFrom(lb.getCentre()) <= lb.getWidth() * 0.5f) {
          // Instant LEARNING, except duplicate push while stems
          // separate after numbers landed (hold, never flip back).
          bool holdLanded = proc.learnState.load() == 2
              && (proc.stemStateUi.load() == 1 || proc.stemStateUi.load() == 4
                  || proc.stemStateUi.load() == 5);
          if (!holdLanded) {
              if (proc.learnState.load() != 1) proc.learnProgress.store(0);
              proc.learnState.store(1);
          }
          proc.learnRequest.store(true);
          requestRepaint(lb.expanded(14).toNearestInt());
          requestRepaint(juce::Rectangle<int>((int)(400 * getWidth() / 1000.0f),
                                       (int)(240 * getHeight() / 620.0f),
                                       (int)(200 * getWidth() / 1000.0f),
                                       (int)(172 * getHeight() / 620.0f)));
          return;
      } }
    for (int i = 0; i < 4; ++i) if (knobBounds(i).contains(pos)) {
        dragKnob = i; dragStartY = pos.y; dragStartVal = displayValue(i); return;
    }
    if (abBounds(false).contains(pos) || abBounds(true).contains(pos)) {
        bool b = abBounds(true).contains(pos);
        if (auto* par = proc.apvts.getParameter("sideB"))
            par->setValueNotifyingHost(b ? 1.0f : 0.0f);
        requestRepaint(abBounds(false).expanded(10).toNearestInt());
        requestRepaint(abBounds(true).expanded(10).toNearestInt());
        return;
    }
    if (presetBounds().contains(pos)) {
        juce::PopupMenu m;
        for (int i = 0; i < BadTakeRescueProcessor::numPresets; ++i)
            m.addItem(i + 1, BadTakeRescueProcessor::presetNames(i));
        // Anchor menu UNDER the preset box (target-component alone
        // detached to bottom-left corner in LUNA, his photo 2026-12-13).
        auto anchor = localAreaToGlobal(presetBounds().toNearestInt());
        m.showMenuAsync(juce::PopupMenu::Options()
                            .withTargetComponent(this)
                            .withTargetScreenArea(anchor)
                            .withPreferredPopupDirection(
                                juce::PopupMenu::Options::PopupDirection::downwards),
            [this](int choice) {
                if (choice <= 0) return;
                int idx = choice - 1;
                // v1.0.23 preset change (his order): back to A red,
                // LEARN restart red, face knobs ZERO, only the preset
                // setting changes. Vocal/beat stem memories + volume
                // locked untouched separate until LEARN learns the
                // new preset. No flip back to the old preset.
                auto setP = [&](const char* pid, float v){
                    if (auto* par = proc.apvts.getParameter(pid))
                        par->setValueNotifyingHost(par->convertTo0to1(v)); };
                setP("preset", (float)idx);
                setP("presetLocked", 0.0f);
                // v1.0.41 preset change also unlatches every stem
                // selection (was: pills stayed lit + sounding on A)
                setP("sideB", 0.0f); setP("muteBeat", 0.0f); setP("muteWords", 0.0f);
                setP("stemSolo", -1.0f); setP("stemEngaged", 0.0f);
                for (int k = 0; k < 4; ++k) setP(knobIds[k], 0.0f);
                proc.engineCombined.cancelLearn(); proc.engineCombined.learnState = 0; proc.engine.cancelLearn();
                proc.cancelLearnForPreset(); // preset: cancel LEARN/worker/tap, zero/A/red wait
                for (int k = 0; k < 4; ++k) requestRepaint(knobCellBounds(k).toNearestInt());
                requestRepaint(presetBounds().expanded(10).toNearestInt());
                requestRepaint(abBounds(false).expanded(10).toNearestInt());
                requestRepaint(abBounds(true).expanded(10).toNearestInt());
                requestRepaint(zeroBounds().expanded(10).toNearestInt());
                requestRepaint(juce::Rectangle<int>((int)(736 * getWidth() / 1000.0f),
                                             (int)(84 * getHeight() / 620.0f),
                                             (int)(232 * getWidth() / 1000.0f),
                                             (int)(52 * getHeight() / 620.0f)));
                requestRepaint(muteBounds(false).expanded(8).toNearestInt());
                requestRepaint(muteBounds(true).expanded(8).toNearestInt());
                requestRepaint(juce::Rectangle<int>((int)(400 * getWidth() / 1000.0f), (int)(240 * getHeight() / 620.0f), (int)(200 * getWidth() / 1000.0f), (int)(172 * getHeight() / 620.0f)));
                requestRepaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                             getWidth(), (int)(78 * getHeight() / 620.0f)));
            });
    }
}
void BadTakeRescueEditor::mouseUp(const juce::MouseEvent& e) {
    dragKnob = -1;
    learnArmed = false; // v1.0.48 LEARN already fired on the push
}
void BadTakeRescueEditor::mouseDrag(const juce::MouseEvent& e) {
    if (dragKnob < 0) return;
    setKnob(dragKnob, dragStartVal + (dragStartY - e.position.y) * 0.045f);
}
void BadTakeRescueEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    for (int i = 0; i < 4; ++i)
        if (knobBounds(i).contains(e.position)) setKnob(i, 0.0f);
}

void BadTakeRescueEditor::resized() {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    unlockBox.setBounds(scaled({300, 356, 400, 44}, sx, sy).toNearestInt());
    unlockBtn.setBounds(scaled({430, 412, 140, 40}, sx, sy).toNearestInt());
}

void BadTakeRescueEditor::paint(juce::Graphics& g) {
    if (!wasShowing) return; // paint gate: never paint a hidden face
    const float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    auto S = [&](juce::Rectangle<float> r) { return scaled(r, sx, sy); };
    // SET PAINT (approved preview, sampled): darker grayish-black body
    juce::ColourGradient bg(juce::Colour(0xff31363b),0,0,juce::Colour(0xff191c20),0,(float)getHeight(),false);
    g.setGradientFill(bg); g.fillAll();
    // raised control panel + wave panel (boxes first, artwork around)
    for (auto pr : {S({28,150,944,262}), S({28,404,944,138})}) {
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(pr.translated(0,3*sy),10);
        juce::ColourGradient pg(juce::Colour(0xff1b1e23),pr.getX(),pr.getY(),juce::Colour(0xff14161a),pr.getX(),pr.getBottom(),false);
        g.setGradientFill(pg); g.fillRoundedRectangle(pr,10);
        g.setColour(juce::Colour(0xff3a4048)); g.drawRoundedRectangle(pr,10,1.2f); // visible set border
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.drawLine(pr.getX()+10,pr.getY()+1.5f,pr.getRight()-10,pr.getY()+1.5f,1.2f);
    }
    g.setColour(gold); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(6), 12, 1.6f);
    g.setColour(gold.withAlpha(0.35f)); g.drawLine(28*sx,76*sy,972*sx,76*sy,1.2f);

    // title: crown ONLY by GUTTA
    drawCrown(g, S({38, 26, 44, 34}), gold);
    // LETTERING LAW (Gutta 2026-12-16): same lettering as the
    // kitchen set - GUTTA white bold sans, plugin name red script.
    g.setFont(juce::Font(juce::FontOptions(40.0f * sy, juce::Font::bold)));
    g.setColour(juce::Colours::white);
    g.drawText("GUTTA", S({90, 18, 170, 48}), juce::Justification::centredLeft);
    g.setColour(red);
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultSerifFontName(),
                                           42.0f * sy, juce::Font::bold | juce::Font::italic)));
    g.drawText("Bad Take Rescue", S({262, 18, 430, 48}), juce::Justification::centredLeft);
    g.setColour(grey); g.setFont(juce::Font(juce::FontOptions(13.0f * sy)));
    double sr = proc.getSampleRate();
    g.drawText(sr > 0 ? juce::String(sr / 1000.0, 1) + " kHz" : "",
               S({742, 136, 220, 16}), juce::Justification::centredRight);
    // v1.0.37 six-stem super pills: VOC BEAT DRM / BAS OTH GTR
    { static const char* stemNames[6] = {"VOC","BEAT","DRM","BAS","OTH","GTR"};
      // v1.0.41 lights = effective selection (corner door counts,
      // four subs = BEAT lit), exactly what the mix hears
      auto latch = latchState(proc);
      for (int i = 0; i < 6; ++i) {
          auto r = stemBounds(i);
          bool lit = i == 0 ? stemlatch::vocalOn(latch)
                   : i == 1 ? stemlatch::beatOn(latch)
                            : stemlatch::subOn(latch, i);
          // v1.0.40 his colors: VOC green, BEAT + beat family red
          if (lit) { juce::ColourGradient sg(i == 0 ? juce::Colour(0xff2ecc71) : juce::Colour(0xffe83a40),r.getX(),r.getY(),
                                             i == 0 ? juce::Colour(0xff147a3d) : juce::Colour(0xff8f1218),r.getX(),r.getBottom(),false);
                     g.setGradientFill(sg); }
          else g.setColour(juce::Colour(0xff14161a));
          g.fillRoundedRectangle(r, 6);
          g.setColour(lit ? gold : juce::Colour(0xff3a4048));
          g.drawRoundedRectangle(r, 6, lit ? 1.8f : 1.1f);
          g.setColour(lit ? juce::Colours::white : grey);
          g.setFont(juce::Font(juce::FontOptions(13.0f * sy, juce::Font::bold)));
          g.drawText(stemNames[i], r, juce::Justification::centred);
      } }

    // preset box (custom painted, one path)
    auto pb = presetBounds();
    g.setColour(juce::Colours::black.withAlpha(0.6f)); g.fillRoundedRectangle(pb.translated(0,3*sy),8);
    juce::ColourGradient pbg(juce::Colour(0xff1b1e23),pb.getX(),pb.getY(),juce::Colour(0xff14161a),pb.getX(),pb.getBottom(),false);
    g.setGradientFill(pbg); g.fillRoundedRectangle(pb, 8);
    // preset LEARN-locked = green border + name stays; picked = gold
    bool presetLocked = proc.apvts.getRawParameterValue("presetLocked")->load() > 0.5f;
    g.setColour(presetLocked ? juce::Colour(0xff2ecc71) : gold);
    g.drawRoundedRectangle(pb, 8, presetLocked ? 2.2f : 1.6f);
    int preset = (int)proc.apvts.getRawParameterValue("preset")->load();
    g.setColour(cream); g.setFont(juce::Font(juce::FontOptions(20.0f * sy, juce::Font::bold)));
    g.drawText(BadTakeRescueProcessor::presetNames(preset), pb.reduced(14 * sx, 0),
               juce::Justification::centredLeft);
    g.setColour(gold);
    g.drawText("v", pb.removeFromRight(34 * sx), juce::Justification::centred);
    g.setColour(grey); g.setFont(juce::Font(juce::FontOptions(15.0f * sy, juce::Font::bold)));
    g.drawText("PRESET", S({38, 92, 120, 42}), juce::Justification::centred);

    // A = RED Before / B = GREEN After — EXCLUSIVE (his order 2026-12-13):
    // exactly one lit in its colour, the other dead black/grey. Never both.
    bool sideB = proc.apvts.getRawParameterValue("sideB")->load() > 0.5f
              || stemlatch::anyOn(latchState(proc)); // v1.0.41 selection lives on B: face shows B lit, never A
    for (int i = 0; i < 2; ++i) {
        auto r = abBounds(i == 1);
        bool active = (i == 1) == sideB;
        g.setColour(juce::Colours::black.withAlpha(0.6f)); g.fillRoundedRectangle(r.translated(0,3*sy),9);
        if (active && i == 0) { // A Before: red
            juce::ColourGradient abg(juce::Colour(0xffe83a40),r.getX(),r.getY(),
                                     juce::Colour(0xff8f1218),r.getX(),r.getBottom(),false);
            g.setGradientFill(abg);
        } else if (active) { // B After: green, matches RESCUED (v1.0.11 gold)
            juce::ColourGradient abg(juce::Colour(0xff35e065),r.getX(),r.getY(),
                                     juce::Colour(0xff127a34),r.getX(),r.getBottom(),false);
            g.setGradientFill(abg);
        } else {
            g.setColour(juce::Colour(0xff14161a)); // dead black, no red in it
        }
        g.fillRoundedRectangle(r, 9);
        g.setColour(active ? gold : juce::Colour(0xff3a4048));
        g.drawRoundedRectangle(r, 9, active ? 2.0f : 1.2f);
        g.setColour(active ? juce::Colours::white : juce::Colour(0xff777777));
        g.setFont(juce::Font(juce::FontOptions(24.0f * sy, juce::Font::bold)));
        g.drawText(i == 0 ? "A" : "B", r, juce::Justification::centred);
    }

    // v1.0.37 ZERO pill: lit red at A/all-zero, dead otherwise
    { auto r = zeroBounds();
      bool allZero = true;
      for (auto* id : {"clean","debox","clear","level","vocalClean","vocalDebox",
                       "vocalClear","vocalLevel","beatClean","beatDebox","beatClear","beatLevel"})
          allZero = allZero && proc.apvts.getRawParameterValue(id)->load() == 0.0f;
      bool lit = allZero && !sideB && proc.learnState.load() == 0;
      g.setColour(juce::Colours::black.withAlpha(0.6f)); g.fillRoundedRectangle(r.translated(0,3*sy),9);
      if (lit) { juce::ColourGradient zg(juce::Colour(0xffe83a40),r.getX(),r.getY(),
                                         juce::Colour(0xff8f1218),r.getX(),r.getBottom(),false);
                 g.setGradientFill(zg); }
      else g.setColour(juce::Colour(0xff14161a));
      g.fillRoundedRectangle(r, 9);
      g.setColour(lit ? gold : juce::Colour(0xff3a4048));
      g.drawRoundedRectangle(r, 9, lit ? 2.0f : 1.2f);
      g.setColour(lit ? juce::Colours::white : juce::Colour(0xff777777));
      g.setFont(juce::Font(juce::FontOptions(17.0f * sy, juce::Font::bold)));
      g.drawText("ZERO", r, juce::Justification::centred); }

    // knobs: zero at top, -5 left, +5 right, truthful readout
    for (int i = 0; i < 4; ++i) {
        auto kb = knobBounds(i);
        auto c = kb.getCentre(); float R = kb.getWidth() * 0.5f;
        float v = displayValue(i); // combined sum unmuted, stem number solo
        // v1.0.26 combined number adds and the knob MOVES with it
        // (numbers unlock, never stuck/dim-locked).
        float ang = juce::jlimit(-1.0f, 1.0f, v / 5.0f) * 2.356f; // v1.0.20 display clamped +-5, pointer truthful
        // good-looking knob: drop shadow, machined bevel, radial body, gold ring
        g.setColour(juce::Colours::black.withAlpha(0.65f)); g.fillEllipse(kb.translated(0,5*sy));
        juce::ColourGradient kg(juce::Colour(0xff1a1c20),c.x-R*0.45f,c.y-R*0.55f,
                                juce::Colour(0xff0c0d10),c.x+R*0.55f,c.y+R*0.65f,true);
        g.setGradientFill(kg); g.fillEllipse(kb);
        g.setColour(juce::Colour(0xff3a4048)); g.drawEllipse(kb.reduced(1.5f),2.0f);
        // no yellow/gold ring: black knob, red gash (set paint)
        g.setColour(juce::Colours::white.withAlpha(0.20f));
        g.fillEllipse(juce::Rectangle<float>(R*0.85f,R*0.42f).withCentre({c.x-R*0.22f,c.y-R*0.48f}));
        g.setColour(juce::Colours::black.withAlpha(0.35f)); g.drawEllipse(kb.reduced(R*0.30f),R*0.10f);
        for (int t = -5; t <= 5; ++t) {
            float a = (t / 5.0f) * 2.356f - juce::MathConstants<float>::halfPi;
            juce::Point<float> p1(c.x + std::cos(a) * (R + 4), c.y + std::sin(a) * (R + 4));
            juce::Point<float> p2(c.x + std::cos(a) * (R + (t == 0 ? 13 : 9)), c.y + std::sin(a) * (R + (t == 0 ? 13 : 9)));
            g.setColour(t == 0 ? red : grey); g.drawLine({p1, p2}, t == 0 ? 3.0f : 1.6f);
        }
        g.setFont(juce::Font(juce::FontOptions(14.0f * sy, juce::Font::bold)));
        g.setColour(grey);
        // -5/+5 inside each knob's own footprint: adjacent knobs can
        // never crowd each other's labels (fault caught in proof).
        g.drawText("-5", juce::Rectangle<float>(c.x - R - 4 * sx, c.y + R * 0.78f, 30 * sx, 18 * sy), juce::Justification::centredLeft);
        g.drawText("+5", juce::Rectangle<float>(c.x + R - 26 * sx, c.y + R * 0.78f, 30 * sx, 18 * sy), juce::Justification::centredRight);
        g.setColour(red);
        g.drawText("0", juce::Rectangle<float>(c.x - 15 * sx, c.y - R - 30 * sy, 30 * sx, 18 * sy), juce::Justification::centred);
        float pa = ang - juce::MathConstants<float>::halfPi;
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.drawLine({{c.x+2,c.y+2}, {c.x + std::cos(pa) * R * 0.82f+2, c.y + std::sin(pa) * R * 0.82f+2}}, 6.0f);
        g.setColour(red); // red gash pointer
        g.drawLine({{c.x + std::cos(pa) * R * 0.18f, c.y + std::sin(pa) * R * 0.18f},
                    {c.x + std::cos(pa) * R * 0.82f, c.y + std::sin(pa) * R * 0.82f}}, 5.0f);
        g.setFont(juce::Font(juce::FontOptions(21.0f * sy, juce::Font::bold)));
        g.setColour(cream);
        // v1.0.23 his idea: beat box knob = DE-BOX, vocal box same
        // knob = MUD (mud out of vocals). Separate boxes, own names.
        bool vocalSolo = stemlatch::knobColumn(latchState(proc)) == 1; // v1.0.41 vocal column = MUD
        g.drawText(i == 1 && vocalSolo ? "MUD" : knobNames[i],
                   S({kb.getX() / sx - 20, 300, 164, 26}), juce::Justification::centred);
        g.setFont(juce::Font(juce::FontOptions(16.0f * sy, juce::Font::bold)));
        g.setColour(red);
        float shown = std::abs(v) < 0.05f ? 0.0f : v; // never "-0.0"
        g.drawText(juce::String::formatted("%+.1f", shown),
                   S({kb.getX() / sx - 20, 326, 164, 22}), juce::Justification::centred);
        g.setFont(juce::Font(juce::FontOptions(12.5f * sy)));
        g.setColour(grey);
        g.drawText(i == 1 && vocalSolo ? "mud out" : knobSub[i],
                   S({kb.getX() / sx - 20, 348, 164, 18}), juce::Justification::centred);
    }

    // v1.0.23 two little buttons over the meter boxes ONLY.
    // No symbols, no eyes/circles/names paint. BEAT left over IN,
    // VOCAL right over OUT. Push lights red = that side muted.
    for (int side = 0; side < 2; ++side) {
        auto r = muteBounds(side == 1);
        // v1.0.41 corner light = effective selection (pill door counts)
        bool lit = side == 0 ? stemlatch::beatOn(latchState(proc))
                             : stemlatch::vocalOn(latchState(proc));
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.fillRoundedRectangle(r.translated(0, 2 * sy), 7);
        if (lit) { // v1.0.40 BEAT red, VOCAL green
            juce::ColourGradient bg2(side == 0 ? juce::Colour(0xffe83a40) : juce::Colour(0xff2ecc71), r.getX(), r.getY(),
                                     side == 0 ? juce::Colour(0xff8f1218) : juce::Colour(0xff147a3d), r.getX(), r.getBottom(), false);
            g.setGradientFill(bg2);
        } else {
            juce::ColourGradient bg2(juce::Colour(0xff1b1e23), r.getX(), r.getY(),
                                     juce::Colour(0xff14161a), r.getX(), r.getBottom(), false);
            g.setGradientFill(bg2);
        }
        g.fillRoundedRectangle(r, 7);
        g.setColour(lit ? gold : juce::Colour(0xff3a4048));
        g.drawRoundedRectangle(r, 7, lit ? 1.8f : 1.2f);
        g.setColour(lit ? juce::Colours::white : grey);
        g.setFont(juce::Font(juce::FontOptions(14.5f * sy, juce::Font::bold)));
        g.drawText(side == 0 ? "BEAT" : "VOCAL", r, juce::Justification::centred);
    }

    // lifesaver LEARN center
    int ls = proc.learnState.load();
    juce::Colour state = ls == 2 ? juce::Colour(0xff2ecc71)
                       : ls == 1 ? juce::Colour(0xffff8c1a) : red;
    drawLifesaver(g, lifesaverBounds(), state, ls == 1 ? proc.learnProgress.load() : 0.0f);
    g.setFont(juce::Font(juce::FontOptions(26.0f * sy, juce::Font::bold)));
    g.setColour(state);
    g.drawText(ls == 2 ? "RESCUED" : ls == 1 ? "LEARNING" : "LEARN",
               S({402, 376, 196, 30}), juce::Justification::centred); // v1.0.11 gold

    // Before messy / After clean — truthful peak history
    for (int side = 0; side < 2; ++side) {
        auto wb = waveBounds(side == 1);
        juce::ColourGradient wg(juce::Colour(0xff14161a),wb.getX(),wb.getY(),juce::Colour(0xff101215),wb.getX(),wb.getBottom(),false);
        g.setGradientFill(wg); g.fillRoundedRectangle(wb, 8);
        g.setColour(juce::Colours::white.withAlpha(0.05f));
        for(int gl=1;gl<4;++gl) g.drawHorizontalLine((int)(wb.getY()+wb.getHeight()*gl/4),wb.getX()+6,wb.getRight()-6);
        g.setColour(juce::Colour(0xff3a4048)); g.drawRoundedRectangle(wb, 8, 1.2f);
        g.setFont(juce::Font(juce::FontOptions(14.0f * sy, juce::Font::bold)));
        g.setColour(side == 0 ? red : juce::Colour(0xff2ecc71));
        g.drawText(side == 0 ? "BEFORE - INPUT - messy" : "AFTER - OUTPUT - clean",
                   juce::Rectangle<float>(wb.getX(), wb.getY() - 24 * sy, wb.getWidth(), 20 * sy),
                   side == 0 ? juce::Justification::centredLeft : juce::Justification::centredRight);
        int pos = proc.wavePos.load();
        // v1.0.23 DAW lines (his order): thin line at idle/nothing
        // playing, gradually builds like DAW lines — piano subtle
        // visible, hi-hat/beat hits move it. Same scale both sides.
        juce::Colour wc = side == 0 ? red : juce::Colour(0xff2ecc71);
        g.setColour(wc.withAlpha(0.55f));
        g.drawHorizontalLine((int)wb.getCentreY(), wb.getX() + 4, wb.getRight() - 4);
        juce::Path top, bot;
        for (int i = 0; i < 160; ++i) {
            float v = juce::jlimit(0.0f, 1.0f,
                (side == 0 ? proc.waveIn : proc.waveOut)[(size_t)((pos + i) % 160)].load());
            float x = wb.getX() + wb.getWidth() * i / 159.0f;
            float dy = v * wb.getHeight() * 0.46f;
            if (dy > 0.75f) { // DAW vertical line per slice
                g.setColour(wc.withAlpha(0.28f + 0.55f * v));
                g.drawVerticalLine((int)x, wb.getCentreY() - dy, wb.getCentreY() + dy);
            }
            if (i == 0) { top.startNewSubPath(x, wb.getCentreY() - dy);
                          bot.startNewSubPath(x, wb.getCentreY() + dy); }
            else { top.lineTo(x, wb.getCentreY() - dy);
                   bot.lineTo(x, wb.getCentreY() + dy); }
        }
        g.setColour(wc);
        g.strokePath(top, juce::PathStrokeType(1.3f));
        g.strokePath(bot, juce::PathStrokeType(1.3f));
        // meter
        float lvl = side == 0 ? smoothIn : smoothOut;
        auto meter = juce::Rectangle<float>(side == 0 ? wb.getX() - 34 * sx : wb.getRight() + 12 * sx,
                                            wb.getY(), 16 * sx, wb.getHeight());
        g.setColour(juce::Colour(0xff14161a)); g.fillRect(meter);
        float h = juce::jlimit(0.0f, 1.0f, lvl) * meter.getHeight();
        g.setColour(lvl > 0.89f ? red : juce::Colour(0xff7ac74f));
        g.fillRect(meter.withTop(meter.getBottom() - h));
        g.setColour(grey); g.setFont(juce::Font(juce::FontOptions(14.5f * sy, juce::Font::bold)));
        // v1.0.37 label rect widened/centered over meter (OUT clipped at 16px)
        g.drawText(side == 0 ? "IN" : "OUT",
                   juce::Rectangle<float>(meter.getCentreX() - 20 * sx, meter.getY() - 20 * sy,
                                          40 * sx, 16 * sy),
                   juce::Justification::centred);
    }

    // truthful bottom line — no fake claims
    g.setFont(juce::Font(juce::FontOptions(14.5f * sy, juce::Font::bold)));
    g.setColour(grey);
    // Fixed bottom line, anchored, never changes with mute/learn:
    // changing long status text was the jumping letters he saw.
    // v1.0.31: bottom-left tells stems truth, never silent fallback.
    int stemState = proc.stemStateUi.load();
    juce::String status = "v1.0.50 RESCUE: MASH THE LIFESAVER, PLAY THE VOCAL";
    juce::Colour statusColour = grey;
    bool soloing = stemlatch::anyOn(latchState(proc)); // v1.0.41
    if (stemState == 2) {
        status = "v1.0.50 STEMS READY - REPLAY + SOLO CLEAN";
        statusColour = juce::Colour(0xff2ecc71);
    } else if (soloing && !proc.stemSoloCleanUi.load() && stemState != 3) {
        // v1.0.34 truth: solo before cache covers playhead HOLDS
        // the clean combined mix. Never rough realtime stems.
        status = stemState == 0
            ? "v1.0.50 MASH LEARN FIRST - CLEAN MIX HELD"
            : "v1.0.50 SOLO WAITING - CLEAN MIX HELD - KEEP PLAYING";
        statusColour = juce::Colour(0xffff8c1a);
    } else if (stemState == 1 && !proc.transportPlayingUi.load()) {
        // v1.0.39 stems never blank on stop: % holds, play continues it
        status = "v1.0.50 STEMS HELD " + juce::String((int)(proc.stemProgressUi.load() * 100)) + "% - PLAY TO CONTINUE";
        statusColour = juce::Colour(0xffff8c1a);
    } else if (stemState == 1) {
        // v1.0.48 ETA heartbeat: % + ~time left from the last
        // segment's real duration, same status line/face.
        int eta = proc.stemEtaUi.load();
        status = "v1.0.50 SEPARATING " + juce::String((int)(proc.stemProgressUi.load() * 100)) + "%"
            + (eta > 0 ? " ~" + juce::String(eta / 60) + ":"
                         + juce::String(eta % 60).paddedLeft('0', 2) + " LEFT" : juce::String())
            + " - KEEP PLAYING";
        statusColour = juce::Colour(0xffff8c1a);
    } else if (stemState == 2) {
        status = "v1.0.50 STEMS READY - REPLAY + SOLO CLEAN";
        statusColour = juce::Colour(0xff2ecc71);
    } else if (stemState == 6) {
        status = "v1.0.50 STEMS HELD - PRESS PLAY";
        statusColour = juce::Colour(0xffff8c1a);
    } else if (stemState == 4) {
        status = "v1.0.50 STEMS QUEUED " + juce::String((int)(proc.stemProgressUi.load() * 100)) + "% - ANOTHER RESCUE FIRST";
        statusColour = juce::Colour(0xffff8c1a);
    } else if (stemState == 5) {
        status = "v1.0.50 STEMS SLOW " + juce::String((int)(proc.stemProgressUi.load() * 100)) + "% - STILL RENDERING";
        statusColour = juce::Colour(0xffff8c1a);
    } else if (stemState == 3) {
        status = proc.stemCache.deferredSecond.load()
            ? "v1.0.50 STEMS HELD - FIRST RESCUE OWNS STEMS, ZERO IT THEN LEARN"
            : "v1.0.50 STEMS FAILED - MODEL DID NOT LOAD";
        statusColour = red;
    }
    // v1.0.35 Producer advice, bottom line only (no quiz/box):
    // shows once LEARN landed and separation is not mid-climb;
    // separating % / solo-waiting truth outranks it while live.
    // v1.0.37 WHY deeper: second line in the blank bottom strip
    // only (y580, under the status line). Nothing on the frozen
    // v1.0.11+BEAT/VOCAL face moves; blank when no advice shows.
    // v1.0.37 WHY shows as soon as LEARN lands, even while stems
    // separate on their own time (status line keeps SEPARATING %);
    // Producer line takes the status slot only when not separating.
    bool showProducerWhy = !soloing && proc.learnState.load() == 2
        && proc.producerAdvice.load() > 0;
    if (showProducerWhy && (stemState == 2 || stemState == 0)) {
        status = rescue::producerAdviceText(proc.producerAdvice.load());
        statusColour = gold;
    }
    g.setColour(statusColour);
    g.drawText(status, S({38, 552, 500, 24}), juce::Justification::centredLeft);
    g.setColour(grey);
    // v1.0.41 smart ears words match the inside read: BPM + key
    // only when the detector is sure, LISTENING while it learns
    // the song, never a fake number. Same bottom strip, no box moves.
    juce::String ears = "A ORIGINAL - B RESCUED - NO LATENCY";
    if (proc.bpmUi.load() > 0 || proc.keyRootUi.load() >= 0) {
        ears = "SMART EARS:";
        if (proc.bpmUi.load() > 0) ears += " " + juce::String((int)std::lround(proc.bpmUi.load())) + " BPM";
        if (proc.keyRootUi.load() >= 0)
            { static const char* kn[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
              int kr = proc.keyRootUi.load();
              if (kr >= 0 && kr < 12)
                  ears += " - " + juce::String(kn[kr]) + (proc.keyMinorUi.load() ? " minor" : " major"); }
    } else if (proc.smartArmed.load()) {
        ears = "SMART EARS LISTENING - KEEP PLAYING";
    }
    g.drawText(ears, S({560, 552, 402, 24}), juce::Justification::centredRight);
    if (showProducerWhy) {
        g.setFont(juce::Font(juce::FontOptions(13.5f * sy, juce::Font::bold))); // >=13 law, fits 924 strip with margin
        g.setColour(cream);
        g.drawText(rescue::producerAdviceWhyText(proc.producerAdvice.load()),
                   S({38, 580, 924, 22}), juce::Justification::centredLeft);
    }

    if (!proc.unlocked.load()) { // LOCKED overlay — truthful, dry pass
        g.setColour(juce::Colours::black.withAlpha(0.78f)); g.fillAll();
        auto box = S({240, 150, 520, 330});
        g.setColour(panel2); g.fillRoundedRectangle(box, 14);
        g.setColour(red); g.drawRoundedRectangle(box, 14, 2.5f);
        g.setColour(red); g.setFont(juce::Font(juce::FontOptions(34.0f * sy, juce::Font::bold)));
        g.drawText("LOCKED", S({240, 170, 520, 44}), juce::Justification::centred);
        g.setColour(cream); g.setFont(juce::Font(juce::FontOptions(17.0f * sy, juce::Font::bold)));
        g.drawText("THIS COPY IS TIED TO ONE MAC", S({240, 222, 520, 26}), juce::Justification::centred);
        g.setColour(grey); g.setFont(juce::Font(juce::FontOptions(15.0f * sy)));
        g.drawText("Send Gutta this machine code to get your unlock code:", S({240, 256, 520, 24}), juce::Justification::centred);
        g.setColour(gold); g.setFont(juce::Font(juce::FontOptions(26.0f * sy, juce::Font::bold)));
        g.drawText(proc.machineCodeText, S({240, 286, 520, 36}), juce::Justification::centred);
        g.setColour(grey); g.setFont(juce::Font(juce::FontOptions(13.0f * sy)));
        g.drawText("Dry sound passes through until unlocked.", S({240, 444, 520, 22}), juce::Justification::centred);
    }
}
