// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#include "whisper.h"
using APVTS=juce::AudioProcessorValueTreeState;
static std::mutex whisperMutex; // multi-instance: one whisper at a time, 2017 Air
static float clampF(float v,float lo,float hi,float fallback){
 return std::isfinite(v)?juce::jlimit(lo,hi,v):fallback;}
static void writeMark(Mark&m,double pos,int move,float mix,int repeats,float lengthMs,float decay,float rate,int preset){
 m.pos.store(pos); m.move.store(juce::jlimit(0,19,move));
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
 addRange("repeats","Repeats",{1.f,8.f,1.f},2.f);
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
 pRate=apvts.getRawParameterValue("rate");
 pRepeats=apvts.getRawParameterValue("repeats");
 pMix=apvts.getRawParameterValue("mix");
 pLength=apvts.getRawParameterValue("length");
 pDecay=apvts.getRawParameterValue("decay");
 pOutput=apvts.getRawParameterValue("output");
 pPreset=apvts.getRawParameterValue("preset");
 pAb=apvts.getRawParameterValue("ab");
 for(int i=0;i<=1024;i++) // valid even before first prepareToPlay
  hannTable[size_t(i)]=0.5f-0.5f*std::cos(6.2831853f*float(i)/1024.f);
 for(auto&g:grid)g.store(0.0);
 if(memoryEnabled)loadMemory();}
SlicerProcessor::~SlicerProcessor(){
 cancelTranscribe(); // orphan detached job, never join/hang removal
 if(memoryEnabled&&memoryDirty.load())saveMemory();}
bool SlicerProcessor::isBusesLayoutSupported(const BusesLayout&b) const{
 auto in=b.getMainInputChannelSet(),out=b.getMainOutputChannelSet();
 auto ok=[](const juce::AudioChannelSet&s){
  return s==juce::AudioChannelSet::mono()||s==juce::AudioChannelSet::stereo();};
 return ok(in)&&ok(out);}
int SlicerProcessor::getCurrentProgram(){
 return juce::jlimit(0,3,int(clampF(pPreset->load(),0.f,3.f,0.f)));}
void SlicerProcessor::setCurrentProgram(int index){
 if(auto*p=apvts.getParameter("preset"))
  p->setValueNotifyingHost(float(juce::jlimit(0,3,index))/3.f);}
const juce::String SlicerProcessor::getProgramName(int index){
 static const char* names[4]={"AUTO VOCAL","REVERSE RISER INTRO","AUTO BEAT","FREESTYLE"};
 return names[juce::jlimit(0,3,index)];}
void SlicerProcessor::prepareToPlay(double s,int){
 learnGeneration.fetch_add(1);
 cancelTranscribe(); // SR change: abort+orphan, do not join whisper
 sr=std::isfinite(s)?juce::jlimit(8000.0,192000.0,s):44100.0;
 // Latency/PDC: dry path is sample-aligned, no lookahead anywhere;
 // wet grains/replays are the effect itself, not a timeline shift.
 // Report 0 explicitly so the host never offsets this track.
 setLatencySamples(0);
 auto onePole=[this](double fc){
  return float(1.0-std::exp(-6.2831853*fc/sr));};
 coefSolo=onePole(150.0); coefHp300=onePole(300.0);
 coefLp3400=onePole(3400.0); coefHp500=onePole(500.0);
 coefLp5200=onePole(5200.0);
 gainSmoothA=float(1.0-std::exp(-1.0/(sr*0.005)));
 for(int i=0;i<=1024;i++)
  hannTable[size_t(i)]=0.5f-0.5f*std::cos(6.2831853f*float(i)/1024.f);
 pendingWordsClear.store(false); pendingTranscribe.store(false);
 autoDetecting=false; chopCacheIdx=-1; ratCacheIdx=-1;
 sliceL.assign(size_t(sr*2.0),0.f); sliceR.assign(size_t(sr*2.0),0.f);
 { const double revMs[4]={29.7,31.1,33.5,35.9}; // reverse-reverb combs
   for(int i=0;i<4;i++){revBuf[size_t(i)].assign(size_t(sr*revMs[i]/1000.0)+1,0.f);
    revIdx[size_t(i)]=0; revLp[size_t(i)]=0.f;} }
 hostBpm=0.0; fxSliceLen=0; pendingSliceLen=0;
 learnAudio.assign(16000*120,0.f); // 120s ring=7.7MB/instance (was 23MB); chunks drain it
 learnAudioCount.store(0); learnPhase=0.0;
 fxLeft=0; fxCapture=0; fxType=-1; fxMarkPos=-1.0; pendingValid=false; fxDelay=0;
 learning.store(false); learnArmed.store(false); pendingGridClear.store(false);
 chunkDone.store(0); env.store(0.f); prevEnv.store(0.f); lastOnset.store(-1.0);
 inputLevel.store(0.f); outputLevel.store(0.f); smoothedGain=1.f;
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
 // suggestion never auto-selects an invisible brush; he taps it
 if(!learnCounted.load()){
  learnCounted.store(true);
  int g=wordsPerSecond>=2.2?1:(wordsPerSecond>=1.2?0:2); // 0 R&B 1 Rap 2 Gospel
  // Memory blends across learns: one song votes, it does not flip all.
  genreVotes[size_t(g)].store(juce::jmin(1000,genreVotes[size_t(g)].load()+1));
  int best=juce::jlimit(0,2,genre.load()); // tie keeps remembered genre
  for(int i=0;i<3;i++)if(genreVotes[size_t(i)].load()>genreVotes[size_t(best)].load())best=i;
  genre.store(best);
  learnCount.store(juce::jmin(1000000,learnCount.load()+1));
  memoryDirty.store(true);} // file save deferred off the audio thread
 // LEARN pass captured: read the words automatically. lockLearn can
 // run on the audio thread (transport stop), so it must not allocate,
 // touch files or spawn the whisper thread here: raise the flag and
 // pollTranscribe() launches it on the message thread. A chunk job
 // still in flight no longer loses the tail: the pending launch is
 // serviced as soon as that job lands.
 if(learnAudioCount.load()-chunkDone.load()<=16000&&hasWords.load()
    &&!transcribing.load())
  wordStatus.store(2); // already read in chunks: never stuck READING
 else{
  int from=chunkDone.load(); chunkDone.store(learnAudioCount.load());
  pendingFrom.store(from); pendingAppend.store(from>0);
  pendingGen.store(learnGeneration.load());
  pendingTranscribe.store(true);}
}
void SlicerProcessor::selectMove(int move,bool chosen){
 selectedMove.store(juce::jlimit(-1,19,move)); // -1 = toggled off, none
 if(chosen)moveChosen.store(true);}
