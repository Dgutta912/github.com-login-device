#include "PluginEditor.h"
#include "BinaryData.h"
using namespace juce;

// Pictured disc only, rotated about its centre inside a circular mask.
// At angle 0 nothing extra shows: the face underneath is the picture itself.
void OnlyFinalBossEditor::Knob::paint(Graphics& g){
    float norm=(float)valueToProportionOfLength(getValue());
    // Pictured pointer sits at the DEFAULT value: at default the disc
    // is exact pictured art (angle 0); turning rotates from pictured.
    float ang=(norm-def.defNorm)*(def.bipolar?4.71239f:2.35619f);
    if(std::abs(ang)<0.001f) return;
    auto b=getLocalBounds().toFloat();
    float cx=b.getCentreX(), cy=b.getCentreY(), r=b.getWidth()*0.5f-1.0f;
    Graphics::ScopedSaveState save(g);
    Path clip; clip.addEllipse(cx-r,cy-r,r*2,r*2);
    g.reduceClipRegion(clip);
    g.addTransform(AffineTransform::rotation(ang,cx,cy));
    // Whole face aligned so this disc sits under the component;
    // the circular clip keeps only the pictured disc pixels.
    float s=b.getWidth()/(float)(def.r*2);
    g.drawImage(face,Rectangle<float>(cx-def.cx*s,cy-def.cy*s,
                                      geo::faceW*s,geo::faceH*s));
}

// Buttons over pictured art: only the pictured button pixels light
// up (brightened pictured crop) or dim when state differs from pictured.
void OnlyFinalBossEditor::Btn::paintButton(Graphics& g,bool,bool){
    if(!stateFn||!face.isValid()) return;
    bool active=stateFn();
    if(active==picturedLit) return; // exact pictured art shows through
    Image crop=face.getClippedImage(native).createCopy();
    float f=active?1.9f:0.42f;
    Image::BitmapData bd(crop,Image::BitmapData::readWrite);
    for(int y=0;y<bd.height;y++){ auto*row=bd.getLinePointer(y);
        for(int x=0;x<bd.width;x++){ auto*p=row+x*bd.pixelStride;
            for(int ch=0;ch<3;ch++) p[ch]=(uint8)jmin(255,(int)(p[ch]*f)); } }
    g.drawImage(crop,getLocalBounds().toFloat());
}
OnlyFinalBossEditor::Btn* OnlyFinalBossEditor::addBtn(Rectangle<int> native,
        std::function<void()> onClick,bool picturedLit,std::function<bool()> stateFn){
    auto b=std::make_unique<Btn>(); b->clickFn=onClick;
    b->face=face; b->native=native; b->picturedLit=picturedLit; b->stateFn=stateFn;
    b->afterClick=[this]{ for(auto&x:btns) x->repaint(); for(auto&k:knobs) k->repaint(); };
    b->setWantsKeyboardFocus(false);
    addAndMakeVisible(*b);
    btns.push_back(std::move(b)); btnNative.push_back(native);
    return btns.back().get(); }

