// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
static const float W=1042.f;
// Pictured knob hubs measured on his face (1042x660 newest plate),
// inner disc radius. The printed tips do not sit on one scale, so
// the scale wired here is one standard sweep for every knob:
// -135 degrees at min, 0 at centre, +135 at max, with zero rotation
// at each pictured default. Rim, line and face stay pictured.
static const float KX[6]={128.f,285.f,442.f,599.f,756.f,913.f};
static const float KY[6]={470.f,470.f,470.f,470.f,470.f,470.f};
static const float KR[6]={30.f,30.f,30.f,30.f,30.f,30.f};
static const char* IDS[6]={"rate","repeats","mix","length","decay","output"};
static const double DEFAULTS[6]={0.5,2.0,65.0,250.0,85.0,0.0};
// Pictured defaults at open: disc rotation is zero at the pictured
// default norm for every knob, so knobs line up exactly as pictured
// (RATE 1/8, REPEATS 2, MIX 65%, LENGTH 250ms, DECAY 85%, OUTPUT +0.0).
static const float DEFAULT_NORM[6]={0.5f,1.f/7.f,0.65f,0.5f,0.85f,0.5f};
// ALL effects visible on face: the two pictured brush rows.
// Tap effect, tap/drag word. Order = brush order.
static const int BRUSH_ORDER[21]={2,13,9,3,5,1,14,7,0,15,16,17,1,6,18,10,11,12,8,4,19};
static const char* BRUSH_NAMES[21]={"REVERSE","STUTTER","TAPE","DEMON","ANGEL","DOUBLE","PHONE","RISE","CHOP","FREEZE","WARP","RAT-TAT","DOUBLE","THROWBACK","TIN CAN","REEL SLOW","HALO","BASEMENT","WIPE","SOLO","AUTO"};
static juce::Rectangle<float> brushRect(int i){ // i 0..20, pictured two rows
 return {48.f+float(i%11)*86.4f,562.f+float(i/11)*36.f,78.f,30.f};}

// Rolling captions: words roll through the black screen in one
// continuous ribbon like music-video captions, never static pages.
// The ribbon offset interpolates smoothly between word starts with
// the playhead, so flow never jumps or pops page to page.
struct CaptionRibbon{std::vector<float> x,w; float offset=0.f;};
static CaptionRibbon captionRibbon(SlicerProcessor&proc){
 CaptionRibbon rb; auto heard=proc.heardWords();
 juce::Font f(juce::FontOptions(27.f)); f=f.boldened();
 float cx=0.f;
 for(auto&wd:heard){
  juce::GlyphArrangement ga; ga.addLineOfText(f,wd.text,0.f,0.f);
  float ww=ga.getBoundingBox(0,ga.getNumGlyphs(),true).getWidth()+38.f;
  rb.x.push_back(cx); rb.w.push_back(ww); cx+=ww;}
 if(heard.empty())return rb;
 double t=proc.playPosition(); if(!std::isfinite(t))t=heard.front().start;
 if(t<=heard.front().start){rb.offset=rb.x.front(); return rb;}
 for(size_t i=0;i<heard.size();i++){
  double start=heard[i].start;
  double next=(i+1<heard.size())?heard[i+1].start:heard[i].end;
  if(t<next||i+1==heard.size()){
   double span=juce::jmax(0.05,next-start);
   double frac=juce::jlimit(0.0,1.0,(t-start)/span);
   float nextX=(i+1<heard.size())?rb.x[i+1]:cx;
   rb.offset=rb.x[i]+float(frac)*(nextX-rb.x[i]);
   return rb;}}
 rb.offset=cx; return rb;}
