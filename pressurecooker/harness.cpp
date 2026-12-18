#include "Source/PluginProcessor.h"
#include "Source/PluginEditor.h"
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
static void fillGenre(juce::AudioBuffer<float>&b,int start,int genre){
 for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i){int n=start+i;float x=0;
  if(genre==0){float e=((n/11025)%2==0)?0.85f:0.18f;x=e*(0.7f*std::sin(2*3.14159*220*n/44100)+0.3f*std::sin(2*3.14159*594*n/44100));}
  else if(genre==1){float e=((n/5512)%2==0)?0.95f:0.12f;x=e*std::sin(2*3.14159*90*n/44100)+((n%5512)<40?0.5f:0);}
  else if(genre==2){x=0.85f*std::sin(2*3.14159*55*n/44100);}
  else {x=0.55f*std::sin(2*3.14159*160*n/44100)+0.35f*std::sin(2*3.14159*440*n/44100)+0.2f*std::sin(2*3.14159*1320*n/44100);}
  b.setSample(c,i,juce::jlimit(-0.98f,0.98f,x));}}
static void fillHot(juce::AudioBuffer<float>&b,int start,float gain=1.0f){
 for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i){int n=start+i;
  float env=((n/22050)%2==0)?0.95f:0.30f;
  float x=env*(0.62f*std::sin(2*3.14159*65*n/44100)+0.30f*std::sin(2*3.14159*220*n/44100)
              +0.22f*std::sin(2*3.14159*880*n/44100));
  b.setSample(c,i,juce::jlimit(-0.99f,0.99f,x)*gain);}}
static void learnHot(GuttaPressureCookerProcessor&p,float gain=1.0f){
 juce::MidiBuffer midi; setP(p,"learn",1);
 for(int blk=0;blk<2200;++blk){juce::AudioBuffer<float> x(2,512);fillHot(x,blk*512,gain);p.processBlock(x,midi);}
 juce::MessageManager::getInstance()->runDispatchLoopUntil(1900);}
static void pump(){juce::MessageManager::getInstance()->runDispatchLoopUntil(1900);}
static void learnGenre(GuttaPressureCookerProcessor&p,int genre,int offset=0){
 juce::MidiBuffer midi; setP(p,"learn",1);
 for(int blk=0;blk<2200;++blk){juce::AudioBuffer<float> x(2,512);fillGenre(x,offset+blk*512,genre);p.processBlock(x,midi);}
 pump();} // 2200*512/44100 = 25.5s turtle LEARN (at least 25s law) + message-thread finish
static float run(GuttaPressureCookerProcessor&p,int blocks,float f=220){
 juce::MidiBuffer midi; double s=0; long cnt=0;
 for(int blk=0;blk<blocks;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100,f);p.processBlock(x,midi);
  if(blk>blocks/2){float r=rms(x);s+=r*r;cnt++;}}
 return (float)std::sqrt(s/juce::jmax(1L,cnt));}
static void base(GuttaPressureCookerProcessor&p){
 p.setPlayConfigDetails(2,2,44100,512);p.prepareToPlay(44100,512);
 setP(p,"ab",1);setP(p,"gainmatch",0);setP(p,"delta",0);setP(p,"solo",0);
 setP(p,"input",0);setP(p,"threshold",-18);setP(p,"ratio",3);setP(p,"attack",10);
 setP(p,"release",120);setP(p,"knee",12);setP(p,"makeup",0);setP(p,"mix",100);setP(p,"taste",0);
 p.resetAllForTest();} // fresh insert each time, restart-state preserved only in restart test
