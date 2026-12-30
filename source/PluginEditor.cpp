#include "PluginEditor.h"
#include <cmath>
using namespace juce;
static const Colour BG(0xff141414), PANEL(0xff0c0c0c), PANEL2(0xff1b1b1b), EDGE(0xff3d3d3d),
  RED(0xffe01a1a), ORANGE(0xffff7a00), AMBER(0xffffb347), TXT(0xfff2f2f2), DIM(0xff9a9a9a);
MasterLNF::MasterLNF(){ setColour(Slider::textBoxTextColourId,AMBER); setColour(Slider::textBoxBackgroundColourId,Colour(0x00000000));
 setColour(Slider::textBoxOutlineColourId,Colour(0x00000000)); setColour(ComboBox::backgroundColourId,Colour(0xff24100a));
 setColour(ComboBox::textColourId,AMBER); setColour(ComboBox::outlineColourId,RED); }
void MasterLNF::drawRotarySlider(Graphics&g,int x,int y,int w,int h,float pos,float start,float end,Slider&)
{
  auto r=Rectangle<float>((float)x,(float)y,(float)w,(float)h).reduced(3);
  float d=jmin(r.getWidth(),r.getHeight()); auto c=r.getCentre();
  Rectangle<float> disc(c.x-d/2,c.y-d/2,d,d);
  g.setColour(Colour(0xff050505)); g.fillEllipse(disc.expanded(2));
  // red arc track + value arc
  Path track; track.addCentredArc(c.x,c.y,d/2-2,d/2-2,0,start,end,true);
  g.setColour(Colour(0xff4a0d0d)); g.strokePath(track,PathStrokeType(4));
  Path val; val.addCentredArc(c.x,c.y,d/2-2,d/2-2,0,start,start+pos*(end-start),true);
  g.setColour(RED); g.strokePath(val,PathStrokeType(4,PathStrokeType::curved,PathStrokeType::rounded));
  // knob body gradient
  ColourGradient grad(Colour(0xff4a4a4a),disc.getTopLeft(),Colour(0xff0a0a0a),disc.getBottomRight(),false);
  g.setGradientFill(grad); g.fillEllipse(disc.reduced(d*0.14f));
  g.setColour(EDGE); g.drawEllipse(disc.reduced(d*0.14f),1.5f);
  float ang=start+pos*(end-start);
  Point<float> p1(c.x+std::sin(ang)*d*0.20f,c.y-std::cos(ang)*d*0.20f);
  Point<float> p2(c.x+std::sin(ang)*d*0.33f,c.y-std::cos(ang)*d*0.33f);
  g.setColour(ORANGE); g.drawLine(p1.x,p1.y,p2.x,p2.y,3.5f);
  g.fillEllipse(p2.x-3,p2.y-3,6,6);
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
  if(b.getButtonText()=="BYPASS"){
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
  c->slider.setTextBoxStyle(Slider::TextBoxBelow,false,big?90:64,big?18:15);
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
  addAndMakeVisible(tubeBtn); tubeBtn.setLookAndFeel(&lnf);
  tubeAttach=std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts,"tubeTape",tubeBtn);
  profileBox.addItemList({"Commercial Master","Modern Pop","Dynamic","Warm Tape"},1);
  presetBox.addItemList({"AI MASTER - Modern Master","AI MASTER - Loud","AI MASTER - Warm","AI MASTER - Clean"},1);
  for(auto*b:{&profileBox,&presetBox}){b->setLookAndFeel(&lnf);addAndMakeVisible(*b);}
  profileAttach=std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts,"profile",profileBox);
  presetAttach=std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts,"preset",presetBox);
  dummyLabel.setText("MASTER AI",dontSendNotification); addChildComponent(dummyLabel);
  setResizable(true,true); setSize(1360,765); startTimerHz(30);
}
MasterAIEditor::~MasterAIEditor(){ stopTimer(); setLookAndFeel(nullptr);
  for(auto&kv:ctls) kv.second->slider.setLookAndFeel(nullptr);
  bypassBtn.setLookAndFeel(nullptr); tubeBtn.setLookAndFeel(nullptr);
  profileBox.setLookAndFeel(nullptr); presetBox.setLookAndFeel(nullptr); }