void SlicerProcessor::addMark(int move){
 if(move<0||move>19||move==8)return; // none/WIPE never paint a mark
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
std::vector<SlicerProcessor::MarkData> SlicerProcessor::snapshotMarks() const{
 std::vector<MarkData> out;
 int n=juce::jlimit(0,256,markCount.load());
 for(int i=0;i<n;i++){auto&m=marks[size_t(i)];
  out.push_back({m.pos.load(),m.move.load(),m.mix.load(),m.repeats.load(),
   m.lengthMs.load(),m.decay.load(),m.rate.load(),m.preset.load()});}
 return out;}
void SlicerProcessor::restoreMarks(const std::vector<MarkData>&in){
 int n=juce::jmin(256,int(in.size()));
 for(int i=0;i<n;i++){auto&d=in[size_t(i)];
  writeMark(marks[size_t(i)],d.pos,d.move,d.mix,d.repeats,d.lengthMs,
   d.decay,d.rate,d.preset);}
 markCount.store(n); stopFx.store(true);}
void SlicerProcessor::pushHistory(){
 undoStack.push_back(snapshotMarks());
 if(undoStack.size()>64)undoStack.erase(undoStack.begin());
 redoStack.clear();}
void SlicerProcessor::addMarkAt(double pos,int move){
 if(!std::isfinite(pos)||pos<0.0||move<0||move>19||move==8)return;
 float mix=clampF(pMix->load()/100.f,0.f,1.f,0.65f);
 int repeats=juce::jlimit(1,8,int(std::round(clampF(pRepeats->load(),1.f,8.f,2.f))));
 float lengthMs=clampF(pLength->load(),50.f,1000.f,250.f);
 float decay=clampF(pDecay->load()/100.f,0.f,1.f,0.85f);
 float rate=clampF(pRate->load(),0.f,1.f,0.5f);
 int preset=juce::jlimit(0,3,int(clampF(pPreset->load(),0.f,3.f,0.f)));
 int n=juce::jlimit(0,256,markCount.load());
 for(int i=0;i<n;i++) // same word again: new move replaces, no duplicate
  if(std::abs(marks[size_t(i)].pos.load()-pos)<0.001){
   if(marks[size_t(i)].move.load()==move)return; // repaint same: no history spam
   pushHistory();
   writeMark(marks[size_t(i)],pos,move,mix,repeats,lengthMs,decay,rate,preset);
   apvts.getParameter("ab")->setValueNotifyingHost(1.f); return;}
 if(n>=256)return;
 pushHistory();
 writeMark(marks[size_t(n)],pos,move,mix,repeats,lengthMs,decay,rate,preset);
 markCount.store(n+1); // publish only after every field is written
 apvts.getParameter("ab")->setValueNotifyingHost(1.f);}
std::vector<SlicerProcessor::HeardWord> SlicerProcessor::heardWords() const{
 const_cast<SlicerProcessor*>(this)->pollTranscribe();
 juce::ScopedLock sl(wordsLock); return words;}
void SlicerProcessor::setHeardWords(std::vector<HeardWord> w){
 std::vector<HeardWord> clean;
 for(auto&x:w){
  if(!std::isfinite(x.start)||!std::isfinite(x.end)||x.start<0.0||x.end<=x.start)continue;
  x.text=x.text.trim().removeCharacters("|\n\r").substring(0,64);
  if(x.text.isNotEmpty())clean.push_back(x);
  if(int(clean.size())>=2048)break;}
 std::sort(clean.begin(),clean.end(),
  [](const HeardWord&a,const HeardWord&b){return a.start<b.start;});
 // Restored/set words win over deferred work: auto-learn on play
 // flags pendingWordsClear for the message thread, and heardWords()
 // polls it -- without cancelling here, that stale clear wipes the
 // words just set (Mac test: hw.size()==0, expected 2). Same for a
 // stale transcription job landing after a restore.
 learnGeneration.fetch_add(1); cancelTranscribe();
 pendingWordsClear.store(false); pendingGridClear.store(false);
 learning.store(false); learnArmed.store(false);
 // Grid index == word index everywhere (editor paint/erase/highlight),
 // so the grid must track these words, not a stale onset count.
 int gc=juce::jmin(2048,int(clean.size()));
 if(gc>0){ // empty restore keeps a saved onset grid paintable
  for(int i=0;i<gc;i++)grid[size_t(i)].store(clean[size_t(i)].start);
  gridCount.store(gc);
  learned.store(true); learnProgress.store(1.f);}
 juce::ScopedLock sl(wordsLock); words=std::move(clean);
 hasWords.store(!words.empty());
 wordStatus.store(words.empty()?0:2);}
static juce::File findModelFile(){
 const char* name="ggml-base.en-q5_1.bin";
 if(auto env=juce::SystemStats::getEnvironmentVariable("GUTTA_SLICER_MODEL","");env.isNotEmpty())
  if(juce::File(env).existsAsFile())return juce::File(env);
 auto cwd=juce::File::getCurrentWorkingDirectory()
   .getChildFile("models").getChildFile(name);
 if(cwd.existsAsFile())return cwd;
 auto exe=juce::File::getSpecialLocation(juce::File::currentExecutableFile);
 for(auto dir=exe.getParentDirectory();dir!=juce::File();dir=dir.getParentDirectory()){
  for(auto cand:{dir.getChildFile("Resources").getChildFile(name),
                 dir.getChildFile(name),
                 dir.getChildFile("models").getChildFile(name)})
   if(cand.existsAsFile())return cand;
  if(dir==dir.getParentDirectory())break;}
 return {};}
void SlicerProcessor::cancelTranscribe(){
 if(pendingJob)pendingJob->cancelled.store(true);
 pendingJob.reset(); transcribing.store(false);
 pendingTranscribe.store(false);}
void SlicerProcessor::pollTranscribe(){
 // Message thread only: service everything the audio thread deferred.
 if(pendingWordsClear.exchange(false)){
  juce::ScopedLock sl(wordsLock); words.clear();}
 auto job=pendingJob;
 if(job&&job->done.load()){
  pendingJob.reset(); transcribing.store(false);
  if(job->gen==learnGeneration.load()&&!job->cancelled.load()){
   if(job->clean.empty())wordStatus.store(hasWords.load()?2:3);
   else{
    juce::ScopedLock sl(wordsLock);
    auto clean=job->clean;
    if(job->append){for(auto&w:clean)words.push_back(w); clean=words;}
    if(int(clean.size())>2048)clean.resize(2048);
    words=clean;
    int gc=juce::jmin(2048,int(clean.size()));
    for(int i=0;i<gc;i++)grid[size_t(i)].store(clean[size_t(i)].start);
    gridCount.store(gc); learned.store(true); learnProgress.store(1.f);
    hasWords.store(gc>0); wordStatus.store(2);}}}
 if(pendingTranscribe.load()&&!transcribing.load()){
  pendingTranscribe.store(false);
  if(pendingGen.load()==learnGeneration.load())
   launchTranscribe(pendingFrom.load(),pendingAppend.load());}}
void SlicerProcessor::maybeChunkTranscribe(){
 pollTranscribe();
 if(!learning.load()||transcribing.load())return;
 if(learnAudioCount.load()-chunkDone.load()<16000*8)return;
 int from=chunkDone.load(); chunkDone.store(learnAudioCount.load());
 launchTranscribe(from,true);}
void SlicerProcessor::launchTranscribe(int fromSample,bool append){
 // Snapshot PCM/model/offset here; detached thread owns them and the
 // result job only. No `this` capture: removal/SR-change cannot hang
 // or dangle. One whisper ctx at a time incl. init (memory on Air).
 int count=chunkDone.load();
 if(count-fromSample>int(learnAudio.size()))fromSample=count-int(learnAudio.size());
 if(count-fromSample<=8000){wordStatus.store(hasWords.load()?2:3); return;}
 auto model=findModelFile();
 if(!model.existsAsFile()){wordStatus.store(hasWords.load()?2:3); return;}
 std::vector<float> pcm(size_t(count-fromSample));
 for(int i=fromSample;i<count;i++)pcm[size_t(i-fromSample)]=learnAudio[size_t(i%int(learnAudio.size()))];
 double offset=learnStartPos+double(fromSample)/16000.0;
 auto job=std::make_shared<TranscribeJob>();
 job->append=append; job->gen=learnGeneration.load();
 pendingJob=job; wordStatus.store(1); transcribing.store(true);
 juce::String modelPath=model.getFullPathName();
 std::thread([job,pcm=std::move(pcm),offset,modelPath]{
  std::lock_guard<std::mutex> wg(whisperMutex); // init+run+free: 1 ctx total
  if(job->cancelled.load()){job->done.store(true); return;}
  whisper_context_params cp=whisper_context_default_params();
  cp.use_gpu=false; cp.flash_attn=false;
  whisper_context* ctx=whisper_init_from_file_with_params(modelPath.toRawUTF8(),cp);
  if(ctx==nullptr){job->done.store(true); return;}
  whisper_full_params wp=whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
  wp.language="en"; wp.translate=false; wp.no_context=true;
  wp.single_segment=false; wp.print_progress=false; wp.print_realtime=false;
  wp.print_timestamps=false; wp.print_special=false;
  wp.token_timestamps=true; wp.split_on_word=true; wp.max_len=0;
  wp.suppress_blank=true; wp.temperature=0.f;
  wp.n_threads=juce::jlimit(1,4,int(std::thread::hardware_concurrency()));
  wp.abort_callback=[](void*ud){return static_cast<TranscribeJob*>(ud)->cancelled.load();};
  wp.abort_callback_user_data=job.get();
  int rc=whisper_full(ctx,wp,pcm.data(),int(pcm.size()));
  std::vector<HeardWord> heard;
  if(rc==0&&!job->cancelled.load()){
   int nseg=whisper_full_n_segments(ctx);
   for(int i=0;i<nseg;i++){
    int ntok=whisper_full_n_tokens(ctx,i);
    HeardWord cur; bool open=false;
    auto flush=[&]{ if(open&&cur.text.trim().isNotEmpty()){
      cur.text=cur.text.trim().toUpperCase(); heard.push_back(cur);} open=false; cur={}; };
    for(int t=0;t<ntok;t++){
     auto td=whisper_full_get_token_data(ctx,i,t);
     juce::String tok=juce::String::fromUTF8(whisper_full_get_token_text(ctx,i,t));
     if(tok.startsWith("[")||tok.containsIgnoreCase("music")
        ||tok.containsChar(juce::juce_wchar(0x266a)))continue;
     bool startsWord=tok.startsWith(" ")||!open;
     if(startsWord)flush();
     if(!open){open=true;cur.start=offset+double(td.t0)/100.0;}
     cur.text+=tok; cur.end=offset+double(td.t1)/100.0;}
    flush();}}
  whisper_free(ctx);
  for(auto&w:heard){
   juce::String t;
   for(auto ch:w.text)if(juce::CharacterFunctions::isLetterOrDigit(ch)||ch=='\'')t+=ch;
   if(t.isNotEmpty()&&w.end>w.start){w.text=t;job->clean.push_back(w);}}
  job->ok=!job->clean.empty(); job->done.store(true);
 }).detach();}
void SlicerProcessor::eraseMarkAt(double pos){
 int n=juce::jlimit(0,256,markCount.load());
 for(int i=0;i<n;i++)if(std::abs(marks[size_t(i)].pos.load()-pos)<0.001){
  pushHistory(); // eraser is undoable, redo reapplies the erase
  for(int j=i;j<n-1;j++)copyMark(marks[size_t(j)],marks[size_t(j+1)]);
  markCount.store(n-1); stopFx.store(true); return;}}
void SlicerProcessor::undoLast(){
 if(undoStack.empty()){
  int n=markCount.load(); if(n>0)markCount.store(n-1);
  stopFx.store(true); return;}
 redoStack.push_back(snapshotMarks());
 restoreMarks(undoStack.back()); undoStack.pop_back();}
void SlicerProcessor::redoLast(){
 if(redoStack.empty())return;
 undoStack.push_back(snapshotMarks());
 restoreMarks(redoStack.back()); redoStack.pop_back();}
void SlicerProcessor::removeLastWatery(){
 int n=juce::jlimit(0,256,markCount.load());
 for(int i=n-1;i>=0;i--)if(marks[size_t(i)].move.load()==5){
  pushHistory();
  for(int j=i;j<n-1;j++)copyMark(marks[size_t(j)],marks[size_t(j+1)]);
  markCount.store(n-1); stopFx.store(true); return;}}
void SlicerProcessor::advanceTeach(){teachStep.store((teachStep.load()+1)%6);}
void SlicerProcessor::zeroAll(){
 learnGeneration.fetch_add(1); cancelTranscribe();
 undoStack.clear(); redoStack.clear(); // ZERO is a reset, not an undoable paint
 markCount.store(0); gridCount.store(0);
 learned.store(false); learning.store(false); learnArmed.store(false);
 pendingGridClear.store(false); pendingWordsClear.store(false);
 learnCounted.store(false); learnProgress.store(0.f);
 stopFx.store(true); lastPos.store(-1.0); playClock.store(0.0);
 env.store(0.f); prevEnv.store(0.f); lastOnset.store(-1.0);
 {juce::ScopedLock sl(wordsLock); words.clear();} hasWords.store(false); wordStatus.store(0);
 learnAudioCount.store(0);
 suggestedMove.store(0); selectedMove.store(-1); moveChosen.store(false);
 teachStep.store(0); riserDone=false;
 inputLevel.store(0.f); outputLevel.store(0.f);
 for(auto id:{"rate","repeats","mix","length","decay","output","preset","ab","auto","teachOpen"})
  if(auto*p=apvts.getParameter(id))p->setValueNotifyingHost(p->getDefaultValue());}
void SlicerProcessor::saveMemory(){
 if(!memoryEnabled)return;
 juce::InterProcessLock lock("DGUTTA912-SlicerMemory");
 if(!lock.enter(200))return; // another instance writing: skip, never corrupt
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
 juce::InterProcessLock lock("DGUTTA912-SlicerMemory");
 if(!lock.enter(200))return;
 auto f=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
  .getChildFile("DGUTTA912/slicer-memory.txt");
 if(!f.existsAsFile())return;
 auto parts=juce::StringArray::fromTokens(f.loadFileAsString()," ","");
 if(parts.size()>=1)genre.store(juce::jlimit(0,2,parts[0].getIntValue()));
 if(parts.size()>=4)learnCount.store(juce::jlimit(0,1000000,parts[3].getIntValue()));
 if(parts.size()>=5)suggestedMove.store(juce::jlimit(0,19,parts[4].getIntValue()));
 for(int i=0;i<3&&parts.size()>=6+i;i++)
  genreVotes[size_t(i)].store(juce::jlimit(0,1000,parts[5+i].getIntValue()));
 if(parts.size()>=9)selectedMove.store(juce::jlimit(-1,19,parts[8].getIntValue()));}
juce::String SlicerProcessor::teachText() const{
 static const char* steps[6]={
  "1. LEARN whole song, why: words pop up like captions and lock exact, no typing. Pro standard: effect on the word, never before it.",
  "2. CHOP/STUTTER/RAT-TAT slice repeats, DOUBLE layer, SOLO upfront, why: only DOUBLE doubles. Pro standard: one voice unless you chose the double.",
  "3. REVERSE swell into word, RISE build, TAPE drag to stop, REEL SLOW pitch kept, why: build or drag on purpose. Pro standard: swell peaks right at the word.",
  "4. ANGEL harmony, HALO shimmer, AUTO pitch snap, WARP bend, FREEZE sustain, why: lift or hold only that word. Pro standard: effect only where chosen.",
  "5. DEMON growl, BASEMENT deep octave, PHONE band, TIN CAN resonance, why: strong character without mud. Pro standard: word still clear.",
  "6. THROWBACK ping-pong echo, WIPE erases, undo/redo paint, A dry B painted, why: compare clean against the move. Pro standard: level-match A/B before judging."};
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
  fxLeft=0; fxCapture=0; fxType=-1; fxMarkPos=-1.0; pendingValid=false; fxDelay=0;}
 bool playing=false,havePos=false; double pos=-1.0;
 if(auto*ph=getPlayHead())if(auto pp=ph->getPosition()){
  playing=pp->getIsPlaying(); havePos=true;
  if(pp->getTimeInSeconds())pos=*pp->getTimeInSeconds();
  if(pp->getBpm()){double b=*pp->getBpm();
   if(std::isfinite(b)&&b>=40.0&&b<=240.0)hostBpm=b;}}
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
 float peak=0.f; int peakIdx=0; bool nonFinite=false;
 for(int c=0;c<juce::jmin(inCh,ch);c++){
  const float*in=buf.getReadPointer(c);
  for(int i=0;i<n;i++){float v=in[i];
   if(!std::isfinite(v))nonFinite=true;
   else if(std::abs(v)>peak){peak=std::abs(v);peakIdx=i;}}}
 // Meter ballistics: instant attack, ~120ms release so pictured
 // LEVELS segments jump with the song instead of flickering per block.
 float inLvl=juce::jmax(peak,inputLevel.load()*float(std::exp(-blockDur/0.12)));
 inputLevel.store(inLvl<1e-12f?0.f:inLvl); // denormal flush
 bool audible=peak>0.001f;
 if(playing&&audible&&!learning.load()&&!hasWords.load()&&wordStatus.load()!=1){
  learnArmed.store(true); pendingGridClear.store(true);} // CC words pop on play, LEARN optional
 if(learnArmed.load()&&playing&&audible){
  learnArmed.store(false); learning.store(true);
  if(pendingGridClear.exchange(false)){
   gridCount.store(0); lastOnset.store(-1.0);
   learnAudioCount.store(0); chunkDone.store(0); learnStartPos=pos; learnPhase=0.0;
   // No lock on the audio thread: flag the clear for the message
   // thread and invalidate any stale whisper job by generation.
   learnGeneration.fetch_add(1); pendingTranscribe.store(false);
   pendingWordsClear.store(true); hasWords.store(false); wordStatus.store(0);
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
  { // caption capture: mono 16k for whisper, preallocated, no alloc,
    // no lock, no atomic RMW or modulo per sample: local ring index,
    // one count publish at the end of the block.
    if(!learnAudio.empty()){
     int at=learnAudioCount.load();
     int ring=int(learnAudio.size()), idx=at%ring;
     double step=16000.0/sr;
     for(int i=0;i<n;i++){ // resample any host SR to 16k, ring buffer
      learnPhase+=step;
      while(learnPhase>=1.0){ learnPhase-=1.0;
       float mono=buf.getSample(0,i);
       if(inCh>1&&ch>1)mono=(mono+buf.getSample(1,i))*0.5f;
       learnAudio[size_t(idx)]=std::isfinite(mono)?mono:0.f;
       if(++idx>=ring)idx=0; at++;}}
     learnAudioCount.store(at);}}
  if(e<1e-12f)e=0.f; // denormal flush
  env.store(e); prevEnv.store(e);
  learnProgress.store(juce::jlimit(0.f,0.99f,float(gridCount.load())/200.f));}
 auto startFx=[this](int type,float mix,float decay,int reps,float lenMs,bool riser,double markPos){
  if(sliceL.empty())return;
  fxType=type; fxMix=clampF(mix,0.f,1.f,0.65f); fxDecay=clampF(decay,0.f,1.f,0.85f);
  fxGain=1.f; fxRep=0; fxReps=juce::jlimit(1,16,reps); fxRiser=riser; fxMarkPos=markPos;
  phase=0.f;
  fxLen=juce::jlimit(64,int(sr*clampF(lenMs,20.f,2000.f,250.f)/1000.f),int(sliceL.size()));
  fxPos=0; fxCapture=fxLen; // capture the marked word first, then play the move
  fxPlayPos=0; lpL=lpR=lpMid=hpL=hpR=bpL=bpR=resL=resR=0.f; autoRatio=1.f;
  fxSliceLen=pendingSliceLen; pendingSliceLen=0;
  for(int i=0;i<4;i++){std::fill(revBuf[size_t(i)].begin(),revBuf[size_t(i)].end(),0.f);
   revIdx[size_t(i)]=0; revLp[size_t(i)]=0.f;}
  ctrlRatio=1.0; ctrlGrowl=1.f; ctrlBreath=1.f; ctrlWow=0.f;
  chopCacheIdx=-1; ratCacheIdx=-1; autoDetecting=false;
  // Distinct by ear, ONLY DOUBLE doubles. In-window transforms (no
  // replay layer): CHOP stutter, DOUBLE layer, SOLO upfront, ANGEL
  // CHOIR, DEMON, HALO up, BASEMENT down. Replay tails, dry
  // ducked: REVERSE backwards+forward (2), REEL SLOW stretch (2),
  // THROWBACK echo, RISE, TAPE.
  int passes=(type==2||type==10)?2:((type==0||type==1||type==3||type==4||type==5||type==11||type==12||type==13||type==14||type==15||type==16||type==17||type==18||type==19)?0:fxReps);
  fxRatio=type==11?1.5f:(type==12||type==3?0.5f:(type==5?1.2599f:1.f)); fxDetect=0;
  fxPlayTotal=fxLen*passes;
  long long total=(long long)fxLen+(long long)fxPlayTotal;
  fxLeft=int(juce::jmin(total,(long long)(sr*4.0)));};
 auto fireMark=[this,startFx](double mpos,int move,float mix,int repeats,float lengthMs,
                              float decay,float rate,int preset,double gapSeconds){
  mix=clampF(mix,0.f,1.f,0.65f); decay=clampF(decay,0.f,1.f,0.85f);
  lengthMs=clampF(lengthMs,50.f,1000.f,250.f); repeats=juce::jlimit(1,8,repeats);
  preset=juce::jlimit(0,3,preset);
  float lenMs=((move==1)?lengthMs*0.5f:lengthMs)*(1.5f-clampF(rate,0.f,1.f,0.5f));
  if(move==6)lenMs=juce::jmin(900.f,lenMs*2.5f); // THROWBACK: longer throw, kept
  if(move==9)lenMs=juce::jmin(1600.f,lenMs*3.2f); // TAPE: long drag capture
  if(move==2||move==7)lenMs=juce::jmin(1200.f,lenMs*2.f); // REVERSE / RISE build-up capture
    if(move==0)lenMs=juce::jmin(1000.f,lenMs*2.f); // CHOP stutter window
  if(move==1||move==3||move==4||move==5||move==11||move==12||move==13||move==14||move==15||move==16||move==17||move==18||move==19)
   lenMs=juce::jmin(1100.f,lenMs*1.8f); // in-window word transforms
  if(move==10)lenMs=juce::jmin(900.f,lenMs*1.6f); // REEL SLOW capture, pitch kept
  // Tempo-synced when the DAW gives BPM: RATE pictured divisions
  // 1/32 1/16 1/8 1/4 1/2 set the stutter slice and the throw
  // repeat period. No BPM (standalone/no tempo): knob length rules.
  pendingSliceLen=0;
  if(hostBpm>=40.0&&hostBpm<=240.0){
   static const double divBeats[5]={0.125,0.25,0.5,1.0,2.0};
   int step=juce::jlimit(0,4,int(std::round(clampF(rate,0.f,1.f,0.5f)*4.f)));
   double divSec=divBeats[step]*60.0/hostBpm;
   if(move==0||move==13||move==17)
    pendingSliceLen=int(divSec*sr); // onset slice = one division
   if(move==6)lenMs=clampF(float(divSec*1000.0),80.f,900.f,250.f);}
  if(gapSeconds>0.05)lenMs=juce::jmin(lenMs,float(gapSeconds*1000.0));
  float m=mix,d=decay;
  if(preset==2)m=juce::jlimit(0.f,1.f,m+0.15f);       // AUTO BEAT flavour only
  if(preset==3)d=juce::jlimit(0.f,1.f,d-0.15f);       // FREESTYLE flavour only
  if(preset==0)m=juce::jlimit(0.f,1.f,m+0.05f);       // AUTO VOCAL flavour only
  startFx(move,m,d,(move==9||move==7||move==10?1:(move==6?juce::jmax(3,repeats):repeats)),lenMs,false,mpos);};
 // pos is THIS block's start (prevPos is the previous block's), so
 // the in-block offset is mpos-pos. Using prevPos delayed capture a
 // full block: word attack missed, REVERSE swell landed a block late.
 auto markOffset=[this,n,pos](double mpos){
  return juce::jlimit(0,juce::jmax(0,n-1),int(std::round((mpos-pos)*sr)));};
 bool chopped=pAb->load()>0.5f;
 if(!chopped){fxLeft=0;fxCapture=0;fxType=-1;fxDelay=0;pendingValid=false;smoothedGain=1.f;}
 else if(fxLeft>0){ // mix/decay automation stays live mid-word
  fxMix=clampF(pMix->load()/100.f,0.f,1.f,0.65f);
  fxDecay=clampF(pDecay->load()/100.f,0.f,1.f,0.85f);}
 if(chopped&&playing){
  if(fxCapture<=0&&pendingValid){
   pendingValid=false;
   // Knobs stay LIVE after marking: fire reads current knob values,
   // not the snapshot from when the word was marked.
   fireMark(pendingPos,pendingMove,
            pMix->load()/100.f,
            int(std::round(clampF(pRepeats->load(),1.f,8.f,2.f))),
            pLength->load(),
            pDecay->load()/100.f,
            pRate->load(),
            int(clampF(pPreset->load(),0.f,3.f,0.f)),-1.0);}
  int mc=juce::jlimit(0,256,markCount.load());
  for(int i=0;i<mc;i++){
   auto&mk=marks[size_t(i)];
   double mpos=mk.pos.load();
   if(!std::isfinite(mpos)||mpos<0.0)continue;
   if(!(pos<=mpos&&mpos<pos+blockDur))continue; // mark inside this block only
   if(std::abs(mpos-fxMarkPos)<0.001&&fxLeft>0)continue;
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
             pMix->load()/100.f,
             int(std::round(clampF(pRepeats->load(),1.f,8.f,2.f))),
             pLength->load(),
             pDecay->load()/100.f,
             pRate->load(),
             int(clampF(pPreset->load(),0.f,3.f,0.f)),gap);
    fxDelay=markOffset(mpos); // big blocks: effect lands on the word, not block start
    break;}}}
 if(chopped&&playing&&!riserDone
    &&int(clampF(pPreset->load(),0.f,3.f,0.f))==1
    &&pos>=0.0&&pos<0.05&&fxLeft<=0&&fxCapture<=0){
  riserDone=true; // reverse riser intro, choosable preset, at the top
  startFx(2,0.9f,1.f,1,800.f,true,0.0);}
 float outGain=chopped?std::pow(10.f,clampF(pOutput->load(),-12.f,12.f,0.f)/20.f):1.f;
 float oPeak=0.f;
 // Idle fast path: A dry (or B at unity) with no move running is a
 // bit-exact pass-through, so skip the per-sample loop entirely.
 // Most of a session the plugin sits here; CPU load stays near zero.
 bool idleDry=!nonFinite&&fxLeft<=0&&fxCapture<=0&&fxDelay<=0
  &&inCh==outCh&&(!chopped||(outGain==1.f&&smoothedGain==1.f));
 if(idleDry)oPeak=peak;
 for(int i=0;!idleDry&&i<n;i++){
  float l=buf.getSample(0,i);
  float r=(inCh>1&&ch>1)?buf.getSample(1,i):l;
  if(!std::isfinite(l))l=0.f;
  if(!std::isfinite(r))r=0.f;
  float ol=l,orr=r;
  bool delaying=fxDelay>0; if(delaying)fxDelay--;
  if(!delaying&&fxCapture>0&&fxLen>0){ // capturing the marked word
   if(fxPos<fxLen){float mid=(l+r)*0.5f; sliceL[size_t(fxPos)]=mid; sliceR[size_t(fxPos)]=mid;} // center vocal only
   float mixEff=std::sqrt(clampF(fxMix,0.f,1.f,0.65f)); // MIX = Amount: 0 dry, 100 full
   auto winEnv=[this](double inMs,double outMs){
    // DECAY = fade-out length: low decay cuts tight, high lets it ring
    double outScaled=outMs*(0.4+1.2*double(clampF(fxDecay,0.f,1.f,0.85f)));
    float inF=juce::jlimit(0.f,1.f,float(fxPos)/float(juce::jmax(32.0,sr*inMs/1000.0)));
    float outF=juce::jlimit(0.f,1.f,float(fxCapture)/float(juce::jmax(32.0,sr*outScaled/1000.0)));
    return hann01(juce::jmin(inF,outF));};
   if(fxType==4){ // SOLO: single word alone upfront, beat/others ducked,
    // NO replay (replay is what made it sound like DOUBLE).
    float mid=(l+r)*0.5f, side=(l-r)*0.5f;
    float a=coefSolo;
    lpMid+=a*(mid-lpMid);
    float solo=(mid-lpMid)*1.45f+lpMid*0.30f; // presence up, low beat ducked
    float env=winEnv(10,30);
    float wetL=std::tanh((solo+side*0.12f)*1.15f)*0.92f;
    float wetR=std::tanh((solo-side*0.12f)*1.15f)*0.92f;
    ol=l*(1.f-mixEff*env)+wetL*(mixEff*env);
    orr=r*(1.f-mixEff*env)+wetR*(mixEff*env);
   }else if(fxType==0||fxType==13||fxType==17){ // CHOP/STUTTER/RAT-TAT slice repeats, single voice.
    // First slice passes, then that slice repeats gated, dry ducked.
    // No second layer under it (that is DOUBLE, not CHOP).
    int baseSlice=fxSliceLen>0?fxSliceLen:(fxType==0?fxLen/juce::jmax(2,fxReps*2)
      :(fxType==13?int(sr*0.055):int(sr*0.11))); // tempo division, else stutter fast / rat-tat
    int sliceLen=juce::jlimit(512,juce::jmax(512,fxLen/2),baseSlice);
    if(fxPos>=sliceLen){
     int at=fxPos-sliceLen;
     int chopIdx0=at/sliceLen;
     if(fxType==17&&chopIdx0!=ratCacheIdx){ratCacheIdx=chopIdx0;
      ratCacheLen=juce::jmax(512,int(float(sliceLen)*std::pow(0.82f,float(chopIdx0))));}
     int effLen=fxType==17?ratCacheLen:sliceLen;
     int ph=at%effLen, chopIdx=at/effLen;
     float fade=juce::jmax(32.f,float(sr)*0.004f);
     float ef=juce::jlimit(0.f,1.f,float(juce::jmin(ph,effLen-1-ph))/fade);
     float gate=hann01(ef);
     if(chopIdx!=chopCacheIdx){chopCacheIdx=chopIdx;
      chopCacheGain=std::pow(fxDecay,float(chopIdx)*0.5f);}
     float g=gate*(1.f-0.75f*float(ph)/float(effLen))*chopCacheGain*winEnv(2,20); // slice decays: gated stutter, not a layer
     ol=l*(1.f-mixEff)+sliceL[size_t(ph)]*g*mixEff*1.15f;
     orr=r*(1.f-mixEff)+sliceR[size_t(ph)]*g*mixEff*1.15f;}
   }else if(fxType==1){ // DOUBLE: the ONLY double. Center vocal +
    // one delayed layer inside the window, no replay after.
    int d=int(sr*0.013);
    float mid=(l+r)*0.5f;
    float wet=fxPos>d?sliceL[size_t(fxPos-d)]:0.f;
    float env=winEnv(15,30);
    float v=std::tanh((mid+wet*0.85f*mixEff*env)*1.12f)*0.95f;
    ol=v; orr=v;
   }else if(fxType==14||fxType==18){ // PHONE / TIN CAN: quality bandpass
    // PHONE 300-3400Hz + drive; TIN CAN resonant comb peaks, musical.
    auto hp=[](float x,float&st,float a){st+=a*(x-st); return x-st;};
    auto lp=[](float x,float&st,float a){st+=a*(x-st); return st;};
    float env=winEnv(12,30); float wetL,wetR;
    if(fxType==14){
     wetL=lp(hp(l,hpL,coefHp300),lpL,coefLp3400); wetR=lp(hp(r,hpR,coefHp300),lpR,coefLp3400);
     wetL=std::tanh(wetL*2.6f)*0.92f; wetR=std::tanh(wetR*2.6f)*0.92f;
    }else{
     float inL=lp(hp(l,hpL,coefHp500),lpL,coefLp5200), inR=lp(hp(r,hpR,coefHp500),lpR,coefLp5200);
     int d1=int(sr*0.0011), d2=int(sr*0.0017); // comb resonances ~900/590Hz
     float cL=(fxPos>d1?sliceL[size_t(fxPos-d1)]:0.f)*0.45f+(fxPos>d2?sliceL[size_t(fxPos-d2)]:0.f)*0.32f;
     float cR=(fxPos>d1?sliceR[size_t(fxPos-d1)]:0.f)*0.45f+(fxPos>d2?sliceR[size_t(fxPos-d2)]:0.f)*0.32f;
     resL+=0.35f*((inL+cL)-resL); resR+=0.35f*((inR+cR)-resR);
     wetL=std::tanh((inL*0.7f+resL*1.15f)*1.5f)*0.92f;
     wetR=std::tanh((inR*0.7f+resR*1.15f)*1.5f)*0.92f;}
    ol=l*(1.f-mixEff*env)+wetL*(mixEff*env);
    orr=r*(1.f-mixEff*env)+wetR*(mixEff*env);
   }else if(fxType==15){ // FREEZE: smooth granular sustain hold, no dots
    int G=juce::jlimit(2048,8192,juce::jmin(fxLen/2,int(sr*0.14)));
    int freezeAt=fxLen/2;
    if(fxPos>=freezeAt&&freezeAt>G){
     int hop=G/4; float sumL=0.f,sumR=0.f;
     for(int k=0;k<4;k++){
      long long t=(long long)(fxPos-freezeAt)+(long long)k*hop;
      int ph=int(t%G);
      float w=hannTable[size_t(ph*1024/G)];
      int read=freezeAt-G+ph;
      sumL+=w*sliceL[size_t(read)]; sumR+=w*sliceR[size_t(read)];}
     float env=winEnv(20,60)*juce::jlimit(0.f,1.f,float(fxPos-freezeAt)/float(juce::jmax(32.0,sr*0.04)));
     float wetL=sumL/2.f, wetR=sumR/2.f;
     lpL+=0.25f*(wetL-lpL); lpR+=0.25f*(wetR-lpR); // smooth the hold
     ol=l*(1.f-mixEff*env)+lpL*1.15f*(mixEff*env);
     orr=r*(1.f-mixEff*env)+lpR*1.15f*(mixEff*env);}
   }else if(fxType==3||fxType==5||fxType==11||fxType==12||fxType==16||fxType==19){
    // DEMON sub growl, ANGEL harmony chord, HALO up, BASEMENT
    // down an octave, WARP bend, AUTO snap: live granular pitch
    // inside the window, dry ducked, no replay, not a double.
    int G=juce::jlimit(1024,4096,juce::jmin(fxLen/2,int(sr*(fxRatio<1.f?0.045:0.09)))), hop=G/4; // WSOLA-style grains
    double ratio=double(fxRatio);
    if((fxPos&31)==0){ // control rate: transcendentals every 32 samples
     if(fxType==16){ // WARP: pitch bends down then up across the word
      double t=double(fxPos)/double(juce::jmax(1,fxLen));
      ctrlRatio=std::pow(2.0,-5.0*std::sin(3.14159265*t)/12.0+7.0*t*t/12.0);}
     if(fxType==5)ctrlBreath=float(1.0+0.002*std::sin(6.2831853*4.0*double(fxPos)/sr));
     if(fxType==3)ctrlGrowl=0.72f+0.28f*std::sin(6.2831853f*28.f*float(fxPos)/float(sr));}
    if(fxType==16)ratio=ctrlRatio;
    if(fxType==19){ // AUTO: YIN-style pitch detect, snap semitone.
     // Incremental: 4 lags per sample, never one ~600k-op spike in a
     // single sample that can blow a 64-sample block deadline.
     if(!autoDetecting&&fxPos>4096&&(fxPos%512)==0){
      autoDetecting=true; autoStart=fxPos-2048;
      autoLag=int(sr/500.0); autoBest=1e30; autoBestLag=0;
      autoRunMean=0.0; autoCnt=0;}
     if(autoDetecting){
      int maxLag=int(sr/70.0);
      for(int budget=0;budget<4&&autoLag<maxLag&&autoStart-autoLag>=0;budget++,autoLag++){
       double d=0.0;
       for(int j=0;j<2048;j+=2){double diff=double(sliceL[size_t(autoStart+j)])-double(sliceL[size_t(autoStart+j-autoLag)]); d+=diff*diff;}
       autoCnt++; autoRunMean+=d;
       double cmnd=d/(autoRunMean/double(autoCnt)+1e-12);
       if(cmnd<autoBest){autoBest=cmnd; autoBestLag=autoLag;}}
      if(autoLag>=maxLag||autoStart-autoLag<0){
       autoDetecting=false;
       if(autoBestLag>0&&autoBest<0.35){double f0=sr/double(autoBestLag);
        double midi=69.0+12.0*std::log2(f0/440.0);
        double target=440.0*std::pow(2.0,(std::round(midi)-69.0)/12.0);
        autoRatio=float(juce::jlimit(0.8,1.25,target/f0));}}}
     ratio=double(autoRatio);}
    if(fxType==5)ratio*=double(ctrlBreath); // choir breath
    float sumL=0.f,sumR=0.f,sumW=0.f,shimL=0.f,shimR=0.f,choirL=0.f,choirR=0.f;
    for(int k=0;k<4;k++){
     long long t=(long long)fxPos+(long long)k*hop;
     long long cycle=t/G; int ph=int(t-cycle*G);
     long long launch=cycle*G-(long long)k*hop;
     double read=double(launch-G)+double(ph)*ratio;
     if(read<0.0||read>double(fxPos-1))continue;
     float w=hannTable[size_t(ph*1024/G)];
     int i0=int(read); float fr=float(read-i0);
     int i1=juce::jmin(fxLen-1,i0+1);
     sumL+=w*(sliceL[size_t(i0)]*(1.f-fr)+sliceL[size_t(i1)]*fr);
     sumR+=w*(sliceR[size_t(i0)]*(1.f-fr)+sliceR[size_t(i1)]*fr);
     sumW+=w;
     if(fxType==11||fxType==5){ // HALO shimmer / ANGEL harmonies
      double mult=fxType==11?2.0:1.1892; // halo octave / choir fifth
      double read2=double(launch-G)+double(ph)*ratio*mult;
      if(read2>=0.0&&read2<=double(fxPos-1)){
       int j0=int(read2); float fr2=float(read2-j0);
       int j1=juce::jmin(fxLen-1,j0+1);
       shimL+=w*(sliceL[size_t(j0)]*(1.f-fr2)+sliceL[size_t(j1)]*fr2);
       shimR+=w*(sliceR[size_t(j0)]*(1.f-fr2)+sliceR[size_t(j1)]*fr2);}
      if(fxType==5){ // choir octave voice on top
       double read3=double(launch-G)+double(ph)*ratio*1.5874;
       if(read3>=0.0&&read3<=double(fxPos-1)){
        int j0=int(read3); float fr3=float(read3-j0);
        int j1=juce::jmin(fxLen-1,j0+1);
        choirL+=w*(sliceL[size_t(j0)]*(1.f-fr3)+sliceL[size_t(j1)]*fr3);
        choirR+=w*(sliceR[size_t(j0)]*(1.f-fr3)+sliceR[size_t(j1)]*fr3);}}}}
    { float grainGain=juce::jmin(1.f,sumW/0.25f);
     float env=winEnv(60,40);
     float wetL=sumL/2.f*grainGain, wetR=sumR/2.f*grainGain; // 4 Hann grains sum to 2
     if(fxType==12){ // BASEMENT demon: octave down, dark, growl, strong
      lpL+=0.22f*(wetL-lpL); lpR+=0.22f*(wetR-lpR); // dark formant
      wetL=std::tanh((lpL*1.6f+wetL*0.55f)*1.8f)*0.95f;
      wetR=std::tanh((lpR*1.6f+wetR*0.55f)*1.8f)*0.95f;}
     if(fxType==11){ // HALO angel: fifth + octave shimmer, bright, airy
      wetL=std::tanh((wetL*0.95f+shimL/2.f*0.55f)*2.2f)*0.98f;
      wetR=std::tanh((wetR*0.95f+shimR/2.f*0.55f)*2.2f)*0.98f;}
     if(fxType==5){ // ANGEL: third+fifth+octave chord, airy
      wetL=(wetL*0.72f+shimL/2.f*0.60f+choirL/2.f*0.46f)*1.25f;
      wetR=(wetR*0.72f+shimR/2.f*0.60f+choirR/2.f*0.46f)*1.25f;}
     if(fxType==3){ // DEMON: sub octave, 28Hz growl AM, drive
      lpL+=0.18f*(wetL-lpL); lpR+=0.18f*(wetR-lpR);
      float growl=ctrlGrowl;
      wetL=std::tanh((lpL*1.9f+wetL*0.45f)*2.1f*growl)*0.97f;
      wetR=std::tanh((lpR*1.9f+wetR*0.45f)*2.1f*growl)*0.97f;}
     if(fxType==5||fxType==11||fxType==16||fxType==19){ // de-click grains
      resL+=0.22f*(wetL-resL); resR+=0.22f*(wetR-resR); wetL=resL; wetR=resR;}
     float mEff=fxType==19?juce::jmin(1.f,mixEff*1.18f):mixEff; // AUTO snap dominant
     ol=l*(1.f-mEff*env)+wetL*(mEff*env);
     orr=r*(1.f-mEff*env)+wetR*(mEff*env);}}
   { float side=(l-r)*0.5f, wetMid=(ol+orr)*0.5f; // beat/side dry untouched
     ol=side+wetMid; orr=-side+wetMid; }
   fxPos++; fxCapture--; fxLeft--;
   if(fxCapture<=0)fxPos=0;
  }else if(!delaying&&fxLeft>0&&fxLen>0){
   // Replay tails: dry DUCKED so the tail is one voice, not a double
   // layer. Only THROWBACK keeps dry (echo throw is supposed to).
   auto sampleAt=[this](const std::vector<float>&v,double at){
     at=juce::jlimit(0.0,double(fxLen-1),at);
     int i0=int(at); int i1=juce::jmin(fxLen-1,i0+1); float fr=float(at-i0);
     return v[size_t(i0)]*(1.f-fr)+v[size_t(i1)]*fr; };
   float sl=0.f,srr=0.f;
   if(fxType==10){
    // REEL SLOW pitch-kept stretch: 4 overlapping Hann grains,
    // no dots, no buzz, no frog pitch.
    int G=juce::jlimit(1024,2048,int(sr*0.045));
    G=juce::jmin(G,juce::jmax(512,fxLen*3/5));
    int hop=G/4;
    float sumL=0.f,sumR=0.f;
    for(int k=0;k<4;k++){
     long long t=(long long)fxPlayPos+(long long)k*hop;
     long long cycle=t/G; int ph=int(t-cycle*G);
     float w=hannTable[size_t(ph*1024/G)];
     double read;
     { long long launch=cycle*G-(long long)k*hop; // centre at half
       read=double(launch)*0.5+double(ph);} // speed: stretch, pitch stays
     sumL+=w*sampleAt(sliceL,read);
     sumR+=w*sampleAt(sliceR,read);}
    sl=sumL/2.f; srr=sumR/2.f;
    float inF=juce::jlimit(0.f,1.f,float(fxPlayPos)/float(juce::jmax(32.0,sr*0.03)));
    float outF=juce::jlimit(0.f,1.f,float(fxLeft)/float(juce::jmax(32.0,sr*0.08)));
    float env=hann01(juce::jmin(inF,outF));
    sl*=env*fxGain; srr*=env*fxGain;
   }else{
    double readPos=double(fxPos);
    if(fxType==2)readPos=fxRep==0?double(fxLen-1-fxPos):double(fxPos);
    else if(fxType==7){ // RISE: reversed swell building into next word
      double t=juce::jlimit(0.0,1.0,double(fxPos)/double(fxLen));
      readPos=double(fxLen-1)*(1.0-(t-0.425*t*t)/0.575); }
    else if(fxType==9){ // TAPE: speed sinks 1->0.12 with wow, drags to stop
      double t=juce::jlimit(0.0,1.0,double(fxPos)/double(fxLen));
      if((fxPos&31)==0)ctrlWow=float(std::sin(6.2831853*double(fxPos)/sr*0.7)*sr*0.0015*t);
      readPos=double(fxLen)*(t-0.44*t*t)/0.56+double(ctrlWow); }
    float fadeLen=juce::jmax(32.f,float(sr)*0.005f);
    float inF=juce::jlimit(0.f,1.f,float(fxPos)/fadeLen);
    float outF=juce::jlimit(0.f,1.f,float(fxLen-1-fxPos)/fadeLen);
    // REVERSE swell peaks INTO the forward word: no fade-out on the
    // backwards pass, no fade-in dip on the forward pass.
    float ef=(fxType==2&&fxRep==0)?inF:((fxType==2&&fxRep>0)?outF:juce::jmin(inF,outF));
    float edge=hann01(ef);
    float gain=fxGain*edge;
    if(fxRiser||(fxType==2&&fxRep==0)||fxType==7)
     gain*=0.08f+0.92f*(float(fxPos)/float(fxLen)); // swell build-up
    sl=sampleAt(sliceL,readPos)*gain;
    srr=sampleAt(sliceR,readPos)*gain;
    float a=fxType==6?0.35f:0.9f; // throws darken, others stay clear
    a*=1.f-0.12f*float(juce::jmin(fxRep,4));
    lpL+=a*(sl-lpL); lpR+=a*(srr-lpR); sl=lpL; srr=lpR;
    if(fxType==2){ // REVERSE REVERB: feedback combs ring the swell
     float fb=0.45f+0.45f*clampF(fxDecay,0.f,1.f,0.85f); // DECAY = ring
     float rev=0.f;
     for(int i=0;i<4;i++){
      auto&buf=revBuf[size_t(i)]; if(buf.empty())continue;
      int idx=revIdx[size_t(i)]%int(buf.size());
      float y=buf[size_t(idx)];
      revLp[size_t(i)]+=0.28f*(y-revLp[size_t(i)]); // dark tail
      buf[size_t(idx)]=sl*0.5f+revLp[size_t(i)]*fb;
      revIdx[size_t(i)]=idx+1; rev+=y;}
     rev*=0.25f;
     sl=std::tanh((sl+rev*0.85f)*1.05f)*0.95f; srr=sl;}}
   float mixEff=std::sqrt(clampF(fxMix,0.f,1.f,0.65f)); // Amount, 0=dry
   double endMs=0.04*(0.4+1.2*double(clampF(fxDecay,0.f,1.f,0.85f)));
   float endFade=juce::jlimit(0.f,1.f,float(fxLeft)/float(juce::jmax(32.0,sr*endMs)));
   mixEff*=hann01(endFade); // DECAY fade-out, no end click
   if(fxType==6){ // THROW ping-pong: repeats alternate L/R, side dry
    float side=(l-r)*0.5f, mid=(l+r)*0.5f;
    float blend=juce::jlimit(0.f,1.f,float(fxPos)/float(juce::jmax(32.0,sr*0.01)));
    float panNow=(fxRep%2==0)?1.f:-1.f, panPrev=-panNow;
    float pan=panPrev+(panNow-panPrev)*hann01(blend);
    float panL=0.7f+0.45f*pan, panR=0.7f-0.45f*pan;
    ol=side+mid*(1.f-mixEff)+sl*mixEff*panL;
    orr=-side+mid*(1.f-mixEff)+srr*mixEff*panR;
   }else{
   ol=l*(1.f-mixEff)+sl*mixEff;
   orr=r*(1.f-mixEff)+srr*mixEff;
   { float side=(l-r)*0.5f, wetMid=(ol+orr)*0.5f;
     ol=side+wetMid; orr=-side+wetMid; } }
   fxPos++; fxLeft--; fxPlayPos++;
   if(fxPos>=fxLen&&fxLeft>0){fxPos=0; fxRep++;
    fxGain*=(fxType==6?fxDecay*0.6f:fxDecay);}}
  if(chopped)smoothedGain+=(outGain-smoothedGain)*gainSmoothA;
  ol*=smoothedGain; orr*=smoothedGain;
  if(!std::isfinite(ol))ol=0.f;
  if(!std::isfinite(orr))orr=0.f;
  if(outCh==1&&inCh>1)ol=(ol+orr)*0.5f; // stereo into mono folds down
  buf.setSample(0,i,ol);
  if(outCh>1&&ch>1)buf.setSample(1,i,orr);
  oPeak=juce::jmax(oPeak,std::abs(ol));
  if(outCh>1)oPeak=juce::jmax(oPeak,std::abs(orr));}
 float outLvl=juce::jmax(oPeak,outputLevel.load()*float(std::exp(-blockDur/0.12)));
 outputLevel.store(outLvl<1e-12f?0.f:outLvl); // denormal flush
 if(fxLeft<=0&&fxCapture<=0) // no denormal filter tails between moves
  lpL=lpR=lpMid=hpL=hpR=bpL=bpR=resL=resR=0.f;
 if(std::abs(smoothedGain-outGain)<1e-7f)smoothedGain=outGain;
 if(playing)lastPos.store(pos);}
