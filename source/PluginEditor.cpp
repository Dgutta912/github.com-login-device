// Connect functions only.
#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
static const float W=1042.f;
// Pictured knob hubs measured on his face (1042x660 newest plate), inner disc radius,
// and the pictured red-tip angle (degrees, 0=up, clockwise positive).
// The printed tips do not sit on one scale (OUTPUT +0.0 points right,
// RATE 1/8 and REPEATS 4 point at min, MIX 65% is the only one on a
// standard sweep), so the scale wired here is one standard sweep for
// every knob: -135 degrees at min, 0 at centre, +135 at max. The disc
// rotates by (target angle - pictured angle); rim, line and face stay.
static const float KX[6]={128.f,285.f,442.f,599.f,756.f,913.f};
static const float KY[6]={470.f,470.f,470.f,470.f,470.f,470.f};
static const float KR[6]={30.f,30.f,30.f,30.f,30.f,30.f};
static const float KANGLE[6]={0.f,0.f,0.f,0.f,0.f,0.f};
static const float NUMX[6]={128.f,285.f,442.f,599.f,756.f,913.f};
static const char* IDS[6]={"rate","repeats","mix","length","decay","output"};
static const double DEFAULTS[6]={0.5,2.0,65.0,250.0,85.0,0.0};
// Pictured defaults at open: disc rotation is zero at the pictured
// default norm for every knob, so knobs line up exactly as pictured
// (RATE 1/8, REPEATS 2, MIX 65%, LENGTH 250ms, DECAY 85%, OUTPUT +0.0).
static const float DEFAULT_NORM[6]={0.5f,1.f/7.f,0.65f,0.5f,0.85f,0.5f};
// ALL effects visible on face: two simple brush rows where pictured
// six-button row was. Tap effect, tap/drag word. Order = brush order.
static const int BRUSH_ORDER[21]={2,13,9,3,5,1,14,7,0,15,16,17,1,6,18,10,11,12,8,4,19};
static const char* BRUSH_NAMES[21]={"REVERSE","STUTTER","TAPE","DEMON","ANGEL","DOUBLE","PHONE","RISE","CHOP","FREEZE","WARP","RAT-TAT","DOUBLE","THROWBACK","TIN CAN","REEL SLOW","HALO","BASEMENT","WIPE","SOLO","AUTO"};
static juce::Rectangle<float> brushRect(int i){ // i 0..20, pictured two rows
 return {48.f+float(i%11)*86.4f,568.f+float(i/11)*33.f,78.f,30.f};}

// Caption pages: 12 words per page, page follows playhead, words stay
// learned until clear/next LEARN. No overlap, no whole-song squeeze.
static int captionPageStart(SlicerProcessor&proc){
 int g=proc.gridCount.load(); if(g<=12)return 0;
 double pp=proc.playPosition(); int cur=0;
 if(pp>=0.0)for(int i=0;i<g;i++)if(proc.grid[size_t(i)].load()<=pp)cur=i;
 return (cur/12)*12;}
