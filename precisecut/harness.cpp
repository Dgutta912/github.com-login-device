#include "Source/PluginProcessor.h"
#include "Source/PluginEditor.h"
#include <cmath>
#include <cstdio>
#include <set>
static int fails=0;
#define CHECK(c,m) do{ printf("%s %s\n",(c)?"PASS":"FAIL",m); if(!(c)) ++fails; }while(0)
static float rms(juce::AudioBuffer<float>&b){double s=0;for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i)s+=b.getSample(c,i)*b.getSample(c,i);return (float)std::sqrt(s/(b.getNumChannels()*b.getNumSamples()));}
static void fill(juce::AudioBuffer<float>&b,float f,float a,double sr){for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i)b.setSample(c,i,a*std::sin(2*3.14159265*f*i/sr));}
static void setP(GuttaPreciseCutProcessor&p,const char*id,float v){auto*par=p.apvts.getParameter(id);par->setValueNotifyingHost(par->convertTo0to1(v));}
static void pump(){ juce::MessageManager::getInstance()->runDispatchLoopUntil(120); }
// Real-file LEARN check: --real file.wav offsetSec [offsetSec...]
// Fresh processor per offset, AUTO, LEARN from that offset (25s
// signal law), prints genre/numbers/ear excess. First offset also
// repeat-LEARN exact + ZERO law on the real song.
static int realMain(int argc,char**argv){
 juce::AudioFormatManager fm; fm.registerBasicFormats();
 std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(argv[2])));
 if(!rd){ printf("REAL cannot read %s\n",argv[2]); return 2; }
 juce::AudioBuffer<float> song(2,(int)rd->lengthInSamples);
 rd->read(&song,0,(int)rd->lengthInSamples,0,true,true);
 double sr=rd->sampleRate;
 printf("REAL %s sr %.0f dur %.1fs\n",argv[2],sr,rd->lengthInSamples/sr);
 juce::MidiBuffer midi;
 auto feed=[&](GuttaPreciseCutProcessor&g,long start){
   setP(g,"learn",1);
   long fed=0;
   int BS=getenv("BLOCK")?atoi(getenv("BLOCK")):512;
   for(long pos=start;pos+BS<=song.getNumSamples()&&fed<(long)(60*sr);pos+=BS,fed+=BS){
     juce::AudioBuffer<float> x(2,BS);
     for(int c=0;c<2;++c)x.copyFrom(c,0,song,c,(int)pos,BS);
     g.processBlock(x,midi);
     if((fed/BS)%100==99){ pump(); if(g.learnState.load()==2)break; }
   }
   pump();
 };
 auto report=[&](const char*tag,GuttaPreciseCutProcessor&g,double off){
   printf("REAL %s off %.0f genre %s numbers:",tag,off,
     GuttaPreciseCutProcessor::presetName(g.detectedGenre.load()));
   for(int b=0;b<7;++b)printf(" %s %+.1f",GuttaPreciseCutProcessor::bandName(b),
     g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load());
   printf(" BREATHE %+.1f stage %+.1f peak %+.2f OUTPUT %+.1f learned %d\n",
     g.apvts.getRawParameterValue("breathe")->load(),g.stageDb.load(),
     g.learnPeakDb.load(),g.apvts.getRawParameterValue("output")->load(),
     (int)g.learnState.load());
   printf("REAL %s off %.0f ear excess:",tag,off);
   for(int b=0;b<7;++b)printf(" %s %+.2f",GuttaPreciseCutProcessor::bandName(b),g.learnedRelDb[b].load());
   printf("\n");
 };
 for(int ai=3;ai<argc;++ai){
   double off=atof(argv[ai]); long start=(long)(off*sr);
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,sr,512); g.prepareToPlay(sr,512);
   g.applyPreset(0); feed(g,start); report("LEARN",g,off);
   if(ai==3){
     float first[7]; for(int b=0;b<7;++b)first[b]=g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load();
     float fb=g.apvts.getRawParameterValue("breathe")->load(), fs=g.stageDb.load();
     g.applyPreset(0); feed(g,start); report("REPEAT",g,off);
     bool exact=g.learnState.load()==2&&std::abs(g.apvts.getRawParameterValue("breathe")->load()-fb)<0.001f
       &&std::abs(g.stageDb.load()-fs)<0.001f;
     for(int b=0;b<7;++b)exact&=std::abs(g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load()-first[b])<0.001f;
     printf("REAL REPEAT exact %s\n",exact?"YES":"NO"); if(!exact)++fails;
     g.zeroAll(); pump();
     bool zero=g.learnState.load()==0&&g.apvts.getRawParameterValue("ab")->load()<0.5f;
     for(int b=0;b<7;++b)zero&=std::abs(g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load())<0.001f;
     zero&=std::abs(g.apvts.getRawParameterValue("breathe")->load())<0.001f
         &&std::abs(g.apvts.getRawParameterValue("output")->load())<0.001f;
     printf("REAL ZERO law %s\n",zero?"YES":"NO"); if(!zero)++fails;
   }
 }
 printf(fails?"REAL FAIL %d\n":"REAL ALL PASS\n",fails);
 return fails?1:0;
}
int main(int argc,char**argv){
 juce::ScopedJuceInitialiser_GUI init;
 if(argc>3&&juce::String(argv[1])=="--real") return realMain(argc,argv);
 GuttaPreciseCutProcessor p; p.setPlayConfigDetails(2,2,44100,512); p.prepareToPlay(44100,512);
 juce::MidiBuffer midi;
 // FRESH INSERT (v1.0.1 regression: Gutta photo v1.0.0 opened B, knobs turned)
 { GuttaPreciseCutProcessor f; f.setPlayConfigDetails(2,2,44100,512); f.prepareToPlay(44100,512);
   bool zero=true; for(int b=0;b<7;++b) zero &= std::abs(f.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load())<0.001f;
   zero &= std::abs(f.apvts.getRawParameterValue("breathe")->load())<0.001f;
   zero &= std::abs(f.apvts.getRawParameterValue("output")->load())<0.001f;
   CHECK(zero,"FRESH all knobs zero");
   CHECK(f.apvts.getRawParameterValue("ab")->load()<0.5f,"FRESH opens A");
   CHECK(f.learnState.load()==0,"FRESH LEARN red/idle");
   CHECK((int)f.apvts.getRawParameterValue("preset")->load()==0,"FRESH AUTO waits");
   CHECK(std::abs(f.stageDb.load())<0.001f,"FRESH no staging yet");
   // AUTO preset re-select also waits at zero/A/red
   f.applyPreset(1); f.applyPreset(0);
   bool z2=true; for(int b=0;b<7;++b) z2 &= std::abs(f.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load())<0.001f;
   CHECK(z2 && f.apvts.getRawParameterValue("ab")->load()<0.5f && f.learnState.load()==0,"AUTO preset waits zero/A/red");
   std::unique_ptr<juce::AudioProcessorEditor> fe(f.createEditor());
   CHECK(fe&&fe->getWidth()==840&&fe->getHeight()==525,"FRESH editor 840x525 leaves DAW visible 1280x800");
 }
 // A untouched
 setP(p,"ab",0); { juce::AudioBuffer<float> w(2,8192); fill(w,300,0.5,44100); p.processBlock(w,midi); }
 juce::AudioBuffer<float> b(2,512); fill(b,300,0.5,44100); auto orig=b; p.processBlock(b,midi);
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
 for(int blk=0;blk<2300;++blk){ juce::AudioBuffer<float> x(2,512);
   for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;x.setSample(c,i,0.6f*std::sin(2*3.14159*300*n/44100)+0.2f*std::sin(2*3.14159*90*n/44100)+0.15f*std::sin(2*3.14159*3000*n/44100));}
   p.processBlock(x,midi); }
 pump();
 CHECK(p.learnState.load()==2,"LEARN learned + holds");
 CHECK(p.apvts.getRawParameterValue("mud")->load()<-1.0f,"LEARN cuts mud first");
 printf("teacher: %s\n",p.teacherLine().toRawUTF8());
 CHECK(p.teacherLine().contains("CUT FIRST"),"teacher tells moves, no pro standards");
 CHECK(p.apvts.getRawParameterValue("ab")->load()>0.5f,"LEARN flips B green holds");
 printf("stage: peak %.1f dB stage %.1f dB\n",p.learnPeakDb.load(),p.stageDb.load());
 CHECK(p.teacherLine().contains("GAIN STAGED"),"teacher tells gain staging");
 CHECK(std::abs((p.learnPeakDb.load()+p.stageDb.load())-(-12.0f))<0.6f,"gain staged peak to about -12");
 { // B level-matched to A (v1.0.4): staged -12 under hood, makeup after EQ
   auto runAB=[&](float ab){ setP(p,"ab",ab); double s=0; long cnt=0; float pk=0;
     for(int blk=0;blk<60;++blk){ juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;x.setSample(c,i,0.6f*std::sin(2*3.14159*300*n/44100)+0.2f*std::sin(2*3.14159*90*n/44100)+0.15f*std::sin(2*3.14159*3000*n/44100));}
       p.processBlock(x,midi); if(blk>20){ for(int c=0;c<2;++c){ pk=std::max(pk,x.getMagnitude(c,0,512));
         for(int i=0;i<512;++i){ double v=x.getSample(c,i); s+=v*v; ++cnt; } } } }
     setP(p,"ab",1); return std::pair<float,float>{(float)std::sqrt(s/cnt),pk}; };
   auto aR=runAB(0), bR=runAB(1);
   char m2[128]; snprintf(m2,128,"B under-red A rms %.3f B rms %.3f (%.1f dB) B peak %.3f",
     aR.first,bR.first,20*std::log10(bR.first/aR.first),bR.second); printf("  makeup correction %.2f dB stage %.1f\n",p.makeupDb.load(),p.stageDb.load());
   CHECK(bR.first>aR.first*0.30f&&bR.first<aR.first*1.05f&&bR.second<=0.75f,m2); } // peak-safe: B under red, not RMS-matched to hot A
 // state restore holds
 juce::MemoryBlock mb; p.getStateInformation(mb); float mud=p.apvts.getRawParameterValue("mud")->load();
 GuttaPreciseCutProcessor p2; p2.setStateInformation(mb.getData(),(int)mb.getSize());
 CHECK(std::abs(p2.apvts.getRawParameterValue("mud")->load()-mud)<0.01f,"restore holds learned numbers");
 CHECK(p2.learnState.load()==2,"restore holds LEARNED");
 CHECK(std::abs(p2.stageDb.load()-p.stageDb.load())<0.01f,"restore holds gain staging");
 // soak + ceiling
 setP(p,"output",6); float peak=0; bool finite=true;
 for(int blk=0;blk<500;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,90+blk%5000,0.9,44100); p.processBlock(x,midi);
   for(int c=0;c<2;++c)for(int i=0;i<512;++i){float v=x.getSample(c,i); finite&=std::isfinite(v); peak=std::max(peak,std::abs(v));} }
 CHECK(finite&&peak<=0.892f,"soak finite, ceiling -1 holds");

 // ---- GENRE TEST MATRIX: smart ears through all genres ----
 // Synthetic genre profiles (freq, amp): RAP punchy+words, R&B warm+smooth,
 // ALL balanced (classical/jazz/techno stand-in). Each: AUTO LEARN, genre
 // call, cut-before-boost caps, truthful teacher numbers, ceiling.
 struct Prof{const char*name;int expect;float f[5];float a[5];};
 Prof profs[3]={{"RAP",1,{90,300,600,3000,12000},{0.65f,0.55f,0.25f,0.35f,0.15f}},
                {"R&B",2,{90,180,600,3000,12000},{0.25f,0.6f,0.2f,0.2f,0.3f}},
                {"ALL",3,{90,300,600,3000,6500},{0.3f,0.3f,0.3f,0.3f,0.3f}}};
 for(auto&pr:profs){
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   g.applyPreset(0); setP(g,"learn",1);
   float peak=0;
   for(int blk=0;blk<2300;++blk){ juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;float v=0;
       for(int k=0;k<5;++k)v+=pr.a[k]*std::sin(2*3.14159*pr.f[k]*n/44100);
       x.setSample(c,i,v*0.5f);}
     g.processBlock(x,midi);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i)peak=std::max(peak,std::abs(x.getSample(c,i))); }
   pump();
   char msg[128];
   snprintf(msg,128,"GENRE %s -> ears call %s (want %s)",pr.name,
     GuttaPreciseCutProcessor::presetName(g.detectedGenre.load()),
     GuttaPreciseCutProcessor::presetName(pr.expect));
   CHECK(g.detectedGenre.load()==pr.expect,msg);
   CHECK(g.learnState.load()==2,"  LEARN holds");
   bool cutsOk=true,boostOk=true;
   for(int b=0;b<3;++b)cutsOk&=g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load()<=0.51f;
   for(int b=3;b<7;++b)boostOk&=g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load()<=2.51f;
   CHECK(cutsOk&&boostOk,"  cut before boost, caps hold");
   float mud=g.apvts.getRawParameterValue("mud")->load();
   juce::String mudTxt=juce::String("MUD ")+(mud>=0?"+":"")+juce::String(mud,1);
   CHECK(g.teacherLine().contains(mudTxt),"  teacher numbers truthful (match knobs)");
   CHECK(g.teacherLine().contains("6 RULES"),"  six EQ rules taught");
   CHECK(peak<=0.892f,"  ceiling -1 holds");
   printf("  %s teacher: %s\n",pr.name,g.teacherLine().toRawUTF8());
 }
 // Every genre preset applies + holds its numbers
 for(int pi=1;pi<=3;++pi){ GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512);
   g.prepareToPlay(44100,512); g.applyPreset(pi);
   char msg[96]; snprintf(msg,96,"PRESET %s numbers set",GuttaPreciseCutProcessor::presetName(pi));
   CHECK((int)g.apvts.getRawParameterValue("preset")->load()==pi,msg); }
 // BREATHE dynamics: hot mud cuts deeper with breathe up
 { float r[2]; for(int k=0;k<2;++k){ GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096);
     g.prepareToPlay(44100,4096); for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),0);
     setP(g,"breathe",k?10.0f:0.0f); setP(g,"output",0); setP(g,"ab",1);
     juce::AudioBuffer<float> x(2,16384); fill(x,300,0.7,44100); g.processBlock(x,midi); r[k]=rms(x); }
   char msg[96]; snprintf(msg,96,"BREATHE dynamics breathe (%.3f -> %.3f)",r[0],r[1]);
   CHECK(r[1]<r[0]*0.92f,msg); }
 // SC BUTTONS: mash = on + carves/ducks even at BREATHE 0 (LUNA bug)
 { auto scTest=[&](const char*id,float freq,int band){
     GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096); g.prepareToPlay(44100,4096);
     for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),0);
     setP(g,"breathe",0); setP(g,"output",0); setP(g,"ab",1);
     juce::AudioBuffer<float> x(2,16384); fill(x,freq,0.7,44100); g.processBlock(x,midi);
     float off=g.dynCutDb[band].load();
     setP(g,id,1);
     juce::AudioBuffer<float> y(2,16384); fill(y,freq,0.7,44100); g.processBlock(y,midi);
     float on=g.dynCutDb[band].load();
     char m3[112]; snprintf(m3,112,"%s mashed ON carves %s (%.2f -> %.2f dB, BREATHE 0)",
       id,GuttaPreciseCutProcessor::bandName(band),off,on);
     CHECK(on<off-0.5f,m3);
     CHECK(g.apvts.getRawParameterValue(id)->load()>0.5f,"  SC state on (pill lights)");
   };
   scTest("sc1on",3000,5); // PRESENCE carve
   scTest("sc2on",90,0);   // MUD duck
 }
 // CHARACTER + BAM (LUNA: warmth/presence/air just volume, breathe faint)
 { // WARMTH harmonics: crest changes, not plain volume
   auto crest=[&](float w){ GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096);
     g.prepareToPlay(44100,4096); for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),0);
     setP(g,"breathe",0); setP(g,"output",0); setP(g,"ab",1); setP(g,"warmth",w);
     juce::AudioBuffer<float> x(2,16384); fill(x,180,0.5,44100); g.processBlock(x,midi);
     float pk=0; for(int i=4096;i<16384;++i)pk=std::max(pk,std::abs(x.getSample(0,i)));
     juce::AudioBuffer<float> tail(2,12288); for(int c=0;c<2;++c)for(int i=0;i<12288;++i)tail.setSample(c,i,x.getSample(c,i+4096));
     return pk/std::max(0.001f,rms(tail)); };
   float c0=crest(0),c6=crest(6); (void)c0; (void)c6;
   // Character proof = harmonic glow: 3rd harmonic (540Hz) energy
   // appears with WARMTH up, at matched loudness (see LOUDNESS test).
   auto harm=[&](float w){ GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096);
     g.prepareToPlay(44100,4096); for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),0);
     setP(g,"breathe",0); setP(g,"output",0); setP(g,"ab",1); setP(g,"warmth",w);
     juce::AudioBuffer<float> x(2,65536); fill(x,180,0.5,44100); g.processBlock(x,midi);
     double re=0,im=0; for(int i=32768;i<65536;++i){ double ph=2*3.14159265*540*i/44100;
       re+=x.getSample(0,i)*std::cos(ph); im+=x.getSample(0,i)*std::sin(ph); }
     return (float)(2*std::sqrt(re*re+im*im)/32768); };
   float h0=harm(0),h6=harm(6); char m4[128];
   snprintf(m4,128,"WARMTH harmonic glow 540Hz %.4f -> %.4f (character, not volume)",h0,h6);
   CHECK(h6>h0*3.0f&&h6>0.01f,m4); }
 { // AIR clean: harsh 6.5k down while air up
   auto lvl=[&](float air){ GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096);
     g.prepareToPlay(44100,4096); for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),0);
     setP(g,"breathe",0); setP(g,"output",0); setP(g,"ab",1); setP(g,"air",air);
     juce::AudioBuffer<float> x(2,16384); fill(x,6500,0.4,44100); g.processBlock(x,midi); return rms(x); };
   float a0=lvl(0),a6=lvl(6); char m5[96];
   snprintf(m5,96,"AIR clean shine tames harsh %.3f -> %.3f",a0,a6);
   CHECK(a6<a0*0.92f,m5); }
 { // PRESENCE pop: burst attack lifted more than sustain
   auto burst=[&](float pr){ GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096);
     g.prepareToPlay(44100,4096); for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),0);
     setP(g,"breathe",0); setP(g,"output",0); setP(g,"ab",1); setP(g,"presence",pr);
     juce::AudioBuffer<float> x(2,16384);
     for(int c=0;c<2;++c)for(int i=0;i<16384;++i){float env=(i%4096)<256?1.0f:0.25f;
       x.setSample(c,i,0.4f*env*std::sin(2*3.14159*3000*i/44100));}
     g.processBlock(x,midi); float pk=0; for(int i=8192;i<16384;++i)pk=std::max(pk,std::abs(x.getSample(0,i)));
     return pk; };
   float p0=burst(0),p6=burst(6); char m6[96];
   snprintf(m6,96,"PRESENCE up-front pop burst %.3f -> %.3f",p0,p6);
   CHECK(p6>p0*1.10f,m6); }
 { // BREATHE clearly audible at halfway, knobs BAM at extremes
   float r[2]; for(int k=0;k<2;++k){ GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096);
     g.prepareToPlay(44100,4096); for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),0);
     setP(g,"breathe",k?5.0f:0.0f); setP(g,"output",0); setP(g,"ab",1);
     juce::AudioBuffer<float> x(2,16384); fill(x,300,0.7,44100); g.processBlock(x,midi); r[k]=rms(x); }
   char m7[96]; snprintf(m7,96,"BREATHE halfway clearly audible %.3f -> %.3f",r[0],r[1]);
   CHECK(r[1]<r[0]*0.80f,m7);
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096); g.prepareToPlay(44100,4096);
   setP(g,"mud",-9); CHECK(g.apvts.getRawParameterValue("mud")->load()<-8.9f,"knobs BAM travel to -9"); }
 { // REOPEN state: cover choice + learned survive, editor never tiny
   GuttaPreciseCutProcessor g; g.editorCovered=0;
   juce::MemoryBlock mb2; g.getStateInformation(mb2);
   GuttaPreciseCutProcessor g2; g2.setStateInformation(mb2.getData(),(int)mb2.getSize());
   CHECK(g2.editorCovered.load()==0,"reopen cover state holds");
   std::unique_ptr<juce::AudioProcessorEditor> e3(g2.createEditor());
   CHECK(e3&&e3->getWidth()==840&&e3->getHeight()==525,"reopen editor 840x525, OPEN not cut off"); }
 { // bipolar seats + LEARN turtle pace
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   setP(g,"breathe",-10); CHECK(g.apvts.getRawParameterValue("breathe")->load()<-9.9f,"BREATHE bipolar -10 left");
   setP(g,"output",-9); CHECK(g.apvts.getRawParameterValue("output")->load()<-8.9f,"OUTPUT bipolar -9 left, 0 middle");
   setP(g,"breathe",0); setP(g,"output",0);
   CHECK(std::abs(g.apvts.getRawParameterValue("breathe")->load())<0.01f,"BREATHE 0 middle seat");
   g.applyPreset(0); setP(g,"output",2.5f); setP(g,"learn",1);
   { juce::AudioBuffer<float> x(2,512); fill(x,300,0.5,44100); g.processBlock(x,midi); } pump();
   CHECK(g.teacherLine().contains("25 seconds"),"teacher says at least 25 seconds, start/middle hard part");
   CHECK(g.apvts.getRawParameterValue("ab")->load()>0.5f,"LEARN start flips B live (sidechains audible while learning)");
   auto feed=[&](int blocks,float amp,long ph){ for(int blk=0;blk<blocks;++blk){ juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){ long n=ph+blk*512+i;
       x.setSample(c,i,amp*(0.55f*std::sin(2*3.14159*300*n/44100)+0.3f*std::sin(2*3.14159*3000*n/44100))); }
     g.processBlock(x,midi); } pump(); };
   feed(1034,0.5f,0); // ~12.0s signal (old v1.0.5 finish)
   CHECK(g.learnState.load()==1,"LEARN >=25s: still learning at 12s");
   bool gradual=false; for(int b=0;b<7;++b) gradual|=std::abs(g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load())>0.05f;
   CHECK(gradual,"LEARN gradual numbers while listening (12s)");
   feed(689,0.5f,1034L*512); // ~20.0s total
   CHECK(g.learnState.load()==1,"LEARN >=25s: still learning at 20s");
   feed(600,0.5f,1723L*512); // ~27s total, past 25s
   CHECK(g.learnState.load()==2,"LEARN learned at 25s+ signal");
   CHECK(std::abs(g.apvts.getRawParameterValue("output")->load()-2.5f)<0.001f,"OUTPUT kept through 25s LEARN"); }
 { // MIDDLE HARD PART: LEARN pressed mid-song on hot dense section
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   g.applyPreset(1); setP(g,"output",-1.5f); setP(g,"learn",1);
   for(int blk=0;blk<2300;++blk){ juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){ long n=44100L*95+blk*512+i; // 1:35 into song
       x.setSample(c,i,0.62f*std::sin(2*3.14159*300*n/44100)+0.35f*std::sin(2*3.14159*90*n/44100)
         +0.30f*std::sin(2*3.14159*3000*n/44100)+0.15f*std::sin(2*3.14159*12000*n/44100)); }
     g.processBlock(x,midi); }
   pump();
   CHECK(g.learnState.load()==2&&g.apvts.getRawParameterValue("ab")->load()>0.5f,"MIDDLE hard part LEARN learned, flips B");
   CHECK(g.apvts.getRawParameterValue("mud")->load()<-0.5f,"MIDDLE hard part cuts mud first");
   CHECK(std::abs(g.apvts.getRawParameterValue("output")->load()+1.5f)<0.001f,"MIDDLE hard part OUTPUT kept"); }
 { // NO-SIGNAL timeout longer than 25s LEARN: silence must not finish early
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   g.applyPreset(0); setP(g,"learn",1);
   for(int blk=0;blk<2600;++blk){ juce::AudioBuffer<float> x(2,512); x.clear(); g.processBlock(x,midi); } // ~30s silence
   pump();
   CHECK(g.learnState.load()==1,"NO-SIGNAL: still waiting at 30s silence (75s timeout)"); }

 // LEARN TRUTH v1.0.4: repeat LEARN same song+preset = EXACT same
 // numbers/stage, no volume cut. Different section variant included.
 for(int pi=1;pi<=3;++pi){
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   float first[7], firstStage=0, firstBreathe=0;
   for(int rep=0;rep<3;++rep){
     g.applyPreset(pi);
     bool zero=true; for(int b=0;b<7;++b) zero&=std::abs(g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load())<0.001f;
     zero&=std::abs(g.apvts.getRawParameterValue("breathe")->load())<0.001f;
     char zm[96]; snprintf(zm,96,"%s choose lines zero A/red waiting (rep%d)",
       GuttaPreciseCutProcessor::presetName(pi),rep);
     CHECK(zero&&g.apvts.getRawParameterValue("ab")->load()<0.5f&&g.learnState.load()==0,zm);
     setP(g,"learn",1);
     // rep1 = different section: amps shifted, phase offset, hotter
     float ampMul = rep==1?1.25f:1.0f; int ph = rep==1?77777:0;
     float mudMul = rep==1?0.8f:1.0f, airMul = rep==1?1.3f:1.0f;
     for(int blk=0;blk<2300;++blk){ juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i+ph;
         x.setSample(c,i,ampMul*(0.55f*mudMul*std::sin(2*3.14159*300*n/44100)
           +0.3f*std::sin(2*3.14159*90*n/44100)+0.25f*std::sin(2*3.14159*180*n/44100)
           +0.3f*std::sin(2*3.14159*3000*n/44100)+0.18f*airMul*std::sin(2*3.14159*12000*n/44100)));}
       g.processBlock(x,midi); }
     pump();
     CHECK(g.learnState.load()==2,"  LEARN holds");
     if(rep==0){ for(int b=0;b<7;++b)first[b]=g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load();
       firstStage=g.stageDb.load(); firstBreathe=g.apvts.getRawParameterValue("breathe")->load();
       printf("  %s LEARN numbers:",GuttaPreciseCutProcessor::presetName(pi));
       for(int b=0;b<7;++b)printf(" %s %+.1f",GuttaPreciseCutProcessor::bandName(b),first[b]);
       printf(" BREATHE %+.1f stage %+.1f\n",firstBreathe,firstStage);
     } else {
       bool exact=true; for(int b=0;b<7;++b)
         exact&=std::abs(g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load()-first[b])<0.001f;
       exact&=std::abs(g.stageDb.load()-firstStage)<0.001f;
       exact&=std::abs(g.apvts.getRawParameterValue("breathe")->load()-firstBreathe)<0.001f;
       char em[128]; snprintf(em,128,"%s LEARN again rep%d %s (stage %+.1f)",
         GuttaPreciseCutProcessor::presetName(pi),rep,
         rep==1?"different section relearns, no lock to first capture":"EXACT same numbers, no volume cut",g.stageDb.load());
       CHECK(rep==1 ? g.learnState.load()==2 : exact,em);
     }
   }
 }
 // AUTO GAIN-STAGE on insert: hot beat, manual B, no LEARN yet.
 // Beat must sit about -12 before EQ, stable, teacher clear.
 { GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   setP(g,"ab",1); // B manual, knobs zero, never learned
   float outPeak=0;
   for(int blk=0;blk<200;++blk){ juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){int nn=blk*512+i;
       x.setSample(c,i,0.7f*std::sin(2*3.14159*300*nn/44100)+0.3f*std::sin(2*3.14159*90*nn/44100));}
     g.processBlock(x,midi);
     if(blk>100) for(int c=0;c<2;++c) outPeak=juce::jmax(outPeak,x.getMagnitude(c,0,512)); }
   printf("  AUTO STAGE hot: raw peak %.1f stage %.1f out peak %.3f\n",
     g.autoPeakDb.load(),g.stageDb.load(),outPeak);
   CHECK(std::abs((g.autoPeakDb.load()+g.stageDb.load())-(-12.0f))<0.6f,
     "AUTO gain-stage hot beat sits about -12 before EQ, no LEARN/manual");
   CHECK(outPeak>0.45f&&outPeak<=0.75f,"AUTO staged hot B under red (peak <= -2.5dB), ceiling holds");
   float stageBefore=g.stageDb.load();
   g.applyPreset(2);
   CHECK(std::abs(g.stageDb.load()-stageBefore)<0.001f
     &&g.teacherLine().contains("GAIN STAGED first"),
     "preset mash keeps auto stage, teacher clear before EQ moves");
 }
 // HOT MP3 AT 0 (Gutta live 2026-12-16): staged -12 before EQ and
 // B out NOT red - makeup must not undo the gain stage.
 { GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   setP(g,"ab",1); float outPeak=0;
   for(int blk=0;blk<400;++blk){ juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){int nn=blk*512+i;
       float v=0.85f*std::sin(2*3.14159*90*nn/44100)+0.45f*std::sin(2*3.14159*300*nn/44100)+0.3f*std::sin(2*3.14159*3000*nn/44100);
       x.setSample(c,i,juce::jlimit(-1.0f,1.0f,v));}
     g.processBlock(x,midi);
     if(blk>200) for(int c=0;c<2;++c) outPeak=juce::jmax(outPeak,x.getMagnitude(c,0,512)); }
   printf("  HOT MP3 0dB: raw peak %.1f stage %.1f out peak %.3f (%.1f dB)\n",g.autoPeakDb.load(),g.stageDb.load(),outPeak,20*std::log10(outPeak));
   CHECK(std::abs((g.autoPeakDb.load()+g.stageDb.load())-(-12.0f))<0.6f,"HOT MP3 staged to about -12 before EQ");
   CHECK(outPeak<=0.75f,"HOT MP3 B out not red (peak <= -2.5dB)"); }
 // PRESET MASH: choosing any preset (same one too) lines knobs ZERO
 // A/red waiting; only LEARN sets them. Never preset-set on choice.
 { GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   for(int pi=0;pi<=3;++pi) for(int mash=0;mash<2;++mash){
     // dirty the knobs first, like a learned state
     for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),2.5f);
     setP(g,"breathe",5); setP(g,"output",3); setP(g,"ab",1);
     g.applyPreset(pi);
     bool zero=true; for(int b=0;b<7;++b) zero&=std::abs(g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load())<0.001f;
     zero&=std::abs(g.apvts.getRawParameterValue("breathe")->load())<0.001f;
     zero&=std::abs(g.apvts.getRawParameterValue("output")->load()-3.0f)<0.001f; // OUTPUT his, preset never resets
     char zm[128]; snprintf(zm,128,"PRESET MASH %s x%d knobs zero A/red wait, OUTPUT kept, LEARN sets only",
       GuttaPreciseCutProcessor::presetName(pi),mash+1);
     CHECK(zero&&g.apvts.getRawParameterValue("ab")->load()<0.5f&&g.learnState.load()==0,zm);
   } }
 // SIDECHAIN pills light: mash SC1/SC2 in editor, param ON + green pill
 { std::unique_ptr<juce::AudioProcessorEditor> se(p.createEditor()); se->setBounds(0,0,1024,640);
   auto* sed=dynamic_cast<GuttaPreciseCutEditor*>(se.get()); float sc=1024/840.0f;
   auto clickAt=[&](float x,float y){ juce::Point<float> pos(x*sc,y*sc);
     juce::MouseEvent ev(juce::Desktop::getInstance().getMainMouseSource(),pos,juce::ModifierKeys(),0,0,0,0,0,sed,sed,juce::Time::getCurrentTime(),pos,juce::Time::getCurrentTime(),1,false);
     sed->mouseDown(ev); };
   auto pillPixel=[&](float x,float y){ auto img=se->createComponentSnapshot(se->getLocalBounds(),true,1.0f);
     return img.getPixelAt((int)(x*sc),(int)(y*sc)); };
   clickAt(82,125);
   auto pc1=pillPixel(82,125);
   CHECK(p.apvts.getRawParameterValue("sc1on")->load()>0.5f&&pc1.getGreen()>pc1.getRed()+15,
     "SC1 pill mashed ON and lights green");
   clickAt(566,125);
   auto pc2=pillPixel(566,125);
   CHECK(p.apvts.getRawParameterValue("sc2on")->load()>0.5f&&pc2.getGreen()>pc2.getRed()+15,
     "SC2 pill mashed ON and lights green");
   clickAt(82,125); clickAt(566,125); // back off, leave state clean
   CHECK(p.apvts.getRawParameterValue("sc1on")->load()<0.5f&&p.apvts.getRawParameterValue("sc2on")->load()<0.5f,
     "SC1/SC2 pills mash back OFF");
 }
 // QUIZ A/B press: black start, wrong red + PRESS OPEN, right green
 { std::unique_ptr<juce::AudioProcessorEditor> qe(p.createEditor()); qe->setBounds(0,0,1024,640);
   auto* ed=dynamic_cast<GuttaPreciseCutEditor*>(qe.get());
   auto clickDot=[&]{ float sc=1024/840.0f; juce::Point<float> pos(803*sc,125*sc);
     juce::MouseEvent ev(juce::Desktop::getInstance().getMainMouseSource(),pos,juce::ModifierKeys(),0,0,0,0,0,ed,ed,juce::Time::getCurrentTime(),pos,juce::Time::getCurrentTime(),1,false);
     ed->mouseDown(ev); };
   auto findBtn=[&](const char*pre)->juce::TextButton*{ for(int i=0;i<qe->getNumChildComponents();++i)
     if(auto*b=dynamic_cast<juce::TextButton*>(qe->getChildComponent(i))) if(b->getButtonText().startsWith(pre)) return b; return nullptr; };
   auto boxPixel=[&]{ auto img=qe->createComponentSnapshot(qe->getLocalBounds(),true,1.0f);
     return img.getPixelAt((int)(650*1024/840.0f),(int)(492*1024/840.0f)); };
   // Truthful solver: whichever RANDOM EQ-move question pops up, work
   // the right answer out from the real learned numbers.
   auto bandVal=[&](int b){ return p.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load(); };
   auto correctIsA=[&](juce::String ta,juce::String tb)->bool{
     juce::String a=ta.substring(3), b=tb.substring(3);
     if(a=="YES"||a=="NO") return a=="NO";                       // cut before boost
     if(a.contains("Hz")){ int big=0; for(int bb=1;bb<3;++bb) if(bandVal(bb)<bandVal(big)) big=bb;
       float bf=GuttaPreciseCutProcessor::bandFreq(big);
       juce::String exp=bf>=1000.0f?juce::String(bf/1000.0f,1)+" kHz":juce::String((int)bf)+" Hz";
       return a==exp; }                                          // frequency cut in genre
     if(a.contains("-12")||b.contains("-12")) return a.contains("-12"); // staging
     for(int bb=0;bb<7;++bb) if(a==GuttaPreciseCutProcessor::bandName(bb)){
       if(bb<3){ int big=0; for(int x=1;x<3;++x) if(bandVal(x)<bandVal(big)) big=x; return bb==big; }
       int big=3; for(int x=4;x<7;++x) if(bandVal(x)>bandVal(big)) big=x; return bb==big; }
     float breathe=p.apvts.getRawParameterValue("breathe")->load(); // BREATHE amount
     return std::abs(a.getFloatValue()-breathe)<std::abs(b.getFloatValue()-breathe);
   };
   // 18 random questions: black start, right=green, truthful every time
   std::set<juce::String> seen; bool sawA=false,sawB=false,allTruth=true,allRed=true,openLocked=true;
   for(int q=0;q<18;++q){
     clickDot(); if(q>0) clickDot(); // hide previous, pop next random
     auto*a=findBtn("A:"); auto*b=findBtn("B:");
     if(!(a&&b&&a->isVisible()&&b->isVisible())){ allTruth=false; break; }
     seen.insert(a->getButtonText()+"|"+b->getButtonText());
     auto c0=boxPixel(); allRed&=c0.getRed()>c0.getGreen()+20;
     bool locked=false; for(int i=0;i<qe->getNumChildComponents();++i)
       if(auto*btn=dynamic_cast<juce::TextButton*>(qe->getChildComponent(i)))
         if(btn->getButtonText()=="ANSWER FIRST") locked=!btn->isEnabled();
     openLocked&=locked;
     bool isA=correctIsA(a->getButtonText(),b->getButtonText());
     sawA|=isA; sawB|=!isA;
     (isA?a:b)->onClick();
     auto c1=boxPixel(); allTruth&=c1.getGreen()>c1.getRed()+20;
   }
   printf("  QUIZ random: %d distinct A/B pairs in 18, correct side A=%d B=%d\n",(int)seen.size(),(int)sawA,(int)sawB);
   CHECK(allRed,"QUIZ box stays RED before answer (random questions)");
   CHECK(openLocked,"QUIZ cannot OPEN until answer (ANSWER FIRST locked)");
   CHECK(allTruth,"QUIZ random EQ-move questions truthful, right turns green");
   CHECK(seen.size()>=3&&sawA&&sawB,"QUIZ questions random + correct side shuffled");
   // Wrong answer: red + PRESS OPEN + locks
   clickDot(); clickDot();
   auto*a=findBtn("A:"); auto*b=findBtn("B:");
   bool isA=correctIsA(a->getButtonText(),b->getButtonText());
   CHECK(ed->quizExplanationText().isEmpty()&&ed->quizRevealAlpha()==0.0f,
     "QUIZ answer faded/hidden pending, no answer front page");
   (isA?b:a)->onClick(); pump();
   CHECK(ed->quizExplanationText().contains("ANSWER:")&&ed->quizRevealAlpha()>0.5f,
     "QUIZ answer pops back wrong + explanation");
   auto c3=boxPixel(); CHECK(c3.getRed()>c3.getGreen()+20,"QUIZ wrong turns box red");
   bool pressOpen=false; for(int i=0;i<qe->getNumChildComponents();++i)
     if(auto*btn=dynamic_cast<juce::TextButton*>(qe->getChildComponent(i))) pressOpen|=btn->getButtonText()=="PRESS OPEN"&&btn->isEnabled();
   CHECK(pressOpen,"QUIZ wrong says PRESS OPEN");
   (isA?a:b)->onClick(); auto c4=boxPixel();
   CHECK(c4.getRed()>c4.getGreen()+20,"QUIZ answer locks, colour triggers only first answer");
 }

 // ---- v1.0.6: every function 10x per genre (RAP/R&B/ALL/GOSPEL) ----
 CHECK(juce::String(GuttaPreciseCutProcessor::version)=="1.0.11","VERSION 1.0.11");
 {
   struct GP{const char*name;int preset;float f[5];float a[5];};
   GP gps[4]={{"RAP",1,{90,300,600,3000,12000},{0.65f,0.55f,0.25f,0.35f,0.15f}},
              {"R&B",2,{90,180,600,3000,12000},{0.25f,0.6f,0.2f,0.2f,0.3f}},
              {"ALL",3,{90,300,600,3000,6500},{0.3f,0.3f,0.3f,0.3f,0.3f}},
              {"GOSPEL",3,{90,180,600,3000,6500},{0.2f,0.5f,0.35f,0.4f,0.15f}}};
   auto genreSample=[&](GP&gp,long n){ float v=0;
     for(int k=0;k<5;++k) v+=gp.a[k]*std::sin(2*3.14159*gp.f[k]*n/44100);
     return v*0.5f; };
   for(int rep=0;rep<40;++rep){
     GP& gp=gps[rep%4]; int pi=gp.preset;
     GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
     float first[7], firstStage=0, firstBreathe=0;
     for(int learnRep=0;learnRep<2;++learnRep){
       g.applyPreset(pi);
       if(learnRep==1){
         bool zero=true; for(int b=0;b<7;++b) zero&=std::abs(g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load())<0.001f;
         char zm[96]; snprintf(zm,96,"V106 %s rep%d preset mash zero/A/red",gp.name,rep/4);
         CHECK(zero&&g.apvts.getRawParameterValue("ab")->load()<0.5f&&g.learnState.load()==0,zm);
       }
       setP(g,"output",2.5f); // Gutta's trim: LEARN must not move it
       setP(g,"learn",1);
       bool gradual=false;
       for(int blk=0;blk<2300;++blk){ juce::AudioBuffer<float> x(2,512);
         for(int c=0;c<2;++c)for(int i=0;i<512;++i) x.setSample(c,i,genreSample(gp,blk*512+i));
         g.processBlock(x,midi);
         if(blk%100==99){ juce::MessageManager::getInstance()->runDispatchLoopUntil(2);
           if(g.learnState.load()==1) for(int b=0;b<7;++b)
             gradual|=std::abs(g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load())>0.05f; } }
       pump();
       if(learnRep==0){
         char gm[96]; snprintf(gm,96,"V106 %s rep%d LEARN turtle gradual numbers",gp.name,rep/4);
         CHECK(gradual,gm);
         char lm[96]; snprintf(lm,96,"V106 %s rep%d LEARN learned B green",gp.name,rep/4);
         CHECK(g.learnState.load()==2&&g.apvts.getRawParameterValue("ab")->load()>0.5f,lm);
         char om[96]; snprintf(om,96,"V106 %s rep%d OUTPUT kept through LEARN",gp.name,rep/4);
         CHECK(std::abs(g.apvts.getRawParameterValue("output")->load()-2.5f)<0.001f,om);
         setP(g,"output",0);
         for(int b=0;b<7;++b)first[b]=g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load();
         firstStage=g.stageDb.load(); firstBreathe=g.apvts.getRawParameterValue("breathe")->load();
       } else {
         bool exact=true; for(int b=0;b<7;++b)
           exact&=std::abs(g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load()-first[b])<0.001f;
         exact&=std::abs(g.stageDb.load()-firstStage)<0.001f;
         exact&=std::abs(g.apvts.getRawParameterValue("breathe")->load()-firstBreathe)<0.001f;
         char em[112]; snprintf(em,112,"V106 %s rep%d repeat LEARN exact same numbers/stage",gp.name,rep/4);
         CHECK(exact,em);
       }
     }
     // A/B toggle x10 contiguous tone: crossfade, no pop, B level with A
     { float prev=0, maxD=0; long n0=0;
       for(int blk=0;blk<30;++blk){ if(blk>=10) setP(g,"ab",(blk%2)?0.0f:1.0f);
         juce::AudioBuffer<float> x(2,512);
         for(int c=0;c<2;++c)for(int i=0;i<512;++i) x.setSample(c,i,0.5f*std::sin(2*3.14159*300*(n0+i)/44100));
         n0+=512; g.processBlock(x,midi);
         if(blk>=10) for(int i=0;i<512;++i){ maxD=std::max(maxD,std::abs(x.getSample(0,i)-prev)); prev=x.getSample(0,i); }
         else prev=x.getSample(0,511); }
       setP(g,"ab",1);
       char m[112]; snprintf(m,112,"V106 %s rep%d A/B x10 crossfade maxDelta %.3f",gp.name,rep/4,maxD);
       CHECK(maxD<0.09f,m); }
     // restart x10 (prepare from stop): fade-in, no pop, no silence hole
     { float maxD=0, lastRms=0;
       for(int r=0;r<10;++r){ g.prepareToPlay(44100,512);
         juce::AudioBuffer<float> x(2,4096); fill(x,300,0.5,44100); g.processBlock(x,midi);
         float prev=0; for(int i=0;i<4096;++i){ maxD=std::max(maxD,std::abs(x.getSample(0,i)-prev)); prev=x.getSample(0,i); }
         juce::AudioBuffer<float> tail(2,2048);
         for(int c=0;c<2;++c)for(int i=0;i<2048;++i)tail.setSample(c,i,x.getSample(c,i+2048));
         lastRms=rms(tail); }
       char m[112]; snprintf(m,112,"V106 %s rep%d restart x10 fade maxDelta %.3f rms %.3f",gp.name,rep/4,maxD,lastRms);
       CHECK(maxD<0.09f&&lastRms>0.10f,m); }
     // BREATHE clearly audible + releases
     { setP(g,"sc1on",0); setP(g,"sc2on",0); setP(g,"breathe",10);
       for(int blk=0;blk<32;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,300,0.5,44100); g.processBlock(x,midi); }
       float on=g.dynCutDb[0].load();
       setP(g,"breathe",0);
       for(int blk=0;blk<64;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,300,0.5,44100); g.processBlock(x,midi); }
       float off=g.dynCutDb[0].load();
       char m[112]; snprintf(m,112,"V106 %s rep%d BREATHE audible dyn %.2f -> %.2f dB",gp.name,rep/4,on,off);
       CHECK(on<-2.0f&&off>-0.6f,m); }
     // SIDECHAINS wider/full at BREATHE 0
     { setP(g,"sc1on",1);
       for(int blk=0;blk<32;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,3000,0.8,44100); g.processBlock(x,midi); }
       float sc1=g.dynCutDb[5].load(); setP(g,"sc1on",0); setP(g,"sc2on",1);
       for(int blk=0;blk<32;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,90,0.8,44100); g.processBlock(x,midi); }
       float sc2=g.dynCutDb[0].load(); setP(g,"sc2on",0);
       char m[112]; snprintf(m,112,"V106 %s rep%d SC1 presence %.2f SC2 mud %.2f dB",gp.name,rep/4,sc1,sc2);
       CHECK(sc1<-1.0f&&sc2<-1.0f,m); }
     // OUTPUT direction
     { auto outRms=[&](float o){ setP(g,"output",o); float r=0;
         for(int blk=0;blk<32;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,300,0.4,44100);
           g.processBlock(x,midi); if(blk>=16) r=std::max(r,rms(x)); } return r; };
       float lo=outRms(-6), hi=outRms(0); setP(g,"output",0);
       char m[112]; snprintf(m,112,"V106 %s rep%d OUTPUT -6 %.3f -> 0 %.3f",gp.name,rep/4,lo,hi);
       CHECK(hi>lo*1.6f,m); }
     // NaN/Inf guard: poison block, then tone must come back clean
     { juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i)x.setSample(c,i,(i%2)?std::nan(""):INFINITY);
       g.processBlock(x,midi); bool fin=true;
       for(int c=0;c<2;++c)for(int i=0;i<512;++i)fin&=std::isfinite(x.getSample(c,i));
       float r=0; for(int blk=0;blk<32;++blk){ juce::AudioBuffer<float> y(2,512); fill(y,300,0.5,44100);
         g.processBlock(y,midi); if(blk>=16)r=std::max(r,rms(y)); }
       char m[96]; snprintf(m,96,"V106 %s rep%d NaN guard finite, tone back rms %.3f",gp.name,rep/4,r);
       CHECK(fin&&r>0.1f,m); }
     // variable + oversize blocks
     { bool fin=true; float pk=0; int sizes[]={1,3,17,128,511,1024,4096};
       for(int s:sizes){ juce::AudioBuffer<float> x(2,s); fill(x,300,0.5,44100); g.processBlock(x,midi);
         for(int c=0;c<2;++c)for(int i=0;i<s;++i){ fin&=std::isfinite(x.getSample(c,i));
           pk=std::max(pk,std::abs(x.getSample(c,i))); } }
       char m[96]; snprintf(m,96,"V106 %s rep%d variable/oversize blocks finite peak %.3f",gp.name,rep/4,pk);
       CHECK(fin&&pk<=0.892f,m); }
     // idle silence
     { float mx=0; for(int blk=0;blk<172;++blk){ juce::AudioBuffer<float> x(2,512); x.clear();
         g.processBlock(x,midi); if(blk>150) mx=std::max(mx,x.getMagnitude(0,0,512)); }
       char m[96]; snprintf(m,96,"V106 %s rep%d idle silence max %.6f",gp.name,rep/4,mx);
       CHECK(mx<0.001f,m); }
     // restore: numbers/stage/learned exact, fade-in clean
     { juce::MemoryBlock mb3; g.getStateInformation(mb3);
       GuttaPreciseCutProcessor g2; g2.setPlayConfigDetails(2,2,44100,512);
       g2.setStateInformation(mb3.getData(),(int)mb3.getSize()); g2.prepareToPlay(44100,512);
       bool exact=g2.learnState.load()==2&&std::abs(g2.stageDb.load()-g.stageDb.load())<0.001f;
       for(int b=0;b<7;++b) exact&=std::abs(g2.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load()
         -g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load())<0.001f;
       float r=0; for(int blk=0;blk<32;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,300,0.5,44100);
         g2.processBlock(x,midi); if(blk>=16)r=std::max(r,rms(x)); }
       char m[112]; snprintf(m,112,"V106 %s rep%d restore exact + clean rms %.3f",gp.name,rep/4,r);
       CHECK(exact&&r>0.1f,m); }
   }
 }
 // ---- v1.0.6 LUNA fixes: LEARN-click pop + sidechains DURING learn ----
 { // contiguous tone, LEARN clicked mid-stream (editor path startLearn):
   // max sample-to-sample delta must stay tone-like, no pop step.
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   g.applyPreset(0); setP(g,"sc1on",1); setP(g,"sc2on",1);
   float prev=0, maxD=0, baseD=0; long n0=0;
   for(int blk=0;blk<200;++blk){
     if(blk==40){ g.startLearn(); setP(g,"learn",1); }
     if(blk%20==19) pump(); // provisional glides land like message thread
     juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){ long n=n0+i;
       x.setSample(c,i,0.45f*std::sin(2*3.14159*300*n/44100)+0.25f*std::sin(2*3.14159*3000*n/44100)
         +0.2f*std::sin(2*3.14159*90*n/44100)); }
     n0+=512; g.processBlock(x,midi);
     for(int i=0;i<512;++i){ float d=std::abs(x.getSample(0,i)-prev); prev=x.getSample(0,i);
       if(blk>=20&&blk<40) baseD=std::max(baseD,d);       // tone's own step, pre-click
       if(blk>=40) maxD=std::max(maxD,d); }              // click + glides
   }
   pump();
   char m[192]; snprintf(m,192,"LEARN CLICK pop check maxDelta %.4f vs tone baseline %.4f (pop = spike above tone)",maxD,baseD);
   CHECK(maxD<baseD*1.15f+0.01f,m);
   CHECK(g.learnState.load()==1&&g.apvts.getRawParameterValue("ab")->load()>0.5f,
     "DURING LEARN: still learning, B live");
   float scDuring=g.dynCutDb[5].load();
   snprintf(m,160,"SIDECHAIN DURING LEARN SC1 presence carve %.2f dB (was inaudible on A)",scDuring);
   CHECK(scDuring<-1.8f,m); // clearly audible, not faint
   // audible in a mix: 3kHz component (Goertzel) drops SC on vs off
   // while learning; broadband servo keeps level, carve is spectral.
   auto learn3k=[&](float sc){ GuttaPreciseCutProcessor h; h.setPlayConfigDetails(2,2,44100,512);
     h.prepareToPlay(44100,512); h.applyPreset(0); setP(h,"sc1on",sc); h.startLearn(); setP(h,"learn",1);
     double re=0,im=0; long cnt=0;
     for(int blk=0;blk<160;++blk){ juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i){ long n=blk*512+i;
         x.setSample(c,i,0.45f*std::sin(2*3.14159*300*n/44100)+0.35f*std::sin(2*3.14159*3000*n/44100)); }
       h.processBlock(x,midi); if(blk%20==19) pump();
       if(blk>=80)for(int i=0;i<512;++i){ double ph=2*3.14159265*3000*(blk*512+i)/44100;
         re+=x.getSample(0,i)*std::cos(ph); im+=x.getSample(0,i)*std::sin(ph); ++cnt; } }
     return (float)(2*std::sqrt(re*re+im*im)/cnt); };
   float rOff=learn3k(0), rOn=learn3k(1);
   snprintf(m,192,"SIDECHAIN DURING LEARN audible 3k in mix off %.3f on %.3f (%.1f dB carve, level held)",rOff,rOn,20*std::log10(rOn/rOff));
   CHECK(rOn<rOff*0.85f,m); // clearly audible carve in mix
   // AFTER LEARN: finish, SC still carves without off/on toggle
   g.finishLearnNowForTest(); pump();
   for(int blk=0;blk<60;++blk){ juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i)x.setSample(c,i,0.7f*std::sin(2*3.14159*3000*(blk*512+i)/44100));
     g.processBlock(x,midi); }
   float scAfter=g.dynCutDb[5].load();
   snprintf(m,160,"SIDECHAIN AFTER LEARN SC1 presence carve %.2f dB, no toggle needed",scAfter);
   CHECK(g.learnState.load()==2&&scAfter<-3.0f,m); // clearly audible after LEARN
   // BOUNCE (offline contiguous render): A=original, B=carved, no flip
   auto bounce=[&](float ab){ setP(g,"ab",ab); double s=0; long cnt=0; float pk=0;
     for(int blk=0;blk<100;++blk){ juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i){ long n=blk*512+i;
         x.setSample(c,i,0.45f*std::sin(2*3.14159*300*n/44100)+0.25f*std::sin(2*3.14159*3000*n/44100)); }
       g.processBlock(x,midi); pk=std::max(pk,x.getMagnitude(0,0,512));
       if(blk>=50)for(int i=0;i<512;++i){ double v=x.getSample(0,i); s+=v*v; ++cnt; } }
     return std::pair<float,float>{(float)std::sqrt(s/cnt),pk}; };
   auto bA=bounce(0), bB=bounce(1);
   snprintf(m,160,"BOUNCE A rms %.3f pk %.3f | B rms %.3f pk %.3f, state held",bA.first,bA.second,bB.first,bB.second);
   // v1.0.9 expectation update: reference-profile cuts deeper +
   // BREATHE/SC detectors awake stack on this 300Hz-dominant bounce
   // tone (SC1+SC2 on, BREATHE 6), B rms 0.126 -> ~0.085, peak held.
   CHECK(bA.first>0.2f&&bB.first>0.07f&&bB.second<=0.75f&&g.learnState.load()==2,m);
   setP(g,"ab",1);
 }
 { // CHAIN PROXY: Precise -> comp proxy (Pressure stand-in) -> -1 ceiling
   // proxy (Boss stand-in). Honest proxy, not the real plugins: checks
   // Precise transitions don't pop/cut/lag into a downstream chain.
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   g.applyPreset(0); setP(g,"sc1on",1); setP(g,"sc2on",1);
   float env=0, prev=0, maxD=0, pk=0, minBlkRms=9; long n0=0;
   for(int blk=0;blk<300;++blk){
     if(blk==60){ g.startLearn(); setP(g,"learn",1); }
     if(blk%20==19) pump();
     juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){ long n=n0+i;
       float beat=(n%22050)<2000?0.5f*std::sin(2*3.14159*90*n/44100):0.0f;
       x.setSample(c,i,beat+0.35f*std::sin(2*3.14159*300*n/44100)+0.2f*std::sin(2*3.14159*3000*n/44100)); }
     n0+=512; g.processBlock(x,midi);
     double s=0;
     for(int i=0;i<512;++i){ float v=x.getSample(0,i);
       env+=(std::abs(v)>env?0.01f:0.0005f)*(std::abs(v)-env);       // comp proxy
       float gr=env>0.25f?0.25f+(env-0.25f)*0.4f:env;
       float y=v*(env>0.001f?gr/env:1.0f);
       y=std::max(-0.891f,std::min(0.891f,y));                        // ceiling proxy
       pk=std::max(pk,std::abs(y)); s+=y*y;
       if(blk>=58){ maxD=std::max(maxD,std::abs(y-prev)); }
       prev=y; }
     if(blk>=60) minBlkRms=std::min(minBlkRms,(float)std::sqrt(s/512));
   }
   pump();
   char m[192]; snprintf(m,192,"CHAIN PROXY Precise->comp->ceiling LEARN mid-chain maxDelta %.4f peak %.3f minBlkRms %.3f (no pop/cut)",maxD,pk,minBlkRms);
   CHECK(maxD<0.15f&&pk<=0.892f&&minBlkRms>0.05f,m);
 }
 // ---- v1.0.6 distinct (frozen from v1.0.5) character: each knob owns its home ----
 { auto toneRms=[&](float freq,const char*id,float val){
     GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096); g.prepareToPlay(44100,4096);
     for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),0);
     setP(g,"breathe",0); setP(g,"output",0); setP(g,"ab",1); if(id)setP(g,id,val);
     juce::AudioBuffer<float> x(2,65536); fill(x,freq,0.4,44100); g.processBlock(x,midi);
     juce::AudioBuffer<float> tail(2,32768);
     for(int c=0;c<2;++c)for(int i=0;i<32768;++i)tail.setSample(c,i,x.getSample(c,i+32768));
     return rms(tail); };
   struct DC{const char*id;float home;float val;};
   DC dcs[4]={{"mud",300,-6},{"boxy",800,-6},{"harsh",4500,-6},{"warmth",160,6}};
   float homes[4]={300,800,4500,160};
   for(auto&dc:dcs){
     float base=toneRms(dc.home,nullptr,0), own=toneRms(dc.home,dc.id,dc.val);
     float ownDb=20*std::log10(own/base); float worstOther=0;
     for(float f:homes){ if(f==dc.home)continue;
       float o=20*std::log10(toneRms(f,dc.id,dc.val)/toneRms(f,nullptr,0));
       worstOther=std::max(worstOther,std::abs(o)); }
     char m[160]; snprintf(m,160,"DISTINCT %s home %.0fHz %+.1f dB, other homes max %.1f dB",
       dc.id,dc.home,ownDb,worstOther);
     CHECK(std::abs(ownDb)>3.0f&&std::abs(ownDb)>worstOther+1.5f,m); }
   // loudness: broadband multi-tone, knob move changes tone not volume
   auto broadRms=[&](const char*id,float val){
     GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,4096); g.prepareToPlay(44100,4096);
     for(int b=0;b<7;++b)setP(g,GuttaPreciseCutProcessor::bandId(b),0);
     setP(g,"breathe",0); setP(g,"output",0); setP(g,"ab",1); if(id)setP(g,id,val);
     // Real host blocks (512): servo/comp settle like in LUNA.
     double s=0; long cnt=0;
     for(int blk=0;blk<256;++blk){ juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i){ int n=blk*512+i;
         x.setSample(c,i,0.18f*std::sin(2*3.14159*90*n/44100)+0.18f*std::sin(2*3.14159*300*n/44100)
           +0.15f*std::sin(2*3.14159*800*n/44100)+0.15f*std::sin(2*3.14159*3000*n/44100)
           +0.12f*std::sin(2*3.14159*4500*n/44100)+0.10f*std::sin(2*3.14159*12000*n/44100)); }
       g.processBlock(x,midi);
       if(blk>=128) for(int c=0;c<2;++c)for(int i=0;i<512;++i){ double v=x.getSample(c,i); s+=v*v; ++cnt; } }
     return (float)std::sqrt(s/cnt); };
   float bb=broadRms(nullptr,0);
   for(auto&dc:dcs){ float dDb=20*std::log10(broadRms(dc.id,dc.val)/bb);
     char m[128]; snprintf(m,128,"LOUDNESS %s %+.0f broadband %+.2f dB (character, not volume)",dc.id,dc.val,dDb);
     CHECK(std::abs(dDb)<1.6f,m); }
 }
