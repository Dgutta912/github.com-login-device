#include "PluginEditor.h"
#include "FaceImage.h"
#include "KitchenFont.h"
#include <cmath>
// Knobs in his picture (1344x756): TONE PUNCH WIDTH CLIP PUSH + TASTE
// TASTE (Gutta 2026-12-12): his space knob right by PUSH, starts ZERO,
// LEARN never touches it, only he turns it. He is the taste tester.
static const float knobX[6] = {181,377,574,770,967,1150};
static const char* knobId[6] = {"tone","punch","width","clip","push","taste"};
static const char* knobName[6] = {"TONE","PUNCH","WIDTH","CLIP","PUSH","TASTE"};
static const char* knobMuteId[6] = {"muteTone","mutePunch","muteWidth","muteClip","mutePush","muteTaste"};
static float knobNorm (FinalBossProcessor& p,int i){
    float v=p.apvts.getRawParameterValue(knobId[i])->load();
    if(i==0||i==5) return (v+5)/10.0f; if(i==2) return v/200.0f; if(i==3) return v/12.0f; return v/10.0f; }
static void setKnobNorm (FinalBossProcessor& p,int i,float n){
    n=juce::jlimit(0.0f,1.0f,n); float v = (i==0||i==5)? n*10-5 : i==2? n*200 : i==3? n*12 : n*10;
    if(auto*par=p.apvts.getParameter(knobId[i])) par->setValueNotifyingHost(par->convertTo0to1(v)); }
// ZERO LINEUP: ready-go default = 0 on the face, pointer straight up (top,
// never a corner). Display is zero-relative; engine values unchanged.
static const float knobZero[6] = {1.2f,6.4f,112.0f,2.8f,5.2f,0.0f};
static juce::String knobText (FinalBossProcessor& p,int i){
    float v=p.apvts.getRawParameterValue(knobId[i])->load()-knobZero[i];
    if(std::abs(v)<0.05f) v=0.0f;
    juce::String sign=v>0?"+":"";
    if(i==2) return "WIDTH: "+sign+juce::String((int)std::round(v))+"%";
    if(i==3) return "CLIP: "+sign+juce::String(v,1)+" dB";
    if(i==5) return "TESTER: "+sign+juce::String(v,1); // smaller TESTER under knob (Gutta)
    return juce::String(knobName[i])+": "+sign+juce::String(v,1); }