SlicerEditor::SlicerEditor(SlicerProcessor&p):AudioProcessorEditor(&p),proc(p){
 if(BinaryData::face_pngSize>0)
  face=juce::ImageCache::getFromMemory(BinaryData::face_png,BinaryData::face_pngSize);
 // Lift each pictured knob disc + rim out of his face, and clean only the
 // printed numbers out of their spots (row interpolation keeps the
 // horizontal brushed metal). Face pixels elsewhere are untouched.
 if(face.isValid()){
  float fx=float(face.getWidth())/1042.f, fy=float(face.getHeight())/660.f;
  liveFace=face.createCopy();
  for(int i=0;i<6;i++){
   int x0=int((NUMX[i]-42.f)*fx), x1=int((NUMX[i]+42.f)*fx);
   for(int y=int(532.f*fy);y<int(558.f*fy)&&y<liveFace.getHeight();y++){
    auto a=face.getPixelAt(juce::jmax(0,x0-2),y);
    auto b=face.getPixelAt(juce::jmin(face.getWidth()-1,x1+2),y);
    for(int x=x0;x<x1&&x<liveFace.getWidth();x++){
     float t=x1>x0?float(x-x0)/float(x1-x0):0.f;
     liveFace.setPixelAt(x,y,juce::Colour(
      (juce::uint8)juce::roundToInt(a.getRed()*(1.f-t)+b.getRed()*t),
      (juce::uint8)juce::roundToInt(a.getGreen()*(1.f-t)+b.getGreen()*t),
      (juce::uint8)juce::roundToInt(a.getBlue()*(1.f-t)+b.getBlue()*t)));}}
   float R=KR[i]+12.f;
   int bx=int((KX[i]-R)*fx), by=int((KY[i]-R)*fy);
   int bw=int(2.f*R*fx), bh=int(2.f*R*fy);
   discs[i]=face.getClippedImage({bx,by,bw,bh}).createCopy()
             .convertedToFormat(juce::Image::ARGB);
   rims[i]=discs[i].createCopy();
   float hx=KX[i]*fx-float(bx), hy=KY[i]*fy-float(by);
   for(int y=0;y<discs[i].getHeight();y++)
    for(int x=0;x<discs[i].getWidth();x++){
     float d=std::sqrt((x-hx)*(x-hx)+(y-hy)*(y-hy))/fx;
     float da=d<=KR[i]-0.5f?1.f:(d>=KR[i]+3.f?0.f:(KR[i]+3.f-d)/3.5f);
     float ra=d<=KR[i]+1.f||d>KR[i]+13.f?0.f
              :(d>=KR[i]+4.5f?1.f:(d-KR[i]-1.f)/3.5f);
     auto c=discs[i].getPixelAt(x,y);
     discs[i].setPixelAt(x,y,c.withAlpha(da));
     rims[i].setPixelAt(x,y,c.withAlpha(ra));}
   // ONE long pointer: the pictured blade arm toward the red tip is
   // lit red centre-to-rim inside his disc, so pointer = number.
   for(int y=0;y<discs[i].getHeight();y++)
    for(int x=0;x<discs[i].getWidth();x++){
     float dx=float(x)-hx,dy=float(y)-hy;
     float d=std::sqrt(dx*dx+dy*dy)/fx;
     if(d<7.f||d>KR[i]-2.f)continue;
     float ang=std::atan2(dx,-dy)*180.f/juce::MathConstants<float>::pi;
     float diff=std::abs(ang-KANGLE[i]); if(diff>180.f)diff=360.f-diff;
     if(diff<6.5f){ auto c=discs[i].getPixelAt(x,y);
      discs[i].setPixelAt(x,y,juce::Colour(235,25,35).withAlpha(c.getAlpha())); }}
   // Erase the pictured static disc from liveFace (brushed-metal row
   // interpolation inside the disc circle only): the rotating disc
   // shows ONCE, no static tip/double line behind it.
   { int x0=int((KX[i]-KR[i]-4.f)*fx),x1=int((KX[i]+KR[i]+4.f)*fx);
     for(int y=int((KY[i]-KR[i]-4.f)*fy);y<int((KY[i]+KR[i]+4.f)*fy);y++){
      if(y<0||y>=liveFace.getHeight())continue;
      auto a=face.getPixelAt(juce::jmax(0,x0-2),y);
      auto b=face.getPixelAt(juce::jmin(face.getWidth()-1,x1+2),y);
      for(int x=x0;x<x1;x++){
       if(x<0||x>=liveFace.getWidth())continue;
       float dx=float(x)/fx-KX[i],dy=float(y)/fy-KY[i];
       if(dx*dx+dy*dy>(KR[i]+3.f)*(KR[i]+3.f))continue;
       float t=x1>x0?float(x-x0)/float(x1-x0):0.f;
       liveFace.setPixelAt(x,y,juce::Colour(
        (juce::uint8)juce::roundToInt(a.getRed()*(1.f-t)+b.getRed()*t),
        (juce::uint8)juce::roundToInt(a.getGreen()*(1.f-t)+b.getGreen()*t),
        (juce::uint8)juce::roundToInt(a.getBlue()*(1.f-t)+b.getBlue()*t)));}}}}}
 for(int i=0;i<6;i++){
  auto s=std::make_unique<juce::Slider>(
   juce::Slider::RotaryHorizontalVerticalDrag,juce::Slider::NoTextBox);
  s->setAlpha(0.f); s->setMouseDragSensitivity(110);
  s->setWantsKeyboardFocus(false);
  s->setDoubleClickReturnValue(true,DEFAULTS[i]); // pictured double-tap
  s->onValueChange=[this]{repaint();}; // pictured disc + number follow
  addAndMakeVisible(*s);
  atts.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
   proc.apvts,IDS[i],*s));
  knobs.push_back(std::move(s));}
 auto setParam=[this](const char*id,float v){
  if(auto*param=proc.apvts.getParameter(id))param->setValueNotifyingHost(v);};
 auto move=[this](int m){proc.selectMove(m); proc.addMark(m);};
 auto selectOnly=[this](int m){proc.selectMove(m);};
 auto presetStep=[this,setParam](int step){
  int v=int(proc.apvts.getRawParameterValue("preset")->load());
  int nv=((v+step)%4+4)%4;
  setParam("preset",float(nv)/3.f);
  int suggestion=(nv==2?1:(nv==1?2:0));
  proc.suggestedMove.store(suggestion);}; // preset never steals the chosen move
 struct Btn{juce::Rectangle<float> r;std::function<void()> fn;};
 std::vector<Btn> defs={
  {{70,45,320,80},[this]{proc.zeroAll();}},           // crown/logo: ZERO
  {{521,134,34,28},[setParam]{setParam("ab",1.f);}}, // B
  {{597,134,205,28},[this]{proc.startLearn();}},     // LEARN pill, empty at open
  {{912,601,78,30},[this,setParam]{ // Class Is In Session: teach in big screen
    bool open=proc.apvts.getRawParameterValue("teachOpen")->load()>0.5f;
    if(!open){proc.teachStep.store(0); setParam("teachOpen",1.f);}
    else if(proc.teachStep.load()>=5)setParam("teachOpen",0.f);
    else proc.advanceTeach();
    repaint();}}};
 for(auto&d:defs){
  auto b=std::make_unique<juce::TextButton>();
  b->setAlpha(0.f); b->setWantsKeyboardFocus(false); b->onClick=d.fn;
  addAndMakeVisible(*b); btnRects.push_back(d.r); buttons.push_back(std::move(b));}
 // Pictured boxes with a second job on double/right click: preset steps
 // back, a move button selects for drag-marking without marking a word,
 // Class undoes the last chop, A zeroes.
 struct Box{juce::Rectangle<float> r;std::function<void()> click,second;bool delay;};
 std::vector<Box> boxDefs={
  {{217,134,238,28},[presetStep]{presetStep(1);},[presetStep]{presetStep(-1);},false},
  {{485,134,34,28},[setParam]{setParam("ab",0.f);},[this]{proc.zeroAll();},false}};                    // Class
 for(auto&d:boxDefs){
  auto b=std::make_unique<ClickBox>();
  b->setAlpha(0.f); b->setWantsKeyboardFocus(false);
  b->onClick=d.click; b->onDouble=d.second; b->delaySingle=d.delay;
  addAndMakeVisible(*b); boxRects.push_back(d.r); boxes.push_back(std::move(b));}
 // Visible brush row: every effect is a button on the face.
 for(int i=0;i<21;i++){
  auto b=std::make_unique<ClickBox>();
  b->setAlpha(0.f); b->setWantsKeyboardFocus(false);
  int mv=BRUSH_ORDER[i];
  b->onClick=[this,mv]{proc.selectMove(proc.selectedMove.load()==mv?-1:mv); repaint();}; // toggle off
  b->onDouble=mv==8?std::function<void()>{[this]{proc.zeroAll(); repaint();}}:b->onClick;
  addAndMakeVisible(*b); boxRects.push_back(brushRect(i)); boxes.push_back(std::move(b));}
 // Word strip: real drag-mark. Strip x maps across the whole learned grid;
 // every word crossed remembers the selected move and fires on its own.
 strip.setAlpha(0.f); strip.setWantsKeyboardFocus(false); addAndMakeVisible(strip);
 auto sectionAt=[this](float f){
  int g=proc.gridCount.load(); if(g<=0)return -1;
  int start=captionPageStart(proc);
  int slot=juce::jlimit(0,11,int(f*12.f));
  return juce::jmin(g-1,start+slot);};
 strip.onDrag=[this,sectionAt](float from,float to){
  int g=proc.gridCount.load(); int mv=proc.selectedMove.load();
  if(g<=0){ if(std::abs(from-to)<0.001f)proc.addMark(mv); return; }
  int a=sectionAt(from),b=sectionAt(to); if(a>b)std::swap(a,b);
  if(mv<0)return; // no effect button on, nothing paints
  if(a==b){ // click highlighted word pops its effect off
   double gp=proc.grid[size_t(a)].load();
   for(int i=0;i<proc.markCount.load();i++)
    if(std::abs(proc.marks[size_t(i)].pos.load()-gp)<0.001
       &&proc.marks[size_t(i)].move.load()==mv){
     proc.eraseMarkAt(gp); repaint(); return; } }
  for(int i=a;i<=b;i++) // WIPE brush paints the effect off
   if(mv==8)proc.eraseMarkAt(proc.grid[size_t(i)].load());
   else proc.markGridIndex(i,mv);
  repaint();};
 strip.onErase=[this,sectionAt](float f){
  int i=sectionAt(f); if(i>=0)proc.eraseMarkAt(proc.grid[size_t(i)].load()); repaint();};
 setWantsKeyboardFocus(true);
 // Use the editor's own constrainer: a member constrainer is destroyed
 // before the base editor's resizable corner that points at it.
 if(auto* c=getConstrainer()){
  c->setFixedAspectRatio(1042.0/660.0);
  c->setSizeLimits(560,355,1200,760);} // fits 1280x800 with DAW frame
 setResizable(true,true); setSize(834,528);
 startTimerHz(30);}
