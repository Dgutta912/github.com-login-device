#include "PluginEditor.h"
#include "FaceData.h"
using namespace juce;

struct KnobLook : LookAndFeel_V4 {
    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                           float start, float end, Slider&) override
    {
        auto b = Rectangle<float> ((float)x,(float)y,(float)w,(float)h).reduced (w*0.14f);
        auto c = b.getCentre(); float r = b.getWidth()/2;
        // small ticks, spaced from the circle (his spec)
        g.setColour (Colour (0xffe8e0d0));
        for (int i=0;i<=10;++i){ float a=start+(end-start)*i/10.0f;
            Point<float> p1(c.x+std::sin(a)*(r+3), c.y-std::cos(a)*(r+3));
            Point<float> p2(c.x+std::sin(a)*(r+7), c.y-std::cos(a)*(r+7));
            g.drawLine ({p1,p2}, 1.4f); }
        ColourGradient grad (Colour(0xff8a1010), c.x, c.y-r, Colour(0xff2a0505), c.x, c.y+r, false);
        g.setGradientFill (grad); g.fillEllipse (b);
        g.setColour (Colour (0xffd8c9a8)); g.drawEllipse (b, 1.2f);
        float a = start + (end-start)*pos;
        g.setColour (Colours::white);
        g.drawLine ({c, {c.x+std::sin(a)*r*0.60f, c.y-std::cos(a)*r*0.60f}}, 2.6f); // one clean straight pointer
    }
};
static KnobLook knobLook;
struct ClearLook : LookAndFeel_V4 {
    void drawButtonBackground (Graphics&, Button&, const Colour&, bool, bool) override {}
    void drawButtonText (Graphics&, TextButton&, bool, bool) override {}
};
static ClearLook clearLook;

// Invisible buttons seated on printed labels must draw NOTHING -
// the stock look draws outline boxes over his artwork (bench render).
struct GhostLook : LookAndFeel_V4 {
    void drawButtonBackground (Graphics&, Button&, const Colour&, bool, bool) override {}
    void drawButtonText (Graphics&, TextButton&, bool, bool) override {}
};
static GhostLook ghostLook;

Rectangle<float> VCrownEditor::frac (float x,float y,float w,float h) const
{ return { x*getWidth(), y*getHeight(), w*getWidth(), h*getHeight() }; }