OnlyFinalBossEditor::OnlyFinalBossEditor(OnlyFinalBossProcessor& p)
    : AudioProcessorEditor(p), proc(p) {
    face=ImageCache::getFromMemory(BinaryData::face_png,BinaryData::face_pngSize);
    jassert(face.getWidth()==geo::faceW&&face.getHeight()==geo::faceH);
    setResizable(true,true);
    setResizeLimits(960,540,1440,810); // fits 2017 Air (1440x900) in LUNA
    setSize(1200,675); // default fits screen, face scaled exact
    getConstrainer()->setFixedAspectRatio((double)geo::faceW/geo::faceH);
    for(int i=0;i<5;i++) teachBox[i].section=i;
    for(auto& kd: geo::knobs){
        auto k=std::make_unique<Knob>(); k->face=face; k->def=kd;
        k->setSliderStyle(Slider::RotaryVerticalDrag);
        k->setTextBoxStyle(Slider::NoTextBox,false,0,0);
        k->setRotaryParameters(-2.356f,2.356f,true);
        addAndMakeVisible(*k);
        knobAtt.push_back(std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(
            proc.apvts,kd.id,*k));
        knobs.push_back(std::move(k)); }
    auto tog=[this](const char*id){ return [this,id]{
        auto*par=proc.apvts.getParameter(id);
        par->setValueNotifyingHost(par->getValue()>0.5f?0.0f:1.0f); }; };
    auto setChoice=[this](const char*id,int v){ return [this,id,v]{
        auto*par=proc.apvts.getParameter(id); par->setValueNotifyingHost(par->convertTo0to1((float)v)); }; };
    auto st=[this](const char*id){ return [this,id]{
        return proc.apvts.getRawParameterValue(id)->load()>0.5f; }; };
    auto stEq=[this](const char*id,int v){ return [this,id,v]{
        return (int)proc.apvts.getRawParameterValue(id)->load()==v; }; };
    const char* onIds[5]={"analog_on","dyn_on","eq_on","delay_on","reverb_on"};
    for(int i=0;i<5;i++)
        addBtn(geo::onSwitch[i],tog(onIds[i]),true,st(onIds[i]));
    // Tape/Tube: pictured dot+word only, wired invisibly
    addBtn({92,716,150,44},setChoice("analog_voice",0),false,stEq("analog_voice",0));
    addBtn({238,716,150,44},setChoice("analog_voice",1),true,stEq("analog_voice",1));
    // Dynamics buttons (pictured dark)
    auto dragAmt=[this](const char*id){ return [this,id](float dy){
        auto*par=proc.apvts.getParameter(id);
        float v=proc.apvts.getRawParameterValue(id)->load();
        par->setValueNotifyingHost(par->convertTo0to1(jlimit(0.0f,100.0f,v+dy*0.5f))); }; };
    addBtn({458,620,96,56},tog("dyn_gate_on"),false,st("dyn_gate_on"))
        ->onDragDelta=dragAmt("dyn_gate_amt");   // click toggle, drag amount
    addBtn({566,620,122,56},tog("dyn_deess_on"),false,st("dyn_deess_on"))
        ->onDragDelta=dragAmt("dyn_deess_amt");
    addBtn({698,620,96,56},tog("dyn_focus"),false,st("dyn_focus"));
    // EQ modes (pictured: HOLD lit)
    const Rectangle<int> modeRect[4]={{848,316,174,62},{1030,316,168,62},
                                      {848,386,174,62},{1030,386,168,62}};
    for(int m=0;m<4;m++) addBtn(modeRect[m],setChoice("eq_mode",m),m==0,stEq("eq_mode",m));
    // Delay sync (pictured: 1/4 and 1/8 lit)
    const Rectangle<int> syncRect[3]={{1252,624,110,54},{1368,624,106,54},{1480,624,108,54}};
    for(int s2=1;s2<=3;s2++) addBtn(syncRect[s2-1],setChoice("delay_sync",s2),s2<=2,stEq("delay_sync",s2));
    // Reverb type (pictured: Hall lit)
    const Rectangle<int> revRect[3]={{1646,624,112,54},{1766,624,108,54},{1880,624,108,54}};
    for(int t=0;t<3;t++) addBtn(revRect[t],setChoice("reverb_type",t),t==1,stEq("reverb_type",t));
    // Preset arrows / A/B / power / bypass: wired invisibly only
    addBtn({768,82,62,68},[this]{cyclePreset(-1);});
    addBtn({1238,82,62,68},[this]{cyclePreset(1);});
    addBtn({1728,28,84,42},[this]{toggleAB();});
    addBtn({1824,28,64,42},[this]{ auto p=proc.currentParams();   // pictured undo arrow
        if(copyPaste.undoRestore(p)) proc.applyParams(p,true); });
    addBtn({1896,28,64,42},[this]{ presetIndex=0;                 // pictured gear = default reset
        proc.applyParams(gutta::Params{},false); });
    addBtn({1912,78,104,100},tog("bypass"));
    addBtn({1702,1082,146,42},tog("bypass"));
    // Out trim: invisible slider over pictured track, pictured thumb stays
    outSlider=std::make_unique<HiddenSlider>();
    outSlider->setSliderStyle(Slider::LinearHorizontal);
    outSlider->setTextBoxStyle(Slider::NoTextBox,false,0,0);
    outSlider->setWantsKeyboardFocus(false);
    addAndMakeVisible(*outSlider);
    outAtt=std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts,"out_trim",*outSlider);
    resized();
    // No timer: face static, knob sliders update their own pictured
    // disc when their value changes. Wire only.
}
OnlyFinalBossEditor::~OnlyFinalBossEditor(){}

