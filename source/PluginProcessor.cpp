// Connect functions only.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>
using APVTS=juce::AudioProcessorValueTreeState;
static float clampF(float v,float lo,float hi,float fallback){
 return std::isfinite(v)?juce::jlimit(lo,hi,v):fallback;}
static void writeMark(Mark&m,double pos,int move,float mix,int repeats,float lengthMs,float decay,float rate,int preset){
 m.pos.store(pos); m.move.store(juce::jlimit(0,12,move));
 m.mix.store(clampF(mix,0.f,1.f,0.65f)); m.repeats.store(juce::jlimit(1,8,repeats));
 m.lengthMs.store(clampF(lengthMs,50.f,1000.f,250.f));
 m.decay.store(clampF(decay,0.f,1.f,0.85f)); m.rate.store(clampF(rate,0.f,1.f,0.5f));
 m.preset.store(juce::jlimit(0,3,preset));}
static void copyMark(Mark&dst,const Mark&src){
 writeMark(dst,src.pos.load(),src.move.load(),src.mix.load(),src.repeats.load(),
  src.lengthMs.load(),src.decay.load(),src.rate.load(),src.preset.load());}
APVTS::ParameterLayout SlicerProcessor::layout(){
 APVTS::ParameterLayout l;
 auto add=[&](const char*id,const char*n,float lo,float hi,float d){
  l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id,1},n,lo,hi,d));};
 // One scale for every pictured knob (editor sweep -135/0/+135 degrees):
 // RATE steps through its printed divisions 1/32..1/2 with 1/8 at centre,
 // REPEATS steps whole numbers, LENGTH is skew-centred so the pictured
 // 250ms sits at centre instead of near min on a linear 50..1000 scale.
 auto addRange=[&](const char*id,const char*n,
                   juce::NormalisableRange<float>range,float d){
  l.add(std::make_unique<juce::AudioParameterFloat>(
   juce::ParameterID{id,1},n,range,d));};
 addRange("rate","Rate",{0.f,1.f,0.25f},0.5f);
 addRange("repeats","Repeats",{1.f,8.f,1.f},4.f);
 add("mix","Mix",0.f,100.f,65.f);
 juce::NormalisableRange<float> lengthRange{50.f,1000.f};
 lengthRange.setSkewForCentre(250.f);
 addRange("length","Length",lengthRange,250.f);
 add("decay","Decay",0.f,100.f,85.f); add("output","Output",-12.f,12.f,0.f);
 l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"preset",1},"Preset",
  juce::StringArray{"AUTO VOCAL","REVERSE RISER INTRO","AUTO BEAT","FREESTYLE"},0));
 l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"ab",1},"AB",false));
 l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"auto",1},"Auto",false));
 l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"teachOpen",1},"Teach",false));
 return l;}