FinalBossEditor::FinalBossEditor (FinalBossProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    juce::MemoryOutputStream mos;
    juce::Base64::convertFromBase64 (mos, faceJpgBase64);
    face = juce::ImageFileFormat::loadFrom (mos.getData(), mos.getDataSize());
    setSize (1000,562); setResizable (true,true); // default whole face, fits 1280x800 + LUNA header/dock
    // v3.2.1: max 1152x648 (was 1344x756, wider than his 1280 screen =
    // right edge clipped by LUNA mixer strip). 1152 leaves 128px side
    // margin; 648 leaves 152px for LUNA header + dock. Aspect locked
    // 16:9 so the face never stretches; min 672x378 still readable.
    setResizeLimits (672,378,1152,648);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (16.0/9.0);
    setOpaque(true); // paint fills face; dirty-rect timer
    // Close-all (Boss31): do not start the poll in the ctor - a host may
    // create the editor hidden (song switch / session restore).
    // visibilityChanged/parentHierarchyChanged start it on show.
    wasShowing = isShowing();
    if (wasShowing)
        startTimerHz (8); // v332 dropout: 8Hz dirty only, EQ 4Hz (2017 Air)
}
FinalBossEditor::~FinalBossEditor(){ stopTimer(); juce::PopupMenu::dismissAllActiveMenus(); }
// Close-all window law (mirrors MIXTAPE5/Timer): the host owns the
// plugin window; we cannot close it on a song change. What we own:
// hidden / parent-hidden / created-hidden = timer stopped, profile
// menu dismissed, zero repaint requests, zero paint. Re-show = caches
// reset + ONE full repaint from a clean surface (old paint removed).
void FinalBossEditor::handleShowingChanged (bool showing)
{
    if (showing)
    {
        wasShowing = true;
        // State may have moved while hidden: no stale skin survives.
        prevLearnState = -1; prevAb = -1.0f; prevQc = -1;
        prevFlavor = -2; prevPreset = -2; prevMuteMask = -1;
        for (auto& v : prevKnobNorm) v = -1.0f;
        dispTp = -90.0f; dispLufs = -90.0f; dispGr = 0.0f;
        resized(); // rebuild scaled plate at current size if resized hidden
        startTimerHz (8);
        requestRepaint(); // full clean repaint
    }
    else
    {
        // Unconditional: also covers created-hidden, never shown.
        wasShowing = false;
        stopTimer();
        juce::PopupMenu::dismissAllActiveMenus(); // profile menu dies with window
        dragKnob = -1; proc.dragFaceKnob.store (-1); // no stuck drag across songs
    }
}
void FinalBossEditor::visibilityChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void FinalBossEditor::parentHierarchyChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void FinalBossEditor::setEditorShowingForTest (bool showing)
{ showingForTest = showing; handleShowingChanged (showing); }
void FinalBossEditor::resized(){
    // Cache guard: LUNA can call resized repeatedly; rescaling the
    // 1344px face every call = screen glitch / CPU spike on insert.
    // Close-all: hidden resize does no rescale and no repaint; the
    // plate rebuilds once on re-show (handleShowingChanged).
    if(wasShowing && face.isValid() && getWidth()>0 && getHeight()>0
       && (scaledFace.getWidth()!=getWidth() || scaledFace.getHeight()!=getHeight()))
        scaledFace = face.rescaled(getWidth(),getHeight(),juce::Graphics::highResamplingQuality);
    requestRepaint(); // gated: zero requests while hidden
}
void FinalBossEditor::timerCallback()
{
    ++timerTicks;
    // Ancestor/peer hide fires neither JUCE hook: self-stop here so
    // the timer, menu and repaints all die within one tick.
    if (! isShowing() && ! showingForTest) { handleShowingChanged (false); return; }
    // Glide/LEARN-apply owned by processor message-thread timer (single
    // owner). Editor only repaints dirty regions: v3.1.0 repainted the
    // whole 1344px face 20x/sec on a 2017 Air = stuck / could not hold up.
    dispTp   = juce::jmax (proc.outLevel.load(), dispTp   - 0.25f);
    dispLufs = juce::jmax (proc.lufs.load(),     dispLufs - 0.15f);
    dispGr   = juce::jmin (proc.grDb.load(),     dispGr   + 0.30f);
    int lsNow=proc.learnState.load();
    bool learnChanged = lsNow!=prevLearnState; prevLearnState=lsNow;
    // v3.1.5: A/B flip + FINISH badge repaint race: flip lands after
    // learnState repaint, top row never repainted again = A/B didn't
    // light, badge ghosted. Track both, repaint top on any change.
    float abNow=proc.apvts.getRawParameterValue("ab")->load();
    bool abChanged = (abNow>0.5f)!=(prevAb>0.5f); prevAb=abNow;
    int qcNow=proc.qcCount.load(); bool qcChanged=qcNow!=prevQc; prevQc=qcNow;
    if (learnChanged || abChanged || qcChanged || proc.learnReady.load() || lsNow==1)
        requestRepaint(R(520,40,764,84).toNearestInt()); // pill/LEARN/A-B/FINISH full, no half-button ghost
    ++eqTick;
    if (proc.audioActive.load() || lsNow==1 || dispTp>-80.0f || dispLufs>-80.0f){ // decay meters, never frozen lit
        // Boss32: boxes open = EQ spot is the red producer box and the
        // right frame is the black pro box. Never repaint EQ/meters
        // under them (ghosting/clutter); boxes are static text.
        if (!standardsVisible && !drawerOpen){
            if((eqTick&1)==0) requestRepaint(R(90,140,830,330).toNearestInt());   // EQ 4Hz v332
            requestRepaint(R(945,138,300,332).toNearestInt());  // meter box only
        }
    }
    if ((standardsVisible || drawerOpen) && learnChanged)
        requestRepaint(); // producer words refresh when LEARN lands
    {
      int fl=proc.flavorPreset.load(), pr=(int)proc.apvts.getRawParameterValue("preset")->load();
      if(fl!=prevFlavor||pr!=prevPreset){ prevFlavor=fl; prevPreset=pr;
          requestRepaint(R(520,40,764,84).toNearestInt()); } }
    bool knobsMoved=false;
    for(int i=0;i<6;i++){ float nn=knobNorm(proc,i);
        if(std::abs(nn-prevKnobNorm[i])>0.0005f){ prevKnobNorm[i]=nn; knobsMoved=true; } }
    int muteMask=0;
    for(int i=0;i<6;i++) if(proc.apvts.getRawParameterValue(knobMuteId[i])->load()>0.5f) muteMask|=1<<i;
    if(muteMask!=prevMuteMask){ prevMuteMask=muteMask; knobsMoved=true; }
    if (knobsMoved) requestRepaint(R(60,530,1180,195).toNearestInt()); // knob row only
    // Boss32 boxes are static text: no periodic repaint while they sit
    // there (clean surface, no flicker/ghost on the 2017 Air).
}
static void setParam (FinalBossProcessor& p,const char* id,float v){
    if(auto*par=p.apvts.getParameter(id)) par->setValueNotifyingHost(par->convertTo0to1(v)); }

