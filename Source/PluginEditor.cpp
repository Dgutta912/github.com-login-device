#include "PluginEditor.h"
#include "BinaryData.h"
using namespace juce;

OnlyFinalBossEditor::Btn* OnlyFinalBossEditor::addBtn(Rectangle<int> native,
        std::function<void()> onClick){
    auto b=std::make_unique<Btn>(); b->clickFn=onClick; // invisible hit area only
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
        auto k=std::make_unique<Knob>(); k->def=kd;
        k->setSliderStyle(Slider::RotaryHorizontalVerticalDrag); // drag right/up = up, left/down = back down
        k->setMouseDragSensitivity(160);
        k->setTextBoxStyle(Slider::NoTextBox,false,0,0); k->setWantsKeyboardFocus(false);
        k->setPopupDisplayEnabled(false,false,nullptr); // no value bubble drawn over plate
        k->setRotaryParameters(-2.356f,2.356f,true);
        addAndMakeVisible(*k);
        if(auto*par=proc.apvts.getParameter(kd.id))
            k->setDoubleClickReturnValue(true,par->convertFrom0to1(par->getDefaultValue()));
        if(std::string(kd.id)=="delay_time_ms") // dragging Time = Free (else sync overrides knob)
            k->onDragStart=[this]{ auto*par=proc.apvts.getParameter("delay_sync");
                par->setValueNotifyingHost(par->convertTo0to1(0.0f)); };
        knobAtt.push_back(std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(
            proc.apvts,kd.id,*k));
        knobs.push_back(std::move(k)); }
    // EQ: no component over grid; EQ knobs/modes/ON wired invisibly, plate untouched.
    auto tog=[this](const char*id){ return [this,id]{
        auto*par=proc.apvts.getParameter(id);
        par->setValueNotifyingHost(par->getValue()>0.5f?0.0f:1.0f); }; };
    auto setChoice=[this](const char*id,int v){ return [this,id,v]{
        auto*par=proc.apvts.getParameter(id); par->setValueNotifyingHost(par->convertTo0to1((float)v)); }; };
    const char* onIds[5]={"analog_on","dyn_on","eq_on","delay_on","reverb_on"};
    for(int i=0;i<5;i++)
        addBtn(geo::onSwitch[i],tog(onIds[i]));
    // Tape/Tube pictured reels
    addBtn({60,400,94,98},setChoice("analog_voice",0));
    addBtn({156,400,98,98},setChoice("analog_voice",1));
    // Dynamics buttons (pictured dark)
    auto dragAmt=[this](const char*id){ return [this,id](float dy){
        auto*par=proc.apvts.getParameter(id);
        float v=proc.apvts.getRawParameterValue(id)->load();
        par->setValueNotifyingHost(par->convertTo0to1(jlimit(0.0f,100.0f,v+dy*0.5f))); }; };
    addBtn({300,408,71,37},tog("dyn_gate_on"))
        ->onDragDelta=dragAmt("dyn_gate_amt");   // click toggle, drag amount
    addBtn({373,408,74,37},tog("dyn_deess_on"))
        ->onDragDelta=dragAmt("dyn_deess_amt");
    addBtn({450,408,75,37},tog("dyn_focus"));
    // EQ modes (pictured: HOLD lit)
    const Rectangle<int> modeRect[4]={{556,207,114,41},{676,207,110,41},
                                      {556,253,114,41},{676,253,110,41}};
    for(int m=0;m<4;m++) addBtn(modeRect[m],setChoice("eq_mode",m));
    // Delay sync (pictured: 1/4 and 1/8 lit)
    const Rectangle<int> syncRect[3]={{822,411,69,33},{894,411,71,33},{968,411,71,33}};
    for(int s2=1;s2<=3;s2++) addBtn(syncRect[s2-1],setChoice("delay_sync",s2));
    // Reverb type (pictured: Hall lit)
    const Rectangle<int> revRect[3]={{1081,411,74,33},{1156,411,72,33},{1230,411,75,33}};
    for(int t=0;t<3;t++) addBtn(revRect[t],setChoice("reverb_type",t));
    // Preset arrows / A/B / power / bypass: wired invisibly only
    addBtn({504,54,41,45},[this]{cyclePreset(-1);});
    addBtn({554,54,253,45},[this]{cyclePreset(1);}); // preset/default box: invisible tap=next, NOTHING drawn in it
    addBtn({812,54,41,45},[this]{cyclePreset(1);});
    addBtn({1134,18,55,28},[this]{toggleAB();});
    addBtn({1197,18,42,28},[this]{ auto p=proc.currentParams();   // pictured undo arrow
        if(copyPaste.undoRestore(p)) proc.applyParams(p,true); });
    addBtn({1244,18,42,28},[this]{ presetIndex=0;                 // pictured gear = default reset
        proc.applyParams(gutta::Params{},false); });
    addBtn({1250,56,59,60},tog("bypass")); // big POWER
    addBtn({1118,710,96,28},tog("bypass")); // BYPASS, same state as POWER
    addBtn({1289,18,42,28},tog("bypass")); // small top-right power, same state
    addBtn({858,54,47,45},[this]{ presetIndex=0; // pictured crown = FINAL BOSS DEFAULT
        proc.applyParams(gutta::Params{},true); });
    // Teach boxes: invisible tap/LEARN/APPLY wire over pictured box; nothing drawn.
    for(int i=0;i<5;i++){
        auto* tb=addBtn(geo::teach[i],nullptr);
        tb->clickPosFn=[this,i](Point<int> pos){
            auto box=scaled(geo::teach[i]);
            teachClick(i,box.getPosition()+pos); };
    }
    // Out trim: wired over pictured track, draws nothing (exact picture)
    outSlider=std::make_unique<OutSlider>();
    outSlider->setSliderStyle(Slider::LinearHorizontal);
    outSlider->setTextBoxStyle(Slider::NoTextBox,false,0,0);
    outSlider->setWantsKeyboardFocus(false);
    addAndMakeVisible(*outSlider);
    outAtt=std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts,"out_trim",*outSlider);
    resized();
    // No timer, no repaint visual change: plate static, wire only.
}
OnlyFinalBossEditor::~OnlyFinalBossEditor(){}

