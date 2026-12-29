// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>
// One remembered word. Atomic fields: marks are written from the editor
// thread and read on the audio thread, so no field may tear.
struct Mark{
 std::atomic<double> pos{-1.0};
 std::atomic<int> move{0};
 std::atomic<float> mix{0.65f};
 std::atomic<int> repeats{4};
 std::atomic<float> lengthMs{250.f};
 std::atomic<float> decay{0.85f};
 std::atomic<float> rate{0.5f};
 std::atomic<int> preset{0};};
class SlicerProcessor:public juce::AudioProcessor{
public:
 explicit SlicerProcessor(bool loadMemoryFile=true);
 ~SlicerProcessor() override;
 void prepareToPlay(double,int) override; void releaseResources() override;
 bool isBusesLayoutSupported(const BusesLayout&) const override;
 using juce::AudioProcessor::processBlock;
 void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
 void processBlockBypassed(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
 juce::AudioProcessorEditor* createEditor() override; bool hasEditor() const override{return true;}
 const juce::String getName() const override{return "GUTTA SLICER";}
 bool acceptsMidi() const override{return false;} bool producesMidi() const override{return false;}
 // Tail: one move is capped at 4s (fxLeft), a queued mark can fire
 // after the current capture and add its own move while the host is
 // still rendering the tail, so report 6s, never cut a tail short.
 double getTailLengthSeconds() const override{return 6.0;}
 int getNumPrograms() override{return 4;}
 int getCurrentProgram() override;
 void setCurrentProgram(int) override;
 const juce::String getProgramName(int) override;
 void changeProgramName(int,const juce::String&) override{}
 void getStateInformation(juce::MemoryBlock&) override; void setStateInformation(const void*,int) override;
 juce::AudioProcessorValueTreeState apvts;
 // Cached raw parameter pointers: getRawParameterValue("id") builds a
 // String and hash-looks-up on every call, an allocation on the audio
 // thread. Cached once in the constructor, audio thread only loads.
 std::atomic<float>*pRate=nullptr,*pRepeats=nullptr,*pMix=nullptr,
  *pLength=nullptr,*pDecay=nullptr,*pOutput=nullptr,*pPreset=nullptr,
  *pAb=nullptr;
 std::atomic<float> inputLevel{0},outputLevel{0},learnProgress{0};
 std::atomic<bool> learned{false},learning{false},memoryDirty{false};
 std::atomic<int> markCount{0},gridCount{0},suggestedMove{0},selectedMove{-1},genre{0},teachStep{0},learnCount{0},language{-1};
 void startLearn(); void lockLearn(); void addMark(int move); void addMarkAt(double pos,int move);
 void markGridIndex(int idx,int move); void undoLast(); void redoLast(); void removeLastWatery(); void zeroAll(); void advanceTeach();
 void selectMove(int move,bool chosen=true);
 // CC captions only: words roll through the black screen on play.
 // Embedded whisper.cpp base.en-q5_1 reads the LEARN pass, word
 // timestamps become the grid. No typing, ever. No bars in screen.
 struct HeardWord{juce::String text; double start=0,end=0;};
 std::vector<HeardWord> heardWords() const;
 void setHeardWords(std::vector<HeardWord>); // state restore / tests
 std::atomic<int> wordStatus{0}; // 0 idle 1 reading 2 words ready 3 not read
 std::atomic<bool> hasWords{false}; // audio-thread check, no vector copy
 void maybeChunkTranscribe();
 void eraseMarkAt(double pos); // right-click a painted word: paint off
 double playPosition() const { return lastPos.load(); }
 void saveMemory(); void loadMemory();
 juce::String teachText() const;
 std::array<Mark,256> marks{};
 std::array<std::atomic<double>,2048> grid{};
private:
 mutable juce::CriticalSection wordsLock; std::vector<HeardWord> words;
 std::vector<float> learnAudio; std::atomic<int> learnAudioCount{0};
 double learnStartPos=0.0, learnPhase=0.0;
 std::atomic<bool> transcribing{false};
 // Detached whisper job: owns its PCM snapshot + result, never touches
 // this processor. SR change / plugin removal cancels + orphans it
 // instead of join()ing (which hung the host for the whole read).
 struct TranscribeJob{std::atomic<bool> done{false},cancelled{false};
  bool ok=false,append=false; int gen=0; std::vector<HeardWord> clean;};
 std::shared_ptr<TranscribeJob> pendingJob;
 void launchTranscribe(int fromSample,bool append);
 void cancelTranscribe();
public: void pollTranscribe(); // editor timer / heardWords: apply result
private:
 std::atomic<int> chunkDone{0};
 std::atomic<int> learnGeneration{0}; // invalidates stale transcription
 // Audio thread never locks, allocates, does file I/O or spawns a
 // thread: it only raises these flags. pollTranscribe() (editor
 // timer / heardWords, message thread) does the real work.
 std::atomic<bool> pendingWordsClear{false},pendingTranscribe{false};
 std::atomic<int> pendingFrom{0},pendingGen{0};
 std::atomic<bool> pendingAppend{false};
 // Precomputed in prepareToPlay, never per sample: one-pole
 // coefficients, gain smoothing, Hann window table.
 float coefSolo=0.f,coefHp300=0.f,coefLp3400=0.f,coefHp500=0.f,
  coefLp5200=0.f,gainSmoothA=0.f;
 std::array<float,1025> hannTable{};
 // Table is a full Hann cycle; hann01 is its rising half (envelope),
 // grain windows index the full cycle directly (ph*1024/G).
 float hann01(float x) const{
  return hannTable[size_t(juce::jlimit(0.f,1.f,x)*512.f)];}
 static juce::AudioProcessorValueTreeState::ParameterLayout layout();
 bool memoryEnabled=true;
 double sr=44100.0;
 std::atomic<double> lastPos{-1.0},playClock{0.0};
 bool wasPlaying=false;
 std::atomic<bool> learnArmed{false},moveChosen{false},stopFx{false},pendingGridClear{false},learnCounted{false};
 std::atomic<float> env{0.f},prevEnv{0.f};
 std::atomic<double> lastOnset{-1.0};
 float learnPeak=0.f;
 std::array<std::atomic<int>,3> genreVotes{{0,0,0}};
 std::vector<float> sliceL,sliceR;
 int fxLeft=0,fxType=-1,fxPos=0,fxLen=0,fxRep=0,fxReps=1,fxCapture=0,fxDelay=0;
 float smoothedGain=1.f; // output automation smoothing, A stays exact
 bool riserDone=false,fxRiser=false;
 float fxMix=0.65f,fxDecay=0.85f,fxGain=1.f,phase=0.f;
 int fxPlayPos=0,fxPlayTotal=0; // global playback clock, never resets per pass
 float lpL=0.f,lpR=0.f,lpMid=0.f; // per-instance filters, reset on fire
 float hpL=0.f,hpR=0.f,bpL=0.f,bpR=0.f,resL=0.f,resR=0.f,autoRatio=1.f;
 float fxRatio=1.f; int fxDetect=0; // granular pitch ratio / clock
 // DrawSwell targets wired on his face: host-tempo division slice
 // (RATE 1/32..1/2), reverse-reverb combs, undo/redo paint history.
 double hostBpm=0.0; int fxSliceLen=0,pendingSliceLen=0;
 std::array<std::vector<float>,4> revBuf; std::array<int,4> revIdx{{0,0,0,0}};
 std::array<float,4> revLp{{0.f,0.f,0.f,0.f}};
 struct MarkData{double pos;int move;float mix;int repeats;
  float lengthMs,decay,rate;int preset;};
 std::vector<std::vector<MarkData>> undoStack,redoStack;
 std::vector<MarkData> snapshotMarks() const;
 void restoreMarks(const std::vector<MarkData>&);
 void pushHistory(); // before paint/replace/erase: undo restores, redo reapplies
 // Control-rate (every 32 samples) transcendentals + chop caches +
 // incremental AUTO pitch detection: no per-sample pow/sin/cos/exp
 // and no one-sample YIN spike that can blow a small-block deadline.
 double ctrlRatio=1.0; float ctrlGrowl=1.f,ctrlBreath=1.f,ctrlWow=0.f;
 int chopCacheIdx=-1,ratCacheIdx=-1,ratCacheLen=0; float chopCacheGain=1.f;
 bool autoDetecting=false; int autoLag=0,autoStart=0,autoBestLag=0,autoCnt=0;
 double autoBest=1e30,autoRunMean=0.0;
 double fxMarkPos=-1.0;
 // A mark crossed while the previous word is still being captured is
 // queued here and fired as soon as that capture ends, never dropped.
 bool pendingValid=false; double pendingPos=-1.0; int pendingMove=0,pendingRepeats=4,pendingPreset=0;
 float pendingMix=0.65f,pendingLengthMs=250.f,pendingDecay=0.85f,pendingRate=0.5f;
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SlicerProcessor)};
// DO NOT TOUCH
