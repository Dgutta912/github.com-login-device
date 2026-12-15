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
    // v1.0.14 EYE buttons (his LUNA photo correction 2026-12-14):
    // old rectangles DELETED, never return. Two small sideways oval
    // eyes like eyelids, both corners, sitting ON the top line of
    // the wave panel (y=404) right above the meter/wave boxes, in
    // the gap between plugin edge and box end. Left eye = treble
    // clef MUTE BEAT, right eye = speaking head MUTE VOCALS.
    // Not middle, not under LEARN, not rectangle, smaller (56x26).
    float sx = getWidth() / 1000.0f, sy = getHeight() / 620.0f;
    return scaled({words ? 934.0f : 10.0f, 391, 56, 26}, sx, sy);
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
        // Combined turn: split the move half/half between vocal and
        // beat lanes, preserving their difference and both memories.
        float delta = juce::jlimit(-10.0f, 10.0f, v) - displayValue(i);
        setP(vocalIds[i], getP(vocalIds[i]) + delta * 0.5f);
        setP(beatIds[i], getP(beatIds[i]) + delta * 0.5f);
        setP(knobIds[i], getP(vocalIds[i])); // face param tracks vocal lane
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
        repaint(waveBounds(false).expanded(46, 26).toNearestInt());
        repaint(waveBounds(true).expanded(46, 26).toNearestInt());
    }
    if (ls != lastLearnState || std::abs(pr - lastProgress) > 0.02f) {
        lastLearnState = ls; lastProgress = pr;
        repaint(lifesaverBounds().expanded(24, 40).toNearestInt());
        for (int i = 0; i < 4; ++i) repaint(knobCellBounds(i).toNearestInt());
        repaint(abBounds(false).expanded(10).toNearestInt());
        repaint(abBounds(true).expanded(10).toNearestInt());
        repaint(juce::Rectangle<int>(0, (int)(540 * getHeight() / 620.0f),
                                     getWidth(), (int)(44 * getHeight() / 620.0f)));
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
        repaint(juce::Rectangle<int>(0, (int)(540 * getHeight() / 620.0f),
                                     getWidth(), (int)(44 * getHeight() / 620.0f)));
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
    for (int side = 0; side < 2; ++side) if ([&]{ auto r=muteBounds(side==1);
        float dx=(pos.x-r.getCentreX())/(r.getWidth()*0.5f), dy=(pos.y-r.getCentreY())/(r.getHeight()*0.5f);
        return dx*dx+dy*dy<=1.0f; }()) { // eye-shape hit, corners dead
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
        bool wasBeatSolo = getP("muteWords") > 0.5f;
        for (int k = 0; k < 4; ++k)
            setP(wasBeatSolo ? beatIds[k] : vocalIds[k], getP(knobIds2[k]));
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

    // title: crown ONLY by GUTTA
    drawCrown(g, S({38, 26, 44, 34}), gold);
    g.setFont(juce::Font(juce::FontOptions(40.0f * sy, juce::Font::bold)));
    g.setColour(gold);
    g.drawText("GUTTA", S({90, 18, 170, 48}), juce::Justification::centredLeft);
    g.setColour(red);
    g.drawText("BAD TAKE RESCUE", S({262, 18, 430, 48}), juce::Justification::centredLeft);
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
    bool sideB = proc.apvts.getRawParameterValue("sideB")->load() > 0.5f;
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
            g.setColour(juce::Colour(0xff17171a)); // dead black, no red in it
        }
        g.fillRoundedRectangle(r, 9);
        g.setColour(active ? gold : juce::Colour(0xff4a4a4a));
        g.drawRoundedRectangle(r, 9, active ? 2.0f : 1.2f);
        g.setColour(active ? juce::Colours::white : juce::Colour(0xff777777));
        g.setFont(juce::Font(juce::FontOptions(24.0f * sy, juce::Font::bold)));
        g.drawText(i == 0 ? "A" : "B", r, juce::Justification::centred);
    }

    // knobs: zero at top, -5 left, +5 right, truthful readout
    for (int i = 0; i < 4; ++i) {
        auto kb = knobBounds(i);
        auto c = kb.getCentre(); float R = kb.getWidth() * 0.5f;
        float v = displayValue(i); // combined sum unmuted, stem number solo
        float ang = juce::jlimit(-1.0f, 1.0f, v / 5.0f) * 2.356f; // -135..+135 deg, 0 at top
        // good-looking knob: drop shadow, machined bevel, radial body, gold ring
        g.setColour(juce::Colours::black.withAlpha(0.65f)); g.fillEllipse(kb.translated(0,5*sy));
        juce::ColourGradient kg(juce::Colour(0xff4a4a52),c.x-R*0.45f,c.y-R*0.55f,
                                juce::Colour(0xff0d0d10),c.x+R*0.55f,c.y+R*0.65f,true);
        g.setGradientFill(kg); g.fillEllipse(kb);
        g.setColour(juce::Colour(0xff555560)); g.drawEllipse(kb.reduced(1.5f),2.0f);
        g.setColour(gold); g.drawEllipse(kb.reduced(R*0.16f),2.4f);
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
        g.setFont(juce::Font(juce::FontOptions(21.0f * sy, juce::Font::bold)));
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

    // v1.0.14 EYE mute buttons: sideways oval eyelids at both
    // corners on the wave-panel top line. Symbols only inside
    // (treble clef BEAT left, speaking head VOCALS right), no text
    // to truncate. Old rectangles deleted.
    for (int side = 0; side < 2; ++side) {
        auto r = muteBounds(side == 1);
        bool lit = proc.apvts.getRawParameterValue(side == 1 ? "muteWords" : "muteBeat")->load() > 0.5f;
        auto eyePath = [&](juce::Rectangle<float> e){
            juce::Path eye;
            eye.startNewSubPath(e.getX(), e.getCentreY());
            eye.quadraticTo(e.getCentreX(), e.getY() - e.getHeight() * 0.42f, e.getRight(), e.getCentreY());
            eye.quadraticTo(e.getCentreX(), e.getBottom() + e.getHeight() * 0.42f, e.getX(), e.getCentreY());
            eye.closeSubPath(); return eye; };
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.fillPath(eyePath(r.translated(0, 2 * sy)));
        if (lit) {
            juce::ColourGradient mg(juce::Colour(0xffe83a40), r.getX(), r.getY(),
                                    juce::Colour(0xff8f1218), r.getX(), r.getBottom(), false);
            g.setGradientFill(mg);
        } else {
            juce::ColourGradient mg(juce::Colour(0xff2a2a2f), r.getX(), r.getY(),
                                    juce::Colour(0xff101012), r.getX(), r.getBottom(), false);
            g.setGradientFill(mg);
        }
        g.fillPath(eyePath(r));
        g.setColour(lit ? gold : juce::Colour(0xff6a5a34));
        g.strokePath(eyePath(r), juce::PathStrokeType(lit ? 2.2f : 1.4f));
        // eyelid crease line across the top of the eye
        juce::Path lid;
        lid.startNewSubPath(r.getX() + 7 * sx, r.getCentreY() - 3 * sy);
        lid.quadraticTo(r.getCentreX(), r.getY() - 2 * sy, r.getRight() - 7 * sx, r.getCentreY() - 3 * sy);
        g.setColour((lit ? juce::Colours::white : gold).withAlpha(0.55f));
        g.strokePath(lid, juce::PathStrokeType(1.2f));
        float cx = r.getCentreX() - (side == 1 ? 4 * sx : 0.0f), top = r.getY() - 4 * sy;
        float u = 0.52f; // symbol scale inside the small eye
        g.setColour(lit ? juce::Colours::white : gold);
        if (side == 0) { // treble clef on staff lines
            g.setColour((lit ? juce::Colours::white : gold).withAlpha(0.45f));
            for (int ln = 0; ln < 5; ++ln)
                g.drawLine(r.getX() + 4 * sx, top + (8 + ln * 7) * u * sy,
                           r.getX() + 34 * sx, top + (8 + ln * 7) * u * sy, 1.0f);
            g.setColour(lit ? juce::Colours::white : gold);
            juce::Path clef;
            clef.startNewSubPath(cx + 2 * u * sx, top + 44 * u * sy);
            clef.cubicTo(cx - 12 * u * sx, top + 44 * u * sy, cx - 13 * u * sx, top + 30 * u * sy, cx - 4 * u * sx, top + 24 * u * sy);
            clef.cubicTo(cx + 6 * u * sx, top + 17 * u * sy, cx + 10 * u * sx, top + 10 * u * sy, cx + 6 * u * sx, top + 3 * u * sy);
            clef.cubicTo(cx + 2 * u * sx, top - 3 * u * sy, cx - 3 * u * sx, top + 2 * u * sy, cx - 2 * u * sx, top + 12 * u * sy);
            clef.cubicTo(cx - 1 * u * sx, top + 24 * u * sy, cx + 3 * u * sx, top + 34 * u * sy, cx + 4 * u * sx, top + 44 * u * sy);
            clef.cubicTo(cx + 5 * u * sx, top + 52 * u * sy, cx - 2 * u * sx, top + 55 * u * sy, cx - 6 * u * sx, top + 51 * u * sy);
            g.strokePath(clef, juce::PathStrokeType(2.6f * sx, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            juce::Path spiral;
            spiral.addArc(cx - 10 * u * sx, top + 24 * u * sy, 20 * u * sx, 17 * u * sy, 0.4f, 5.6f, true);
            g.strokePath(spiral, juce::PathStrokeType(2.2f * sx, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.fillEllipse(cx - 9 * u * sx, top + 46 * u * sy, 8 * u * sx, 8 * u * sy);
        } else { // speaking head silhouette + rays
            juce::Path head;
            head.startNewSubPath(cx - 14 * u * sx, top + 52 * u * sy);
            head.lineTo(cx - 11 * u * sx, top + 38 * u * sy);
            head.cubicTo(cx - 20 * u * sx, top + 30 * u * sy, cx - 20 * u * sx, top + 8 * u * sy, cx - 9 * u * sx, top + 3 * u * sy);
            head.cubicTo(cx + 1 * u * sx, top - 1 * u * sy, cx + 9 * u * sx, top + 2 * u * sy, cx + 10 * u * sx, top + 9 * u * sy);
            head.lineTo(cx + 9 * u * sx, top + 16 * u * sy);
            head.lineTo(cx + 14 * u * sx, top + 24 * u * sy);
            head.lineTo(cx + 9 * u * sx, top + 27 * u * sy);
            head.lineTo(cx + 11 * u * sx, top + 31 * u * sy);
            head.lineTo(cx + 7 * u * sx, top + 34 * u * sy);
            head.lineTo(cx + 11 * u * sx, top + 37 * u * sy);
            head.cubicTo(cx + 10 * u * sx, top + 43 * u * sy, cx + 6 * u * sx, top + 45 * u * sy, cx + 2 * u * sx, top + 45 * u * sy);
            head.lineTo(cx + 2 * u * sx, top + 52 * u * sy);
            head.closeSubPath(); g.fillPath(head);
            for (int ray = 0; ray < 3; ++ray) {
                float ry = top + (24 + ray * 8) * u * sy;
                juce::Path tri;
                tri.startNewSubPath(cx + 13 * u * sx, ry);
                tri.lineTo(cx + 23 * u * sx, ry + (ray - 1) * 6 * u * sy - 2.5f * u * sy);
                tri.lineTo(cx + 23 * u * sx, ry + (ray - 1) * 6 * u * sy + 2.5f * u * sy);
                tri.closeSubPath(); g.fillPath(tri);
            }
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
    bool muteBeatOn = proc.apvts.getRawParameterValue("muteBeat")->load() > 0.5f;
    bool muteWordsOn = proc.apvts.getRawParameterValue("muteWords")->load() > 0.5f;
    juce::String status = muteBeatOn ? "MUTE BEAT: HEARING VOCALS ONLY - TAP AGAIN FOR FULL MIX"
                        : muteWordsOn ? "MUTE VOCALS: HEARING BEAT ONLY - TAP AGAIN FOR FULL MIX"
                        : ls == 2 ? "RESCUE: LEARNED - B IS THE RESCUED TAKE"
                        : ls == 1 ? "RESCUE: LISTENING - PLAY THE VOCAL"
                                  : "RESCUE: MASH THE LIFESAVER, PLAY THE VOCAL";
    g.drawText(status, S({38, 552, 560, 24}), juce::Justification::centredLeft);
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
