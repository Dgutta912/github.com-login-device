// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#include <juce_audio_formats/juce_audio_formats.h>
#include "../source/PluginProcessor.h"
#include <cmath>
#include <cstdio>
#include <thread>
#include <functional>
#include <vector>
#include <chrono>
static int checks=0;
#define CHECK(cond) do{checks++; if(!(cond)){ \
 std::printf("FAIL line %d: %s (check %d)\n",__LINE__,#cond,checks); return 1;}}while(0)
struct FakeHead:public juce::AudioPlayHead{
 double pos=0.0; bool playing=true; double bpm=0.0;
 juce::Optional<PositionInfo> getPosition() const override{
  PositionInfo info; info.setTimeInSeconds(pos); info.setIsPlaying(playing);
  if(bpm>0.0)info.setBpm(bpm);
  return info;}};
static void setParam(SlicerProcessor&p,const char*id,float value){
 auto*param=dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id));
 if(param!=nullptr)param->setValueNotifyingHost(param->convertTo0to1(value));}
static float raw(SlicerProcessor&p,const char*id){
 return p.apvts.getRawParameterValue(id)->load();}
static float runBlock(SlicerProcessor&p,FakeHead*head,int channels,float value,int samples=512){
 juce::AudioBuffer<float>buf(channels,samples); juce::MidiBuffer midi;
 for(int c=0;c<channels;c++)for(int i=0;i<samples;i++)buf.setSample(c,i,value);
 p.processBlock(buf,midi);
 if(head!=nullptr&&head->playing)head->pos+=double(samples)/44100.0;
 float peak=0.f;
 if(channels>0)for(int i=0;i<samples;i++)
  peak=juce::jmax(peak,std::abs(buf.getSample(0,i)));
 return peak;}
static void setGrid(SlicerProcessor&p,int count,double step){
 for(int i=0;i<count;i++)p.grid[size_t(i)].store(double(i)*step);
 p.gridCount.store(count);}

// Distinct-by-ear harness: feed a known signal, capture stereo out.
static std::vector<std::array<float,2>> runMove(int move,double seconds,
    const std::function<float(double,int)>& in,float lengthMs=250.f,
    double bpm=0.0,float mix=65.f){
 SlicerProcessor p(false); p.prepareToPlay(44100,512);
 FakeHead head; head.bpm=bpm; p.setPlayHead(&head);
 setParam(p,"length",lengthMs); setParam(p,"mix",mix);
 p.addMarkAt(0.0,move);
 std::vector<std::array<float,2>> out;
 int total=int(seconds*44100);
 for(int at=0;at<total;at+=512){
  juce::AudioBuffer<float>buf(2,512); juce::MidiBuffer midi;
  for(int i=0;i<512;i++){double t=double(at+i)/44100.0;
   buf.setSample(0,i,in(t,0)); buf.setSample(1,i,in(t,1));}
  head.pos=double(at)/44100.0; p.processBlock(buf,midi);
  for(int i=0;i<512;i++)out.push_back({buf.getSample(0,i),buf.getSample(1,i)});}
 p.setPlayHead(nullptr); return out;}
static double rmsWin(const std::vector<std::array<float,2>>&o,double t0,double t1,int ch=0){
 double acc=0; int n=0;
 for(int i=int(t0*44100);i<int(t1*44100)&&i<int(o.size());i++){
  float v=ch<2?o[size_t(i)][size_t(ch)]
              :(o[size_t(i)][0]+o[size_t(i)][1])*0.5f;
  if(ch==3)v=(o[size_t(i)][0]-o[size_t(i)][1])*0.5f;
  acc+=double(v)*v; n++;}
 return n?std::sqrt(acc/n):0;}
static double zcRate(const std::vector<std::array<float,2>>&o,double t0,double t1){
 int zc=0; float prev=0;
 for(int i=int(t0*44100);i<int(t1*44100)&&i<int(o.size());i++){
  float v=o[size_t(i)][0];
  if((prev<0&&v>=0)||(prev>0&&v<=0))zc++;
  if(v!=0)prev=v;}
 return zc/2.0/(t1-t0);}
