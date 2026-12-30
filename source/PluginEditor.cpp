#include "PluginEditor.h"
#include <cmath>
// Native widgets only. No image is embedded or drawn.
static const char* KNOB_IDS[6]={"rate","repeats","mix","sliceLen","decay","output"};
static const char* KNOB_NAMES[6]={"RATE","REPEATS","MIX","LENGTH","DECAY","OUTPUT"};
static const juce::Colour kRed{0xffdc1923}, kBlack{0xff0a0a0a}, kPanel{0xff161616}, kBtn{0xff1e1e1e}, kWhite{0xfff2f2f2};
static void styleBtn(juce::TextButton& b){ b.setColour(juce::TextButton::buttonColourId,kBtn); b.setColour(juce::TextButton::buttonOnColourId,kRed); b.setColour(juce::TextButton::textColourOffId,kWhite); b.setColour(juce::TextButton::textColourOnId,kWhite); }
static const char* FX_NAMES[21]={"REVERSE","STUTTER","TAPE","DEMON","ANGEL","DOUBLE","PHONE","RISE","CHOP","FREEZE","WARP","RAT-TAT","DOUBLE","THROWBACK","TIN CAN","REEL SLOW","HALO","BASEMENT","WIPE","SOLO","AUTO"};
static const char* LESSONS[6]={
 "CLASS IN SESSION 1: Hit play. Words roll in the black box first go, no typing.",
 "CLASS IN SESSION 2: Tap an effect button to select it, tap a word to put it on.",
 "CLASS IN SESSION 3: RATE and LENGTH set the chop. MIX blends dry and effected.",
 "CLASS IN SESSION 4: REPEATS subdivides the slice. DECAY feeds the tail back.",
 "CLASS IN SESSION 5: A is dry, B is effected. Compare at the same loudness.",
 "CLASS IN SESSION 6: OUTPUT trims level. Keep it out of the red."};