void SlicerProcessor::processBlockBypassed(juce::AudioBuffer<float>&,juce::MidiBuffer&){
 stopFx.store(true); wasPlaying=false; smoothedGain=1.f; // host bypass: buffer untouched, dry exact
 inputLevel.store(0.f); outputLevel.store(0.f);}
void SlicerProcessor::getStateInformation(juce::MemoryBlock&d){
 auto st=apvts.copyState();
 int mc=juce::jlimit(0,256,markCount.load());
 int gc=juce::jlimit(0,2048,gridCount.load());
 st.setProperty("stateVersion",19,nullptr); st.setProperty("markCount",mc,nullptr); st.setProperty("gridCount",gc,nullptr);
 st.setProperty("selectedMove",selectedMove.load(),nullptr);
 st.setProperty("suggestedMove",suggestedMove.load(),nullptr);
 st.setProperty("teachStep",teachStep.load(),nullptr);
 st.setProperty("genre",genre.load(),nullptr);
 st.setProperty("learnCount",learnCount.load(),nullptr);
 st.setProperty("moveChosen",moveChosen.load()?1:0,nullptr);
 for(int i=0;i<3;i++)st.setProperty("genreVote"+juce::String(i),genreVotes[size_t(i)].load(),nullptr);
 for(int i=0;i<mc;i++){auto&m=marks[size_t(i)];
  st.setProperty("m"+juce::String(i),
   juce::String(m.pos.load(),6)+","+juce::String(m.move.load())+","+juce::String(m.mix.load(),4)+","
   +juce::String(m.repeats.load())+","+juce::String(m.lengthMs.load(),2)+","+juce::String(m.decay.load(),4)
   +","+juce::String(m.rate.load(),4)+","+juce::String(m.preset.load()),nullptr);}
 for(int i=0;i<gc;i++)st.setProperty("g"+juce::String(i),grid[size_t(i)].load(),nullptr);
 { juce::String ws; for(auto&w:heardWords()){
    if(ws.isNotEmpty())ws+="\n";
    ws+=juce::String(w.start,3)+"|"+juce::String(w.end,3)+"|"+w.text;}
   st.setProperty("heardWords",ws,nullptr); }
 if(auto xml=st.createXml())copyXmlToBinary(*xml,d);}
