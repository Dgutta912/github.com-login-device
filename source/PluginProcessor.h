// Connect functions only.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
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
 juce::AudioProcessorEditor* createEditor() override; bool hasEditor() const override{return true;}
 const juce::String getName() const override{return "GUTTA SLICER";}
 bool acceptsMidi() const override{return false;} bool producesMidi() const override{return false;}
 double getTailLengthSeconds() const override{return 4.0;}
 int getNumPrograms() override{return 4;}
 int getCurrentProgram() override;
 void setCurrentProgram(int) override;
 const juce::String getProgramName(int) override;
 void changeProgramName(int,const juce::String&) override{}
 void getStateInformation(juce::MemoryBlock&) override; void setStateInformation(const void*,int) override;
 juce::AudioProcessorValueTreeState apvts;
 std::atomic<float> inputLevel{0},outputLevel{0},learnProgress{0};
 std::atomic<bool> learned{false},learning{false},memoryDirty{false};
 std::atomic<int> markCount{0},gridCount{0},suggestedMove{0},selectedMove{0},genre{0},teachStep{0},learnCount{0},language{-1};
 void startLearn(); void lockLearn(); void addMark(int move); void addMarkAt(double pos,int move);
 void markGridIndex(int idx,int move); void undoLast(); void removeLastWatery(); void zeroAll(); void advanceTeach();
 void selectMove(int move,bool chosen=true);
 // CC captions only: words pop up automatically in the black screen.
 // Embedded whisper.cpp base.en-q5_1 reads the LEARN pass, word
 // timestamps become the grid. No typing, ever. No bars in screen.
 struct HeardWord{juce::String text; double start=0,end=0;};
 std::vector<HeardWord> heardWords() const;
 void setHeardWords(std::vector<HeardWord>); // state restore / tests
 std::atomic<int> wordStatus{0}; // 0 idle 1 reading 2 words ready 3 not read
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
 std::thread transcribeThread; std::atomic<bool> transcribing{false};
 void transcribeLearnPass(int fromSample=0,bool append=false);
 std::atomic<int> chunkDone{0};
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
 int fxLeft=0,fxType=-1,fxPos=0,fxLen=0,fxRep=0,fxReps=1,fxCapture=0;
 bool riserDone=false,fxRiser=false;
 float fxMix=0.65f,fxDecay=0.85f,fxGain=1.f,phase=0.f;
 int fxPlayPos=0,fxPlayTotal=0; // global playback clock, never resets per pass
 float lpL=0.f,lpR=0.f,lpMid=0.f; // per-instance filters, reset on fire
 float hpL=0.f,hpR=0.f,bpL=0.f,bpR=0.f,resL=0.f,resR=0.f,autoRatio=1.f;
 float fxRatio=1.f; int fxDetect=0; // granular pitch ratio / clock
 double fxMarkPos=-1.0;
 // A mark crossed while the previous word is still being captured is
 // queued here and fired as soon as that capture ends, never dropped.
 bool pendingValid=false; double pendingPos=-1.0; int pendingMove=0,pendingRepeats=4,pendingPreset=0;
 float pendingMix=0.65f,pendingLengthMs=250.f,pendingDecay=0.85f,pendingRate=0.5f;
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SlicerProcessor)};
