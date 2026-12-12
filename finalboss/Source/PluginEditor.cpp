#include "PluginEditor.h"
#include "FaceImage.h"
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
static juce::String knobText (FinalBossProcessor& p,int i){
    float v=p.apvts.getRawParameterValue(knobId[i])->load();
    if(i==0) return "TONE: "+juce::String(v>=0?"+":"")+juce::String(v,1);
    if(i==2) return "WIDTH: "+juce::String((int)std::round(v))+"%";
    if(i==3) return "CLIP: +"+juce::String(v,1)+" dB";
    return juce::String(knobName[i])+": "+juce::String(v,1); }

FinalBossEditor::FinalBossEditor (FinalBossProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    juce::MemoryOutputStream mos;
    juce::Base64::convertFromBase64 (mos, faceJpgBase64);
    face = juce::ImageFileFormat::loadFrom (mos.getData(), mos.getDataSize());
    setSize (1120,630); setResizable (true,true);
    setResizeLimits (672,378,1344,756);
    startTimerHz (20);
}
FinalBossEditor::~FinalBossEditor(){ stopTimer(); }
void FinalBossEditor::resized(){ repaint(); }
void FinalBossEditor::timerCallback()
{
    if (proc.learnReady.load()){
        const char* ids[9]={"pocket","punch","weight","color","push","ceiling","tone","width","clip"};
        bool done=true;
        for(int i=0;i<9;i++){
            float cur=proc.apvts.getRawParameterValue(ids[i])->load();
            float tgt=proc.learnTarget[i].load();
            float nxt=cur+(tgt-cur)*0.12f;
            if (std::abs(tgt-cur)>(i==7?0.5f:0.02f)) done=false; else nxt=tgt;
            if(auto*par=proc.apvts.getParameter(ids[i])) par->setValueNotifyingHost(par->convertTo0to1(nxt));
        }
        if(done) proc.learnReady.store(false);
    }
    // meter peak-hold so bars stay filled like his picture, decay slow
    dispTp   = juce::jmax (proc.outLevel.load(), dispTp   - 0.12f);
    dispLufs = juce::jmax (proc.lufs.load(),     dispLufs - 0.08f);
    dispGr   = juce::jmin (proc.grDb.load(),     dispGr   + 0.08f);
    int lsNow=proc.learnState.load();
    if(lsNow!=prevLearnState){ if(lsNow==2) standardsDismissed=false; prevLearnState=lsNow; repaint(); }
    if (proc.audioActive.load() || lsNow==1 || proc.learnReady.load()) repaint();
}
static void setParam (FinalBossProcessor& p,const char* id,float v){
    if(auto*par=p.apvts.getParameter(id)) par->setValueNotifyingHost(par->convertTo0to1(v)); }

void FinalBossEditor::mouseDown (const juce::MouseEvent& e)
{
    auto pos=e.position;
    auto hit=[&](float x,float y,float w,float h){ return R(x,y,w,h).contains(pos); };
    // pro standards card: tap to dismiss
    if (proc.learnState.load()==2 && !standardsDismissed && hit(422,28,500,700)){
        standardsDismissed=true; repaint(); return; }
    // drawer rows first
    if (drawerOpen && hit(820,120,470,300)){
        float ry=(pos.y-sy(120))/sy(42);
        int row=(int)ry;
        if(row==1){ int s=((int)proc.apvts.getRawParameterValue("stempass")->load()+1)%3; setParam(proc,"stempass",(float)s); }
        else if(row==2){ bool lm=proc.apvts.getRawParameterValue("loudmatch")->load()>0.5f; setParam(proc,"loudmatch",lm?0:1); }
        else if(row==3){ bool o=proc.apvts.getRawParameterValue("ceiloverride")->load()>0.5f; setParam(proc,"ceiloverride",o?0:1); }
        else if(row==4){ float c=proc.apvts.getRawParameterValue("ceiling")->load(); c=c>=-0.31f?-2.0f:c+0.3f; setParam(proc,"ceiling",c); }
        repaint(); return;
    }
    for(int i=0;i<5;i++) if(hit(knobX[i]-62,585,124,140)){
        dragKnob=i; dragStartY=pos.y; dragStartVal=knobNorm(proc,i); return; }
    if(hit(540,68,250,36)){ // profile pill: menu = input type + vibe presets
        juce::PopupMenu m;
        m.addItem(1,"2-TRACK+VOX (auto)"); m.addItem(2,"FULL MIX (auto)"); m.addItem(3,"STEMS");
        // No preset picking: LEARN auto-detects what the song needs.
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
            [this](int r){ if(r>=1&&r<=3) setParam(proc,"profile",(float)(r-1));
                           else if(r>=10) proc.applyPreset(r-10); repaint(); });
        return; }
    if(hit(800,68,92,36)){ proc.startLearn(); repaint(); return; }
    if(hit(1065,70,70,32)){ bool ab=proc.apvts.getRawParameterValue("ab")->load()>0.5f;
        setParam(proc,"ab",ab?0:1); repaint(); return; }
    if(hit(1155,68,120,36)){ drawerOpen=!drawerOpen; repaint(); return; }
    if(hit(182,488,72,30)){ int mon=((int)proc.apvts.getRawParameterValue("monitor")->load()+1)%5;
        setParam(proc,"monitor",(float)mon); repaint(); return; }
    if(hit(1095,488,155,30)){ int d=(int)proc.apvts.getRawParameterValue("delivery")->load();
        setParam(proc,"delivery",d?0:1); repaint(); return; }
}
void FinalBossEditor::mouseDoubleClick (const juce::MouseEvent& e){
    if(R(182,488,72,30).contains(e.position)){ setParam(proc,"monitor",0); repaint(); } }