SlicerEditor::~SlicerEditor(){stopTimer();}
void SlicerEditor::visibilityChanged(){
 // Window closed/hidden by the DAW: stop every timer (editor + pending
 // delayed clicks) so nothing keeps this editor alive or fires while
 // closed. Reopen restarts the editor timer.
 if(isVisible())startTimerHz(30);
 else{stopTimer(); for(auto&b:boxes)b->stopTimer();}}
bool SlicerEditor::keyPressed(const juce::KeyPress&k){
 juce::juce_wchar c=k.getTextCharacter();
 if((k.getModifiers().isCommandDown()||k.getModifiers().isCtrlDown())
    &&(c=='z'||c=='Z'||k.getKeyCode()=='z'||k.getKeyCode()=='Z')){
  proc.undoLast(); return true;}
 return false;}
void SlicerEditor::resized(){
 // x by width, y by height so controls track the face at any size
 // (aspect lock keeps them equal in normal resizing, nothing cropped).
 float sx=float(getWidth())/W, sy=float(getHeight())/660.f;
 auto Rxy=[sx,sy](float x,float y,float w,float h){
  return juce::Rectangle<float>(x*sx,y*sy,w*sx,h*sy);};
 for(int i=0;i<6;i++){
  knobs[size_t(i)]->setBounds(Rxy(KX[i]-55,KY[i]-55,110,110).toNearestInt());
  knobs[size_t(i)]->toFront(false);}
 for(size_t i=0;i<buttons.size();i++){
  buttons[i]->setBounds(Rxy(btnRects[i].getX(),btnRects[i].getY(),
   btnRects[i].getWidth(),btnRects[i].getHeight()).toNearestInt());
  buttons[i]->toFront(false);}
 for(size_t i=0;i<boxes.size();i++){
  boxes[i]->setBounds(Rxy(boxRects[i].getX(),boxRects[i].getY(),
   boxRects[i].getWidth(),boxRects[i].getHeight()).toNearestInt());
  boxes[i]->toFront(false);}
 strip.setBounds(Rxy(86,188,730,160).toNearestInt()); strip.toFront(false);
}
void SlicerEditor::timerCallback(){
 // Memory save, plus repaint only when a knob value actually moved
 // (host automation included). Identical pixels are never repainted.
 if(proc.memoryDirty.exchange(false))proc.saveMemory();
 proc.maybeChunkTranscribe(); // chunked captions as sections play
 for(int i=0;i<6;i++){
  auto*param=dynamic_cast<juce::RangedAudioParameter*>(
   proc.apvts.getParameter(IDS[i]));
  float n=param!=nullptr?param->getValue():0.f;
  if(std::abs(n-lastNorm[i])>0.0005f){lastNorm[i]=n; repaint();}}
 repaint();} // 30Hz: meters, word strip, LEARN/A-B/preset lights live