void FinalBossEditor::mouseDown (const juce::MouseEvent& e)
{
    auto pos=e.position;
    auto hit=[&](float x,float y,float w,float h){ return R(x,y,w,h).contains(pos); };
    // Boss32: orange FINISH pops black PRO box (right little frame)
    // + big red PRODUCER box (directly in EQ spot, EQ size) at the
    // SAME time. Mash orange again, or mash either box, closes both.
    if (standardsVisible || drawerOpen){
        float y=pos.y/sy(1.0f);
        // tap rows at black-box bottom stay live while open
        if (drawerOpen && hit(966,352,258,86)){
            if(y<381){ int s2=((int)proc.apvts.getRawParameterValue("stempass")->load()+1)%3; setParam(proc,"stempass",(float)s2); }
            else if(y<410){ bool lm=proc.apvts.getRawParameterValue("loudmatch")->load()>0.5f; setParam(proc,"loudmatch",lm?0:1); }
            else {
                if(pos.x>sx(1095)){ float c=proc.apvts.getRawParameterValue("ceiling")->load(); c=c>=-0.31f?-2.0f:c+0.3f; setParam(proc,"ceiling",c); }
                else { bool o=proc.apvts.getRawParameterValue("ceiloverride")->load()>0.5f; setParam(proc,"ceiloverride",o?0:1); } }
            requestRepaint(); return;
        }
        standardsVisible=false; drawerOpen=false; requestRepaint(); return;
    }
    // v3.3.14 knob MUTE pills under each knob, checked BEFORE knob drag
    // so a mute tap can never grab/turn the knob (Rescue jump lesson).
    for(int i=0;i<6;i++) if(hit(knobX[i]+54,619,44,44)){ // screw-size, outside knob
        bool on=proc.apvts.getRawParameterValue(knobMuteId[i])->load()>0.5f;
        setParam(proc,knobMuteId[i],on?0:1);
        requestRepaint(R(60,530,1180,220).toNearestInt()); return; }
    for(int i=0;i<6;i++) if(hit(knobX[i]-62,585,124,140)){
        dragKnob=i; proc.dragFaceKnob.store(i<5?i:-1); dragStartY=pos.y; dragStartVal=knobNorm(proc,i); return; }
    if(hit(540,64,250,44)){ // profile pill: menu = input type + vibe presets
        juce::PopupMenu m;
        m.addItem(1,"2-TRACK+VOX (auto)"); m.addItem(2,"FULL MIX (auto)"); m.addItem(3,"STEMS");
        m.addSeparator();
        // GUTTA sound presets: there if he wants one, never required.
        // LEARN auto-detects what the song needs with no picking.
        for(int i=0;i<7;i++) m.addItem(10+i,juce::String(FinalBossProcessor::presetNames[i])+" flavor (LEARN sets numbers)",true,
                                       proc.flavorPreset.load()==i);
        // Target area = the pill itself. v3.1.0 had no target area, so
        // the menu words landed over in the LEFT CORNER of the plugin.
        juce::Component::SafePointer<FinalBossEditor> safe(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this)
                            .withTargetScreenArea(localAreaToGlobal(R(540,64,250,44).toNearestInt())),
            [safe](int r){ if(safe==nullptr) return;
                           if(r>=1&&r<=3) setParam(safe->proc,"profile",(float)(r-1));
                           else if(r>=10&&r<=16) safe->proc.applyPreset(r-10);
                           safe->requestRepaint(); });
        return; }
    if(hit(908,60,140,52)){ proc.zeroAll(); drawerOpen=false; standardsVisible=false; requestRepaint(); return; } // ZERO restart (Gutta 2026-12-17)
    if(hit(796,60,104,52)){ proc.startLearn(); requestRepaint(); return; } // whole painted LEARN button
    if(hit(1060,64,92,44)){ bool ab=proc.apvts.getRawParameterValue("ab")->load()>0.5f;
        setParam(proc,"ab",ab?0:1); requestRepaint(); return; }
    if(hit(1155,64,125,44)){ // orange FINISH: black + red pop together
        standardsVisible=true; drawerOpen=true;
        requestRepaint(); return; }
    if(hit(182,484,72,38)){ int mon=((int)proc.apvts.getRawParameterValue("monitor")->load()+1)%5;
        setParam(proc,"monitor",(float)mon); requestRepaint(); return; }
    if(hit(1095,484,155,38)){ int d=(int)proc.apvts.getRawParameterValue("delivery")->load();
        setParam(proc,"delivery",d?0:1); requestRepaint(); return; }
}
void FinalBossEditor::mouseDoubleClick (const juce::MouseEvent& e){
    if(R(182,484,72,38).contains(e.position)){ setParam(proc,"monitor",0); requestRepaint(); return; }
    // TAKE CONTROL: double-click a knob after LEARN keeps it where he
    // put it. A quick twist alone still rolls home (LEARN-LOCK).
    for(int i=0;i<5;i++) if(R(knobX[i]-62,585,124,140).contains(e.position)){
        if(proc.takeControlKnob(i)){ dragKnob=-1; requestRepaint(); } return; } }
void FinalBossEditor::mouseDrag (const juce::MouseEvent& e){
    if(dragKnob>=0){ setKnobNorm(proc,dragKnob,dragStartVal+(dragStartY-e.position.y)/180.0f); requestRepaint(R(60,530,1180,195).toNearestInt()); } } // CLEAN knob row only, not full face per drag event


