// NO_TOUCH. Connect functions only. Pictured pixels only.
// Spec-derived checks: plate 33079 (6 pictured sections), v3.5 wiring numbers kept. Counts are not a pass.
#include "../source/PluginProcessor.h"
#include "../source/BlueprintV35.h"
#include <cstdio>
#include <cmath>
#include <cstring>
using namespace juce;
static int checks=0, fails=0;
#define CHECK(cond,name) do{ checks++; if(!(cond)){ fails++; printf("FAIL %s\n",name); } }while(0)
static void set(MasterAIProcessor&p,const char*id,float v){
 auto* par=p.apvts.getParameter(id); par->setValueNotifyingHost(par->convertTo0to1(v)); }
static float get(MasterAIProcessor&p,const char*id){ return p.apvts.getRawParameterValue(id)->load(); }
struct Res{ float peak=0,rms=0,side=0,lastRms=0; };
static Res render(MasterAIProcessor&p,float freq=220.f,float amp=0.5f,float secs=1.f,
                  float rScale=0.8f,float freq2=0.f,float amp2=0.f){
 int N=(int)(48000*secs); AudioBuffer<float> b(2,N); MidiBuffer m;
 for(int i=0;i<N;i++){ float s=amp*sinf(2*3.14159265f*freq*i/48000.f)
   +amp2*sinf(2*3.14159265f*freq2*i/48000.f);
   b.setSample(0,i,s); b.setSample(1,i,s*rScale); }
 // process in blocks like a host
 for(int off=0;off<N;off+=512){ int len=jmin(512,N-off);
   AudioBuffer<float> sub(b.getArrayOfWritePointers(),2,off,len); p.processBlock(sub,m); }
 Res r; double sum=0,side=0,last=0; int lastN=0;
 for(int i=N/2;i<N;i++){ float l=b.getSample(0,i),rr=b.getSample(1,i);
   r.peak=jmax(r.peak,jmax(fabsf(l),fabsf(rr))); sum+=l*l; side+=(l-rr)*(l-rr)/4; }
 for(int i=jmax(0,N-48000);i<N;i++){ last+=b.getSample(0,i)*b.getSample(0,i); lastN++; }
 r.rms=sqrtf((float)(sum/(N-N/2))); r.side=sqrtf((float)(side/(N-N/2)));
 r.lastRms=sqrtf((float)(last/jmax(1,lastN))); return r;
}
static void neutral(MasterAIProcessor&p){
 set(p,"learning",0); set(p,"makeup",0); set(p,"ceiling",-1); set(p,"input",0); set(p,"output",0);
 set(p,"lowcut",10); set(p,"bass",0); set(p,"mid",0); set(p,"hicut",20000);
 set(p,"threshold",0); set(p,"ratio",1); set(p,"transient",0);
 set(p,"drive",0); set(p,"air",0); set(p,"mix",0);
 set(p,"width",44); set(p,"mono",128); set(p,"balance",0);
 set(p,"limthr",0); set(p,"softclip",0);
}
int main(){
 ScopedJuceInitialiser_GUI init;
 // 1) Pictured/blueprint defaults, exact
 { MasterAIProcessor p;
   CHECK(fabsf(get(p,"input"))<1e-4,"def input 0");
   CHECK(fabsf(get(p,"output"))<1e-4,"def output 0");
   CHECK(fabsf(get(p,"match")-85)<1e-3,"def match 85");
   CHECK(fabsf(get(p,"intensity")-68)<1e-3,"def intensity 68");
   CHECK(get(p,"learning")>0.5f,"def Learning Active pictured");
   CHECK(get(p,"training")>0.5f,"def Training Commercial pictured");
   CHECK(fabsf(get(p,"makeup")-3.2f)<1e-3,"def Makeup +3.2 pictured");
   CHECK(fabsf(get(p,"ceiling")+1.0f)<1e-3,"def Ceiling -1.0 pictured knob");
   CHECK(fabsf(get(p,"lowcut")-32)<0.1f,"def lowcut 32");
   CHECK(fabsf(get(p,"bass")-1.2f)<1e-3,"def Bass +1.2 v3.5 underneath");
   CHECK(fabsf(get(p,"mid")+0.8f)<1e-3,"def Mid -0.8 v3.5 (plate prints +1.2)");
   CHECK(fabsf(get(p,"hicut")-16200)<1.f,"def Hi Cut 16.2k v3.5 (plate prints 18.2k)");
   CHECK(fabsf(get(p,"threshold")+16.2f)<1e-3,"def Threshold -16.2 pictured");
   CHECK(fabsf(get(p,"attack")-25)<0.1f,"def attack 25");
   CHECK(fabsf(get(p,"release")-180)<0.5f,"def release 180");
   CHECK(fabsf(get(p,"ratio")-2.1f)<1e-3,"def Ratio 2.1:1 v3.5");
   CHECK(fabsf(get(p,"drive")-24)<1e-3,"def drive 24");
   CHECK(get(p,"tape")<0.5f,"def tube");
   CHECK(fabsf(get(p,"air")-39)<1e-3,"def Air 39 v3.5 (plate prints 35)");
   CHECK(fabsf(get(p,"mix")-40)<1e-3,"def mix 40");
   CHECK(fabsf(get(p,"width")-44)<1e-3,"def width 44 of 88");
   CHECK(fabsf(get(p,"mono")-128)<0.5f,"def mono 128 v3.5 (plate prints 120)");
   CHECK(fabsf(bp::kCeilingNode+1)<1e-3,"Ceiling node -1.0 dBTP");
   CHECK(fabsf(get(p,"transient")-64)<1e-3,"def Transient 64 readout/underneath");
   CHECK(fabsf(get(p,"tattack")-2.2f)<1e-3,"def Transient Attack +2.2 underneath");
   CHECK(fabsf(get(p,"tsustain")+1.0f)<1e-3,"def Transient Sustain -1.0 underneath");
   CHECK(fabsf(get(p,"limthr")+4.2f)<1e-3,"def limthr -4.2");
   CHECK(fabsf(get(p,"limrel")-120)<0.5f,"def limrel 120");
   CHECK(fabsf(get(p,"softclip")-18)<1e-3,"def softclip 18");
   CHECK(fabsf(p.learned.load()-0.78f)<1e-4,"78% learned pictured start");
   CHECK(fabsf(p.crestDb.load()-11.8f)<1e-3,"crest +11.8 sign");
   CHECK(fabsf(p.correlation.load()-0.86f)<1e-3,"Phase +0.86 pictured");
   CHECK(fabsf(p.transientPct.load()-64)<1e-3,"transient 64 pictured");
   CHECK(fabsf(bp::kSpectralMatch-82)<1e-3&&fabsf(bp::kLufsTarget+14)<1e-3,"82% spectral / -14 LUFS pictured");
   CHECK(p.getTailLengthSeconds()>0,"tail reported");
   CHECK(p.getName()=="MASTER AI","name");
 }
 auto fresh=[&](auto fn){ MasterAIProcessor p; p.prepareToPlay(48000,512); neutral(p); fn(p); };
 // 2) Neutral transparency + gains
 fresh([&](MasterAIProcessor&p){ auto r=render(p,1000,0.5f);
   CHECK(r.rms>0.30f&&r.rms<0.40f,"neutral near transparent"); });
 fresh([&](MasterAIProcessor&p){ set(p,"input",6); auto r=render(p,1000,0.25f);
   CHECK(r.rms>0.28f,"input gain up"); });
 fresh([&](MasterAIProcessor&p){ set(p,"input",-12); auto r=render(p,1000,0.5f);
   CHECK(r.rms<0.12f,"input gain down"); });
 fresh([&](MasterAIProcessor&p){ set(p,"output",-12); auto r=render(p,1000,0.5f);
   CHECK(r.rms<0.12f,"output gain down"); });
 // 3) EQ section
 fresh([&](MasterAIProcessor&p){ set(p,"lowcut",200); auto r=render(p,60,0.5f);
   CHECK(r.rms<0.10f,"lowcut cuts 60Hz"); });
 fresh([&](MasterAIProcessor&p){ set(p,"lowcut",10); auto r=render(p,60,0.5f);
   CHECK(r.rms>0.25f,"lowcut open passes 60Hz"); });
 fresh([&](MasterAIProcessor&p){ set(p,"hicut",8000); auto r=render(p,15000,0.5f);
   CHECK(r.rms<0.15f,"hicut cuts 15k"); });
 fresh([&](MasterAIProcessor&p){ set(p,"mid",6); auto a=render(p,1000,0.25f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q); set(q,"mid",-6);
   auto b=render(q,1000,0.25f); CHECK(a.rms>b.rms*1.4f,"mid boost vs cut"); });
 // 4) Dynamics
 fresh([&](MasterAIProcessor&p){ set(p,"threshold",-40); set(p,"ratio",10);
   auto r=render(p,220,0.5f); CHECK(r.rms<0.10f,"hard comp reduces"); });
 fresh([&](MasterAIProcessor&p){ set(p,"threshold",-40); set(p,"ratio",1);
   auto r=render(p,220,0.5f); CHECK(r.rms>0.25f,"ratio1 no comp"); });
 fresh([&](MasterAIProcessor&p){ set(p,"bass",6); auto a=render(p,80,0.25f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q); set(q,"bass",-6);
   auto b=render(q,80,0.25f); CHECK(a.rms>b.rms*1.3f,"Bass shelf boost vs cut"); });
 fresh([&](MasterAIProcessor&p){ set(p,"makeup",12);
   auto a=render(p,220,0.25f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   auto b=render(q,220,0.25f); CHECK(a.rms>b.rms*1.5f,"Makeup gain pictured knob works"); });
 fresh([&](MasterAIProcessor&p){ set(p,"threshold",-20); set(p,"ratio",4); set(p,"attack",0.1f);
   auto fast=render(p,220,0.8f,0.2f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   set(q,"threshold",-20); set(q,"ratio",4); set(q,"attack",200);
   auto slow=render(q,220,0.8f,0.2f);
   CHECK(fabsf(fast.rms-slow.rms)>1e-6f,"attack changes response"); });
 fresh([&](MasterAIProcessor&p){ set(p,"threshold",-20); set(p,"ratio",4); set(p,"release",10);
   auto a=render(p,220,0.8f,0.5f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   set(q,"threshold",-20); set(q,"ratio",4); set(q,"release",1000);
   auto b=render(q,220,0.8f,0.5f); CHECK(fabsf(a.rms-b.rms)>0.001f,"release changes response"); });
 // 5) Drive / tube-tape / air / mix
 fresh([&](MasterAIProcessor&p){ set(p,"drive",100); set(p,"mix",100);
   auto r=render(p,220,0.5f); CHECK(r.peak<0.75f&&r.rms>0.15f,"drive saturates bounded"); });
 fresh([&](MasterAIProcessor&p){ set(p,"drive",100); set(p,"mix",100); set(p,"tape",0);
   auto tube=render(p,8000,0.5f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   set(q,"drive",100); set(q,"mix",100); set(q,"tape",1);
   auto tape=render(q,8000,0.5f); CHECK(fabsf(tube.rms-tape.rms)>0.005f,"tube vs tape differ"); });
 fresh([&](MasterAIProcessor&p){ set(p,"drive",0); set(p,"air",100); set(p,"mix",100);
   auto a=render(p,10000,0.3f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   set(q,"drive",0); set(q,"air",0); set(q,"mix",100);
   auto b=render(q,10000,0.3f); CHECK(a.rms>b.rms,"air excite adds HF"); });
 fresh([&](MasterAIProcessor&p){ set(p,"drive",100); set(p,"mix",0);
   auto dry=render(p,220,0.5f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   set(q,"drive",100); set(q,"mix",100); auto wet=render(q,220,0.5f);
   CHECK(fabsf(dry.rms-wet.rms)>0.01f,"mix blends drive"); });
 // 6) Width / mono / balance / phase guard
 fresh([&](MasterAIProcessor&p){ set(p,"width",0); auto r=render(p,1000,0.5f,1,0.f);
   CHECK(r.side<0.01f,"width0 mono"); });
 fresh([&](MasterAIProcessor&p){ set(p,"width",88); auto r=render(p,1000,0.5f,1,0.f);
   CHECK(r.side>0.10f,"width88 wide"); });
 fresh([&](MasterAIProcessor&p){ set(p,"width",88); set(p,"mono",500);
   auto r=render(p,60,0.5f,1,0.f); CHECK(r.side<0.05f,"mono crossover keeps lows mono"); });
 fresh([&](MasterAIProcessor&p){ set(p,"balance",100); auto a=render(p,1000,0.5f,1,0.f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q); set(q,"balance",-100);
   auto b=render(q,1000,0.5f,1,0.f); CHECK(a.side>b.side,"balance toward side"); });
 // 7) Limiter / ceiling / softclip
 fresh([&](MasterAIProcessor&p){ set(p,"output",12);
   auto r=render(p,220,0.95f); CHECK(r.peak<=0.8913f,"Ceiling -1.0 brickwall"); });
 fresh([&](MasterAIProcessor&p){ set(p,"limthr",-12);
   auto r=render(p,220,0.9f); CHECK(r.peak<0.45f,"limiter threshold pulls down"); });
 fresh([&](MasterAIProcessor&p){ set(p,"softclip",100);
   auto r=render(p,220,0.95f); CHECK(r.peak<=0.8913f,"softclip under ceiling"); });
 fresh([&](MasterAIProcessor&p){ set(p,"limrel",10); set(p,"limthr",-12);
   auto a=render(p,220,0.9f,0.5f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   set(q,"limrel",1000); set(q,"limthr",-12); auto b=render(q,220,0.9f,0.5f);
   CHECK(fabsf(a.rms-b.rms)>0.0005f,"limiter release changes response"); });
 // 8) Auto: training gate, match/intensity, resonance, spectral, LUFS, learning
 { MasterAIProcessor p; p.prepareToPlay(48000,512); // defaults, auto on
   auto r=render(p,4000,0.5f,3.f); // resonant-region tone
   MasterAIProcessor q; q.prepareToPlay(48000,512); set(q,"learning",0);
   auto m=render(q,4000,0.5f,3.f);
   CHECK(r.lastRms<m.lastRms,"resonance/auto cuts 4k tone vs Learning off");
   CHECK(p.learned.load()>0.90f,"learning advances (78% start, ~5s to full)");
   CHECK(p.crestDb.load()>0.f,"crest positive after analysis");
   CHECK(p.correlation.load()>0.9f,"correlation measured in-phase");
   CHECK(p.inPeak.load()>0.4f,"input peak meter state");
   CHECK(p.outPeak.load()>0.f&&p.outPeak.load()<=0.8913f,"output peak under ceiling"); }
 { MasterAIProcessor p; p.prepareToPlay(48000,512); set(p,"learning",0);
   float before=p.learned.load(); render(p,220,0.5f,1.f);
   CHECK(fabsf(p.learned.load()-before)<1e-6f,"Learning off freezes learning"); }
 { MasterAIProcessor p; p.prepareToPlay(48000,512); set(p,"match",0);
   auto a=render(p,4000,0.5f,3.f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); set(q,"match",85);
   auto b=render(q,4000,0.5f,3.f);
   CHECK(b.lastRms<a.lastRms,"AI match amount changes auto"); }
 { MasterAIProcessor p; p.prepareToPlay(48000,512); set(p,"intensity",0);
   auto a=render(p,4000,0.5f,3.f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); set(q,"intensity",68);
   auto b=render(q,4000,0.5f,3.f);
   CHECK(b.lastRms<a.lastRms,"intensity amount changes auto"); }
 { // LUFS trim: quiet tone should be pulled up toward -14, loud pulled down
   MasterAIProcessor p; p.prepareToPlay(48000,512);
   auto quiet=render(p,1000,0.05f,6.f);
   CHECK(p.autoTrimDb.load()>0.5f,"LUFS trim up on quiet");
   CHECK(quiet.lastRms>0.035f,"quiet loudness raised");
   MasterAIProcessor q; q.prepareToPlay(48000,512);
   render(q,1000,0.9f,6.f);
   CHECK(q.autoTrimDb.load()<-0.5f,"LUFS trim down on loud"); }
 { // Spectral target: bass-heavy tone trimmed vs training off
   MasterAIProcessor p; p.prepareToPlay(48000,512);
   auto a=render(p,60,0.6f,4.f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); set(q,"learning",0);
   auto b=render(q,60,0.6f,4.f);
   CHECK(a.lastRms<b.lastRms,"spectral target trims bass-heavy"); }
 { // Phase guard: anti-phase side reduced when training on
   MasterAIProcessor p; p.prepareToPlay(48000,512);
   auto a=render(p,1000,0.5f,3.f,-1.f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); set(q,"learning",0);
   auto b=render(q,1000,0.5f,3.f,-1.f);
   CHECK(p.correlation.load()<-0.9f,"correlation measured anti-phase");
   CHECK(a.side<b.side,"phase guard reduces anti-phase side"); }
 // 8b) Transient underneath + ceiling knob
 fresh([&](MasterAIProcessor&p){ set(p,"transient",100); set(p,"tattack",6); set(p,"tsustain",0);
   auto a=render(p,220,0.5f,0.5f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   auto b=render(q,220,0.5f,0.5f); CHECK(fabsf(a.rms-b.rms)>0.005f,"Transient Attack changes signal"); });
 fresh([&](MasterAIProcessor&p){ set(p,"transient",100); set(p,"tattack",0); set(p,"tsustain",-6);
   auto a=render(p,220,0.5f,0.5f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   auto b=render(q,220,0.5f,0.5f); CHECK(a.rms<b.rms,"Transient Sustain cut reduces sustain"); });
 fresh([&](MasterAIProcessor&p){ set(p,"ceiling",-6); set(p,"output",12);
   auto r=render(p,220,0.95f); CHECK(r.peak<=0.5012f,"Ceiling knob -6 brickwall"); });
 // 9) State save/restore incl learned
 { MasterAIProcessor p; p.prepareToPlay(48000,512);
   set(p,"drive",77); set(p,"width",70); p.learned.store(0.91f);
   MemoryBlock mb; p.getStateInformation(mb);
   MasterAIProcessor q; q.setStateInformation(mb.getData(),(int)mb.getSize());
   CHECK(fabsf(get(q,"drive")-77)<0.1f,"state drive restored");
   CHECK(fabsf(get(q,"width")-70)<0.1f,"state width restored");
   CHECK(fabsf(q.learned.load()-0.91f)<0.01f,"state learned restored"); }
 // 10) Silence / extremes stay finite
 fresh([&](MasterAIProcessor&p){ auto r=render(p,220,0.f);
   CHECK(r.peak<1e-9f,"silence in silence out"); });
 { MasterAIProcessor p; p.prepareToPlay(48000,512);
   set(p,"drive",100); set(p,"mix",100); set(p,"width",88); set(p,"output",6);
   auto r=render(p,220,1.f,1.f,-1.f);
   CHECK(std::isfinite(r.rms)&&r.peak<=0.8913f,"extremes finite under ceiling"); }
 // 11) Report 33085 fix: blueprint single source, face cross-verify, isolation
 { // every DSP default equals its blueprint node; face conflicts registered only
   for(auto& d : bp::kDials){
     MasterAIProcessor p;
     CHECK(fabsf(get(p,d.id)-d.def)<1e-3f,"default == blueprint node");
     bool conflict = fabsf(d.def-d.faceValue)>1e-4f;
     bool registered = !strcmp(d.id,"mid")||!strcmp(d.id,"hicut")
                    || !strcmp(d.id,"air")||!strcmp(d.id,"mono");
     CHECK(conflict==registered,"face conflict registered set exact");
     if(d.pictured) CHECK(d.cx>=0&&d.cx<=1344&&d.cy>=0&&d.cy<=756,"pictured pos on plate");
     CHECK(d.horizontal==(!strcmp(d.id,"width")),"only width is pictured fader");
   }
   CHECK(bp::find("width")->module==5,"width module 5");
   CHECK(bp::find("softclip")->module==6,"limiter module 6");
   CHECK(bp::find("transient")->module==7&&!bp::find("transient")->pictured,"transient underneath, no pictured section");
   CHECK(bp::find("width")!=bp::find("softclip"),"width/limiter separate nodes");
   CHECK(fabsf(bp::kMatchNode-85)<1e-4f&&fabsf(bp::kIntensityNode-68)<1e-4f,
         "AI Match 85 / Intensity 68 nodes");
   CHECK(fabsf(bp::kCeilingNode+1.f)<1e-4f,"ceiling node -1.0 dBTP");
 }
 // Width sweep must not move ceiling node or brickwall; ceiling sweep
 // must not move width node or side energy ratio.
 fresh([&](MasterAIProcessor&p){ set(p,"output",12);
   set(p,"width",88); auto wide=render(p,220,0.95f,1.f,0.f);
   CHECK(wide.peak<=0.8913f,"width88 still under Ceiling -1.0");
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   set(q,"output",12); set(q,"width",0);
   auto mono=render(q,220,0.95f,1.f,0.f);
   CHECK(mono.peak<=0.8913f,"width0 still under Ceiling -1.0"); });
 fresh([&](MasterAIProcessor&p){ set(p,"width",88);
   auto a=render(p,1000,0.3f,1.f,0.f);
   MasterAIProcessor q; q.prepareToPlay(48000,512); neutral(q);
   set(q,"width",88); set(q,"limthr",-6);
   auto b=render(q,1000,0.3f,1.f,0.f);
   CHECK(fabsf(get(q,"width")-88)<1e-3f,"limiter sweep leaves width node");
   CHECK(a.side>0.05f&&b.side>0.01f,"limiter change does not collapse width"); });
 printf("CHECKS %d FAILS %d\n",checks,fails);
 return fails?1:0;
}
// DO NOT TOUCH