VCrownEditor::VCrownEditor (VCrownProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    plate = ImageCache::getFromMemory (vcrownface::kFaceJpg, vcrownface::kFaceJpgSize);
    buildCrownSprites();
    struct Spec { const char* id; int page; };
    // page: 0 TUNE 1 CLEANUP 2 TONE 3 DYNAMICS 4 SPACE
    const Spec specs[] = {{"tuneAmount",0},{"retune",0},{"humanize",0},
        {"rumble",1},{"gate",1},{"deess",1},{"debox",1},
        {"low",2},{"mid",2},{"high",2},{"grit",2},{"air",2},
        {"comp",3},{"ride",3},{"punch",3},
        {"reverb",4},{"delay",4},{"width",4}};
    for (auto& s : specs)
    {
        auto k = std::make_unique<Knob>(); k->paramId = s.id; k->page = s.page;
        k->slider.setSliderStyle (Slider::RotaryVerticalDrag);
        k->slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        k->slider.setLookAndFeel (&knobLook);
        k->slider.setWantsKeyboardFocus (false);
        k->slider.onDragStart = [this]{ proc.pushUndo(); };
        k->att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, s.id, k->slider);
        addAndMakeVisible (k->slider);
        k->tag.setJustificationType (Justification::centred);
        k->tag.setColour (Label::textColourId, Colour (0xffffd9a0));
        k->tag.setInterceptsMouseClicks (false,false);
        addAndMakeVisible (k->tag);
        k->name.setText (vcrown::findParam (s.id)->label, dontSendNotification);
        k->name.setJustificationType (Justification::centred);
        k->name.setColour (Label::textColourId, Colour (0xfff0e6d2));
        k->name.setInterceptsMouseClicks (false,false);
        addAndMakeVisible (k->name);
        knobs.push_back (std::move (k));
    }
    const char* tabNames[5] = {"TUNE","CLEANUP","TONE","DYNAMICS","SPACE"};
    for (int i=0;i<5;++i){ tabs[(size_t)i].setButtonText (tabNames[i]);
        tabs[(size_t)i].setLookAndFeel (&ghostLook);
        tabs[(size_t)i].setWantsKeyboardFocus (false);
        tabs[(size_t)i].onClick = [this,i]{ setTab (i); };
        addAndMakeVisible (tabs[(size_t)i]); }
    auto topBtn = [this](TextButton& b, std::function<void()> fn){
        b.setLookAndFeel (&ghostLook);
        b.setWantsKeyboardFocus (false);
        b.onClick = fn; addAndMakeVisible (b); };
    topBtn (backBtn, [this]{ if (tabHistPos>0) setTab (tabHistory[(size_t)--tabHistPos], false); });
    topBtn (fwdBtn, [this]{ if (tabHistPos+1<(int)tabHistory.size()) setTab (tabHistory[(size_t)++tabHistPos], false); });
    topBtn (manualBtn, [this]{ proc.manualMode=!proc.manualMode;
        readback.setText (stateReadback(), dontSendNotification); repaint(); });
    topBtn (compareBtn, [this]{ proc.toggleCompare(); readback.setText (stateReadback(), dontSendNotification); repaint(); });
    topBtn (undoBtn, [this]{ proc.undo(); readback.setText (proc.lastReadback(), dontSendNotification); repaint(); });
    topBtn (redoBtn, [this]{ proc.redo(); readback.setText (proc.lastReadback(), dontSendNotification); repaint(); });
    topBtn (crownBtn, [this]{ proc.startLearn(); readback.setText ("", dontSendNotification); repaint(); });
    // TRACK/MIX: one tap. TRACK = hear tune while recording (4 ms),
    // MIX = clean tune after (24 ms). Pill drawn in paint(), label
    // always reads the current mode - no extra words.
    trackBtn.setLookAndFeel (&ghostLook);
    trackBtn.setWantsKeyboardFocus (false);
    trackBtn.onClick = [this]{ proc.pushUndo(); auto s=proc.snapshot();
        s["tracking"]=s["tracking"]>0.5?0:1; proc.applySnapshot(s); repaint(); };
    addAndMakeVisible (trackBtn);
    pageOnBtn.setWantsKeyboardFocus (false);
    pageOnBtn.setColour (TextButton::buttonColourId, Colour (0xcc3a0d0d));
    pageOnBtn.setColour (TextButton::textColourOffId, Colour (0xffffd9a0));
    pageOnBtn.onClick = [this]{
        static const char* ids[5]={"tuneOn","cleanupOn","toneOn","dynOn","spaceOn"};
        proc.pushUndo(); auto s=proc.snapshot(); auto id=ids[proc.currentTab];
        s[id]=s[id]>0.5?0:1; proc.applySnapshot(s); repaint(); };
    addAndMakeVisible (pageOnBtn);
    keyBtn.setWantsKeyboardFocus (false);
    keyBtn.setColour (TextButton::buttonColourId, Colour (0xcc3a0d0d));
    keyBtn.setColour (TextButton::textColourOffId, Colour (0xffffd9a0));
    keyBtn.onClick = [this]{ proc.pushUndo(); auto s=proc.snapshot(); s["key"]=((int)s["key"]+1)%12; proc.applySnapshot(s); };
    addAndMakeVisible (keyBtn);
    scaleBtn.setWantsKeyboardFocus (false);
    scaleBtn.setColour (TextButton::buttonColourId, Colour (0xcc3a0d0d));
    scaleBtn.setColour (TextButton::textColourOffId, Colour (0xffffd9a0));
    scaleBtn.onClick = [this]{ proc.pushUndo(); auto s=proc.snapshot(); s["scale"]=((int)s["scale"]+1)%3; proc.applySnapshot(s); };
    addAndMakeVisible (scaleBtn);

    command.setWantsKeyboardFocus (true);
    command.setMouseClickGrabsKeyboardFocus (true);
    command.setMultiLine (false); command.setReturnKeyStartsNewLine (false);
    command.setColour (TextEditor::backgroundColourId, Colour (0x99120808));
    command.setColour (TextEditor::textColourId, Colour (0xffffe2b0));
    command.setColour (TextEditor::outlineColourId, Colour (0xffc98a3a));
    command.setTextToShowWhenEmpty ("", Colour (0xffc9a86a));
    command.onReturnKey = [this]{
        auto line = command.getText(); if (line.trim().isEmpty()) return;
        readback.setText (proc.executeCommand (line), dontSendNotification);
        command.clear(); repaint(); };
    addAndMakeVisible (command);
    readback.setJustificationType (Justification::centred);
    readback.setColour (Label::textColourId, Colour (0xffffd9a0));
    readback.setText (proc.lastReadback(), dontSendNotification);
    addAndMakeVisible (readback);

    setResizable (true, true);    if (auto* c = getConstrainer()) { c->setFixedAspectRatio (820.0/719.0);
        c->setSizeLimits (600, 526, 1040, 912); }
    setSize (730, 640); // auto-size on open: whole face + LUNA header + dock fit 1280x800 (820x719 cut the bottom off in his LUNA)
    setTab (proc.currentTab);
    startTimerHz (20); // meters/lane at 20 Hz; full-face 30 Hz repaint was cooking his 2017 Air
}
VCrownEditor::~VCrownEditor() { for (auto& k: knobs) k->slider.setLookAndFeel (nullptr); }

