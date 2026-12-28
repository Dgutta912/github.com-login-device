// Connect functions only.
#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
static const float W=1586.f;
// Pictured knob hubs measured on his face (1586x992), inner disc radius,
// and the pictured red-tip angle (degrees, 0=up, clockwise positive).
// The printed tips do not sit on one scale (OUTPUT +0.0 points right,
// RATE 1/8 and REPEATS 4 point at min, MIX 65% is the only one on a
// standard sweep), so the scale wired here is one standard sweep for
// every knob: -135 degrees at min, 0 at centre, +135 at max. The disc
// rotates by (target angle - pictured angle); rim, line and face stay.
static const float KX[6]={93.5f,366.f,692.f,957.f,1237.f,1509.5f};
static const float KY[6]={656.5f,656.8f,657.f,656.5f,655.f,657.2f};
static const float KR[6]={35.5f,35.f,35.5f,39.5f,39.f,35.f};
static const float KANGLE[6]={-118.3f,-127.7f,20.8f,49.1f,74.2f,88.8f};
static const float NUMX[6]={156.f,411.5f,668.5f,926.f,1182.5f,1437.5f};
static const char* IDS[6]={"rate","repeats","mix","length","decay","output"};
static const double DEFAULTS[6]={0.5,4.0,65.0,250.0,85.0,0.0};
// ALL effects visible on face: two simple brush rows where pictured
// six-button row was. Tap effect, tap/drag word. Order = brush order.
static const int BRUSH_ORDER[13]={0,1,9,2,3,4,5,6,7,10,11,12,8};
static const char* BRUSH_NAMES[13]={"CHOP","DOUBLE","RAT-TAT","REVERSE","FREEZE","SOLO","AUTO",
 "THROWBACK","TIN CAN","REEL SLOW","HALO","BASEMENT","WIPE"};
static juce::Rectangle<float> brushRect(int i){ // i 0..12, face 1586x992
 int row=i<7?0:1, col=row?i-7:i, n=row?6:7;
 float w=(1515.f-(n-1)*8.f)/float(n);
 return {35.f+col*(w+8.f),748.f+row*46.f,w,40.f};}
// Teach question per step, inside the same box: question, two choices,
// correct index, and the why shown after a choice is clicked.
struct TeachQ{const char* q; const char* choice[2]; int right; const char* why;};
static const TeachQ TEACH_Q[6]={
 {"Where should the chop land?",{"On the word transient","Before the word"},0,
  "Why: the transient is the word start; chopping before it cuts the attack."},
 {"Drag across words, then what?",{"Move hits the whole song","Each word remembers its move"},1,
  "Why: each marked word fires its own move there every play."},
 {"One chop wrong, best fix?",{"Undo last chop only","Clear every chop"},0,
  "Why: earlier words stay locked; fix one word, not the whole take."},
 {"AUTO watery bends what?",{"Every word","Only the locked word"},1,
  "Why: effect only where chosen keeps the rest clean."},
 {"Reverse riser should end where?",{"Right at the first word downbeat","After the first word"},0,
  "Why: the swell builds into the downbeat, not past it."},
 {"A/B compare, first move?",{"Louder one wins","Level-match A and B"},1,
  "Why: loudness fools the ear; matched levels judge the move itself."}};
