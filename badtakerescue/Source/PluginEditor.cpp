#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
#include "StemLatch.h"
// Gutta exact picture (shared_image_2_tfxw.jpg, byte-identical file).
// HIS PIXELS ONLY: no drawn lines/boxes/knobs over his art.
//  - knob pointers: his pictured red pointers extracted, rotated
//  - clean face: baked pointers/numbers/preset/status erased with
//    his own neighbouring pixels (sector edge-blend kills remnant)
//  - lit boxes: his pixels brightened inside his pictured boxes
//  - waveforms/meters: his pictured waveform/meter pixels, clipped
//    and scrolled/revealed by live level
//  - only live text (numbers/preset/status) in his spots/colours
// Opens ZERO: A red lit, all numbers 0.0, pointers up lined at 0.
static const char* knobIds[4] = {"clean", "debox", "clear", "level"};
static const char* vocalIds[4] = {"vocalClean","vocalDebox","vocalClear","vocalLevel"};
static const char* beatIds[4] = {"beatClean","beatDebox","beatClear","beatLevel"};
static const float knobCx[4] = {255.5f, 485.5f, 793.0f, 1023.5f};
static constexpr float knobCy = 287.0f;
static const float bakedVal[4] = {1.3f, 2.4f, 0.9f, 0.5f};
static const float bakedAng[4] = {40.19f, 72.9f, 28.11f, 10.31f};
namespace {
juce::Colour gold() { return juce::Colour(0xffd8b878); }
float angDiff(float a, float b) {
    float d = std::fmod(a - b + 540.0f, 360.0f) - 180.0f; return d;
}
juce::Image variantOf(const juce::Image& src, int mode) { //0 green 1 red 2 dim
    juce::Image out = src; out.duplicateIfShared();
    juce::Image::BitmapData bd(out, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < bd.height; ++y) {
        for (int x = 0; x < bd.width; ++x) {
            auto p = bd.getPixelColour(x, y);
            float r = p.getRed(), g = p.getGreen(), b = p.getBlue();
            if (mode == 0) { r = juce::jmin(255.0f, r*1.1f+14); g = juce::jmin(255.0f, g*1.9f+52); b = juce::jmin(255.0f, b*1.1f+14); }
            else if (mode == 1) { r = juce::jmin(255.0f, r*1.9f+52); g = juce::jmin(255.0f, g*0.75f+6); b = juce::jmin(255.0f, b*0.75f+6); }
            else { r *= 0.42f; g *= 0.42f; b *= 0.42f; }
            bd.setPixelColour(x, y, juce::Colour((juce::uint8)r, (juce::uint8)g, (juce::uint8)b));
        }
    }
    return out;
}
void patchRect(juce::Image& img, const juce::Image& orig,
               int x0, int y0, int x1, int y1) {
    for (int y = y0; y < y1; ++y) {
        auto l = orig.getPixelAt(juce::jmax(0, x0-3), y);
        auto r = orig.getPixelAt(juce::jmin(orig.getWidth()-1, x1+2), y);
        for (int x = x0; x < x1; ++x) {
            float t = (float)(x - x0 + 3) / (float)((x1 - x0) + 5);
            img.setPixelAt(x, y, l.interpolatedWith(r, t));
        }
    }
}
} // namespace
BadTakeRescueEditor::BadTakeRescueEditor(BadTakeRescueProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    face = juce::ImageCache::getFromMemory(BinaryData::facecanonicalgutta_jpg,
                                           BinaryData::facecanonicalgutta_jpgSize)
               .convertedToFormat(juce::Image::ARGB);
    if (!face.isValid() || face.getWidth() != 1280 || face.getHeight() != 793)
        face = juce::Image(juce::Image::ARGB, 1280, 793, true); // BinaryData guard: never crash host
    greenFace = variantOf(face, 0);
    redFace = variantOf(face, 1);
    dimFace = variantOf(face, 2);
    cleanFace = face; cleanFace.duplicateIfShared();
    // erase baked pointers: sector filled by blending his knob pixels
    // at both sector edges, same radius (remnant dot killed, r>=2)
    for (int i = 0; i < 4; ++i) {
        const float cx = knobCx[i], cy = knobCy, actual = bakedAng[i];
        for (int y = (int)cy - 72; y < (int)cy + 72; ++y)
            for (int x = (int)cx - 72; x < (int)cx + 72; ++x) {
                float dx = x - cx, dy = y - cy;
                float r = std::sqrt(dx*dx + dy*dy);
                if (r < 2.0f || r >= 70.0f) continue;
                float ang = juce::radiansToDegrees(std::atan2(dx, -dy));
                if (std::abs(angDiff(ang, actual)) >= 30.0f) continue;
                float off = r < 38.0f ? 52.0f : 34.0f;
                auto sample = [&](float deg) {
                    float a = juce::degreesToRadians(deg);
                    return face.getPixelAt(
                        juce::jlimit(0, face.getWidth()-1, (int)std::round(cx + r*std::sin(a))),
                        juce::jlimit(0, face.getHeight()-1, (int)std::round(cy - r*std::cos(a))));
                };
                float t = juce::jlimit(0.0f, 1.0f, (angDiff(ang, actual) + off) / (2.0f*off));
                cleanFace.setPixelAt(x, y, sample(actual-off).interpolatedWith(sample(actual+off), t));
            }
        // his pointer sprite: only his red pointer pixels
        pointerImg[i] = juce::Image(juce::Image::ARGB, 160, 160, true);
        for (int y = 0; y < 160; ++y)
            for (int x = 0; x < 160; ++x) {
                int fx = (int)cx - 80 + x, fy = (int)cy - 80 + y;
                float dx = fx - cx, dy = fy - cy;
                float r = std::sqrt(dx*dx + dy*dy);
                float ang = juce::radiansToDegrees(std::atan2(dx, -dy));
                auto c = face.getPixelAt(fx, fy);
                if (r > 7.0f && r < 62.0f && std::abs(angDiff(ang, bakedAng[i])) < 16.0f
                    && c.getRed() > 85 && (int)c.getRed() - (int)c.getGreen() > 38)
                    pointerImg[i].setPixelAt(x, y, c);
            }
        patchRect(cleanFace, face, (int)knobCx[i]-30, 418, (int)knobCx[i]+30, 443);
    }
    patchRect(cleanFace, face, 232, 128, 586, 154);   // preset words
    patchRect(cleanFace, face, 1008, 172, 1246, 192); // status words
    for (int w = 0; w < 2; ++w) {
        auto r = juce::Rectangle<int>(w ? 652 : 102, 530, 526, 140);
        waveImg[w] = face.getClippedImage(r);
        patchRect(cleanFace, face, r.getX()+6, r.getY()+6, r.getRight()-6, r.getBottom()-6);
        auto mr = juce::Rectangle<int>(w ? 1202 : 58, 530, 20, 140);
        meterImg[w] = face.getClippedImage(mr);
        patchRect(cleanFace, face, mr.getX()+2, mr.getY()+2, mr.getRight()-2, mr.getBottom()-2);
    }
    setOpaque(true);
    setResizable(true, true);
    setResizeLimits(768, 476, 1280, 793);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(1280.0 / 793.0);
    setSize(1024, 634);
    lastSig = displaySignature();
    startTimerHz(15); // GLITCH FIX: repaint 15Hz, audio first on his Air
}
juce::String BadTakeRescueEditor::displaySignature() const {
    juce::String s;
    for (auto* id : knobIds) s << juce::String(getParam(id), 2) << '|';
    for (auto* id : vocalIds) s << juce::String(getParam(id), 2) << '|';
    for (auto* id : beatIds) s << juce::String(getParam(id), 2) << '|';
    s << (int)getParam("preset") << '|' << (int)getParam("sideB") << '|'
      << proc.learnState.load() << '|'
      << juce::String(proc.learnProgress.load(), 2) << '|'
      << juce::String(proc.stemProgressUi.load(), 2) << '|'
      << proc.stemStateUi.load() << '|' << getParam("stemSolo") << '|'
      << getParam("muteBeat") << '|' << getParam("muteWords") << '|'
      << proc.stemEtaUi.load() << '|' << pressed << '|'
      << juce::String(proc.getSampleRate(), 0) << '|'
      << (proc.wavePos.load() / 4) << '|'
      << juce::String(proc.inLevel.load(), 1) << '|'
      << juce::String(proc.outLevel.load(), 1);
    return s;
}
void BadTakeRescueEditor::timerCallback() {
    ++timerTicks;
    auto sig = displaySignature();
    if (sig != lastSig) { lastSig = sig; ++repaintReqs; repaint(); }
}
void BadTakeRescueEditor::paint(juce::Graphics& g) {
    const float sx = (float)getWidth() / 1280.0f;
    const float sy = (float)getHeight() / 793.0f;
    g.drawImage(cleanFace, getLocalBounds().toFloat());
    auto font = [&](float px, bool bold) {
        return juce::Font(juce::FontOptions(px * sx)
                              .withStyle(bold ? "Bold" : "Regular"));
    };
    // his pixels brightened/dimmed inside his pictured box only
    auto clipBox = [&](const juce::Image& img, float x, float y, float w, float h,
                       float alpha = 1.0f) {
        auto r = dr(x + 2, y + 2, w - 4, h - 4);
        juce::Path clip; clip.addRoundedRectangle(r, 7.0f * sx);
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(clip);
        g.setOpacity(alpha);
        g.drawImage(img, getLocalBounds().toFloat());
        g.setOpacity(1.0f);
    };
    stemlatch::State ls{juce::jmax(0,(int)getParam("stemSolo")),
                        getParam("muteBeat")>0.5f, getParam("muteWords")>0.5f};
    const bool sideB = getParam("sideB") > 0.5f;
    // A red lit at zero/original, B his orange lit when rescued
    clipBox(sideB ? dimFace : redFace, 652, 116, 84, 48);
    clipBox(sideB ? redFace : dimFace, 742, 116, 84, 48);
    if (pressed == 12) clipBox(redFace, 837, 116, 94, 48);
    // stem boxes pictured: off = his art exact, lit = his pixels lit
    {
        const float xs[3] = {950.0f, 1043.0f, 1136.0f};
        for (int i = 0; i < 6; ++i) {
            bool on = i==0 ? stemlatch::vocalOn(ls)
                    : i==1 ? stemlatch::beatOn(ls)
                           : stemlatch::subOn(ls, i);
            if (on || pressed == 20 + i)
                clipBox(i==0 ? greenFace : redFace,
                        xs[i%3], i<3 ? 113.0f : 143.0f, 86, 26);
        }
        if (stemlatch::beatOn(ls) || pressed == 10) clipBox(redFace, 40, 474, 82, 32);
        if (stemlatch::vocalOn(ls) || pressed == 11) clipBox(greenFace, 1158, 474, 82, 32);
    }
    // LEARN lifesaver: his pixels lit, no ring drawn over
    {
        const int lst = proc.learnState.load();
        if (lst == 1 || lst == 2 || pressed == 4) {
            auto c = dr(640, 418, 0, 0).getTopLeft();
            juce::Path clip;
            clip.addEllipse(c.x - 62*sx, c.y - 62*sy, 124*sx, 124*sy);
            juce::Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(clip);
            g.setOpacity(lst == 2 ? 0.55f
                         : 0.3f + 0.7f * juce::jlimit(0.0f, 1.0f, proc.learnProgress.load()));
            g.drawImage(lst == 2 ? greenFace : redFace, getLocalBounds().toFloat());
            g.setOpacity(1.0f);
        }
    }
    // his pointers rotated + live numbers in his spots
    const int col = stemlatch::knobColumn(ls);
    for (int i = 0; i < 4; ++i) {
        const float v = juce::jlimit(-5.0f, 5.0f,
            getParam(col==1 ? vocalIds[i] : col==2 ? beatIds[i] : knobIds[i]));
        const float ang = juce::degreesToRadians(v * 27.0f - bakedAng[i]);
        auto t = juce::AffineTransform::translation(knobCx[i]-80.0f, knobCy-80.0f)
                     .followedBy(juce::AffineTransform::rotation(ang, knobCx[i], knobCy))
                     .followedBy(juce::AffineTransform::scale(sx, sy));
        g.drawImageTransformed(pointerImg[i], t);
        auto nr = dr(knobCx[i] - 40, 414, 80, 26);
        g.setColour(juce::Colour(0xffe8342c)); g.setFont(font(19, true));
        g.drawText(v == 0.0f ? "0.0" : (v > 0.0f ? "+" : "") + juce::String(v, 1),
                   nr, juce::Justification::centred, false);
    }
    // preset + status words in his spots
    g.setColour(gold()); g.setFont(font(25, true));
    g.drawText(BadTakeRescueProcessor::presetNames((int)getParam("preset")),
               dr(216, 116, 386, 48), juce::Justification::centred, false);
    {
        const int lst = proc.learnState.load();
        const int ss = proc.stemStateUi.load();
        juce::String status = lst == 1 ? "LEARNING " + juce::String(
                                          juce::roundToInt(proc.learnProgress.load() * 100.0f)) + "%"
                              : lst == 2 ? "LEARNED" : "READY";
        if (ss == 1 || ss == 4 || ss == 5)
            status = "STEMS " + juce::String(juce::roundToInt(proc.stemProgressUi.load()*100.0f)) + "%"
                   + (proc.stemEtaUi.load() >= 0 ? " ~" + juce::String(proc.stemEtaUi.load()) + "s" : "");
        else if (ss == 2) status = "STEMS READY";
        const double sr = proc.getSampleRate();
        g.setFont(font(16, false));
        g.drawText((sr > 0 ? juce::String(sr / 1000.0, 1) + " kHz  " : juce::String()) + status,
                   dr(1008, 170, 232, 24), juce::Justification::centredRight, false);
    }
    // his waveform pixels scrolled/clipped in his boxes + his meters
    for (int w = 0; w < 2; ++w) {
        auto r = dr(w ? 652 : 102, 530, 526, 140);
        const auto& wave = w ? proc.waveOut : proc.waveIn;
        float peak = 0.0f;
        for (int i = 0; i < 160; ++i)
            peak = juce::jmax(peak, wave[(size_t)i].load());
        const float vscale = juce::jlimit(0.18f, 1.0f, 0.25f + peak);
        const float scroll = (float)(proc.wavePos.load() % 160) / 160.0f * r.getWidth();
        juce::Graphics::ScopedSaveState save(g);
        juce::Path clip; clip.addRoundedRectangle(r.reduced(5*sx, 5*sy), 9.0f*sx);
        g.reduceClipRegion(clip);
        for (int k = -1; k < 2; ++k) {
            auto dest = juce::Rectangle<float>(
                r.getX() + k * r.getWidth() - scroll,
                r.getCentreY() - r.getHeight()*vscale/2.0f,
                r.getWidth(), r.getHeight()*vscale);
            g.drawImage(waveImg[w], dest);
        }
    }
    for (int m = 0; m < 2; ++m) {
        auto r = dr(m ? 1202 : 58, 530, 20, 140);
        const float lv = juce::jlimit(0.0f, 1.0f,
                                       m ? proc.outLevel.load() : proc.inLevel.load());
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(r.withTop(r.getBottom() - r.getHeight() * lv).toNearestInt());
        g.drawImage(meterImg[m], r);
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