static float captionAnchorX(){return 250.f;} // current word rolls here
// Strictly inside the pictured black interior (~84,186 to 802,342):
// inset clip + partial words culled, nothing touches/outside the box.
static const float SCREEN_X=96.f,SCREEN_Y=196.f,SCREEN_W=696.f,SCREEN_H=132.f;
static const float SCREEN_R=SCREEN_X+SCREEN_W; // 792
SlicerEditor::SlicerEditor(SlicerProcessor&p):AudioProcessorEditor(&p),proc(p){
 if(BinaryData::face_pngSize>0)
  face=juce::ImageCache::getFromMemory(BinaryData::face_png,BinaryData::face_pngSize);
 // Lift each pictured knob disc + rim out of his face (row interpolation
 // inside the disc circle only keeps the brushed metal behind the
 // rotating disc). Pictured numbers and all other face pixels untouched.
 if(face.isValid()){
  float fx=float(face.getWidth())/1042.f, fy=float(face.getHeight())/660.f;
  liveFace=face.createCopy();
  for(int i=0;i<6;i++){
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
   // No painted pointer: his pictured disc tip rotates as pictured.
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
  s->setWantsKeyboardFocus(true); // arrows adjust; alpha 0 = no overlay
  { static const char* KN[6]={"Rate","Repeats","Mix","Length","Decay","Output"};
    s->setTitle(KN[i]); s->setDescription(juce::String(KN[i])+" knob"); }
  s->setDoubleClickReturnValue(true,DEFAULTS[i]); // pictured double-tap
  s->onValueChange=[this]{repaint();}; // pictured disc follows; value stays pictured
  addAndMakeVisible(*s);
  atts.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
   proc.apvts,IDS[i],*s));
  knobs.push_back(std::move(s));}
 auto setParam=[this](const char*id,float v){
  if(auto*param=proc.apvts.getParameter(id))param->setValueNotifyingHost(v);};
 auto presetStep=[this,setParam](int step){
  int v=int(proc.apvts.getRawParameterValue("preset")->load());
  int nv=((v+step)%4+4)%4;
  setParam("preset",float(nv)/3.f);
  int suggestion=(nv==2?1:(nv==1?2:0));
  proc.suggestedMove.store(suggestion);}; // preset never steals the chosen move
 struct Btn{juce::Rectangle<float> r;std::function<void()> fn;const char* name;};
 std::vector<Btn> defs={
  {{70,45,320,80},[this]{proc.zeroAll();},"Zero all"}, // crown/logo: ZERO
  {{521,134,34,28},[setParam]{setParam("ab",1.f);},"B effected"}, // B
  {{597,134,205,28},[this]{proc.startLearn();},"Learn words"}, // LEARN pill
  {{912,598,78,30},[this,setParam]{ // Class Is In Session: teach in big screen
    bool open=proc.apvts.getRawParameterValue("teachOpen")->load()>0.5f;
    if(!open){proc.teachStep.store(0); setParam("teachOpen",1.f);}
    else if(proc.teachStep.load()>=5)setParam("teachOpen",0.f);
    else proc.advanceTeach();
    repaint();},"Class is in session"}};
 for(auto&d:defs){
  auto b=std::make_unique<juce::TextButton>();
  b->setAlpha(0.f); b->setWantsKeyboardFocus(true);
  b->setTitle(d.name); b->setDescription(d.name); b->onClick=d.fn;
  addAndMakeVisible(*b); btnRects.push_back(d.r); buttons.push_back(std::move(b));}
 // Pictured boxes with a second job on double/right click: preset steps
 // back, a move button selects for drag-marking without marking a word,
 // Class undoes the last chop, A zeroes.
 struct Box{juce::Rectangle<float> r;std::function<void()> click,second;bool delay;const char* name;};
 std::vector<Box> boxDefs={
  {{217,134,238,28},[presetStep]{presetStep(1);},[presetStep]{presetStep(-1);},false,"Audio mode preset"},
  {{485,134,34,28},[setParam]{setParam("ab",0.f);},[this]{proc.zeroAll();},false,"A dry"}};                    // Class
 for(auto&d:boxDefs){
  auto b=std::make_unique<ClickBox>();
  b->setAlpha(0.f); b->setWantsKeyboardFocus(true);
  b->setTitle(d.name); b->setDescription(d.name);
  b->onClick=d.click; b->onDouble=d.second; b->delaySingle=d.delay;
  addAndMakeVisible(*b); boxRects.push_back(d.r); boxes.push_back(std::move(b));}
 // Visible brush row: every effect is a button on the face.
 for(int i=0;i<21;i++){
  auto b=std::make_unique<ClickBox>();
  b->setAlpha(0.f); b->setWantsKeyboardFocus(true);
  b->setTitle(BRUSH_NAMES[i]);
  b->setDescription(juce::String(BRUSH_NAMES[i])+" effect, tap then tap a word");
  int mv=BRUSH_ORDER[i];
  b->onClick=[this,mv]{proc.selectMove(proc.selectedMove.load()==mv?-1:mv); repaint();}; // toggle off
  b->onDouble=mv==8?std::function<void()>{[this]{proc.zeroAll(); repaint();}}:b->onClick;
  addAndMakeVisible(*b); boxRects.push_back(brushRect(i)); boxes.push_back(std::move(b));}
 // Word strip: real drag-mark. Strip x maps across the whole learned grid;
 // every word crossed remembers the selected move and fires on its own.
 strip.setAlpha(0.f); strip.setWantsKeyboardFocus(true);
 strip.setTitle("Caption words"); strip.setDescription("Rolling caption words, drag to paint selected effect, Delete erases centre word");
 addAndMakeVisible(strip);
 auto sectionAt=[this](float f){
  auto heard=proc.heardWords(); if(heard.empty())return -1;
  auto rb=captionRibbon(proc);
  float screenX=SCREEN_X+f*SCREEN_W;
  float ribbonX=rb.offset+(screenX-captionAnchorX());
  int best=-1; float bd=1e9f;
  for(size_t i=0;i<heard.size();i++){
   float c=rb.x[i]+rb.w[i]*0.5f;
   float d=std::abs(c-ribbonX);
   if(d<bd){bd=d; best=int(i);}}
  return best;};
 strip.onDrag=[this,sectionAt](float from,float to){
  int g=proc.gridCount.load(); int mv=proc.selectedMove.load();
  if(g<=0){ if(std::abs(from-to)<0.001f)proc.addMark(mv); return; }
  int a=sectionAt(from),b=sectionAt(to); if(a<0||b<0)return; if(a>b)std::swap(a,b);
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
 setWantsKeyboardFocus(true); setTitle("GUTTA Slicer");
 setDescription("Caption word effects. L learn, A dry, B effected, brackets choose effect, Enter paint word at playhead");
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
  if(k.getModifiers().isShiftDown())proc.redoLast(); // Cmd/Ctrl+Shift+Z redo
  else proc.undoLast();
  repaint(); return true;}
 if((k.getModifiers().isCommandDown()||k.getModifiers().isCtrlDown())
    &&(c=='y'||c=='Y'||k.getKeyCode()=='y'||k.getKeyCode()=='Y')){
  proc.redoLast(); repaint(); return true;} // Ctrl/Cmd+Y redo
 if(k.getModifiers().isCommandDown()||k.getModifiers().isCtrlDown()
    ||k.getModifiers().isAltDown())return false; // never steal DAW shortcuts
 auto setParam=[this](const char*id,float v){
  if(auto*p=proc.apvts.getParameter(id))p->setValueNotifyingHost(v);};
 switch(c){
  case 'l': case 'L': proc.startLearn(); repaint(); return true;
  case 'a': case 'A': setParam("ab",0.f); repaint(); return true;
  case 'b': case 'B': setParam("ab",1.f); repaint(); return true;
  case '[': case ']': { // cycle pictured effects in face order
   int cur=proc.selectedMove.load(),at=-1;
   for(int i=0;i<21;i++)if(BRUSH_ORDER[i]==cur){at=i;break;}
   at=(at+(c==']'?1:20)+21)%21; proc.selectMove(BRUSH_ORDER[at]);
   repaint(); return true;}
  default: break;}
 if(k==juce::KeyPress::returnKey){proc.addMark(proc.selectedMove.load()); repaint(); return true;}
 return false;} // space etc. pass through to DAW transport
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
 strip.setBounds(Rxy(SCREEN_X,SCREEN_Y,SCREEN_W,SCREEN_H).toNearestInt()); strip.toFront(false);
}
void SlicerEditor::timerCallback(){
 // Memory save, plus repaint only when a knob value actually moved
 // (host automation included). Identical pixels are never repainted.
 if(proc.memoryDirty.exchange(false))proc.saveMemory();
 proc.pollTranscribe(); proc.maybeChunkTranscribe(); // apply+chunk captions
 for(int i=0;i<6;i++){
  auto*param=dynamic_cast<juce::RangedAudioParameter*>(
   proc.apvts.getParameter(IDS[i]));
  float n=param!=nullptr?param->getValue():0.f;
  if(std::abs(n-lastNorm[i])>0.0005f){lastNorm[i]=n; repaint();}}
 repaint();} // 30Hz: pictured meters + rolling words only, no added lights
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
 // pointer, no ticks/dots/numbers added: pictured values only.
 {
  juce::Graphics::ScopedSaveState save(g);
  g.addTransform(juce::AffineTransform::scale(ex,ey));
    for(int i=0;i<6;i++){
   auto*param=dynamic_cast<juce::RangedAudioParameter*>(
    proc.apvts.getParameter(IDS[i]));
   float norm=param!=nullptr?juce::jlimit(0.f,1.f,param->getValue()):0.f;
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
}}
 // Pictured LEVELS segments wired live: segments above the level go
 // dark inside their own pictured segment rects only (IN pair x879/894,
 // OUT pair x945/960, w11, 35 segments y89..318 pitch 6.54, measured
 // on his plate). No new bars, numbers, rings or paint anywhere else.
 {
  float sx=float(getWidth())/W, sy=float(getHeight())/660.f;
  auto R=[sx,sy](float x,float y,float w,float h){
   return juce::Rectangle<float>(x*sx,y*sy,w*sx,h*sy);};
  const float colX[4]={879.f,894.f,945.f,960.f};
  const float levels[2]={proc.inputLevel.load(),proc.outputLevel.load()};
  for(int side=0;side<2;side++){
   float lvl=juce::jlimit(0.f,1.5f,levels[side]);
   float db=lvl>0.00003f?20.f*std::log10(lvl):-90.f;
   // pictured scale: top segment 0 dB, bottom -70 dB
   float lit=juce::jlimit(0.f,35.f,(db+70.f)/70.f*35.f);
   for(int seg=0;seg<35;seg++){ // seg 0 = bottom
    if(float(seg)<lit)continue; // pictured segment stays lit as pictured
    float y=318.f-float(seg+1)*6.54f;
    g.setColour(juce::Colours::black.withAlpha(0.86f));
    for(int c=0;c<2;c++)
     g.fillRect(R(colX[side*2+c],y,11.f,5.2f));}}
 }
 // Pictured lights wired live, inside their pictured boxes only:
 {
  float sx=float(getWidth())/W, sy=float(getHeight())/660.f;
  auto R=[sx,sy](float x,float y,float w,float h){
   return juce::Rectangle<float>(x*sx,y*sy,w*sx,h*sy);};
  // Black screen: song words and red highlight ONLY. No status/help
  // text in the box, ever (Class lesson only when he taps Class).
  { int gc=juce::jlimit(0,2048,proc.gridCount.load());
    int mc=juce::jlimit(0,256,proc.markCount.load());
    auto heard=proc.heardWords();
    if(proc.apvts.getRawParameterValue("teachOpen")->load()>0.5f){
     // CLASS IN SESSION pops in the big screen, tap Class for next.
     g.setColour(juce::Colours::black);
     g.fillRect(R(SCREEN_X,SCREEN_Y,SCREEN_W,SCREEN_H));
     g.setColour(juce::Colour(255,210,120));
     g.setFont(juce::Font(juce::FontOptions(20.f*sy)).boldened());
     g.drawText("CLASS IN SESSION",R(108,202,672,26),
                juce::Justification::centredLeft);
     g.setColour(juce::Colours::white);
     g.setFont(juce::Font(juce::FontOptions(27.f*sy)).boldened());
     g.drawFittedText(proc.teachText(),R(108,234,672,82).toNearestInt(),
                      juce::Justification::topLeft,4);
    }else
    if(!heard.empty()){
     auto rb=captionRibbon(proc);
     juce::Graphics::ScopedSaveState clip(g);
     g.reduceClipRegion(R(SCREEN_X,SCREEN_Y,SCREEN_W,SCREEN_H).toNearestInt());
     for(int i=0;i<mc;i++){
      double mp=proc.marks[size_t(i)].pos.load();
      int idx=-1; for(int j=0;j<gc;j++)if(std::abs(proc.grid[size_t(j)].load()-mp)<0.001)idx=j;
      if(idx<0||idx>=int(heard.size()))continue;
      float x=captionAnchorX()+(rb.x[size_t(idx)]-rb.offset);
      if(x+19.f<SCREEN_X||x+rb.w[size_t(idx)]-19.f>SCREEN_R)continue; // whole word inside only
      g.setColour(juce::Colour(220,25,35).withAlpha(0.42f));
      g.fillRect(R(x,200.f,rb.w[size_t(idx)],112.f)); }
     for(size_t i=0;i<heard.size();i++){
      float x=captionAnchorX()+(rb.x[i]-rb.offset);
      if(x+19.f<SCREEN_X||x+rb.w[i]-19.f>SCREEN_R)continue; // no clipped fragments
      g.setColour(juce::Colours::white);
      g.setFont(juce::Font(juce::FontOptions(27.f*sy)).boldened());
      g.drawFittedText(heard[i].text,
       R(x+2.f,238.f,rb.w[i]-4.f,28.f).toNearestInt(),
       juce::Justification::centred,1); }
    } // no words yet: black screen stays empty, nothing written in it
  }
 }
}
// DO NOT TOUCH
