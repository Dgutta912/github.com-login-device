#include "Source/PluginProcessor.h"
#include <cmath>
#include <cstdio>
static int fails=0;
#define CHECK(c,m) do{ printf("%s %s\n",(c)?"PASS":"FAIL",m); if(!(c)) ++fails; }while(0)
static float rms(juce::AudioBuffer<float>&b){double s=0;for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i)s+=b.getSample(c,i)*b.getSample(c,i);return (float)std::sqrt(s/(b.getNumChannels()*b.getNumSamples()));}
static float peak(juce::AudioBuffer<float>&b){float p=0;for(int c=0;c<b.getNumChannels();++c)p=juce::jmax(p,b.getMagnitude(c,0,b.getNumSamples()));return p;}
static void setP(GuttaPressureCookerProcessor&p,const char*id,float v){auto*par=p.apvts.getParameter(id);par->setValueNotifyingHost(par->convertTo0to1(v));}
static float getP(GuttaPressureCookerProcessor&p,const char*id){return p.apvts.getRawParameterValue(id)->load();}
// dynamic programme: loud bursts + quiet parts, like a vocal/beat
static void fillDyn(juce::AudioBuffer<float>&b,int start,double sr,float f=220){
 for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i){int n=start+i;
  float env=( (n/11025)%2==0)?0.85f:0.18f;
  b.setSample(c,i,env*(0.7f*std::sin(2*3.14159265*f*n/sr)+0.3f*std::sin(2*3.14159265*f*2.7*n/sr)));}}
static float run(GuttaPressureCookerProcessor&p,int blocks,float f=220){
 juce::MidiBuffer midi; double s=0; long cnt=0;
 for(int blk=0;blk<blocks;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100,f);p.processBlock(x,midi);
  if(blk>blocks/2){float r=rms(x);s+=r*r;cnt++;}}
 return (float)std::sqrt(s/juce::jmax(1L,cnt));}
static void base(GuttaPressureCookerProcessor&p){
 p.setPlayConfigDetails(2,2,44100,512);p.prepareToPlay(44100,512);
 setP(p,"ab",1);setP(p,"gainmatch",0);setP(p,"delta",0);
 setP(p,"input",0);setP(p,"threshold",-18);setP(p,"ratio",3);setP(p,"attack",10);
 setP(p,"release",120);setP(p,"knee",12);setP(p,"makeup",0);setP(p,"mix",100);setP(p,"taste",0);}