void FinalBossEditor::paint (juce::Graphics& g)
{
    if (! wasShowing) return; // paint gate: never paint a hidden face
    g.fillAll (juce::Colour (0xff14161a)); // clean surface: old paint removed first
    // XEROX: his full picture literal. Live only inside his boxes:
    // EQ curve, meter bars, knob pointers/values, changed-state text.
    { auto clip=g.getClipBounds(); // v3.1.7 paint ONLY dirty clip (full-face repaint = LUNA glitch)
      if(scaledFace.isValid()) g.drawImage(scaledFace,clip.getX(),clip.getY(),clip.getWidth(),clip.getHeight(),clip.getX(),clip.getY(),clip.getWidth(),clip.getHeight());
      else if(face.isValid()) g.drawImage(face,getLocalBounds().toFloat());
      else g.fillAll(juce::Colour(0xff14161a)); }
    auto get=[&](const char* id){ return proc.apvts.getRawParameterValue(id)->load(); };
    float u=sx(1.0f);
    auto coverText=[&](juce::Rectangle<float> r, juce::Colour bg, const juce::String& t,
                       juce::Colour fg, float fs, bool bold=false){
        g.setColour(bg); g.fillRoundedRectangle(r,5*u);
        g.setColour(fg);
        float size=fs*u;
        auto font=juce::Font(juce::FontOptions(size,bold?juce::Font::bold:juce::Font::plain));
        while(size>7.0f && juce::GlyphArrangement::getStringWidth(font,t)>r.getWidth()-8*u){
            size-=0.5f; font=juce::Font(juce::FontOptions(size,bold?juce::Font::bold:juce::Font::plain)); }
        g.setFont(font);
        g.saveState(); g.reduceClipRegion(r.toNearestInt());
        g.drawText(t,r,juce::Justification::centred); g.restoreState(); };
    // profile pill: always live, so the GUTTA preset name shows true
    // (painted pill said HEAVY 808; the preset is GUTTA HEAVY 808)
    {
        const char* prof[3]={"2-TRACK+VOX","FULL MIX","STEMS"};
        int fl=proc.flavorPreset.load(); int lsPill=proc.learnState.load();
        juce::String pill = juce::String(prof[(int)get("profile")])+"  -  ";
        if(fl>=0 && lsPill!=2) pill += juce::String(FinalBossProcessor::presetNames[fl])+" flavor";
        else if(lsPill==2 && fl>=0 && fl!=(int)get("preset"))
            pill += juce::String(FinalBossProcessor::presetNames[(int)get("preset")])+" + flavor";
        else if(lsPill==2) pill += FinalBossProcessor::presetNames[(int)get("preset")];
        else pill += "AUTO - LEARN sets it";
        coverText(R(543,70,244,32),juce::Colour(0xff101216),pill,
            juce::Colours::white,15,true);
    }
    // LEARN: only if not idle painted state
    int ls=proc.learnState.load();
    if(ls!=0) coverText(R(796,60,104,52),
        ls==1?juce::Colour(0xffcc7700):ls==2?juce::Colour(0xff1d8a44):juce::Colour(0xff555555),
        ls==1?"LISTENING":ls==2?"LEARNED":"NO SIGNAL",juce::Colours::white,14,true);
    // ZERO restart pill (Gutta 2026-12-17), top row gap LEARN..A/B.
    // Lit red while zeroed and waiting for LEARN; dim otherwise.
    { bool zeroWait=proc.relearnFromZero.load() && ls!=2;
      auto zp=R(914,66,128,38);
      g.setColour(zeroWait?juce::Colour(0xffa01818):juce::Colour(0xff1c1e22));
      g.fillRoundedRectangle(zp,8*u);
      g.setColour(zeroWait?juce::Colour(0xffff5040):juce::Colour(0xff8a1a1a));
      g.drawRoundedRectangle(zp,8*u,1.6f*u);
      g.setColour(zeroWait?juce::Colours::white:juce::Colour(0xffff7a6e));
      g.setFont(juce::Font(juce::FontOptions(16*u,juce::Font::bold)));
      g.drawText("ZERO",zp,juce::Justification::centred); }
    // FINISH single: one pill, one orange badge (v3.1.5: painted "2"
    // ghosted beside live badge = looked like 2 FINISHes). Always ours.
    {
        auto fp=R(1162,66,118,38); // exact painted FINISH box
        g.setColour(juce::Colour(0xff1c1e22)); g.fillRoundedRectangle(fp,8*u);
        g.setColour(juce::Colour(0xff3a3d42)); g.drawRoundedRectangle(fp,8*u,1.2f*u);
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(16*u,juce::Font::bold)));
        g.drawText("FINISH",R(1166,66,68,38),juce::Justification::centred);
        auto badge=R(1238,71,32,28);
        g.setColour(juce::Colour(0xfff5a94b)); g.fillRoundedRectangle(badge,6*u);
        g.setColour(juce::Colours::black);
        g.setFont(juce::Font(juce::FontOptions(16*u,juce::Font::bold)));
        g.drawText(juce::String(proc.qcCount.load()),badge,juce::Justification::centred);
    }
    // A/B LIT (v3.1.5: grey dot didn't read as lit in LUNA):
    // A lit red = original, B lit green = learned pro. One pill.
    {
        bool isB=get("ab")>0.5f;
        auto pill=R(1060,66,98,38); // covers painted toggle BALL too (v3.1.9 zoom: silver ball peeked left of pill = half-button ghost)
        g.setColour(juce::Colour(0xff14161a)); g.fillRoundedRectangle(pill,8*u);
        g.setColour(juce::Colour(0xff3a3d42)); g.drawRoundedRectangle(pill,8*u,1.2f*u);
        auto segA=R(1072,70,34,30), segB=R(1114,70,34,30);
        if(!isB){ g.setColour(proc.relearnFromZero.load()?juce::Colour(0xffa01818):juce::Colour(0xff4a4d52)); g.fillRoundedRectangle(segA,6*u); } // A red after ZERO (ZERO=A/red law), neutral otherwise
        else    { g.setColour(juce::Colour(0xff1d8a44)); g.fillRoundedRectangle(segB,6*u); }
        g.setFont(juce::Font(juce::FontOptions(17*u,juce::Font::bold)));
        g.setColour(!isB?juce::Colours::white:juce::Colour(0xff8a8d92));
        g.drawText("A",segA,juce::Justification::centred);
        g.setColour(isB?juce::Colours::white:juce::Colour(0xff8a8d92));
        g.drawText("B",segB,juce::Justification::centred);
    }
    // MONITOR / DELIVERY only if changed from painted MAIN / STREAM
    if((int)get("monitor")!=0){ const char* mon[5]={"MAIN","MONO","PHONE","CAR","DELTA"};
        coverText(R(184,490,68,26),juce::Colour(0xffa01818),mon[(int)get("monitor")],juce::Colours::white,13,true); }
    coverText(R(1097,490,151,26),juce::Colour(0xff571414), // his pill red, sampled
        (int)get("delivery")!=0?"CLUB - -0.3 dBTP":"STREAM - -0.8 dBTP",juce::Colours::white,13,true);
    // ---- EQ curve live inside his plot (154,185)-(901,433); idle = painted curve stays ----
    auto clipB=g.getClipBounds();
    // Boss32 closed: EQ single red line fills the black box. Open:
    // red producer box sits in this exact spot, so no EQ under it.
    bool eqLive=!drawerOpen && clipB.intersects(R(84,140,840,340).toNearestInt()); if(eqLive){ eqLive=false; for(int i=0;i<24;i++) if(proc.outBands[i].load()>-65||proc.bands[i].load()>-65) eqLive=true;
    if(eqLive){
        auto plot=R(92,148,824,314); // Boss32: EQ fills whole black box
        g.saveState(); g.reduceClipRegion(plot.toNearestInt());
        g.setColour(juce::Colour(0xff050505)); g.fillRect(plot); // black box
        g.setColour(juce::Colour(0x1cffffff));
        for(int i=0;i<=23;i++){ float x=plot.getX()+plot.getWidth()*i/23.0f; g.drawLine(x,plot.getY(),x,plot.getBottom(),1); }
        for(int i=0;i<=6;i++){ float y=plot.getY()+plot.getHeight()*i/6.0f; g.drawLine(plot.getX(),y,plot.getRight(),y,1); }
        auto pts=[&](bool after){ std::vector<juce::Point<float>> out; float v[24];
            for(int i=0;i<24;i++) v[i]=(after?proc.outBands[i]:proc.bands[i]).load();
            for(int i=0;i<24;i++){ float sm=(v[juce::jmax(0,i-1)]+2*v[i]+v[juce::jmin(23,i+1)])/4.0f;
                float norm=juce::jlimit(0.0f,1.0f,(-sm)/60.0f);
                out.push_back({plot.getX()+plot.getWidth()*i/23.0f,plot.getY()+plot.getHeight()*norm}); }
            return out; };
        auto smooth=[&](std::vector<juce::Point<float>> q,float dy){ juce::Path path; int n=(int)q.size();
            path.startNewSubPath(q[0].x,q[0].y+dy);
            for(int i=0;i<n-1;i++){ auto p0=q[juce::jmax(0,i-1)],p1=q[i],p2=q[i+1],p3=q[juce::jmin(n-1,i+2)];
                path.cubicTo(p1.x+(p2.x-p0.x)/6.0f,p1.y+dy+(p2.y-p0.y)/6.0f,
                             p2.x-(p3.x-p1.x)/6.0f,p2.y+dy-(p3.y-p1.y)/6.0f,p2.x,p2.y+dy); }
            return path; };
        auto afterPts=pts(true);
        // Boss32: ONE red EQ line filling the black box. No waterfall,
        // no band, no second line, no producer text over EQ.
        g.setColour(juce::Colour(0xffff2a22));
        g.strokePath(smooth(afterPts,0),juce::PathStrokeType(4.0f*u));
        // axis labels redrawn crisp (live plot fill erased the painted
        // ones = small blurry ghost text in v3.2.2 proof)
        g.setFont(juce::Font(juce::FontOptions(13.5f*u,juce::Font::bold)));
        g.setColour(juce::Colour(0xffc8d2dc));
        const char* db[7]={"0 dB","-10 dB","-20 dB","-30 dB","-40 dB","-50 dB","-60 dB"};
        for(int i=0;i<7;i++) g.drawText(db[i],R(96,150+i*44.0f,52,20),juce::Justification::centredLeft);
        const char* hz[5]={"20Hz","100Hz","1kHz","5kHz","20kHz"};
        const float hzx[5]={130,300,590,760,880};
        for(int i=0;i<5;i++) g.drawText(hz[i],R(hzx[i]-24,440,64,20),juce::Justification::centred);
        g.restoreState();
    }

    } // v332 clip guard
    // ---- meter bars live in his columns only; idle = painted bars stay ----
    // His painted formation (sampled pixel-for-pixel): 31 segments, pitch 8,
    // segment h 5.5, columns x1005/1094/1185 w27, centers y187..427.
    // ALL THREE fill bottom-up like his painting. GR height = amount of
    // reduction (|GR|/6: painted 10/31 lit = ~2 dB working), TP/LUFS height =
    // level above scale floor. Colors his formation: top 2 lit red, next 4
    // orange, rest base (GR amber, TP white, LUFS cream-white).
    float tpV=juce::jmax(dispTp,proc.outLevel.load()), luV=juce::jmax(dispLufs,proc.lufs.load());
    // v3.2.5: ALWAYS draw live meter columns (unlit in silence).
    // Painted bars in his picture sat lit into the red on fresh open
    // with no signal (Gutta LUNA) = ghost. Live columns cover them.
    if(!standardsVisible && !drawerOpen){
        struct M{float x,frac; juce::Colour low;};
        float grV=juce::jmin(dispGr,proc.grDb.load());
        M ms[3]={{1005,juce::jlimit(0.0f,1.0f,-grV/6.0f),juce::Colour(0xfff6bd7d)},
                 {1094,juce::jlimit(0.0f,1.0f,(tpV+12.0f)/12.0f),juce::Colour(0xffe9edf2)},
                 {1185,juce::jlimit(0.0f,1.0f,(luV+18.0f)/12.0f),juce::Colour(0xfff3e3c2)}};
        const int segs=31;
        for(auto& m:ms){
            int lit=(int)std::round(m.frac*segs);
            // opaque column backing: painted segments/glow must not ghost through gaps
            g.setColour(juce::Colour(0xff0b0e11));
            g.fillRect(R(m.x-3,182,33,252));
            for(int sgi=0;sgi<segs;sgi++){ // sgi 0 = bottom segment
                juce::Colour c=sgi>=29?juce::Colour(0xffff3b30)
                              :sgi>=25?juce::Colour(0xfff5a94b)
                              :m.low;
                if(sgi>=lit) c=juce::Colour(0xff14100e); // unlit near-black, lit pops (photo: all dark brown)
                float cy=427.0f-8.0f*sgi; // his segment centers
                g.setColour(c);
                g.fillRoundedRectangle(R(m.x,cy-2.75f,27,5.5f),1.5f*u);
            }
        }
    }
    // ---- knobs v3.1.8: ONE knob drawn ONCE on the clean plate.
    // No painted knob under it, no cap overlay, no erase line, no
    // corner/value patches = no red-white-red 3-line ghost. ONE red
    // pointer per knob, zero straight up at open.
    const float zeroNorm[6]={0.62f,0.64f,0.56f,0.233f,0.52f,0.5f};
    for(int i=0;i<6;i++){ if(!clipB.intersects(R(knobX[i]-90,530,180,195).toNearestInt())) continue; // v332 clip-aware
        float norm=knobNorm(proc,i);
        float angDeg = norm<zeroNorm[i]
            ? -135.0f + (norm/zeroNorm[i])*135.0f
            : ((norm-zeroNorm[i])/(1.0f-zeroNorm[i]))*135.0f;
        float cx=sx(knobX[i]), cy=sy(641);
        // ticks: his formation, -135..+135
        g.setColour(juce::Colour(0xffb9bcc2));
        for(int t=0;t<=10;t++){ float ta=(-135.0f+t*27.0f)*juce::MathConstants<float>::pi/180.0f;
            g.drawLine(cx+std::sin(ta)*sx(56),cy-std::cos(ta)*sy(56),
                       cx+std::sin(ta)*sx(63),cy-std::cos(ta)*sy(63),1.8f*u); }
        // shadow + red ring + metal disc (single draw, no spokes)
        g.setColour(juce::Colour(0x66000000));
        g.fillEllipse(cx-sx(50),cy-sy(47),sx(100),sy(100));
        g.setColour(juce::Colour(0xff6e181d)); // one muted ring, no bright double outline
        g.fillEllipse(cx-sx(50),cy-sy(50),sx(100),sy(100));
        juce::ColourGradient grad(juce::Colour(0xff3d4046),cx-sx(30),cy-sy(34),
                                  juce::Colour(0xff101114),cx+sx(34),cy+sy(38),false);
        grad.addColour(0.55,juce::Colour(0xff232529));
        g.setGradientFill(grad);
        g.fillEllipse(cx-sx(44),cy-sy(44),sx(88),sy(88));
        g.setColour(juce::Colour(0xff0c0d0f));
        g.drawEllipse(cx-sx(44),cy-sy(44),sx(88),sy(88),1.4f*u);
        g.setColour(juce::Colour(0x14ffffff)); // soft top light, not a line
        g.fillEllipse(cx-sx(30),cy-sy(40),sx(60),sy(26));
        // THE pointer: one clean straight red line, inside the disc
        float a=angDeg*juce::MathConstants<float>::pi/180.0f;
        g.setColour(juce::Colour(0xffff4038));
        g.drawLine(cx+std::sin(a)*sx(24),cy-std::cos(a)*sy(24),
                   cx+std::sin(a)*sx(38),cy-std::cos(a)*sy(38),4.6f*u);
        if(i==5){
            // BLACK LADLE sideways inside knob (his reference picture:
            // round bowl, long handle, hanging hole, dipping handle).
            // ROTATES with value: 0 level, right lifts (giving a taste),
            // left tips (spilling / taking less). Fully inside disc.
            float tasteV=get("taste");
            float spoonAng=tasteV/5.0f*28.0f*juce::MathConstants<float>::pi/180.0f;
            g.saveState();
            g.addTransform(juce::AffineTransform::rotation(spoonAng,cx,cy+sy(10)));
            float by=cy+sy(10);
            // long dipping handle: neck at bowl, dips, rises to tip
            juce::Path handle;
            handle.startNewSubPath(cx-sx(10),by-sy(2));
            handle.cubicTo(cx+sx(6),by+sy(8), cx+sx(20),by+sy(8),
                           cx+sx(33),by-sy(3));
            g.setColour(juce::Colour(0xff0d0d0f)); // black ladle
            g.strokePath(handle,juce::PathStrokeType(7.0f*u,juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
            g.setColour(juce::Colour(0xffc9ced6)); // light edge, visible on dark knob
            juce::Path edge;
            edge.startNewSubPath(cx-sx(10),by-sy(5.2f));
            edge.cubicTo(cx+sx(6),by+sy(4.6f), cx+sx(20),by+sy(4.6f),
                         cx+sx(33),by-sy(6.2f));
            g.strokePath(edge,juce::PathStrokeType(1.7f*u,juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
            // hanging hole near handle tip
            g.setColour(juce::Colour(0xff232529));
            g.fillEllipse(cx+sx(28.5f),by-sy(6.5f),sx(6),sy(6));
            g.setColour(juce::Colour(0xffc9ced6));
            g.drawEllipse(cx+sx(28.5f),by-sy(6.5f),sx(6),sy(6),1.4f*u);
            // round bowl left, black with light rim + hollow dip
            g.setColour(juce::Colour(0xff0d0d0f));
            g.fillEllipse(cx-sx(38),by-sy(12),sx(36),sy(24));
            juce::ColourGradient hollow(juce::Colour(0xff050506),cx-sx(36),by-sy(10),
                                        juce::Colour(0xff3a3f47),cx-sx(6),by+sy(10),false);
            g.setGradientFill(hollow);
            g.fillEllipse(cx-sx(34),by-sy(9),sx(28),sy(18));
            g.setColour(juce::Colour(0xffe2e6ec));
            g.drawEllipse(cx-sx(38),by-sy(12),sx(36),sy(24),1.8f*u);
            g.setColour(juce::Colour(0x99ffffff)); // bowl shine
            g.fillEllipse(cx-sx(31),by-sy(8),sx(12),sy(5));
            g.restoreState();
            g.setFont(juce::Font(juce::FontOptions(17.0f*u,juce::Font::bold)));
            g.setColour(juce::Colour(0xffe8e8ec));
            g.drawText("TASTE",R(knobX[i]-60,540,120,22),juce::Justification::centred); }
        // 0 at top centre only
        g.setFont(juce::Font(juce::FontOptions(16.0f*u,juce::Font::bold)));
        g.setColour(juce::Colours::white);
        g.drawText("0",R(knobX[i]-24,566,48,20),juce::Justification::centred);
        // value straight on clean plate, no patch/box
        juce::String t=knobText(proc,i);
        auto dest=R(knobX[i]-78,686,156,24);
        int colon=t.indexOfChar(':')+1;
        juce::String label=t.substring(0,colon), value=t.substring(colon);
        float fs=(i==5?14.5f:16.5f)*u; // TESTER smaller under knob
        auto font=juce::Font(juce::FontOptions(fs,juce::Font::bold));
        while(fs>9.0f*u && juce::GlyphArrangement::getStringWidth(font,t)>dest.getWidth()-10*u){
            fs-=0.5f*u; font=juce::Font(juce::FontOptions(fs,juce::Font::bold)); }
        g.setFont(font);
        float lw=juce::GlyphArrangement::getStringWidth(font,label);
        float vw=juce::GlyphArrangement::getStringWidth(font,value);
        float tx=dest.getCentreX()-(lw+vw)/2.0f;
        g.setColour(juce::Colour(0xffd8d8dc));
        g.drawText(label,juce::Rectangle<float>(tx,dest.getY(),lw+2,dest.getHeight()),
                   juce::Justification::centredLeft);
        bool muted=get(knobMuteId[i])>0.5f;
        g.setColour(muted?juce::Colour(0xff6a6d72):juce::Colour(0xffff7a6e));
        g.drawText(value,juce::Rectangle<float>(tx+lw,dest.getY(),vw+2,dest.getHeight()),
                   juce::Justification::centredLeft);
        // v3.3.14 MUTE screw: small screw-size button OUTSIDE each knob
        // (right side, incl TASTE). Dim screw = knob cooking, lit red
        // = ONLY this knob silent. Click one by one or all of them.
        float scx=sx(knobX[i]+76), scy=sy(641), sr=sx(14);
        if(muted){ g.setColour(juce::Colour(0x55ff3020));
            g.fillEllipse(scx-sr*1.5f,scy-sr*1.5f,sr*3,sr*3); } // glow
        juce::ColourGradient sg(muted?juce::Colour(0xffff5040):juce::Colour(0xff4a4d52),
                                scx-sr,scy-sr, muted?juce::Colour(0xff8a1408):juce::Colour(0xff17181b),
                                scx+sr,scy+sr,false);
        g.setGradientFill(sg); g.fillEllipse(scx-sr,scy-sr,sr*2,sr*2);
        g.setColour(muted?juce::Colour(0xffffa090):juce::Colour(0xff6a6d72));
        g.drawEllipse(scx-sr,scy-sr,sr*2,sr*2,1.4f*u);
        // screw slot
        g.setColour(muted?juce::Colours::white:juce::Colour(0xff0c0d0f));
        g.drawLine(scx-sr*0.62f,scy,sx(knobX[i]+76)+sr*0.62f,scy,3.0f*u);
        g.setFont(juce::Font(juce::FontOptions(11.5f*u,juce::Font::bold)));
        g.setColour(muted?juce::Colour(0xffff7a6e):juce::Colour(0xff8a8d92));
        g.drawText("MUTE",R(knobX[i]+48,662,56,18),juce::Justification::centred);
    }
    // aka Da Kitchen: RED FANCY letters as part of the logo
    // (Gutta: small red italic was ugly). Elegant script (Great Vibes,
    // OFL, embedded subset = identical Mac/Windows), sized to read
    // beside GUTTA FINAL BOSS, clear of the EQ box below (top y=138).
    { static juce::Typeface::Ptr kitchenFace = []{
          juce::MemoryOutputStream mos;
          juce::Base64::convertFromBase64(mos,kitchenFontBase64);
          return juce::Typeface::createSystemTypefaceFor(mos.getData(),mos.getDataSize()); }();
      if(kitchenFace!=nullptr){
        float fs=46.0f*u;
        auto font=juce::Font(juce::FontOptions(kitchenFace).withHeight(fs));
        const juce::String words="aka Da Kitchen";
        while(fs>20.0f*u && juce::GlyphArrangement::getStringWidth(font,words)>sx(238)){
            fs-=1.0f*u; font=juce::Font(juce::FontOptions(kitchenFace).withHeight(fs)); }
        auto box=R(288,52,244,62);
        g.setFont(font);
        g.setColour(juce::Colour(0x99000000)); // soft shadow, letters pop off plate
        g.drawText(words,box.translated(sx(1.6f),sy(1.6f)),juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xffff2e2e));
        g.drawText(words,box,juce::Justification::centredLeft);
      } }
    // Name + version on the closed faceplate (Boss32 packaging fix):
    // small v3.3.32 under FINAL BOSS, clear of the EQ box below.
    // Drawn every paint (clean surface first, clip-safe); the PRO
    // box keeps its own v3.3.32 line when FINISH pops both boxes.
    { g.setColour(juce::Colour(0xffffc9a3));
      g.setFont(juce::Font(juce::FontOptions(15.0f*u,juce::Font::bold)));
      g.drawText("v3.3.32",R(148,106,110,18),juce::Justification::centredLeft); }
    // ---- Boss32 FINISH: orange pops BOTH boxes same time ----
    // Big red PRODUCER box directly in the EQ spot, same size as the
    // EQ plot: explains the moves made + why, big readable writing.
    // Black PRO box in the right little frame. Mash orange again (or
    // either box) closes both; closed = EQ single red line again.
    if(drawerOpen){
        auto pr=producerBoxRect(); auto d=R(pr.getX(),pr.getY(),pr.getWidth(),pr.getHeight());
        g.setColour(juce::Colour(0xff5a1010)); g.fillRoundedRectangle(d,10*u); // RED box, EQ spot/size
        g.setColour(juce::Colour(0xffc02828)); g.drawRoundedRectangle(d,10*u,2.5f*u);
        g.saveState(); g.reduceClipRegion(d.toNearestInt());
        g.setColour(juce::Colour(0xffffc9a3));
        g.setFont(juce::Font(juce::FontOptions(26.0f*u,juce::Font::bold)));
        g.drawText("PRODUCER IN THE ROOM",R(124,162,760,34),juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff8a2a2a));
        g.fillRect(R(124,200,760,2));
        // Wrap one report paragraph big + bold; returns next y.
        auto wrap=[&](juce::String str,float y)->float{
            float fs=21.0f*u;
            auto font=juce::Font(juce::FontOptions(fs,juce::Font::bold));
            g.setFont(font); g.setColour(juce::Colours::white);
            juce::StringArray words; words.addTokens(str," ","");
            juce::StringArray lines; juce::String line;
            for(auto& w:words){ juce::String trial=line.isEmpty()?w:line+" "+w;
                if(juce::GlyphArrangement::getStringWidth(font,trial)>sx(760)&&line.isNotEmpty()){ lines.add(line); line=w; }
                else line=trial; }
            if(line.isNotEmpty()) lines.add(line);
            for(int i=0;i<lines.size();i++)
                g.drawText(lines[i],R(124,y+i*27.0f,760,27),juce::Justification::centredLeft);
            return y+lines.size()*27.0f;
        };
        auto heading=[&](const char* t,float y)->float{
            g.setColour(juce::Colour(0xffffc9a3));
            g.setFont(juce::Font(juce::FontOptions(15.0f*u,juce::Font::bold)));
            g.drawText(t,R(124,y,760,20),juce::Justification::centredLeft);
            return y+22.0f;
        };
        auto report=proc.producerReportLines();
        float y=212.0f;
        if(report[0].startsWith("Heard:")){
            // Genius/smart order: why (heard) -> moves (did) -> set.
            y=wrap(report[0].substring(7).trim(),heading("WHAT I HEARD  -  WHY I MOVED",y))+10.0f;
            juce::String did=report[1].startsWith("I did:")?report[1].substring(6).trim():report[1];
            y=wrap(did,heading("MOVES I MADE",y))+10.0f;
            juce::String set=report[2].startsWith("Set:")?report[2].substring(4).trim():report[2];
            wrap(set,heading("WHERE IT IS SET",y));
        } else {
            // Before LEARN / listening / no signal: plain, no fake why.
            for(int i=0;i<report.size()&&i<3;i++) y=wrap(report[i],y+14.0f)+14.0f;
        }
        g.restoreState();
    }
    // ---- PRO STANDARDS: black box, right little frame, exact 8
    // lines + tap rows. ONLY on orange FINISH, never auto. ----
    if(standardsVisible){
        auto pb=proBoxRect(); auto d=R(pb.getX(),pb.getY(),pb.getWidth(),pb.getHeight());
        g.setColour(juce::Colour(0xff101010)); g.fillRoundedRectangle(d,10*u); // BLACK box, right little
        g.setColour(juce::Colour(0xff3a3a3a)); g.drawRoundedRectangle(d,10*u,1.5f*u);
        g.saveState(); g.reduceClipRegion(d.toNearestInt());
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(18.0f*u,juce::Font::bold)));
        g.drawText("PRO STANDARDS",R(970,158,258,26),juce::Justification::left);
        g.setColour(juce::Colour(0xffffc9a3));
        g.setFont(juce::Font(juce::FontOptions(14.0f*u,juce::Font::bold)));
        g.drawText("v3.3.32",R(970,184,258,20),juce::Justification::left);
        const char* lines[4][2]={
            {"LUFS -12","Ceiling -0.8"},
            {"Glue 1-2 dB","Mud 200-300"},
            {"Mono <90 Hz","HP 20-30 Hz"},
            {"Air 12-16k","Harsh 3-7k"}};
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(16.5f*u,juce::Font::bold)));
        for(int i=0;i<4;i++){
            g.drawText(lines[i][0],R(970,214+i*32,130,26),juce::Justification::left);
            g.drawText(lines[i][1],R(1104,214+i*32,130,26),juce::Justification::left);
        }
        g.setColour(juce::Colour(0xff3a3a3a));
        g.fillRect(R(970,346,254,2));
        const char* stem[3]={"MAIN","SHOW","INST"};
        juce::String rows[3]={
            "Stem: "+juce::String(stem[(int)get("stempass")])+" (tap)",
            juce::String("A/B match: ")+(get("loudmatch")>0.5f?"ON":"OFF")+" (tap)",
            "Ceiling "+juce::String(get("ceiling"),1)+" dB (tap)"};
        g.setFont(juce::Font(juce::FontOptions(16.0f*u,juce::Font::bold)));
        g.setColour(juce::Colour(0xffe8d8d8));
        for(int i=0;i<3;i++) g.drawText(rows[i],R(970,354+i*29,258,26),juce::Justification::centredLeft);
        g.restoreState();
    }
}