void VCrownEditor::setTab (int t, bool record)
{
    proc.currentTab = t;
    if (record) { tabHistory.erase (tabHistory.begin()+tabHistPos+1, tabHistory.end());
        tabHistory.push_back (t); tabHistPos = (int)tabHistory.size()-1; }
    layoutKnobs(); repaint();
}

void VCrownEditor::resized() { layoutKnobs(); }

void VCrownEditor::layoutKnobs()
{
    float W=(float)getWidth(), H=(float)getHeight();
    auto place = [&](Component& c, Rectangle<float> r){ c.setBounds (r.toNearestInt()); };
    place (backBtn, frac(.075f,.076f,.037f,.044f)); place (fwdBtn, frac(.119f,.076f,.038f,.044f));
    place (manualBtn, frac(.169f,.076f,.089f,.044f)); place (compareBtn, frac(.268f,.076f,.097f,.044f));
    place (undoBtn, frac(.375f,.076f,.072f,.044f)); place (redoBtn, frac(.457f,.076f,.066f,.044f));
    place (trackBtn, trackRect());
    trackBtn.setButtonText (proc.trackingMode() ? "TRACK" : "MIX");
    place (crownBtn, crownRect());
    for (int i=0;i<5;++i) place (tabs[(size_t)i], tabRect (i));
    place (command, frac(.302f,.556f,.404f,.050f));
    place (readback, frac(.210f,.612f,.580f,.034f));
    readback.setFont (Font (jmax (10.0f, H*0.019f), Font::bold));
    command.setFont (Font (jmax (11.0f, H*0.022f), Font::bold));
    place (pageOnBtn, proc.currentTab==2 ? frac(.855f,.776f,.062f,.038f) : frac(.085f,.776f,.062f,.038f)); pageOnBtn.setButtonText ("ON");
    place (keyBtn, frac(.720f,.800f,.115f,.045f));
    place (scaleBtn, frac(.720f,.852f,.115f,.045f));
keyBtn.setVisible (proc.currentTab==0); scaleBtn.setVisible (proc.currentTab==0);
    for (auto& k : knobs) // value tags never blank on first paint
    {
        auto* p = vcrown::findParam (k->paramId.toStdString());
        k->tag.setText (String (vcrown::fmtVal (*p, proc.snapshot()[k->paramId.toStdString()])).replace (" dB","").replace (" Hz",""),
                        dontSendNotification);
    }
    { auto s=proc.snapshot();
      keyBtn.setButtonText (String (vcrown::fmtVal (*vcrown::findParam("key"), s["key"])));
      scaleBtn.setButtonText (String (vcrown::fmtVal (*vcrown::findParam("scale"), s["scale"])).toUpperCase()); }

    // knob seats: TONE exactly on his printed knobs; other pages same row rhythm
    const float toneX[5]={.120f,.238f,.352f,.775f,.889f};
    int idxInPage[5]={0,0,0,0,0};
    for (auto& k : knobs)
    {
        bool vis = k->page == proc.currentTab;
        k->slider.setVisible (vis); k->tag.setVisible (vis);
        k->name.setVisible (vis && k->page != 2); // TONE names are printed in his art
        if (!vis) continue;
        int idx = idxInPage[k->page]++;
        float cx, cy = .863f, d = .105f;
        if (k->page==2) { cx = toneX[idx]; cy = .876f; d = .098f; }
        else { int count = k->page==1?4:3; cx = .20f + idx*(.60f/jmax(1,count-1)); if(k->page==0) cx=.22f+idx*.22f; }
        auto kb = Rectangle<float> ((cx-d/2)*W, (cy-d*W/H/2)*H, d*W, d*W);
        place (k->slider, kb);
        place (k->tag, {kb.getX(), kb.getCentreY()+kb.getHeight()*0.16f, kb.getWidth(), H*0.028f});
        k->tag.setFont (Font (jmax (9.0f,H*0.017f), Font::bold));
        place (k->name, {kb.getX()-10, kb.getBottom()+2, kb.getWidth()+20, H*0.030f});
k->name.setFont (Font (jmax (10.0f,H*0.020f), Font::bold));
        auto tv = String (vcrown::fmtVal (*vcrown::findParam (k->paramId.toStdString()), proc.snapshot()[k->paramId.toStdString()]));
        k->tag.setText (tv.replace (" dB","").replace (" Hz",""), dontSendNotification);
    }
}

