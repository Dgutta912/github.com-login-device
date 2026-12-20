#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
#include "StemLatch.h"
// Live-overlay fix (2026-12-20): his JPG drawn first, byte-identical
// file; overlays only where the picture already shows the control:
// knob pointers + numbers, preset name, A/B, 48.0kHz/READY status,
// lifesaver LEARN ring, BEFORE/AFTER waveforms, pressed highlights.
// Gutta design 2026-12-20 (shared_image_2_tfxw.jpg, byte-identical):
// top stem boxes VOC/BEAT/DRM/BAS/OTH/GTR + side BEAT/VOCAL pictured,
// all live latch doors into StemLatch; ZERO pictured live. Off stem
// boxes are NOT painted over — his art shows exact; lit = glow fill.
static const char* knobIds[4] = {"clean", "debox", "clear", "level"};
static const char* vocalIds[4] = {"vocalClean","vocalDebox","vocalClear","vocalLevel"};
static const char* beatIds[4] = {"beatClean","beatDebox","beatClear","beatLevel"};
static const float knobCx[4] = {256.0f, 486.0f, 794.0f, 1024.0f};
static constexpr float knobCy = 290.0f;
namespace {
juce::Colour gold()  { return juce::Colour(0xffd8b878); }
juce::Colour red()   { return juce::Colour(0xffff3b30); }
juce::Colour panel() { return juce::Colour(0xff141414); }
} // namespace
BadTakeRescueEditor::BadTakeRescueEditor(BadTakeRescueProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    face = juce::ImageCache::getFromMemory(BinaryData::facecanonicalgutta_jpg,
                                           BinaryData::facecanonicalgutta_jpgSize);
    setOpaque(true);
    setResizable(true, true);
    setResizeLimits(768, 476, 1280, 793);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(1280.0 / 793.0);
    setSize(1024, 634);
    lastSig = displaySignature();
    startTimerHz(15); // GLITCH FIX: full-face repaint 30->15Hz, audio first on his Air
}
juce::String BadTakeRescueEditor::displaySignature() const {
    juce::String s;
    for (auto* id : knobIds) s << juce::String(getParam(id), 2) << '|';
    s << (int)getParam("preset") << '|' << (int)getParam("sideB") << '|'
      << proc.learnState.load() << '|'
      << juce::String(proc.learnProgress.load(), 3) << '|'
      << juce::String(proc.stemProgressUi.load(), 3) << '|'
      << proc.stemStateUi.load() << '|' << getParam("stemSolo") << '|' << getParam("muteBeat") << '|' << getParam("muteWords") << '|' << proc.stemEtaUi.load() << '|' << pressed << '|' << dragKnob << '|'
      << juce::String(proc.getSampleRate(), 0) << '|'
      << proc.wavePos.load() << '|'
      << juce::String(proc.inLevel.load(), 2) << '|'
      << juce::String(proc.outLevel.load(), 2);
    return s;
}
void BadTakeRescueEditor::timerCallback() {
    ++timerTicks;
    auto sig = displaySignature();
    if (sig != lastSig) { lastSig = sig; ++repaintReqs; repaint(); }
}
void BadTakeRescueEditor::paint(juce::Graphics& g) {
    g.drawImage(face, getLocalBounds().toFloat());
    const float sx = (float)getWidth() / 1280.0f;
    auto font = [&](float px, bool bold) {
        return juce::Font(juce::FontOptions(px * sx)
                              .withStyle(bold ? "Bold" : "Regular"));
    };
    // --- preset name (pictured preset box) ---
    {
        auto r = dr(216, 116, 386, 48);
        g.setColour(juce::Colour(0xff100d08));
        g.fillRoundedRectangle(r, 8.0f * sx);
        if (pressed == 7) { g.setColour(gold().withAlpha(0.9f));
                            g.drawRoundedRectangle(r, 8.0f * sx, 3.0f * sx); }
        g.setColour(gold()); g.setFont(font(30, true));
        g.drawText(BadTakeRescueProcessor::presetNames((int)getParam("preset")),
                   r, juce::Justification::centred, false);
    }
    // --- A / B lights (pictured buttons) ---
    for (int b = 0; b < 2; ++b) {
        auto r = dr(b ? 742 : 652, 116, 84, 48);
        const bool active = (getParam("sideB") > 0.5f) == (b == 1);
        g.setColour(active ? (b ? juce::Colour(0xffff8c2e) : juce::Colour(0xffd8b878)) : juce::Colour(0xff8a7648));
        g.fillRoundedRectangle(r, 10.0f * sx);
        if (pressed == 5 + b) { g.setColour(juce::Colours::white);
                                g.drawRoundedRectangle(r, 10.0f * sx, 3.0f * sx); }
        g.setColour(active && b ? juce::Colours::white : juce::Colour(0xff241c0c));
        g.setFont(font(30, true));
        g.drawText(b ? "B" : "A", r, juce::Justification::centred, false);
    }
    // --- sample rate / status (pictured top-right) ---
    {
        auto r = dr(1010, 170, 212, 24);
        g.setColour(panel()); g.fillRect(r);
        const int ls = proc.learnState.load();
        juce::String status = ls == 1 ? "LEARNING " + juce::String(
                                          juce::roundToInt(proc.learnProgress.load() * 100.0f)) + "%"
                              : ls == 2 ? "LEARNED" : "READY";
        const double sr = proc.getSampleRate();
        g.setColour(gold()); g.setFont(font(17, false));
        g.drawText((sr > 0 ? juce::String(sr / 1000.0, 1) + " kHz  " : juce::String())
                       + status,
                   r, juce::Justification::centredRight, false);
    }
    // --- knob pointers + live numbers (pictured knobs/numbers) ---
    for (int i = 0; i < 4; ++i) {
        stemlatch::State ls{juce::jmax(0,(int)getParam("stemSolo")), getParam("muteBeat")>0.5f, getParam("muteWords")>0.5f};
        int col = stemlatch::knobColumn(ls);
        const float v = juce::jlimit(-5.0f, 5.0f, getParam(col==1?vocalIds[i]:col==2?beatIds[i]:knobIds[i]));
        auto c = dr(knobCx[i], knobCy, 0, 0).getTopLeft();
        // His glowing red line, lined up: cover only baked pointer
        // inside gold ring with knob-dark disc, redraw same thick
        // glowing segment at live angle (27 deg per unit, -5..+5).
        const float rIn = 56.0f * sx;
        juce::ColourGradient kg(juce::Colour(0xff2b2b2b), c.x, c.y - rIn,
                                juce::Colour(0xff101010), c.x, c.y + rIn, false);
        g.setGradientFill(kg);
        g.fillEllipse(c.x - rIn, c.y - rIn, rIn * 2, rIn * 2);
        const float ang = juce::degreesToRadians(v * 27.0f);
        juce::Point<float> base(c.x + std::sin(ang) * 16.0f * sx,
                                c.y - std::cos(ang) * 16.0f * sx);
        juce::Point<float> tip(c.x + std::sin(ang) * 50.0f * sx,
                               c.y - std::cos(ang) * 50.0f * sx);
        g.setColour(juce::Colour(0x40ff2a1e));
        g.drawLine({base, tip}, juce::jmax(3.0f, 11.0f * sx));
        g.setColour(juce::Colour(0x80ff2a1e));
        g.drawLine({base, tip}, juce::jmax(2.0f, 7.0f * sx));
        g.setColour(juce::Colour(0xffff3524));
        g.drawLine({base, tip}, juce::jmax(1.5f, 4.5f * sx));
        auto nr = dr(knobCx[i] - 40, 414, 80, 26);
        g.setColour(juce::Colour(0xff191919)); g.fillRect(nr);
        g.setColour(juce::Colour(0xffff4a3a)); g.setFont(font(22, true));
        g.drawText((v > 0.0f ? "+" : "") + juce::String(v, 1), nr, juce::Justification::centred, false);
    }
    // --- LEARN lifesaver progress ring + pressed glow ---
    {
        auto c = dr(640, 420, 0, 0).getTopLeft();
        const int ls = proc.learnState.load();
        if (ls == 1 || ls == 2 || pressed == 4) {
            const float prog = ls == 2 ? 1.0f
                               : juce::jlimit(0.0f, 1.0f, proc.learnProgress.load());
            juce::Path arc;
            arc.addCentredArc(c.x, c.y, 68.0f * sx, 68.0f * sx, 0.0f,
                              -juce::MathConstants<float>::halfPi,
                              -juce::MathConstants<float>::halfPi
                                  + prog * juce::MathConstants<float>::twoPi, true);
            g.setColour(gold());
            g.strokePath(arc, juce::PathStrokeType(juce::jmax(1.0f,2.0f * sx)));
        }

    }
    // --- live BEFORE / AFTER waveforms (pictured displays) ---
    for (int w = 0; w < 2; ++w) {
        auto r = dr(w ? 652 : 102, 530, 526, 140);
        g.setColour(juce::Colour(0xff111111));
        g.fillRoundedRectangle(r, 10.0f * sx);
        const auto& wave = w ? proc.waveOut : proc.waveIn;
        const int pos = proc.wavePos.load();
        juce::Path p;
        for (int i = 0; i < 160; ++i) {
            const float a = juce::jlimit(0.0f, 1.0f,
                                         wave[(size_t)((pos + i) % 160)].load());
            const float x = r.getX() + r.getWidth() * (float)i / 159.0f;
            const float half = a * r.getHeight() * 0.46f;
            p.startNewSubPath(x, r.getCentreY() - half);
            p.lineTo(x, r.getCentreY() + half);
        }
        g.setColour(w ? juce::Colour(0xff2ecc71) : juce::Colour(0xffe5483c));
        g.strokePath(p, juce::PathStrokeType(juce::jmax(1.0f, 1.5f * sx)));

    }
    // --- stem boxes pictured: top VOC/BEAT/DRM/BAS/OTH/GTR +
    // side BEAT (left) / VOCAL (right). Off = his art untouched.
    // Lit latch: VOC/VOCAL green, BEAT/subs red, white words.
    {
        stemlatch::State ls{juce::jmax(0,(int)getParam("stemSolo")), getParam("muteBeat")>0.5f, getParam("muteWords")>0.5f};
        const char* names[6]={"VOC","BEAT","DRM","BAS","OTH","GTR"};
        const float xs[3]={950.0f,1043.0f,1136.0f};
        for(int i=0;i<6;++i){
            auto r=dr(xs[i%3], i<3?113.0f:143.0f, 86, 26);
            bool on = i==0 ? stemlatch::vocalOn(ls)
                    : i==1 ? stemlatch::beatOn(ls)
                           : stemlatch::subOn(ls,i);
            if(!on && pressed!=20+i) continue;
            g.setColour(on ? (i==0?juce::Colour(0xff2e9e4f):juce::Colour(0xffc62828))
                           : juce::Colour(0xff3a3a3a));
            g.fillRoundedRectangle(r,6.0f*sx);
            g.setColour(juce::Colours::white); g.setFont(font(15,true));
            g.drawText(names[i],r,juce::Justification::centred,false);
        }
        // side doors, same two selections as VOC / BEAT pills
        for(int b=0;b<2;++b){ // 0 BEAT left, 1 VOCAL right
            auto r=dr(b?1158:40,474,82,32);
            bool on=b?stemlatch::vocalOn(ls):stemlatch::beatOn(ls);
            if(!on && pressed!=10+b) continue;
            g.setColour(on?(b?juce::Colour(0xff2e9e4f):juce::Colour(0xffc62828)):juce::Colour(0xff3a3a3a));
            g.fillRoundedRectangle(r,7.0f*sx);
            g.setColour(juce::Colours::white); g.setFont(font(17,true));
            g.drawText(b?"VOCAL":"BEAT",r,juce::Justification::centred,false);
        }
        if(pressed==12){ auto r=dr(837,116,94,48);
            g.setColour(red()); g.drawRoundedRectangle(r,9.0f*sx,3.0f*sx); }
        // STEMS % ~seconds / READY in centre gap under lifesaver
        int ss=proc.stemStateUi.load();
        if(ss==1||ss==4||ss==5||ss==2){
            auto r=dr(552,500,176,24); g.setColour(panel()); g.fillRect(r);
            g.setColour(gold()); g.setFont(font(15,true));
            juce::String t = ss==2 ? "STEMS READY" : "STEMS "+juce::String(juce::roundToInt(proc.stemProgressUi.load()*100.0f))+"%";
            if(ss!=2 && proc.stemEtaUi.load()>=0) t += " ~"+juce::String(proc.stemEtaUi.load())+"s";
            g.drawText(t,r,juce::Justification::centred,false);
        }
        // IN / OUT meters pictured
        for(int m=0;m<2;++m){
            auto r=dr(m?1202:58,530,20,140);
            g.setColour(juce::Colour(0xff111111)); g.fillRect(r);
            float lv=juce::jlimit(0.0f,1.0f,m?proc.outLevel.load():proc.inLevel.load());
            g.setColour(juce::Colour(0xff39d353));
            g.fillRect(r.getX(), r.getBottom()-r.getHeight()*lv, r.getWidth(), r.getHeight()*lv);
        }
    }
}
juce::Rectangle<float> BadTakeRescueEditor::knobBounds(int i) const {
    static const float cx[4] = {0.200f, 0.380f, 0.620f, 0.800f};
    return scaled(cx[i] - 0.066f, 0.262f, 0.132f, 0.210f);
}
int BadTakeRescueEditor::hitAt(juce::Point<float> pos) const {
    { const float xs[3]={950.0f,1043.0f,1136.0f};
      for(int i=0;i<6;++i)
        if (dr(xs[i%3], i<3?113.0f:143.0f, 86, 26).contains(pos)) return 20+i; }
    if (dr(40,474,82,32).contains(pos)) return 10;   // side BEAT
    if (dr(1158,474,82,32).contains(pos)) return 11; // side VOCAL
    if (dr(837,116,94,48).contains(pos)) return 12;  // ZERO
    auto lb = learnBounds();
    if (pos.getDistanceFrom(lb.getCentre()) <= lb.getWidth() * 0.5f) return 4;
    for (int i = 0; i < 4; ++i) if (knobBounds(i).contains(pos)) return i;
    if (abBounds(false).contains(pos)) return 5;
    if (abBounds(true).contains(pos)) return 6;
    if (waveBounds(false).contains(pos)) return 8;
    if (waveBounds(true).contains(pos)) return 9;
    if (presetBounds().contains(pos)) return 7;
    return -1;
}
void BadTakeRescueEditor::applyPresetPick(int idx) {
    setParam("preset", (float)idx); setParam("presetLocked", 0.0f);
    setParam("sideB", 0.0f); setParam("muteBeat", 0.0f); setParam("muteWords", 0.0f);
    setParam("stemSolo", -1.0f); setParam("stemEngaged", 0.0f);
    for (int k = 0; k < 4; ++k) setParam(knobIds[k], 0.0f);
    proc.engineCombined.cancelLearn(); proc.engineCombined.learnState = 0;
    proc.engine.cancelLearn(); proc.cancelLearnForPreset();
    repaint();
}
void BadTakeRescueEditor::setParam(const char* pid, float v) {
    if (auto* par = proc.apvts.getParameter(pid))
        par->setValueNotifyingHost(par->convertTo0to1(v));
}
void BadTakeRescueEditor::mouseMove(const juce::MouseEvent& e) {
    setMouseCursor(hitAt(e.position) >= 0 ? juce::MouseCursor::PointingHandCursor
                                          : juce::MouseCursor::NormalCursor);
}
void BadTakeRescueEditor::mouseDown(const juce::MouseEvent& e) {
    pressed = hitAt(e.position);
    repaint();
    if (pressed == 4) {
        bool holdLanded = proc.learnState.load() == 2
            && (proc.stemStateUi.load() == 1 || proc.stemStateUi.load() == 4
                || proc.stemStateUi.load() == 5);
        if (!holdLanded) {
            if (proc.learnState.load() != 1) proc.learnProgress.store(0);
            proc.learnState.store(1);
        }
        proc.learnRequest.store(true);
        return;
    }
    if (pressed == 12) { proc.zeroRequest.store(true); repaint(); return; }
    if (pressed == 10 || pressed == 11 || (pressed >= 20 && pressed <= 25)) {
        stemlatch::State ls{juce::jmax(0,(int)getParam("stemSolo")), getParam("muteBeat")>0.5f, getParam("muteWords")>0.5f};
        ls = stemlatch::canonicalize(pressed>=20 ? stemlatch::togglePill(ls,pressed-20)
                                   : pressed==10 ? stemlatch::toggleBeat(ls)
                                                 : stemlatch::toggleVocal(ls));
        setParam("stemSolo", ls.mask?(float)ls.mask:-1.0f);
        setParam("muteBeat", ls.muteBeat?1.0f:0.0f);
        setParam("muteWords", ls.muteWords?1.0f:0.0f);
        if (stemlatch::anyOn(ls)) { setParam("stemEngaged",1.0f); setParam("sideB",1.0f); }
        repaint(); return;
    }
    if (pressed >= 0 && pressed < 4) {
        dragKnob = pressed; dragStartY = e.position.y;
        stemlatch::State ls{juce::jmax(0,(int)getParam("stemSolo")), getParam("muteBeat")>0.5f, getParam("muteWords")>0.5f};
        int col=stemlatch::knobColumn(ls);
        dragStartVal = getParam(col==1?vocalIds[pressed]:col==2?beatIds[pressed]:knobIds[pressed]); return;
    }
    if (pressed == 5 || pressed == 6) {
        setParam("sideB", pressed == 6 ? 1.0f : 0.0f); return;
    }
    if (pressed == 8 || pressed == 9) {
        setParam("sideB", pressed == 9 ? 1.0f : 0.0f); return;
    }
    if (pressed == 7) {
        juce::PopupMenu menu;
        for (int i = 0; i < BadTakeRescueProcessor::numPresets; ++i)
            menu.addItem(i + 1, BadTakeRescueProcessor::presetNames(i),
                         true, (int)getParam("preset") == i);
        juce::Component::SafePointer<BadTakeRescueEditor> self(this);
        menu.showMenuAsync(juce::PopupMenu::Options()
                               .withTargetComponent(this)
                               .withTargetScreenArea(localAreaToGlobal(
                                   presetBounds().toNearestInt())),
            [self](int picked) {
                if (self != nullptr && picked > 0)
                    self->applyPresetPick(picked - 1);
            });
    }
}
void BadTakeRescueEditor::mouseUp(const juce::MouseEvent&) {
    dragKnob = -1; pressed = -1; repaint();
}
void BadTakeRescueEditor::mouseWheelMove(const juce::MouseEvent& e,
                                         const juce::MouseWheelDetails& w) {
    for (int i = 0; i < 4; ++i) if (knobBounds(i).contains(e.position)) {
        stemlatch::State ls{juce::jmax(0,(int)getParam("stemSolo")), getParam("muteBeat")>0.5f, getParam("muteWords")>0.5f};
        int col=stemlatch::knobColumn(ls);
        const char* id=col==1?vocalIds[i]:col==2?beatIds[i]:knobIds[i];
        setParam(id, juce::jlimit(-5.0f, 5.0f,
            getParam(id) + (float)w.deltaY * 2.5f));
        if(col==1) setParam(knobIds[i], getParam(id));
        repaint();
        return;
    }
}
void BadTakeRescueEditor::mouseDrag(const juce::MouseEvent& e) {
    if (dragKnob < 0) return;
    // Direct combined-knob write; stem-column routing of the old
    // editor is not reproduced on this artwork face.
    float nv=juce::jlimit(-5.0f,5.0f,dragStartVal+(dragStartY-e.position.y)*10.0f/(0.28f*(float)getHeight()));
    stemlatch::State ls{juce::jmax(0,(int)getParam("stemSolo")), getParam("muteBeat")>0.5f, getParam("muteWords")>0.5f};
    int col=stemlatch::knobColumn(ls);
    if(col==1){ setParam(vocalIds[dragKnob],nv); setParam(knobIds[dragKnob],nv); }
    else if(col==2){ setParam(beatIds[dragKnob],nv); }
    else { float d=nv-getParam(knobIds[dragKnob]); setParam(knobIds[dragKnob],nv);
           setParam(vocalIds[dragKnob],juce::jlimit(-5.0f,5.0f,getParam(vocalIds[dragKnob])+d));
           setParam(beatIds[dragKnob],juce::jlimit(-5.0f,5.0f,getParam(beatIds[dragKnob])+d)); }
    repaint();
}
void BadTakeRescueEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    for (int i = 0; i < 4; ++i)
        if (knobBounds(i).contains(e.position)) {
            stemlatch::State ls{juce::jmax(0,(int)getParam("stemSolo")), getParam("muteBeat")>0.5f, getParam("muteWords")>0.5f};
            int col=stemlatch::knobColumn(ls);
            setParam(col==1?vocalIds[i]:col==2?beatIds[i]:knobIds[i], 0.0f);
            if(col==1) setParam(knobIds[i], 0.0f);
        }
    repaint();
}