SlicerEditor::SlicerEditor(SlicerProcessor&p):AudioProcessorEditor(&p),proc(p){
 if(BinaryData::face_jpgSize>0)
  face=juce::ImageCache::getFromMemory(BinaryData::face_jpg,BinaryData::face_jpgSize);
 // CLASS box red/white: recolour ONLY inside the pictured "Class Is In
 // Session" pill (ref 1586x992, pill centre y=901, inner radius 34).
 // Pictured letter shapes are kept exact - no words repainted/redrawn;
 // bright pictured letter pixels become white, the pictured red ground
 // becomes the red fill. Silver rim and everything outside stay exact.
 if(face.isValid()){
  face=face.createCopy().convertedToFormat(juce::Image::ARGB);
  float fx=float(face.getWidth())/1586.f, fy=float(face.getHeight())/992.f;
  for(int y=int(860*fy);y<int(945*fy)&&y<face.getHeight();y++)
   for(int x=int(790*fx);x<int(1265*fx)&&x<face.getWidth();x++){
    float rx=float(x)/fx, ry=float(y)/fy;
    float dx=juce::jmax(834.f-rx,0.f,rx-1219.f), dy=std::abs(ry-901.f);
    if(dx*dx+dy*dy>34.f*34.f) continue;
    auto c=face.getPixelAt(x,y);
    int r=c.getRed(),g=c.getGreen();
    if((r>=150&&g>=26)||(r>=215&&g>=12))
     face.setPixelAt(x,y,juce::Colours::white);
    else if(r>=45&&g<=32&&r>g+35)
     face.setPixelAt(x,y,juce::Colour((juce::uint8)juce::jmin(255,int(r*1.25f)+30),
                                      (juce::uint8)10,(juce::uint8)16)); } }
 // Lift each pictured knob disc + rim out of his face, and clean only the
 // printed numbers out of their spots (row interpolation keeps the
 // horizontal brushed metal). Face pixels elsewhere are untouched.
 if(face.isValid()){
  float fx=float(face.getWidth())/1586.f, fy=float(face.getHeight())/992.f;
  liveFace=face.createCopy();
  for(int i=0;i<6;i++){
   int x0=int((NUMX[i]-62.f)*fx), x1=int((NUMX[i]+62.f)*fx);
   for(int y=int(712.f*fy);y<int(746.f*fy)&&y<liveFace.getHeight();y++){
    auto a=face.getPixelAt(juce::jmax(0,x0-2),y);
    auto b=face.getPixelAt(juce::jmin(face.getWidth()-1,x1+2),y);
    for(int x=x0;x<x1&&x<liveFace.getWidth();x++){
     float t=x1>x0?float(x-x0)/float(x1-x0):0.f;
     liveFace.setPixelAt(x,y,juce::Colour(
      (juce::uint8)juce::roundToInt(a.getRed()*(1.f-t)+b.getRed()*t),
      (juce::uint8)juce::roundToInt(a.getGreen()*(1.f-t)+b.getGreen()*t),
      (juce::uint8)juce::roundToInt(a.getBlue()*(1.f-t)+b.getBlue()*t)));}}
   float R=KR[i]+16.f;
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
 setParam("teachOpen",0.f); // class starts closed, step 1, click-only
 auto teach=[this,setParam]{
  // CLASS/OPEN click only toggles. Opening shows the current step
  // (step 1 first), never advances past it, never auto-pops.
  bool o=proc.apvts.getRawParameterValue("teachOpen")->load()>0.5f;
  setParam("teachOpen",o?0.f:1.f);
  teachAnsweredStep=-1; syncTeachChoices(); repaint();};
 auto teachAdvance=[this,setParam]{
  // Teach box click: closed -> open at step; open -> next step.
  bool o=proc.apvts.getRawParameterValue("teachOpen")->load()>0.5f;
  if(o)proc.advanceTeach(); else setParam("teachOpen",1.f);
  teachAnsweredStep=-1; syncTeachChoices(); repaint();};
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
  {{15,25,470,60},[this]{proc.zeroAll();}},          // crown/logo: ZERO
  {{630,95,55,55},[setParam]{setParam("ab",1.f);}},  // B chopped
  {{1150,90,400,60},[this]{proc.startLearn();}},     // LEARN whole song, no timer
  {{35,845,760,130},teachAdvance},                   // teach box: open / next step
  {{1290,860,260,90},teach}};                        // OPEN
 for(auto&d:defs){
  auto b=std::make_unique<juce::TextButton>();
  b->setAlpha(0.f); b->setWantsKeyboardFocus(false); b->onClick=d.fn;
  addAndMakeVisible(*b); btnRects.push_back(d.r); buttons.push_back(std::move(b));}
 // Pictured boxes with a second job on double/right click: preset steps
 // back, a move button selects for drag-marking without marking a word,
 // Class undoes the last chop, A zeroes.
 struct Box{juce::Rectangle<float> r;std::function<void()> click,second;bool delay;};
 std::vector<Box> boxDefs={
  {{35,95,500,55},[presetStep]{presetStep(1);},[presetStep]{presetStep(-1);},false},
  {{565,95,55,55},[setParam]{setParam("ab",0.f);},[this]{proc.zeroAll();},false},
  {{790,860,470,90},teach,[this]{proc.undoLast();},true}};                    // Class
 for(auto&d:boxDefs){
  auto b=std::make_unique<ClickBox>();
  b->setAlpha(0.f); b->setWantsKeyboardFocus(false);
  b->onClick=d.click; b->onDouble=d.second; b->delaySingle=d.delay;
  addAndMakeVisible(*b); boxRects.push_back(d.r); boxes.push_back(std::move(b));}
 // Visible brush row: every effect is a button on the face.
 for(int i=0;i<13;i++){
  auto b=std::make_unique<ClickBox>();
  b->setAlpha(0.f); b->setWantsKeyboardFocus(false);
  int mv=BRUSH_ORDER[i];
  b->onClick=[this,mv]{proc.selectMove(mv); repaint();};
  b->onDouble=b->onClick;
  addAndMakeVisible(*b); boxRects.push_back(brushRect(i)); boxes.push_back(std::move(b));}
 // Word strip: real drag-mark. Strip x maps across the whole learned grid;
 // every word crossed remembers the selected move and fires on its own.
 for(int i=0;i<2;i++){
  teachChoice[i].setAlpha(0.f); teachChoice[i].setWantsKeyboardFocus(false);
  teachChoice[i].setVisible(false);
  teachChoice[i].onClick=[this,i]{chooseTeach(i);};
  addAndMakeVisible(teachChoice[i]);}
 strip.setAlpha(0.f); strip.setWantsKeyboardFocus(false); addAndMakeVisible(strip);
 auto sectionAt=[this](float f){
  int g=proc.gridCount.load(); if(g<=0)return -1;
  double end=juce::jmax(proc.waveEnd.load(),proc.grid[size_t(g-1)].load()+0.5);
  double t=double(f)*end; int idx=0;
  for(int i=0;i<g;i++)if(proc.grid[size_t(i)].load()<=t)idx=i;
  return idx;};
 strip.onDrag=[this,sectionAt](float from,float to){
  int g=proc.gridCount.load(); int mv=proc.selectedMove.load();
  if(g<=0){ if(std::abs(from-to)<0.001f)proc.addMark(mv); return; }
  int a=sectionAt(from),b=sectionAt(to); if(a>b)std::swap(a,b);
  for(int i=a;i<=b;i++) // WIPE brush paints the effect off
   if(mv==8)proc.eraseMarkAt(proc.grid[size_t(i)].load());
   else proc.markGridIndex(i,mv);
  repaint();};
 strip.onErase=[this,sectionAt](float f){
  int i=sectionAt(f); if(i>=0)proc.eraseMarkAt(proc.grid[size_t(i)].load()); repaint();};
 lyricsBox.setMultiLine(true); lyricsBox.setReturnKeyStartsNewLine(true);
 lyricsBox.setTextToShowWhenEmpty("Type or paste the words, in order. Tap outside to lock them on.",juce::Colours::grey);
 lyricsBox.setVisible(false); addAndMakeVisible(lyricsBox);
 lyricsBox.onFocusLost=[this]{ proc.setLyrics(lyricsBox.getText());
  lyricsBox.setVisible(false); repaint(); };
 strip.onBrush=[this]{ // simple cycle: pictured six, new brushes, WIPE last
  static const int order[13]={0,1,9,2,3,4,5,6,7,10,11,12,8};
  int cur=proc.selectedMove.load(),at=0;
  for(int i=0;i<13;i++)if(order[i]==cur)at=i;
  proc.selectMove(order[(at+1)%13]); repaint(); };
 strip.onLyrics=[this]{ lyricsBox.setText(proc.getLyrics(),false);
  lyricsBox.setVisible(true); lyricsBox.toFront(true);
  lyricsBox.grabKeyboardFocus(); };
 setWantsKeyboardFocus(true);
 // Use the editor's own constrainer: a member constrainer is destroyed
 // before the base editor's resizable corner that points at it.
 if(auto* c=getConstrainer()){
  c->setFixedAspectRatio(1586.0/992.0);
  c->setSizeLimits(560,350,1200,751);} // fits 1280x800 with DAW frame
 setResizable(true,true); setSize(840,525);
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
 float sx=float(getWidth())/W, sy=float(getHeight())/992.f;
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
 strip.setBounds(Rxy(40,185,1120,310).toNearestInt()); strip.toFront(false);
 lyricsBox.setBounds(Rxy(60,400,1080,80).toNearestInt());
 teachChoice[0].setBounds(Rxy(55,932,360,30).toNearestInt());
 teachChoice[1].setBounds(Rxy(425,932,360,30).toNearestInt());
 teachChoice[0].toFront(false); teachChoice[1].toFront(false);}
void SlicerEditor::timerCallback(){
 // Memory save, plus repaint only when a knob value actually moved
 // (host automation included). Identical pixels are never repainted.
 if(proc.memoryDirty.exchange(false))proc.saveMemory();
 for(int i=0;i<6;i++){
  auto*param=dynamic_cast<juce::RangedAudioParameter*>(
   proc.apvts.getParameter(IDS[i]));
  float n=param!=nullptr?param->getValue():0.f;
  if(std::abs(n-lastNorm[i])>0.0005f){lastNorm[i]=n; repaint();}}
 syncTeachChoices();
 repaint();} // 30Hz: meters, word strip, LEARN/A-B/preset lights live
void SlicerEditor::syncTeachChoices(){
 bool open=proc.apvts.getRawParameterValue("teachOpen")->load()>0.5f
  && teachAnsweredStep!=juce::jlimit(0,5,proc.teachStep.load());
 for(auto&c:teachChoice)if(c.isVisible()!=open)c.setVisible(open);}
void SlicerEditor::chooseTeach(int i){
 int step=juce::jlimit(0,5,proc.teachStep.load());
 teachAnsweredStep=step; teachAnsweredRight=(i==TEACH_Q[step].right);
 syncTeachChoices(); repaint();}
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
 float ex=float(getWidth())/W, ey=float(getHeight())/992.f;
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
   float R=KR[i]+16.f;
   if(discs[i].isValid()){
    float delta=(-135.f+270.f*norm-KANGLE[i])
                *juce::MathConstants<float>::pi/180.f;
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
   g.setColour(juce::Colour(235,25,35));
   g.setFont(juce::Font(juce::FontOptions(42.f)).boldened());
   g.drawText(label,juce::Rectangle<float>(NUMX[i]-80.f,712.f,160.f,34.f),
              juce::Justification::centred);}}
 // Pictured lights wired live, inside their pictured boxes only:
 {
  float sx=float(getWidth())/W, sy=float(getHeight())/992.f;
  auto R=[sx,sy](float x,float y,float w,float h){
   return juce::Rectangle<float>(x*sx,y*sy,w*sx,h*sy);};
  // Preset name live in its pictured dropdown
  g.setColour(juce::Colours::black);
  g.fillRoundedRectangle(R(42,102,448,42),8.f*sx);
  g.setColour(juce::Colours::white);
  g.setFont(juce::Font(juce::FontOptions(30.f*sy)).boldened());
  g.drawText(proc.getProgramName(proc.getCurrentProgram()),
             R(58,106,420,36),juce::Justification::centredLeft);
  // A red / B green inside pictured squares (face B-green is static paint)
  bool onB=proc.apvts.getRawParameterValue("ab")->load()>0.5f;
  g.setColour(onB?juce::Colour(35,35,38):juce::Colour(200,16,24));
  g.fillRoundedRectangle(R(568,98,49,49),8.f*sx);
  g.setColour(onB?juce::Colour(30,190,80):juce::Colour(35,35,38));
  g.fillRoundedRectangle(R(633,98,49,49),8.f*sx);
  g.setColour(juce::Colours::white);
  g.setFont(juce::Font(juce::FontOptions(30.f*sy)).boldened());
  g.drawText("A",R(568,104,49,38),juce::Justification::centred);
  g.drawText("B",R(633,104,49,38),juce::Justification::centred);
  // LEARN: green done with word count, learning shows words so far
  if(proc.learned.load()||proc.learning.load()){
   g.setColour(proc.learned.load()?juce::Colour(30,160,70):juce::Colour(150,10,18));
   g.fillRoundedRectangle(R(1154,94,392,52),24.f*sx);
   g.setColour(juce::Colours::white);
   g.setFont(juce::Font(juce::FontOptions(30.f*sy)).boldened());
   g.drawText(juce::String(proc.learned.load()?"LEARNED ":"LEARNING ")
              +juce::String(proc.gridCount.load())+" WORDS",
              R(1154,100,392,42),juce::Justification::centred);}
  // ALL EFFECTS VISIBLE: two brush rows, selected filled, tap to pick
  { static const juce::Colour bc[13]={juce::Colour(230,30,40),juce::Colour(255,120,30),
     juce::Colour(255,60,90),juce::Colour(255,205,60),juce::Colour(80,200,255),
     juce::Colour(190,90,255),juce::Colour(60,220,140),juce::Colour(255,80,200),
     juce::Colour(180,180,190),juce::Colour(200,140,80),juce::Colour(255,240,180),
     juce::Colour(150,70,200),juce::Colours::white};
    g.setColour(juce::Colour(12,12,14));
    g.fillRoundedRectangle(R(28,742,1530,100),12.f*sx);
    int sel=proc.selectedMove.load();
    for(int i=0;i<13;i++){
     auto r=brushRect(i); bool on=BRUSH_ORDER[i]==sel;
     g.setColour(on?bc[i]:juce::Colour(32,32,36));
     g.fillRoundedRectangle(R(r.getX(),r.getY(),r.getWidth(),r.getHeight()),10.f*sx);
     g.setColour(bc[i]);
     g.drawRoundedRectangle(R(r.getX(),r.getY(),r.getWidth(),r.getHeight()),10.f*sx,2.5f*sx);
     g.setColour(on?juce::Colours::black:juce::Colours::white);
     g.setFont(juce::Font(juce::FontOptions(23.f*sy)).boldened());
     g.drawFittedText(BRUSH_NAMES[i],
      R(r.getX(),r.getY()+5,r.getWidth(),30).toNearestInt(),
      juce::Justification::centred,1); } }
  // Meters live: pictured segments dim above the level, lit below it
  { auto dim=[&](float x,float w,float peak){
      float db=juce::Decibels::gainToDecibels(juce::jmax(peak,1e-6f));
      float frac=juce::jlimit(0.f,1.f,(db+48.f)/48.f);
      float top=238.f,bottom=472.f;
      g.setColour(juce::Colour(0xd8050505));
      g.fillRect(R(x,top,w,(bottom-top)*(1.f-frac))); };
    dim(1285.f,67.f,proc.inputLevel.load());
    dim(1445.f,68.f,proc.outputLevel.load()); }
  // SIMPLE PAINT VIEW, inside his pictured black strip only (40,185,
  // 1120x310): waveform + word on every section + painted FX colour.
  // Before LEARN the pictured face shows exact, nothing drawn here.
  { int gc=juce::jlimit(0,2048,proc.gridCount.load());
    int mc=juce::jlimit(0,256,proc.markCount.load());
    if(gc>0){
     double end=juce::jmax(proc.waveEnd.load(),proc.grid[size_t(gc-1)].load()+0.5);
     auto xFor=[&](double pos){ return 45.f+float(juce::jlimit(0.0,1.0,pos/end))*1110.f; };
     g.setColour(juce::Colours::black);
     g.fillRoundedRectangle(R(40,185,1120,310),14.f*sx);
     static const juce::Colour moveCol[13]={
      juce::Colour(230,30,40),juce::Colour(255,120,30),juce::Colour(255,205,60),
      juce::Colour(80,200,255),juce::Colour(190,90,255),juce::Colour(60,220,140),
      juce::Colour(255,80,200),juce::Colour(160,160,170),juce::Colours::white,
      juce::Colour(255,60,90),juce::Colour(200,140,80),
      juce::Colour(255,240,180),juce::Colour(120,40,160)};
     static const char* moveNames[13]={"CHOP","DOUBLE","REVERSE","FREEZE","SOLO","AUTO",
      "THROWBACK","TIN CAN","WIPE","RAT-TAT","REEL SLOW","HALO","BASEMENT"};
     auto words=proc.lyricWords();
     // painted sections first, under waveform and words
     for(int i=0;i<mc;i++){
      double mp=proc.marks[size_t(i)].pos.load(); int mv=juce::jlimit(0,12,proc.marks[size_t(i)].move.load());
      int idx=-1; for(int j=0;j<gc;j++)if(std::abs(proc.grid[size_t(j)].load()-mp)<0.001)idx=j;
      if(idx<0)continue;
      double secEnd=idx+1<gc?proc.grid[size_t(idx+1)].load():end;
      g.setColour(moveCol[mv].withAlpha(0.38f));
      g.fillRect(R(xFor(mp),215.f,juce::jmax(3.f,xFor(secEnd)-xFor(mp)),230.f));
      g.setColour(moveCol[mv]);
      g.setFont(juce::Font(juce::FontOptions(20.f*sy)).boldened());
      g.drawFittedText(moveNames[mv],R(xFor(mp),438.f,juce::jmax(3.f,xFor(secEnd)-xFor(mp)),24.f).toNearestInt(),
                       juce::Justification::centred,1); }
     // waveform peaks captured during LEARN
     g.setColour(juce::Colour(255,210,120));
     for(int b=0;b<SlicerProcessor::waveBins;b++){
      double t0=double(b)*0.1; if(t0>end)break;
      float pk=proc.wavePeak[size_t(b)].load(); if(pk<=0.001f)continue;
      float x=xFor(t0), hh=juce::jlimit(2.f,70.f,pk*70.f);
      g.fillRect(R(x,345.f-hh,juce::jlimit(1.5f,6.f,1110.f*0.1f/float(end)),2.f*hh)); }
     // word on every section, two rows so close words stay readable
     for(int i=0;i<gc;i++){
      double secEnd=i+1<gc?proc.grid[size_t(i+1)].load():end;
      float x0=xFor(proc.grid[size_t(i)].load()), x1=xFor(secEnd);
      g.setColour(juce::Colour(0x66ffffff));
      g.fillRect(R(x0,215.f,1.5f,230.f));
      juce::String w=i<words.size()?words[i]:("WORD "+juce::String(i+1));
      g.setColour(juce::Colours::white);
      g.setFont(juce::Font(juce::FontOptions(26.f*sy)).boldened());
      g.drawFittedText(w,R(x0+2.f,(i%2==0)?218.f:248.f,juce::jmax(10.f,x1-x0-4.f),30.f).toNearestInt(),
                       juce::Justification::centred,1); }
     double pp=proc.playPosition();
     if(pp>=0.0){ g.setColour(juce::Colours::white);
      g.fillRect(R(xFor(pp)-1.f,215.f,2.5f,230.f)); }
     g.setColour(juce::Colour(255,210,120));
     g.setFont(juce::Font(juce::FontOptions(22.f*sy)).boldened());
     g.drawFittedText(words.size()>0
       ? juce::String(gc)+" WORDS  "+juce::String(mc)+" PAINTED  BRUSH: "+moveNames[juce::jlimit(0,12,proc.selectedMove.load())]+"  tap effect, tap word"
       : juce::String(gc)+" WORDS FOUND  tap here, type the words in order",
       R(55,462,1090,28).toNearestInt(),juce::Justification::centredLeft,1); } }
  g.setColour(juce::Colour(255,210,120));
  g.setFont(juce::Font(juce::FontOptions(22.f*sy)).boldened());
  g.drawText("GUTTA SLICER v1.0.17",R(620,952,350,28),
             juce::Justification::centred);
 }
 // Teach writing: only inside its pictured box, only when the box was
 // clicked open. Plain black so the words read clean; closing the box
 // brings his exact pictured face straight back.
 if(proc.apvts.getRawParameterValue("teachOpen")->load()>0.5f){
  float sx=float(getWidth())/W, sy=float(getHeight())/992.f;
  juce::Rectangle<float> box(45.f*sx,855.f*sy,740.f*sx,110.f*sy);
  g.setColour(juce::Colours::black);
  g.fillRoundedRectangle(box,10.f*sx);
  g.setColour(juce::Colour(255,210,120));
  g.setFont(juce::Font(juce::FontOptions(26.f*sy)).boldened());
  juce::Rectangle<float> stepBox(59.f*sx,859.f*sy,712.f*sx,50.f*sy);
  g.drawFittedText(proc.teachText(),stepBox.toNearestInt(),
                   juce::Justification::centredLeft,2);
  // Question + clickable choices inside this same box, no popup. The why
  // shows in the box after a choice is clicked.
  int step=juce::jlimit(0,5,proc.teachStep.load());
  const TeachQ& tq=TEACH_Q[step];
  g.setColour(juce::Colours::white);
  g.setFont(juce::Font(juce::FontOptions(24.f*sy)).boldened());
  if(teachAnsweredStep==step){
   juce::Rectangle<float> whyBox(59.f*sx,912.f*sy,712.f*sx,48.f*sy);
   g.setColour(teachAnsweredRight?juce::Colour(120,255,140)
                                  :juce::Colour(255,140,120));
   g.drawFittedText(juce::String(teachAnsweredRight?"Right. ":"Not quite. ")+tq.why,
                    whyBox.toNearestInt(),juce::Justification::centredLeft,2);
  }else{
   juce::Rectangle<float> qBox(59.f*sx,906.f*sy,712.f*sx,24.f*sy);
   g.drawFittedText(tq.q,qBox.toNearestInt(),juce::Justification::centredLeft,1);
   for(int i=0;i<2;i++){
    juce::Rectangle<float> cBox((i==0?55.f:425.f)*sx,932.f*sy,360.f*sx,30.f*sy);
    g.setColour(juce::Colour(255,210,120));
    g.drawRoundedRectangle(cBox,6.f*sx,2.f*sx);
    g.setColour(juce::Colours::white);
    g.drawFittedText(juce::String(i==0?"A. ":"B. ")+tq.choice[i],
                     cBox.reduced(8.f*sx,2.f*sy).toNearestInt(),
                     juce::Justification::centredLeft,1);}}}}
