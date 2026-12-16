#include "precisecut/Source/PluginProcessor.h"
#include <cmath>
#include <cstdio>
static int fails=0;
#define CHECK(c,m) do{ printf("%s %s\n",(c)?"PASS":"FAIL",m); if(!(c)) ++fails; }while(0)
static float rms(juce::AudioBuffer<float>&b){double s=0;for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i)s+=b.getSample(c,i)*b.getSample(c,i);return (float)std::sqrt(s/(b.getNumChannels()*b.getNumSamples()));}
static void fill(juce::AudioBuffer<float>&b,float f,float a,double sr){for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i)b.setSample(c,i,a*std::sin(2*3.14159265*f*i/sr));}
static void setP(GuttaPreciseCutProcessor&p,const char*id,float v){auto*par=p.apvts.getParameter(id);par->setValueNotifyingHost(par->convertTo0to1(v));}
int main(){
 juce::ScopedJuceInitialiser_GUI init;
 GuttaPreciseCutProcessor p; p.setPlayConfigDetails(2,2,44100,512); p.prepareToPlay(44100,512);
 juce::MidiBuffer midi;
 // A untouched
 setP(p,"ab",0); juce::AudioBuffer<float> b(2,512); fill(b,300,0.5,44100); auto orig=b; p.processBlock(b,midi);
 CHECK(b.getSample(0,100)==orig.getSample(0,100),"A original untouched");
 setP(p,"ab",1);
 // every fader direction: mud cut reduces 300Hz, air boost raises 12k
 for(int band=0;band<7;++band){ for(int k=0;k<7;++k) setP(p,GuttaPreciseCutProcessor::bandId(k),0); setP(p,"breathe",0); setP(p,"output",0);
   float f=GuttaPreciseCutProcessor::bandFreq(band);
   juce::AudioBuffer<float> x(2,4096); fill(x,f,0.4,44100); p.prepareToPlay(44100,4096); p.processBlock(x,midi); float base=rms(x);
   setP(p,GuttaPreciseCutProcessor::bandId(band), band<3?-6.0f:6.0f);
   juce::AudioBuffer<float> y(2,4096); fill(y,f,0.4,44100); p.prepareToPlay(44100,4096); p.processBlock(y,midi); float moved=rms(y);
   char msg[80]; snprintf(msg,80,"%s fader %s (%.3f->%.3f)",GuttaPreciseCutProcessor::bandName(band),band<3?"cuts":"boosts",base,moved);
   CHECK(band<3? moved<base*0.85f : moved>base*1.15f,msg); }
 // LEARN muddy beat: heavy 300 + some 90/3000
 p.applyPreset(0); setP(p,"learn",1);
 for(int blk=0;blk<300;++blk){ juce::AudioBuffer<float> x(2,512);
   for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;x.setSample(c,i,0.6f*std::sin(2*3.14159*300*n/44100)+0.2f*std::sin(2*3.14159*90*n/44100)+0.15f*std::sin(2*3.14159*3000*n/44100));}
   p.processBlock(x,midi); }
 CHECK(p.learnState.load()==2,"LEARN learned + holds");
 CHECK(p.apvts.getRawParameterValue("mud")->load()<-1.0f,"LEARN cuts mud first");
 printf("teacher: %s\n",p.teacherLine().toRawUTF8());
 CHECK(p.teacherLine().contains("CUT FIRST"),"teacher tells moves, no pro standards");
 // state restore holds
 juce::MemoryBlock mb; p.getStateInformation(mb); float mud=p.apvts.getRawParameterValue("mud")->load();
 GuttaPreciseCutProcessor p2; p2.setStateInformation(mb.getData(),(int)mb.getSize());
 CHECK(std::abs(p2.apvts.getRawParameterValue("mud")->load()-mud)<0.01f,"restore holds learned numbers");
 CHECK(p2.learnState.load()==2,"restore holds LEARNED");
 // soak + ceiling
 setP(p,"output",6); float peak=0; bool finite=true;
 for(int blk=0;blk<500;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,90+blk%5000,0.9,44100); p.processBlock(x,midi);
   for(int c=0;c<2;++c)for(int i=0;i<512;++i){float v=x.getSample(c,i); finite&=std::isfinite(v); peak=std::max(peak,std::abs(v));} }
 CHECK(finite&&peak<=0.892f,"soak finite, ceiling -1 holds");
 // editor render size
 std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
 CHECK(ed&&ed->getWidth()==960&&ed->getHeight()==600,"editor 960x600 right-sized");
 printf(fails?"HARNESS FAIL %d\n":"HARNESS ALL PASS\n",fails);
 return fails?1:0;
}
