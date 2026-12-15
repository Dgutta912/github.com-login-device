#include "PluginEditor.h"
#include <cmath>

// Boxes first (1000x620 design space, scaled to window), artwork around them.
// Gold crown ONLY by the GUTTA name. Center LEARN = lifesaver / life-raft badge.
namespace {
const juce::Colour gold{0xffd9a441}, red{0xffd8232a}, cream{0xfff2e3c2},
                   panel{0xff141416}, panel2{0xff1d1d20}, grey{0xff9a958c};
const char* knobIds[4] = {"clean", "debox", "clear", "level"};
const char* knobNames[4] = {"CLEAN", "DE-BOX", "CLEAR", "LEVEL"};
const char* knobSub[4] = {"noise down", "box out", "words clear", "level steady"};

void drawCrown(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour) {
    // v1.0.18 professional crown: five points, gold gradient,
    // jewel tips, gem band. No plain flat crown.
    float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    juce::Path p;
    p.startNewSubPath(x + w * 0.04f, y + h * 0.82f);
    p.lineTo(x, y + h * 0.18f); p.lineTo(x + w * 0.24f, y + h * 0.48f);
    p.lineTo(x + w * 0.5f, y + h * 0.02f); p.lineTo(x + w * 0.76f, y + h * 0.48f);
    p.lineTo(x + w, y + h * 0.18f); p.lineTo(x + w * 0.96f, y + h * 0.82f);
    p.closeSubPath();
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillPath(p, juce::AffineTransform::translation(0, 2.0f));
    juce::ColourGradient cg(juce::Colour(0xfff6d47c), x, y,
                            juce::Colour(0xff8a5a12), x, y + h, false);
    cg.addColour(0.45, juce::Colour(0xffd9a441));
    g.setGradientFill(cg); g.fillPath(p);
    g.setColour(juce::Colour(0xff6e460c)); g.strokePath(p, juce::PathStrokeType(1.4f));
    // jewel tips
    const float tips[3][2] = {{0.0f, 0.18f}, {0.5f, 0.02f}, {1.0f, 0.18f}};
    for (auto& t : tips) {
        auto jr = juce::Rectangle<float>(w * 0.13f, w * 0.13f)
                      .withCentre({x + w * t[0], y + h * t[1]});
        g.setColour(juce::Colour(0xffd8232a)); g.fillEllipse(jr);
        g.setColour(juce::Colours::white.withAlpha(0.75f));
        g.fillEllipse(jr.reduced(jr.getWidth() * 0.32f).translated(-1, -1));
    }
    // gem band
    auto band = juce::Rectangle<float>(x + w * 0.02f, y + h * 0.82f, w * 0.96f, h * 0.16f);
    juce::ColourGradient bg2(juce::Colour(0xffe8bc5a), band.getX(), band.getY(),
                             juce::Colour(0xff7a4e0e), band.getX(), band.getBottom(), false);
    g.setGradientFill(bg2); g.fillRoundedRectangle(band, 2.0f);
    g.setColour(juce::Colour(0xff6e460c)); g.drawRoundedRectangle(band, 2.0f, 1.0f);
    for (int i = 0; i < 5; ++i) {
        auto jr = juce::Rectangle<float>(w * 0.09f, h * 0.10f)
                      .withCentre({x + w * (0.14f + i * 0.18f), band.getCentreY()});
        g.setColour(i % 2 ? juce::Colour(0xffd8232a) : juce::Colour(0xff7a1016));
        g.fillEllipse(jr);
    }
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
    juce::ColourGradient lg(juce::Colours::white, r.getX(), r.getY(), juce::Colour(0xffc9c2b2), r.getX(), r.getBottom(), false);
    g.setGradientFill(lg); g.fillEllipse(r);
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
    setSize(1000, 620); // whole face fits his 1280x800 screen, no dragging owed
    setResizable(true, true);
    setResizeLimits(750, 465, 1250, 775);
    getConstrainer()->setFixedAspectRatio(1000.0 / 620.0);
    unlockBox.setTextToShowWhenEmpty("ENTER UNLOCK CODE", juce::Colours::grey);
    unlockBox.setJustification(juce::Justification::centred);
    addChildComponent(unlockBox); addChildComponent(unlockBtn);
    unlockBtn.onClick = [this] {
        if (proc.tryUnlock(unlockBox.getText())) { unlockBox.setVisible(false); unlockBtn.setVisible(false); repaint(); }
        else unlockBox.setText("WRONG CODE FOR THIS MAC", false);
    };
    startTimerHz(20);
}
BadTakeRescueEditor::~BadTakeRescueEditor() { stopTimer(); }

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
    return scaled({440, 252, 120, 120}, sx, sy);
}
juce::Rectangle<float> BadTakeRescueEditor::presetBounds() const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({170, 92, 305, 42}, sx, sy);
}
juce::Rectangle<float> BadTakeRescueEditor::abBounds(bool b) const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({b ? 585.0f : 512.0f, 92, 64, 42}, sx, sy);
}
juce::Rectangle<float> BadTakeRescueEditor::waveBounds(bool after) const {
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({after ? 508.0f : 82.0f, 434, 408, 104}, sx, sy);
}