void VCrownEditor::timerCallback()
{
    ++flash;
    if (proc.servicePending()) readback.setText (proc.lastReadback(), dontSendNotification);
    snapCache = proc.snapshot(); snapValid = true; // ONE snapshot per tick
    for (auto& k : knobs) if (k->slider.isVisible())
    {
        auto* p = vcrown::findParam (k->paramId.toStdString());
        k->tag.setText (String (vcrown::fmtVal (*p, snapCache[k->paramId.toStdString()])).replace (" dB","").replace (" Hz",""), dontSendNotification);
    }
    static const char* ids[5]={"tuneOn","cleanupOn","toneOn","dynOn","spaceOn"};
    pageOnBtn.setButtonText (snapCache[ids[proc.currentTab]]>0.5 ? "ON" : "OFF");
    bool trk = snapCache["tracking"] > 0.5;
    if (trk != trackShown) { trackShown = trk;
        trackBtn.setButtonText (trk ? "TRACK" : "MIX");
        repaint (trackRect().toNearestInt().expanded (2)); }
    keyBtn.setButtonText (String (vcrown::fmtVal (*vcrown::findParam("key"), snapCache["key"])));
    scaleBtn.setButtonText (String (vcrown::fmtVal (*vcrown::findParam("scale"), snapCache["scale"])).toUpperCase());
    // dirty rects only - never repaint the whole plate on a timer
    // (30 Hz full-face repaint + per-knob snapshots = DAW acting up
    // on his 2017 Air). JUCE clips paint() to these regions.
    repaint (laneRect().toNearestInt().expanded (2));
    repaint (frac (.065f,.155f,.085f,.515f).toNearestInt());
    repaint (frac (.835f,.155f,.085f,.515f).toNearestInt());
    if (proc.isLearning()) repaint (crownRect().toNearestInt().expanded (2));
    if (proc.currentTab == 2) repaint (frac (.400f,.774f,.300f,.130f).toNearestInt());
}

bool VCrownEditor::focusCommand()
{
    command.grabKeyboardFocus();
    return command.hasKeyboardFocus (true);
}

void VCrownEditor::mouseDown (const MouseEvent& e)
{
    // clicking in or around the printed command strip must land typing
    // in the bar, even if the click misses the editor by a few px
    if (frac (.235f,.540f,.530f,.108f).contains (e.position)) focusCommand();
}

