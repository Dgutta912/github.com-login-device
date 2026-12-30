// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Connect functions only. Pictured pixels only.
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <array>
#include "BlueprintV35.h"
class MasterAIProcessor : public juce::AudioProcessor {
public:
 MasterAIProcessor();
 ~MasterAIProcessor() override = default;
 void prepareToPlay(double,int) override;
 void releaseResources() override {}
 bool isBusesLayoutSupported(const BusesLayout&) const override;
 using juce::AudioProcessor::processBlock;
 void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
 juce::AudioProcessorEditor* createEditor() override;
 bool hasEditor() const override { return true; }
 const juce::String getName() const override { return "MASTER AI"; }
 bool acceptsMidi() const override { return false; }
 bool producesMidi() const override { return false; }
 bool isMidiEffect() const override { return false; }
 double getTailLengthSeconds() const override { return 1.0; }
 int getNumPrograms() override { return 1; }
 int getCurrentProgram() override { return 0; }
 void setCurrentProgram(int) override {}
 const juce::String getProgramName(int) override { return {}; }
 void changeProgramName(int,const juce::String&) override {}
 void getStateInformation(juce::MemoryBlock&) override;
 void setStateInformation(const void*,int) override;
 juce::AudioProcessorValueTreeState apvts;
 // Rule-based analysis metrics (not a neural model). Pictured defaults:
 // 33079 plate: Phase +0.86, -14 LUFS, Transient 64% readout.
 std::atomic<float> learned{bp::kLearnedStart}, crestDb{bp::kCrestDb},
   correlation{bp::kCorrelation}, transientPct{64.f}, compGrDb{0.f}, limGrDb{0.f}, transLevel{0.f},
   inPeak{0.f}, outPeak{0.f}, loudnessDb{bp::kLufsTarget}, autoTrimDb{0.f};
 static juce::AudioProcessorValueTreeState::ParameterLayout layout();
private:
 float p(const char* id) const { return apvts.getRawParameterValue(id)->load(); }
 struct Biquad{ float b0=1,b1=0,b2=0,a1=0,a2=0,x1=0,x2=0,y1=0,y2=0;
   float tick(float x){ float y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2; x2=x1;x1=x;y2=y1;y1=y; return y; }
   void reset(){x1=x2=y1=y2=0;} };
 void setHP(Biquad&,float freq,float q=0.707f);
 void setLP(Biquad&,float freq,float q=0.707f);
 void setBP(Biquad&,float freq,float q);
 void setPeak(Biquad&,float freq,float q,float gainDb);
 void setLowShelf(Biquad&,float freq,float gainDb);
 double sr=44100; float compEnv=0, limEnv=1, grAvg=0;
 std::array<Biquad,2> hp,lp,bass,mid,airLP,sideLP,tapeLP;
 Biquad sideHP;
 std::array<std::array<Biquad,3>,2> resCut, specTrim;
 std::array<Biquad,3> resDet;
 Biquad anaLow, anaMid;
 float learnSamples=0, learnSumSq=0, learnPeak=0, corrNum=0, corrL=0, corrR=0;
 float bandE[3]={0,0,0}, resE[3]={0,0,0}, broadE=0, loudMs=0, trimDb=0;
 float specDb[3]={0,0,0}, resDb[3]={0,0,0};
 float transFast=0, transSlow=0, inRmsMs=0, outRmsMs=0, abTrimDb=0;
 int coeffCounter=0;
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterAIProcessor)
};
// DO NOT TOUCH