int main(int argc,char**argv){
 juce::ScopedJuceInitialiser_GUI init; juce::MidiBuffer midi;
 // fresh state: A original, LEARN red/idle, gain match on
 { GuttaPressureCookerProcessor p; base(p); setP(p,"ab",0);
   CHECK(p.learnState.load()==0,"fresh LEARN idle (red)");
   CHECK(std::abs(getP(p,"taste"))<0.001f,"TASTE starts at zero");
   juce::AudioBuffer<float> b(2,512);fillDyn(b,0,44100);auto orig=b;p.processBlock(b,midi);
   CHECK(b.getSample(0,100)==orig.getSample(0,100),"A original untouched"); }
 // every knob direction
 { GuttaPressureCookerProcessor p; base(p); float r0=run(p,120);
   base(p); setP(p,"input",6); float r=run(p,120); char m[96];snprintf(m,96,"INPUT up louder %.3f->%.3f",r0,r);CHECK(r>r0*1.2f,m);
   base(p); setP(p,"threshold",-36); r=run(p,120); snprintf(m,96,"THRESHOLD down squeezes more %.3f->%.3f",r0,r);CHECK(r<r0*0.92f,m);
   base(p); setP(p,"ratio",12); r=run(p,120); snprintf(m,96,"RATIO up squeezes harder %.3f->%.3f",r0,r);CHECK(r<r0*0.95f,m);
   base(p); setP(p,"makeup",6); r=run(p,120); snprintf(m,96,"MAKEUP up brings back %.3f->%.3f",r0,r);CHECK(r>r0*1.25f,m);
   base(p); setP(p,"mix",0); r=run(p,120); snprintf(m,96,"MIX 0 = dry trimmed %.3f->%.3f",r0,r);CHECK(r>r0*1.05f,m);
   // attack: fast catches burst peak lower than slow
   auto burstPeak=[&](float atk){base(p);setP(p,"attack",atk);setP(p,"threshold",-24);setP(p,"ratio",8);
     juce::AudioBuffer<float> x(2,4096);fillDyn(x,0,44100);p.processBlock(x,midi);return peak(x);};
   float fast=burstPeak(0.1f),slow=burstPeak(100.0f);
   snprintf(m,96,"ATTACK fast catches peak %.3f < slow %.3f",fast,slow);CHECK(fast<slow,m);
   // release: fast recovers GR quicker after burst ends
   auto grAfter=[&](float rel){base(p);setP(p,"release",rel);setP(p,"threshold",-24);setP(p,"ratio",8);
     for(int blk=0;blk<40;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,0,44100);p.processBlock(x,midi);}
     for(int blk=0;blk<20;++blk){juce::AudioBuffer<float> x(2,512);x.clear();p.processBlock(x,midi);}
     return p.grDb.load();};
   float grFast=grAfter(10.0f),grSlow=grAfter(1000.0f);
   snprintf(m,96,"RELEASE fast lets go %.2f > slow %.2f",grFast,grSlow);CHECK(grFast>grSlow+0.5f,m);
   // knee: hard squeezes a just-over signal more than soft
   auto kneeRms=[&](float kn){base(p);setP(p,"knee",kn);setP(p,"threshold",-12);setP(p,"ratio",6);return run(p,120);};
   float hard=kneeRms(0.0f),soft=kneeRms(24.0f);
   snprintf(m,96,"KNEE hard %.3f vs soft %.3f differ",hard,soft);CHECK(std::abs(hard-soft)>0.003f,m);
 }
 // LEARN dynamic on vocal-ish programme
 GuttaPressureCookerProcessor p; base(p); setP(p,"ab",0); setP(p,"gainmatch",1); setP(p,"taste",5); setP(p,"learn",1);
 for(int blk=0;blk<320;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100,220);p.processBlock(x,midi);}
 CHECK(p.learnState.load()==2,"LEARN learned + holds (green)");
 CHECK(getP(p,"ab")>0.5f,"after LEARN on B cooked");
 CHECK(std::abs(getP(p,"taste")-5.0f)<0.01f,"LEARN does not touch TASTE");
 printf("learned: in %.1f thr %.1f ratio %.1f atk %.0f rel %.0f knee %.0f makeup %.1f mix %.0f src %s\n",
   getP(p,"input"),getP(p,"threshold"),getP(p,"ratio"),getP(p,"attack"),getP(p,"release"),
   getP(p,"knee"),getP(p,"makeup"),getP(p,"mix"),
   GuttaPressureCookerProcessor::presetName(p.detectedSource.load()));
 printf("teacher: %s\n",p.teacherLine().toRawUTF8());
 CHECK(p.teacherLine().contains("RULES:"),"teacher teaches rules");
 CHECK(p.teacherLine().contains("gain-match"),"rule: gain-match A/B");
 CHECK(p.teacherLine().contains("overcooked"),"rule: overcooked warning");
 CHECK(p.teacherLine().contains("Double-click"),"double-click takeover taught");
 // truthful numbers
 { juce::String thrTxt="THRESHOLD "+juce::String(getP(p,"threshold"),0);
   CHECK(p.teacherLine().contains(thrTxt),"teacher numbers match knobs"); }
 // gain match: B loudness close to A loudness
 { GuttaPressureCookerProcessor a; base(a); setP(a,"ab",0); float ra=run(a,300);
   GuttaPressureCookerProcessor b; base(b); setP(b,"gainmatch",1); setP(b,"makeup",8); setP(b,"threshold",-24);
   float rb=run(b,300); char m[96];
   snprintf(m,96,"GAIN MATCH B %.3f near A %.3f",rb,ra);
   CHECK(std::abs(20*std::log10(rb/ra))<2.5f,m); }
 // delta: hear only squeeze, quieter than full, not silent
 { GuttaPressureCookerProcessor d; base(d); float full=run(d,120);
   base(d); setP(d,"delta",1); float del=run(d,120); char m[96];
   snprintf(m,96,"DELTA squeeze-only %.3f (full %.3f)",del,full);
   CHECK(del>0.005f&&del<0.31f,m); }
 // TASTE seasons the sound
 { GuttaPressureCookerProcessor t; base(t); float clean=run(t,120);
   base(t); setP(t,"taste",10); float seasoned=run(t,120); char m[96];
   snprintf(m,96,"TASTE seasons %.3f -> %.3f",clean,seasoned);
   CHECK(std::abs(seasoned-clean)>0.01f,m); }
 // presets all apply
 for(int pi=1;pi<=4;++pi){GuttaPressureCookerProcessor g;base(g);g.applyPreset(pi);
   char m[80];snprintf(m,80,"PRESET %s set",GuttaPressureCookerProcessor::presetName(pi));
   CHECK((int)getP(g,"preset")==pi,m);}
 // source ears: bass-heavy programme calls BASS
 { GuttaPressureCookerProcessor g; base(g); setP(g,"learn",1);
   for(int blk=0;blk<320;++blk){juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;
       x.setSample(c,i,0.8f*std::sin(2*3.14159*55*n/44100));}
     g.processBlock(x,midi);}
   char m[96];snprintf(m,96,"smart ears bass -> %s",GuttaPressureCookerProcessor::presetName(g.detectedSource.load()));
   CHECK(g.detectedSource.load()==3,m); }
 // state restore holds
 { juce::MemoryBlock mb;p.getStateInformation(mb);float thr=getP(p,"threshold");
   GuttaPressureCookerProcessor p2;p2.setStateInformation(mb.getData(),(int)mb.getSize());
   CHECK(std::abs(getP(p2,"threshold")-thr)<0.01f,"restore holds learned numbers");
   CHECK(p2.learnState.load()==2,"restore holds LEARNED"); }
 // soak + ceiling -1, hot everything
 { GuttaPressureCookerProcessor g; base(g); setP(g,"input",12);setP(g,"makeup",18);
   setP(g,"threshold",-40);setP(g,"ratio",20); float pk=0; bool finite=true;
   for(int blk=0;blk<500;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100,90+blk%4000);
     g.processBlock(x,midi); pk=juce::jmax(pk,peak(x));
     for(int c=0;c<2;++c)for(int i=0;i<512;++i)finite&=std::isfinite(x.getSample(c,i));}
   char m[80];snprintf(m,80,"soak finite, ceiling -1 peak %.3f",pk);
   CHECK(finite&&pk<=0.892f,m); }
 // editor
 std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
 CHECK(ed&&ed->getWidth()==840&&ed->getHeight()==525,"editor 840x525 v7 right-sized");
 if(argc>1){ std::unique_ptr<juce::AudioProcessorEditor> e2(p.createEditor());
   e2->setBounds(0,0,840,525);
   // feed a little so meters/gauge live in the render
   for(int blk=0;blk<60;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100);p.processBlock(x,midi);}
   auto img=e2->createComponentSnapshot(e2->getLocalBounds(),true,2.0f);
   juce::File f(argv[1]); f.deleteFile();
   juce::FileOutputStream os(f); juce::PNGImageFormat png; png.writeImageToStream(img,os);
   printf("rendered %s\n",argv[1]); }
 printf(fails?"HARNESS FAIL %d\n":"HARNESS ALL PASS\n",fails);
 return fails?1:0;
}