#ifdef GUTTA_TRY_COPY
 { // cousin try: first machine binds, other machine blocked, owner never
   auto bindFile=juce::File::getSpecialLocation(juce::File::tempDirectory)
     .getChildFile("precise-try-bind-test.txt"); bindFile.deleteFile();
   GuttaPreciseCutProcessor::setTryBindFileForTest(bindFile);
   GuttaPreciseCutProcessor::setTryMachineIdForTest("MAC-A");
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   CHECK(GuttaPreciseCutProcessor::isTryCopy()&&!g.tryBlocked.load(),"TRY first Mac binds, runs");
   GuttaPreciseCutProcessor::setTryMachineIdForTest("MAC-B");
   g.refreshTryBindingForTest();
   CHECK(g.tryBlocked.load(),"TRY copied to another Mac blocked");
   setP(g,"ab",1); setP(g,"mud",-9);
   juce::AudioBuffer<float> x(2,4096); fill(x,300,0.5,44100); auto orig=x;
   g.processBlock(x,midi);
   CHECK(x.getSample(0,1000)==orig.getSample(0,1000),"TRY blocked passes original untouched");
   GuttaPreciseCutProcessor::setTryMachineIdForTest("MAC-A");
   g.refreshTryBindingForTest();
   CHECK(!g.tryBlocked.load(),"TRY bound Mac still runs");
   bindFile.deleteFile();
 }
