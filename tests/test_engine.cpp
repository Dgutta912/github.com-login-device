// Connect functions only.
#include "../source/PluginProcessor.h"
#include <cmath>
#include <cstdio>
static int checks=0;
#define CHECK(cond) do{checks++; if(!(cond)){ \
 std::printf("FAIL line %d: %s (check %d)\n",__LINE__,#cond,checks); return 1;}}while(0)
struct FakeHead:public juce::AudioPlayHead{
 double pos=0.0; bool playing=true;
 juce::Optional<PositionInfo> getPosition() const override{
  PositionInfo info; info.setTimeInSeconds(pos); info.setIsPlaying(playing);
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
int main(){
 juce::ScopedJuceInitialiser_GUI init;
 // Opens zero, pictured defaults, A dry exact.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  CHECK(p.markCount.load()==0); CHECK(p.gridCount.load()==0);
  CHECK(!p.learned.load()); CHECK(p.teachStep.load()==0);
  CHECK(std::abs(raw(p,"rate")-0.5f)<0.001f);
  CHECK(std::abs(raw(p,"repeats")-4.f)<0.01f);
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
  setParam(p,"rate",0.5f); setParam(p,"repeats",4.f);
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
  CHECK(q.selectedMove.load()==0);  // no choice: suggestion lands
  SlicerProcessor sparse(false); setGrid(sparse,4,2.0); sparse.lockLearn();
  CHECK(sparse.suggestedMove.load()==2); // sparse suggests reverse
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
  p.advanceTeach(); CHECK(p.teachText().contains("Drag"));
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
 // Every move fires automatic on its word and repeats after capture.
 for(int move=0;move<13;move++){ if(move==8)continue; // WIPE erases, no FX
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  FakeHead head; p.setPlayHead(&head);
  setParam(p,"length",100.f); setParam(p,"mix",100.f);
  p.addMarkAt(0.0,move);
  float heard=0.f;
  for(int blk=0;blk<90;blk++){
   float v=(blk<10)?0.5f:0.f;
   float peak=runBlock(p,&head,2,v);
   CHECK(std::isfinite(peak)); CHECK(peak<2.f);
   if(blk>=12)heard=juce::jmax(heard,peak);} // after capture, input silent
  std::printf("move %d heard %.3f\n",move,double(heard));
  CHECK(heard>0.05f);
  p.setPlayHead(nullptr);
 }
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
   if(blk>=20)heard=juce::jmax(heard,peak);}
  CHECK(heard>0.05f);
  head.pos=0.0; heard=0.f; // restart from the top
  for(int blk=0;blk<60;blk++){
   float peak=runBlock(p,&head,2,(blk<10)?0.5f:0.f);
   if(blk>=20)heard=juce::jmax(heard,peak);}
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
 // Watery bends only its word: after it ends, audio passes exact.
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
  CHECK(ed->getWidth()==840); CHECK(ed->getHeight()==525);
  ed->setSize(672,420); CHECK(ed->getWidth()==672);
  ed->setSize(1050,656); CHECK(ed->getWidth()==1050);
  ed->setSize(840,525);
  juce::Image img=ed->createComponentSnapshot(ed->getLocalBounds());
  CHECK(img.isValid()); CHECK(img.getWidth()==840);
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
   if(blk>=12)heard=juce::jmax(heard,peak);}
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
 // SIMPLE PAINT VIEW: words on sections, paint, erase, waveform, state.
 {
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  setGrid(p,7,0.5); p.waveEnd.store(3.5);
  for(int b=0;b<35;b++)p.wavePeak[size_t(b)].store(0.2f+0.02f*float(b%10));
  p.setLyrics("GUTTA MUSIC FOREVER DREAM BIG STAY REAL");
  CHECK(p.lyricWords().size()==7); CHECK(p.lyricWords()[2]=="FOREVER");
  p.markGridIndex(2,0); p.markGridIndex(5,2); // paint FOREVER chop, STAY reverse
  CHECK(p.markCount.load()==2);
  p.eraseMarkAt(1.0); CHECK(p.markCount.load()==1); // right-click erase
  CHECK(p.marks[0].move.load()==2);
  juce::MemoryBlock mb; p.getStateInformation(mb);
  SlicerProcessor q(false); q.setStateInformation(mb.getData(),int(mb.getSize()));
  CHECK(q.lyricWords().size()==7); CHECK(q.lyricWords()[6]=="REAL");
  CHECK(q.markCount.load()==1); CHECK(q.waveEnd.load()>3.4);
  CHECK(q.wavePeak[10].load()>0.15f);
  q.zeroAll(); CHECK(q.wavePeak[10].load()==0.f); CHECK(q.waveEnd.load()==0.0);
 }
 std::printf("ALL PASS checks=%d\n",checks);
 return 0;}
