#include "Source/PluginProcessor.h"
#include "Source/PluginEditor.h"
#include <cmath>
#include <cstdio>
static int fails=0;
#define CHECK(c,m) do{ printf("%s %s\n",(c)?"PASS":"FAIL",m); if(!(c)) ++fails; }while(0)
static float rms(juce::AudioBuffer<float>&b){double s=0;for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i)s+=b.getSample(c,i)*b.getSample(c,i);return (float)std::sqrt(s/(b.getNumChannels()*b.getNumSamples()));}
static void fill(juce::AudioBuffer<float>&b,float f,float a,double sr){for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i)b.setSample(c,i,a*std::sin(2*3.14159265*f*i/sr));}
static void setP(GuttaPreciseCutProcessor&p,const char*id,float v){auto*par=p.apvts.getParameter(id);par->setValueNotifyingHost(par->convertTo0to1(v));}
int main(int argc,char**argv){
 juce::ScopedJuceInitialiser_GUI init;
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
   CHECK(fe&&fe->getWidth()==1024&&fe->getHeight()==640,"FRESH editor 1024x640 right-sized 1280x800");
 }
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
 for(int blk=0;blk<800;++blk){ juce::AudioBuffer<float> x(2,512);
   for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;x.setSample(c,i,0.6f*std::sin(2*3.14159*300*n/44100)+0.2f*std::sin(2*3.14159*90*n/44100)+0.15f*std::sin(2*3.14159*3000*n/44100));}
   p.processBlock(x,midi); }
 CHECK(p.learnState.load()==2,"LEARN learned + holds");
 CHECK(p.apvts.getRawParameterValue("mud")->load()<-1.0f,"LEARN cuts mud first");
 printf("teacher: %s\n",p.teacherLine().toRawUTF8());
 CHECK(p.teacherLine().contains("CUT FIRST"),"teacher tells moves, no pro standards");
 CHECK(p.apvts.getRawParameterValue("ab")->load()>0.5f,"LEARN flips B green holds");
 printf("stage: peak %.1f dB stage %.1f dB\n",p.learnPeakDb.load(),p.stageDb.load());
 CHECK(p.teacherLine().contains("GAIN STAGED"),"teacher tells gain staging");
 CHECK(std::abs((p.learnPeakDb.load()+p.stageDb.load())-(-12.0f))<0.6f,"gain staged peak to about -12");
 { // B output of same hot beat sits near staged level, not hot
   float pk=0; for(int blk=0;blk<60;++blk){ juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;x.setSample(c,i,0.6f*std::sin(2*3.14159*300*n/44100)+0.2f*std::sin(2*3.14159*90*n/44100)+0.15f*std::sin(2*3.14159*3000*n/44100));}
     p.processBlock(x,midi); if(blk>20) for(int c=0;c<2;++c) pk=std::max(pk,x.getMagnitude(c,0,512)); }
   char m2[96]; snprintf(m2,96,"staged B peak %.3f (about -12, EQ may move it)",pk);
   CHECK(pk>0.08f&&pk<0.45f,m2); }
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
   for(int blk=0;blk<800;++blk){ juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;float v=0;
       for(int k=0;k<5;++k)v+=pr.a[k]*std::sin(2*3.14159*pr.f[k]*n/44100);
       x.setSample(c,i,v*0.5f);}
     g.processBlock(x,midi);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i)peak=std::max(peak,std::abs(x.getSample(c,i))); }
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
   float c0=crest(0),c6=crest(6); char m4[96];
   snprintf(m4,96,"WARMTH character crest %.2f -> %.2f (glow, loudness-matched)",c0,c6);
   CHECK(std::abs(c6-c0)>0.08f,m4); }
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
   CHECK(e3&&e3->getWidth()>=960&&e3->getHeight()>=600,"reopen editor big, OPEN not cut off"); }
 { // bipolar seats + LEARN turtle pace
   GuttaPreciseCutProcessor g; g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   setP(g,"breathe",-10); CHECK(g.apvts.getRawParameterValue("breathe")->load()<-9.9f,"BREATHE bipolar -10 left");
   setP(g,"output",-9); CHECK(g.apvts.getRawParameterValue("output")->load()<-8.9f,"OUTPUT bipolar -9 left, 0 middle");
   setP(g,"breathe",0); setP(g,"output",0);
   CHECK(std::abs(g.apvts.getRawParameterValue("breathe")->load())<0.01f,"BREATHE 0 middle seat");
   g.applyPreset(0); setP(g,"learn",1);
   for(int blk=0;blk<300;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,300,0.5,44100); g.processBlock(x,midi); }
   CHECK(g.learnState.load()==1,"LEARN turtle: still listening at ~3.5s");
   for(int blk=0;blk<500;++blk){ juce::AudioBuffer<float> x(2,512); fill(x,300,0.5,44100); g.processBlock(x,midi); }
   CHECK(g.learnState.load()==2,"LEARN done after words+beat listen (~8s)"); }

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
   clickDot(); auto*a=findBtn("A:"); auto*b=findBtn("B:");
   CHECK(a&&b&&a->isVisible()&&b->isVisible(),"QUIZ A/B press buttons show");
   auto c0=boxPixel(); CHECK(c0.getRed()<25&&c0.getGreen()<25&&c0.getBlue()<25,"QUIZ box black start after LEARN");
   a->onClick(); auto c1=boxPixel();
   CHECK(c1.getGreen()>c1.getRed()+20,"QUIZ right A turns box green");
   clickDot(); clickDot(); a=findBtn("A:"); b=findBtn("B:");
   auto c2=boxPixel(); CHECK(c2.getRed()<25&&c2.getGreen()<25,"QUIZ next question resets black");
   a->onClick(); auto c3=boxPixel();
   CHECK(c3.getRed()>c3.getGreen()+20,"QUIZ wrong A turns box red");
   bool pressOpen=false; for(int i=0;i<qe->getNumChildComponents();++i)
     if(auto*btn=dynamic_cast<juce::TextButton*>(qe->getChildComponent(i))) pressOpen|=btn->getButtonText()=="PRESS OPEN";
   CHECK(pressOpen,"QUIZ wrong says PRESS OPEN");
   b->onClick(); auto c4=boxPixel();
   CHECK(c4.getRed()>c4.getGreen()+20,"QUIZ answer locks, colour triggers only first answer");
 }
 // editor render size
 std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
 CHECK(ed&&ed->getWidth()==1024&&ed->getHeight()==640,"editor 1024x640 v14 face bigger right-sized");
 CHECK(p.detectedGenre.load()>=1&&p.detectedGenre.load()<=3,"smart ears genre detected");
 printf("genre: %s preset: %.0f\n",GuttaPreciseCutProcessor::presetName(p.detectedGenre.load()),p.apvts.getRawParameterValue("preset")->load());
 if(argc>1){ std::unique_ptr<juce::AudioProcessorEditor> e2(p.createEditor());
   e2->setBounds(0,0,1024,640);
   auto*ed2=dynamic_cast<GuttaPreciseCutEditor*>(e2.get()); float sc=1024/840.0f;
   juce::Point<float> pos(803*sc,125*sc);
   juce::MouseEvent ev(juce::Desktop::getInstance().getMainMouseSource(),pos,juce::ModifierKeys(),0,0,0,0,0,ed2,ed2,juce::Time::getCurrentTime(),pos,juce::Time::getCurrentTime(),1,false);
   ed2->mouseDown(ev); // render quiz black start + A/B buttons
   auto img=e2->createComponentSnapshot(e2->getLocalBounds(),true,2.0f);
   juce::File f(argv[1]); f.deleteFile();
   juce::FileOutputStream os(f); juce::PNGImageFormat png; png.writeImageToStream(img,os);
   printf("rendered %s\n",argv[1]); }
 printf(fails?"HARNESS FAIL %d\n":"HARNESS ALL PASS\n",fails);
 return fails?1:0;
}
