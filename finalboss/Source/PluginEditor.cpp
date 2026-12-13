#include "PluginEditor.h"
#include "FaceImage.h"
#include "HisKnobCap.h"
#include <cmath>
// Knobs in his picture (1344x756): TONE PUNCH WIDTH CLIP PUSH
static const float knobX[5] = {181,377,574,770,967}; // his knob centers in 1344x756 picture
static const char* knobId[5] = {"tone","punch","width","clip","push"};
static const char* knobName[5] = {"TONE","PUNCH","WIDTH","CLIP","PUSH"};
static float knobNorm (FinalBossProcessor& p,int i){
    float v=p.apvts.getRawParameterValue(knobId[i])->load();
    if(i==0) return (v+5)/10.0f; if(i==2) return v/200.0f; if(i==3) return v/12.0f; return v/10.0f; }
static void setKnobNorm (FinalBossProcessor& p,int i,float n){
    n=juce::jlimit(0.0f,1.0f,n); float v = i==0? n*10-5 : i==2? n*200 : i==3? n*12 : n*10;
    if(auto*par=p.apvts.getParameter(knobId[i])) par->setValueNotifyingHost(par->convertTo0to1(v)); }
// ZERO LINEUP: ready-go default = 0 on the face, pointer straight up (top,
// never a corner). Display is zero-relative; engine values unchanged.
static const float knobZero[5] = {1.2f,6.4f,112.0f,2.8f,5.2f};
static juce::String knobText (FinalBossProcessor& p,int i){
    float v=p.apvts.getRawParameterValue(knobId[i])->load()-knobZero[i];
    if(std::abs(v)<0.05f) v=0.0f;
    juce::String sign=v>0?"+":"";
    if(i==2) return "WIDTH: "+sign+juce::String((int)std::round(v))+"%";
    if(i==3) return "CLIP: "+sign+juce::String(v,1)+" dB";
    return juce::String(knobName[i])+": "+sign+juce::String(v,1); }