void OnlyFinalBossEditor::resized(){
    float s=scale();
    for(size_t i=0;i<knobs.size();i++){ auto&kd=geo::knobs[i];
        knobs[i]->setBounds((int)std::lround((kd.cx-kd.r)*s),(int)std::lround((kd.cy-kd.r)*s),
                            (int)std::lround(kd.r*2*s),(int)std::lround(kd.r*2*s)); }
    for(size_t i=0;i<btns.size();i++) btns[i]->setBounds(scaled(btnNative[i]));
    if(outSlider) outSlider->setBounds(scaled({922,91,230,32}));
}
void OnlyFinalBossEditor::cyclePreset(int dir){
    struct Preset{const char*name;gutta::Params p;};
    static std::vector<Preset> presets;
    if(presets.empty()){
        gutta::Params d; presets.push_back({"FINAL BOSS DEFAULT",d});
        gutta::Params a=d;a.analog_on=a.dyn_on=a.eq_on=a.delay_on=a.reverb_on=true;a.analog_drive=3;a.analog_warmth=2;a.dyn_comp=4;a.eq_mode=1;a.eq_air=2;
        a.delay_mix=18;a.delay_ducking=50;a.reverb_mix=16; presets.push_back({"HOOK UPFRONT",a});
        gutta::Params b=d;b.dyn_on=b.eq_on=b.delay_on=b.reverb_on=true;b.dyn_comp=6;b.dyn_deess_on=true;b.eq_mode=2;b.eq_air=3;
        b.delay_mix=12;b.delay_sync=3;b.reverb_mix=10;b.reverb_type=0; presets.push_back({"VERSE EXACT",b});
        gutta::Params c=d;c.analog_on=c.dyn_on=c.eq_on=c.delay_on=c.reverb_on=true;c.analog_drive=5;c.analog_voice=0;c.dyn_comp=5;c.eq_mode=3;c.eq_air=5;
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
    Rectangle<int> zone(box.getRight()-(int)(34*scale()),box.getY(),
                        (int)(34*scale()),(int)(34*scale()));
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
    { int btnY=box.getBottom()-(int)(34*scale());
      if(pos.y>btnY){ // bottom strip: LEARN (left) | APPLY (right), any state
        if(pos.x<box.getCentreX()){
            if(proc.learnArmed.load()){ proc.learnArmed.store(false);
                lastProposal=proc.analyzer.propose(); haveProposal=true; }
            else { proc.analyzer.prepare(proc.sampleRate); proc.learnArmed.store(true); }
        } else if(haveProposal){ auto p=proc.currentParams();
            p.in_trim=lastProposal.inTrim; p.dyn_gate_amt=lastProposal.gateAmt;
            p.dyn_deess_amt=lastProposal.deessAmt; p.dyn_comp=lastProposal.compAmt;
            proc.applyParams(p,false); haveProposal=false; }
        return; } }
    tb.tap();
}
void OnlyFinalBossEditor::paint(Graphics& g){
    // ZERO DRAWING: his exact plate pixels, once, scaled to fit.
    // Nothing else painted. All controls invisible hit areas.
    g.drawImage(face,getLocalBounds().toFloat());
}
void OnlyFinalBossEditor::mouseDown(const MouseEvent& e){
    for(int i=0;i<5;i++) if(scaled(geo::teach[i]).contains(e.getPosition())){
        teachClick(i,e.getPosition()); return; }
    AudioProcessorEditor::mouseDown(e);
}