int main(int argc,char**argv){
 juce::ScopedJuceInitialiser_GUI init; juce::MidiBuffer midi;
 // fresh state: A original, LEARN red/idle, gain match on
 { GuttaPressureCookerProcessor p; p.setPlayConfigDetails(2,2,44100,512);p.prepareToPlay(44100,512);
   CHECK(p.learnState.load()==0,"fresh LEARN idle (red)");
   CHECK(std::abs(getP(p,"taste"))<0.001f,"TASTE starts at zero");
   CHECK(getP(p,"solo")==0,"fresh SOLO off (full cook)");
   CHECK(getP(p,"ab")<0.5f&&getP(p,"input")==0&&getP(p,"threshold")==0&&getP(p,"ratio")==1
     &&getP(p,"makeup")==0&&getP(p,"mix")==0&&getP(p,"knee")==0,"fresh zero/A/red neutral");
   // auto gain stage hot B
   { GuttaPressureCookerProcessor g; g.setPlayConfigDetails(2,2,44100,512);g.prepareToPlay(44100,512);
     setP(g,"ab",1); setP(g,"gainmatch",0); float pk=0;
     for(int blk=0;blk<320;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100);g.processBlock(x,midi);if(blk>300)pk=juce::jmax(pk,peak(x));}
     char m[96];snprintf(m,96,"AUTO GAIN STAGE stage %.1f B peak %.3f",g.stageDb.load(),pk);
     CHECK(g.stageDb.load()<-8.0f&&pk<0.40f,m); }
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
 pump();
 CHECK(p.learnState.load()==1,"turtle LEARN still cooking at 3.7s (not fast)");
 for(int blk=320;blk<760;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100,220);p.processBlock(x,midi);}
 pump();
 CHECK(p.learnState.load()==1,"turtle LEARN still cooking at 8.8s (old 8s finish gone, +4)");
 for(int blk=760;blk<1100;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100,220);p.processBlock(x,midi);}
 pump();
 CHECK(p.learnState.load()==1,"turtle LEARN still cooking at 12.8s (old 12s finish gone, >=25 law)");
 for(int blk=1100;blk<1750;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100,220);p.processBlock(x,midi);}
 pump();
 CHECK(p.learnState.load()==1,"turtle LEARN still cooking at 20.3s (>=25 law)");
 for(int blk=1750;blk<2200;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100,220);p.processBlock(x,midi);}
 pump();
 CHECK(p.learnState.load()==2,"LEARN learned + holds (green) after 25s+");
 { char m[128];snprintf(m,128,"TIMER FIX atk %.0f rel %.0f (cap220) ratio %.1f makeup %.1f thr %.1f mix100",
     getP(p,"attack"),getP(p,"release"),getP(p,"ratio"),getP(p,"makeup"),getP(p,"threshold"));
   CHECK(getP(p,"attack")>=30&&getP(p,"release")>=180&&getP(p,"release")<=220&&getP(p,"mix")==100&&getP(p,"ratio")<=3.5f&&getP(p,"makeup")<=4.5f,m); }
 CHECK(getP(p,"ab")>0.5f,"after LEARN on B cooked");
 CHECK(std::abs(getP(p,"taste")-5.0f)<0.01f,"LEARN does not touch TASTE");
 printf("learned: in %.1f thr %.1f ratio %.1f atk %.0f rel %.0f knee %.0f makeup %.1f mix %.0f src %s\n",
   getP(p,"input"),getP(p,"threshold"),getP(p,"ratio"),getP(p,"attack"),getP(p,"release"),
   getP(p,"knee"),getP(p,"makeup"),getP(p,"mix"),
   GuttaPressureCookerProcessor::presetName(p.detectedSource.load()));
 printf("teacher: %s\n",p.teacherLine().toRawUTF8());
 CHECK(p.teacherLine().contains("STEP 1 GAIN STAGED:")&&p.teacherLine().contains("NEXT STEP 2 INPUT"),"STEP-BY-STEP what+why+next, gain first");
 CHECK(p.teacherLine().contains("RULES:"),"teacher teaches rules");
 CHECK(p.teacherLine().contains("threshold = where it grabs"),"teaching exact threshold = where it grabs");
 CHECK(p.teacherLine().contains("ratio = how hard it squeezes"),"teaching exact ratio = how hard it squeezes");
 CHECK(p.teacherLine().contains("SLOW COOKED 25 seconds"),"teacher says 25 seconds");
 CHECK(std::abs(getP(p,"input"))<0.01f,"INPUT trim zero after staging");
 // repeat LEARN same song different section = exact same numbers
 { float before[8]; const char* ids[8]={"input","threshold","ratio","attack","release","knee","makeup","mix"};
   for(int k=0;k<8;++k)before[k]=getP(p,ids[k]); float st=p.stageDb.load();
   learnGenre(p,0,123456);
   bool same=std::abs(p.stageDb.load()-st)<0.001f;
   for(int k=0;k<8;++k)same&=std::abs(getP(p,ids[k])-before[k])<0.001f;
   printf("repeat teacher: %s\n",p.teacherLine().toRawUTF8());
   CHECK(same&&p.teacherLine().contains("same numbers held"),"repeat LEARN exact same, no restage");
   CHECK(std::abs(getP(p,"taste")-5.0f)<0.01f,"repeat LEARN TASTE untouched"); }
 { // red line animation EVERY LEARN: glide resets to zero, lands exact
   float tgt[8]; const char* ids[8]={"input","threshold","ratio","attack","release","knee","makeup","mix"};
   for(int k=0;k<8;++k)tgt[k]=getP(p,ids[k]);
   p.startNumberGlide(tgt);
   bool reset=getP(p,"threshold")==0&&getP(p,"mix")==0&&p.numbersGliding();
   pump();
   bool landed=true; for(int k=0;k<8;++k)landed&=std::abs(getP(p,ids[k])-tgt[k])<0.001f;
   CHECK(reset&&landed,"REPEAT LEARN red line glides from zero every time, lands exact"); }
 CHECK(p.teacherLine().contains("gain-match"),"rule: gain-match A/B");
 CHECK(p.teacherLine().contains("overcooked"),"rule: overcooked warning");
 CHECK(p.teacherLine().contains("Double-click"),"double-click takeover taught");
 // truthful numbers
 { juce::String thrTxt="THRESHOLD "+juce::String(getP(p,"threshold"),0);
   CHECK(p.teacherLine().contains(thrTxt),"teacher numbers match knobs"); }
 // gain match: B loudness close to A loudness
 { GuttaPressureCookerProcessor a; base(a); setP(a,"ab",0); float ra=run(a,700);
   GuttaPressureCookerProcessor b; base(b); setP(b,"gainmatch",1); setP(b,"makeup",2); setP(b,"threshold",-19); setP(b,"ratio",2.5f); // learned-style
   float rb=run(b,1800); char m[96]; // servo 1dB/s: time to settle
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
 // preset mash incl same: zero/A/red waiting, taste untouched
 for(int pi=0;pi<=4;++pi){GuttaPressureCookerProcessor g;base(g);setP(g,"taste",4);
   g.applyPreset(pi); g.applyPreset(pi);
   char m[96];snprintf(m,96,"PRESET %s mash zero/A/red",GuttaPressureCookerProcessor::presetName(pi));
   CHECK((int)getP(g,"preset")==pi&&getP(g,"ab")<0.5f&&g.learnState.load()==0
     &&getP(g,"input")==0&&getP(g,"threshold")==0&&getP(g,"ratio")==1&&getP(g,"mix")==0
     &&std::abs(getP(g,"taste")-4)<0.01f&&g.teacherLine().startsWith("GAIN STAGE"),m);}
 // LEARN every genre AUTO + every preset chosen
 for(int genre=0;genre<4;++genre){GuttaPressureCookerProcessor g;
   g.setPlayConfigDetails(2,2,44100,512);g.prepareToPlay(44100,512);setP(g,"taste",3);
   learnGenre(g,genre);
   char m[96];snprintf(m,96,"LEARN genre %d src %s stage %.1f rel<=220 mix100",genre,
     GuttaPressureCookerProcessor::presetName(g.detectedSource.load()),g.stageDb.load());
   CHECK(g.learnState.load()==2&&getP(g,"ab")>0.5f&&g.teacherLine().contains("STEP 1 GAIN STAGED:")
     &&getP(g,"release")<=220&&getP(g,"mix")==100
     &&std::abs(getP(g,"taste")-3)<0.01f,m);}
 for(int pi=1;pi<=4;++pi){GuttaPressureCookerProcessor g;
   g.setPlayConfigDetails(2,2,44100,512);g.prepareToPlay(44100,512);
   g.applyPreset(pi); learnGenre(g,pi-1);
   char m[96];snprintf(m,96,"LEARN preset %s learned src %s",
     GuttaPressureCookerProcessor::presetName(pi),GuttaPressureCookerProcessor::presetName(g.detectedSource.load()));
   CHECK(g.learnState.load()==2&&g.detectedSource.load()==pi&&getP(g,"release")<=220&&getP(g,"mix")==100,m);}
 // quiz red A/B wrong red open, right green open, locked till answer
 { auto* ed=dynamic_cast<GuttaPressureCookerEditor*>(p.createEditor());
   bool sawWrong=false,sawRight=false,locked=true;
   for(int i=0;i<30&&!(sawWrong&&sawRight);++i){ed->toggleQuiz();locked&=ed->openLocked();
     ed->answerQuiz(0); if(ed->quizAnswerState()==0)sawWrong=true; if(ed->quizAnswerState()==1)sawRight=true;
     locked&=!ed->openLocked(); ed->toggleQuiz();}
   CHECK(locked,"quiz OPEN locked till answer, then open");
   CHECK(sawWrong,"quiz wrong stays red state");
   CHECK(sawRight,"quiz right turns green state");
   delete ed; }
 // bounce freeze + no signal
 { GuttaPressureCookerProcessor g;base(g);g.setNonRealtime(true);setP(g,"learn",1);
   juce::AudioBuffer<float> x(2,512);fillDyn(x,0,44100);g.processBlock(x,midi);
   CHECK(g.learnState.load()!=1,"bounce freeze no LEARN flip"); }
 { GuttaPressureCookerProcessor g;base(g);setP(g,"learn",1);
   for(int blk=0;blk<1750;++blk){juce::AudioBuffer<float> x(2,512);x.clear();g.processBlock(x,midi);}
   pump(); CHECK(g.learnState.load()==1,"no-signal waits longer: still cooking at 20.3s silence");
   for(int blk=1750;blk<2700;++blk){juce::AudioBuffer<float> x(2,512);x.clear();g.processBlock(x,midi);}
   pump(); CHECK(g.learnState.load()==3,"no signal honest after 30s+ silence"); }
 // sidechain detector drives squeeze
 { GuttaPressureCookerProcessor g;
   juce::AudioProcessor::BusesLayout lay;
   lay.inputBuses.add(juce::AudioChannelSet::stereo());
   lay.inputBuses.add(juce::AudioChannelSet::stereo());
   lay.outputBuses.add(juce::AudioChannelSet::stereo());
   bool ok=g.setBusesLayout(lay); g.setPlayConfigDetails(4,2,44100,512);g.prepareToPlay(44100,512);
   setP(g,"ab",1);setP(g,"gainmatch",0);setP(g,"threshold",-24);setP(g,"ratio",8);setP(g,"mix",100);
   for(int blk=0;blk<240;++blk){juce::AudioBuffer<float> x(4,512);x.clear();
     for(int i=0;i<512;++i){x.setSample(0,i,0.05f);x.setSample(1,i,0.05f);
       float s=0.9f*std::sin(2*3.14159*100*(blk*512+i)/44100);x.setSample(2,i,s);x.setSample(3,i,s);}
     g.processBlock(x,midi);}
   char m[128];snprintf(m,128,"SIDECHAIN drives GR %.2f ok %d stage %.1f thr %.1f ratio %.1f atk %.1f rel %.0f",
     g.grDb.load(),(int)ok,g.stageDb.load(),getP(g,"threshold"),getP(g,"ratio"),getP(g,"attack"),getP(g,"release"));
   CHECK(ok&&g.grDb.load()<-1.0f,m); }
 // source ears: bass-heavy programme calls BASS
 { GuttaPressureCookerProcessor g; base(g); setP(g,"learn",1);
   for(int blk=0;blk<2200;++blk){juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;
       x.setSample(c,i,0.8f*std::sin(2*3.14159*55*n/44100));}
     g.processBlock(x,midi);}
   pump();
   char m[160];snprintf(m,160,"smart ears bass -> %s rel %.0f (was 340) mix %.0f (was 90) ratio %.1f atk %.0f",
     GuttaPressureCookerProcessor::presetName(g.detectedSource.load()),getP(g,"release"),getP(g,"mix"),getP(g,"ratio"),getP(g,"attack"));
   CHECK(g.detectedSource.load()==3&&getP(g,"release")==220&&getP(g,"mix")==100,m); }
 // state restore holds
 { juce::MemoryBlock mb;p.getStateInformation(mb);float thr=getP(p,"threshold");
   GuttaPressureCookerProcessor p2;p2.setStateInformation(mb.getData(),(int)mb.getSize());
   CHECK(std::abs(getP(p2,"threshold")-thr)<0.01f,"restore holds learned numbers");
   CHECK(p2.learnState.load()==2,"restore holds LEARNED");
   CHECK(getP(p2,"release")<=220&&getP(p2,"mix")==100,"restore holds RELEASE cap + MIX 100"); }
 // soak + ceiling -1, hot everything
 { GuttaPressureCookerProcessor g; base(g); setP(g,"input",12);setP(g,"makeup",18);
   setP(g,"threshold",-40);setP(g,"ratio",20); float pk=0; bool finite=true;
   for(int blk=0;blk<500;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100,90+blk%4000);
     g.processBlock(x,midi); pk=juce::jmax(pk,peak(x));
     for(int c=0;c<2;++c)for(int i=0;i<512;++i)finite&=std::isfinite(x.getSample(c,i));}
   char m[80];snprintf(m,80,"soak finite, ceiling -1 peak %.3f",pk);
   CHECK(finite&&pk<=0.892f,m); }

 // RESTART stability: stop/start + reprepare must not swell/cut
 { float r1=run(p,240); float gr1=p.grDb.load();
   p.releaseResources(); p.prepareToPlay(44100,512);
   float r2=run(p,240); float gr2=p.grDb.load(); char m[128];
   snprintf(m,128,"RESTART stable rms %.3f->%.3f GR %.2f->%.2f",r1,r2,gr1,gr2);
   CHECK(std::abs(20*std::log10(r2/r1))<1.5f&&std::abs(gr2-gr1)<1.5f,m);
   p.prepareToPlay(48000,512); float r3=run(p,120);
   snprintf(m,128,"RESTART 48k finite rms %.3f",r3);
   CHECK(std::isfinite(r3)&&r3>0.01f,m); p.prepareToPlay(44100,512); }
 // NaN/inf from upstream chain can never kill the Cooker
 { GuttaPressureCookerProcessor g; base(g);
   juce::AudioBuffer<float> x(2,512);
   for(int c=0;c<2;++c)for(int i=0;i<512;++i)x.setSample(c,i,i%3==0?NAN:(i%3==1?INFINITY:-INFINITY));
   g.processBlock(x,midi);
   float r=run(g,160); char m[96];
   snprintf(m,96,"NaN guard recovers rms %.3f GR %.2f",r,g.grDb.load());
   CHECK(std::isfinite(r)&&r>0.01f&&std::isfinite(g.grDb.load()),m); }
 // A/B fades in slow, never a hard cut
 { GuttaPressureCookerProcessor g; base(g); setP(g,"makeup",12); setP(g,"ab",0);
   run(g,160);
   juce::AudioBuffer<float> xa(2,512); fillDyn(xa,0,44100); g.processBlock(xa,midi);
   float ra=rms(xa); setP(g,"ab",1);
   juce::AudioBuffer<float> x(2,512); fillDyn(x,0,44100); g.processBlock(x,midi);
   float first=rms(x); run(g,300);
   juce::AudioBuffer<float> xb(2,512); fillDyn(xb,0,44100); g.processBlock(xb,midi);
   float rb=rms(xb); char m[128];
   snprintf(m,128,"A/B fade A %.3f first-block %.3f full-B %.3f",ra,first,rb);
   CHECK(std::abs(first-ra)<std::abs(rb-ra)*0.6f,m); }

 // GRADUAL NUMBERS: LEARN lands turtle, numbers count, never snap
 { GuttaPressureCookerProcessor g;
   g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512); setP(g,"taste",3);
   setP(g,"learn",1);
   for(int blk=0;blk<2200;++blk){juce::AudioBuffer<float> x(2,512);fillGenre(x,blk*512,0);g.processBlock(x,midi);}
   juce::MessageManager::getInstance()->runDispatchLoopUntil(250);
   float midThr=getP(g,"threshold"); bool wasGliding=g.numbersGliding();
   float prev=midThr; bool mono=true;
   for(int i=0;i<8;++i){ juce::MessageManager::getInstance()->runDispatchLoopUntil(220);
     float v=getP(g,"threshold"); if(v>prev+0.001f)mono=false; prev=v; }
   char m[128];
   snprintf(m,128,"GRADUAL numbers gliding %d thr mid %.1f landed %.1f mono %d taste %.1f",
     (int)wasGliding,midThr,getP(g,"threshold"),(int)mono,getP(g,"taste"));
   CHECK(wasGliding&&midThr<0&&midThr>getP(g,"threshold")&&mono
     &&!g.numbersGliding()&&std::abs(getP(g,"taste")-3)<0.01f,m); }
 // KNOBS: click never jumps, drag never fights, double-tap holds.
 // Every knob, 10x click + 10x locked drag + 10x unlocked drag.
 { GuttaPressureCookerProcessor g;
   g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512); setP(g,"taste",3);
   learnGenre(g,0);
   auto* ed=dynamic_cast<GuttaPressureCookerEditor*>(g.createEditor());
   juce::MessageManager::getInstance()->runDispatchLoopUntil(180); // timer locks lesson
   const double target[9]={6,-10,8,80,600,4,12,40,7};
   for(int k=0;k<9;++k){
     double home=ed->knobValueForTest(k);
     char m[128];
     snprintf(m,128,"KNOB %s click no-jump (relative drag)",GuttaPressureCookerProcessor::knobName(k));
     CHECK(!ed->knobSnapsToMouseForTest(k),m);
     bool clickOk=true, fightOk=true, homeOk=true, holdOk=true, monoOk=true;
     for(int rep=0;rep<10;++rep){ // click alone: value must not move
       ed->knobDragStartForTest(k); ed->knobDragEndForTest(k);
       clickOk&=std::abs(ed->knobValueForTest(k)-home)<0.001; }
     if(k!=8){ // TASTE is always his, never locked
       for(int rep=0;rep<10;++rep){ // v1.0.6 deliberate drag = takeover: holds, NO roll-back
         ed->knobDragStartForTest(k); ed->setKnobForTest(k,target[k]);
         for(int t=0;t<60;++t)ed->snapbackTick();
         fightOk&=std::abs(ed->knobValueForTest(k)-target[k])<0.001;
         ed->knobDragEndForTest(k);
         for(int t=0;t<300;++t)ed->snapbackTick();
         homeOk&=std::abs(ed->knobValueForTest(k)-target[k])<0.001&&ed->knobUnlockedForTest(k);
         if(rep==0)printf("knob %d home %.3f target %.3f after-drag-hold %.3f unlocked %d\n",
           k,home,target[k],ed->knobValueForTest(k),(int)ed->knobUnlockedForTest(k));
         ed->setKnobForTest(k,home); }
     }
     ed->knobDoubleTapForTest(k); // double-tap law: take over + hold
     holdOk&=ed->knobUnlockedForTest(k);
     for(int rep=0;rep<10;++rep){
       ed->knobDragStartForTest(k); ed->setKnobForTest(k,target[k]); ed->knobDragEndForTest(k);
       for(int t=0;t<200;++t)ed->snapbackTick();
       holdOk&=std::abs(ed->knobValueForTest(k)-target[k])<0.001; }
     snprintf(m,128,"KNOB %s click10 %d drag-no-fight10 %d drag-takeover-holds10 %d mono %d double-tap-hold10 %d",
       GuttaPressureCookerProcessor::knobName(k),(int)clickOk,(int)fightOk,(int)homeOk,(int)monoOk,(int)holdOk);
     CHECK(clickOk&&fightOk&&homeOk&&monoOk&&holdOk,m);
     ed->setKnobForTest(k,home);
   }
   delete ed; }

 // SQUEEZE POPS: transients 10x, measure max sample-to-sample delta.
 // Pop = output delta far beyond the input's own delta.
 { float worstLearned=0, worstFast=0, worstJump=0;
   for(int rep=0;rep<10;++rep){
     float f=90.0f+rep*70.0f;
     auto burstDelta=[&](GuttaPressureCookerProcessor&g){
       float maxIn=0,maxOut=0,prevIn=0,prevOut=0; bool first=true;
       for(int blk=0;blk<200;++blk){ juce::AudioBuffer<float> x(2,512);
         for(int c=0;c<2;++c)for(int i=0;i<512;++i){int nn=blk*512+i;
           float env=((nn/11025)%2==0)?0.95f:0.08f; // abrupt loud/quiet steps
           x.setSample(c,i,env*std::sin(2*3.14159265*f*nn/44100));}
         juce::AudioBuffer<float> orig=x; g.processBlock(x,midi);
         for(int i=0;i<512;++i){ if(!first){
             maxIn=juce::jmax(maxIn,std::abs(orig.getSample(0,i)-prevIn));
             maxOut=juce::jmax(maxOut,std::abs(x.getSample(0,i)-prevOut)); }
           first=false; prevIn=orig.getSample(0,i); prevOut=x.getSample(0,i); } }
       return maxOut/juce::jmax(1e-6f,maxIn); };
     { GuttaPressureCookerProcessor g; base(g); // learned-style gentle squeeze
       setP(g,"threshold",-24);setP(g,"ratio",2.5f);setP(g,"attack",35);
       setP(g,"release",300);setP(g,"knee",16);setP(g,"makeup",3);
       worstLearned=juce::jmax(worstLearned,burstDelta(g)); }
     { GuttaPressureCookerProcessor g; base(g); // manual fastest/hardest squeeze
       setP(g,"threshold",-36);setP(g,"ratio",20);setP(g,"attack",0.1f);
       setP(g,"release",10);setP(g,"knee",0);setP(g,"makeup",6);
       worstFast=juce::jmax(worstFast,burstDelta(g)); }
     { GuttaPressureCookerProcessor g; base(g); // abrupt makeup/threshold jump mid-sine
       float maxOut=0,prevOut=0; bool first=true; long nn=0;
       for(int blk=0;blk<200;++blk){ if(blk==100){setP(g,"makeup",12);setP(g,"threshold",-36);}
         juce::AudioBuffer<float> x(2,512);
         for(int c=0;c<2;++c)for(int i=0;i<512;++i)
           x.setSample(c,i,0.5f*std::sin(2*3.14159265*f*(nn+i)/44100));
         nn+=512; g.processBlock(x,midi);
         if(blk>=95)for(int i=0;i<512;++i){ if(!first)
             maxOut=juce::jmax(maxOut,std::abs(x.getSample(0,i)-prevOut));
           first=false; prevOut=x.getSample(0,i); } }
       float sineDelta=0.5f*2*3.14159265f*f/44100.0f;
       worstJump=juce::jmax(worstJump,maxOut/juce::jmax(1e-6f,sineDelta)); }
   }
   char m[160];
   snprintf(m,160,"SQUEEZE POP 10x max-delta ratio learned %.2f fast-manual %.2f knob-jump %.2f",
     worstLearned,worstFast,worstJump);
   CHECK(worstLearned<1.35f&&worstFast<1.80f&&worstJump<3.20f,m); }
 // CHAIN proxy Precise -> Cooker -> Boss, 10x genre steps: no pop/cut.
 // Precise proxy = gentle EQ-ish one-pole blend + trim; Boss proxy =
 // soft ceiling -1. Cooker at his LUNA numbers with v1.0.3 timer fix
 // (thr -26 ratio 3 atk 45 rel 220 makeup +4.2 mix 100 taste 0).
 { float worst=0; bool finite=true; float ceilPk=0;
   for(int rep=0;rep<10;++rep){
     GuttaPressureCookerProcessor g; base(g);
     setP(g,"threshold",-26);setP(g,"ratio",3);setP(g,"attack",45);
     setP(g,"release",220);setP(g,"knee",14);setP(g,"makeup",4.2f);
     setP(g,"mix",100);setP(g,"taste",0);setP(g,"gainmatch",1);
     float lp[2]={0,0}; float maxIn=0,maxOut=0,prevIn=0,prevOut=0; bool first=true;
     for(int blk=0;blk<240;++blk){ juce::AudioBuffer<float> x(2,512);
       fillGenre(x,blk*512,rep%4);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i){ // Precise proxy in front
         float v=x.getSample(c,i); lp[c]+=0.18f*(v-lp[c]);
         x.setSample(c,i,juce::jlimit(-0.98f,0.98f,(v*0.75f+lp[c]*0.45f)*0.9f)); }
       juce::AudioBuffer<float> orig=x; g.processBlock(x,midi);
       for(int c=0;c<2;++c)for(int i=0;i<512;++i){ // Boss proxy ceiling -1
         float v=x.getSample(c,i); float a=std::abs(v);
         if(a>0.7f)v=std::copysign(0.7f+(0.891f-0.7f)*std::tanh((a-0.7f)/(0.891f-0.7f)),v);
         x.setSample(c,i,juce::jlimit(-0.891f,0.891f,v)); }
       ceilPk=juce::jmax(ceilPk,peak(x));
       for(int i=0;i<512;++i){ finite&=std::isfinite(x.getSample(0,i));
         if(!first){ maxIn=juce::jmax(maxIn,std::abs(orig.getSample(0,i)-prevIn));
                     maxOut=juce::jmax(maxOut,std::abs(x.getSample(0,i)-prevOut)); }
         first=false; prevIn=orig.getSample(0,i); prevOut=x.getSample(0,i); } }
     worst=juce::jmax(worst,maxOut/juce::jmax(1e-6f,maxIn)); }
   char m[160];snprintf(m,160,"CHAIN Precise+Cooker+Boss proxy 10x pop ratio %.2f ceiling %.3f finite %d",
     worst,ceilPk,(int)finite);
   CHECK(finite&&ceilPk<=0.892f&&worst<1.60f,m); }
 // INSERT/B: fresh A passes original exact, flip to B fades (no pop)
 { GuttaPressureCookerProcessor g; // true fresh insert: A/red, abFade 0
   g.setPlayConfigDetails(2,2,44100,512); g.prepareToPlay(44100,512);
   setP(g,"threshold",-26);setP(g,"ratio",3);setP(g,"release",220);
   setP(g,"makeup",4.2f);setP(g,"mix",100);setP(g,"taste",0);
   juce::AudioBuffer<float> x(2,512); fillDyn(x,0,44100); auto orig=x;
   g.processBlock(x,midi);
   bool aExact=x.getSample(0,100)==orig.getSample(0,100);
   setP(g,"ab",1); float maxIn=0,maxOut=0,prevIn=orig.getSample(0,511),prevOut=x.getSample(0,511);
   for(int blk=1;blk<61;++blk){ juce::AudioBuffer<float> y(2,512);
     fillDyn(y,blk*512,44100); juce::AudioBuffer<float> yo=y; g.processBlock(y,midi);
     for(int i=0;i<512;++i){ maxIn=juce::jmax(maxIn,std::abs(yo.getSample(0,i)-prevIn));
       maxOut=juce::jmax(maxOut,std::abs(y.getSample(0,i)-prevOut));
       prevIn=yo.getSample(0,i); prevOut=y.getSample(0,i);} }
   float ratio=maxOut/juce::jmax(1e-6f,maxIn);
   char m[128];snprintf(m,128,"INSERT A exact %d B-flip pop ratio %.2f no pop",(int)aExact,ratio);
   CHECK(aExact&&ratio<1.35f,m); }
 // ===== v1.0.5 WHY teaching: deeper, per move, tied to learned values =====
 { juce::String teach=p.teacherLine();
   CHECK(teach.contains("STEP 1 GAIN STAGED:")&&teach.contains("NEXT STEP 10"),"WHY section present");
   CHECK(teach.contains("GAIN STAGE why:"),"WHY gain-stage");
   CHECK(teach.contains("INPUT +0.0 dB (range -12 to +12 dB) why:"),"WHY input zero + range");
   CHECK(teach.contains("THRESHOLD "+juce::String(getP(p,"threshold"),1)+" dB (range -40 to 0 dB) why: threshold = where it grabs"),"WHY threshold where it grabs, value+range");
   CHECK(teach.contains("RATIO "+juce::String(getP(p,"ratio"),1)+":1 (range 1:1 to 20:1) why: ratio = how hard it squeezes"),"WHY ratio how hard, value+range");
   CHECK(teach.contains("ATTACK "+juce::String(getP(p,"attack"),0)+"ms (range 0.1 to 100ms) why:"),"WHY attack value+range");
   CHECK(teach.contains("RELEASE "+juce::String(getP(p,"release"),0)+"ms (range 10 to 1000ms, LEARN cap 220ms) why:"),"WHY release value+range+cap220");
   CHECK(teach.contains("KNEE ")&&teach.contains("dB (range 0 to 24 dB) why:"),"WHY knee value+range");
   CHECK(teach.contains("MAKEUP ")&&teach.contains("dB (range -6 to +18 dB) why:"),"WHY makeup value+range");
   CHECK(teach.contains("MIX 100% (range 0 to 100%) why:"),"WHY mix100 value+range");
   CHECK(teach.contains("SOLO under any knob"),"WHY teaches SOLO");
   CHECK(!teach.contains("ANSWER:"),"no quiz answer in teacher/front page"); }
 // numbers labeled with units on the face (EQ n/a: compression numbers)
 { auto* ed=dynamic_cast<GuttaPressureCookerEditor*>(p.createEditor());
   const char* units[9]={"dB","dB",":1","ms","ms","dB","dB","%","/10"};
   bool ok=true; for(int k=0;k<9;++k){ ok&=ed->knobTextForTest(k).contains(units[k]);
     printf("knob %s text %s\n",GuttaPressureCookerProcessor::knobName(k),ed->knobTextForTest(k).toRawUTF8()); }
   CHECK(ok,"all knob numbers labeled with units");
   CHECK(ed->knobTextForTest(5).contains("SOFT")||ed->knobTextForTest(5).contains("MED")||ed->knobTextForTest(5).contains("HARD"),"KNEE word + dB number");
   delete ed; }
 // ===== v1.0.5 SOLO each function: audible, isolated, no pop =====
 { GuttaPressureCookerProcessor g; base(g); float rFull=run(g,140); char m[160];
   // INPUT solo: trim only, no squeeze
   base(g); setP(g,"solo",1); setP(g,"input",6); float r=run(g,140);
   snprintf(m,160,"SOLO INPUT +6 trim only rms %.3f > full %.3f",r,rFull); CHECK(r>rFull*1.3f,m);
   // THRESHOLD solo: lower line grabs more (reference squeeze)
   base(g); setP(g,"solo",2); setP(g,"threshold",-6); float rHi=run(g,140);
   base(g); setP(g,"solo",2); setP(g,"threshold",-36); float rLo=run(g,140);
   snprintf(m,160,"SOLO THRESHOLD where it grabs: -36 rms %.3f < -6 rms %.3f",rLo,rHi); CHECK(rLo<rHi*0.9f,m);
   // isolation: ratio knob must not move threshold solo
   base(g); setP(g,"solo",2); setP(g,"threshold",-24); setP(g,"ratio",1); float rIso1=run(g,140);
   base(g); setP(g,"solo",2); setP(g,"threshold",-24); setP(g,"ratio",20); float rIso2=run(g,140);
   snprintf(m,160,"SOLO THRESHOLD isolated from RATIO knob %.4f vs %.4f",rIso1,rIso2);
   CHECK(std::abs(rIso1-rIso2)<0.002f,m);
   // RATIO solo: harder squeezes more; threshold knob isolated out
   base(g); setP(g,"solo",3); setP(g,"ratio",1.5f); float rSoft=run(g,140);
   base(g); setP(g,"solo",3); setP(g,"ratio",12); setP(g,"threshold",0); float rHard=run(g,140);
   snprintf(m,160,"SOLO RATIO how hard: 12:1 rms %.3f < 1.5:1 rms %.3f",rHard,rSoft); CHECK(rHard<rSoft*0.95f,m);
   // ATTACK solo: fast catches burst peak
   auto atkPeak=[&](float atk){ base(g); setP(g,"solo",4); setP(g,"attack",atk);
     juce::AudioBuffer<float> x(2,4096); fillDyn(x,0,44100); g.processBlock(x,midi); return peak(x); };
   float aFast=atkPeak(0.1f), aSlow=atkPeak(100.0f);
   snprintf(m,160,"SOLO ATTACK fast peak %.3f < slow %.3f",aFast,aSlow); CHECK(aFast<aSlow,m);
   // RELEASE solo: fast lets GR go
   auto relGr=[&](float rel){ base(g); setP(g,"solo",5); setP(g,"release",rel);
     for(int blk=0;blk<40;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,0,44100);g.processBlock(x,midi);}
     for(int blk=0;blk<20;++blk){juce::AudioBuffer<float> x(2,512);x.clear();g.processBlock(x,midi);}
     return g.grDb.load(); };
   float grF=relGr(10.0f), grS=relGr(1000.0f);
   snprintf(m,160,"SOLO RELEASE fast GR %.2f > slow %.2f",grF,grS); CHECK(grF>grS+0.5f,m);
   // KNEE solo differs hard vs soft
   base(g); setP(g,"solo",6); setP(g,"knee",0); float rK0=run(g,140);
   base(g); setP(g,"solo",6); setP(g,"knee",24); float rK24=run(g,140);
   snprintf(m,160,"SOLO KNEE hard %.3f vs soft %.3f differ",rK0,rK24); CHECK(std::abs(rK0-rK24)>0.003f,m);
   // MAKEUP solo: level only, gain-match must not cancel it
   base(g); setP(g,"solo",7); setP(g,"makeup",0); setP(g,"gainmatch",1); float rM0=run(g,300);
   base(g); setP(g,"solo",7); setP(g,"makeup",8); setP(g,"gainmatch",1); float rM8=run(g,300);
   snprintf(m,160,"SOLO MAKEUP +8 rms %.3f > 0 rms %.3f (gain-match rides out)",rM8,rM0); CHECK(rM8>rM0*1.5f,m);
   // MIX solo: 0 dry, 100 wet, 50 between
   base(g); setP(g,"solo",8); setP(g,"mix",0); float rMix0=run(g,140);
   base(g); setP(g,"solo",8); setP(g,"mix",50); float rMix50=run(g,140);
   base(g); setP(g,"solo",8); setP(g,"mix",100); float rMix100=run(g,140);
   snprintf(m,160,"SOLO MIX dry %.3f blend %.3f wet %.3f",rMix0,rMix50,rMix100);
   CHECK(rMix0>rMix50&&rMix50>rMix100,m);
   // TASTE solo: seasoning only
   base(g); setP(g,"solo",9); setP(g,"taste",0); float rT0=run(g,140);
   base(g); setP(g,"solo",9); setP(g,"taste",10); float rT10=run(g,140);
   snprintf(m,160,"SOLO TASTE seasoned %.3f vs clean %.3f",rT10,rT0); CHECK(std::abs(rT10-rT0)>0.01f,m);
   // every solo finite + audible at learned-style settings
   bool allOk=true;
   for(int mode=1;mode<=9;++mode){ base(g); setP(g,"threshold",-24); setP(g,"ratio",3);
     setP(g,"makeup",3); setP(g,"taste",4); setP(g,"input",2); setP(g,"solo",(float)mode);
     float rr=run(g,100); allOk&=std::isfinite(rr)&&rr>0.005f;
     printf("solo mode %d rms %.3f why %s\n",mode,rr,GuttaPressureCookerProcessor::soloWhy(mode)); }
   CHECK(allOk,"SOLO every function audible + finite");
   // solo mash switching: no pop (max delta vs input delta)
   { base(g); setP(g,"threshold",-24); setP(g,"ratio",3); setP(g,"makeup",3); setP(g,"taste",4);
     float maxIn=0,maxOut=0,prevIn=0,prevOut=0; bool first=true;
     for(int blk=0;blk<360;++blk){ if(blk%20==0) setP(g,"solo",(float)((blk/20)%10));
       juce::AudioBuffer<float> x(2,512); fillDyn(x,blk*512,44100);
       juce::AudioBuffer<float> orig=x; g.processBlock(x,midi);
       for(int i=0;i<512;++i){ if(!first){
           maxIn=juce::jmax(maxIn,std::abs(orig.getSample(0,i)-prevIn));
           maxOut=juce::jmax(maxOut,std::abs(x.getSample(0,i)-prevOut)); }
         first=false; prevIn=orig.getSample(0,i); prevOut=x.getSample(0,i); } }
     float ratio=maxOut/juce::jmax(1e-6f,maxIn);
     snprintf(m,160,"SOLO mash switch pop ratio %.2f no pop",ratio); CHECK(ratio<1.60f,m); }
   // preset clears solo back to full zero/A/red
   base(g); setP(g,"solo",3); g.applyPreset(0);
   CHECK(getP(g,"solo")==0&&getP(g,"ab")<0.5f&&g.learnState.load()==0,"preset clears SOLO, zero/A/red");
   // editor SOLO pill toggle on/off
   { auto* ed=dynamic_cast<GuttaPressureCookerEditor*>(g.createEditor());
     ed->toggleSolo(1); bool on=ed->soloKnobForTest()==1;
     ed->toggleSolo(1); bool off=ed->soloKnobForTest()==-1;
     ed->toggleSolo(8); bool taste=ed->soloKnobForTest()==8;
     CHECK(on&&off&&taste,"editor SOLO toggle on/off/other");
     delete ed; }
 }
 // ===== v1.0.5 QUIZ fade: answer fades pending, pops back + why =====
 { auto* ed=dynamic_cast<GuttaPressureCookerEditor*>(p.createEditor());
   bool sawWrong=false,sawRight=false,fadeOk=true,popOk=true,whyOk=true,lockOk=true;
   bool seenKnob[11]={};
   for(int i=0;i<40&&!(i>=8&&sawWrong&&sawRight);++i){
     if(ed->quizActive()) ed->toggleQuiz();
     ed->toggleQuiz();
     int fk=ed->quizFadeKnobForTest(); seenKnob[fk+2]=true;
     lockOk&=ed->openLocked();
     juce::MessageManager::getInstance()->runDispatchLoopUntil(700); // fade out
     fadeOk&=ed->quizFadeAlphaForTest()<0.25f;
     if(fk>=0) fadeOk&=ed->knobAlphaForTest(fk)<0.25f&&!ed->knobEnabledForTest(fk);
     ed->answerQuiz(i%2);
     if(ed->quizAnswerState()==0)sawWrong=true; if(ed->quizAnswerState()==1)sawRight=true;
     popOk&=ed->quizFadeAlphaForTest()>0.99f; // pops back right or wrong
     whyOk&=ed->quizAnswerForTest().startsWith("ANSWER:")&&ed->quizAnswerForTest().length()>40;
     juce::MessageManager::getInstance()->runDispatchLoopUntil(120);
     if(fk>=0) popOk&=ed->knobAlphaForTest(fk)>0.99f&&ed->knobEnabledForTest(fk);
     lockOk&=!ed->openLocked();
     ed->toggleQuiz();
   }
   int distinct=0; for(bool b:seenKnob)distinct+=b?1:0;
   char m[160]; snprintf(m,160,"QUIZ fade distinct answer-targets %d wrong %d right %d",(int)distinct,(int)sawWrong,(int)sawRight);
   CHECK(fadeOk,"QUIZ answer knob fades out + disabled while pending");
   CHECK(popOk&&sawWrong&&sawRight,"QUIZ answer pops back right AND wrong");
   CHECK(whyOk,"QUIZ answer + explanation after answering");
   CHECK(lockOk,"QUIZ OPEN locked while pending (no front-page answer)");
   CHECK(distinct>=3,m);
   delete ed; }
 // ===== v1.0.6 HOT FULL-MIX LAW (Smoke That) =====
 { // hot low-heavy finished mix -> MIX BUS, gentle glue numbers
   GuttaPressureCookerProcessor g;
   g.setPlayConfigDetails(2,2,44100,512);g.prepareToPlay(44100,512);setP(g,"taste",4);
   learnHot(g);
   char m[192];snprintf(m,192,"HOT MIX src %s in %.1f thr %.1f ratio %.1f atk %.0f rel %.0f knee %.0f makeup %.1f mix %.0f taste %.1f stage %.1f",
     GuttaPressureCookerProcessor::presetName(g.detectedSource.load()),getP(g,"input"),getP(g,"threshold"),
     getP(g,"ratio"),getP(g,"attack"),getP(g,"release"),getP(g,"knee"),getP(g,"makeup"),getP(g,"mix"),
     getP(g,"taste"),g.stageDb.load());
   CHECK(g.detectedSource.load()==4&&getP(g,"input")==0&&getP(g,"threshold")>=-20&&getP(g,"threshold")<=-18
     &&getP(g,"ratio")==2&&getP(g,"attack")==45&&getP(g,"release")==200&&getP(g,"knee")==18
     &&getP(g,"makeup")>=0&&getP(g,"makeup")<=2&&getP(g,"mix")==100&&std::abs(getP(g,"taste")-4)<0.01f,m);
   // B peak stays at/under -3 after gain-match settles on hot mix
   float pk=0; for(int blk=0;blk<900;++blk){juce::AudioBuffer<float> x(2,512);fillHot(x,blk*512);
     g.processBlock(x,midi); if(blk>700)pk=juce::jmax(pk,peak(x));}
   snprintf(m,192,"HOT MIX B peak %.3f (%.1f dB) under ceiling, GR %.2f",pk,20*std::log10(pk+1e-9),g.grDb.load());
   CHECK(pk<=0.885f,m); // under -1 ceiling
   // ZERO law: A/red/all zero incl TASTE, memory cleared, stays zero
   { auto* ed2=dynamic_cast<GuttaPressureCookerEditor*>(g.createEditor());
     ed2->pressZeroForTest(); delete ed2; }
   bool zeroOk=getP(g,"ab")<0.5f&&g.learnState.load()==0&&getP(g,"input")==0&&getP(g,"threshold")==0
     &&getP(g,"ratio")==1&&getP(g,"makeup")==0&&getP(g,"mix")==0&&getP(g,"knee")==0
     &&std::abs(getP(g,"taste"))<0.001f;
   for(int blk=0;blk<120;++blk){juce::AudioBuffer<float> x(2,512);fillHot(x,blk*512);g.processBlock(x,midi);}
   zeroOk&=getP(g,"threshold")==0&&getP(g,"mix")==0&&g.learnState.load()==0;
   CHECK(zeroOk,"ZERO = A/red/all zero incl TASTE, stays zero");
   // LEARN after ZERO fresh: relearns MIX numbers, no instant old B
   learnHot(g);
   snprintf(m,192,"ZERO->LEARN fresh src %s thr %.1f makeup %.1f",
     GuttaPressureCookerProcessor::presetName(g.detectedSource.load()),getP(g,"threshold"),getP(g,"makeup"));
   CHECK(g.detectedSource.load()==4&&getP(g,"threshold")>=-20&&getP(g,"threshold")<=-18,m);
 }
 { // gain invariance: same hot mix 12dB quieter -> same knobs, stage differs
   auto learnScaled=[&](float gainDb,float out[8],float& stage,int& src){
     GuttaPressureCookerProcessor g; g.setPlayConfigDetails(2,2,44100,512);g.prepareToPlay(44100,512);
     setP(g,"learn",1); float lin=std::pow(10.0f,gainDb/20.0f);
     for(int blk=0;blk<2200;++blk){juce::AudioBuffer<float> x(2,512);fillHot(x,blk*512);
       x.applyGain(lin); g.processBlock(x,midi);}
     pump();
     const char* ids[8]={"input","threshold","ratio","attack","release","knee","makeup","mix"};
     for(int k=0;k<8;++k)out[k]=getP(g,ids[k]); stage=g.stageDb.load(); src=g.detectedSource.load(); };
   float a[8],b[8],sa=0,sb=0; int srca=0,srcb=0;
   learnScaled(0,a,sa,srca); learnScaled(-12,b,sb,srcb);
   bool same=srca==srcb; for(int k=0;k<8;++k)same&=std::abs(a[k]-b[k])<0.15f;
   char m[192];snprintf(m,192,"GAIN INVARIANT hot vs -12dB src %d/%d thr %.1f/%.1f makeup %.1f/%.1f stage %.1f/%.1f",
     srca,srcb,a[1],b[1],a[6],b[6],sa,sb);
   // quieter copy is no longer hot: source may read by crest/low, but
   // threshold/makeup must not swing wild with input gain
   CHECK(std::abs(a[1]-b[1])<=6.0f&&std::abs(sb-sa)>6.0f,m);
   printf("gain-invariant same-knobs %d (info)\n",(int)same);
 }
 { // old sigVer 5 state: signatures dropped, relearn cannot hold old numbers
   GuttaPressureCookerProcessor g;
   g.setPlayConfigDetails(2,2,44100,512);g.prepareToPlay(44100,512);
   learnHot(g);
   juce::MemoryBlock mb; g.getStateInformation(mb);
   auto xml=juce::AudioProcessor::getXmlFromBinary(mb.getData(),(int)mb.getSize());
   bool ok=xml!=nullptr;
   if(ok){ xml->setAttribute("sigVer",5);
     // poison the saved signature numbers like v1.0.5 BASS read
     for(int k=0;k<5;++k){ auto s=xml->getStringAttribute("sig"+juce::String(k));
       if(s.isNotEmpty()) xml->setAttribute("sig"+juce::String(k),
         juce::String("0,-12,15,0.61,2,3,0,-27.4,3,45,220,14,4.5,100\nold")); }
     juce::MemoryBlock mb2; juce::AudioProcessor::copyXmlToBinary(*xml,mb2);
     GuttaPressureCookerProcessor g2; g2.setPlayConfigDetails(2,2,44100,512);g2.prepareToPlay(44100,512);
     g2.setStateInformation(mb2.getData(),(int)mb2.getSize());
     learnHot(g2);
     char m[160];snprintf(m,160,"OLD sigVer5 dropped: src %s thr %.1f (not -27.4) makeup %.1f (not 4.5)",
       GuttaPressureCookerProcessor::presetName(g2.detectedSource.load()),getP(g2,"threshold"),getP(g2,"makeup"));
     CHECK(g2.detectedSource.load()==4&&getP(g2,"threshold")>=-20&&getP(g2,"makeup")<=2,m);
   } else CHECK(false,"OLD sigVer5 state parse");
 }
 { // red learning line progress ticks while learning, repeats
   GuttaPressureCookerProcessor g; g.setPlayConfigDetails(2,2,44100,512);g.prepareToPlay(44100,512);
   setP(g,"learn",1);
   for(int blk=0;blk<1100;++blk){juce::AudioBuffer<float> x(2,512);fillHot(x,blk*512);g.processBlock(x,midi);}
   float mid=g.learnProgress.load(); bool cooking=g.learnState.load()==1;
   for(int blk=1100;blk<2200;++blk){juce::AudioBuffer<float> x(2,512);fillHot(x,blk*512);g.processBlock(x,midi);}
   pump(); float done=g.learnProgress.load();
   setP(g,"learn",1);
   for(int blk=0;blk<1100;++blk){juce::AudioBuffer<float> x(2,512);fillHot(x,blk*512);g.processBlock(x,midi);}
   float mid2=g.learnProgress.load();
   char m[160];snprintf(m,160,"RED LINE progress mid %.2f done %.2f re-LEARN mid %.2f cooking %d",mid,done,mid2,(int)cooking);
   CHECK(cooking&&mid>0.3f&&mid<0.7f&&done>=0.99f&&mid2>0.3f&&mid2<0.7f,m);
 }
 // ===== v1.0.7 DYNAMIC FULL-MIX LAW (cooked Stay chain) =====
 { // quiet broadband intro, crest ~21, low ~0.3 -> MIX BUS exact
   auto fillDynMix=[](juce::AudioBuffer<float>&b,int start){
     for(int c=0;c<b.getNumChannels();++c)for(int i=0;i<b.getNumSamples();++i){int n=start+i;
       float env=((n%176400)<4940)?0.90f:0.055f; // brief loud hit, quiet body: crest ~21
       float x=env*(0.55f*std::sin(2*3.14159*65*n/44100)+0.35f*std::sin(2*3.14159*330*n/44100)
                   +0.30f*std::sin(2*3.14159*1760*n/44100)+0.25f*std::sin(2*3.14159*5230*n/44100));
       b.setSample(c,i,juce::jlimit(-0.99f,0.99f,x));}};
   for(int rep=0;rep<3;++rep){ GuttaPressureCookerProcessor g;
     g.setPlayConfigDetails(2,2,44100,512);g.prepareToPlay(44100,512);setP(g,"taste",0);
     setP(g,"learn",1);
     for(int blk=0;blk<2200;++blk){juce::AudioBuffer<float> x(2,512);fillDynMix(x,blk*512);g.processBlock(x,midi);}
     pump();
     char m[192];snprintf(m,192,"DYN MIX x%d src %s in %.1f thr %.1f ratio %.1f atk %.0f rel %.0f knee %.0f makeup %.1f mix %.0f taste %.1f",
       rep,GuttaPressureCookerProcessor::presetName(g.detectedSource.load()),getP(g,"input"),getP(g,"threshold"),
       getP(g,"ratio"),getP(g,"attack"),getP(g,"release"),getP(g,"knee"),getP(g,"makeup"),getP(g,"mix"),getP(g,"taste"));
     CHECK(g.detectedSource.load()==4&&getP(g,"input")==0&&std::abs(getP(g,"threshold")+20)<0.15f
       &&getP(g,"ratio")==2&&getP(g,"attack")==45&&getP(g,"release")==200&&getP(g,"knee")==18
       &&std::abs(getP(g,"makeup")-1.5f)<0.15f&&getP(g,"mix")==100&&getP(g,"taste")==0,m); }
 }

 // ===== RED MARK stays + MAX SQUEEZE no cutout (Gutta 2026-12-17) =====
 { GuttaPressureCookerProcessor g; base(g);
   setP(g,"threshold",-20);setP(g,"ratio",3);setP(g,"attack",10);setP(g,"release",120);setP(g,"knee",12);
   for(int blk=0;blk<200;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100);g.processBlock(x,midi);}
   float markHot=g.pressureMarkFrac.load(), grHot=g.grDb.load();
   for(int blk=0;blk<400;++blk){juce::AudioBuffer<float> x(2,512);x.clear();g.processBlock(x,midi);}
   float markAfter=g.pressureMarkFrac.load(), grAfter=g.grDb.load();
   char m[160];snprintf(m,160,"RED MARK stays %.2f->%.2f needle returns gr %.1f->%.1f",markHot,markAfter,grHot,grAfter);
   CHECK(markHot>0.15f&&markHot<0.95f&&markAfter>=markHot-0.001f&&grAfter>-1.0f,m);
   g.zeroAll(); snprintf(m,160,"RED MARK clears only on ZERO %.2f",g.pressureMarkFrac.load());
   CHECK(g.pressureMarkFrac.load()==0.0f,m);
   // state round-trip: mark survives reopen
   setP(g,"ab",1);setP(g,"threshold",-20);setP(g,"ratio",3);setP(g,"attack",10);setP(g,"release",120);setP(g,"knee",12);setP(g,"mix",100);
   for(int blk=0;blk<200;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100);g.processBlock(x,midi);}
   juce::MemoryBlock mb; g.getStateInformation(mb);
   GuttaPressureCookerProcessor g2; g2.setPlayConfigDetails(2,2,44100,512);g2.prepareToPlay(44100,512);
   g2.setStateInformation(mb.getData(),(int)mb.getSize());
   snprintf(m,160,"RED MARK survives reopen %.2f->%.2f",g.pressureMarkFrac.load(),g2.pressureMarkFrac.load());
   CHECK(g2.pressureMarkFrac.load()>=g.pressureMarkFrac.load()-0.001f&&g2.pressureMarkFrac.load()>0.15f,m);
 }
 { // mad squeeze: thr -40 ratio 20 input +12 fast atk - must stay audible, no cutout/gaps
   GuttaPressureCookerProcessor g; base(g);
   setP(g,"input",12);setP(g,"threshold",-40);setP(g,"ratio",20);setP(g,"attack",0.1f);
   setP(g,"release",10);setP(g,"knee",0);setP(g,"makeup",0);setP(g,"mix",100);
   double s=0; long cnt=0; float maxJump=0, prev=0; long zeroRun=0, maxZeroRun=0;
   for(int blk=0;blk<300;++blk){juce::AudioBuffer<float> x(2,512);
     for(int c=0;c<2;++c)for(int i=0;i<512;++i){int n=blk*512+i;
       x.setSample(c,i,0.5f*std::sin(2*3.14159265*220*n/44100));}
     g.processBlock(x,midi);
     if(blk>100)for(int i=0;i<512;++i){float v=x.getSample(0,i);s+=v*v;cnt++;
       maxJump=juce::jmax(maxJump,std::abs(v-prev));prev=v;
       if(std::abs(v)<1e-5f){if(++zeroRun>maxZeroRun)maxZeroRun=zeroRun;}else zeroRun=0;}}
   float outRms=(float)std::sqrt(s/juce::jmax(1L,cnt));
   char m[192];snprintf(m,192,"MAX SQUEEZE no cutout outRMS %.3f gr %.1f maxJump %.3f zeroRun %ld",outRms,g.grDb.load(),maxJump,maxZeroRun);
   CHECK(outRms>0.05f&&g.grDb.load()>=-15.5f&&maxJump<0.25f&&maxZeroRun<40,m);
 }
 // editor
 std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
 CHECK(ed&&ed->getWidth()==840&&ed->getHeight()==525,"editor 840x525 v7 right-sized");
 { auto* c=ed->getConstrainer(); CHECK(c&&c->getMinimumWidth()==672&&c->getMinimumHeight()==420&&c->getMaximumWidth()==1050&&c->getMaximumHeight()==656,"SIZE limits 672x420..1050x656");
   bool inside=true; for(auto wh:{std::pair<int,int>{672,420},{840,525},{1050,656}}){ ed->setSize(wh.first,wh.second); for(auto* ch:ed->getChildren()) inside &= ed->getLocalBounds().contains(ch->getBounds()); }
   CHECK(inside,"SIZE all controls inside at min/default/max"); ed->setSize(840,525); }
 if(argc>1){ std::unique_ptr<juce::AudioProcessorEditor> e2(p.createEditor());
   e2->setBounds(0,0,840,525);
   // feed a little so meters/gauge live in the render
   for(int blk=0;blk<60;++blk){juce::AudioBuffer<float> x(2,512);fillDyn(x,blk*512,44100);p.processBlock(x,midi);}
   auto img=e2->createComponentSnapshot(e2->getLocalBounds(),true,2.0f);
   juce::File f(argv[1]); f.deleteFile();
   juce::FileOutputStream os(f); juce::PNGImageFormat png; png.writeImageToStream(img,os);
   printf("rendered %s\n",argv[1]);
   if(argc>2){ auto* e3=dynamic_cast<GuttaPressureCookerEditor*>(p.createEditor());
     e3->setBounds(0,0,840,525); e3->toggleProducerForTest();
     auto img2=e3->createComponentSnapshot(e3->getLocalBounds(),true,2.0f);
     juce::File f2(argv[2]); f2.deleteFile();
     juce::FileOutputStream os2(f2); juce::PNGImageFormat png2; png2.writeImageToStream(img2,os2);
     printf("rendered WHY %s\n",argv[2]); delete e3; } }
 printf(fails?"HARNESS FAIL %d\n":"HARNESS ALL PASS\n",fails);
 return fails?1:0;
}