FinalBossEditor::FinalBossEditor (FinalBossProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    juce::MemoryOutputStream mos;
    juce::Base64::convertFromBase64 (mos, faceJpgBase64);
    face = juce::ImageFileFormat::loadFrom (mos.getData(), mos.getDataSize());
    juce::MemoryOutputStream kmos;
    juce::Base64::convertFromBase64 (kmos, hisKnobCapPngBase64);
    knobCap = juce::ImageFileFormat::loadFrom (kmos.getData(), kmos.getDataSize());
    setSize (1120,630); setResizable (true,true);
    setResizeLimits (672,378,1344,756);
    startTimerHz (10); // v3.1.6 anti-glitch: 10Hz dirty regions only
}
FinalBossEditor::~FinalBossEditor(){ stopTimer(); }
void FinalBossEditor::resized(){
    // Cache guard: LUNA can call resized repeatedly; rescaling the
    // 1344px face every call = screen glitch / CPU spike on insert.
    if(face.isValid() && getWidth()>0 && getHeight()>0
       && (scaledFace.getWidth()!=getWidth() || scaledFace.getHeight()!=getHeight()))
        scaledFace = face.rescaled(getWidth(),getHeight(),juce::Graphics::mediumResamplingQuality);
    repaint();
}
void FinalBossEditor::timerCallback()
{
    // Glide/LEARN-apply owned by processor message-thread timer (single
    // owner). Editor only repaints dirty regions: v3.1.0 repainted the
    // whole 1344px face 20x/sec on a 2017 Air = stuck / could not hold up.
    dispTp   = juce::jmax (proc.outLevel.load(), dispTp   - 0.12f);
    dispLufs = juce::jmax (proc.lufs.load(),     dispLufs - 0.08f);
    dispGr   = juce::jmin (proc.grDb.load(),     dispGr   + 0.08f);
    int lsNow=proc.learnState.load();
    bool learnChanged = lsNow!=prevLearnState; prevLearnState=lsNow;
    // v3.1.5: A/B flip + FINISH badge repaint race: flip lands after
    // learnState repaint, top row never repainted again = A/B didn't
    // light, badge ghosted. Track both, repaint top on any change.
    float abNow=proc.apvts.getRawParameterValue("ab")->load();
    bool abChanged = (abNow>0.5f)!=(prevAb>0.5f); prevAb=abNow;
    int qcNow=proc.qcCount.load(); bool qcChanged=qcNow!=prevQc; prevQc=qcNow;
    if (learnChanged || abChanged || qcChanged || proc.learnReady.load() || lsNow==1)
        repaint(R(520,40,764,84).toNearestInt()); // pill/LEARN/A-B/FINISH full, no half-button ghost
    if (proc.audioActive.load() || lsNow==1){
        repaint(R(90,140,830,330).toNearestInt());   // EQ plot only
        // Meter box is ONE state at a time: never repaint meters under
        // the black pro box / red numbers box (that was screen glitch /
        // overlay ghosting in LUNA).
        if (!standardsVisible && !drawerOpen)
            repaint(R(945,138,300,332).toNearestInt());  // meter box only
    }
    bool knobsMoved=false;
    for(int i=0;i<5;i++){ float nn=knobNorm(proc,i);
        if(std::abs(nn-prevKnobNorm[i])>0.0005f){ prevKnobNorm[i]=nn; knobsMoved=true; } }
    if (knobsMoved) repaint(R(60,545,1030,180).toNearestInt()); // knob row only
    if (drawerOpen) repaint(R(945,138,300,332).toNearestInt()); // red box numbers, same meter box
    // standards card is static: no repaint while it sits there
}
static void setParam (FinalBossProcessor& p,const char* id,float v){
    if(auto*par=p.apvts.getParameter(id)) par->setValueNotifyingHost(par->convertTo0to1(v)); }

void FinalBossEditor::mouseDown (const juce::MouseEvent& e)
{
    auto pos=e.position;
    auto hit=[&](float x,float y,float w,float h){ return R(x,y,w,h).contains(pos); };
    // Big box rule: card/drawer ONLY after orange FINISH, and while one
    // is up clicks never fall through to controls underneath it.
    if (standardsVisible){
        if (hit(1155,64,125,44)){ standardsVisible=false; drawerOpen=false; }
        else if (hit(945,138,300,332)){ standardsVisible=false; drawerOpen=true; } // tap card -> drawer
        else { standardsVisible=false; drawerOpen=false; } // tap outside -> gone
        repaint(); return;
    }
    if (drawerOpen && !hit(945,138,300,332)){
        drawerOpen=false; repaint(); return; // tap outside (incl FINISH) closes
    }
    // drawer rows first
    if (drawerOpen && hit(945,138,300,332)){
        float ry=(pos.y-sy(138))/sy(47);
        int row=(int)ry;
        if(row==1){ int s=((int)proc.apvts.getRawParameterValue("stempass")->load()+1)%3; setParam(proc,"stempass",(float)s); }
        else if(row==2){ bool lm=proc.apvts.getRawParameterValue("loudmatch")->load()>0.5f; setParam(proc,"loudmatch",lm?0:1); }
        else if(row==3){ bool o=proc.apvts.getRawParameterValue("ceiloverride")->load()>0.5f; setParam(proc,"ceiloverride",o?0:1); }
        else if(row==4){ float c=proc.apvts.getRawParameterValue("ceiling")->load(); c=c>=-0.31f?-2.0f:c+0.3f; setParam(proc,"ceiling",c); }
        repaint(); return;
    }
    for(int i=0;i<5;i++) if(hit(knobX[i]-62,585,124,140)){
        dragKnob=i; dragStartY=pos.y; dragStartVal=knobNorm(proc,i); return; }
    if(hit(540,64,250,44)){ // profile pill: menu = input type + vibe presets
        juce::PopupMenu m;
        m.addItem(1,"2-TRACK+VOX (auto)"); m.addItem(2,"FULL MIX (auto)"); m.addItem(3,"STEMS");
        // No preset picking: LEARN auto-detects what the song needs.
        // Target area = the pill itself. v3.1.0 had no target area, so
        // the menu words landed over in the LEFT CORNER of the plugin.
        juce::Component::SafePointer<FinalBossEditor> safe(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this)
                            .withTargetScreenArea(localAreaToGlobal(R(540,64,250,44).toNearestInt())),
            [safe](int r){ if(safe==nullptr) return;
                           if(r>=1&&r<=3) setParam(safe->proc,"profile",(float)(r-1));
                           safe->repaint(); });
        return; }
    if(hit(796,60,104,52)){ proc.startLearn(); repaint(); return; } // whole painted LEARN button
    if(hit(1060,64,92,44)){ bool ab=proc.apvts.getRawParameterValue("ab")->load()>0.5f;
        setParam(proc,"ab",ab?0:1); repaint(); return; }
    if(hit(1155,64,125,44)){ // orange FINISH: the ONLY way the big card appears
        standardsVisible=true; drawerOpen=false;
        repaint(); return; }
    if(hit(182,484,72,38)){ int mon=((int)proc.apvts.getRawParameterValue("monitor")->load()+1)%5;
        setParam(proc,"monitor",(float)mon); repaint(); return; }
    if(hit(1095,484,155,38)){ int d=(int)proc.apvts.getRawParameterValue("delivery")->load();
        setParam(proc,"delivery",d?0:1); repaint(); return; }
}
void FinalBossEditor::mouseDoubleClick (const juce::MouseEvent& e){
    if(R(182,484,72,38).contains(e.position)){ setParam(proc,"monitor",0); repaint(); } }