void MasterAIEditor::resized()
{
  float sx=getWidth()/1360.0f, sy=getHeight()/765.0f;
  auto R=[&](Rectangle<int>b){return Rectangle<int>((int)(b.getX()*sx),(int)(b.getY()*sy),(int)(b.getWidth()*sx),(int)(b.getHeight()*sy));};
  for(auto&kv:ctls) kv.second->slider.setBounds(R(kv.second->bounds));
  bypassBtn.setBounds(R({1246,30,86,92})); tubeBtn.setBounds(R({786,622,120,26}));
  profileBox.setBounds(R({62,682,160,26})); presetBox.setBounds(R({930,104,300,27}));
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
  label(g,"AI-ASSISTED MUSIC MASTERING STUDIO  v3.7",{152,86,320,20},12,DIM);
  // WILL IT WORK box with live waveform
  Rectangle<float> will{482,42,372,58};
  g.setColour(Colour(0xff180604)); g.fillRoundedRectangle(will,8); g.setColour(RED); g.drawRoundedRectangle(will,8,1.5f);
  label(g,"WILL IT WORK?",will,30,ORANGE);
  for(int side=0;side<2;++side){ Path w; float x0=side?796:496;
    for(int i=0;i<48;++i){float v=proc.mWaveL[(i*2)%128].load(); float x=x0+i, y=71-v*22; i?w.lineTo(x,y):w.startNewSubPath(x,y);}
    g.setColour(RED); g.strokePath(w,PathStrokeType(1.6f)); }
  // header wave icon live
  { Path w1,w2; for(int i=0;i<90;++i){float x=884+i; float v=proc.mWaveL[i%128].load(), v2=proc.mWaveR[i%128].load();
      float y1=62-v*20,y2=82-v2*16; i?w1.lineTo(x,y1):w1.startNewSubPath(x,y1); i?w2.lineTo(x,y2):w2.startNewSubPath(x,y2);}
    g.setColour(RED);g.strokePath(w1,PathStrokeType(2)); g.setColour(AMBER);g.strokePath(w2,PathStrokeType(2)); }
  label(g,"INPUT GAIN",{992,10,106,18},12); label(g,"OUTPUT GAIN",{1108,10,106,18},12);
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
  { Rectangle<float> box{648,362,150,62}; g.setColour(Colour(0xff180604));g.fillRoundedRectangle(box,6);
    g.setColour(EDGE);g.drawRoundedRectangle(box,6,1); label(g,"WILL IT WORK",box,17,ORANGE); }
  for(int k=0;k<2;++k) for(int i=0;i<8;++i){float a=jlimit(0.2f,1.0f,proc.mSpectrum[(i*3+k*7)%24].load()*3);
    g.setColour((k?AMBER:RED).withAlpha(a)); float x=830+k*76+(i%4)*18, y=374+(i/4)*30;
    g.fillEllipse(x,y,10,10);}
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
  label(g,"AI MATCH",{42,636,96,18},13); label(g,"INTENSITY",{148,636,96,18},13);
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
  label(g,"LOW CUT",{282,706,54,14},10); label(g,"BASS",{342,706,54,14},10);
  label(g,"MID",{402,706,54,14},10); label(g,"HI CUT",{462,706,54,14},10);
  label(g,"THRESHOLD",{540,618,96,16},12); label(g,"RATIO",{652,618,96,16},12);
  label(g,"ATTACK",{548,696,56,13},10); label(g,"RELEASE",{618,696,56,13},10); label(g,"MAKEUP",{688,696,56,13},10);
  // GR dots live
  { float gr=-proc.mGrDb.load(); for(int i=0;i<10;++i){bool lit=gr>i*1.2f;
      g.setColour(lit?RED:Colour(0xff3a1414)); g.fillEllipse(566.0f+i*17,716,9,9);} }
  label(g,"DRIVE",{792,600,92,18},13);
  label(g,"AIR EXCITE",{776,714,66,14},9); label(g,"MIX",{848,714,54,14},10);
  label(g,"VB",{928,500,30,16},11,DIM); label(g,String((int)param("width"))+"/88",{1036,500,52,16},12,AMBER);
  label(g,"WIDTH",{936,572,150,16},11); label(g,"MONO CROSSOVER  "+String((int)param("monoXover"))+" Hz",{936,628,150,14},10);
  label(g,"MONO",{946,712,56,12},9); label(g,"MID/SIDE",{1016,712,68,12},9);
  label(g,"CEILING",{1150,618,100,16},13);
  label(g,"THRESHOLD",{1122,714,68,13},9); label(g,"RELEASE",{1194,714,56,13},9); label(g,"SOFT CLIP",{1256,714,64,13},9);
  // limiter meter live segmented
  { Rectangle<float> m{1284,500,24,150}; float pk=proc.mOutPeak.load();
    float db=Decibels::gainToDecibels(jmax(1e-6f,pk)); float norm=jlimit(0.0f,1.0f,(db+30)/30);
    for(int i=0;i<24;++i){float y=m.getBottom()-(i+1)*(m.getHeight()/24);
      bool lit=(i/24.0f)<norm; g.setColour(lit?(i>20?RED:i>16?AMBER:Colour(0xff35d435)):Colour(0xff222222));
      g.fillRect(m.getX(),y,m.getWidth(),m.getHeight()/24-1.5f);}
    label(g,"0",{1310,498,22,12},9,DIM); label(g,"-30",{1310,638,26,12},9,DIM); }
  // footer
  label(g,"STATUS: WILL IT WORK?  -  Live native DSP  -  32-bit Native DSP Engine",{18,736,560,18},11,AMBER);
  label(g,"MASTER AI  v3.7  Native VST3",{1080,736,262,18},11,DIM);
  g.restoreState();
}
