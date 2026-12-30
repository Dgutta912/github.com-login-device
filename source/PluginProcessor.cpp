// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Connect functions only. Pictured pixels only.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "BlueprintV35.h"
#include <cmath>
using namespace juce;
static AudioParameterFloat* F(const char* id,const char* n,float lo,float hi,float def,float skew=1.f){
 return new AudioParameterFloat(ParameterID{id,1},n,NormalisableRange<float>(lo,hi,0.f,skew),def); }
AudioProcessorValueTreeState::ParameterLayout MasterAIProcessor::layout(){
 std::vector<std::unique_ptr<RangedAudioParameter>> v;
 // Generated from the blueprint table (BlueprintV35.h) — the single
 // source of truth. No dial value is hard-coded anywhere else.
 for(auto& d : bp::kDials)
   v.emplace_back(F(d.id,d.name,d.lo,d.hi,d.def,d.skew));
 for(auto& t : bp::kToggles)
   v.emplace_back(new AudioParameterBool(ParameterID{t.id,1},t.name,t.def));
 return {v.begin(),v.end()};
}
MasterAIProcessor::MasterAIProcessor()
 : AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true)
                                   .withOutput("Output",AudioChannelSet::stereo(),true)),
   apvts(*this,nullptr,"PARAMS",layout()) {}
bool MasterAIProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
 return l.getMainOutputChannelSet()==AudioChannelSet::stereo()
     && l.getMainInputChannelSet()==AudioChannelSet::stereo(); }
void MasterAIProcessor::prepareToPlay(double s,int){ sr=s; compEnv=0; limEnv=1; grAvg=0;
 for(auto* a:{&hp,&lp,&bass,&mid,&airLP,&sideLP,&tapeLP}) for(auto&b:*a)b.reset();
 for(auto&c:resCut) for(auto&b:c)b.reset();
 for(auto&c:specTrim) for(auto&b:c)b.reset();
 for(auto&b:resDet) b.reset();
 anaLow.reset(); anaMid.reset(); sideHP.reset();
 learnSamples=learnSumSq=learnPeak=corrNum=corrL=corrR=0;
 bandE[0]=bandE[1]=bandE[2]=resE[0]=resE[1]=resE[2]=broadE=loudMs=trimDb=0;
 specDb[0]=specDb[1]=specDb[2]=resDb[0]=resDb[1]=resDb[2]=0; coeffCounter=0;
 learned.store(bp::kLearnedStart); crestDb.store(bp::kCrestDb);
 correlation.store(bp::kCorrelation); transientPct.store(64.f);
 transFast=transSlow=inRmsMs=outRmsMs=abTrimDb=0; compGrDb.store(0); limGrDb.store(0); transLevel.store(0);
 loudnessDb.store(bp::kLufsTarget); autoTrimDb.store(0.f); }
void MasterAIProcessor::setHP(Biquad&b,float f,float q){ f=jlimit(10.f,(float)sr*0.45f,f);
 float w=2*3.14159265f*f/(float)sr,c=cosf(w),al=sinf(w)/(2*q),a0=1+al;
 b.b0=((1+c)/2)/a0;b.b1=(-(1+c))/a0;b.b2=b.b0;b.a1=(-2*c)/a0;b.a2=(1-al)/a0; }
void MasterAIProcessor::setLP(Biquad&b,float f,float q){ f=jlimit(10.f,(float)sr*0.45f,f);
 float w=2*3.14159265f*f/(float)sr,c=cosf(w),al=sinf(w)/(2*q),a0=1+al;
 b.b0=((1-c)/2)/a0;b.b1=(1-c)/a0;b.b2=b.b0;b.a1=(-2*c)/a0;b.a2=(1-al)/a0; }
void MasterAIProcessor::setBP(Biquad&b,float f,float q){ f=jlimit(10.f,(float)sr*0.45f,f);
 float w=2*3.14159265f*f/(float)sr,c=cosf(w),al=sinf(w)/(2*q),a0=1+al;
 b.b0=al/a0;b.b1=0;b.b2=-al/a0;b.a1=(-2*c)/a0;b.a2=(1-al)/a0; }