void FinalBossEditor::mouseDrag (const juce::MouseEvent& e){
    if(dragKnob>=0){ setKnobNorm(proc,dragKnob,dragStartVal+(dragStartY-e.position.y)/180.0f); repaint(); } }


void FinalBossEditor::paint (juce::Graphics& g)
{
    // XEROX: his full picture literal. Live only inside his boxes:
    // EQ curve, meter bars, knob pointers/values, changed-state text.
    if(scaledFace.isValid()) g.drawImageAt(scaledFace,0,0);
    else if(face.isValid()) g.drawImage(face,getLocalBounds().toFloat());
    else g.fillAll(juce::Colour(0xff14161a));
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
    // profile pill: only if changed from painted 2-TRACK+VOX HEAVY 808
    if((int)get("profile")!=0 || (int)get("preset")!=0){
        const char* prof[3]={"2-TRACK+VOX","FULL MIX","STEMS"};
        coverText(R(543,70,244,32),juce::Colour(0xff101216),
            juce::String(prof[(int)get("profile")])+"  -  "+FinalBossProcessor::presetNames[(int)get("preset")],
            juce::Colours::white,14);
    }
    // LEARN: only if not idle painted state
    int ls=proc.learnState.load();
    if(ls!=0) coverText(R(796,60,104,52),
        ls==1?juce::Colour(0xffcc7700):ls==2?juce::Colour(0xff1d8a44):juce::Colour(0xff555555),
        ls==1?"LISTENING":ls==2?"LEARNED":"NO SIGNAL",juce::Colours::white,13,true);
    // FINISH single: one pill, one orange badge (v3.1.5: painted "2"
    // ghosted beside live badge = looked like 2 FINISHes). Always ours.
    {
        auto fp=R(1155,64,125,44);
        g.setColour(juce::Colour(0xff1c1e22)); g.fillRoundedRectangle(fp,8*u);
        g.setColour(juce::Colour(0xff3a3d42)); g.drawRoundedRectangle(fp,8*u,1.2f*u);
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(15*u,juce::Font::bold)));
        g.drawText("FINISH",R(1162,64,72,44),juce::Justification::centred);
        auto badge=R(1238,72,32,28);
        g.setColour(juce::Colour(0xfff5a94b)); g.fillRoundedRectangle(badge,6*u);
        g.setColour(juce::Colours::black);
        g.setFont(juce::Font(juce::FontOptions(15*u,juce::Font::bold)));
        g.drawText(juce::String(proc.qcCount.load()),badge,juce::Justification::centred);
    }
    // A/B LIT (v3.1.5: grey dot didn't read as lit in LUNA):
    // A lit red = original, B lit green = learned pro. One pill.
    {
        bool isB=get("ab")>0.5f;
        auto pill=R(1056,62,100,48); // covers painted toggle fully, no half under
        g.setColour(juce::Colour(0xff14161a)); g.fillRoundedRectangle(pill,8*u);
        g.setColour(juce::Colour(0xff3a3d42)); g.drawRoundedRectangle(pill,8*u,1.2f*u);
        auto segA=R(1064,68,42,36), segB=R(1106,68,42,36);
        if(!isB){ g.setColour(juce::Colour(0xffc81e1e)); g.fillRoundedRectangle(segA,6*u); }
        else    { g.setColour(juce::Colour(0xff1d8a44)); g.fillRoundedRectangle(segB,6*u); }
        g.setFont(juce::Font(juce::FontOptions(16*u,juce::Font::bold)));
        g.setColour(!isB?juce::Colours::white:juce::Colour(0xff8a8d92));
        g.drawText("A",segA,juce::Justification::centred);
        g.setColour(isB?juce::Colours::white:juce::Colour(0xff8a8d92));
        g.drawText("B",segB,juce::Justification::centred);
    }
    // MONITOR / DELIVERY only if changed from painted MAIN / STREAM
    if((int)get("monitor")!=0){ const char* mon[5]={"MAIN","MONO","PHONE","CAR","DELTA"};
        coverText(R(184,490,68,26),juce::Colour(0xffa01818),mon[(int)get("monitor")],juce::Colours::white,12,true); }
    coverText(R(1097,490,151,26),juce::Colour(0xff571414), // his pill red, sampled
        (int)get("delivery")!=0?"CLUB - -0.3 dBTP":"STREAM - -0.8 dBTP",juce::Colours::white,12,true);
    // ---- EQ curve live inside his plot (154,185)-(901,433); idle = painted curve stays ----
    bool eqLive=false; for(int i=0;i<24;i++) if(proc.outBands[i].load()>-65||proc.bands[i].load()>-65) eqLive=true;
    if(eqLive){
        auto plot=R(154,185,747,248);
        g.saveState(); g.reduceClipRegion(plot.toNearestInt());
        g.setColour(juce::Colour(0xff0a0e13)); g.fillRect(plot);
        g.setColour(juce::Colour(0x2affffff));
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
        auto afterPts=pts(true), beforePts=pts(false);
        auto band=smooth(afterPts,-9*u);
        for(int i=23;i>=0;i--) band.lineTo(afterPts[i].x,afterPts[i].y+9*u);
        band.closeSubPath(); g.setColour(juce::Colour(0x30ff2a22)); g.fillPath(band);
        g.setColour(juce::Colour(0xccff3830));
        g.strokePath(smooth(afterPts,-9*u),juce::PathStrokeType(1.4f*u));
        g.strokePath(smooth(afterPts, 9*u),juce::PathStrokeType(1.4f*u));
        g.setColour(juce::Colour(0xff6f87a0)); g.strokePath(smooth(beforePts,0),juce::PathStrokeType(2*u));
        g.setColour(juce::Colour(0xff9fe8ff)); g.strokePath(smooth(afterPts,0),juce::PathStrokeType(2.5f*u));
        g.setFont(juce::Font(13*u));
        g.setColour(juce::Colour(0xff8fa3b8)); g.drawText("-  Before",R(792,190,100,18),juce::Justification::left);
        g.setColour(juce::Colour(0xffcfefff)); g.drawText("-  After",R(792,208,100,18),juce::Justification::left);
        g.restoreState();
    }
    // ---- meter bars live in his columns only; idle = painted bars stay ----
    // His painted formation (sampled pixel-for-pixel): 31 segments, pitch 8,
    // segment h 5.5, columns x1005/1094/1185 w27, centers y187..427.
    // ALL THREE fill bottom-up like his painting. GR height = amount of
    // reduction (|GR|/6: painted 10/31 lit = ~2 dB working), TP/LUFS height =
    // level above scale floor. Colors his formation: top 2 lit red, next 4
    // orange, rest base (GR amber, TP white, LUFS cream-white).
    float tpV=juce::jmax(dispTp,proc.outLevel.load()), luV=juce::jmax(dispLufs,proc.lufs.load());
    if(tpV>-89.0f || luV>-89.0f){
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
                int fromTop=lit-1-sgi; // 0 = top lit segment
                juce::Colour c=sgi>=29?juce::Colour(0xffff3b30)
                              :sgi>=25?juce::Colour(0xfff5a94b)
                              :m.low; (void)fromTop;
                if(sgi>=lit) c=juce::Colour(0xff14100e); // unlit near-black, lit pops (photo: all dark brown)
                float cy=427.0f-8.0f*sgi; // his segment centers
                g.setColour(c);
                g.fillRoundedRectangle(R(m.x,cy-2.75f,27,5.5f),1.5f*u);
            }
        }
    }
    // ---- knobs: ZERO AT TOP. Fresh/open = every pointer straight up at
    // 12 o'clock and every value reads 0. Pointer strictly INSIDE cap.
    const float zeroNorm[5]={0.62f,0.64f,0.56f,0.233f,0.52f}; // ready-go defaults
    for(int i=0;i<5;i++){
        float norm=knobNorm(proc,i);
        // zero (ready-go) = 0 degrees = top centre; sweep ends -135/+135
        float angDeg = norm<zeroNorm[i]
            ? -135.0f + (norm/zeroNorm[i])*135.0f
            : ((norm-zeroNorm[i])/(1.0f-zeroNorm[i]))*135.0f;
        float cx=sx(knobX[i]), cy=sy(641);
        // HIS KNOB PIXELS: cap cropped from his TONE knob, rotated live
        // inside his painted red ring + ticks (untouched). Dark gap circle
        // r38.5 only covers old painted pointer tips in the gap.
        g.setColour(juce::Colour(0xff121214));
        g.fillEllipse(cx-sx(38.5f),cy-sy(38.5f),sx(77),sy(77));
        if(knobCap.isValid()){
            // v3.1.6 SINGLE KNOB: cap NEVER rotates. Rotating the whole
            // cap dragged its shading/background around = double-knob
            // ghost in LUNA. Cap sits still, ONE pointer (below) moves.
            g.drawImage(knobCap, juce::Rectangle<float>(cx-sx(37),cy-sy(37),sx(74),sy(74)));
        }
        // erase painted-pointer ghost at top of cap (faint vertical line)
        g.setColour(juce::Colour(0xff1a1a1c));
        g.drawLine(cx,cy-sy(34),cx,cy-sy(20),3.0f*u);
        // pointer: strictly inside disc (r 22..32, disc r 36)
        float a=angDeg*juce::MathConstants<float>::pi/180.0f;
        g.setColour(juce::Colour(0xffff4038));
        juce::Path pp;
        pp.startNewSubPath(cx+std::sin(a)*sx(25),cy-std::cos(a)*sy(25));
        pp.lineTo(cx+std::sin(a)*sx(33),cy-std::cos(a)*sy(33));
        g.strokePath(pp,juce::PathStrokeType(3.0f*u,juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
        // Remove painted corner scale numbers (0/10, 0%/200% etc):
        // user saw TWO zeros (top + corner). Cover both corner labels
        // with faceplate-dark patches; ticks/ring stay.
        g.setColour(juce::Colour(0xff17181b));
        g.fillRect(R(knobX[i]-82,666,46,24));
        g.fillRect(R(knobX[i]+36,666,46,24));
        // ZERO AT TOP only: one small 0 top centre. No other scale numbers.
        {
            auto f=juce::Font(juce::FontOptions(15.0f*u,juce::Font::bold));
            g.setFont(f);
            auto r=R(knobX[i]-24,566,48,20);
            g.setColour(juce::Colour(0xcc000000));
            g.drawText("0",r.translated(0,1.5f*u),juce::Justification::centred);
            g.setColour(juce::Colours::white);
            g.drawText("0",r,juce::Justification::centred);
        }
        // value always live (zero at open). NO black box: painted value
        // erased with a faceplate patch from the clean gap between knobs,
        // text straight on the faceplate in his colours.
        juce::String t=knobText(proc,i);
        if(face.isValid()){
            auto dest=R(knobX[i]-78,686,156,24);
            g.saveState();
            g.reduceClipRegion(dest.toNearestInt());
            g.drawImage(face,(int)dest.getX(),(int)dest.getY(),
                        (int)dest.getWidth(),(int)dest.getHeight(),255,686,48,24);
            g.restoreState();
            int colon=t.indexOfChar(':')+1;
            juce::String label=t.substring(0,colon), value=t.substring(colon);
            float fs=15.0f*u;
            auto font=juce::Font(juce::FontOptions(fs,juce::Font::bold));
            while(fs>9.0f*u && juce::GlyphArrangement::getStringWidth(font,t)>dest.getWidth()-10*u){
                fs-=0.5f*u; font=juce::Font(juce::FontOptions(fs,juce::Font::bold)); }
            g.setFont(font);
            g.saveState(); g.reduceClipRegion(dest.toNearestInt());
            float lw=juce::GlyphArrangement::getStringWidth(font,label);
            float vw=juce::GlyphArrangement::getStringWidth(font,value);
            float tx=dest.getCentreX()- (lw+vw)/2.0f;
            g.setColour(juce::Colour(0xffd8d8dc));
            g.drawText(label,juce::Rectangle<float>(tx,dest.getY(),lw+2,dest.getHeight()),
                       juce::Justification::centredLeft);
            g.setColour(juce::Colour(0xffff7a6e));
            g.drawText(value,juce::Rectangle<float>(tx+lw,dest.getY(),vw+2,dest.getHeight()),
                       juce::Justification::centredLeft);
            g.restoreState();
        }
    }
    // ---- FINISH drawer (live, only when opened) ----
    if(drawerOpen){
        auto d=R(945,138,300,332); // red numbers box: EXACT meter box, replaces meters
        g.setColour(juce::Colour(0xff5a1010)); g.fillRoundedRectangle(d,10*u); // RED box
        g.setColour(juce::Colour(0xff8a1a1a)); g.drawRoundedRectangle(d,10*u,2*u);
        const char* stem[3]={"MAIN","SHOW (vocal)","INST"};
        juce::String rows[7]={
            "FINISH checks: "+juce::String(proc.qcCount.load())
                +"  LUFS "+juce::String(proc.lufs.load(),1)+" (target -13)"
                +"  TP "+juce::String(proc.outLevel.load(),1)+"  GR "+juce::String(proc.grDb.load(),1)+" (glue 1-2)",
            "Stem pass: "+juce::String(stem[(int)get("stempass")])+"   (tap to change)",
            juce::String("A/B loudness match: ")+(get("loudmatch")>0.5f?"ON":"OFF (raw)")+"   (click)",
            juce::String("Ceiling override: ")+(get("ceiloverride")>0.5f?"ON":"OFF - delivery owns it")+"   (click)",
            "Override ceiling: "+juce::String(get("ceiling"),1)+" dB (step; std -0.8/-0.3)",
            "Export: bounce from your DAW at STREAM -0.8 / CLUB -0.3.",
            "POCKET "+juce::String(get("pocket"),1)+"  WEIGHT "+juce::String(get("weight"),1)
                +"  COLOR "+juce::String(get("color"),1)+"  (LEARN/profile driven)"};
        g.setColour(juce::Colours::white);
        for(int i=0;i<7;i++){ float fs=13.5f*u;
            auto font=juce::Font(juce::FontOptions(fs));
            while(fs>8.0f*u && juce::GlyphArrangement::getStringWidth(font,rows[i])>sx(262)){
                fs-=0.5f*u; font=juce::Font(juce::FontOptions(fs)); }
            g.setFont(font);
            g.saveState(); g.reduceClipRegion(R(961,144+i*47,268,40).toNearestInt());
            g.drawText(rows[i],R(963,144+i*47,266,40),juce::Justification::left);
            g.restoreState(); }
    }
    // ---- PRO STANDARDS card: HIS black card, exact 8 lines.
    // ONLY on orange FINISH press, never auto after LEARN. Tap -> drawer. ----
    if(standardsVisible){
        // Black pro box: EXACT meter box (945,138,300x332), replaces
        // meters one-for-one. Never middle, never EQ, never knobs.
        auto d=R(945,138,300,332);
        g.setColour(juce::Colour(0xff101010)); g.fillRoundedRectangle(d,14*u);
        g.setColour(juce::Colour(0xff2c2c2c)); g.drawRoundedRectangle(d,14*u,1.5f*u);
        float tx=sx(965), tw=sx(262);
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(17*u, juce::Font::bold)));
        g.saveState(); g.reduceClipRegion(d.toNearestInt());
        g.drawText(juce::String::fromUTF8("FINAL BOSS \u2014 PRO STANDARDS"),
                   juce::Rectangle<float>(tx,sy(150),tw,sy(28)), juce::Justification::left);
        struct Seg{const char* t; bool bold;};
        struct Line{Seg segs[4]; int n;};
        const Line lines[8]={
            {{{"LUFS target: ",false},{"-13",true},{" streaming",false}},3},
            {{{"Ceiling: ",false},{"-0.8 dBTP",true},{" STREAM / -0.3 CLUB",false}},3},
            {{{"Glue compression: ",false},{"1\u20132 dB",true},{" GR, slow attack",false}},3},
            {{{"Mud cut: ",false},{"200\u2013300 Hz",true},{" dynamic",false}},3},
            {{{"Mono bass: ",false},{"below 90 Hz",true}},2},
            {{{"High-pass: ",false},{"20\u201330 Hz",true}},2},
            {{{"Air shelf: ",false},{"12\u201316 kHz",true},{" gentle",false}},3},
            {{{"Harsh control: ",false},{"3\u20137 kHz",true},{" dynamic",false}},3}};
        float y=192;
        for(int i=0;i<8;i++){
            float x=tx;
            for(int j=0;j<lines[i].n;j++){
                auto f=juce::Font(juce::FontOptions(13.5f*u, lines[i].segs[j].bold?juce::Font::bold:juce::Font::plain));
                g.setFont(f); g.setColour(juce::Colours::white);
                juce::String t=juce::String::fromUTF8(lines[i].segs[j].t);
                float w=juce::GlyphArrangement::getStringWidth(f,t);
                g.drawText(t, juce::Rectangle<float>(x,sy(y),w+4*u,sy(26)), juce::Justification::left);
                x+=w;
            }
            y+=33; // 8 lines end ~456, meter-box bottom 470
        }
        g.restoreState();
    }
}