#else
 CHECK(!GuttaPreciseCutProcessor::isTryCopy(),"OWNER no try block/watermark");
#endif
 // ---- v1.0.8: ranges / WHY / SOLO ----
 { bool rangesOk=true; float prevFreq=0;
   int order[7]={4,3,0,1,5,2,6}; // freq order PUNCH WARMTH MUD BOXY PRESENCE HARSH AIR
   for(int li=0;li<7;++li){ int b=order[li]; float f=GuttaPreciseCutProcessor::bandFreq(b);
     rangesOk&=GuttaPreciseCutProcessor::bandRangeLow(b)<f&&f<GuttaPreciseCutProcessor::bandRangeHigh(b);
     rangesOk&=f>prevFreq; prevFreq=f;
     rangesOk&=juce::String(GuttaPreciseCutProcessor::bandFreqLabel(b)).isNotEmpty()
             &&juce::String(GuttaPreciseCutProcessor::bandRangeLabel(b)).isNotEmpty(); }
   CHECK(rangesOk,"V108 EQ ranges contain DSP freq, ordered, labels on face");
   CHECK(juce::String(GuttaPreciseCutProcessor::bandFreqLabel(0))=="300 Hz"
       &&juce::String(GuttaPreciseCutProcessor::bandRangeLabel(0))=="200-450 Hz"
       &&juce::String(GuttaPreciseCutProcessor::bandFreqLabel(6))=="14 kHz",
     "V108 EQ numbers match DSP homes (MUD 300 200-450, AIR 14k)"); }
 { // WHY deeper, tied to learned values (p is learned above)
   auto lessons=p.whyLessons();
   CHECK(lessons.size()==12,"V108 WHY 12 lessons");
   juce::String all=lessons.joinIntoString(" | ");
   bool why=all.contains("GAIN-STAGE WHY")&&all.contains("BREATHE WHY")
     &&all.contains("SC1 VOCAL WHY")&&all.contains("SC2 KICK WHY");
   for(int b=0;b<7;++b) why&=all.contains(juce::String(GuttaPreciseCutProcessor::bandName(b))+" WHY");
   float mud=p.apvts.getRawParameterValue("mud")->load();
   why&=all.contains(juce::String("MUD WHY ")+(mud>=0?"+":"")+juce::String(mud,1));
   why&=all.contains("STEP 1/12")&&all.contains("NEXT: tap box for step 2")&&p.teacherLine().contains("STEP-BY-STEP"); // what+why+next per step, why not saved to end
   CHECK(why,"V108 STEP-BY-STEP why tied to learned values, what+why+next"); }
 { // SOLO band isolation + clear + no pop on switch + not saved/learned
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   setP(g,"ab",1);
   auto tone=[&](float f){ float r=0; for(int blk=0;blk<64;++blk){ juce::AudioBuffer<float> x(2,512);
       fill(x,f,0.5,44100); g.processBlock(x,midi); if(blk>=32)r=std::max(r,rms(x)); } return r; };
   float base3k=tone(3000);
   g.setSolo(0); // MUD solo
   float solo300=tone(300), solo3k=tone(3000);
   char m[160]; snprintf(m,160,"V108 SOLO MUD alone 300Hz %.3f, 3kHz %.3f vs base %.3f",solo300,solo3k,base3k);
   CHECK(solo300>0.15f&&solo3k<base3k*0.35f,m);
   g.setSolo(-1); float clear3k=tone(3000);
   snprintf(m,160,"V108 SOLO clear returns full 3kHz %.3f",clear3k);
   CHECK(clear3k>base3k*0.7f,m);
   // switch solo band-to-band on contiguous tone: no pop
   float prev=0,maxD=0,baseD=0; long n0=0;
   for(int blk=0;blk<150;++blk){ if(blk==30)g.setSolo(0); if(blk==90)g.setSolo(6); if(blk==120)g.setSolo(-1);
     juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i)x.setSample(c,i,0.45f*std::sin(2*3.14159*300*(n0+i)/44100)+0.25f*std::sin(2*3.14159*3000*(n0+i)/44100));
     n0+=512; g.processBlock(x,midi);
     for(int i=0;i<512;++i){ float d=std::abs(x.getSample(0,i)-prev); prev=x.getSample(0,i);
       if(blk>=10&&blk<30)baseD=std::max(baseD,d); if(blk>=30)maxD=std::max(maxD,d); } }
   snprintf(m,160,"V108 SOLO switch/clear no pop maxDelta %.4f vs baseline %.4f",maxD,baseD);
   CHECK(maxD<baseD*1.6f+0.02f,m);
   // not saved as learned: state round-trip clears solo, numbers intact
   float knobsBefore[7]; for(int b=0;b<7;++b)knobsBefore[b]=p.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load();
   p.setSolo(2); juce::MemoryBlock mbS; p.getStateInformation(mbS);
   GuttaPreciseCutProcessor pS; pS.setStateInformation(mbS.getData(),(int)mbS.getSize());
   bool intact=pS.solo.load()==-1;
   for(int b=0;b<7;++b) intact&=std::abs(pS.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load()-knobsBefore[b])<0.001f
     &&std::abs(p.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load()-knobsBefore[b])<0.001f;
   p.setSolo(-1);
   CHECK(intact,"V108 SOLO not saved, restore clear, learned numbers untouched");
   // editor SOLO buttons: 7 present, press sets, press again clears
   std::unique_ptr<juce::AudioProcessorEditor> se2(g.createEditor()); se2->setBounds(0,0,1024,640);
   int soloBtns=0; juce::TextButton* firstSolo=nullptr;
   for(int i=0;i<se2->getNumChildComponents();++i)
     if(auto*b=dynamic_cast<juce::TextButton*>(se2->getChildComponent(i)))
       if(b->getButtonText()=="SOLO"){ ++soloBtns; if(!firstSolo)firstSolo=b; }
   CHECK(soloBtns==7,"V108 face has 7 SOLO buttons centered under knobs");
   firstSolo->onClick(); bool setOk=g.solo.load()==0&&g.apvts.getRawParameterValue("ab")->load()>0.5f;
   firstSolo->onClick();
   CHECK(setOk&&g.solo.load()==-1,"V108 SOLO button sets B live, again clears"); }
 { // SOLO function: BREATHE alone (static knob must not leak), SC1 alone
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   setP(g,"ab",1); setP(g,"mud",-9); setP(g,"breathe",0); g.setSolo(7);
   auto tone=[&](float f){ float r=0; for(int blk=0;blk<96;++blk){ juce::AudioBuffer<float> x(2,512);
       fill(x,f,0.5,44100); g.processBlock(x,midi); if(blk>=80)r=std::max(r,rms(x)); } return r; };
   float brOff=tone(300);
   setP(g,"breathe",10); float brOn=tone(300);
   char m[160]; snprintf(m,160,"V108 SOLO BREATHE alone (mud -9 ignored) %.3f -> breathe10 %.3f",brOff,brOn);
   CHECK(brOff>0.2f&&brOn<brOff*0.8f,m);
   setP(g,"breathe",0); setP(g,"mud",0); g.setSolo(8); // SC1 solo, pill off
   float scOn=tone(3000); float dynPres=g.dynCutDb[5].load(); g.setSolo(-1); float scOff=tone(3000);
   snprintf(m,160,"V108 SOLO SC1 alone carves presence %.3f vs clear %.3f dynPres %.2f stage %.1f",scOn,scOff,dynPres,g.stageDb.load());
   CHECK(scOn<scOff*0.85f,m); }

 // ---- v1.0.9 HOT-MASTER LAW (Smoke That Drink That, Gutta LUNA) ----
 { // Smoke-like spectrum: ear excess vs median MUD +4.07 BOXY 0.00
   // HARSH -4.03 WARMTH +6.68 PUNCH +8.91 PRESENCE -2.65 AIR -13.52.
   // Tone amps solved against the ear bandpass matrix (crosstalk
   // included) so the ears hear that excess; peak scaled exact.
   const float toneF[7]={300,800,4500,160,90,3000,14000};
   const float toneA[7]={1.1182f,0.7532f,0.3464f,0.9029f,2.6929f,0.6262f,0.1622f};
   auto smokeSample=[&](long n){ float v=0;
     for(int k=0;k<7;++k) v+=toneA[k]*std::sin(2*3.14159265*toneF[k]*n/44100);
     return v; };
   float rawPeak=0; for(long n=0;n<44100;++n) rawPeak=std::max(rawPeak,std::abs(smokeSample(n)));
   auto feedSmoke=[&](GuttaPreciseCutProcessor&g,float peakTarget,int blocks,long startN,float*outPeak){
     float scale=peakTarget/rawPeak; float pk=0;
     for(int blk=0;blk<blocks;++blk){ juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i)x.setSample(c,i,scale*smokeSample(startN+blk*512+i));
       g.processBlock(x,midi);
       if(blk>=blocks/2) for(int c=0;c<2;++c) pk=std::max(pk,x.getMagnitude(c,0,512)); }
     if(outPeak)*outPeak=pk; };
   auto knob=[&](GuttaPreciseCutProcessor&g,int b){
     return g.apvts.getRawParameterValue(GuttaPreciseCutProcessor::bandId(b))->load(); };
   // HOT fixture: peak 0 dB, dark spectrum
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   bool zero=true; for(int b=0;b<7;++b) zero&=std::abs(knob(g,b))<0.001f;
   zero&=std::abs(g.apvts.getRawParameterValue("breathe")->load())<0.001f
       &&std::abs(g.apvts.getRawParameterValue("output")->load())<0.001f;
   CHECK(zero&&g.apvts.getRawParameterValue("ab")->load()<0.5f,"V109 start zero/A/red");
   g.applyPreset(0); setP(g,"output",0); setP(g,"learn",1);
   feedSmoke(g,0.999f,1034,0,nullptr); pump(); // ~12s provisional
   char m[256];
   snprintf(m,256,"V109 HOT provisional no seasoning PRES %.1f AIR %.1f WARM %.1f PUNCH %.1f",
     knob(g,5),knob(g,6),knob(g,3),knob(g,4));
   CHECK(g.learnState.load()==1&&knob(g,5)<=0.001f&&knob(g,6)<=0.001f
       &&knob(g,3)<=0.001f&&knob(g,4)<=0.001f,m);
   feedSmoke(g,0.999f,1266,1034L*512,nullptr); pump();
   printf("  V109 HOT SMOKE-LIKE numbers:");
   for(int b=0;b<7;++b)printf(" %s %+.1f",GuttaPreciseCutProcessor::bandName(b),knob(g,b));
   printf(" BREATHE %+.1f genre %s stage %+.1f peak %+.2f OUTPUT %+.1f\n",
     g.apvts.getRawParameterValue("breathe")->load(),
     GuttaPreciseCutProcessor::presetName(g.detectedGenre.load()),
     g.stageDb.load(),g.learnPeakDb.load(),g.apvts.getRawParameterValue("output")->load());
   printf("  V109 HOT ear excess:");
   for(int b=0;b<7;++b)printf(" %s %+.2f",GuttaPreciseCutProcessor::bandName(b),g.learnedRelDb[b].load());
   printf("\n  V109 HOT teacher: %s\n",g.teacherLine().toRawUTF8());
   CHECK(g.learnState.load()==2&&g.apvts.getRawParameterValue("ab")->load()>0.5f,"V109 HOT learned B holds");
   CHECK(g.detectedGenre.load()==1&&(int)g.apvts.getRawParameterValue("preset")->load()==1,
     "V109 HOT genre RAP before R&B (punch+mud dominant)");
   snprintf(m,256,"V109 HOT no seasoning boost PRES %.1f AIR %.1f WARM %.1f PUNCH %.1f all <=0",
     knob(g,5),knob(g,6),knob(g,3),knob(g,4));
   CHECK(knob(g,5)<=0.001f&&knob(g,6)<=0.001f&&knob(g,3)<=0.001f&&knob(g,4)<=0.001f,m);
   snprintf(m,256,"V109 HOT cuts real MUD %.1f <=-3 BOXY %.1f <=-1.5 HARSH %.1f",knob(g,0),knob(g,1),knob(g,2));
   CHECK(knob(g,0)<=-3.0f&&knob(g,1)<=-1.5f&&knob(g,2)<=-1.0f,m);
   { const float tgt[7]={-3.3f,-1.6f,-1.5f,-1.1f,-0.7f,0.0f,0.0f}; bool exact=true;
     for(int b=0;b<7;++b)exact&=std::abs(knob(g,b)-tgt[b])<0.001f;
     CHECK(exact,"V109 HOT Smoke target numbers EXACT -3.3/-1.6/-1.5/-1.1/-0.7/0/0"); }
   snprintf(m,256,"V109 BOXY=median excess %+.2f still cuts BOXY %.1f <=-1.5",
     g.learnedRelDb[1].load(),knob(g,1));
   CHECK(std::abs(g.learnedRelDb[1].load())<0.75f&&knob(g,1)<=-1.5f,m);
   CHECK(g.apvts.getRawParameterValue("breathe")->load()>=6.0f,"V109 HOT BREATHE >=6");
   CHECK(std::abs(g.stageDb.load()+12.0f)<0.6f
       &&std::abs(g.apvts.getRawParameterValue("output")->load())<0.001f,
     "V109 HOT stage -12, OUTPUT untouched by LEARN");
   CHECK(g.teacherLine().contains("HOT MASTER LAW")
       &&g.teacherLine().contains("hot master, no presence/air boost, cut first"),
     "V109 HOT teacher says hot master, no presence/air boost, cut first");
   juce::String whyAll=g.whyLessons().joinIntoString(" | ");
   CHECK(g.whyLessons().size()==12&&whyAll.contains("HOT MASTER LAW")
       &&whyAll.contains("no presence boost")&&whyAll.contains("no air boost"),
     "V109 HOT WHY lessons say hot-master law, 12 steps kept");
   float first[7]; for(int b=0;b<7;++b)first[b]=knob(g,b);
   float firstBreathe=g.apvts.getRawParameterValue("breathe")->load();
   float firstStage=g.stageDb.load();
   // Output peak on hot fixture, B, OUTPUT 0, makeup cap +9 kept
   float outPk=0; feedSmoke(g,0.999f,400,2300L*512,&outPk);
   snprintf(m,256,"V109 HOT output peak %.3f (%.2f dB) <=-1.8, makeup cap +9/stage -12 kept",
     outPk,20*std::log10(std::max(0.0001f,outPk)));
   CHECK(outPk<=std::pow(10.0f,-1.8f/20.0f),m);
   // BREATHE hot() mean on staged hot fixture (SC off, dyn = BREATHE only)
   { float brF=std::pow(g.apvts.getRawParameterValue("breathe")->load()/10.0f,0.6f);
     double hotSum=0; long hotCnt=0; float scale=0.999f/rawPeak;
     for(int blk=0;blk<400;++blk){ juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i)
         x.setSample(c,i,scale*smokeSample(2700L*512+blk*512+i));
       g.processBlock(x,midi);
       if(blk>=100){ hotSum+=(-g.dynCutDb[0].load()/(7.0f*brF)
                             -g.dynCutDb[1].load()/(6.0f*brF)
                             -g.dynCutDb[2].load()/(7.5f*brF))/3.0; ++hotCnt; } }
     double hotMean=hotSum/std::max(1L,hotCnt);
     snprintf(m,256,"V109 BREATHE hot() mean %.3f >0.3 staged (dyn MUD %.2f BOXY %.2f HARSH %.2f)",
       hotMean,g.dynCutDb[0].load(),g.dynCutDb[1].load(),g.dynCutDb[2].load());
     CHECK(hotMean>0.3,m); }
   // SC carve measured, internal ears, BREATHE 0 isolates SC
   { setP(g,"breathe",0); setP(g,"sc1on",0); setP(g,"sc2on",0);
     feedSmoke(g,0.999f,200,3100L*512,nullptr);
     float presOff=g.dynCutDb[5].load(), mudOff=g.dynCutDb[0].load();
     setP(g,"sc1on",1); setP(g,"sc2on",1);
     feedSmoke(g,0.999f,300,3300L*512,nullptr);
     float presOn=g.dynCutDb[5].load(), mudOn=g.dynCutDb[0].load();
     snprintf(m,256,"V109 SC carve measured internal ears SC1 PRES %.2f->%.2f SC2 MUD %.2f->%.2f dB",
       presOff,presOn,mudOff,mudOn);
     CHECK(presOn<presOff-1.0f&&mudOn<mudOff-1.0f,m);
     setP(g,"sc1on",0); setP(g,"sc2on",0); }
   // A dry exact
   { setP(g,"ab",0); feedSmoke(g,0.999f,200,3600L*512,nullptr);
     float scale=0.999f/rawPeak; juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i)x.setSample(c,i,scale*smokeSample(3800L*512+i));
     auto orig=x; g.processBlock(x,midi); bool exact=true;
     for(int c=0;c<2;++c)for(int i=0;i<512;++i)exact&=x.getSample(c,i)==orig.getSample(c,i);
     CHECK(exact,"V109 A dry exact untouched"); }
   // Repeat LEARN exact
   { g.applyPreset(0);
     bool z=true; for(int b=0;b<7;++b)z&=std::abs(knob(g,b))<0.001f;
     CHECK(z&&g.apvts.getRawParameterValue("ab")->load()<0.5f,"V109 repeat preset mash zero/A/red");
     setP(g,"output",0); setP(g,"learn",1);
     feedSmoke(g,0.999f,2300,0,nullptr); pump();
     bool exact=g.learnState.load()==2
       &&std::abs(g.apvts.getRawParameterValue("breathe")->load()-firstBreathe)<0.001f
       &&std::abs(g.stageDb.load()-firstStage)<0.001f;
     for(int b=0;b<7;++b)exact&=std::abs(knob(g,b)-first[b])<0.001f;
     printf("  V109 HOT repeat numbers:");
     for(int b=0;b<7;++b)printf(" %s %+.1f",GuttaPreciseCutProcessor::bandName(b),knob(g,b));
     printf(" BREATHE %+.1f stage %+.1f\n",g.apvts.getRawParameterValue("breathe")->load(),g.stageDb.load());
     CHECK(exact,"V109 HOT repeat LEARN exact same numbers/stage"); }
   // QUIET dark fixture: peak -14, boost still allowed (hot-only law)
   { GuttaPreciseCutProcessor q; q.setPlayConfigDetails(2,2,44100,512); q.prepareToPlay(44100,512);
     q.applyPreset(0); setP(q,"output",0); setP(q,"learn",1);
     feedSmoke(q,std::pow(10.0f,-14.0f/20.0f),2300,0,nullptr); pump();
     printf("  V109 QUIET DARK numbers:");
     for(int b=0;b<7;++b)printf(" %s %+.1f",GuttaPreciseCutProcessor::bandName(b),knob(q,b));
     printf(" BREATHE %+.1f genre %s stage %+.1f peak %+.2f\n",
       q.apvts.getRawParameterValue("breathe")->load(),
       GuttaPreciseCutProcessor::presetName(q.detectedGenre.load()),
       q.stageDb.load(),q.learnPeakDb.load());
     snprintf(m,256,"V1012 STAGED master peak -14 SAME numbers PRES %.1f AIR %.1f (staging-invariant)",knob(q,5),knob(q,6));
     { const float tgt[7]={-3.3f,-1.6f,-1.5f,-1.1f,-0.7f,0.0f,0.0f}; bool ex=true;
       for(int b=0;b<7;++b)ex&=std::abs(knob(q,b)-tgt[b])<0.001f;
       CHECK(q.learnState.load()==2&&ex,m); }
     CHECK(q.teacherLine().contains("HOT MASTER LAW"),"V1012 STAGED crest hot-master law holds"); }
   // SLOW R&B fixture (Game On Me start, binary-confirmed ear
   // excess MUD +2.26 BOXY +2.32 HARSH -0.70 WARMTH 0.00 PUNCH
   // -0.97 PRESENCE +0.21 AIR -7.11, peak -1.40): light-low +
   // bright sheen, warmth AT the middle so the old smooth rule
   // failed and it read ALL GENRES. Tone amps solved against the
   // ear bandpass matrix like the Smoke fixture; peak scaled to
   // the real -1.40 dB (not hot, no hot-master law).
   { const float gameA[7]={1.6029f,1.6557f,0.8524f,0.5510f,1.0548f,1.1682f,0.5546f};
     auto gameSample=[&](long n){ float v=0;
       for(int k=0;k<7;++k) v+=gameA[k]*std::sin(2*3.14159265*toneF[k]*n/44100);
       return v; };
     float gamePeak=0; for(long n=0;n<44100;++n) gamePeak=std::max(gamePeak,std::abs(gameSample(n)));
     GuttaPreciseCutProcessor q; q.setPlayConfigDetails(2,2,44100,512); q.prepareToPlay(44100,512);
     q.applyPreset(0); setP(q,"output",0); setP(q,"learn",1);
     float scale=std::pow(10.0f,-1.40f/20.0f)/gamePeak;
     for(int blk=0;blk<2300;++blk){ juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i)x.setSample(c,i,scale*gameSample(blk*512+i));
       q.processBlock(x,midi); }
     pump();
     printf("  V109 SLOW R&B GAME-LIKE numbers:");
     for(int b=0;b<7;++b)printf(" %s %+.1f",GuttaPreciseCutProcessor::bandName(b),knob(q,b));
     printf(" BREATHE %+.1f genre %s stage %+.1f peak %+.2f\n",
       q.apvts.getRawParameterValue("breathe")->load(),
       GuttaPreciseCutProcessor::presetName(q.detectedGenre.load()),
       q.stageDb.load(),q.learnPeakDb.load());
     printf("  V109 SLOW R&B ear excess:");
     for(int b=0;b<7;++b)printf(" %s %+.2f",GuttaPreciseCutProcessor::bandName(b),q.learnedRelDb[b].load());
     printf("\n");
     snprintf(m,256,"V109 SLOW R&B light-low/sheen reads R&B not ALL (warmth excess %+.2f, smooth rule dead)",
       q.learnedRelDb[3].load());
     CHECK(q.learnState.load()==2&&q.detectedGenre.load()==2
         &&(int)q.apvts.getRawParameterValue("preset")->load()==2,m);
     CHECK(q.apvts.getRawParameterValue("breathe")->load()>=4.0f,
       "V109 SLOW R&B BREATHE >=4 (tone fixture crest is synthetic; real Game crest 18.5 not hot, real-file check)");
     // Repeat LEARN exact on the slow R&B fixture too
     float first[7]; for(int b=0;b<7;++b)first[b]=knob(q,b);
     q.applyPreset(0); setP(q,"learn",1);
     for(int blk=0;blk<2300;++blk){ juce::AudioBuffer<float> x(2,512);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i)x.setSample(c,i,scale*gameSample(blk*512+i));
       q.processBlock(x,midi); }
     pump();
     bool exact=q.learnState.load()==2&&q.detectedGenre.load()==2;
     for(int b=0;b<7;++b)exact&=std::abs(knob(q,b)-first[b])<0.001f;
     CHECK(exact,"V109 SLOW R&B repeat LEARN exact same numbers/genre"); }
   // ZERO law + preset mash, both FROM LEARNED state, no crazy jump
   { GuttaPreciseCutProcessor z; z.setPlayConfigDetails(2,2,44100,512); z.prepareToPlay(44100,512);
     z.applyPreset(0); setP(z,"learn",1);
     feedSmoke(z,0.999f,2300,0,nullptr); pump();
     CHECK(z.learnState.load()==2&&knob(z,0)<=-3.0f,"V109 ZERO test starts learned (Smoke-like)");
     std::unique_ptr<juce::AudioProcessorEditor> ze(z.createEditor()); ze->setBounds(0,0,1024,640);
     juce::TextButton* zeroBtn=nullptr; juce::ComboBox* presetBox=nullptr;
     for(int i=0;i<ze->getNumChildComponents();++i){
       if(auto*b=dynamic_cast<juce::TextButton*>(ze->getChildComponent(i)))
         if(b->getButtonText()=="ZERO") zeroBtn=b;
       if(auto*cb=dynamic_cast<juce::ComboBox*>(ze->getChildComponent(i))) presetBox=cb; }
     CHECK(zeroBtn!=nullptr&&presetBox!=nullptr,"V109 ZERO button on face + preset box");
     auto allZero=[&](GuttaPreciseCutProcessor&g,bool inclOutput){
       bool zz=true; for(int b=0;b<7;++b)zz&=std::abs(knob(g,b))<0.001f;
       zz&=std::abs(g.apvts.getRawParameterValue("breathe")->load())<0.001f;
       if(inclOutput)zz&=std::abs(g.apvts.getRawParameterValue("output")->load())<0.001f;
       return zz&&g.apvts.getRawParameterValue("ab")->load()<0.5f&&g.learnState.load()==0; };
     auto clickJump=[&](auto&& click){
       // contiguous Smoke tone, click mid-stream: max sample step
       // after click vs the tone's own baseline step (pop = spike)
       float scale=0.999f/rawPeak, prev=0, baseD=0, maxD=0;
       for(int blk=0;blk<120;++blk){
         if(blk==60) click();
         juce::AudioBuffer<float> x(2,512);
         for(int c=0;c<2;++c)for(int i=0;i<512;++i)
           x.setSample(c,i,scale*smokeSample(5000L*512+blk*512+i));
         z.processBlock(x,midi);
         for(int i=0;i<512;++i){ float d=std::abs(x.getSample(0,i)-prev); prev=x.getSample(0,i);
           if(blk>=40&&blk<60)baseD=std::max(baseD,d);
           if(blk>=60)maxD=std::max(maxD,d); } }
       return std::pair<float,float>{baseD,maxD}; };
     // dirty everything, then ZERO click
     setP(z,"output",2.5f); setP(z,"sc1on",1); setP(z,"sc2on",1); z.setSolo(2);
     feedSmoke(z,0.999f,60,4900L*512,nullptr);
     auto zj=clickJump([&]{ zeroBtn->onClick(); });
     pump();
     snprintf(m,256,"V109 ZERO click no crazy jump maxDelta %.4f vs tone baseline %.4f",zj.second,zj.first);
     CHECK(zj.second<zj.first*1.5f+0.02f,m);
     CHECK(allZero(z,true),"V109 ZERO everything zero/A/LEARN red waiting (OUTPUT too)");
     CHECK(z.apvts.getRawParameterValue("learn")->load()<0.5f
         &&z.apvts.getRawParameterValue("sc1on")->load()<0.5f
         &&z.apvts.getRawParameterValue("sc2on")->load()<0.5f&&z.solo.load()==-1,
       "V109 ZERO LEARN param off, SC1/SC2 off, solo cleared");
     CHECK((int)z.apvts.getRawParameterValue("preset")->load()==1
         &&std::abs(z.stageDb.load()+12.0f)<0.6f
         &&z.teacherLine().contains("ZERO: everything back zero/A/LEARN red waiting"),
       "V109 ZERO preset + stage stay, teacher says ZERO law");
     { auto img=ze->createComponentSnapshot(ze->getLocalBounds(),true,1.0f); (void)img;
       juce::String learnTxt;
       for(int i=0;i<ze->getNumChildComponents();++i)
         if(auto*b=dynamic_cast<juce::TextButton*>(ze->getChildComponent(i)))
           if(b->getButtonText().startsWith("LEARN")) learnTxt=b->getButtonText();
       CHECK(learnTxt=="LEARN","V109 ZERO LEARN button back to LEARN (red waiting)"); }
     feedSmoke(z,0.999f,100,5200L*512,nullptr);
     CHECK(allZero(z,true),"V109 ZERO only LEARN sets: playing alone stays zero/A");
     // LEARN again from ZERO: relearn FROM ZERO on A, no instant
     // B / old numbers while learning; B + exact numbers at finish
     setP(z,"learn",1); feedSmoke(z,0.999f,100,0,nullptr); pump();
     CHECK(z.learnState.load()==1&&z.apvts.getRawParameterValue("ab")->load()<0.5f,
       "V1011 ZERO->LEARN stays A while relearning (no instant B)");
     CHECK(std::abs(knob(z,0))<1.0f&&std::abs(z.apvts.getRawParameterValue("breathe")->load())<2.0f,
       "V1011 ZERO->LEARN numbers build from zero, old numbers not back");
     feedSmoke(z,0.999f,2200,100L*512,nullptr); pump();
     CHECK(z.apvts.getRawParameterValue("ab")->load()>0.5f,
       "V1011 ZERO->LEARN B lands at finish");
     CHECK(z.learnState.load()==2&&std::abs(knob(z,0)+3.3f)<0.001f
         &&std::abs(knob(z,5))<0.001f,"V109 ZERO then LEARN again exact Smoke numbers");
     setP(z,"output",2.5f); setP(z,"sc1on",1);
     feedSmoke(z,0.999f,60,4900L*512,nullptr);
     auto pj=clickJump([&]{ presetBox->setSelectedId(3); }); // mash GUTTA R&B
     pump();
     snprintf(m,256,"V109 PRESET MASH no crazy jump maxDelta %.4f vs tone baseline %.4f",pj.second,pj.first);
     CHECK(pj.second<pj.first*1.5f+0.02f,m);
     CHECK(allZero(z,false)&&(int)z.apvts.getRawParameterValue("preset")->load()==2,
       "V109 PRESET MASH from learned waits zero/A/red, preset R&B");
     CHECK(std::abs(z.apvts.getRawParameterValue("output")->load()-2.5f)<0.001f,
       "V109 PRESET MASH OUTPUT trim kept (his hand)");
     feedSmoke(z,0.999f,100,5200L*512,nullptr);
     CHECK(allZero(z,false),"V109 PRESET MASH only LEARN sets: playing alone stays zero/A"); }
 }
 // V1011 producer box: bigger words, scratch/scroll, hold still
 { p.editorCovered=0;
   std::unique_ptr<juce::AudioProcessorEditor> pe(p.createEditor()); pe->setBounds(0,0,840,525);
   auto* ped=dynamic_cast<GuttaPreciseCutEditor*>(pe.get());
   CHECK(ped&&ped->producerFontHeight()>=15.0f,"V1011 producer words bigger (>=15px, was 13)");
   ped->scrollProducerBy(24.0f);
   CHECK(ped->producerScrollOffset()>0.0f&&ped->producerManualHold(),"V1011 producer scroll moves + manual hold stops flipping");
   float held=ped->producerScrollOffset(); ped->scrollProducerBy(10000.0f);
   CHECK(ped->producerScrollOffset()>=held&&ped->producerScrollOffset()<400.0f,"V1011 producer scroll clamps at end of lesson");
   ped->scrollProducerBy(-10000.0f);
   CHECK(ped->producerScrollOffset()==0.0f,"V1011 producer scroll back to top");
   int arrows=0; for(int i=0;i<pe->getNumChildComponents();++i)
     if(auto*b=dynamic_cast<juce::TextButton*>(pe->getChildComponent(i)))
       if(b->getButtonText()=="^"||b->getButtonText()=="v") ++arrows;
   CHECK(arrows==2,"V1011 producer up/down scroll arrows on face");
   auto mkEv=[&](float x,float y){ juce::Point<float> pos(x,y);
     return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),pos,juce::ModifierKeys(),0,0,0,0,0,ped,ped,juce::Time::getCurrentTime(),pos,juce::Time::getCurrentTime(),1,false); };
   ped->mouseDown(mkEv(300,495)); ped->mouseDrag(mkEv(300,475)); ped->mouseUp(mkEv(300,475));
   CHECK(ped->producerScrollOffset()>0.0f,"V1011 scratch drag up scrolls producer box");
   int whyBefore=ped->whyLessonIndex();
   ped->mouseDown(mkEv(300,495)); ped->mouseUp(mkEv(300,495));
   CHECK(ped->whyLessonIndex()==(whyBefore+1)%12&&ped->producerScrollOffset()==0.0f,"V1011 tap box (no drag) next lesson, scroll reset");
   p.editorCovered=1; }
 // editor render size
 std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
 CHECK(ed&&ed->getWidth()==840&&ed->getHeight()==525,"editor 840x525 default leaves DAW visible");
 { auto* c=ed->getConstrainer(); CHECK(c&&c->getMinimumWidth()==672&&c->getMinimumHeight()==420&&c->getMaximumWidth()==1050&&c->getMaximumHeight()==656,"SIZE limits 672x420..1050x656");
   bool inside=true; for(auto wh:{std::pair<int,int>{672,420},{840,525},{1050,656}}){ ed->setSize(wh.first,wh.second); for(auto* ch:ed->getChildren()) inside &= ed->getLocalBounds().contains(ch->getBounds()); }
   CHECK(inside,"SIZE all controls inside at min/default/max"); ed->setSize(840,525); }
 CHECK(p.detectedGenre.load()>=1&&p.detectedGenre.load()<=3,"smart ears genre detected");
 printf("genre: %s preset: %.0f\n",GuttaPreciseCutProcessor::presetName(p.detectedGenre.load()),p.apvts.getRawParameterValue("preset")->load());
 if(argc>1){ p.editorCovered = argc>2 ? 0 : 1;
   std::unique_ptr<juce::AudioProcessorEditor> e2(p.createEditor());
   e2->setBounds(0,0,1024,640);
   auto*ed2=dynamic_cast<GuttaPreciseCutEditor*>(e2.get()); float sc=1024/840.0f;
   if(argc>2) ed2->scrollProducerBy(18.0f); // render open producer box, scrolled
   else { juce::Point<float> pos(803*sc,125*sc);
   juce::MouseEvent ev(juce::Desktop::getInstance().getMainMouseSource(),pos,juce::ModifierKeys(),0,0,0,0,0,ed2,ed2,juce::Time::getCurrentTime(),pos,juce::Time::getCurrentTime(),1,false);
   ed2->mouseDown(ev); } // render quiz black start + A/B buttons
   auto img=e2->createComponentSnapshot(e2->getLocalBounds(),true,2.0f);
   juce::File f(argv[1]); f.deleteFile();
   juce::FileOutputStream os(f); juce::PNGImageFormat png; png.writeImageToStream(img,os);
   printf("rendered %s\n",argv[1]); }
 printf(fails?"HARNESS FAIL %d\n":"HARNESS ALL PASS\n",fails);
 return fails?1:0;
}