juce::Rectangle<float> BadTakeRescueEditor::muteBounds(bool words) const {
    // v1.0.16 SYMBOLS ONLY (his photo/order 2026-12-14): eyes,
    // ovals, circles, rectangles, names and old paints DELETED.
    // Treble clef right above the lit IN on the meter line (left),
    // speaking head same spot right above OUT. Same size, fully
    // inside the face, above the box, push lights up. They speak
    // for themselves.
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({words ? 916.0f : 36.0f, 364, 40, 38}, sx, sy);
}

float BadTakeRescueEditor::knobValue(int i) const {
    return proc.apvts.getRawParameterValue(knobIds[i])->load();
}
float BadTakeRescueEditor::displayValue(int i) const {
    // v1.0.14 combined number: unmuted, each knob shows ONE number
    // = vocal number + beat number (total effect). Solo stem view
    // shows that stem's number only.
    bool solo = proc.apvts.getRawParameterValue("muteBeat")->load() > 0.5f
             || proc.apvts.getRawParameterValue("muteWords")->load() > 0.5f;
    if (solo) return knobValue(i);
    const char* vocalIds[4] = {"vocalClean","vocalDebox","vocalClear","vocalLevel"};
    const char* beatIds[4] = {"beatClean","beatDebox","beatClear","beatLevel"};
    bool engaged = proc.apvts.getRawParameterValue("stemEngaged")->load() > 0.5f;
    if (!engaged) return knobValue(i);
    return proc.apvts.getRawParameterValue(vocalIds[i])->load()
         + proc.apvts.getRawParameterValue(beatIds[i])->load();
}
void BadTakeRescueEditor::setKnob(int i, float v) {
    const char* vocalIds[4] = {"vocalClean","vocalDebox","vocalClear","vocalLevel"};
    const char* beatIds[4] = {"beatClean","beatDebox","beatClear","beatLevel"};
    auto getP = [&](const char* pid){ return proc.apvts.getRawParameterValue(pid)->load(); };
    auto setP = [&](const char* pid, float val){
        if (auto* par = proc.apvts.getParameter(pid))
            par->setValueNotifyingHost(par->convertTo0to1(juce::jlimit(-5.0f, 5.0f, val))); };
    bool muteBeat = getP("muteBeat") > 0.5f, muteWords = getP("muteWords") > 0.5f;
    bool engaged = getP("stemEngaged") > 0.5f;
    if (!muteBeat && !muteWords && engaged) {
        // v1.0.17 COMBINED = CALCULATOR ONLY, LOCKED. His diagnosis:
        // adding numbers turned overall volume + knobs up. Never
        // again: combined drag/double-tap writes NOTHING. Mute a
        // stem to adjust that stem alone; unmute numbers just add
        // for display. Hands off his music.
        return;
    } else {
        setP(knobIds[i], v);
        if (muteWords) setP(beatIds[i], v);
        else if (muteBeat || engaged) setP(vocalIds[i], v);
    }
    repaint(knobCellBounds(i).toNearestInt()); // includes the number
}