void FinalBossEditor::mouseDrag (const juce::MouseEvent& e){
    if(dragKnob>=0){ setKnobNorm(proc,dragKnob,dragStartVal+(dragStartY-e.position.y)/180.0f); repaint(); } }


void FinalBossEditor::paint (juce::Graphics& g)
{
    // XEROX: his full picture literal. Live only inside his boxes:
    // EQ curve, meter bars, knob pointers/values, changed-state text.
    if(face.isValid()) g.drawImage(face,getLocalBounds().toFloat());
    else g.fillAll(juce::Colour(0xff14161a));
    auto get=[&](const char* id){ return proc.apvts.getRawParameterValue(id)->load(); };
    float u=sx(1.0f);
    auto coverText=[&](juce::Rectangle<float> r, juce::Colour bg, const juce::String& t,
                       juce::Colour fg, float fs, bool bold=false){
        g.setColour(bg); g.fillRoundedRectangle(r,5*u);
        g.setColour(fg); g.setFont(juce::Font(fs*u,bold?juce::Font::bold:juce::Font::plain));
        g.drawText(t,r,juce::Justification::centred); };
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
        ls==1?"LISTEN":ls==2?"LEARNED":"NO SIGNAL",juce::Colours::white,13,true);
    if(proc.qcCount.load()!=2)
        coverText(R(1237,75,25,22),juce::Colour(0xfff5a94b),juce::String(proc.qcCount.load()),
                  juce::Colours::black,13,true);
    // A/B dot only if original
    if(get("ab")>0.5f){ g.setColour(juce::Colour(0xffffaa00)); g.fillEllipse(R(1072,76,20,20)); }
    // MONITOR / DELIVERY only if changed from painted MAIN / STREAM
    if((int)get("monitor")!=0){ const char* mon[5]={"MAIN","MONO","PHONE","CAR","DELTA"};
        coverText(R(184,490,68,26),juce::Colour(0xffa01818),mon[(int)get("monitor")],juce::Colours::white,12,true); }
    if((int)get("delivery")!=0)
        coverText(R(1097,490,151,26),juce::Colour(0xffa01818),"CLUB - -0.3 dBTP",juce::Colours::white,12,true);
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
    // ---- knob pointers/values only when moved from painted ----
    const float paintedNorm[5]={0.62f,0.64f,0.56f,0.233f,0.52f};
    const char* paintedText[5]={"TONE: +1.2","PUNCH: 6.4","WIDTH: 112%","CLIP: +2.8 dB","PUSH: 5.2"};
    for(int i=0;i<5;i++){
        float norm=knobNorm(proc,i);
        if(std::abs(norm-paintedNorm[i])>0.004f){
            float cx=sx(knobX[i]), cy=sy(641), r=sx(50);
            // HIS KNOB UNTOUCHED: no halo, no arc, no spokes, no repaint.
            // Only the painted pointer is covered with one tiny line in knob-face
            // colour, and one tiny pointer inside the knob shows the new value.
            float ang=(-135.0f+270.0f*norm)*juce::MathConstants<float>::pi/180.0f;
            const float paintedAngle[5]={-3,18,20,35,2}; // measured from his pixels
            float oldAng=paintedAngle[i]*juce::MathConstants<float>::pi/180.0f;
            auto tinyPtr=[&](float a,juce::Colour c,float w,float r0,float r1){
                g.setColour(c); juce::Path pp;
                pp.startNewSubPath(cx+std::sin(a)*r*r0,cy-std::cos(a)*r*r0);
                pp.lineTo(cx+std::sin(a)*r*r1,cy-std::cos(a)*r*r1);
                g.strokePath(pp,juce::PathStrokeType(w*u,juce::PathStrokeType::curved,juce::PathStrokeType::rounded)); };
            if(face.isValid()){ // erase painted tick with colours sampled
                // from HIS knob right beside the tick, radius by radius
                auto wp=[&](float a,float rr){ return juce::Point<float>(
                    cx+std::sin(a)*r*rr, cy-std::cos(a)*r*rr); };
                for(float rr=0.38f;rr<=0.90f;rr+=0.035f){
                    float sa=oldAng+0.48f; // sample 27deg away, same radius
                    int px=(int)(knobX[i]+std::sin(sa)*50.0f*rr);
                    int py=(int)(641.0f-std::cos(sa)*50.0f*rr);
                    g.setColour(face.getPixelAt(px,py));
                    juce::Path seg; seg.startNewSubPath(wp(oldAng-0.10f,rr));
                    seg.lineTo(wp(oldAng+0.10f,rr));
                    g.strokePath(seg,juce::PathStrokeType(r*0.055f,
                        juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
                }
            }
            tinyPtr(ang,juce::Colour(0xffff4038),3.5f,0.52f,0.80f); // tiny pointer, inside knob
        }
        juce::String t=knobText(proc,i);
        if(t!=paintedText[i]) // cover painted value fully: no doubled numbers
            coverText(R(knobX[i]-80,692,160,32),juce::Colour(0xff131416),t,
                      juce::Colour(0xffffd9d0),15,true);
    }
    // ---- FINISH drawer (live, only when opened) ----
    if(drawerOpen){
        auto d=R(820,120,470,300);
        g.setColour(juce::Colour(0xf21a1d22)); g.fillRoundedRectangle(d,10*u);
        g.setColour(juce::Colour(0xff8a1a1a)); g.drawRoundedRectangle(d,10*u,2*u);
        const char* stem[3]={"MAIN","SHOW (vocal)","INST"};
        juce::String rows[7]={
            "FINISH - checks: "+juce::String(proc.qcCount.load())
                +"   LUFS "+juce::String(proc.lufs.load(),1)
                +"   TP "+juce::String(proc.outLevel.load(),1)+" dB   GR "+juce::String(proc.grDb.load(),1),
            "Stem pass: "+juce::String(stem[(int)get("stempass")])+"   (tap to change)",
            juce::String("A/B loudness match: ")+(get("loudmatch")>0.5f?"ON":"OFF (raw)")+"   (click)",
            juce::String("Ceiling override: ")+(get("ceiloverride")>0.5f?"ON":"OFF - delivery owns it")+"   (click)",
            "Ceiling value: "+juce::String(get("ceiling"),1)+" dB   (click to step)",
            "Export: bounce from your DAW at STREAM -1.0 / CLUB -0.3.",
            "POCKET "+juce::String(get("pocket"),1)+"  WEIGHT "+juce::String(get("weight"),1)
                +"  COLOR "+juce::String(get("color"),1)+"  (LEARN/profile driven)"};
        g.setColour(juce::Colours::white); g.setFont(juce::Font(15*u));
        for(int i=0;i<7;i++) g.drawText(rows[i],R(840,126+i*42,435,36),juce::Justification::left);
    }
    // ---- PRO STANDARDS card: HIS black card, exact 8 lines (tap to close) ----
    if(ls==2 && !standardsDismissed){
        auto d=R(422,28,500,700);
        g.setColour(juce::Colour(0xff101010)); g.fillRoundedRectangle(d,18*u);
        g.setColour(juce::Colour(0xff2c2c2c)); g.drawRoundedRectangle(d,18*u,1.5f*u);
        float tx=sx(464), tw=sx(416);
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(43*u, juce::Font::bold)));
        g.drawText(juce::String::fromUTF8("FINAL BOSS \u2014 PRO"), juce::Rectangle<float>(tx,sy(58),tw,sy(54)), juce::Justification::left);
        g.drawText("STANDARDS", juce::Rectangle<float>(tx,sy(112),tw,sy(54)), juce::Justification::left);
        // exact lines, bold numbers like his picture
        struct Seg{const char* t; bool bold;};
        struct Line{Seg segs[4]; int n; bool wrap;};
        const Line lines[8]={
            {{{"LUFS target: ",false},{"-14",true},{" streaming",false}},3,false},
            {{{"Ceiling: ",false},{"-1.0 dBTP",true},{" STREAM / -0.3 CLUB",false}},3,false},
            {{{"Glue compression: ",false},{"1\u20132 dB",true},{" GR, slow",false}},3,true},
            {{{"Mud cut: ",false},{"200\u2013300 Hz",true},{" dynamic",false}},3,false},
            {{{"Mono bass: ",false},{"below 90 Hz",true}},2,false},
            {{{"High-pass: ",false},{"20\u201330 Hz",true}},2,false},
            {{{"Air shelf: ",false},{"12\u201316 kHz",true},{" gentle",false}},3,false},
            {{{"Harsh control: ",false},{"3\u20137 kHz",true},{" dynamic",false}},3,false}};
        float y=196;
        for(int i=0;i<8;i++){
            float x=tx;
            for(int j=0;j<lines[i].n;j++){
                auto f=juce::Font(juce::FontOptions(26*u, lines[i].segs[j].bold?juce::Font::bold:juce::Font::plain));
                g.setFont(f); g.setColour(juce::Colours::white);
                juce::String t=juce::String::fromUTF8(lines[i].segs[j].t);
                float w=juce::GlyphArrangement::getStringWidth(f,t);
                g.drawText(t, juce::Rectangle<float>(x,sy(y),w+4*u,sy(36)), juce::Justification::left);
                x+=w;
            }
            y+=36;
            if(lines[i].wrap){ // "attack" wraps like his card
                g.setFont(juce::Font(juce::FontOptions(26*u, juce::Font::plain)));
                g.drawText("attack", juce::Rectangle<float>(tx,sy(y),tw,sy(36)), juce::Justification::left);
                y+=36;
            }
            y+=22;
        }
    }
}