SlicerProcessor::SlicerProcessor(bool loadMemoryFile):AudioProcessor(BusesProperties()
 .withInput("Input",juce::AudioChannelSet::stereo(),true)
 .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
 apvts(*this,nullptr,"STATE",layout()),memoryEnabled(loadMemoryFile){
 for(auto&g:grid)g.store(0.0);
 for(auto&w:wavePeak)w.store(0.f);
 if(memoryEnabled)loadMemory();}
SlicerProcessor::~SlicerProcessor(){
 if(memoryEnabled&&memoryDirty.load())saveMemory();}
bool SlicerProcessor::isBusesLayoutSupported(const BusesLayout&b) const{
 auto in=b.getMainInputChannelSet(),out=b.getMainOutputChannelSet();
 auto ok=[](const juce::AudioChannelSet&s){
  return s==juce::AudioChannelSet::mono()||s==juce::AudioChannelSet::stereo();};
 return ok(in)&&ok(out);}
int SlicerProcessor::getCurrentProgram(){
 return juce::jlimit(0,3,int(apvts.getRawParameterValue("preset")->load()));}
void SlicerProcessor::setCurrentProgram(int index){
 if(auto*p=apvts.getParameter("preset"))
  p->setValueNotifyingHost(float(juce::jlimit(0,3,index))/3.f);}
const juce::String SlicerProcessor::getProgramName(int index){
 static const char* names[4]={"AUTO VOCAL","REVERSE RISER INTRO","AUTO BEAT","FREESTYLE"};
 return names[juce::jlimit(0,3,index)];}
void SlicerProcessor::prepareToPlay(double s,int){
 sr=std::isfinite(s)?juce::jlimit(8000.0,192000.0,s):44100.0;
 sliceL.assign(size_t(sr*2.0),0.f); sliceR.assign(size_t(sr*2.0),0.f);
 fxLeft=0; fxCapture=0; fxType=-1; fxMarkPos=-1.0; pendingValid=false;
 lastPos.store(-1.0); playClock.store(0.0); wasPlaying=false; riserDone=false;}
void SlicerProcessor::releaseResources(){stopFx.store(true);}
void SlicerProcessor::startLearn(){ // no timer: listens to the whole song on play
 if(learning.load()){lockLearn();return;}
 if(learnArmed.load()){learnArmed.store(false);pendingGridClear.store(false);return;}
 // Arm only. The old grid stays until the new song is actually playing
 // and audible, so cancelling before play loses nothing.
 learning.store(false); learnArmed.store(true); pendingGridClear.store(true);
 learnProgress.store(0.f); riserDone=false;}
void SlicerProcessor::lockLearn(){
 learning.store(false); learnArmed.store(false); pendingGridClear.store(false);
 int gc=juce::jlimit(0,2048,gridCount.load());
 learned.store(gc>0); learnProgress.store(gc>0?1.f:0.f);
 if(gc<=0)return;
 double first=grid[0].load(),last=grid[size_t(gc-1)].load();
 double span=juce::jmax(1.0,last-first);
 double wordsPerSecond=double(gc)/span;
 // Smart suggestion from word density. A move the user already chose
 // is never stolen by the suggestion.
 int suggestion=wordsPerSecond>=2.2?0:(wordsPerSecond>=1.2?1:2);
 suggestedMove.store(suggestion);
 if(!moveChosen.load())selectedMove.store(suggestion);
 if(!learnCounted.load()){
  learnCounted.store(true);
  int g=wordsPerSecond>=2.2?1:(wordsPerSecond>=1.2?0:2); // 0 R&B 1 Rap 2 Gospel
  // Memory blends across learns: one song votes, it does not flip all.
  genreVotes[size_t(g)].store(juce::jmin(1000,genreVotes[size_t(g)].load()+1));
  int best=juce::jlimit(0,2,genre.load()); // tie keeps remembered genre
  for(int i=0;i<3;i++)if(genreVotes[size_t(i)].load()>genreVotes[size_t(best)].load())best=i;
  genre.store(best);
  learnCount.store(juce::jmin(1000000,learnCount.load()+1));
  memoryDirty.store(true);}} // file save deferred off the audio thread
void SlicerProcessor::selectMove(int move,bool chosen){
 selectedMove.store(juce::jlimit(0,12,move));
 if(chosen)moveChosen.store(true);}
void SlicerProcessor::addMark(int move){
 double lp=lastPos.load();
 double pos=lp>=0.0?lp:playClock.load();
 double best=pos,bd=1e9;
 int gc=juce::jlimit(0,2048,gridCount.load());
 for(int i=0;i<gc;i++){double gp=grid[size_t(i)].load();
  if(!std::isfinite(gp))continue;
  double d=std::abs(gp-pos); if(d<bd){bd=d;best=gp;}}
 if(bd<0.35)pos=best; // snap to nearest learned grid word, no drift
 addMarkAt(pos,move);}
void SlicerProcessor::markGridIndex(int idx,int move){
 if(idx<0||idx>=gridCount.load())return;
 addMarkAt(grid[size_t(idx)].load(),move);}
void SlicerProcessor::addMarkAt(double pos,int move){
 if(!std::isfinite(pos)||pos<0.0)return;
 float mix=apvts.getRawParameterValue("mix")->load()/100.f;
 int repeats=int(std::round(apvts.getRawParameterValue("repeats")->load()));
 float lengthMs=apvts.getRawParameterValue("length")->load();
 float decay=apvts.getRawParameterValue("decay")->load()/100.f;
 float rate=apvts.getRawParameterValue("rate")->load();
 int preset=int(apvts.getRawParameterValue("preset")->load());
 int n=juce::jlimit(0,256,markCount.load());
 for(int i=0;i<n;i++) // same word again: new move replaces, no duplicate
  if(std::abs(marks[size_t(i)].pos.load()-pos)<0.001){
   writeMark(marks[size_t(i)],pos,move,mix,repeats,lengthMs,decay,rate,preset);
   apvts.getParameter("ab")->setValueNotifyingHost(1.f); return;}
 if(n>=256)return;
 writeMark(marks[size_t(n)],pos,move,mix,repeats,lengthMs,decay,rate,preset);
 markCount.store(n+1); // publish only after every field is written
 apvts.getParameter("ab")->setValueNotifyingHost(1.f);}
void SlicerProcessor::setLyrics(const juce::String&s){
 juce::ScopedLock sl(lyricsLock); lyrics=s.substring(0,20000);}
juce::String SlicerProcessor::getLyrics() const{
 juce::ScopedLock sl(lyricsLock); return lyrics;}
juce::StringArray SlicerProcessor::lyricWords() const{
 auto w=juce::StringArray::fromTokens(getLyrics()," \t\r\n",""); w.removeEmptyStrings(); return w;}
void SlicerProcessor::eraseMarkAt(double pos){
 int n=juce::jlimit(0,256,markCount.load());
 for(int i=0;i<n;i++)if(std::abs(marks[size_t(i)].pos.load()-pos)<0.001){
  for(int j=i;j<n-1;j++)copyMark(marks[size_t(j)],marks[size_t(j+1)]);
  markCount.store(n-1); stopFx.store(true); return;}}
void SlicerProcessor::undoLast(){
 int n=markCount.load(); if(n>0)markCount.store(n-1); // earlier marks stay
 stopFx.store(true);}
void SlicerProcessor::removeLastWatery(){
 int n=juce::jlimit(0,256,markCount.load());
 for(int i=n-1;i>=0;i--)if(marks[size_t(i)].move.load()==5){
  for(int j=i;j<n-1;j++)copyMark(marks[size_t(j)],marks[size_t(j+1)]);
  markCount.store(n-1); stopFx.store(true); return;}}
void SlicerProcessor::advanceTeach(){teachStep.store((teachStep.load()+1)%6);}
void SlicerProcessor::zeroAll(){
 markCount.store(0); gridCount.store(0);
 learned.store(false); learning.store(false); learnArmed.store(false);
 pendingGridClear.store(false); learnCounted.store(false); learnProgress.store(0.f);
 stopFx.store(true); lastPos.store(-1.0); playClock.store(0.0);
 env.store(0.f); prevEnv.store(0.f); lastOnset.store(-1.0);
 for(auto&w:wavePeak)w.store(0.f); waveEnd.store(0.0);
 suggestedMove.store(0); selectedMove.store(0); moveChosen.store(false);
 teachStep.store(0); riserDone=false;
 inputLevel.store(0.f); outputLevel.store(0.f);
 for(auto id:{"rate","repeats","mix","length","decay","output","preset","ab","auto","teachOpen"})
  if(auto*p=apvts.getParameter(id))p->setValueNotifyingHost(p->getDefaultValue());}
void SlicerProcessor::saveMemory(){
 if(!memoryEnabled)return;
 auto f=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
  .getChildFile("DGUTTA912/slicer-memory.txt");
 f.getParentDirectory().createDirectory();
 f.replaceWithText(juce::String(genre.load())+" "+juce::String(gridCount.load())+" "
  +juce::String(markCount.load())+" "+juce::String(learnCount.load())+" "
  +juce::String(suggestedMove.load())+" "+juce::String(genreVotes[0].load())+" "
  +juce::String(genreVotes[1].load())+" "+juce::String(genreVotes[2].load())+" "
  +juce::String(selectedMove.load()));}
void SlicerProcessor::loadMemory(){
 if(!memoryEnabled)return;
 auto f=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
  .getChildFile("DGUTTA912/slicer-memory.txt");
 if(!f.existsAsFile())return;
 auto parts=juce::StringArray::fromTokens(f.loadFileAsString()," ","");
 if(parts.size()>=1)genre.store(juce::jlimit(0,2,parts[0].getIntValue()));
 if(parts.size()>=4)learnCount.store(juce::jlimit(0,1000000,parts[3].getIntValue()));
 if(parts.size()>=5){suggestedMove.store(juce::jlimit(0,5,parts[4].getIntValue()));
  selectedMove.store(suggestedMove.load());}
 for(int i=0;i<3&&parts.size()>=6+i;i++)
  genreVotes[size_t(i)].store(juce::jlimit(0,1000,parts[5+i].getIntValue()));
 if(parts.size()>=9)selectedMove.store(juce::jlimit(0,12,parts[8].getIntValue()));}
juce::String SlicerProcessor::teachText() const{
 static const char* steps[6]={
  "1. LEARN whole song, why: word grid locks exact, no timer. Pro standard: chop on the word transient, never before it.",
  "2. Drag across words, why: each word remembers its move and fires there every play. Pro standard: every chop lands on the grid, no drift.",
  "3. Undo last chop, why: earlier words stay locked. Pro standard: fix one word, never redo the whole take.",
  "4. AUTO watery on the locked word, why: only that word bends, the rest stays clean. Pro standard: effect only where chosen, dry everywhere else.",
  "5. Reverse riser choosable at the top, why: swell builds into the first word. Pro standard: riser ends right at the first word downbeat.",
  "6. A dry, B chopped, ZERO clears, why: compare clean against the move. Pro standard: level-match A/B before judging."};
 return juce::String(steps[juce::jlimit(0,5,teachStep.load())])
  +" Words "+juce::String(gridCount.load())+" Marks "+juce::String(markCount.load())+".";}
void SlicerProcessor::processBlock(juce::AudioBuffer<float>&buf,juce::MidiBuffer&){
 juce::ScopedNoDenormals nd;
 int n=buf.getNumSamples(),ch=buf.getNumChannels();
 if(n<=0||ch<=0)return;
 int inCh=juce::jlimit(1,2,getTotalNumInputChannels());
 int outCh=juce::jlimit(1,2,getTotalNumOutputChannels());
 for(int c=outCh;c<ch;c++)buf.clear(c,0,n); // unused output channels, every block
 if(stopFx.exchange(false)){
  fxLeft=0; fxCapture=0; fxType=-1; fxMarkPos=-1.0; pendingValid=false;}
 bool playing=false,havePos=false; double pos=-1.0;
 if(auto*ph=getPlayHead())if(auto pp=ph->getPosition()){
  playing=pp->getIsPlaying(); havePos=true;
  if(pp->getTimeInSeconds())pos=*pp->getTimeInSeconds();}
 if(!havePos)playing=true; // standalone: own clock, functions still work
 double blockDur=double(n)/sr;
 if(playing&&(!std::isfinite(pos)||pos<0.0)){
  playClock.store(playClock.load()+blockDur); pos=playClock.load();}
 if(!playing&&wasPlaying&&learning.load())lockLearn(); // stopped: whole-song read locks
 double prevPos=lastPos.load();
 bool jumped=playing&&prevPos>=0.0&&std::abs(pos-prevPos)>blockDur+0.05;
 if(playing&&(!wasPlaying||jumped)){
  // Play start, restart, loop or seek: a mark sitting exactly at the
  // landing spot fires, marks skipped over do not fire late.
  playClock.store(pos); riserDone=false;
  fxLeft=0; fxCapture=0; fxType=-1; fxMarkPos=-1.0; pendingValid=false;
  prevPos=pos-blockDur;}
 wasPlaying=playing;
 float peak=0.f; int peakIdx=0;
 for(int c=0;c<juce::jmin(inCh,ch);c++)
  for(int i=0;i<n;i++){float v=buf.getSample(c,i);
   if(std::isfinite(v)&&std::abs(v)>peak){peak=std::abs(v);peakIdx=i;}}
 inputLevel.store(peak);
 bool audible=peak>0.001f;
 if(learnArmed.load()&&playing&&audible){
  learnArmed.store(false); learning.store(true);
  if(pendingGridClear.exchange(false)){
   gridCount.store(0); lastOnset.store(-1.0);
   for(auto&w:wavePeak)w.store(0.f); waveEnd.store(0.0);
   env.store(0.f); prevEnv.store(0.f); learnPeak=0.f; learnCounted.store(false);}}
 if(learning.load()&&playing){ // onset word grid, whole song, no timer
  // Envelope runs through quiet gaps too, or it stays pinned high and
  // every word after the first is missed.
  float alpha=float(1.0-std::exp(-blockDur/0.03));
  float e=env.load()+(peak-env.load())*alpha;
  float pe=prevEnv.load();
  learnPeak=juce::jmax(learnPeak,e);
  float threshold=juce::jmax(0.008f,learnPeak*0.18f);
  double onsetPos=pos+double(peakIdx)/sr;
  bool onset=(e>pe*1.55f&&e>threshold)||(pe<threshold&&e>=threshold*1.4f);
  int gc=juce::jlimit(0,2048,gridCount.load());
  if(onset&&onsetPos-lastOnset.load()>0.12&&gc<2048){
   bool duplicate=false;
   for(int i=0;i<gc;i++)if(std::abs(grid[size_t(i)].load()-onsetPos)<0.10){duplicate=true;break;}
   if(!duplicate){ // insert sorted so drag order is song order
    int at=gc;
    while(at>0&&grid[size_t(at-1)].load()>onsetPos){
     grid[size_t(at)].store(grid[size_t(at-1)].load()); at--;}
    grid[size_t(at)].store(onsetPos);
    gridCount.store(gc+1); lastOnset.store(onsetPos);}}
  { int bin=int(pos/0.1); // waveform for the paint view, same pass as grid
    if(bin>=0&&bin<waveBins&&peak>wavePeak[size_t(bin)].load())
     wavePeak[size_t(bin)].store(peak);
    if(pos>waveEnd.load())waveEnd.store(pos); }
  env.store(e); prevEnv.store(e);
  learnProgress.store(juce::jlimit(0.f,0.99f,float(gridCount.load())/200.f));}
 auto startFx=[this](int type,float mix,float decay,int reps,float lenMs,bool riser,double markPos){
  if(sliceL.empty())return;
  fxType=type; fxMix=clampF(mix,0.f,1.f,0.65f); fxDecay=clampF(decay,0.f,1.f,0.85f);
  fxGain=1.f; fxRep=0; fxReps=juce::jlimit(1,16,reps); fxRiser=riser; fxMarkPos=markPos;
  phase=0.f;
  fxLen=juce::jlimit(64,int(sr*clampF(lenMs,20.f,2000.f,250.f)/1000.f),int(sliceL.size()));
  fxPos=0; fxCapture=fxLen; // capture the marked word first, then play the move
  long long total=(long long)fxLen+(long long)fxLen*((type==2||type==5)?1:fxReps);
  fxLeft=int(juce::jmin(total,(long long)(sr*4.0)));};
 auto fireMark=[this,startFx](double mpos,int move,float mix,int repeats,float lengthMs,
                              float decay,float rate,int preset,double gapSeconds){
  float lenMs=((move==1)?lengthMs*0.5f:lengthMs)*(1.5f-clampF(rate,0.f,1.f,0.5f));
  if(move==6)lenMs=juce::jmin(900.f,lenMs*2.5f); // THROWBACK: longer throw
  if(gapSeconds>0.05)lenMs=juce::jmin(lenMs,float(gapSeconds*1000.0));
  float m=mix,d=decay;
  if(preset==2)m=juce::jlimit(0.f,1.f,m+0.15f);       // AUTO BEAT flavour only
  if(preset==3)d=juce::jlimit(0.f,1.f,d-0.15f);       // FREESTYLE flavour only
  if(preset==0)m=juce::jlimit(0.f,1.f,m+0.05f);       // AUTO VOCAL flavour only
  startFx(move,m,d,(move==1||move==9)?repeats*2:(move==6?juce::jmax(3,repeats):repeats),lenMs,false,mpos);};
 bool chopped=apvts.getRawParameterValue("ab")->load()>0.5f;
 if(chopped&&playing){
  if(fxCapture<=0&&pendingValid){
   pendingValid=false;
   // Knobs stay LIVE after marking: fire reads current knob values,
   // not the snapshot from when the word was marked.
   fireMark(pendingPos,pendingMove,
            apvts.getRawParameterValue("mix")->load()/100.f,
            int(std::round(apvts.getRawParameterValue("repeats")->load())),
            apvts.getRawParameterValue("length")->load(),
            apvts.getRawParameterValue("decay")->load()/100.f,
            apvts.getRawParameterValue("rate")->load(),
            int(apvts.getRawParameterValue("preset")->load()),-1.0);}
  int mc=juce::jlimit(0,256,markCount.load());
  for(int i=0;i<mc;i++){
   auto&mk=marks[size_t(i)];
   double mpos=mk.pos.load();
   if(!std::isfinite(mpos)||mpos<0.0)continue;
   if(!(prevPos<mpos&&pos>=mpos))continue; // exact crossing only
   if(std::abs(mpos-fxMarkPos)<0.001&&fxCapture>0)continue;
   double gap=-1.0;
   for(int j=0;j<mc;j++){double other=marks[size_t(j)].pos.load();
    if(other>mpos+0.001&&(gap<0.0||other-mpos<gap))gap=other-mpos;}
   if(fxCapture>0){ // queue it, never drop a dragged word
    pendingValid=true; pendingPos=mpos; pendingMove=mk.move.load();
    pendingMix=mk.mix.load(); pendingRepeats=mk.repeats.load();
    pendingLengthMs=mk.lengthMs.load(); pendingDecay=mk.decay.load();
    pendingRate=mk.rate.load(); pendingPreset=mk.preset.load();
   }else{ // live knobs at fire time (mark keeps move + word only)
    fireMark(mpos,mk.move.load(),
             apvts.getRawParameterValue("mix")->load()/100.f,
             int(std::round(apvts.getRawParameterValue("repeats")->load())),
             apvts.getRawParameterValue("length")->load(),
             apvts.getRawParameterValue("decay")->load()/100.f,
             apvts.getRawParameterValue("rate")->load(),
             int(apvts.getRawParameterValue("preset")->load()),gap);
    break;}}}
 if(chopped&&playing&&!riserDone
    &&int(apvts.getRawParameterValue("preset")->load())==1
    &&pos>=0.0&&pos<0.05&&fxLeft<=0&&fxCapture<=0){
  riserDone=true; // reverse riser intro, choosable preset, at the top
  startFx(2,0.9f,1.f,1,800.f,true,0.0);}
 float outGain=chopped?std::pow(10.f,apvts.getRawParameterValue("output")->load()/20.f):1.f;
 float oPeak=0.f;
 for(int i=0;i<n;i++){
  float l=buf.getSample(0,i);
  float r=(inCh>1&&ch>1)?buf.getSample(1,i):l;
  if(!std::isfinite(l))l=0.f;
  if(!std::isfinite(r))r=0.f;
  float ol=l,orr=r;
  if(fxCapture>0&&fxLen>0){ // capturing the marked word, live sound passes
   if(fxPos<fxLen){sliceL[size_t(fxPos)]=l; sliceR[size_t(fxPos)]=r;}
   fxPos++; fxCapture--; fxLeft--;
   if(fxCapture<=0)fxPos=0;
  }else if(fxLeft>0&&fxLen>0){
   int grain=juce::jmax(64,fxLen/8);
   int idx=(fxType==2)?(fxLen-1-fxPos)
     :(fxType==3?(fxPos%grain)
     :(fxType==9?(fxPos%juce::jmax(32,fxLen/16))       // RAT-TAT stutter
     :(fxType==10||fxType==12)?(fxPos/2)               // REEL SLOW / BASEMENT half-speed
     :(fxType==11)?((fxPos*2)%fxLen)                   // HALO octave up
     :fxPos));
   idx=juce::jlimit(0,fxLen-1,idx);
   float edge=juce::jlimit(0.f,1.f,float(juce::jmin(fxPos,fxLen-1-fxPos))/32.f);
   float gain=fxGain*edge;
   if(fxRiser)gain*=0.15f+0.85f*(float(fxPos)/float(fxLen)); // swell up
   float sl=sliceL[size_t(idx)]*gain;
   float srr=sliceR[size_t(idx)]*gain;
   if(fxType==12){ sl=std::tanh(sl*2.5f)*0.8f; srr=std::tanh(srr*2.5f)*0.8f; } // BASEMENT grit
   if(fxType==11){ sl*=0.7f; srr*=0.7f; } // HALO soft
   if(fxType==7){ // TIN CAN: thin, band-limited, only on the painted word
    static thread_local float lpL=0.f,lpR=0.f,hpL=0.f,hpR=0.f;
    lpL+=0.18f*(sl-lpL); lpR+=0.18f*(srr-lpR);
    hpL+=0.02f*(lpL-hpL); hpR+=0.02f*(lpR-hpR);
    sl=juce::jlimit(-1.f,1.f,(lpL-hpL)*2.2f);
    srr=juce::jlimit(-1.f,1.f,(lpR-hpR)*2.2f);}
   if(fxType==5){ // watery, locked word only, same speed at every sample rate
    phase+=0.9f/float(sr);
    float w=0.65f+0.35f*std::sin(phase*6.2831853f);
    sl*=w; srr*=(1.3f-w*0.5f);}
   if(fxType==4){ol=sl; orr=srr;} // solo chop: rest muted only here
   else{ol=l*(1.f-fxMix)+sl*fxMix; orr=r*(1.f-fxMix)+srr*fxMix;}
   fxPos++; fxLeft--;
   if(fxPos>=fxLen&&fxLeft>0){fxPos=0; fxRep++; fxGain*=fxDecay;}}
  ol*=outGain; orr*=outGain;
  if(!std::isfinite(ol))ol=0.f;
  if(!std::isfinite(orr))orr=0.f;
  if(outCh==1&&inCh>1)ol=(ol+orr)*0.5f; // stereo into mono folds down
  buf.setSample(0,i,ol);
  if(outCh>1&&ch>1)buf.setSample(1,i,orr);
  oPeak=juce::jmax(oPeak,std::abs(ol));
  if(outCh>1)oPeak=juce::jmax(oPeak,std::abs(orr));}
 outputLevel.store(oPeak);
 if(playing)lastPos.store(pos);}
void SlicerProcessor::getStateInformation(juce::MemoryBlock&d){
 auto st=apvts.copyState();
 int mc=juce::jlimit(0,256,markCount.load());
 int gc=juce::jlimit(0,2048,gridCount.load());
 st.setProperty("markCount",mc,nullptr); st.setProperty("gridCount",gc,nullptr);
 st.setProperty("selectedMove",selectedMove.load(),nullptr);
 st.setProperty("suggestedMove",suggestedMove.load(),nullptr);
 st.setProperty("teachStep",teachStep.load(),nullptr);
 st.setProperty("genre",genre.load(),nullptr);
 st.setProperty("learnCount",learnCount.load(),nullptr);
 st.setProperty("moveChosen",moveChosen.load()?1:0,nullptr);
 for(int i=0;i<3;i++)st.setProperty("genreVote"+juce::String(i),genreVotes[size_t(i)].load(),nullptr);
 for(int i=0;i<mc;i++){auto&m=marks[size_t(i)];
  st.setProperty("m"+juce::String(i),
   juce::String(m.pos.load())+","+juce::String(m.move.load())+","+juce::String(m.mix.load())+","
   +juce::String(m.repeats.load())+","+juce::String(m.lengthMs.load())+","+juce::String(m.decay.load())
   +","+juce::String(m.rate.load())+","+juce::String(m.preset.load()),nullptr);}
 for(int i=0;i<gc;i++)st.setProperty("g"+juce::String(i),grid[size_t(i)].load(),nullptr);
 st.setProperty("lyrics",getLyrics(),nullptr);
 { juce::String wp; for(int i=0;i<waveBins;i++){ if(i)wp+=","; wp+=juce::String(wavePeak[size_t(i)].load(),3);} 
   st.setProperty("wavePeak",wp,nullptr); st.setProperty("waveEnd",waveEnd.load(),nullptr); }
 if(auto xml=st.createXml())copyXmlToBinary(*xml,d);}
void SlicerProcessor::setStateInformation(const void*data,int size){
 auto xml=getXmlFromBinary(data,size);
 if(xml==nullptr)return;
 auto st=juce::ValueTree::fromXml(*xml);
 if(!st.isValid())return;
 apvts.replaceState(st);
 if(auto*p=apvts.getParameter("teachOpen"))p->setValueNotifyingHost(0.f); // never auto-show teach on restore
 stopFx.store(true); lastPos.store(-1.0); playClock.store(0.0);
 int savedMarks=juce::jlimit(0,256,int(st.getProperty("markCount",0)));
 int write=0;
 for(int i=0;i<savedMarks;i++){
  auto parts=juce::StringArray::fromTokens(
   st.getProperty("m"+juce::String(i)).toString(),",","");
  if(parts.size()<6)continue;
  double pos=parts[0].getDoubleValue(); int move=parts[1].getIntValue();
  if(!std::isfinite(pos)||pos<0.0||move<0||move>12)continue; // drop broken marks
  writeMark(marks[size_t(write)],pos,move,parts[2].getFloatValue(),
   parts[3].getIntValue(),parts[4].getFloatValue(),parts[5].getFloatValue(),
   parts.size()>=7?parts[6].getFloatValue():0.5f,
   parts.size()>=8?parts[7].getIntValue():0);
  write++;}
 markCount.store(write);
 int savedGrid=juce::jlimit(0,2048,int(st.getProperty("gridCount",0)));
 std::vector<double> words;
 for(int i=0;i<savedGrid;i++){
  double gp=double(st.getProperty("g"+juce::String(i),-1.0));
  if(std::isfinite(gp)&&gp>=0.0)words.push_back(gp);}
 std::sort(words.begin(),words.end());
 int gw=0;
 for(double gp:words){
  if(gw>0&&gp-words[size_t(gw-1)]<0.001)continue;
  words[size_t(gw++)]=gp;}
 for(int i=0;i<gw;i++)grid[size_t(i)].store(words[size_t(i)]);
 gridCount.store(gw);
 learned.store(gw>0); learnProgress.store(gw>0?1.f:0.f);
 learning.store(false); learnArmed.store(false); pendingGridClear.store(false);
 learnCounted.store(gw>0);
 setLyrics(st.getProperty("lyrics","").toString());
 { auto parts=juce::StringArray::fromTokens(st.getProperty("wavePeak","").toString(),",","");
   for(int i=0;i<waveBins;i++)wavePeak[size_t(i)].store(i<parts.size()?juce::jlimit(0.f,1.f,parts[i].getFloatValue()):0.f);
   waveEnd.store(juce::jmax(0.0,double(st.getProperty("waveEnd",0.0)))); }
 suggestedMove.store(juce::jlimit(0,5,int(st.getProperty("suggestedMove",suggestedMove.load()))));
 selectedMove.store(juce::jlimit(0,12,int(st.getProperty("selectedMove",selectedMove.load()))));
 teachStep.store(juce::jlimit(0,5,int(st.getProperty("teachStep",0))));
 genre.store(juce::jlimit(0,2,int(st.getProperty("genre",genre.load()))));
 learnCount.store(juce::jlimit(0,1000000,int(st.getProperty("learnCount",learnCount.load()))));
 moveChosen.store(int(st.getProperty("moveChosen",0))!=0);
 for(int i=0;i<3;i++)
  genreVotes[size_t(i)].store(juce::jlimit(0,1000,
   int(st.getProperty("genreVote"+juce::String(i),genreVotes[size_t(i)].load()))));}
juce::AudioProcessorEditor*SlicerProcessor::createEditor(){return new SlicerEditor(*this);}
juce::AudioProcessor*JUCE_CALLTYPE createPluginFilter(){return new SlicerProcessor();}
