#include "PluginEditor.h"
#include <cmath>
using namespace juce;
static const Colour BG(0xff141414), PANEL(0xff0c0c0c), PANEL2(0xff1b1b1b), EDGE(0xff3d3d3d),
  RED(0xffe01a1a), ORANGE(0xffff7a00), AMBER(0xffffb347), TXT(0xfff2f2f2), DIM(0xff9a9a9a);
MasterLNF::MasterLNF(){ setColour(Slider::textBoxTextColourId,AMBER); setColour(Slider::textBoxBackgroundColourId,Colour(0x00000000));
 setColour(Slider::textBoxOutlineColourId,Colour(0x00000000)); setColour(ComboBox::backgroundColourId,Colour(0xff24100a));
 setColour(ComboBox::textColourId,AMBER); setColour(ComboBox::outlineColourId,RED); }
static float zeroPosFor(const String& id){
    static const std::map<String,float> zp = {
      {"inputGain",0.5f},{"outputGain",0.5f},{"aiMatch",0.0f},{"intensity",0.0f},
      {"lowCut",0.0f},{"bass",0.5f},{"mid",0.5f},{"hiCut",1.0f},
      {"threshold",1.0f},{"ratio",0.0f},{"attack",0.0f},{"release",0.0f},{"makeup",0.0f},
      {"driveAmt",0.0f},{"air",0.0f},{"driveMix",0.0f},{"monoXover",0.0f},{"balance",0.5f},
      {"ceiling",1.0f},{"limThr",1.0f},{"limRelease",0.0f},{"softClip",0.0f} };
    auto it=zp.find(id); return it!=zp.end()?it->second:0.5f;
}
void MasterLNF::drawRotarySlider(Graphics&g,int x,int y,int w,int h,float pos,float start,float end,Slider&slider)
{
  auto r=Rectangle<float>((float)x,(float)y,(float)w,(float)h).reduced(2);
  float d=jmin(r.getWidth(),r.getHeight()); auto c=r.getCentre();
  Rectangle<float> disc(c.x-d/2,c.y-d/2,d,d);
  g.setColour(Colour(0xff050505)); g.fillEllipse(disc.expanded(2));
  // tick marks at min / centre / max so position reads at a glance
  for (float t : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f})
  {
    float a=start+t*(end-start);
    Point<float> t1(c.x+std::sin(a)*(d/2-1),c.y-std::cos(a)*(d/2-1));
    Point<float> t2(c.x+std::sin(a)*(d/2+3),c.y-std::cos(a)*(d/2+3));
    g.setColour(t==0.5f?AMBER:DIM); g.drawLine(t1.x,t1.y,t2.x,t2.y,t==0.5f?3.0f:2.0f);
  }
  // thick arc track + bright value arc
  Path track; track.addCentredArc(c.x,c.y,d/2-4,d/2-4,0,start,end,true);
  g.setColour(Colour(0xff4a0d0d)); g.strokePath(track,PathStrokeType(7));
  float zeroAng=start+zeroPosFor(slider.getName())*(end-start);
  float curAng=start+pos*(end-start);
  Path val; val.addCentredArc(c.x,c.y,d/2-4,d/2-4,0,jmin(zeroAng,curAng),jmax(zeroAng,curAng),true);
  g.setColour(RED); g.strokePath(val,PathStrokeType(7,PathStrokeType::curved,PathStrokeType::rounded));
  // knob body gradient
  ColourGradient grad(Colour(0xff555555),disc.getTopLeft(),Colour(0xff0a0a0a),disc.getBottomRight(),false);
  g.setGradientFill(grad); g.fillEllipse(disc.reduced(d*0.15f));
  g.setColour(Colour(0xff888888)); g.drawEllipse(disc.reduced(d*0.15f),2.0f);
  // BIG pointer: centre hub to rim, white core with orange edge + rim dot
  float ang=start+pos*(end-start);
  Point<float> p2(c.x+std::sin(ang)*d*0.34f,c.y-std::cos(ang)*d*0.34f);
  g.setColour(ORANGE); g.drawLine(c.x,c.y,p2.x,p2.y,7.0f);
  g.setColour(Colours::white); g.drawLine(c.x,c.y,p2.x,p2.y,3.0f);
  g.setColour(ORANGE); g.fillEllipse(p2.x-5,p2.y-5,10,10);
  g.setColour(Colours::white); g.drawEllipse(p2.x-5,p2.y-5,10,10,2.0f);
  g.setColour(Colour(0xff111111)); g.fillEllipse(c.x-4,c.y-4,8,8);
  g.setColour(AMBER); g.drawEllipse(c.x-4,c.y-4,8,8,1.5f);
}
Label* MasterLNF::createSliderTextBox(Slider&slider)
{
  auto* l=new Label();
  l->setFont(FontOptions(15,Font::bold));
  l->setJustificationType(Justification::centred);
  l->setColour(Label::textColourId,AMBER);
  l->setColour(Label::backgroundColourId,Colour(0xcc000000));
  l->setColour(Label::outlineColourId,Colour(0xff5a2a10));
  l->setEditable(false,true,false);
  slider.addAndMakeVisible(l);
  return l;
}
void MasterLNF::drawLinearSlider(Graphics&g,int x,int y,int w,int h,float sliderPos,float,float,Slider::SliderStyle,Slider&)
{
  auto track=Rectangle<float>((float)x,(float)y+h/2-4,(float)w,8);
  g.setColour(Colour(0xff2a2a2a)); g.fillRoundedRectangle(track,4);
  g.setColour(ORANGE); g.fillRoundedRectangle(track.withWidth(jmax(0.0f,sliderPos-x)),4);
  g.setColour(Colour(0xff111111)); g.fillRoundedRectangle(sliderPos-7,(float)y+2,14,(float)h-4,3);
  g.setColour(AMBER); g.drawRoundedRectangle(sliderPos-7,(float)y+2,14,(float)h-4,3,1.5f);
}
void MasterLNF::drawToggleButton(Graphics&g,ToggleButton&b,bool,bool)
{
  auto r=b.getLocalBounds().toFloat().reduced(2); bool on=b.getToggleState();
  if(b.getButtonText().startsWith("LEARN")){
    // Big clear LEARN button, top centre. Text carries state from editor timer.
    g.setColour(on?RED:Colour(0xff2a0d0d)); g.fillRoundedRectangle(r,12);
    g.setColour(on?ORANGE:RED); g.drawRoundedRectangle(r,12,3.5f);
    String t=b.getButtonText();
    String main=t.upToFirstOccurrenceOf("|",false,false);
    String sub=t.fromFirstOccurrenceOf("|",false,false);
    g.setColour(Colours::white); g.setFont(FontOptions(30,Font::bold));
    g.drawText(main,r.withHeight(38).translated(0,4),Justification::centred);
    g.setColour(on?Colours::white:AMBER); g.setFont(FontOptions(14,Font::bold));
    g.drawText(sub,r.withTrimmedTop(42),Justification::centred);
  } else if(b.getButtonText()=="BYPASS"){
    auto d=Rectangle<float>(r.getCentreX()-24,r.getY(),48,48);
    g.setColour(on?RED:Colour(0xff2a0d0d)); g.fillEllipse(d);
    g.setColour(on?Colours::white:RED); g.drawEllipse(d.reduced(9),3);
    g.drawLine(d.getCentreX(),d.getY()+8,d.getCentreX(),d.getCentreY(),3.5f);
    g.setColour(TXT); g.setFont(FontOptions(12,Font::bold));
    g.drawText("BYPASS",r.withTrimmedTop(50),Justification::centred);
  } else {
    g.setColour(on?Colour(0xff5a1408):Colour(0xff1c1c1c)); g.fillRoundedRectangle(r,5);
    g.setColour(on?ORANGE:EDGE); g.drawRoundedRectangle(r,5,1.5f);
    g.setColour(on?AMBER:TXT); g.setFont(FontOptions(13,Font::bold));
    g.drawText(b.getButtonText(),r,Justification::centred);
  }
}
void MasterLNF::drawComboBox(Graphics&g,int w,int h,bool,int,int,int,int,ComboBox&box)
{
  auto r=Rectangle<float>(0,0,(float)w,(float)h);
  g.setColour(Colour(0xff24100a)); g.fillRoundedRectangle(r,4);
  g.setColour(RED); g.drawRoundedRectangle(r,4,1);
  juce::ignoreUnused(box); // combo's own label draws text
  Path tri; tri.addTriangle((float)w-16,h/2-3.0f,(float)w-6,h/2-3.0f,(float)w-11,h/2+4.0f);
  g.fillPath(tri);
}
float MasterAIEditor::param(const char*id) const { auto*v=proc.apvts.getRawParameterValue(id); return v?v->load():0; }
void MasterAIEditor::addKnob(const char*id,Rectangle<int>b,bool big)
{
  auto c=std::make_unique<Ctl>(); c->bounds=b;
  c->slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  c->slider.setName(id);
  { // zero line: clean-default value points straight up on every knob
    float zp = zeroPosFor (id);
    float range = MathConstants<float>::pi * 1.5f; // 270 degrees
    c->slider.setRotaryParameters (-zp * range, (1.0f - zp) * range, true);
  }
  c->slider.setTextBoxStyle(Slider::TextBoxBelow,false,big?96:72,big?22:20);
  c->slider.setNumDecimalPlacesToDisplay(1);
  c->slider.setLookAndFeel(&lnf); addAndMakeVisible(c->slider);
  c->attach=std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(proc.apvts,id,c->slider);
  ctls[id]=std::move(c);
}
void MasterAIEditor::addHSlider(const char*key,const char*id,Rectangle<int>b)
{
  auto c=std::make_unique<Ctl>(); c->bounds=b;
  c->slider.setSliderStyle(Slider::LinearHorizontal);
  c->slider.setTextBoxStyle(Slider::NoTextBox,false,0,0);
  c->slider.setNumDecimalPlacesToDisplay(0); c->slider.setLookAndFeel(&lnf);
  addAndMakeVisible(c->slider);
  c->attach=std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(proc.apvts,id,c->slider);
  ctls[key]=std::move(c);
}
MasterAIEditor::MasterAIEditor(MasterAIProcessor&p):AudioProcessorEditor(&p),proc(p)
{
  // Header
  addKnob("inputGain",{1002,34,86,86},false); addKnob("outputGain",{1118,34,86,86},false);
  // 1 AI Calibration
  addKnob("aiMatch",{42,518,96,104},true); addKnob("intensity",{148,518,96,104},true);
  // 2 EQ small knobs
  addKnob("lowCut",{282,632,54,72},false); addKnob("bass",{342,632,54,72},false);
  addKnob("mid",{402,632,54,72},false); addKnob("hiCut",{462,632,54,72},false);
  // 3 Dynamics
  addKnob("threshold",{540,512,96,104},true); addKnob("ratio",{652,512,96,104},true);
  addKnob("attack",{548,634,56,60},false); addKnob("release",{618,634,56,60},false); addKnob("makeup",{688,634,56,60},false);
  // 4 Drive
  addKnob("driveAmt",{795,500,86,98},true);
  addKnob("air",{782,642,54,70},false); addKnob("driveMix",{848,642,54,70},false);
  // 5 Width
  addHSlider("width","width",{936,528,150,42});
  addHSlider("monoSlider","monoXover",{936,592,150,34});
  addKnob("monoXover",{946,640,56,70},false); addKnob("balance",{1022,640,56,70},false);
  // 6 Limiter
  addKnob("ceiling",{1150,512,100,104},true);
  addKnob("limThr",{1128,642,56,70},false); addKnob("limRelease",{1194,642,56,70},false); addKnob("softClip",{1260,642,56,70},false);
  addAndMakeVisible(bypassBtn); bypassBtn.setLookAndFeel(&lnf);
  bypassAttach=std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts,"bypass",bypassBtn);
  addAndMakeVisible(learnBtn); learnBtn.setLookAndFeel(&lnf);
  learnBtn.setButtonText("LEARN|PRESS, THEN PLAY");
  learnAttach=std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts,"learn",learnBtn);
  learnBtn.onClick=[this]{ proc.requestLearn(learnBtn.getToggleState()); };
  addAndMakeVisible(defaultBtn);
  defaultBtn.setColour(TextButton::buttonColourId,Colour(0xff1c1c1c));
  defaultBtn.setColour(TextButton::textColourOffId,AMBER);
  defaultBtn.setColour(ComboBox::outlineColourId,RED);
  defaultBtn.onClick=[this]{ proc.resetToDefault(); };
  addAndMakeVisible(tubeBtn); tubeBtn.setLookAndFeel(&lnf);
  tubeAttach=std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts,"tubeTape",tubeBtn);
  profileBox.addItemList({"Commercial Master","Modern Pop","Dynamic","Warm Tape"},1);
  presetBox.addItemList({"AI MASTER - Clean","AI MASTER - Modern Master","AI MASTER - Loud","AI MASTER - Warm"},1);
  for(auto*b:{&profileBox,&presetBox}){b->setLookAndFeel(&lnf);addAndMakeVisible(*b);}
  profileAttach=std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts,"profile",profileBox);
  presetAttach=std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts,"preset",presetBox);
  presetBox.onChange=[this]{ proc.applyPreset(presetBox.getSelectedItemIndex()); };
  dummyLabel.setText("MASTER AI",dontSendNotification); addChildComponent(dummyLabel);
  setResizable(true,true); setSize(1360,765); startTimerHz(30);
}
MasterAIEditor::~MasterAIEditor(){ stopTimer(); setLookAndFeel(nullptr);
  for(auto&kv:ctls) kv.second->slider.setLookAndFeel(nullptr);
  bypassBtn.setLookAndFeel(nullptr); tubeBtn.setLookAndFeel(nullptr); learnBtn.setLookAndFeel(nullptr);
  profileBox.setLookAndFeel(nullptr); presetBox.setLookAndFeel(nullptr); }