void VCrownEditor::drawLadder (Graphics& g, Rectangle<float> r, float db) const
{
    g.setColour (Colour (0xf0080808));
    g.fillRoundedRectangle (Rectangle<float>(r.getX()+r.getWidth()*0.02f,r.getY(),r.getWidth()*0.22f,r.getHeight()), 4);
    g.fillRoundedRectangle (Rectangle<float>(r.getX()+r.getWidth()*0.76f,r.getY(),r.getWidth()*0.22f,r.getHeight()), 4);
    const int segs = 24;
    for (int i=0;i<segs;++i)
    {
        float segDb = 3.0f - i*(51.0f/(segs-1));
        Colour c = segDb>0?Colour(0xffff2a1a):segDb>-9?Colour(0xffffb02a):Colour(0xff37e05a);
        g.setColour (db>=segDb ? c : c.withAlpha (0.13f));
        for (float xo : {0.055f, 0.795f})
            g.fillRoundedRectangle (Rectangle<float> (r.getX()+r.getWidth()*xo,
                r.getY()+r.getHeight()*i/segs, r.getWidth()*0.15f, r.getHeight()/segs*0.62f), 1.5f);
    }
}

void VCrownEditor::drawEqCurve (Graphics& g, Rectangle<float> r)
{
    auto s = snapValid ? snapCache : proc.snapshot();
    g.setColour (Colour (0xee120606)); g.fillRoundedRectangle (r, 6);
    g.setColour (Colour (0x44ff4040));
    for (int i=1;i<6;++i) g.drawHorizontalLine ((int)(r.getY()+r.getHeight()*i/6), r.getX(), r.getRight());
    for (int i=1;i<8;++i) g.drawVerticalLine ((int)(r.getX()+r.getWidth()*i/8), r.getY(), r.getBottom());
    auto respDb = [&](double f){
        auto shelf=[&](double fc,double db,bool hi){ double x=std::log2(f/fc); double t=1/(1+std::exp(-(hi?x:-x)*2.2)); return db*t; };
        double bell = s["mid"]*std::exp(-std::pow(std::log2(f/1000.0),2)*1.4);
        return shelf(150,s["low"],false)+bell+shelf(8000,s["high"],true)+shelf(11000,s["air"]*0.8,true);
    };
    Path curve, fill;
    for (int i=0;i<=80;++i){ double f=20*std::pow(1000.0,i/80.0); float x=r.getX()+r.getWidth()*i/80.0f;
        float y=r.getCentreY()-(float)(respDb(f)/12.0)*r.getHeight()*0.48f;
        if(i==0){curve.startNewSubPath(x,y); fill.startNewSubPath(x,r.getBottom()); fill.lineTo(x,y);}
        else {curve.lineTo(x,y); fill.lineTo(x,y);} }
    fill.lineTo (r.getRight(), r.getBottom()); fill.closeSubPath();
    g.setColour (Colour (0x33ff2020)); g.fillPath (fill);
    g.setColour (Colour (0xffff5040)); g.strokePath (curve, PathStrokeType (2.2f));
}