void BadTakeRescueEditor::timerCallback() {
    bool un = proc.unlocked.load();
    if (un != wasUnlocked) { wasUnlocked = un; unlockBox.setVisible(!un); unlockBtn.setVisible(!un); repaint(); }
    smoothIn = std::max(proc.inLevel.load(), smoothIn * 0.82f);
    smoothOut = std::max(proc.outLevel.load(), smoothOut * 0.82f);
    int ls = proc.learnState.load();
    float pr = proc.learnProgress.load();
    // dirty regions only — play well with others, idle sits still
    if (smoothIn > 0.001f || smoothOut > 0.001f) {
        // Whole wave row only (y404-542): old expanded region sliced
        // through BEFORE/AFTER/IN/OUT and bottom status letters =
        // letters jumping/flickering in his LUNA test.
        repaint(juce::Rectangle<int>(0, (int)(404 * getHeight() / 620.0f),
                                     getWidth(), (int)(138 * getHeight() / 620.0f)));
    }
    if (ls != lastLearnState || std::abs(pr - lastProgress) > 0.02f) {
        lastLearnState = ls; lastProgress = pr;
        repaint(juce::Rectangle<int>((int)(400 * getWidth() / 1000.0f), (int)(240 * getHeight() / 620.0f), (int)(200 * getWidth() / 1000.0f), (int)(172 * getHeight() / 620.0f))); // whole LEARN row, no sliced letters
        for (int i = 0; i < 4; ++i) repaint(knobCellBounds(i).toNearestInt());
        repaint(abBounds(false).expanded(10).toNearestInt());
        repaint(abBounds(true).expanded(10).toNearestInt());
        repaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                     getWidth(), (int)(48 * getHeight() / 620.0f)));
    }
    // Poll every displayed value: host automation, LEARN, preset, A/B clicks
    // all redraw their own cell. Nothing on the face can freeze stale.
    for (int i = 0; i < 4; ++i) {
        float v = displayValue(i);
        if (std::abs(v - lastKnob[i]) > 0.001f) {
            lastKnob[i] = v;
            repaint(knobCellBounds(i).toNearestInt());
        }
    }
    int sideB = proc.apvts.getRawParameterValue("sideB")->load() > 0.5f ? 1 : 0;
    if (sideB != lastSideB) {
        lastSideB = sideB;
        repaint(abBounds(false).expanded(10).toNearestInt());
        repaint(abBounds(true).expanded(10).toNearestInt());
    }
    int mute = (proc.apvts.getRawParameterValue("muteBeat")->load() > 0.5f ? 1 : 0)
             + (proc.apvts.getRawParameterValue("muteWords")->load() > 0.5f ? 2 : 0);
    if (mute != lastMute) {
        lastMute = mute;
        repaint(muteBounds(false).expanded(8).toNearestInt());
        repaint(muteBounds(true).expanded(8).toNearestInt());
        repaint(juce::Rectangle<int>(0, (int)(542 * getHeight() / 620.0f),
                                     getWidth(), (int)(48 * getHeight() / 620.0f)));
    }
    int preset = (int)proc.apvts.getRawParameterValue("preset")->load();
    if (preset != lastPreset) {
        lastPreset = preset;
        repaint(presetBounds().expanded(10).toNearestInt());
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
    for (int side = 0; side < 2; ++side) if (muteBounds(side==1).expanded(6).contains(pos)) { // symbol hit
        const char* id = side == 1 ? "muteWords" : "muteBeat";
        const char* other = side == 1 ? "muteBeat" : "muteWords";
        bool now = proc.apvts.getRawParameterValue(id)->load() <= 0.5f;
        // v1.0.14 two-knobs-in-one: save displayed numbers into the
        // outgoing stem column, load incoming stem column onto the
        // knobs. Mute beat = work VOCALS, mute vocals = work BEAT,
        // unmute = vocal column shown, both hold in the sum.
        auto getP = [&](const char* pid){ return proc.apvts.getRawParameterValue(pid)->load(); };
        auto setP = [&](const char* pid, float v){
            if (auto* par = proc.apvts.getParameter(pid))
                par->setValueNotifyingHost(par->convertTo0to1(v)); };
        const char* knobIds2[4] = {"clean","debox","clear","level"};
        const char* vocalIds[4] = {"vocalClean","vocalDebox","vocalClear","vocalLevel"};
        const char* beatIds[4] = {"beatClean","beatDebox","beatClear","beatLevel"};
        // v1.0.17 memories are the truth (solo drag writes them
        // directly); mute click never copies face numbers into a
        // stem column, so nothing jumps on mute/unmute. FIRST mute
        // only: seed vocal box from face so LEARN/classic settings
        // carry into the vocal box, beat box starts at zero.
        if (getP("stemEngaged") <= 0.5f)
            for (int k = 0; k < 4; ++k) setP(vocalIds[k], getP(knobIds2[k]));
        bool willBeatSolo = now && side == 1;
        for (int k = 0; k < 4; ++k)
            setP(knobIds2[k], getP(willBeatSolo ? beatIds[k] : vocalIds[k]));
        if (auto* par = proc.apvts.getParameter("stemEngaged"))
            par->setValueNotifyingHost(1.0f);
        if (auto* par = proc.apvts.getParameter(id))
            par->setValueNotifyingHost(now ? 1.0f : 0.0f);
        if (now) {
            if (auto* par = proc.apvts.getParameter(other))
                par->setValueNotifyingHost(0.0f);
            if (auto* par = proc.apvts.getParameter("sideB"))
                par->setValueNotifyingHost(1.0f);
        }
        for (int k = 0; k < 4; ++k) repaint(knobCellBounds(k).toNearestInt());
        repaint(muteBounds(false).expanded(8).toNearestInt());
        repaint(muteBounds(true).expanded(8).toNearestInt());
        repaint(abBounds(false).expanded(10).toNearestInt());
        repaint(abBounds(true).expanded(10).toNearestInt());
        return;
    }
    for (int i = 0; i < 4; ++i) if (knobBounds(i).contains(pos)) {
        dragKnob = i; dragStartY = pos.y; dragStartVal = displayValue(i); return;
    }
    { auto lb = lifesaverBounds();
      if (pos.getDistanceFrom(lb.getCentre()) <= lb.getWidth() * 0.5f) {
          learnArmed = true; return;
      } }
    if (abBounds(false).contains(pos) || abBounds(true).contains(pos)) {
        bool b = abBounds(true).contains(pos);
        if (auto* par = proc.apvts.getParameter("sideB"))
            par->setValueNotifyingHost(b ? 1.0f : 0.0f);
        repaint(abBounds(false).expanded(10).toNearestInt());
        repaint(abBounds(true).expanded(10).toNearestInt());
        return;
    }
    if (presetBounds().contains(pos)) {
        // v1.0.17 combined calculator view: preset cannot rewrite stem boxes
        if (proc.apvts.getRawParameterValue("stemEngaged")->load() > 0.5f
            && proc.apvts.getRawParameterValue("muteBeat")->load() <= 0.5f
            && proc.apvts.getRawParameterValue("muteWords")->load() <= 0.5f) return;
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
                auto pp = BadTakeRescueProcessor::presetParams(idx);
                setKnob(0, pp.clean); setKnob(1, pp.debox);
                setKnob(2, pp.clear); setKnob(3, pp.level);
                if (auto* par = proc.apvts.getParameter("preset"))
                    par->setValueNotifyingHost(par->convertTo0to1((float)idx));
                proc.engine.learnState = 0; proc.learnState.store(0);
                repaint();
            });
    }
}
void BadTakeRescueEditor::mouseUp(const juce::MouseEvent& e) {
    dragKnob = -1;
    if (!learnArmed) return;
    learnArmed = false;
    if (!proc.unlocked.load()) return;
    auto lb = lifesaverBounds();
    if (e.position.getDistanceFrom(lb.getCentre()) <= lb.getWidth() * 0.5f)
        proc.learnRequest.store(true); // deliberate click only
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
    const float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    auto S = [&](juce::Rectangle<float> r) { return scaled(r, sx, sy); };
    juce::ColourGradient bg(juce::Colour(0xff242428),0,0,juce::Colour(0xff0b0b0d),0,(float)getHeight(),false);
    g.setGradientFill(bg); g.fillAll();
    // raised control panel + wave panel (boxes first, artwork around)
    for (auto pr : {S({28,150,944,262}), S({28,404,944,138})}) {
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(pr.translated(0,3*sy),10);
        juce::ColourGradient pg(juce::Colour(0xff222227),pr.getX(),pr.getY(),juce::Colour(0xff111114),pr.getX(),pr.getBottom(),false);
        g.setGradientFill(pg); g.fillRoundedRectangle(pr,10);
        g.setColour(juce::Colour(0xff3a3428)); g.drawRoundedRectangle(pr,10,1.2f);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.drawLine(pr.getX()+10,pr.getY()+1.5f,pr.getRight()-10,pr.getY()+1.5f,1.2f);
    }
    g.setColour(gold); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(6), 12, 1.6f);
    g.setColour(gold.withAlpha(0.35f)); g.drawLine(28*sx,76*sy,972*sx,76*sy,1.2f);

    // title: crown ONLY by GUTTA. v1.0.18 dope letters: tracked,
    // shadowed, gold/red gradients — no plain flat type.
    drawCrown(g, S({34, 20, 52, 42}), gold);
    {
        juce::Font title(juce::FontOptions(42.0f * sy, juce::Font::bold));
        title.setExtraKerningFactor(0.06f);
        g.setFont(title);
        auto shadow = [&](const char* t, juce::Rectangle<float> r) {
            g.setColour(juce::Colours::black.withAlpha(0.7f));
            g.drawText(t, r.translated(2.0f * sx, 2.5f * sy), juce::Justification::centredLeft);
        };
        shadow("GUTTA", S({94, 16, 180, 50}));
        juce::ColourGradient gg(juce::Colour(0xfff6d47c), 0, 16 * sy,
                                juce::Colour(0xff9a6b1e), 0, 66 * sy, false);
        g.setGradientFill(gg);
        g.drawText("GUTTA", S({94, 16, 180, 50}), juce::Justification::centredLeft);
        shadow("BAD TAKE RESCUE", S({278, 16, 460, 50}));
        juce::ColourGradient rg(juce::Colour(0xffff5a52), 0, 16 * sy,
                                juce::Colour(0xff8f1218), 0, 66 * sy, false);
        g.setGradientFill(rg);
        g.drawText("BAD TAKE RESCUE", S({278, 16, 460, 50}), juce::Justification::centredLeft);
        g.setColour(gold.withAlpha(0.8f));
        g.drawLine(94 * sx, 68 * sy, 738 * sx, 68 * sy, 1.4f);
    }
    g.setColour(grey); g.setFont(juce::Font(juce::FontOptions(15.0f * sy)));
    double sr = proc.getSampleRate();
    g.drawText(sr > 0 ? juce::String(sr / 1000.0, 1) + " kHz  READY" : "READY",
               S({740, 92, 220, 42}), juce::Justification::centredRight);

    // preset box (custom painted, one path)
    auto pb = presetBounds();
    g.setColour(juce::Colours::black.withAlpha(0.6f)); g.fillRoundedRectangle(pb.translated(0,3*sy),8);
    juce::ColourGradient pbg(juce::Colour(0xff2a2a2f),pb.getX(),pb.getY(),juce::Colour(0xff101012),pb.getX(),pb.getBottom(),false);
    g.setGradientFill(pbg); g.fillRoundedRectangle(pb, 8);
    g.setColour(gold); g.drawRoundedRectangle(pb, 8, 1.6f);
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
              || proc.apvts.getRawParameterValue("muteBeat")->load() > 0.5f
              || proc.apvts.getRawParameterValue("muteWords")->load() > 0.5f; // mute lives on B: face must show B lit, never A (his photo)
    for (int i = 0; i < 2; ++i) {
        auto r = abBounds(i == 1);
        bool active = (i == 1) == sideB;
        g.setColour(juce::Colours::black.withAlpha(0.6f)); g.fillRoundedRectangle(r.translated(0,3*sy),9);
        if (active && i == 0) { // A Before: red
            juce::ColourGradient abg(juce::Colour(0xffe83a40),r.getX(),r.getY(),
                                     juce::Colour(0xff8f1218),r.getX(),r.getBottom(),false);
            g.setGradientFill(abg);
        } else if (active) { // B After: green, matches RESCUED
            juce::ColourGradient abg(juce::Colour(0xff35e065),r.getX(),r.getY(),
                                     juce::Colour(0xff127a34),r.getX(),r.getBottom(),false);
            g.setGradientFill(abg);
        } else {
            g.setColour(juce::Colour(0xff232328)); // inactive but VISIBLE (B vanished in his photo)
        }
        g.fillRoundedRectangle(r, 9);
        g.setColour(active ? gold : juce::Colour(0xff8a7a52));
        g.drawRoundedRectangle(r, 9, active ? 2.0f : 1.2f);
        g.setColour(active ? juce::Colours::white : juce::Colour(0xffc9c2b2));
        g.setFont(juce::Font(juce::FontOptions(24.0f * sy, juce::Font::bold)));
        g.drawText(i == 0 ? "A" : "B", r, juce::Justification::centred);
    }

    // knobs: zero at top, -5 left, +5 right, truthful readout
    for (int i = 0; i < 4; ++i) {
        auto kb = knobBounds(i);
        auto c = kb.getCentre(); float R = kb.getWidth() * 0.5f;
        float v = displayValue(i); // combined sum unmuted, stem number solo
        bool combinedLocked = proc.apvts.getRawParameterValue("stemEngaged")->load() > 0.5f
            && proc.apvts.getRawParameterValue("muteBeat")->load() <= 0.5f
            && proc.apvts.getRawParameterValue("muteWords")->load() <= 0.5f;
        // v1.0.17 number adds, pointer shows the average of the two
        // boxes: knob never looks turned up by the sum. Locked dim.
        float ang = juce::jlimit(-1.0f, 1.0f, v / (combinedLocked ? 10.0f : 5.0f)) * 2.356f;
        // good-looking knob: drop shadow, machined bevel, radial body, gold ring
        g.setColour(juce::Colours::black.withAlpha(0.65f)); g.fillEllipse(kb.translated(0,5*sy));
        juce::ColourGradient kg(juce::Colour(0xff4a4a52),c.x-R*0.45f,c.y-R*0.55f,
                                juce::Colour(0xff0d0d10),c.x+R*0.55f,c.y+R*0.65f,true);
        g.setGradientFill(kg); g.fillEllipse(kb);
        g.setColour(juce::Colour(0xff555560)); g.drawEllipse(kb.reduced(1.5f),2.0f);
        g.setColour(combinedLocked ? juce::Colour(0xff6a6a72) : gold); g.drawEllipse(kb.reduced(R*0.16f),2.4f); // dim = locked calculator
        g.setColour(juce::Colours::white.withAlpha(0.20f));
        g.fillEllipse(juce::Rectangle<float>(R*0.85f,R*0.42f).withCentre({c.x-R*0.22f,c.y-R*0.48f}));
        g.setColour(juce::Colours::black.withAlpha(0.35f)); g.drawEllipse(kb.reduced(R*0.30f),R*0.10f);
        for (int t = -5; t <= 5; ++t) {
            float a = (t / 5.0f) * 2.356f - juce::MathConstants<float>::halfPi;
            juce::Point<float> p1(c.x + std::cos(a) * (R + 4), c.y + std::sin(a) * (R + 4));
            juce::Point<float> p2(c.x + std::cos(a) * (R + (t == 0 ? 13 : 9)), c.y + std::sin(a) * (R + (t == 0 ? 13 : 9)));
            g.setColour(t == 0 ? gold : grey); g.drawLine({p1, p2}, t == 0 ? 3.0f : 1.6f);
        }
        g.setFont(juce::Font(juce::FontOptions(14.0f * sy, juce::Font::bold)));
        g.setColour(grey);
        // -5/+5 inside each knob's own footprint: adjacent knobs can
        // never crowd each other's labels (fault caught in proof).
        g.drawText("-5", juce::Rectangle<float>(c.x - R - 4 * sx, c.y + R * 0.78f, 30 * sx, 18 * sy), juce::Justification::centredLeft);
        g.drawText("+5", juce::Rectangle<float>(c.x + R - 26 * sx, c.y + R * 0.78f, 30 * sx, 18 * sy), juce::Justification::centredRight);
        g.setColour(gold);
        g.drawText("0", juce::Rectangle<float>(c.x - 15 * sx, c.y - R - 30 * sy, 30 * sx, 18 * sy), juce::Justification::centred);
        float pa = ang - juce::MathConstants<float>::halfPi;
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.drawLine({{c.x+2,c.y+2}, {c.x + std::cos(pa) * R * 0.82f+2, c.y + std::sin(pa) * R * 0.82f+2}}, 6.0f);
        g.setColour(cream);
        g.drawLine({{c.x + std::cos(pa) * R * 0.18f, c.y + std::sin(pa) * R * 0.18f},
                    {c.x + std::cos(pa) * R * 0.82f, c.y + std::sin(pa) * R * 0.82f}}, 5.0f);
        { juce::Font nf(juce::FontOptions(21.0f * sy, juce::Font::bold)); nf.setExtraKerningFactor(0.05f); g.setFont(nf); }
        g.setColour(cream);
        g.drawText(knobNames[i], S({kb.getX() / sx - 20, 300, 164, 26}), juce::Justification::centred);
        g.setFont(juce::Font(juce::FontOptions(16.0f * sy, juce::Font::bold)));
        g.setColour(gold);
        float shown = std::abs(v) < 0.05f ? 0.0f : v; // never "-0.0"
        g.drawText(juce::String::formatted("%+.1f", shown),
                   S({kb.getX() / sx - 20, 326, 164, 22}), juce::Justification::centred);
        g.setFont(juce::Font(juce::FontOptions(12.5f * sy)));
        g.setColour(grey);
        g.drawText(knobSub[i], S({kb.getX() / sx - 20, 348, 164, 18}), juce::Justification::centred);
    }

    // v1.0.16 SYMBOLS ONLY: no eyes/circles/rectangles/names.
    // Treble clef above IN (left), speaking head above OUT (right),
    // same size, fully inside, push lights red. Old paints deleted.
    for (int side = 0; side < 2; ++side) {
        auto r = muteBounds(side == 1);
        bool lit = proc.apvts.getRawParameterValue(side == 1 ? "muteWords" : "muteBeat")->load() > 0.5f;
        float cx = r.getCentreX(), top = r.getY();
        float u = 0.72f; // symbol fills its 40x38 spot, same both sides
        auto drawSymbol = [&](juce::Colour col, float dx, float dy) {
            g.setColour(col);
            if (side == 0) { // treble clef STRAIGHT up/down (v1.0.18): vertical spine on cx
                juce::Path clef;
                clef.startNewSubPath(cx + dx, top + dy + 2 * u * sy);
                clef.cubicTo(cx + dx + 8 * u * sx, top + dy + 6 * u * sy, cx + dx + 8 * u * sx, top + dy + 14 * u * sy, cx + dx, top + dy + 19 * u * sy);
                clef.cubicTo(cx + dx - 10 * u * sx, top + dy + 25 * u * sy, cx + dx - 10 * u * sx, top + dy + 33 * u * sy, cx + dx, top + dy + 37 * u * sy);
                clef.cubicTo(cx + dx + 7 * u * sx, top + dy + 40 * u * sy, cx + dx + 5 * u * sx, top + dy + 47 * u * sy, cx + dx, top + dy + 48 * u * sy);
                clef.cubicTo(cx + dx - 6 * u * sx, top + dy + 49 * u * sy, cx + dx - 7 * u * sx, top + dy + 44 * u * sy, cx + dx - 3 * u * sx, top + dy + 42 * u * sy);
                g.strokePath(clef, juce::PathStrokeType(3.2f * sx, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.drawLine(cx + dx, top + dy + 2 * u * sy, cx + dx, top + dy + 48 * u * sy, 2.2f * sx); // straight spine
                juce::Path spiral;
                spiral.addArc(cx + dx - 10 * u * sx, top + dy + 22 * u * sy, 20 * u * sx, 17 * u * sy, 0.3f, 5.9f, true);
                g.strokePath(spiral, juce::PathStrokeType(2.6f * sx, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            } else { // speaking head STRAIGHT up/down (v1.0.18), word lines right
                juce::Path head;
                head.startNewSubPath(cx + dx - 13 * u * sx, top + dy + 50 * u * sy);
                head.lineTo(cx + dx - 11 * u * sx, top + dy + 38 * u * sy);
                head.cubicTo(cx + dx - 19 * u * sx, top + dy + 30 * u * sy, cx + dx - 18 * u * sx, top + dy + 8 * u * sy, cx + dx - 8 * u * sx, top + dy + 3 * u * sy);
                head.cubicTo(cx + dx + 1 * u * sx, top + dy - 1 * u * sy, cx + dx + 8 * u * sx, top + dy + 3 * u * sy, cx + dx + 8 * u * sx, top + dy + 10 * u * sy);
                head.lineTo(cx + dx + 7 * u * sx, top + dy + 16 * u * sy);
                head.lineTo(cx + dx + 12 * u * sx, top + dy + 24 * u * sy);
                head.lineTo(cx + dx + 7 * u * sx, top + dy + 27 * u * sy);
                head.lineTo(cx + dx + 9 * u * sx, top + dy + 31 * u * sy);
                head.lineTo(cx + dx + 5 * u * sx, top + dy + 34 * u * sy);
                head.lineTo(cx + dx + 9 * u * sx, top + dy + 37 * u * sy);
                head.cubicTo(cx + dx + 8 * u * sx, top + dy + 43 * u * sy, cx + dx + 4 * u * sx, top + dy + 45 * u * sy, cx + dx, top + dy + 45 * u * sy);
                head.lineTo(cx + dx, top + dy + 50 * u * sy);
                head.closeSubPath(); g.fillPath(head);
                for (int ray = 0; ray < 3; ++ray) {
                    float ry = top + dy + (24 + ray * 8) * u * sy;
                    juce::Path tri;
                    tri.startNewSubPath(cx + dx + 12 * u * sx, ry);
                    tri.lineTo(cx + dx + 22 * u * sx, ry + (ray - 1) * 6 * u * sy - 2.5f * u * sy);
                    tri.lineTo(cx + dx + 22 * u * sx, ry + (ray - 1) * 6 * u * sy + 2.5f * u * sy);
                    tri.closeSubPath(); g.fillPath(tri);
                }
            }
        };
        if (lit) { // push lights up: red glow, still no shape around it
            drawSymbol(red.withAlpha(0.35f), 0, 0);
            drawSymbol(juce::Colour(0xffff3b30), 0, 0);
        } else {
            drawSymbol(gold, 0, 0);
        }
    }

    // lifesaver LEARN center
    int ls = proc.learnState.load();
    juce::Colour state = ls == 2 ? juce::Colour(0xff2ecc71)
                       : ls == 1 ? juce::Colour(0xffff8c1a) : red;
    drawLifesaver(g, lifesaverBounds(), state, ls == 1 ? proc.learnProgress.load() : 0.0f);
    g.setFont(juce::Font(juce::FontOptions(26.0f * sy, juce::Font::bold)));
    g.setColour(state);
    g.drawText(ls == 2 ? "RESCUED" : ls == 1 ? "LEARNING" : "LEARN",
               S({402, 376, 196, 30}), juce::Justification::centred);

    // Before messy / After clean — truthful peak history
    for (int side = 0; side < 2; ++side) {
        auto wb = waveBounds(side == 1);
        juce::ColourGradient wg(juce::Colour(0xff15181d),wb.getX(),wb.getY(),juce::Colour(0xff07080a),wb.getX(),wb.getBottom(),false);
        g.setGradientFill(wg); g.fillRoundedRectangle(wb, 8);
        g.setColour(juce::Colours::white.withAlpha(0.05f));
        for(int gl=1;gl<4;++gl) g.drawHorizontalLine((int)(wb.getY()+wb.getHeight()*gl/4),wb.getX()+6,wb.getRight()-6);
        g.setColour(juce::Colour(0xff2c2c30)); g.drawRoundedRectangle(wb, 8, 1.2f);
        g.setFont(juce::Font(juce::FontOptions(14.0f * sy, juce::Font::bold)));
        g.setColour(side == 0 ? red : juce::Colour(0xff2ecc71));
        g.drawText(side == 0 ? "BEFORE - INPUT - messy" : "AFTER - OUTPUT - clean",
                   juce::Rectangle<float>(wb.getX(), wb.getY() - 24 * sy, wb.getWidth(), 20 * sy),
                   side == 0 ? juce::Justification::centredLeft : juce::Justification::centredRight);
        int pos = proc.wavePos.load();
        // filled mirrored RMS wave — dimension, not a thin spiky line
        juce::Path path;
        for (int i = 0; i < 160; ++i) {
            float v = (side == 0 ? proc.waveIn : proc.waveOut)[(size_t)((pos + i) % 160)].load();
            float x = wb.getX() + wb.getWidth() * i / 159.0f;
            float y = wb.getCentreY() - juce::jlimit(0.0f, 1.0f, v) * wb.getHeight() * 0.46f;
            if (i == 0) path.startNewSubPath(x, y); else path.lineTo(x, y);
        }
        for (int i = 159; i >= 0; --i) {
            float v = (side == 0 ? proc.waveIn : proc.waveOut)[(size_t)((pos + i) % 160)].load();
            float x = wb.getX() + wb.getWidth() * i / 159.0f;
            float y = wb.getCentreY() + juce::jlimit(0.0f, 1.0f, v) * wb.getHeight() * 0.46f;
            path.lineTo(x, y);
        }
        path.closeSubPath();
        g.setColour((side == 0 ? red : juce::Colour(0xff2ecc71)).withAlpha(0.40f));
        g.fillPath(path);
        g.setColour(side == 0 ? red : juce::Colour(0xff2ecc71));
        g.strokePath(path, juce::PathStrokeType(1.4f));
        // meter
        float lvl = side == 0 ? smoothIn : smoothOut;
        auto meter = juce::Rectangle<float>(side == 0 ? wb.getX() - 34 * sx : wb.getRight() + 12 * sx,
                                            wb.getY(), 16 * sx, wb.getHeight());
        g.setColour(juce::Colour(0xff26262a)); g.fillRect(meter);
        float db = 20.0f * std::log10(std::max(1e-6f, lvl));
        float h = juce::jlimit(0.0f, 1.0f, (db + 36.0f) / 36.0f) * meter.getHeight(); // dB scale, no jumping to top
        g.setColour(db > -1.0f ? red : juce::Colour(0xff7ac74f)); // red only true ceiling
        g.fillRect(meter.withTop(meter.getBottom() - h));
        g.setColour(grey); g.setFont(juce::Font(juce::FontOptions(12.0f * sy, juce::Font::bold)));
        g.drawText(side == 0 ? "IN" : "OUT",
                   meter.translated(0, -20 * sy).withHeight(16 * sy), juce::Justification::centred);
    }

    // truthful bottom line — no fake claims
    g.setFont(juce::Font(juce::FontOptions(14.5f * sy, juce::Font::bold)));
    g.setColour(grey);
    // Fixed bottom line, anchored, never changes with mute/learn:
    // changing long status text was the jumping letters he saw.
    juce::String status = "RESCUE: MASH THE LIFESAVER, PLAY THE VOCAL";
    g.drawText(status, S({38, 552, 500, 24}), juce::Justification::centredLeft);
    g.drawText("A ORIGINAL - B RESCUED - NO LATENCY", S({560, 552, 402, 24}),
               juce::Justification::centredRight);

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