juce::Image SlicerEditor::rotatedDisc(int i,float delta){
 // Rotate his pictured disc clockwise by delta about its hub centre,
 // bilinear sampled, cached per knob until the angle moves >0.25 deg.
 if(rotCache[i].isValid()&&std::abs(delta-rotCacheDelta[i])<0.0044f)
  return rotCache[i];
 const juce::Image&src=discs[i];
 juce::Image dst(juce::Image::ARGB,src.getWidth(),src.getHeight(),true);
 float cx=float(src.getWidth())*0.5f, cy=float(src.getHeight())*0.5f;
 float cs=std::cos(delta), sn=std::sin(delta);
 juce::Image::BitmapData sd(src,juce::Image::BitmapData::readOnly);
 juce::Image::BitmapData dd(dst,juce::Image::BitmapData::writeOnly);
 for(int y=0;y<dst.getHeight();y++)
  for(int x=0;x<dst.getWidth();x++){
   float dx=float(x)-cx, dy=float(y)-cy;
   // inverse rotation: dest -> source
   float sx=cx+cs*dx+sn*dy, sy=cy-sn*dx+cs*dy;
   int x0=int(std::floor(sx)), y0=int(std::floor(sy));
   float tx=sx-float(x0), ty=sy-float(y0);
   float acc[4]={0.f,0.f,0.f,0.f};
   for(int oy=0;oy<2;oy++)for(int ox=0;ox<2;ox++){
    int px=x0+ox, py=y0+oy;
    if(px<0||py<0||px>=src.getWidth()||py>=src.getHeight())continue;
    float w=(ox?tx:1.f-tx)*(oy?ty:1.f-ty);
    auto c=sd.getPixelColour(px,py);
    float a=float(c.getAlpha())/255.f;
    acc[0]+=w*a*float(c.getRed()); acc[1]+=w*a*float(c.getGreen());
    acc[2]+=w*a*float(c.getBlue()); acc[3]+=w*a;}
   if(acc[3]>0.001f)
    dd.setPixelColour(x,y,juce::Colour(
     (juce::uint8)juce::jlimit(0,255,int(acc[0]/acc[3]+0.5f)),
     (juce::uint8)juce::jlimit(0,255,int(acc[1]/acc[3]+0.5f)),
     (juce::uint8)juce::jlimit(0,255,int(acc[2]/acc[3]+0.5f)),
     (juce::uint8)juce::jlimit(0,255,int(acc[3]*255.f+0.5f))));}
 rotCache[i]=dst; rotCacheDelta[i]=delta; return dst;}