void MasterAIProcessor::setPeak(Biquad&b,float f,float q,float g){ float A=powf(10.f,g/40.f);
 float w=2*3.14159265f*f/(float)sr,c=cosf(w),al=sinf(w)/(2*q),a0=1+al/A;
 b.b0=(1+al*A)/a0;b.b1=(-2*c)/a0;b.b2=(1-al*A)/a0;b.a1=b.b1;b.a2=(1-al/A)/a0; }
void MasterAIProcessor::setLowShelf(Biquad&b,float f,float g){ float A=powf(10.f,g/40.f);
 float w=2*3.14159265f*f/(float)sr,c=cosf(w),al=sinf(w)/(2*0.707f),sq=2*sqrtf(A)*al,a0=(A+1)+(A-1)*c+sq;
 b.b0=A*((A+1)-(A-1)*c+sq)/a0; b.b1=2*A*((A-1)-(A+1)*c)/a0; b.b2=A*((A+1)-(A-1)*c-sq)/a0;
 b.a1=-2*((A-1)+(A+1)*c)/a0; b.a2=((A+1)+(A-1)*c-sq)/a0; }
void MasterAIProcessor::processBlock(AudioBuffer<float>& buf,MidiBuffer&){
 ScopedNoDenormals nd; int n=buf.getNumSamples(); if(buf.getNumChannels()<2||n==0)return;
 float inG=Decibels::decibelsToGain(p("input")), outG=Decibels::decibelsToGain(p("output"));
 bool learning=p("learning")>0.5f, training=p("training")>0.5f;
 bool commercial=training;
 // Pictured AI nodes (match 85/intensity 68, Learning Active) = full auto 1. Manual exact.
 float ai = (learning&&training) ? jlimit(0.f,1.f,(p("match")/bp::kMatchNode)*(p("intensity")/bp::kIntensityNode)) : 0.f;
 float thr=p("threshold"), ratio=p("ratio");
 float drive=p("drive")/100.f, air=p("air")/100.f, mix=p("mix")/100.f;
 bool tape=p("tape")>0.5f;
 // MODULE 5 STEREO IMAGER data only. Never reads limiter.
 float width=p("width")/bp::kWidthUnity, bal=p("balance")/100.f; // pictured 0..88, 44 = unity
 // MODULE 6 LIMITER data only. Ceiling pictured knob, default -1.0 dBTP.
 float ceil=Decibels::decibelsToGain(p("ceiling")), limThr=Decibels::decibelsToGain(p("limthr"));
 float soft=p("softclip")/100.f;
 float atk=expf(-1.f/((p("attack")/1000.f)*(float)sr)), rel=expf(-1.f/((p("release")/1000.f)*(float)sr));
 float limRel=expf(-1.f/((p("limrel")/1000.f)*(float)sr));
 float ema=1.f/((float)sr*0.5f), loudEma=1.f/((float)sr*1.0f);
 static const float resF[3]={2500.f,4000.f,6500.f}, specF[3]={120.f,1000.f,8000.f};
 const float targetShare[3]={commercial?0.50f:0.45f,0.35f,commercial?0.15f:0.20f};
 for(int ch=0;ch<2;ch++){ setHP(hp[(size_t)ch],p("lowcut")); setLP(lp[(size_t)ch],p("hicut"));
   setLowShelf(bass[(size_t)ch],120.f,p("bass")); setPeak(mid[(size_t)ch],1000.f,0.8f,p("mid")); setLP(airLP[(size_t)ch],6000.f);
   setLP(sideLP[(size_t)ch],p("mono")); setHP(sideHP,p("mono")); setLP(tapeLP[(size_t)ch],12000.f); }
 setLP(anaLow,200.f); setLP(anaMid,4000.f);
 for(int k=0;k<3;k++) setBP(resDet[(size_t)k],resF[(size_t)k],8.f);
 float ip=0,op=0;
 for(int i=0;i<n;i++){
  float dryL=buf.getSample(0,i)*inG, dryR=buf.getSample(1,i)*inG;
  ip=jmax(ip,jmax(fabsf(dryL),fabsf(dryR)));
  float mono=(dryL+dryR)*0.5f;
  if(learning){
    learnSamples++; learnSumSq+=dryL*dryL+dryR*dryR;
    learnPeak=jmax(learnPeak,jmax(fabsf(dryL),fabsf(dryR)));
    corrNum+=dryL*dryR; corrL+=dryL*dryL; corrR+=dryR*dryR;
    learned.store(jmin(1.f,learned.load()+1.f/((float)sr*bp::kLearnSeconds)));
    float lo=anaLow.tick(mono), md=anaMid.tick(mono)-lo, hi=mono-lo-md;
    bandE[0]+=ema*(lo*lo-bandE[0]); bandE[1]+=ema*(md*md-bandE[1]); bandE[2]+=ema*(hi*hi-bandE[2]);
    broadE+=ema*(mono*mono-broadE);
    for(int k=0;k<3;k++){ float d=resDet[(size_t)k].tick(mono); resE[(size_t)k]+=ema*(d*d-resE[(size_t)k]); }
    loudMs+=loudEma*((dryL*dryL+dryR*dryR)*0.5f-loudMs);
    if((int)learnSamples%2048==0){
      float rms=sqrtf(learnSumSq/(2*learnSamples));
      if(rms>1e-6f&&learnPeak>1e-6f)
        crestDb.store(jlimit(0.f,40.f,Decibels::gainToDecibels(learnPeak)-Decibels::gainToDecibels(rms)));
      float d=sqrtf(corrL*corrR); if(d>1e-9f) correlation.store(jlimit(-1.f,1.f,corrNum/d));
      transientPct.store(p("transient"));
      if(loudMs>1e-9f) loudnessDb.store(10.f*log10f(loudMs)-0.691f);
    }
  }
  // Adapt auto sections ~every 256 samples (spectral target, 3 resonance cuts, -14 LUFS trim)
  if(++coeffCounter>=256){ coeffCounter=0;
    float total=bandE[0]+bandE[1]+bandE[2];
    for(int k=0;k<3;k++){
      float wantSpec=0.f, wantRes=0.f;
      if(learning&&ai>0&&total>1e-9f){
        float share=bandE[(size_t)k]/total;
        wantSpec=jlimit(-3.f,3.f,10.f*log10f(targetShare[(size_t)k]/jmax(share,1e-4f)))*ai;
        float excess=10.f*log10f(jmax(resE[(size_t)k],1e-12f)/jmax(broadE,1e-12f));
        wantRes=-jlimit(0.f,6.f,(excess+12.f)/4.f)*ai;
      }
      specDb[(size_t)k]+=0.2f*(wantSpec-specDb[(size_t)k]); resDb[(size_t)k]+=0.2f*(wantRes-resDb[(size_t)k]);
      for(int ch=0;ch<2;ch++){ setPeak(specTrim[(size_t)ch][(size_t)k],specF[(size_t)k],0.9f,specDb[(size_t)k]);
                               setPeak(resCut[(size_t)ch][(size_t)k],resF[(size_t)k],6.f,resDb[(size_t)k]); }
    }
    float wantTrim=0.f;
    if(learning&&ai>0&&loudMs>1e-9f)
      wantTrim=jlimit(-6.f,6.f,bp::kLufsTarget-loudnessDb.load())*ai;
    float maxStep=0.5f*256.f/(float)sr; // 0.5 dB/sec slew
    trimDb+=jlimit(-maxStep,maxStep,wantTrim-trimDb);
    autoTrimDb.store(trimDb);
  }
  float x[2]={dryL,dryR};
  for(int ch=0;ch<2;ch++){ x[(size_t)ch]=hp[(size_t)ch].tick(x[(size_t)ch]); x[(size_t)ch]=bass[(size_t)ch].tick(x[(size_t)ch]); x[(size_t)ch]=mid[(size_t)ch].tick(x[(size_t)ch]); x[(size_t)ch]=lp[(size_t)ch].tick(x[(size_t)ch]);
    for(int k=0;k<3;k++){ x[(size_t)ch]=specTrim[(size_t)ch][(size_t)k].tick(x[(size_t)ch]); x[(size_t)ch]=resCut[(size_t)ch][(size_t)k].tick(x[(size_t)ch]); } }
  float det=jmax(fabsf(x[0]),fabsf(x[1]));
  compEnv = det>compEnv ? atk*compEnv+(1-atk)*det : rel*compEnv+(1-rel)*det;
  float envDb=Decibels::gainToDecibels(jmax(compEnv,1e-6f));
  float grDb = envDb>thr ? -(envDb-thr)*(1.f-1.f/ratio) : 0.f;
  grAvg+=0.001f*(grDb-grAvg);
  float cg=Decibels::decibelsToGain(grDb+p("makeup")); compGrDb.store(grDb); // pictured Makeup +3.2
  x[0]*=cg; x[1]*=cg;
  for(int ch=0;ch<2;ch++){
    float d = tape ? tanhf(x[(size_t)ch]*(1+drive*2.f))/(1+drive*0.7f)
                   : tanhf(x[(size_t)ch]*(1+drive*4.f))/(1+drive*1.2f);
    if(tape) d=tapeLP[(size_t)ch].tick(d); else tapeLP[(size_t)ch].tick(d); // keep state warm, no switch click
    float hi=x[(size_t)ch]-airLP[(size_t)ch].tick(x[(size_t)ch]);
    float wet=d+hi*air*0.8f;
    x[(size_t)ch]=x[(size_t)ch]*(1-mix)+wet*mix;
  }
  float m=(x[0]+x[1])*0.5f, s=(x[0]-x[1])*0.5f;
  sideLP[0].tick(s); float sHi=sideHP.tick(s); // HP side: lows stay mono, no subtraction phase leak
  float phaseGuard=1.f;
  if(training&&correlation.load()<0.2f)
    phaseGuard=jlimit(0.25f,1.f,(correlation.load()+1.f)/1.2f); // prevent phase cancellation
  s = sHi*width*(1.f+bal*0.5f)*phaseGuard; m*= (1.f-bal*0.25f);
  x[0]=(m+s)*Decibels::decibelsToGain(trimDb);
  x[1]=(m-s)*Decibels::decibelsToGain(trimDb);
  // TRANSIENT underneath (no pictured section on 33079): 64% scales Attack +2.2 / Sustain -1.0 dB.
  { float detT=jmax(fabsf(x[0]),fabsf(x[1]));
    float fAtk=expf(-1.f/(0.001f*(float)sr)), sAtk=expf(-1.f/(0.050f*(float)sr));
    transFast=fAtk*transFast+(1-fAtk)*detT; transSlow=sAtk*transSlow+(1-sAtk)*detT;
    float amt=p("transient")/64.f; // pictured 64 = full pictured attack/sustain
    float atkPart=jmax(0.f,transFast-transSlow), susPart=jmin(transFast,transSlow);
    float denom=jmax(detT,1e-6f);
    float gDb=amt*(p("tattack")*jlimit(0.f,1.f,atkPart/denom)
                  +p("tsustain")*jlimit(0.f,1.f,susPart/denom)*0.5f);
    float tg=Decibels::decibelsToGain(jlimit(-6.f,6.f,gDb));
    x[0]*=tg; x[1]*=tg; transLevel.store(jlimit(0.f,1.f,detT)); }
  float pk=jmax(fabsf(x[0]),fabsf(x[1]));
  float target = pk>limThr ? limThr/jmax(pk,1e-6f) : 1.f;
  limEnv = target<limEnv ? target : limRel*limEnv+(1-limRel)*target; limGrDb.store(Decibels::gainToDecibels(jmax(limEnv,1e-6f)));
  for(int ch=0;ch<2;ch++){
    float y=x[(size_t)ch]*limEnv*outG;
    if(soft>0) y=(1-soft)*y+soft*ceil*tanhf(y/jmax(ceil,1e-6f));
    y=jlimit(-ceil,ceil,y);
    buf.setSample(ch,i,y); op=jmax(op,fabsf(y));
  }
 }
 inPeak.store(ip); outPeak.store(op);
}
AudioProcessorEditor* MasterAIProcessor::createEditor(){ return new MasterAIEditor(*this); }
void MasterAIProcessor::getStateInformation(MemoryBlock& d){
 auto s=apvts.copyState(); s.setProperty("learned",learned.load(),nullptr);
 std::unique_ptr<XmlElement> x(s.createXml()); copyXmlToBinary(*x,d); }
void MasterAIProcessor::setStateInformation(const void* data,int sz){
 std::unique_ptr<XmlElement> x(getXmlFromBinary(data,sz));
 if(x&&x->hasTagName(apvts.state.getType())){
   auto tree=ValueTree::fromXml(*x);
   learned.store(jlimit(0.f,1.f,(float)tree.getProperty("learned",bp::kLearnedStart)));
   apvts.replaceState(tree); } }
AudioProcessor* JUCE_CALLTYPE createPluginFilter(){ return new MasterAIProcessor(); }
// DO NOT TOUCH