void OnlyFinalBossEditor::resized(){
    float s=scale();
    for(size_t i=0;i<knobs.size();i++){ auto&kd=geo::knobs[i];
        knobs[i]->setBounds((int)std::lround((kd.cx-kd.r)*s),(int)std::lround((kd.cy-kd.r)*s),
                            (int)std::lround(kd.r*2*s),(int)std::lround(kd.r*2*s)); }
    for(size_t i=0;i<btns.size();i++) btns[i]->setBounds(scaled(btnNative[i]));
    if(outSlider) outSlider->setBounds(scaled({1405,148,340,28}));
}
void OnlyFinalBossEditor::cyclePreset(int dir){
    struct Preset{const char*name;gutta::Params p;};
    static std::vector<Preset> presets;
    if(presets.empty()){
        gutta::Params d; presets.push_back({"FINAL BOSS DEFAULT",d});
        gutta::Params a=d;a.analog_drive=3;a.analog_warmth=2;a.dyn_comp=4;a.eq_mode=1;a.eq_air=2;
        a.delay_mix=18;a.delay_ducking=50;a.reverb_mix=16; presets.push_back({"HOOK UPFRONT",a});
        gutta::Params b=d;b.dyn_comp=6;b.dyn_deess_on=true;b.eq_mode=2;b.eq_air=3;
        b.delay_mix=12;b.delay_sync=3;b.reverb_mix=10;b.reverb_type=0; presets.push_back({"VERSE EXACT",b});
        gutta::Params c=d;c.analog_drive=5;c.analog_voice=0;c.dyn_comp=5;c.eq_mode=3;c.eq_air=5;
        c.delay_mix=25;c.delay_feedback=45;c.reverb_mix=22;c.reverb_type=2; presets.push_back({"SHARP PLATE",c});
    }
    presetIndex=(presetIndex+dir+(int)presets.size())%(int)presets.size();
    proc.applyParams(presets[(size_t)presetIndex].p,true); // preserve IN trim
}
void OnlyFinalBossEditor::toggleAB(){
    if(!slotsInit){ slotA=proc.currentParams(); slotB=slotA; slotsInit=true; }
    if(!onB){ slotA=proc.currentParams(); proc.applyParams(slotB,true); onB=true; }
    else { slotB=proc.currentParams(); proc.applyParams(slotA,true); onB=false; }
}
void OnlyFinalBossEditor::teachClick(int section,Point<int> pos){
    auto box=scaled(geo::teach[section]);
    auto& tb=teachBox[section];
    // Invisible copy zone, top-right corner of the teach box:
    // click copy, shift-click paste, alt-click undo
    Rectangle<int> zone(box.getRight()-(int)(52*scale()),box.getY(),
                        (int)(52*scale()),(int)(52*scale()));
    if(zone.contains(pos)){
        const char* cards[5]={"analog","dynamics","eq","delay","reverb"};
        auto mods=ModifierKeys::getCurrentModifiers();
        if(mods.isAltDown()){ auto p=proc.currentParams();
            if(copyPaste.undoRestore(p)) proc.applyParams(p,true); }
        else if(mods.isShiftDown()){ auto p=proc.currentParams();
            copyPaste.clipboard=SystemClipboard::getTextFromClipboard().toStdString();
            if(copyPaste.paste(p)) proc.applyParams(p,true); }
        else SystemClipboard::copyTextToClipboard(copyPaste.copy(proc.currentParams(),cards[section])); return; }
    if(tb.state==gutta::TeachState::Question){
        int midY=box.getY()+box.getHeight()*55/100;
        tb.pick(pos.y<midY?0:1); return; }
    if(tb.state==gutta::TeachState::Reason){
        int btnY=box.getBottom()-(int)(52*scale());
        if(pos.y>btnY){ // LEARN | APPLY row
            if(pos.x<box.getCentreX()){
                if(proc.learnArmed.load()){ proc.learnArmed.store(false);
                    lastProposal=proc.analyzer.propose(); haveProposal=true; }
                else { proc.analyzer.prepare(proc.sampleRate); proc.learnArmed.store(true); }
            } else if(haveProposal){ auto p=proc.currentParams();
                p.in_trim=lastProposal.inTrim; p.dyn_gate_amt=lastProposal.gateAmt;
                p.dyn_deess_amt=lastProposal.deessAmt; p.dyn_comp=lastProposal.compAmt;
                proc.applyParams(p,false); } return; } }
    tb.tap();
}
void OnlyFinalBossEditor::paint(Graphics& g){
    // FACE EXACT PERIOD: the picture itself, exact, scaled to fit.
    // Pictured knob discs rotate (pictured pixels only).
    // Nothing else shows — every box, no exceptions.
    g.drawImage(face,getLocalBounds().toFloat());
}
void OnlyFinalBossEditor::mouseDown(const MouseEvent& e){
    for(int i=0;i<5;i++) if(scaled(geo::teach[i]).contains(e.getPosition())){
        teachClick(i,e.getPosition()); return; }
    AudioProcessorEditor::mouseDown(e);
}
