#include "PluginEditor.h"
FinalBossEditor::FinalBossEditor (FinalBossProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    title.setText ("GUTTA FINAL BOSS", juce::dontSendNotification);
    title.setFont (juce::Font (24.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title); addAndMakeVisible (status);
    status.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    const char* ids[6]={"pocket","punch","weight","color","push","ceiling"};
    const char* names[6]={"POCKET","PUNCH","WEIGHT","COLOR","PUSH","CEILING"};
    for (int i=0;i<6;i++){
        labels[i].setText (names[i], juce::dontSendNotification);
        labels[i].setJustificationType (juce::Justification::centred);
        labels[i].setColour (juce::Label::textColourId, juce::Colours::white);
        addAndMakeVisible (labels[i]);
        sliders[i].setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        sliders[i].setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 20);
        sliders[i].setColour (juce::Slider::rotarySliderFillColourId, juce::Colours::red);
        addAndMakeVisible (sliders[i]);
        att[i]=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, ids[i], sliders[i]);
    }
    for (int i=0;i<7;i++) presetBox.addItem (FinalBossProcessor::presetNames[i], i+1);
    presetBox.setSelectedId ((int)proc.apvts.getRawParameterValue("preset")->load()+1, juce::dontSendNotification);
    presetBox.onChange=[this]{ proc.applyPreset (presetBox.getSelectedId()-1); };
    addAndMakeVisible (presetBox);
    learnBtn.onClick=[this]{ proc.startLearn(); };
    addAndMakeVisible (learnBtn);
    abBtn.setClickingTogglesState (true);
    abBtn.onClick=[this]{
        if (auto* par=proc.apvts.getParameter("ab"))
            par->setValueNotifyingHost (abBtn.getToggleState()?1.0f:0.0f); };
    addAndMakeVisible (abBtn);
    const char* mon[5]={"MAIN","MONO","PHONE","CAR","DELTA"};
    for(int i=0;i<5;i++) monitorBox.addItem(mon[i],i+1);
    monitorBox.setSelectedId(1,juce::dontSendNotification);
    monitorBox.onChange=[this]{ if(auto*par=proc.apvts.getParameter("monitor")) par->setValueNotifyingHost(par->convertTo0to1((float)(monitorBox.getSelectedId()-1))); };
    addAndMakeVisible(monitorBox);
    deliveryBox.addItem("STREAM -1.0",1); deliveryBox.addItem("CLUB -0.3",2);
    deliveryBox.setSelectedId(1,juce::dontSendNotification);
    deliveryBox.onChange=[this]{ if(auto*par=proc.apvts.getParameter("delivery")) par->setValueNotifyingHost(par->convertTo0to1((float)(deliveryBox.getSelectedId()-1))); };
    addAndMakeVisible(deliveryBox);
    stemBox.addItem("MAIN",1); stemBox.addItem("SHOW",2); stemBox.addItem("INST",3);
    stemBox.setSelectedId(1,juce::dontSendNotification);
    stemBox.onChange=[this]{ if(auto*par=proc.apvts.getParameter("stempass")) par->setValueNotifyingHost(par->convertTo0to1((float)(stemBox.getSelectedId()-1))); };
    addAndMakeVisible(stemBox);
    setSize (1120,630); setResizable (true,true);
    setResizeLimits (560,315,1400,788);
    startTimerHz (20);
}
FinalBossEditor::~FinalBossEditor(){ stopTimer(); }
void FinalBossEditor::timerCallback()
{
    // LEARN glide: knobs move smoothly to learned targets
    if (proc.learnReady.load()){
        const char* ids[6]={"pocket","punch","weight","color","push","ceiling"};
        bool done=true;
        for(int i=0;i<6;i++){
            float cur=proc.apvts.getRawParameterValue(ids[i])->load();
            float tgt=proc.learnTarget[i].load();
            float nxt=cur+(tgt-cur)*0.12f;
            if (std::abs(tgt-cur)>0.02f) done=false; else nxt=tgt;
            if(auto*par=proc.apvts.getParameter(ids[i])) par->setValueNotifyingHost(par->convertTo0to1(nxt));
        }
        if(done) proc.learnReady.store(false);
    }
    int ls=proc.learnState.load();
    juce::String s = ls==1?"LEARN: LISTENING..." : ls==2?"READY - LEARNED! FINISHED" : ls==3?"LEARN: NO SIGNAL - play the song" : "LEARN READY";
    s += "   LUFS " + juce::String(proc.lufs.load(),1)
       + "   OUT " + juce::String(proc.outLevel.load(),1) + " dB"
       + "   GR " + juce::String(proc.grDb.load(),1) + " dB";
    if (proc.confidence.load()>=0) s += "   CONFIDENCE " + juce::String((int)proc.confidence.load()) + "%";
    status.setText (s, juce::dontSendNotification);
}
void FinalBossEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff14161a));
    g.setColour (juce::Colours::red); g.fillRect (0,58,getWidth(),2);
    // live lanes: 4 formations from band energies
    auto area=juce::Rectangle<float>(40,80,(float)getWidth()-80,240);
    g.setColour (juce::Colour (0xff0a0c10)); g.fillRoundedRectangle(area,8);
    const juce::Colour cols[4]={juce::Colours::cyan,juce::Colour(0xfffff2d8),juce::Colours::red,juce::Colours::grey};
    const char* names[4]={"VOX","DRUMS","808","MUSIC"};
    for(int lane=0;lane<4;lane++){
        juce::Path path;
        float baseY=area.getY()+40+lane*55;
        for(int i=0;i<24;i++){
            float db=proc.bands[i].load();
            float h=juce::jlimit(0.0f,36.0f,(db+70)*0.55f);
            float wob = lane==1 ? ((i*37)%11-5)*1.6f : std::sin(i*0.7f+lane)*4.0f;
            float x=area.getX()+70+i*(area.getWidth()-90)/23.0f;
            float y=baseY-h*(lane==2? (1.0f-i/30.0f):1.0f)+wob*0.3f;
            if(i==0) path.startNewSubPath(x,y); else path.lineTo(x,y);
        }
        g.setColour(cols[lane]); g.strokePath(path,juce::PathStrokeType(2.0f));
        g.drawText(names[lane],(int)area.getX()+8,(int)baseY-22,56,20,juce::Justification::left);
    }
}
void FinalBossEditor::resized()
{
    title.setBounds(40,14,420,36); status.setBounds(40,340,getWidth()-80,24);
    presetBox.setBounds(480,16,220,32); learnBtn.setBounds(720,16,110,32); abBtn.setBounds(850,16,150,32);
    monitorBox.setBounds(40,372,160,28); deliveryBox.setBounds(220,372,180,28); stemBox.setBounds(420,372,140,28);
    int kw=(getWidth()-80)/6;
    for(int i=0;i<6;i++){
        labels[i].setBounds(40+i*kw,420,kw,22);
        sliders[i].setBounds(40+i*kw+10,445,kw-20,150);
    }
    repaint();
}