void VCrownEditor::drawScreen (Graphics& g)
{
    auto scr = laneRect(); // contained: bottom .525, command cover starts .540 - grid never crosses the bar (his LUNA photos)
    Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (scr.toNearestInt());
    // pitch lane: amber detected, red corrected, gap = correction applied
    bool showLane = proc.currentTab==0 || proc.detConf.load()>=0.8f;
    if (showLane)
    {
        g.setColour (Colour (0x99100808)); g.fillRoundedRectangle (scr, 10);
        int w = proc.traceWrite.load();
        // note range from recent voiced frames
        float lo=1e9,hi=-1e9;
        for (int i=0;i<VCrownProcessor::kTraceSize;++i){ auto& f=proc.trace[(size_t)i];
            if(f.detMidi>0){ lo=jmin(lo,f.detMidi); hi=jmax(hi,f.detMidi);} }
        if (hi<lo){ lo=55; hi=67; }
        lo=std::floor(lo)-1; hi=std::ceil(hi)+1; if(hi-lo<7){hi=lo+7;}
        // grid lines only - no note-name callouts (his order)
        for (int note=(int)lo; note<=(int)hi; ++note)
        {
            float y=scr.getBottom()- (note-lo)/(hi-lo)*scr.getHeight();
            bool inScale = vcrown::pitchClassInScale (((note%12)+12)%12,(int)(snapValid?snapCache:proc.snapshot())["key"],(int)(snapValid?snapCache:proc.snapshot())["scale"]);
            g.setColour (inScale?Colour(0x66ffcf8a):Colour(0x22ffffff));
            g.drawHorizontalLine ((int)y, scr.getX()+6, scr.getRight()-6);
        }
        auto plot=[&](bool corrected, Colour c){
            Path path; bool pen=false;
            for (int i=0;i<VCrownProcessor::kTraceSize;++i)
            { auto& f=proc.trace[(size_t)((w+i)%VCrownProcessor::kTraceSize)];
              float m=corrected?f.corrMidi:f.detMidi;
              float x=scr.getX()+10+(scr.getWidth()-20)*i/(VCrownProcessor::kTraceSize-1);
              if(m<=0){pen=false;continue;}
              float y=scr.getBottom()-(m-lo)/(hi-lo)*scr.getHeight();
              if(!pen){path.startNewSubPath(x,y);pen=true;} else path.lineTo(x,y); }
            g.setColour(c); g.strokePath(path,PathStrokeType(2.0f)); };
        plot (false, Colour (0xffffb02a)); // detected amber
        plot (true, Colour (0xffff2a2a));  // corrected red
        // big readout: truth only
        g.setColour (Colour (0xffffe2b0)); g.setFont (Font (jmax(13.0f,getHeight()*0.026f),Font::bold));
        String txt;
        if (proc.detConf.load()>=0.8f && proc.detHz.load()>0)
        { double m=vcrown::hzToMidi(proc.detHz.load()); int nearest=(int)std::lround(m);
          int cents=(int)std::lround((m-nearest)*100);
          txt=String(vcrown::noteName(nearest))+"  "+(cents>=0?"+":"")+String(cents); }
        else txt="";
        g.drawText (txt, Rectangle<float>(scr.getX()+10,scr.getY()+4,scr.getWidth()-20,getHeight()*0.04f), Justification::centredLeft);
    }
    // other pages: no helper words on screen (his order)
    // rings pulse on real input level (inside the lane clip)
    float lvl = jlimit (0.0f,1.0f,(proc.inPeakDb.load()+48)/51.0f);
    if (lvl>0.02f){ g.setColour (Colour(0xffff4020).withAlpha(0.10f+0.25f*lvl));
        auto c=scr.getCentre(); float r=scr.getHeight()*(0.30f+0.25f*lvl);
        g.drawEllipse (Rectangle<float>(c.x-r,c.y-r*0.7f,r*2,r*1.4f),2.0f); }
}