int main(){
 juce::ScopedJuceInitialiser_GUI init;
 // Opens zero, pictured defaults, A dry exact.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  CHECK(p.markCount.load()==0); CHECK(p.gridCount.load()==0);
  CHECK(!p.learned.load()); CHECK(p.teachStep.load()==0);
  CHECK(std::abs(raw(p,"rate")-0.5f)<0.001f);
  CHECK(std::abs(raw(p,"repeats")-2.f)<0.01f);
  CHECK(std::abs(raw(p,"mix")-65.f)<0.1f);
  CHECK(std::abs(raw(p,"length")-250.f)<0.1f);
  CHECK(std::abs(raw(p,"decay")-85.f)<0.1f);
  CHECK(std::abs(raw(p,"output"))<0.001f);
  CHECK(raw(p,"ab")<0.5f); CHECK(raw(p,"preset")<0.5f);
  // Pictured knob scale: centre of sweep = printed default for RATE
  // (1/8) and LENGTH (250ms skew-centred, not near min linear).
  auto normOf=[&](const char*id){
   auto*param=dynamic_cast<juce::RangedAudioParameter*>(
    p.apvts.getParameter(id));
   return param!=nullptr?param->getValue():-1.f;};
  CHECK(std::abs(normOf("rate")-0.5f)<0.001f);
  CHECK(std::abs(normOf("length")-0.5f)<0.001f);
  CHECK(std::abs(normOf("output")-0.5f)<0.001f);
  CHECK(std::abs(normOf("mix")-0.65f)<0.001f);
  CHECK(std::abs(normOf("decay")-0.85f)<0.001f);
  setParam(p,"length",50.f); CHECK(normOf("length")<0.001f);
  setParam(p,"length",1000.f); CHECK(normOf("length")>0.999f);
  setParam(p,"length",250.f);
  // RATE divisions and REPEATS snap to their printed steps.
  if(auto*param=dynamic_cast<juce::RangedAudioParameter*>(
      p.apvts.getParameter("rate"))){
   param->setValueNotifyingHost(0.6f);
   CHECK(std::abs(raw(p,"rate")-0.5f)<0.001f);}
  if(auto*param=dynamic_cast<juce::RangedAudioParameter*>(
      p.apvts.getParameter("repeats"))){
   param->setValueNotifyingHost(0.55f);
   CHECK(std::abs(raw(p,"repeats")-5.f)<0.01f);}
  setParam(p,"rate",0.5f); setParam(p,"repeats",2.f);
  setParam(p,"output",12.f);
  float peak=runBlock(p,nullptr,2,0.25f);
  CHECK(std::abs(peak-0.25f)<0.001f); // A is true dry, trim does not touch it
  setParam(p,"ab",1.f);
  peak=runBlock(p,nullptr,2,0.1f);
  CHECK(peak>0.35f&&peak<0.45f); // B trim +12 dB
  p.zeroAll();
  CHECK(std::abs(raw(p,"output"))<0.001f); CHECK(raw(p,"ab")<0.5f);
 }
 // Channels: unused cleared, mono works, empty buffers safe, NaN sanitised.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  juce::AudioBuffer<float>buf(4,512); juce::MidiBuffer midi;
  for(int c=0;c<4;c++)for(int i=0;i<512;i++)buf.setSample(c,i,0.3f);
  p.processBlock(buf,midi);
  CHECK(std::abs(buf.getSample(0,10)-0.3f)<0.001f);
  CHECK(buf.getSample(2,10)==0.f); CHECK(buf.getSample(3,10)==0.f);
  CHECK(runBlock(p,nullptr,1,0.2f)>0.19f);
  juce::AudioBuffer<float>empty(0,512); p.processBlock(empty,midi);
  juce::AudioBuffer<float>zero(2,0); p.processBlock(zero,midi);
  juce::AudioBuffer<float>nanBuf(2,512);
  for(int i=0;i<512;i++){
   nanBuf.setSample(0,i,std::nanf(""));
   nanBuf.setSample(1,i,std::numeric_limits<float>::infinity());}
  p.processBlock(nanBuf,midi);
  CHECK(std::isfinite(nanBuf.getSample(0,10)));
  CHECK(nanBuf.getSample(0,10)==0.f); CHECK(nanBuf.getSample(1,10)==0.f);
  CHECK(std::isfinite(p.inputLevel.load()));
  auto layout=[&](juce::AudioChannelSet in,juce::AudioChannelSet out){
   SlicerProcessor::BusesLayout b; b.inputBuses.add(in); b.outputBuses.add(out);
   return p.isBusesLayoutSupported(b);};
  CHECK(layout(juce::AudioChannelSet::mono(),juce::AudioChannelSet::mono()));
  CHECK(layout(juce::AudioChannelSet::mono(),juce::AudioChannelSet::stereo()));
  CHECK(layout(juce::AudioChannelSet::stereo(),juce::AudioChannelSet::mono()));
  CHECK(layout(juce::AudioChannelSet::stereo(),juce::AudioChannelSet::stereo()));
  CHECK(!layout(juce::AudioChannelSet::disabled(),juce::AudioChannelSet::disabled()));
  CHECK(!layout(juce::AudioChannelSet::create5point1(),juce::AudioChannelSet::create5point1()));
 }
 // LEARN cancel keeps the old grid. Lock counts once. Chosen move kept.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  setGrid(p,3,1.0); p.lockLearn();
  CHECK(p.learned.load()); CHECK(p.learnCount.load()==1);
  p.lockLearn(); CHECK(p.learnCount.load()==1);
  p.startLearn(); p.startLearn(); // arm then cancel before play
  CHECK(p.gridCount.load()==3); CHECK(p.learned.load());
  p.selectMove(4); setGrid(p,100,0.3); p.zeroAll(); p.selectMove(4);
  setGrid(p,100,0.3); p.lockLearn();
  CHECK(p.suggestedMove.load()==0); // dense grid suggests chop
  CHECK(p.selectedMove.load()==4);  // chosen move not stolen
  SlicerProcessor q(false); setGrid(q,100,0.3); q.lockLearn();
  CHECK(q.selectedMove.load()==-1); // no invisible preselected brush
  q.selectMove(0); CHECK(q.selectedMove.load()==0);
  q.selectMove(-1); CHECK(q.selectedMove.load()==-1); // toggle off works
  q.addMark(-1); CHECK(q.markCount.load()==0);
  q.addMarkAt(1.0,8); CHECK(q.markCount.load()==0); // WIPE never paints
  SlicerProcessor sparse(false); setGrid(sparse,4,2.0); sparse.lockLearn();
  CHECK(sparse.suggestedMove.load()==2); // sparse suggests reverse
  CHECK(sparse.selectedMove.load()==-1);
  CHECK(sparse.genre.load()==2);
 }
 // Drag-mark many, dedupe replace, undo last only, watery remove, cap.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  setGrid(p,10,0.5); p.lockLearn();
  for(int i=0;i<10;i++)p.markGridIndex(i,0);
  CHECK(p.markCount.load()==10);
  p.markGridIndex(4,2);
  CHECK(p.markCount.load()==10); CHECK(p.marks[4].move.load()==2);
  p.markGridIndex(-1,0); p.markGridIndex(99,0);
  CHECK(p.markCount.load()==10);
  p.undoLast(); // undo the replace: word 4 back to CHOP, count stays
  CHECK(p.markCount.load()==10); CHECK(p.marks[4].move.load()==0);
  p.redoLast(); CHECK(p.marks[4].move.load()==2); // redo reapplies
  p.undoLast(); p.undoLast(); CHECK(p.markCount.load()==9);
  p.redoLast(); CHECK(p.markCount.load()==10);
  p.eraseMarkAt(2.0); CHECK(p.markCount.load()==9); // eraser
  p.undoLast(); CHECK(p.markCount.load()==10);      // erase undone
  p.redoLast(); CHECK(p.markCount.load()==9);       // erase redone
  p.undoLast(); CHECK(p.markCount.load()==10);
  p.undoLast(); CHECK(p.markCount.load()==9);
  CHECK(p.marks[0].move.load()==0); // earlier marks stay
  p.addMarkAt(20.0,5); CHECK(p.markCount.load()==10);
  p.removeLastWatery(); CHECK(p.markCount.load()==9);
  p.removeLastWatery(); CHECK(p.markCount.load()==9);
  p.addMarkAt(-1.0,0); p.addMarkAt(std::nan(""),0);
  CHECK(p.markCount.load()==9);
  p.zeroAll();
  for(int i=0;i<300;i++)p.addMarkAt(double(i)*0.25,i%6);
  CHECK(p.markCount.load()==256);
  p.undoLast(); CHECK(p.markCount.load()==255);
 }
 // Rate and preset remembered per mark, state roundtrip keeps them.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  setParam(p,"rate",0.f); setParam(p,"preset",2.f);
  p.selectMove(2); p.addMarkAt(1.0,2);
  setParam(p,"rate",1.f); setParam(p,"preset",3.f);
  CHECK(std::abs(p.marks[0].rate.load())<0.01f);
  CHECK(p.marks[0].preset.load()==2);
  setGrid(p,5,0.5); p.gridCount.store(5);
  juce::MemoryBlock data; p.getStateInformation(data);
  SlicerProcessor q(false); q.setStateInformation(data.getData(),int(data.getSize()));
  CHECK(q.markCount.load()==1); CHECK(q.gridCount.load()==5); CHECK(q.learned.load());
  CHECK(q.selectedMove.load()==2);
  CHECK(std::abs(q.marks[0].rate.load())<0.01f);
  CHECK(q.marks[0].preset.load()==2);
  q.marks[0].pos.store(-5.0); q.marks[0].move.store(99);
  juce::MemoryBlock broken; q.getStateInformation(broken);
  SlicerProcessor r(false); r.setStateInformation(broken.getData(),int(broken.getSize()));
  CHECK(r.markCount.load()==0); // broken mark dropped, never fires
 }
 // Teach: six what+why steps, wraps, carries counts.
 {
  SlicerProcessor p(false);
  for(int i=0;i<6;i++){
   CHECK(p.teachText().contains("why:"));
   p.advanceTeach();}
  CHECK(p.teachStep.load()==0);
  CHECK(p.teachText().contains("LEARN"));
  p.advanceTeach(); CHECK(p.teachText().contains("CHOP"));
 }
 // Programs are the four presets, choosable.
 {
  SlicerProcessor p(false);
  CHECK(p.getNumPrograms()==4);
  CHECK(p.getProgramName(1)=="REVERSE RISER INTRO");
  p.setCurrentProgram(1); CHECK(p.getCurrentProgram()==1);
  p.setCurrentProgram(99); CHECK(p.getCurrentProgram()==3);
  p.setCurrentProgram(0); CHECK(p.getCurrentProgram()==0);
 }
 // Whole-song LEARN on a fake host clock: bursts lock sorted, loop pass
 // adds no duplicates, stop locks. No timer involved.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  FakeHead head; p.setPlayHead(&head);
  p.startLearn();
  for(int pass=0;pass<2;pass++){
   head.pos=0.0; head.playing=true;
   for(int blk=0;blk<260;blk++){
    double t=head.pos;
    float v=(std::fmod(t,0.5)<0.03)?0.6f:0.0005f;
    runBlock(p,&head,2,v);}}
  head.playing=false; runBlock(p,&head,2,0.f);
  CHECK(p.learned.load());
  CHECK(p.gridCount.load()>=4); CHECK(p.gridCount.load()<=10);
  for(int i=1;i<p.gridCount.load();i++)
   CHECK(p.grid[size_t(i)].load()>p.grid[size_t(i-1)].load());
  CHECK(p.learnCount.load()==1);
  p.setPlayHead(nullptr);
 }
 // Every move fires automatic on its word, audible vs dry.
 for(int move=0;move<20;move++){ if(move==8)continue; // WIPE erases, no FX
  auto out=runMove(move,1.6,[](double t,int){
   return float(0.5*std::sin(6.2831853*220.0*t));});
  double diff=0; int n=0;
  for(int i=0;i<int(out.size());i++){
   double dry=0.5*std::sin(6.2831853*220.0*double(i)/44100.0);
   diff+=(out[size_t(i)][0]-dry)*(out[size_t(i)][0]-dry); n++;}
  double diffRms=std::sqrt(diff/n);
  std::printf("move %d diffRMS %.3f\n",move,diffRms);
  CHECK(diffRms>0.03);}
 // Restart fires the mark again. Seek landing on the word fires it.
 // Seek skipping past the word does not fire it late.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  FakeHead head; p.setPlayHead(&head);
  setParam(p,"length",100.f); setParam(p,"mix",100.f);
  p.addMarkAt(0.0,0);
  float heard=0.f;
  for(int blk=0;blk<60;blk++){
   float peak=runBlock(p,&head,2,(blk<10)?0.5f:0.f);
   if(blk>=8&&blk<18)heard=juce::jmax(heard,peak);} // chop stutter window
  CHECK(heard>0.05f);
  head.pos=0.0; heard=0.f; // restart from the top
  for(int blk=0;blk<60;blk++){
   float peak=runBlock(p,&head,2,(blk<10)?0.5f:0.f);
   if(blk>=8&&blk<18)heard=juce::jmax(heard,peak);}
  CHECK(heard>0.05f);
  head.pos=5.0; heard=0.f; // skipped the word: no late fire
  for(int blk=0;blk<60;blk++){
   float peak=runBlock(p,&head,2,(blk<10)?0.5f:0.f);
   if(blk>=20)heard=juce::jmax(heard,peak);}
  CHECK(heard<0.01f);
  p.setPlayHead(nullptr);
 }
 // Reverse riser preset, choosable, swells after the top capture.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  FakeHead head; p.setPlayHead(&head);
  setParam(p,"preset",1.f); setParam(p,"ab",1.f);
  float heard=0.f;
  for(int blk=0;blk<220;blk++){
   float peak=runBlock(p,&head,2,(blk<70)?0.5f:0.f);
   if(blk>=90)heard=juce::jmax(heard,peak);}
  CHECK(heard>0.05f);
  p.setPlayHead(nullptr);
 }
 // Angel choir bends only its word: after it ends, audio passes exact.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  FakeHead head; p.setPlayHead(&head);
  setParam(p,"length",100.f);
  p.addMarkAt(0.0,5);
  for(int blk=0;blk<80;blk++)runBlock(p,&head,2,0.4f);
  juce::AudioBuffer<float>buf(2,512); juce::MidiBuffer midi;
  for(int c=0;c<2;c++)for(int i=0;i<512;i++)buf.setSample(c,i,0.33f);
  p.processBlock(buf,midi);
  CHECK(std::abs(buf.getSample(0,100)-0.33f)<0.001f);
  p.setPlayHead(nullptr);
 }
 // Editor opens at pictured size, snapshot is the face, Ctrl+Z undoes.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
  CHECK(ed->getWidth()==834); CHECK(ed->getHeight()==528);
  ed->setSize(660,418); CHECK(ed->getWidth()==660);
  ed->setSize(1042,660); CHECK(ed->getWidth()==1042);
  ed->setSize(834,528);
  juce::Image img=ed->createComponentSnapshot(ed->getLocalBounds());
  CHECK(img.isValid()); CHECK(img.getWidth()==834);
  p.addMarkAt(1.0,0); CHECK(p.markCount.load()==1);
  bool handled=ed->keyPressed(juce::KeyPress('z',juce::ModifierKeys::ctrlModifier,0));
  CHECK(handled); CHECK(p.markCount.load()==0);
 }
 // Repeatability toward 1000 exact: same scenario, same numbers, every run.
 for(int iter=0;iter<160;iter++){
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  setGrid(p,12,0.4); p.lockLearn();
  CHECK(p.learned.load()); CHECK(p.gridCount.load()==12);
  for(int i=0;i<12;i++)p.markGridIndex(i,i%6);
  CHECK(p.markCount.load()==12);
  p.markGridIndex(3,2);
  CHECK(p.markCount.load()==12); CHECK(p.marks[3].move.load()==2);
  p.undoLast(); CHECK(p.markCount.load()==12); CHECK(p.marks[3].move.load()==3);
  p.undoLast(); CHECK(p.markCount.load()==11);
  juce::MemoryBlock data; p.getStateInformation(data);
  SlicerProcessor q(false); q.setStateInformation(data.getData(),int(data.getSize()));
  CHECK(q.markCount.load()==11); CHECK(q.gridCount.load()==12);
  q.zeroAll();
  CHECK(q.markCount.load()==0); CHECK(!q.learned.load());
 }
 // Knobs LIVE after marking: marked at MIX 0, turned to 100 after,
 // the chop must fire at the live knob, not the mark snapshot.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  FakeHead head; p.setPlayHead(&head);
  setParam(p,"mix",0.f); setParam(p,"length",250.f);
  p.addMarkAt(0.0,0);
  setParam(p,"mix",100.f); setParam(p,"length",100.f);
  float heard=0.f;
  for(int blk=0;blk<90;blk++){
   float peak=runBlock(p,&head,2,(blk<10)?0.5f:0.f);
   if(blk>=8&&blk<18)heard=juce::jmax(heard,peak);}
  std::printf("live-knob-after-mark heard %.3f\n",double(heard));
  CHECK(heard>0.05f);
  p.setPlayHead(nullptr);
 }
 // Teach never auto-shows on state restore.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  setParam(p,"teachOpen",1.f); p.teachStep.store(2);
  juce::MemoryBlock mb; p.getStateInformation(mb);
  SlicerProcessor q(false); q.prepareToPlay(44100,512);
  q.setStateInformation(mb.getData(),int(mb.getSize()));
  CHECK(raw(q,"teachOpen")<0.5f);
 }
 // CC CAPTIONS ONLY: words on sections, paint, erase, state. No bars.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  setGrid(p,7,0.5);
  p.setHeardWords({{"GUTTA",0,0.4},{"MUSIC",0.5,0.9},{"FOREVER",1.0,1.4},
   {"DREAM",1.5,1.9},{"BIG",2.0,2.4},{"STAY",2.5,2.9},{"REAL",3.0,3.4}});
  CHECK(p.heardWords().size()==7); CHECK(p.heardWords()[2].text=="FOREVER");
  p.markGridIndex(2,0); p.markGridIndex(5,2); // paint FOREVER chop, STAY reverse
  CHECK(p.markCount.load()==2);
  p.eraseMarkAt(1.0); CHECK(p.markCount.load()==1); // right-click erase
  CHECK(p.marks[0].move.load()==2);
  juce::MemoryBlock mb; p.getStateInformation(mb);
  SlicerProcessor q(false); q.setStateInformation(mb.getData(),int(mb.getSize()));
  CHECK(q.heardWords().size()==7); CHECK(q.heardWords()[6].text=="REAL");
  CHECK(q.markCount.load()==1);
  q.zeroAll(); CHECK(q.heardWords().empty()); CHECK(q.gridCount.load()==0);
 }


 // DISTINCT BY EAR audit: each effect sounds like its name, only
 // DOUBLE doubles. Spec signatures, not code mirrors.
 {
  auto sine=[](double f){return [f](double t,int){
   return float(0.5*std::sin(6.2831853*f*t));};};
  auto burst=[](double t,int){ // word burst at start, then silence
   return t<0.03?float(0.7*std::sin(6.2831853*880.0*t)):0.f;};
  // CHOP gated stutter, no replay after window, no stereo layer
  { auto o=runMove(0,1.2,sine(220));
    double mn=1e9,mx=0;
    for(double t=0.15;t<0.46;t+=0.02){
     double r=rmsWin(o,t,t+0.02); mn=juce::jmin(mn,r); mx=juce::jmax(mx,r);}
    std::printf("CHOP gate min/max %.3f/%.3f side %.3f\n",mn,mx,rmsWin(o,0.15,0.45,3));
    CHECK(mn<mx*0.62); CHECK(rmsWin(o,0.15,0.45,3)<0.02);
    CHECK(std::abs(rmsWin(o,0.7,1.0)-0.354)<0.03); } // dry exact after
  // DOUBLE dry+layer, stereo spread, no replay after
  { auto o=runMove(1,1.2,sine(220));
    std::printf("DOUBLE side %.3f rms %.3f\n",rmsWin(o,0.1,0.4,3),rmsWin(o,0.1,0.4));
    CHECK(rmsWin(o,0.1,0.4)>0.38); // center layer adds level, beat side untouched
    CHECK(std::abs(rmsWin(o,0.7,1.0)-0.354)<0.03); }
  // SOLO word upfront, sides/beat ducked, no replay
  { auto o=runMove(4,1.2,[](double t,int c){
     float mid=float(0.4*std::sin(6.2831853*440.0*t));
     float side=float(0.4*std::sin(6.2831853*110.0*t))*(c? -1.f:1.f);
     return mid+side;});
    std::printf("SOLO mid %.3f side %.3f\n",rmsWin(o,0.1,0.4,2),rmsWin(o,0.1,0.4,3));
    CHECK(std::abs(rmsWin(o,0.1,0.4,3)-0.283)<0.02); // beat side dry untouched
    CHECK(rmsWin(o,0.1,0.4,2)>0.30);      // word upfront
    CHECK(rmsWin(o,0.7,1.0,3)>0.24); }    // dry back after, no replay
  // ANGEL harmony chord up, no replay (pictured AUTO slot)
  { auto o=runMove(5,1.2,sine(220));
    double z=zcRate(o,0.15,0.42);
    std::printf("ANGEL zc %.0f rms %.3f\n",z,rmsWin(o,0.15,0.42));
    CHECK(z>260); CHECK(rmsWin(o,0.15,0.42)>0.16);
    CHECK(std::abs(rmsWin(o,0.7,1.0)-0.354)<0.03); }
  // REVERSE true backwards swell into forward word
  { auto o=runMove(2,1.7,burst);
    std::printf("REVERSE early %.3f late-swell %.3f forward %.3f\n",
     rmsWin(o,0.55,0.8),rmsWin(o,0.9,0.99),rmsWin(o,1.0,1.08));
    CHECK(rmsWin(o,0.9,0.99)>rmsWin(o,0.55,0.8)*2.0);
    CHECK(rmsWin(o,1.0,1.08)>0.08); }
  // DEMON sub deep + growl modulation, strong, no replay
  { auto o=runMove(3,1.2,sine(220));
    double z=zcRate(o,0.15,0.42),mn=1e9,mx=0;
    for(double t=0.15;t<0.42;t+=0.01){
     double r=rmsWin(o,t,t+0.01); mn=juce::jmin(mn,r); mx=juce::jmax(mx,r);}
    std::printf("DEMON zc %.0f rms %.3f growl min/max %.3f/%.3f\n",
     z,rmsWin(o,0.15,0.42),mn,mx);
    CHECK(z>80&&z<150); CHECK(rmsWin(o,0.15,0.42)>0.24);
    CHECK(mn<mx*0.82); // growl AM present, not smooth basement
    CHECK(std::abs(rmsWin(o,0.7,1.0)-0.354)<0.03); }
  // THROWBACK echo throw kept, decaying repeats
  { auto o=runMove(6,2.2,burst);
    std::printf("THROWBACK echo1 %.3f echo-late %.3f\n",
     rmsWin(o,0.65,0.9),rmsWin(o,1.6,2.0));
    CHECK(rmsWin(o,0.65,0.9)>0.03); }
  // THROW ping-pong: repeat 1 leans L, repeat 2 leans R
  { auto o=runMove(6,2.2,burst);
    double l1=rmsWin(o,0.63,0.72,0),r1=rmsWin(o,0.63,0.72,1);
    double l2=rmsWin(o,1.26,1.35,0),r2=rmsWin(o,1.26,1.35,1);
    std::printf("THROW pingpong L/R %.3f/%.3f -> %.3f/%.3f\n",l1,r1,l2,r2);
    CHECK(l1>r1*1.8); CHECK(r2>l2*1.8); }
  // Tempo throw: 120 BPM, RATE 1/8 = 250ms repeat, echo lands early
  { auto o=runMove(6,1.2,burst,250.f,120.0);
    std::printf("THROW tempo echo %.3f\n",rmsWin(o,0.26,0.34));
    CHECK(rmsWin(o,0.26,0.34)>0.03); }
  // REVERSE REVERB tail rings after the forward burst
  { auto o=runMove(2,1.7,burst);
    std::printf("REVERSE reverb tail %.3f\n",rmsWin(o,1.10,1.35));
    CHECK(rmsWin(o,1.10,1.35)>0.004); }
  // Amount: MIX 0 is dry exact, no effect floor
  { auto o=runMove(3,1.2,sine(220),250.f,0.0,0.f);
    std::printf("AMOUNT zero rms %.3f side %.3f\n",
     rmsWin(o,0.15,0.42),rmsWin(o,0.15,0.42,3));
    CHECK(std::abs(rmsWin(o,0.15,0.42)-0.354)<0.02);
    CHECK(rmsWin(o,0.15,0.42,3)<0.02); }
  // RISE reversed drag build: burst lands late
  { auto o=runMove(7,1.4,burst);
    CHECK(rmsWin(o,0.85,0.99)>rmsWin(o,0.52,0.7)*1.6); }
  // TAPE pitch sinks
  { auto o=runMove(9,1.9,sine(330));
    double early=zcRate(o,0.85,1.0),late=zcRate(o,1.35,1.55);
    std::printf("TAPE zc early %.0f late %.0f\n",early,late);
    CHECK(early>late*1.5); }
  // REEL SLOW slow stretch, pitch kept (no frog), lasts double
  { auto o=runMove(10,1.6,[](double t,int){
     return t<0.4?float(0.5*std::sin(6.2831853*220.0*t)):0.f;});
    double z=zcRate(o,0.55,1.05);
    std::printf("REEL SLOW zc %.0f rms-late %.3f\n",z,rmsWin(o,0.9,1.15));
    CHECK(z>190&&z<255); CHECK(rmsWin(o,0.9,1.15)>0.08); }
  // HALO angel up + shimmer, BASEMENT demon strong deep
  { auto o=runMove(11,1.2,sine(220));
    double z=zcRate(o,0.15,0.42);
    std::printf("HALO zc %.0f rms %.3f\n",z,rmsWin(o,0.15,0.42));
    CHECK(z>285); CHECK(rmsWin(o,0.15,0.42)>0.15); }
  { auto o=runMove(12,1.2,sine(220));
    double z=zcRate(o,0.15,0.42);
    std::printf("BASEMENT zc %.0f rms %.3f\n",z,rmsWin(o,0.15,0.42));
    CHECK(z>85&&z<145); CHECK(rmsWin(o,0.15,0.42)>0.22); }
  // STUTTER/RAT-TAT gated repeats, distinct from CHOP, no layer
  for(int mv:{13,17}){ auto o=runMove(mv,1.2,sine(220));
    double mn=1e9,mx=0;
    for(double t=0.15;t<0.46;t+=0.015){double r=rmsWin(o,t,t+0.015);
     mn=juce::jmin(mn,r); mx=juce::jmax(mx,r);}
    std::printf("move %d gate min/max %.3f/%.3f\n",mv,mn,mx);
    CHECK(mn<mx*0.75); CHECK(rmsWin(o,0.15,0.45,3)<0.02); }
  // PHONE bandpass kills lows, TIN CAN resonant band, both clear
  { auto in=[](double t,int){return float(0.4*std::sin(6.2831853*80*t)
      +0.4*std::sin(6.2831853*1000*t));};
    auto o=runMove(14,1.2,in); double z=zcRate(o,0.15,0.42);
    std::printf("PHONE zc %.0f rms %.3f\n",z,rmsWin(o,0.15,0.42));
    CHECK(z>700); CHECK(rmsWin(o,0.15,0.42)>0.12);
    auto o2=runMove(18,1.2,in);
    std::printf("TIN CAN zc %.0f rms %.3f\n",zcRate(o2,0.15,0.42),rmsWin(o2,0.15,0.42));
    CHECK(rmsWin(o2,0.15,0.42)>0.10); }
  // FREEZE smooth sustain after input stops, no dots
  { auto o=runMove(15,1.4,[](double t,int){
      return t<0.25?float(0.5*std::sin(6.2831853*220*t)):0.f;});
    std::printf("FREEZE sustain %.3f\n",rmsWin(o,0.32,0.45));
    CHECK(rmsWin(o,0.32,0.45)>0.06); }
  // WARP pitch bends across word
  { auto o=runMove(16,1.4,sine(220));
    double z1=zcRate(o,0.12,0.25),z2=zcRate(o,0.35,0.48);
    std::printf("WARP zc %.0f -> %.0f\n",z1,z2);
    CHECK(std::abs(z2-z1)>25); }
  // AUTO snaps 240Hz toward 233Hz semitone, not a double
  { auto o=runMove(19,1.4,sine(240));
    double z=zcRate(o,0.2,0.45);
    std::printf("AUTO zc %.0f rms %.3f side %.3f\n",z,rmsWin(o,0.2,0.45),rmsWin(o,0.2,0.45,3));
    CHECK(z<239); CHECK(rmsWin(o,0.2,0.45,3)<0.03); } // snapped down 240->233
  // RISE reverse swell, burst lands late, no forward pass needed
  { auto o=runMove(7,1.4,burst);
    CHECK(rmsWin(o,0.85,0.99)>rmsWin(o,0.52,0.7)*1.6); }
  // VOCAL ONLY: stereo side (beat) passes dry untouched, center effected
  { auto o=runMove(12,1.2,[](double t,int c){
      float mid=float(0.4*std::sin(6.2831853*220*t));
      float side=float(0.3*std::sin(6.2831853*110*t))*(c?-1.f:1.f);
      return mid+side;});
    std::printf("VOCAL-ONLY side %.3f (dry 0.212) mid %.3f\n",
      rmsWin(o,0.15,0.42,3),rmsWin(o,0.15,0.42,2));
    CHECK(std::abs(rmsWin(o,0.15,0.42,3)-0.212)<0.02);
    CHECK(rmsWin(o,0.15,0.42,2)>0.15); }
 }
 // EFFECT AUDIT offline: every effect vs dry, measured. Sine+sweep word,
 // mix 100. Audible = RMS diff; nasty guard = peak and max click jump.
 {
  static const char* names[20]={"CHOP","DOUBLE","REVERSE","DEMON","SOLO","ANGEL",
   "THROWBACK","RISE","WIPE","TAPE","REEL SLOW","HALO","BASEMENT","STUTTER",
   "PHONE","FREEZE","WARP","RAT-TAT","TIN CAN","AUTO"};
  for(int move=0;move<20;move++){ if(move==8)continue;
   SlicerProcessor p(false); p.prepareToPlay(44100,512);
   FakeHead head; p.setPlayHead(&head);
   setParam(p,"length",200.f); setParam(p,"mix",100.f); setParam(p,"decay",70.f);
   p.addMarkAt(0.0,move);
   double diffSq=0,drySq=0; float peak=0,click=0,prev=0; int cnt=0;
   for(int blk=0;blk<120;blk++){
    juce::AudioBuffer<float>buf(2,512); juce::MidiBuffer midi;
    for(int i=0;i<512;i++){ double t=head.pos+double(i)/44100.0;
     float v=float(0.5*std::sin(6.2831853*(220.0+300.0*t)*t));
     buf.setSample(0,i,v); buf.setSample(1,i,v); }
    float dry[512]; for(int i=0;i<512;i++)dry[i]=buf.getSample(0,i);
    p.processBlock(buf,midi); head.pos+=512.0/44100.0;
    if(blk>=5)for(int i=0;i<512;i++){ float o=buf.getSample(0,i);
     diffSq+=(o-dry[i])*(o-dry[i]); drySq+=dry[i]*dry[i]; cnt++;
     peak=juce::jmax(peak,std::abs(o));
     if(cnt>1)click=juce::jmax(click,std::abs(o-prev)); prev=o; }}
   double diffRms=std::sqrt(diffSq/juce::jmax(1,cnt));
   std::printf("AUDIT %-10s diffRMS=%.3f peak=%.3f click=%.3f\n",
    names[move],diffRms,double(peak),double(click));
   CHECK(diffRms>0.03);          // audible difference, not dead
   CHECK(peak<1.2f);             // no blow-up
   CHECK(click<0.45f);           // no nasty click jumps
   p.setPlayHead(nullptr); } }
 // AUTO CAPTIONS real model: LEARN pass over speech, words pop up alone.
 // Needs model file (env or models/); skipped loudly if absent.
 {
  juce::File wav=juce::File::getCurrentWorkingDirectory()
   .getChildFile("third_party/whisper.cpp/samples/jfk.wav");
  juce::File model=juce::File::getCurrentWorkingDirectory()
   .getChildFile("models/ggml-base.en-q5_1.bin");
  if(wav.existsAsFile()&&(model.existsAsFile()
     ||juce::SystemStats::getEnvironmentVariable("GUTTA_SLICER_MODEL","").isNotEmpty())){
   juce::AudioFormatManager fm; fm.registerBasicFormats();
   std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(wav));
   CHECK(rd!=nullptr);
   SlicerProcessor p(false); p.prepareToPlay(rd->sampleRate,512);
   FakeHead head; p.setPlayHead(&head); p.startLearn();
   juce::AudioBuffer<float>all(2,int(rd->lengthInSamples));
   rd->read(&all,0,int(rd->lengthInSamples),0,true,true);
   for(int at=0;at<all.getNumSamples();at+=512){
    int n=juce::jmin(512,all.getNumSamples()-at);
    juce::AudioBuffer<float>buf(2,n); juce::MidiBuffer midi;
    for(int c=0;c<2;c++)buf.copyFrom(c,0,all,c,at,n);
    head.pos=double(at)/rd->sampleRate; p.processBlock(buf,midi); }
   head.playing=false;
   { juce::AudioBuffer<float>buf(2,512); juce::MidiBuffer midi; buf.clear();
     p.processBlock(buf,midi); } // stop -> lock + read words
   // Transcription launch is deferred off the audio thread; the
   // editor timer services it via pollTranscribe (simulated here).
   for(int i=0;i<600;i++){p.pollTranscribe();
    if(p.wordStatus.load()==2)break;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));}
   auto hw=p.heardWords();
   std::printf("CAPTIONS status=%d words=%d first=%s\n",p.wordStatus.load(),
    int(hw.size()),hw.empty()?"":hw[0].text.toRawUTF8());
   CHECK(p.wordStatus.load()==2); CHECK(hw.size()>=5);
   CHECK(p.gridCount.load()==int(hw.size()));
   p.setPlayHead(nullptr);
  } else std::printf("CAPTIONS SKIP model/wav absent\n"); }

 // PAIRWISE DISTINCT + VOCAL ONLY: every audible move vs every other
 // on the same word+side-beat input; side (beat) exact dry for all
 // except THROWBACK, whose ping-pong vocal echo is panned L/R by
 // design (that adds vocal side content; the beat side underneath
 // still passes dry, proven side-only below).
 {
  static const char* names[20]={"CHOP","DOUBLE","REVERSE","DEMON","SOLO",
   "ANGEL","THROWBACK","RISE","WIPE","TAPE","REEL SLOW","HALO","BASEMENT",
   "STUTTER","PHONE","FREEZE","WARP","RAT-TAT","TIN CAN","AUTO"};
  std::vector<std::vector<std::array<float,2>>> outs(20);
  auto in=[](double t,int c){
   float mid=(t<0.65)?float(0.45*std::sin(6.2831853*196*t)
     +0.2*std::sin(6.2831853*392*t)):0.f;
   float side=float(0.3*std::sin(6.2831853*110*t))*(c?-1.f:1.f);
   return mid+side;};
  for(int m=0;m<20;m++){ if(m==8)continue; outs[size_t(m)]=runMove(m,1.8,in); }
  double worst=1e9; int wa=-1,wb=-1;
  for(int a=0;a<20;a++){ if(a==8)continue;
   // side exact: output L-R equals input L-R sample for sample
   // (THROWBACK excepted: panned vocal echo, beat-dry checked below)
   double sideErr=0; int n=int(outs[size_t(a)].size());
   for(int i=0;i<n;i++){double t=double(i)/44100.0;
    double inSide=in(t,0)-in(t,1);
    double outSide=outs[size_t(a)][size_t(i)][0]-outs[size_t(a)][size_t(i)][1];
    sideErr=juce::jmax(sideErr,std::abs(inSide-outSide));}
   std::printf("SIDE %-10s maxErr=%.6f\n",names[a],sideErr);
   if(a==6)CHECK(sideErr>0.02); // ping-pong echo present, not mono-ised
   else CHECK(sideErr<0.001);
   for(int b=a+1;b<20;b++){ if(b==8)continue;
    double d=0; int nn=juce::jmin(int(outs[size_t(a)].size()),
                                  int(outs[size_t(b)].size()));
    for(int i=0;i<nn;i++){double df=outs[size_t(a)][size_t(i)][0]
                                   -outs[size_t(b)][size_t(i)][0]; d+=df*df;}
    double rms=std::sqrt(d/nn);
    if(rms<worst){worst=rms; wa=a; wb=b;}
    CHECK(rms>0.015); }} // no two effects are the same sound
  std::printf("PAIRWISE closest pair %s vs %s diffRMS=%.4f\n",
   names[wa],names[wb],worst);
  // THROWBACK beat dry: side-only input has no centre vocal to
  // capture, so the ping-pong echo stays silent and the beat must
  // pass sample-exact. (With a vocal, sideErr above is the panned
  // echo itself, not beat damage.)
  { auto beat=[](double t,int c){
     return float(0.3*std::sin(6.2831853*110*t))*(c?-1.f:1.f);};
    auto o=runMove(6,1.8,beat);
    double err=0; int n=int(o.size());
    for(int i=0;i<n;i++){double t=double(i)/44100.0;
     err=juce::jmax(err,std::abs(double(o[size_t(i)][0])-beat(t,0)));
     err=juce::jmax(err,std::abs(double(o[size_t(i)][1])-beat(t,1)));}
    std::printf("THROWBACK beat-dry maxErr=%.6f\n",err);
    CHECK(err<0.001); }
 }

 // FUZZ edges: seek/restart, toggle, knob extremes, silence/loud,
 // mono/stereo, broken state restore. Finite out, never crash.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  FakeHead head; p.setPlayHead(&head);
  p.addMarkAt(5.0,0); p.addMarkAt(10.0,1);
  head.pos=0.0; runBlock(p,&head,2,0.2f);
  head.pos=20.0; runBlock(p,&head,2,0.2f); // seek past marks: no late fire crash
  head.pos=5.0; runBlock(p,&head,2,0.2f);  // restart onto mark fires
  head.pos=0.0; head.playing=false; runBlock(p,&head,2,0.2f);
  head.playing=true; head.pos=0.0; runBlock(p,&head,2,0.f); // silence
  CHECK(std::isfinite(p.inputLevel.load()));
  for(float v:{-100.f,100.f,1e20f}){ float pk=runBlock(p,&head,2,v);
   CHECK(std::isfinite(pk)); }
  CHECK(std::isfinite(runBlock(p,&head,1,0.5f))); // mono
  for(int mv=-2;mv<22;mv++){ p.selectMove(mv);
   CHECK(p.selectedMove.load()>=-1&&p.selectedMove.load()<=19); }
  p.selectMove(-1); CHECK(p.selectedMove.load()==-1);
  for(auto id:{"rate","repeats","mix","length","decay","output"}){
   setParam(p,id,-1e6f); CHECK(std::isfinite(raw(p,id)));
   setParam(p,id,1e6f); CHECK(std::isfinite(raw(p,id))); }
  p.zeroAll();
  // Broken restore: WIPE mark + invalid words dropped/sorted.
  p.addMarkAt(1.0,0); p.marks[0].move.store(8);
  p.setHeardWords({{"B",2.0,2.5},{"A",1.0,1.5},{"X",-1.0,0.5},
                   {"Y",std::nan(""),3.0},{"Z",4.0,4.0}});
  auto hw=p.heardWords(); CHECK(hw.size()==2);
  CHECK(hw[0].text=="A"&&hw[1].text=="B");
  // Stale deferred clear from auto-learn above must not wipe these,
  // and grid index must track word index for paint/erase.
  CHECK(p.gridCount.load()==2);
  CHECK(p.grid[0].load()==1.0&&p.grid[1].load()==2.0);
  CHECK(p.heardWords().size()==2); // second poll still 2, not cleared
  juce::MemoryBlock data; p.getStateInformation(data);
  SlicerProcessor q(false); q.setStateInformation(data.getData(),int(data.getSize()));
  CHECK(q.markCount.load()==0); // restored WIPE never fires
  CHECK(q.heardWords().size()==2);
  const char* junk="not a state"; q.setStateInformation(junk,11);
  q.setStateInformation(nullptr,0);
  p.setPlayHead(nullptr);
 }

 // HOST WAYS: sample rates x block sizes, automation, bypass,
 // save/restore, multiple instances, long song. Finite, dry exact.
 {
  for(double sr:{8000.0,22050.0,44100.0,48000.0,96000.0,192000.0})
   for(int block:{64,512,4096,8192}){
    SlicerProcessor p(false); p.prepareToPlay(sr,block);
    FakeHead head; p.setPlayHead(&head);
    setParam(p,"length",100.f); setParam(p,"mix",100.f);
    p.addMarkAt(0.0,0);
    float peak=0.f;
    for(int blk=0;blk<40;blk++){
     juce::AudioBuffer<float>buf(2,block); juce::MidiBuffer midi;
     for(int c=0;c<2;c++)for(int i=0;i<block;i++)
      buf.setSample(c,i,float(0.4*std::sin(6.2831853*220.0*(head.pos+double(i)/sr))));
     p.processBlock(buf,midi); head.pos+=double(block)/sr;
     for(int i=0;i<block;i++){CHECK(std::isfinite(buf.getSample(0,i)));
      peak=juce::jmax(peak,std::abs(buf.getSample(0,i)));}}
    CHECK(peak>0.05f&&peak<2.0f);
    // SR/block change mid-session: transient fx cleared, marks kept
    p.prepareToPlay(sr==44100.0?48000.0:44100.0,256);
    CHECK(p.markCount.load()==1);
    p.setPlayHead(nullptr); }
  // A mid-effect is true dry exact; host bypass untouched exact.
  { SlicerProcessor p(false); p.prepareToPlay(44100,512);
    FakeHead head; p.setPlayHead(&head);
    setParam(p,"length",250.f); setParam(p,"mix",100.f);
    p.addMarkAt(0.0,12);
    for(int blk=0;blk<10;blk++)runBlock(p,&head,2,0.5f);
    setParam(p,"ab",0.f); // A
    juce::AudioBuffer<float>buf(2,512); juce::MidiBuffer midi;
    for(int c=0;c<2;c++)for(int i=0;i<512;i++)buf.setSample(c,i,0.33f);
    p.processBlock(buf,midi);
    CHECK(std::abs(buf.getSample(0,100)-0.33f)<0.0001f);
    for(int c=0;c<2;c++)for(int i=0;i<512;i++)buf.setSample(c,i,0.21f);
    p.processBlockBypassed(buf,midi);
    CHECK(buf.getSample(0,100)==0.21f);
    p.setPlayHead(nullptr); }
  // Output automation: smoothed, no one-block step click.
  { SlicerProcessor p(false); p.prepareToPlay(44100,512);
    setParam(p,"ab",1.f); setParam(p,"output",-12.f);
    for(int blk=0;blk<20;blk++)runBlock(p,nullptr,2,0.5f);
    setParam(p,"output",12.f); // automation jump
    juce::AudioBuffer<float>buf(2,512); juce::MidiBuffer midi;
    for(int c=0;c<2;c++)for(int i=0;i<512;i++)buf.setSample(c,i,0.5f);
    p.processBlock(buf,midi);
    float step=0.f;
    for(int i=1;i<512;i++)step=juce::jmax(step,
      std::abs(buf.getSample(0,i)-buf.getSample(0,i-1)));
    CHECK(step<0.05f); // ramped, not a 0.25->2.0 jump
    CHECK(buf.getSample(0,511)>buf.getSample(0,0)); }
  // Multiple instances independent: marks, params, words.
  { SlicerProcessor a(false),b(false);
    a.prepareToPlay(44100,512); b.prepareToPlay(48000,128);
    a.addMarkAt(1.0,0); setParam(a,"mix",10.f);
    b.addMarkAt(2.0,3); b.addMarkAt(3.0,5); setParam(b,"mix",90.f);
    a.setHeardWords({{"ONE",0,0.4}});
    CHECK(a.markCount.load()==1); CHECK(b.markCount.load()==2);
    CHECK(std::abs(raw(a,"mix")-10.f)<0.1f);
    CHECK(std::abs(raw(b,"mix")-90.f)<0.1f);
    CHECK(b.heardWords().empty()); CHECK(a.heardWords().size()==1); }
  // Long song: 2000 words / grid cap, save/restore exact counts,
  // word text sanitised for state roundtrip.
  { SlicerProcessor p(false); p.prepareToPlay(44100,512);
    std::vector<SlicerProcessor::HeardWord> w;
    for(int i=0;i<2000;i++)w.push_back({"W"+juce::String(i),i*0.4,i*0.4+0.3});
    p.setHeardWords(w); CHECK(p.heardWords().size()==2000);
    p.setHeardWords({{"A|B\nC",0,0.4},{"D",0.5,0.9}});
    juce::MemoryBlock mb; p.getStateInformation(mb);
    SlicerProcessor q(false); q.setStateInformation(mb.getData(),int(mb.getSize()));
    CHECK(q.heardWords().size()==2); CHECK(q.heardWords()[0].text=="ABC");
    // Restore into a playing instance, then A dry still exact.
    q.prepareToPlay(44100,512); setParam(q,"ab",0.f);
    CHECK(std::abs(runBlock(q,nullptr,2,0.25f)-0.25f)<0.0001f); }
 }

 // REALTIME: latency/PDC 0, tail covers queued move, denormals,
 // idle A bit-exact, deferred word-clear, worst-move CPU bound.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  CHECK(p.getLatencySamples()==0); // dry aligned, host must not offset
  CHECK(p.getTailLengthSeconds()>=6.0); // capture + queued move
  // Denormal / tiny input: A idle pass exact + finite, meters flush 0.
  FakeHead head; p.setPlayHead(&head);
  juce::AudioBuffer<float>buf(2,512); juce::MidiBuffer midi;
  for(int c=0;c<2;c++)for(int i=0;i<512;i++)buf.setSample(c,i,1e-40f);
  p.processBlock(buf,midi);
  CHECK(buf.getSample(0,100)==1e-40f); CHECK(std::isfinite(buf.getSample(1,100)));
  for(int blk=0;blk<400;blk++){buf.clear(); head.pos+=512.0/44100.0;
   p.processBlock(buf,midi);}
  CHECK(p.inputLevel.load()==0.f); CHECK(p.outputLevel.load()==0.f);
  // Deferred word clear: new learn on play flags clear off-thread,
  // heardWords() (message thread) services it, old words gone.
  p.setHeardWords({{"OLD",0.0,0.4}}); CHECK(p.heardWords().size()==1);
  p.startLearn(); head.playing=true; head.pos=0.0;
  runBlock(p,&head,2,0.5f); // audible play starts learn, flags clear
  CHECK(!p.hasWords.load());
  CHECK(p.heardWords().empty());
  p.zeroAll(); p.setPlayHead(nullptr);
  // CPU bound: 10s of worst moves (AUTO detect, ANGEL grains, PHONE)
  // must render far faster than realtime even on a slow machine.
  for(int move:{19,5,14,16}){
   SlicerProcessor q(false); q.prepareToPlay(44100,512);
   FakeHead h2; q.setPlayHead(&h2);
   setParam(q,"length",1000.f); setParam(q,"mix",100.f);
   q.addMarkAt(0.0,move);
   auto t0=std::chrono::steady_clock::now();
   for(int blk=0;blk<861;blk++){ // ~10 seconds
    juce::AudioBuffer<float>b(2,512); juce::MidiBuffer m;
    for(int c=0;c<2;c++)for(int i=0;i<512;i++)
     b.setSample(c,i,float(0.4*std::sin(6.2831853*220.0*(h2.pos+double(i)/44100.0))));
    q.processBlock(b,m); h2.pos+=512.0/44100.0;
    for(int i=0;i<512;i++)CHECK(std::isfinite(b.getSample(0,i)));}
   double ms=std::chrono::duration<double,std::milli>(
    std::chrono::steady_clock::now()-t0).count();
   std::printf("CPU move=%d 10s audio in %.1f ms (%.2f%% realtime)\n",
    move,ms,ms/100.0);
   CHECK(ms<5000.0); // <50% of one core, generous for slow CI/Mac
   q.setPlayHead(nullptr);}
 }
 std::printf("ALL PASS checks=%d\n",checks);
 return 0;}
// DO NOT TOUCH