GuttaSlicerAudioProcessorEditor::GuttaSlicerAudioProcessorEditor(GuttaSlicerAudioProcessor& p)
 : AudioProcessorEditor(&p), audioProcessor(p) {
    setOpaque(true);
    title.setText("GUTTA SLICER",juce::dontSendNotification);
    title.setFont(juce::Font(juce::FontOptions(28.0f)).boldened());
    title.setColour(juce::Label::textColourId,kRed);
    addAndMakeVisible(title); addAndMakeVisible(meterLabel);
    meterLabel.setColour(juce::Label::textColourId,kWhite);
    meterLabel.setJustificationType(juce::Justification::centredTop);
    meterLabel.setFont(juce::Font(juce::FontOptions(16.0f)).boldened());
    levelsLabel.setText("LEVELS",juce::dontSendNotification);
    levelsLabel.setJustificationType(juce::Justification::centred);
    levelsLabel.setColour(juce::Label::textColourId,kWhite);
    addAndMakeVisible(levelsLabel);
    audioModeLabel.setText("AUDIO MODE",juce::dontSendNotification);
    audioModeLabel.setColour(juce::Label::textColourId,kWhite);
    addAndMakeVisible(audioModeLabel);
    chopLabel.setText("SET THE CHOP",juce::dontSendNotification);
    chopLabel.setJustificationType(juce::Justification::centred);
    chopLabel.setFont(juce::Font(juce::FontOptions(16.0f)).boldened());
    chopLabel.setColour(juce::Label::textColourId,kWhite);
    addAndMakeVisible(chopLabel);
    addAndMakeVisible(captionBox);
    // Words already heard (restored state / reopened editor) show at
    // once, not only after the first timer tick.
    captionBox.setWords(audioProcessor.heardWords());
    seenWordVersion=audioProcessor.wordVersion.load();
    captionBox.playPos=audioProcessor.playPosition();
    captionBox.onPaint=[this](float frac,bool erase,bool isDrag){
        if(captionBox.words.empty()) return;
        float ribbonX=(frac*float(captionBox.getWidth())-140.0f)+captionBox.ribbonOffset();
        int best=-1; float bd=1e9f;
        for(size_t i=0;i<captionBox.words.size();++i){
            float centre=captionBox.wordX[i]+captionBox.wordW[i]*0.5f;
            float d=std::abs(centre-ribbonX); if(d<bd){bd=d;best=int(i);} }
        if(best<0) return;
        double pos=captionBox.words[size_t(best)].start;
        double dur=captionBox.words[size_t(best)].end-pos;
        if(isDrag&&std::abs(pos-lastPaintPos)<0.001) return;
        lastPaintPos=isDrag?pos:-1.0;
        int move=int(audioProcessor.apvts.getRawParameterValue("move")->load());
        if(erase||move==18) audioProcessor.eraseMarkAt(pos);
        else if(move>=0){ audioProcessor.addMark(pos,move,dur);
            if(auto* ab=audioProcessor.apvts.getParameter("ab")) ab->setValueNotifyingHost(1.0f); }
        repaint(); };
    for(int i=0;i<6;++i){ auto& s=knobs[size_t(i)];
        s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow,false,84,20);
        s.setTitle(KNOB_NAMES[i]);
        s.setColour(juce::Slider::thumbColourId,kRed);
        s.setColour(juce::Slider::rotarySliderFillColourId,kRed);
        s.setColour(juce::Slider::rotarySliderOutlineColourId,juce::Colour(0xff3a3a3a));
        s.setColour(juce::Slider::backgroundColourId,kBlack);
        s.setColour(juce::Slider::textBoxTextColourId,kWhite);
        s.setColour(juce::Slider::textBoxBackgroundColourId,kBlack);
        s.setColour(juce::Slider::textBoxOutlineColourId,kRed);
        addAndMakeVisible(s);
        knobLabels[size_t(i)].setText(KNOB_NAMES[i],juce::dontSendNotification);
        knobLabels[size_t(i)].setJustificationType(juce::Justification::centred);
        knobLabels[size_t(i)].setColour(juce::Label::textColourId,kWhite);
        knobLabels[size_t(i)].setFont(juce::Font(juce::FontOptions(15.0f)).boldened());
        addAndMakeVisible(knobLabels[size_t(i)]);
        knobAtts.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts,KNOB_IDS[i],s)); }
    auto setParam=[this](const char* id,float v){
        if(auto* par=audioProcessor.apvts.getParameter(id)) par->setValueNotifyingHost(v); };
    auto setRanged=[this](const char* id,float v){
        if(auto* par=dynamic_cast<juce::RangedAudioParameter*>(audioProcessor.apvts.getParameter(id)))
            par->setValueNotifyingHost(par->convertTo0to1(v)); };
    auto getRaw=[this](const char* id){ return audioProcessor.apvts.getRawParameterValue(id)->load(); };
    presetButton.onClick=[this,getRaw,setRanged]{ setRanged("preset",float((int(getRaw("preset"))+1)%4)); };
    aButton.onClick=[setParam]{ setParam("ab",0.0f); };
    bButton.onClick=[setParam]{ setParam("ab",1.0f); };
    defaultButton.onClick=[this,setRanged,setParam]{ setRanged("rate",0.0f); setRanged("repeats",1.0f); setRanged("mix",0.0f); setRanged("sliceLen",0.01f); setRanged("decay",0.0f); setRanged("output",0.0f); setRanged("move",-1.0f); setParam("freeze",0.0f); setParam("ab",0.0f); };
    learnButton.onClick=[this]{ audioProcessor.startLearn(); };
    classButton.onClick=[this,getRaw,setParam]{
        bool open=getRaw("teachOpen")>0.5f;
        if(!open){ teachStep=0; setParam("teachOpen",1.0f); }
        else if(teachStep>=5) setParam("teachOpen",0.0f); else ++teachStep; };
    for(auto* b:{&presetButton,&aButton,&bButton,&defaultButton,&learnButton,&classButton}){ styleBtn(*b); addAndMakeVisible(*b); }
    presetButton.setButtonText("AUTO VOCAL");
    meterLabel.setText("IN\n0.00\n\nOUT\n0.00",juce::dontSendNotification);
    aButton.setColour(juce::TextButton::buttonColourId,kRed);
    learnButton.setColour(juce::TextButton::buttonColourId,kRed);
    classButton.setColour(juce::TextButton::buttonColourId,kRed);
    for(int i=0;i<21;++i){ auto& b=fxButtons[size_t(i)];
        b.setButtonText(FX_NAMES[i]); styleBtn(b);
        // FREEZE (pictured row 1) toggles like a button and is bound
        // to the freeze parameter; the rest select via "move".
        b.setClickingTogglesState(i==9);
        b.onClick=[this,i,getRaw,setRanged,setParam]{
            if(i==9&&freezeSync) return; // attachment-driven toggle
            int cur=int(getRaw("move")); bool selecting=cur!=i;
            setRanged("move",float(selecting?i:-1));
            // Writing freeze fires the ButtonAttachment, which
            // toggles FREEZE and would re-enter its onClick
            // (infinite toggle loop) without the guard.
            freezeSync=true;
            setParam("freeze",(selecting&&i==9)?1.0f:0.0f);
            freezeSync=false;
            if(selecting) setParam("ab",1.0f); };
        addAndMakeVisible(b); }
    freezeAtt=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        p.apvts,"freeze",fxButtons[9]);
    setResizable(true,true);
    if(auto* c=getConstrainer()) c->setSizeLimits(920,580,1400,900);
    setSize(1100,680); startTimerHz(24);
}
void GuttaSlicerAudioProcessorEditor::paint(juce::Graphics& g){ g.fillAll(kBlack); g.setColour(kRed); g.drawRect(getLocalBounds(),2); }
void GuttaSlicerAudioProcessorEditor::resized(){
    auto r=getLocalBounds().reduced(14);
    // Pictured layout: title / AUDIO MODE+A/B+LEARN / black word box
    // on the left, LEVELS column on the right, SET THE CHOP knobs,
    // then 11 + 10 effect buttons with CLASS bottom-right.
    auto topSection=r.removeFromTop(292);
    auto meterCol=topSection.removeFromRight(116); topSection.removeFromRight(10);
    levelsLabel.setBounds(meterCol.removeFromTop(24));
    meterLabel.setBounds(meterCol);
    title.setBounds(topSection.removeFromTop(40));
    auto top=topSection.removeFromTop(40);
    audioModeLabel.setBounds(top.removeFromLeft(104));
    presetButton.setBounds(top.removeFromLeft(190).reduced(0,2)); top.removeFromLeft(10);
    aButton.setBounds(top.removeFromLeft(54).reduced(0,2));
    bButton.setBounds(top.removeFromLeft(54).reduced(0,2)); top.removeFromLeft(10);
    defaultButton.setBounds(top.removeFromLeft(110).reduced(0,2)); top.removeFromLeft(8); learnButton.setBounds(top.reduced(0,2));
    topSection.removeFromTop(10);
    captionBox.setBounds(topSection);
    r.removeFromTop(6);
    chopLabel.setBounds(r.removeFromTop(22));
    auto knobRow=r.removeFromTop(148); int kw=knobRow.getWidth()/6;
    for(int i=0;i<6;++i){ auto cell=(i<5)?knobRow.removeFromLeft(kw):knobRow;
        knobLabels[size_t(i)].setBounds(cell.removeFromTop(20));
        knobs[size_t(i)].setBounds(cell.withSizeKeepingCentre(juce::jmin(150,cell.getWidth()),cell.getHeight())); }
    r.removeFromTop(8);
    // 22 cells: row 1 = 11 effects, row 2 = 10 effects + CLASS.
    int cols=11, rows=2, bw=r.getWidth()/cols, bh=r.getHeight()/rows;
    for(int i=0;i<22;++i){
        juce::Rectangle<int> cell(r.getX()+(i%cols)*bw, r.getY()+(i/cols)*bh, bw-5, bh-5);
        if(i<21) fxButtons[size_t(i)].setBounds(cell);
        else classButton.setBounds(cell); }
}
void GuttaSlicerAudioProcessorEditor::timerCallback(){
    audioProcessor.pollTranscribe(); audioProcessor.maybeChunkTranscribe();
    int v=audioProcessor.wordVersion.load();
    if(v!=seenWordVersion){ seenWordVersion=v; captionBox.setWords(audioProcessor.heardWords()); }
    captionBox.playPos=audioProcessor.playPosition();
    int mv=audioProcessor.markVersion.load();
    if(mv!=seenMarkVersion){ seenMarkVersion=mv; captionBox.painted.clear();
        for(int i=0;i<audioProcessor.markCount.load();++i)
            captionBox.painted.push_back({audioProcessor.marks[size_t(i)].pos.load(),audioProcessor.marks[size_t(i)].move.load()}); }
    bool teach=audioProcessor.apvts.getRawParameterValue("teachOpen")->load()>0.5f;
    captionBox.teachText=teach?LESSONS[juce::jlimit(0,5,teachStep)]:"";
    int move=int(audioProcessor.apvts.getRawParameterValue("move")->load());
    for(int i=0;i<21;++i)
        fxButtons[size_t(i)].setColour(juce::TextButton::buttonColourId,
            move==i?kRed:kBtn);
    if(fxButtons[9].getToggleState()!=(move==9))
        fxButtons[9].setToggleState(move==9,juce::dontSendNotification);
    bool bOn=audioProcessor.apvts.getRawParameterValue("ab")->load()>0.5f;
    aButton.setColour(juce::TextButton::buttonColourId,bOn?kBtn:kRed);
    bButton.setColour(juce::TextButton::buttonColourId,bOn?kRed:kBtn);
    { int pr=int(audioProcessor.apvts.getRawParameterValue("preset")->load());
      presetButton.setButtonText(pr==0?"AUTO VOCAL":"AUDIO MODE "+juce::String(pr+1)); }
    meterLabel.setText("IN\n"+juce::String(audioProcessor.inputLevel.load(),2)
        +"\n\nOUT\n"+juce::String(audioProcessor.outputLevel.load(),2),juce::dontSendNotification);
    captionBox.repaint();
}