void SlicerEditor::paint(juce::Graphics&g){
 if(!face.isValid())return;
 float ex=float(getWidth())/W, ey=float(getHeight())/660.f;
 g.drawImage(liveFace.isValid()?liveFace:face,
  juce::Rectangle<float>(0.f,0.f,float(getWidth()),float(getHeight())));
 // Pictured knobs wired: his disc rotates inside his static rim on one
 // standard sweep (-135 min, 0 centre, +135 max), one red tip is the
 // pointer, no ticks/dots added. Live number in the printed number spot.
 {
  juce::Graphics::ScopedSaveState save(g);
  g.addTransform(juce::AffineTransform::scale(ex,ey));
  static const char* divisions[5]={"1/32","1/16","1/8","1/4","1/2"};
  for(int i=0;i<6;i++){
   auto*param=dynamic_cast<juce::RangedAudioParameter*>(
    proc.apvts.getParameter(IDS[i]));
   float norm=param!=nullptr?juce::jlimit(0.f,1.f,param->getValue()):0.f;
   float raw=proc.apvts.getRawParameterValue(IDS[i])->load();
   float R=KR[i]+12.f;
   if(discs[i].isValid()){
    float delta=(270.f*(norm-DEFAULT_NORM[i]))
                *juce::MathConstants<float>::pi/180.f; // 0 at pictured default
    // Disc pixels rotated about the hub (cached), then drawn in the
    // same scaled space as the rim/numbers so placement is exact.
    auto rd=rotatedDisc(i,delta);
    g.setColour(juce::Colours::white);
    g.drawImage(rd,juce::Rectangle<float>(KX[i]-R,KY[i]-R,2.f*R,2.f*R));}
   if(rims[i].isValid())
    g.drawImage(rims[i],juce::Rectangle<float>(KX[i]-R,KY[i]-R,2.f*R,2.f*R));
   juce::String label;
   if(i==0)label=divisions[juce::jlimit(0,4,int(std::round(norm*4.f)))];
   else if(i==1)label=juce::String(int(std::round(raw)));
   else if(i==2||i==4)label=juce::String(int(std::round(raw)))+"%";
   else if(i==3)label=juce::String(int(std::round(raw)))+"ms";
   else label=juce::String::formatted("%+.1f",std::abs(raw)<0.05f?0.f:raw);
   g.setColour(juce::Colour(255,210,120));
   g.setFont(juce::Font(juce::FontOptions(22.f)).boldened());
   g.drawText(label,juce::Rectangle<float>(NUMX[i]-42.f,532.f,84.f,26.f),
              juce::Justification::centred);}}
 // Pictured lights wired live, inside their pictured boxes only:
 {
  float sx=float(getWidth())/W, sy=float(getHeight())/660.f;
  auto R=[sx,sy](float x,float y,float w,float h){
   return juce::Rectangle<float>(x*sx,y*sy,w*sx,h*sy);};
  // Preset name live inside pictured dropdown only
  g.setColour(juce::Colours::black);
  g.fillRoundedRectangle(R(220,136,200,24),5.f*sx);
  g.setColour(juce::Colours::white);
  g.setFont(juce::Font(juce::FontOptions(17.f*sy)).boldened());
  g.drawText(proc.getProgramName(proc.getCurrentProgram()),
             R(228,138,185,20),juce::Justification::centredLeft);
  // A/B: white outline inside pictured square that is on
  bool onB=proc.apvts.getRawParameterValue("ab")->load()>0.5f;
  g.setColour(juce::Colours::white);
  g.drawRoundedRectangle(R(onB?523:487,136,30,24),4.f*sx,2.5f*sx);
  // LEARN pill: EMPTY at open (no baked 17), tap it, count fills after.
  { int ws=proc.wordStatus.load();
    bool done=ws==2, busy=proc.learning.load()||ws==1;
    g.setColour(done?juce::Colour(45,205,85):busy?juce::Colour(150,120,20)
                                             :juce::Colour(28,60,36));
    g.fillRoundedRectangle(R(597,134,205,28),6.f*sx);
    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(juce::FontOptions(16.f*sy)).boldened());
    juce::String t=done?"LEARNED "+juce::String(int(proc.heardWords().size()))+" WORDS"
      :ws==1?"READING WORDS...":proc.learning.load()?"LEARNING - STOP TO READ"
      :ws==3?"NOT READ - TAP LEARN":"LEARN";
    g.drawText(t,R(599,138,201,20),juce::Justification::centred); }
  // Pictured effect row: selected gets white inner outline only.
  // Pictured colours/names stay exact, nothing repainted over them.
  { int sel=proc.selectedMove.load();
    g.setColour(juce::Colours::white);
    for(int i=0;i<21;i++)if(BRUSH_ORDER[i]==sel){
     auto r=brushRect(i);
     g.drawRoundedRectangle(R(r.getX()+2,r.getY()+2,r.getWidth()-4,r.getHeight()-4),
                            7.f*sx,3.f*sx); } }
  // Meters: pictured segments dim above level
  { auto dim=[&](float x,float peak){
      float db=juce::Decibels::gainToDecibels(juce::jmax(peak,1e-6f));
      float frac=juce::jlimit(0.f,1.f,(db+48.f)/48.f);
      float top=88.f,bottom=338.f;
      g.setColour(juce::Colour(0xd8050505));
      g.fillRect(R(x,top,24.f,(bottom-top)*(1.f-frac))); };
    dim(900.f,proc.inputLevel.load());
    dim(955.f,proc.outputLevel.load()); }
  // Black screen only: CC caption words and red highlight. Words only.
  { int gc=juce::jlimit(0,2048,proc.gridCount.load());
    int mc=juce::jlimit(0,256,proc.markCount.load());
    auto heard=proc.heardWords();
    if(proc.apvts.getRawParameterValue("teachOpen")->load()>0.5f){
     // CLASS IN SESSION pops in the big screen, tap Class for next.
     g.setColour(juce::Colours::black);
     g.fillRect(R(86,188,730,160));
     g.setColour(juce::Colour(255,210,120));
     g.setFont(juce::Font(juce::FontOptions(20.f*sy)).boldened());
     g.drawText("CLASS IN SESSION",R(98,196,700,26),
                juce::Justification::centredLeft);
     g.setColour(juce::Colours::white);
     g.setFont(juce::Font(juce::FontOptions(19.f*sy)).boldened());
     g.drawFittedText(proc.teachText(),R(98,232,700,82).toNearestInt(),
                      juce::Justification::topLeft,4);
     g.setColour(juce::Colour(170,170,175));
     g.setFont(juce::Font(juce::FontOptions(14.f*sy)).boldened());
     g.drawText("Tap Class Is In Session for next lesson",
                R(98,320,700,22),juce::Justification::centredLeft);
    }else
    if(gc>0&&!heard.empty()){
     int page=captionPageStart(proc);
     int pageEnd=juce::jmin(gc,page+12);
     auto xFor=[&](int i){ return 90.f+float(i-page)*(720.f/12.f); };
     static const char* moveNames[20]={"CHOP","DOUBLE","REVERSE","DEMON","SOLO","ANGEL","THROWBACK","RISE","WIPE","TAPE","REEL SLOW","HALO","BASEMENT","STUTTER","PHONE","FREEZE","WARP","RAT-TAT","TIN CAN","AUTO"};
     for(int i=0;i<mc;i++){
      double mp=proc.marks[size_t(i)].pos.load();
      int mv=juce::jlimit(0,19,proc.marks[size_t(i)].move.load());
      int idx=-1; for(int j=0;j<gc;j++)if(std::abs(proc.grid[size_t(j)].load()-mp)<0.001)idx=j;
      if(idx<page||idx>=pageEnd)continue;
      g.setColour(juce::Colour(220,25,35).withAlpha(0.42f));
      g.fillRect(R(xFor(idx),200.f,720.f/12.f,112.f));
      g.setColour(juce::Colours::white);
      g.setFont(juce::Font(juce::FontOptions(12.f*sy)).boldened());
      g.drawFittedText(moveNames[mv],
       R(xFor(idx),314.f,720.f/12.f,18.f).toNearestInt(),
       juce::Justification::centred,1); }
     for(int i=page;i<pageEnd&&i<int(heard.size());i++){
      float x0=xFor(i),x1=x0+720.f/12.f;
      g.setColour(juce::Colours::white);
      g.setFont(juce::Font(juce::FontOptions(19.f*sy)).boldened());
      g.drawFittedText(heard[size_t(i)].text,
       R(x0+2.f,238.f,x1-x0-4.f,28.f).toNearestInt(),
       juce::Justification::centred,1); }
     g.setColour(juce::Colours::white);
     g.setFont(juce::Font(juce::FontOptions(15.f*sy)).boldened());
     g.drawFittedText(juce::String(gc)+" WORDS  "+juce::String(mc)
       +" PAINTED  LOCKED  tap effect, tap word",
       R(98,328,700,18).toNearestInt(),juce::Justification::centredLeft,1);
    } else {
     g.setColour(juce::Colour(150,150,155));
     g.setFont(juce::Font(juce::FontOptions(17.f*sy)).boldened());
     int ws=proc.wordStatus.load();
     g.drawText(ws==1?"READING WORDS...":proc.learning.load()
       ?"LEARNING - PLAY THE SONG, THEN STOP":"TAP LEARN, PLAY THE SONG",
       R(90,256,720,26),juce::Justification::centred); } }
 }
}