void VCrownEditor::paint (Graphics& g)
{
    g.fillAll (Colours::black);
    if (plate.isValid()) g.drawImage (plate, getLocalBounds().toFloat());
    // cover the printed command bar so its text never ghosts behind the
    // live editor/readback (bench render defect)
    g.setColour (Colour (0xff0d0606));
    g.fillRoundedRectangle (frac (.235f,.540f,.530f,.108f), 8);
    // non-TONE pages: proposed rack panel covering printed TONE page (approval renders)
    if (proc.currentTab != 2)
    {
        auto panel = panelRect(); // top .764: below printed tabs (.706-.758), never covers them
        ColourGradient grad (Colour(0xff2b2b2e), panel.getX(), panel.getY(), Colour(0xff141416), panel.getX(), panel.getBottom(), false);
        g.setGradientFill (grad); g.fillRoundedRectangle (panel, 8);
        g.setColour (Colour (0xff8a2020)); g.drawRoundedRectangle (panel, 8, 1.5f);
        // no page title / sub-labels: tab + knob names say it
    }
    else drawEqCurve (g, frac (.403f,.777f,.294f,.124f));
    drawScreen (g);
    drawLadder (g, frac (.071f,.163f,.070f,.498f), proc.inPeakDb.load());
    drawLadder (g, frac (.841f,.163f,.071f,.498f), proc.outPeakDb.load());
    // tab state wash (printed names stay visible)
    if (proc.currentTab != 2)
    { g.setColour (Colour(0x99101010)); g.fillRoundedRectangle (tabRect (2),5); }
    for (int i=0;i<5;++i) if (i==proc.currentTab)
    { g.setColour (Colour(0x55ff2a2a)); g.fillRoundedRectangle (tabRect (i),5); }
    // top button states
    auto wash=[&](Rectangle<float> r, Colour c){ g.setColour(c); g.fillRoundedRectangle(r,4); };
    if (proc.manualMode) wash (frac(.169f,.076f,.089f,.044f), Colour(0x66ff2a2a));
    if (proc.compareSide()) wash (frac(.268f,.076f,.097f,.044f), Colour(0x55ff2a2a)); // lit only on B - A reads unlit, truth
    if (!proc.canUndo()) wash (frac(.375f,.076f,.072f,.044f), Colour(0x88000000));
    if (!proc.canRedo()) wash (frac(.457f,.076f,.066f,.044f), Colour(0x88000000));
    // TRACK/MIX pill, styled as the printed top-row buttons:
    // TRACK lit red (recording), MIX plain dark. Label = current mode.
    {
        auto r = trackRect();
        bool trk = proc.trackingMode();
        ColourGradient grad (trk ? Colour(0xff8a1010) : Colour(0xff2e2e30), r.getX(), r.getY(),
                             trk ? Colour(0xff4a0808) : Colour(0xff171719), r.getX(), r.getBottom(), false);
        g.setGradientFill (grad); g.fillRoundedRectangle (r, 5);
        g.setColour (Colour (0xff55504a)); g.drawRoundedRectangle (r, 5, 1.0f);
        g.setColour (trk ? Colour (0xffffe2b0) : Colour (0xffd8c9a8));
        g.setFont (Font (jmax (10.0f, getHeight()*0.020f), Font::bold));
        g.drawText (trk ? "TRACK" : "MIX", r, Justification::centred);
    }
    // crown LEARN state: the crown artwork itself - gold idle (plate),
    // gold flash learning, red/black learned. NO box/square ever
    // (black square with red outline was the LUNA failure).
    if (proc.isLearning()) { if ((flash/8)%2==0 && crownGold.isValid())
        g.drawImage (crownGold, crownRect()); }
    else if (proc.isLearned() && crownRedBlack.isValid())
        g.drawImage (crownRedBlack, crownRect());
}

String VCrownEditor::stateReadback() const
{
    String out;
    if (proc.manualMode) out = "MANUAL";
    if (proc.compareSide()) out += (out.isEmpty() ? "B" : "  |  B");
    return out;
}

void VCrownEditor::buildCrownSprites()
{
    if (! plate.isValid()) return;
    auto r = Rectangle<float> (.840f*plate.getWidth(), .022f*plate.getHeight(),
                               .086f*plate.getWidth(), .098f*plate.getHeight()).toNearestInt();
    auto crop = plate.getClippedImage (r);
    crownGold = Image (Image::ARGB, crop.getWidth(), crop.getHeight(), true);
    crownRedBlack = Image (Image::ARGB, crop.getWidth(), crop.getHeight(), true);
    Image::BitmapData src (crop, Image::BitmapData::readOnly);
    Image::BitmapData gold (crownGold, Image::BitmapData::writeOnly);
    Image::BitmapData rb (crownRedBlack, Image::BitmapData::writeOnly);
    for (int y = 0; y < crop.getHeight(); ++y)
        for (int x = 0; x < crop.getWidth(); ++x)
        {
            auto px = src.getPixelColour (x, y);
            float lum = (px.getRed() + px.getGreen() + px.getBlue()) / 3.0f;
            // key off the dark panel (~lum 30): crown metal/jewels are bright
            float a = jlimit (0.0f, 1.0f, (lum - 50.0f) / 42.0f);
            if (a <= 0.0f) continue;
            auto gcol = Colour::fromFloatRGBA (jmin (1.0f, lum/255.0f*1.70f),
                                               jmin (1.0f, lum/255.0f*1.10f),
                                               lum/255.0f*0.25f, jmin (1.0f, a*1.5f));
            gold.setPixelColour (x, y, gcol);
            auto rcol = Colour::fromFloatRGBA (jmin (1.0f, lum/255.0f*1.45f),
                                               lum/255.0f*0.10f,
                                               lum/255.0f*0.10f, a);
            rb.setPixelColour (x, y, rcol);
        }
}