void MasterAIEditor::timerCallback()
{
  updateLearnText();
  repaint();
}
void MasterAIEditor::updateLearnText()
{
  int st=proc.mLearnState.load();
  String t;
  if (st==1) t="LEARN ARMED|PRESS PLAY - 25s";
  else if (st==2) t="LEARNING "+String((int)std::ceil(proc.mLearnRemain.load()))+"s|LISTENING "+String((int)(proc.mLearnProgress.load()*100))+"%";
  else if (st==3) t="LEARNED|TAP OFF / ON TO RE-LEARN";
  else t="LEARN|PRESS, THEN PLAY";
  if (learnBtn.getButtonText()!=t) learnBtn.setButtonText(t);
}
void MasterAIEditor::resized()
{
  float sx=getWidth()/1360.0f, sy=getHeight()/765.0f;
  auto R=[&](Rectangle<int>b){return Rectangle<int>((int)(b.getX()*sx),(int)(b.getY()*sy),(int)(b.getWidth()*sx),(int)(b.getHeight()*sy));};
  for(auto&kv:ctls) kv.second->slider.setBounds(R(kv.second->bounds));
  bypassBtn.setBounds(R({1246,30,86,92})); learnBtn.setBounds(R({462,30,190,78})); defaultBtn.setBounds(R({660,30,118,78})); tubeBtn.setBounds(R({786,614,120,22}));
  profileBox.setBounds(R({62,682,160,26})); presetBox.setBounds(R({930,118,300,24}));
}
static void panel(Graphics&g,Rectangle<float>r,const String&title="")
{
  g.setColour(PANEL2); g.fillRoundedRectangle(r,10);
  g.setColour(EDGE); g.drawRoundedRectangle(r,10,1.5f);
  g.setColour(RED); g.fillRoundedRectangle(r.getCentreX()-90,r.getY(),180,4,2);
  if(title.isNotEmpty()){g.setColour(TXT);g.setFont(FontOptions(15,Font::bold));
    g.drawText(title,r.withHeight(28).translated(0,4),Justification::centred);}
}
static void label(Graphics&g,const String&t,Rectangle<float>r,float sz=12,Colour c=TXT,bool bold=true)
{ g.setColour(c); g.setFont(FontOptions(sz,bold?Font::bold:Font::plain)); g.drawText(t,r,Justification::centred); }
void MasterAIEditor::paint(Graphics&g)
{
  updateLearnText(); // keep LEARN button state text live even between timer ticks
  float sx=getWidth()/1360.0f, sy=getHeight()/765.0f;
  g.fillAll(BG); g.saveState(); g.addTransform(AffineTransform::scale(sx,sy));
  // header panel
  panel(g,{10,8,1340,138});
  // crown (vector)
  Path crown; crown.startNewSubPath(38,108); crown.lineTo(30,52); crown.lineTo(62,82); crown.lineTo(82,38);
  crown.lineTo(102,82); crown.lineTo(134,52); crown.lineTo(126,108); crown.closeSubPath();
  ColourGradient cg(RED,80,40,Colour(0xff5a0808),80,112,false); g.setGradientFill(cg); g.fillPath(crown);
  g.setColour(ORANGE); g.strokePath(crown,PathStrokeType(2));
  g.fillRoundedRectangle(38,112,88,10,4);
  g.setColour(TXT); g.setFont(FontOptions(46,Font::bold)); g.drawText("MASTER AI",Rectangle<float>(150,30,320,54),Justification::centredLeft);
  label(g,"AI-ASSISTED MUSIC MASTERING STUDIO  v3.8",{152,86,320,20},12,DIM);
  // WILL IT WORK box with live waveform
  Rectangle<float> will{786,34,100,72};
  g.setColour(Colour(0xff180604)); g.fillRoundedRectangle(will,8); g.setColour(RED); g.drawRoundedRectangle(will,8,1.5f);
  { int st=proc.mLearnState.load();
    if (st==2) { label(g,String((int)std::ceil(proc.mLearnRemain.load()))+"s",will.withHeight(40),32,ORANGE);
                 label(g,"LEARNING "+String((int)(proc.mLearnProgress.load()*100))+"%",will.withTrimmedTop(42),14,AMBER); }
    else if (st==1) { label(g,"ARMED",will.withHeight(40),26,ORANGE); label(g,"PRESS PLAY",will.withTrimmedTop(42),14,AMBER); }
    else if (st==3) { label(g,"LEARNED",will.withHeight(40),19,Colour(0xff35d435)); label(g,"KNOBS SET",will.withTrimmedTop(42),14,AMBER); }
    else { label(g,"WILL IT",will.withHeight(34),24,ORANGE); label(g,"WORK?",will.withTrimmedTop(34),24,ORANGE); } }
  // learn progress bar under LEARN button
  { Rectangle<float> bar{462,114,316,12}; g.setColour(Colour(0xff2a0d0d)); g.fillRoundedRectangle(bar,6);
    float pr=proc.mLearnProgress.load();
    if (pr>0) { g.setColour(ORANGE); g.fillRoundedRectangle(bar.withWidth(bar.getWidth()*pr),6); }
    g.setColour(RED); g.drawRoundedRectangle(bar,6,1.2f); }
  // header wave icon live
  { Path w1,w2; for(int i=0;i<90;++i){float x=894+i; float v=proc.mWaveL[i%128].load(), v2=proc.mWaveR[i%128].load();
      float y1=62-v*20,y2=82-v2*16; i?w1.lineTo(x,y1):w1.startNewSubPath(x,y1); i?w2.lineTo(x,y2):w2.startNewSubPath(x,y2);}
    g.setColour(RED);g.strokePath(w1,PathStrokeType(2)); g.setColour(AMBER);g.strokePath(w2,PathStrokeType(2)); }
  label(g,"INPUT GAIN",{988,8,114,20},14); label(g,"OUTPUT GAIN",{1104,8,114,20},14);
  // top panels
  panel(g,{18,156,588,292},"AI NEURAL LEARNING & FREQUENCY PROFILING");
  panel(g,{614,156,356,292},"AI LEARNING METRICS");
  panel(g,{978,156,364,292},"STEREO & TRANSIENT LEARNING GRID");
  // spectrum graph (live)
  Rectangle<float> spec{36,196,360,226};
  g.setColour(Colour(0xff120303)); g.fillRoundedRectangle(spec,6); g.setColour(Colour(0xff442222)); g.drawRoundedRectangle(spec,6,1);
  for(int i=1;i<6;++i){g.setColour(Colour(0xff331818));g.drawHorizontalLine((int)(spec.getY()+i*spec.getHeight()/6),spec.getX(),spec.getRight());}
  for(int i=1;i<8;++i){g.setColour(Colour(0xff331818));g.drawVerticalLine((int)(spec.getX()+i*spec.getWidth()/8),spec.getY(),spec.getBottom());}
  { Path fill,line; fill.startNewSubPath(spec.getX(),spec.getBottom());
    for(int b=0;b<24;++b){float mag=proc.mSpectrum[b].load();
      float db=Decibels::gainToDecibels(jmax(1e-6f,mag)); float norm=jlimit(0.0f,1.0f,(db+70)/70);
      float x=spec.getX()+b*(spec.getWidth()-8)/23+4, y=spec.getBottom()-norm*(spec.getHeight()-18)-4;
      fill.lineTo(x,y); b?line.lineTo(x,y):line.startNewSubPath(x,y);}
    fill.lineTo(spec.getRight(),spec.getBottom()); fill.closeSubPath();
    g.setColour(Colour(0x55e01a1a)); g.fillPath(fill); g.setColour(ORANGE); g.strokePath(line,PathStrokeType(2.4f)); }
  label(g,"20 Hz    50    100    200    500    1K    3K    5K    10K    20 kHz",{36,424,360,16},10,DIM,false);
  // neural nodes lit by spectrum bands
  { Point<float> nodes[20]; int idx=0;
    for(int col=0;col<4;++col) for(int row=0;row<5;++row) nodes[idx++]={438.0f+col*42,232.0f+row*42+(col%2)*10};
    for(int i=0;i<20;++i) for(int j=i+1;j<20;++j) if(std::abs(i/5-j/5)==1){
      float a=proc.mSpectrum[(i*7)%24].load(); g.setColour(RED.withAlpha(jlimit(0.08f,0.7f,a*2)));
      g.drawLine(nodes[i].x,nodes[i].y,nodes[j].x,nodes[j].y,1); }
    for(int i=0;i<20;++i){float a=jlimit(0.15f,1.0f,proc.mSpectrum[(i*5)%24].load()*3);
      g.setColour(ORANGE.withAlpha(a)); g.fillEllipse(nodes[i].x-6,nodes[i].y-6,12,12);
      g.setColour(AMBER); g.drawEllipse(nodes[i].x-6,nodes[i].y-6,12,12,1.2f);} }
  // metrics
  float learned=proc.mLearned.load();
  { Rectangle<float> ring{648,206,128,128};
    g.setColour(Colour(0xff3a1408)); g.drawEllipse(ring,9);
    Path arc; arc.addCentredArc(ring.getCentreX(),ring.getCentreY(),60,60,0,-MathConstants<float>::pi*0.75f,
      -MathConstants<float>::pi*0.75f+MathConstants<float>::twoPi*0.75f*learned/100,true);
    g.setColour(ORANGE); g.strokePath(arc,PathStrokeType(9,PathStrokeType::curved,PathStrokeType::rounded));
    label(g,String((int)learned)+"%",ring.withHeight(44).translated(0,34),34,TXT);
    label(g,"LEARNED",ring.withHeight(20).translated(0,80),12,AMBER); }
  float crest=proc.mCrestDb.load();
  label(g,"LEARNING SIGNATURE:",{792,208,168,16},11,DIM); label(g,crest>12?"MODERN POP / DYNAMIC":"DENSE / LOUD",{792,226,168,18},12,RED);
  label(g,"RESONANCE DETECTION:",{792,254,168,16},11,DIM); label(g,proc.mOutPeak.load()>0.02?"ACTIVE":"LISTENING",{792,272,168,18},12,RED);
  label(g,"DYNAMIC DENSITY:",{792,300,168,16},11,DIM);
  label(g,String(crest,1)+" dB Crest",{792,318,168,18},13,TXT);
  { // TEACH WHY: measured numbers + why the knobs moved there
    Rectangle<float> box{632,352,322,84}; g.setColour(Colour(0xff180604));g.fillRoundedRectangle(box,6);
    g.setColour(ORANGE);g.drawRoundedRectangle(box,6,1.5f);
    int st=proc.mLearnState.load();
    auto line=[&](const String&t,float y,float sz,Colour c){ label(g,t,{box.getX()+8,y,box.getWidth()-16,18},sz,c); };
    if (st==0) { int pi=jlimit(0,3,(int)std::round(param("preset")));
                 const char* names[]={"CLEAN","MODERN","LOUD","WARM"};
                 const char* tells[]={"Gentle + open. Extra clean, light touch.",
                   "Balanced master. Punch + polish.",
                   "Pushed loud. Comp + limiter working hard.",
                   "Bass up, highs rolled, tube warmth."};
                 line(String("PRESET: ")+names[pi]+" - "+tells[pi],box.getY()+6,12.5f,ORANGE);
                 line("DEFAULT = all zero. LEARN learns to preset.",box.getY()+28,12.5f,TXT);
                 line("Press LEARN, then play 25s. Knobs turn.",box.getY()+50,12.5f,DIM); }
    else if (st==1) { line("LEARN ARMED - PRESS PLAY",box.getY()+8,15,ORANGE);
                 line("Listening starts on play. 25 seconds.",box.getY()+34,13,TXT); }
    else {
      line("MEASURED: RMS "+String(proc.mMeasRmsDb.load(),1)+"dB  PEAK "+String(proc.mMeasPeakDb.load(),1)
           +"dB  CREST "+String(proc.mMeasCrestDb.load(),1),box.getY()+4,12.5f,AMBER);
      line("BASS "+String((int)proc.mMeasLowPct.load())+"%  MID "+String((int)proc.mMeasMidPct.load())
           +"%  HIGH "+String((int)proc.mMeasHighPct.load())+"%  SIDE "+String((int)proc.mMeasSidePct.load())+"%",
           box.getY()+24,12.5f,TXT);
      line("WHY: BASS "+String(param("bass"),1)+"dB  AIR "+String(param("air"),1)
           +"dB  THR "+String(param("threshold"),1)+"  MAKEUP +"+String(param("makeup"),1),
           box.getY()+44,12.5f,TXT);
      line(st==3?"Ceiling -1.0dB: loud, never clipping.":"Knobs moving to measured numbers...",
           box.getY()+64,12.5f, st==3?Colour(0xff35d435):DIM);
    } }
  // stereo grid: vectorscope from L/R waveform
  Rectangle<float> vec{994,196,160,160}, tr{1166,196,160,160};
  for(auto r:{vec,tr}){g.setColour(Colour(0xff120303));g.fillRoundedRectangle(r,6);g.setColour(Colour(0xff442222));g.drawRoundedRectangle(r,6,1);}
  g.setColour(Colour(0xff553311)); g.drawEllipse(vec.reduced(18),1); g.drawEllipse(vec.reduced(48),1);
  { Path p; for(int i=0;i<128;++i){float l=proc.mWaveL[i].load(),r=proc.mWaveR[i].load();
      float x=vec.getCentreX()+(l-r)*52, y=vec.getCentreY()-(l+r)*52;
      i?p.lineTo(x,y):p.startNewSubPath(x,y);} g.setColour(ORANGE); g.strokePath(p,PathStrokeType(1.8f)); }
  { Path p; float corr=proc.mCorr.load(); for(int i=0;i<=60;++i){float t=i/60.0f*2-1;
      float x=tr.getCentreX()+t*64, y=tr.getCentreY()-std::sin(t*MathConstants<float>::pi*0.5f)*corr*62;
      i?p.lineTo(x,y):p.startNewSubPath(x,y);} g.setColour(AMBER); g.strokePath(p,PathStrokeType(2.2f)); }
  { Rectangle<float> wv{994,366,160,62}; g.setColour(Colour(0xff120303));g.fillRoundedRectangle(wv,6);
    Path p; for(int i=0;i<128;++i){float x=wv.getX()+4+i*(wv.getWidth()-8)/127, y=wv.getCentreY()-proc.mWaveL[i].load()*26;
      i?p.lineTo(x,y):p.startNewSubPath(x,y);} g.setColour(ORANGE);g.strokePath(p,PathStrokeType(1.6f)); }
  { Rectangle<float> pc{1166,366,160,62}; g.setColour(Colour(0xff180604));g.fillRoundedRectangle(pc,6);g.setColour(EDGE);g.drawRoundedRectangle(pc,6,1);
    label(g,"PHASE CORRELATION",pc.withHeight(20).translated(0,6),11,DIM);
    float corr=proc.mCorr.load(); label(g,String(corr>=0?"+":"")+String(corr,2)+(corr>0.5?" (STABLE)":""),pc.withHeight(26).translated(0,28),15,AMBER); }
  // bottom sections
  struct Sec{Rectangle<float>r;const char*t;};
  Sec secs[]={{{18,458,238,272},"1. AI CALIBRATION"},{{264,458,252,272},"2. EQ"},{{524,458,238,272},"3. DYNAMICS"},
              {{770,458,142,272},"4. DRIVE"},{{920,458,172,272},"5. WIDTH"},{{1100,458,242,272},"6. LIMITER"}};
  for(auto&s:secs) panel(g,s.r,s.t);
  label(g,"AI MATCH",{38,634,104,20},15); label(g,"INTENSITY",{144,634,104,20},15);
  label(g,"PROFILE:",{62,662,160,16},11,DIM);
  // EQ curve live from params
  { Rectangle<float> eq{282,498,216,118}; g.setColour(Colour(0xff120303));g.fillRoundedRectangle(eq,6);
    g.setColour(Colour(0xff442222));g.drawRoundedRectangle(eq,6,1);
    auto dbAt=[&](float f){ float db=0;
      db-=12/(1+std::pow(f/jmax(20.0f,param("lowCut")),2));               // low cut
      db+=param("bass")/(1+std::pow(f/120.0f,2));                          // bass shelf
      db+=param("mid")*std::exp(-std::pow(std::log2(f/1000.0f),2));       // mid bell
      db+=param("air")/(1+std::pow(12000.0f/f,2));                         // air shelf
      db-=14/(1+std::pow(jmax(8000.0f,param("hiCut"))/f,2)); return db; };
    Path p; for(int i=0;i<=80;++i){float f=20*std::pow(1000.0f,i/80.0f);
      float x=eq.getX()+4+i*(eq.getWidth()-8)/80, y=eq.getCentreY()-dbAt(f)*3.2f;
      i?p.lineTo(x,y):p.startNewSubPath(x,y);}
    g.setColour(ORANGE);g.strokePath(p,PathStrokeType(2.4f));
    for(float f:{60.0f,200.0f,1000.0f,6000.0f}){float x=eq.getX()+4+std::log10(f/20)/3*(eq.getWidth()-8);
      float y=eq.getCentreY()-dbAt(f)*3.2f; g.setColour(RED);g.fillEllipse(x-6,y-6,12,12);
      g.setColour(AMBER);g.drawEllipse(x-6,y-6,12,12,1.5f);}
    label(g,"20    200    500    1k    5k    10K  20Hz",{282,618,216,14},9,DIM,false); }
  label(g,"LOW CUT",{276,704,66,16},12); label(g,"BASS",{336,704,66,16},12);
  label(g,"MID",{396,704,66,16},12); label(g,"HI CUT",{456,704,66,16},12);
  label(g,"THRESHOLD",{536,616,104,18},14); label(g,"RATIO",{648,616,104,18},14);
  label(g,"ATTACK",{542,694,68,15},12); label(g,"RELEASE",{612,694,68,15},12); label(g,"MAKEUP",{682,694,68,15},12);
  // GR dots live
  { float gr=-proc.mGrDb.load(); for(int i=0;i<10;++i){bool lit=gr>i*1.2f;
      g.setColour(lit?RED:Colour(0xff3a1414)); g.fillEllipse(566.0f+i*17,716,9,9);} }
  label(g,"DRIVE",{788,596,100,16},14);
  label(g,"AIR EXCITE",{770,712,78,16},12); label(g,"MIX",{842,712,66,16},12);
  label(g,"VB",{928,500,30,16},11,DIM); label(g,String((int)param("width"))+"/88",{1036,500,52,16},12,AMBER);
  label(g,"WIDTH",{936,572,150,16},11); label(g,"MONO CROSSOVER  "+String((int)param("monoXover"))+" Hz",{936,628,150,14},10);
  label(g,"MONO",{946,712,56,12},9); label(g,"MID/SIDE",{1016,712,68,12},9);
  label(g,"CEILING",{1146,616,108,18},15);
  label(g,"THRESHOLD",{1118,712,76,15},11); label(g,"RELEASE",{1188,712,68,15},11); label(g,"SOFT CLIP",{1252,712,72,15},11);
  // limiter meter live segmented
  { Rectangle<float> m{1288,484,22,126}; float pk=proc.mOutPeak.load();
    float db=Decibels::gainToDecibels(jmax(1e-6f,pk)); float norm=jlimit(0.0f,1.0f,(db+30)/30);
    for(int i=0;i<24;++i){float y=m.getBottom()-(i+1)*(m.getHeight()/24);
      bool lit=(i/24.0f)<norm; g.setColour(lit?(i>20?RED:i>16?AMBER:Colour(0xff35d435)):Colour(0xff222222));
      g.fillRect(m.getX(),y,m.getWidth(),m.getHeight()/24-1.5f);}
    label(g,"0",{1312,482,22,12},9,DIM); label(g,"-30",{1312,598,26,12},9,DIM); }
  // footer
  { int st=proc.mLearnState.load();
    String status = st==1 ? "STATUS: LEARN ARMED - PRESS PLAY (25s)"
                  : st==2 ? "STATUS: LEARNING "+String((int)std::ceil(proc.mLearnRemain.load()))+"s LEFT - KNOBS MOVING"
                  : st==3 ? "STATUS: LEARNED - KNOBS SET FROM YOUR SONG"
                          : "STATUS: LEARN READY - PRESS LEARN, THEN PLAY";
    label(g,status,{18,736,640,18},13,AMBER); }
  label(g,"MASTER AI  v3.8  Native VST3",{1080,736,262,18},11,DIM);
  g.restoreState();
}