void SlicerProcessor::setStateInformation(const void*data,int size){
 auto xml=getXmlFromBinary(data,size);
 if(xml==nullptr)return;
 auto st=juce::ValueTree::fromXml(*xml);
 if(!st.isValid())return;
 learnGeneration.fetch_add(1); cancelTranscribe();
 undoStack.clear(); redoStack.clear();
 apvts.replaceState(st);
 if(auto*p=apvts.getParameter("teachOpen"))p->setValueNotifyingHost(0.f); // never auto-show teach on restore
 stopFx.store(true); lastPos.store(-1.0); playClock.store(0.0);
 int savedMarks=int(st.getProperty("stateVersion",0))>=19?juce::jlimit(0,256,int(st.getProperty("markCount",0))):0;
 int write=0;
 for(int i=0;i<savedMarks;i++){
  auto parts=juce::StringArray::fromTokens(
   st.getProperty("m"+juce::String(i)).toString(),",","");
  if(parts.size()<6)continue;
  double pos=parts[0].getDoubleValue(); int move=parts[1].getIntValue();
  if(!std::isfinite(pos)||pos<0.0||move<0||move>19||move==8)continue; // drop broken/WIPE marks
  writeMark(marks[size_t(write)],pos,move,parts[2].getFloatValue(),
   parts[3].getIntValue(),parts[4].getFloatValue(),parts[5].getFloatValue(),
   parts.size()>=7?parts[6].getFloatValue():0.5f,
   parts.size()>=8?parts[7].getIntValue():0);
  write++;}
 markCount.store(write);
 int savedGrid=int(st.getProperty("stateVersion",0))>=19?juce::jlimit(0,2048,int(st.getProperty("gridCount",0))):0;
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
 { std::vector<HeardWord> hw;
   for(auto&line:juce::StringArray::fromLines(int(st.getProperty("stateVersion",0))>=19?st.getProperty("heardWords","").toString():juce::String())){
    auto parts=juce::StringArray::fromTokens(line,"|","");
    if(parts.size()>=3&&parts[2].isNotEmpty())
     hw.push_back({parts[2],parts[0].getDoubleValue(),parts[1].getDoubleValue()});}
   setHeardWords(std::move(hw)); }
 suggestedMove.store(juce::jlimit(0,19,int(st.getProperty("suggestedMove",suggestedMove.load()))));
 selectedMove.store(juce::jlimit(-1,19,int(st.getProperty("selectedMove",selectedMove.load()))));
 teachStep.store(juce::jlimit(0,5,int(st.getProperty("teachStep",0))));
 genre.store(juce::jlimit(0,2,int(st.getProperty("genre",genre.load()))));
 learnCount.store(juce::jlimit(0,1000000,int(st.getProperty("learnCount",learnCount.load()))));
 moveChosen.store(int(st.getProperty("moveChosen",0))!=0);
 for(int i=0;i<3;i++)
  genreVotes[size_t(i)].store(juce::jlimit(0,1000,
   int(st.getProperty("genreVote"+juce::String(i),genreVotes[size_t(i)].load()))));}
juce::AudioProcessorEditor*SlicerProcessor::createEditor(){return new SlicerEditor(*this);}
juce::AudioProcessor*JUCE_CALLTYPE createPluginFilter(){return new SlicerProcessor();}
// DO NOT TOUCH
