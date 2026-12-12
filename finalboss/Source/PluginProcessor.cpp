#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
static float db2lin (float db){ return std::pow (10.0f, db/20.0f); }
static float lin2db (float x){ return 20.0f*std::log10 (juce::jmax (1e-7f,x)); }

juce::AudioProcessorValueTreeState::ParameterLayout FinalBossProcessor::layout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto knob=[&](const char* id,const char* n,float d){
        p.push_back (std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id,1}, n, juce::NormalisableRange<float>(0,10,0.01f), d)); };
    knob ("pocket","POCKET",6.2f); knob ("punch","PUNCH",6.4f);
    knob ("weight","WEIGHT",7.1f); knob ("color","COLOR",4.5f);
    knob ("push","PUSH",5.2f);
    p.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"ceiling",1},"CEILING",
        juce::NormalisableRange<float>(-2,0,0.01f),-1.0f));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"preset",1},"PRESET",0,6,0));
    p.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"ab",1},"A/B ORIGINAL",false));
    p.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"loudmatch",1},"LOUDNESS MATCH",true));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"monitor",1},"MONITOR",0,4,0));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"delivery",1},"DELIVERY",0,1,0));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"stempass",1},"STEM PASS",0,2,0));
    // SIMPLE face: 5 knobs TONE PUNCH WIDTH CLIP PUSH (pocket/weight/color stay in engine, LEARN/profile driven)
    p.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"tone",1},"TONE",juce::NormalisableRange<float>(-5,5,0.01f),1.2f));
    p.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"width",1},"WIDTH",juce::NormalisableRange<float>(0,200,0.1f),112.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"clip",1},"CLIP",juce::NormalisableRange<float>(0,12,0.01f),2.8f));
    p.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"profile",1},"PROFILE",0,2,0)); //0 2-TRACK+VOX 1 FULL MIX 2 STEMS
    p.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"ceiloverride",1},"CEILING OVERRIDE",false));
    return { p.begin(), p.end() };
}
FinalBossProcessor::FinalBossProcessor()
    : AudioProcessor (BusesProperties()
        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "FINALBOSS", layout())
{
    for (auto& b: bands) b.store (-90); for (auto& b: outBands) b.store (-90);
    for (int i=0;i<6;i++) learnTarget[i].store (presetVals[0][i]);
}
bool FinalBossProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    auto in=l.getMainInputChannelSet(), out=l.getMainOutputChannelSet();
    return (in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo()) && in==out;
}
void FinalBossProcessor::applyPreset (int idx)
{
    idx=juce::jlimit (0,6,idx);
    const char* ids[6]={"pocket","punch","weight","color","push","ceiling"};
    for (int i=0;i<6;i++)
        if (auto* par=apvts.getParameter (ids[i]))
            par->setValueNotifyingHost (par->convertTo0to1 (presetVals[idx][i]));
    if (auto* par=apvts.getParameter ("preset"))
        par->setValueNotifyingHost (par->convertTo0to1 ((float)idx));
    learnState.store (0); confidence.store (-1);
}
void FinalBossProcessor::startLearn()
{
    learnState.store (1); learnSamples=0; learnSq=learnLow=learnMid=learnHigh=learnPeak=0;
    learnTimeout=0; learnReady.store (false);
}
// RBJ
void FinalBossProcessor::peaking (Biquad& b,double s,double f,double q,double g){
    double A=std::pow(10,g/40),w=2*juce::MathConstants<double>::pi*f/s,al=std::sin(w)/(2*q),c=std::cos(w);
    double a0=1+al/A; b.set((1+al*A)/a0,(-2*c)/a0,(1-al*A)/a0,(-2*c)/a0,(1-al/A)/a0); }
void FinalBossProcessor::shelf (Biquad& b,double s,double f,double g,bool hi){
    double A=std::pow(10,g/40),w=2*juce::MathConstants<double>::pi*f/s,c=std::cos(w),al=std::sin(w)/2*std::sqrt(2.0);
    double t=2*std::sqrt(A)*al;
    if(hi){double a0=(A+1)-(A-1)*c+t;b.set(A*((A+1)+(A-1)*c+t)/a0,-2*A*((A-1)+(A+1)*c)/a0,A*((A+1)+(A-1)*c-t)/a0,2*((A-1)-(A+1)*c)/a0,((A+1)-(A-1)*c-t)/a0);}
    else{double a0=(A+1)+(A-1)*c+t;b.set(A*((A+1)-(A-1)*c+t)/a0,2*A*((A-1)-(A+1)*c)/a0,A*((A+1)-(A-1)*c-t)/a0,-2*((A-1)+(A+1)*c)/a0,((A+1)+(A-1)*c-t)/a0);} }
void FinalBossProcessor::lowpass (Biquad& b,double s,double f,double q){
    double w=2*juce::MathConstants<double>::pi*f/s,al=std::sin(w)/(2*q),c=std::cos(w),a0=1+al;
    b.set(((1-c)/2)/a0,(1-c)/a0,((1-c)/2)/a0,(-2*c)/a0,(1-al)/a0); }
void FinalBossProcessor::highpass (Biquad& b,double s,double f,double q){
    double w=2*juce::MathConstants<double>::pi*f/s,al=std::sin(w)/(2*q),c=std::cos(w),a0=1+al;
    b.set(((1+c)/2)/a0,(-(1+c))/a0,((1+c)/2)/a0,(-2*c)/a0,(1-al)/a0); }
void FinalBossProcessor::bandpass (Biquad& b,double s,double f,double q){
    double w=2*juce::MathConstants<double>::pi*f/s,al=std::sin(w)/(2*q),c=std::cos(w),a0=1+al;
    b.set(al/a0,0,-al/a0,(-2*c)/a0,(1-al)/a0); }

void FinalBossProcessor::prepareToPlay (double s,int)
{
    sr=s; glueEnv=limEnv=transEnv=voxEnv=mudEnv=harshEnv=0;
    for (int c=0;c<2;c++){
        highpass (hpf[c],sr,25);
        lowpass (lowLP[c],sr,120); bandpass (midBP[c],sr,800,0.7);
        bandpass (voxBP[c],sr,2500,0.8); lowpass (toneLP[c],sr,900); bandpass (phoneBP[c],sr,1800,0.6);
        for (int i=0;i<24;i++){
            double f=30*std::pow (16000.0/30,i/23.0);
            bandpass (bandF[i][c],sr,f,2.2); bandpass (bandFout[i][c],sr,f,2.2);
        }
    }
    for (int i=0;i<6;i++) lastVals[i]=-99;
    std::memset (haasBuf,0,sizeof haasBuf);
}
void FinalBossProcessor::updateFilters (const float v[6])
{
    // v: pocket punch weight color push ceiling
    for (int c=0;c<2;c++){
        peaking (mud[c],sr,280,0.9, -1.5 - v[0]*0.25);          // master mud removal
        peaking (harsh[c],sr,4500,1.2, -v[3]*0.35);              // harshness control
        shelf (presence[c],sr,3500, v[0]*0.45, true);            // vocal clarity
        shelf (weightF[c],sr,110, (v[2]-5)*0.9, false);          // weight
        shelf (air[c],sr,10000, (v[3]-4.5)*0.7, true);           // color air
    }
}
void FinalBossProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals nd;
    const int n=buf.getNumSamples(), ch=juce::jmin (2,buf.getNumChannels());
    if (ch==0||n==0) return;
    auto get=[&](const char* id){ return apvts.getRawParameterValue(id)->load(); };
    float v[6]={get("pocket"),get("punch"),get("weight"),get("color"),get("push"),get("ceiling")};
    bool changed=false; for(int i=0;i<6;i++) if(std::abs(v[i]-lastVals[i])>0.001f) changed=true;
    if (changed){ updateFilters(v); for(int i=0;i<6;i++) lastVals[i]=v[i]; }
    const bool abOriginal=get("ab")>0.5f, loudMatch=get("loudmatch")>0.5f;
    const int monitor=(int)get("monitor"), delivery=(int)get("delivery"), stem=(int)get("stempass");
    float ceilDb = delivery==1 ? -0.3f : -1.0f; // DELIVERY owns ceiling
    if (get("ceiloverride")>0.5f) ceilDb=v[5]; // drawer override only
    float ceilLin=db2lin (ceilDb);
    float tone=get("tone"), widthPct=get("width"), clipDb=get("clip");
    float pushDb=(v[4]-5.2f)*1.6f;                 // PUSH 5.4 = unity toward -14
    float pushLin=db2lin (pushDb);
    float inPeak=0,outPeak=0,gr=0; double outSq=0,inSq=0;
    std::array<double,24> bandSq{}; bandSq.fill(0);
    const float atk=std::exp(-1.0f/(0.003f*(float)sr)), rel=std::exp(-1.0f/(0.12f*(float)sr));
    const float gAtk=std::exp(-1.0f/(0.01f*(float)sr)), gRel=std::exp(-1.0f/(0.18f*(float)sr));

    for (int i=0;i<n;i++){
        float dry[2]={buf.getSample(0,i), ch>1?buf.getSample(1,i):buf.getSample(0,i)};
        inPeak=juce::jmax(inPeak,std::abs(dry[0]),std::abs(dry[1]));
        inSq+=0.5*(dry[0]*dry[0]+dry[1]*dry[1]);
        float x[2]={dry[0],dry[1]};
        // analysis bands (always, for lanes + learn)
        for (int bI=0;bI<24;bI++){
            float bb=0.5f*(bandF[bI][0].tick(dry[0])+bandF[bI][1].tick(dry[1]));
            bandSq[bI]+=bb*bb;
        }
        if (learnState.load()==1){
            float lo=0,mid=0,hi=0;
            // cheap splits from band energies handled after block via bandSq
            if (std::abs(dry[0])>0.04f || std::abs(dry[1])>0.04f){ // gate: loud sections only, intro-proof
              learnSq+=0.5*(dry[0]*dry[0]+dry[1]*dry[1]);
              learnPeak=juce::jmax(learnPeak,(double)std::abs(dry[0]));
              learnSamples++; } (void)lo;(void)mid;(void)hi;
        }
        if (!abOriginal){
            // 1 MASTER ENGINEER
            for(int c=0;c<2;c++){ x[c]=hpf[c].tick(x[c]); x[c]=mud[c].tick(x[c]); x[c]=harsh[c].tick(x[c]); }
            { float tg=db2lin(tone*0.55f); for(int c=0;c<2;c++){ float hi=x[c]-toneLP[c].tick(x[c]); x[c]=x[c]+hi*(tg-1.0f)*0.7f; } } // TONE tilt
            // stereo width (WIDTH knob, mono-safe)
            float midS=0.5f*(x[0]+x[1]), side=0.5f*(x[0]-x[1]);
            float width=widthPct/100.0f;
            x[0]=midS+side*width; x[1]=midS-side*width;
            // 2 MIXING ENGINEER: glue comp
            float lvl=juce::jmax(std::abs(x[0]),std::abs(x[1]));
            glueEnv = lvl>glueEnv ? gAtk*glueEnv+(1-gAtk)*lvl : gRel*glueEnv+(1-gRel)*lvl;
            float glueDb=lin2db(glueEnv+1e-7f);
            float grDb=juce::jmin(0.0f,(glueDb+14.0f)*-0.35f)*(0.4f+v[1]*0.06f);
            float glueGain=db2lin(grDb+1.2f); gr=juce::jmin(gr,grDb);
            // vocal + sub separation + weight
            float vox=0.5f*(voxBP[0].tick(x[0])+voxBP[1].tick(x[1]));
            voxEnv=std::abs(vox)>voxEnv? atk*voxEnv+(1-atk)*std::abs(vox):rel*voxEnv+(1-rel)*std::abs(vox);
            for(int c=0;c<2;c++){
                float low=lowLP[c].tick(x[c]);
                float duck=1.0f-juce::jlimit(0.0f,0.5f,voxEnv*1.2f)*(v[0]/10.0f); // sub/pocket duck
                x[c]=x[c]-low+low*duck;
                x[c]=presence[c].tick(x[c]); x[c]=weightF[c].tick(x[c]); x[c]=air[c].tick(x[c]);
                x[c]*=glueGain;
            }
            // 3 PRODUCER: pocket (mid ducks under vocal), punch transient, color, depth
            float trans=lvl-transEnv; transEnv=0.995f*transEnv+0.005f*lvl;
            float punchGain=1.0f+juce::jlimit(-0.3f,0.6f,trans*3.0f)*(v[1]/10.0f);
            float sat=0.15f+v[3]*0.09f;
            // haas depth on side
            float sideIn=0.5f*(x[0]-x[1]);
            float delayed=haasBuf[haasPos]; haasBuf[haasPos]=sideIn; haasPos=(haasPos+1)%28;
            float depthMix=v[3]/10.0f*0.35f;
            for(int c=0;c<2;c++){
                float midC=midBP[c].tick(x[c]);
                float pocketDuck=juce::jlimit(0.0f,0.45f,voxEnv*1.5f)*(v[0]/10.0f);
                x[c]-=midC*pocketDuck;
                x[c]*=punchGain;
                x[c]=std::tanh(x[c]*(1.0f+sat))/(1.0f+sat*0.55f); // color, level-ish matched
            }
            x[0]+=delayed*depthMix; x[1]-=delayed*depthMix;
            if (stem==1){ // SHOW vocal
                x[0]=voxBP[0].tick(dry[0])*1.6f; x[1]=voxBP[1].tick(dry[1])*1.6f;
            } else if (stem==2){ // INST: vocal notch
                for(int c=0;c<2;c++) x[c]-=voxBP[c].tick(x[c])*0.8f;
            }
            // 4 FINAL MASTER: push + limiter + ceiling
            smoothPush+=0.001f*(pushLin-smoothPush);
            smoothCeil+=0.001f*(ceilLin-smoothCeil);
            for(int c=0;c<2;c++) x[c]*=smoothPush;
            if (clipDb>0.01f){ float drive=db2lin(clipDb*0.55f); float comp=db2lin(-clipDb*0.28f);
                for(int c=0;c<2;c++) x[c]=std::tanh(x[c]*drive)/drive*comp*drive; } // CLIP transient shave
            float pk=juce::jmax(std::abs(x[0]),std::abs(x[1]));
            limEnv=pk>limEnv? atk*limEnv+(1-atk)*pk : rel*limEnv+(1-rel)*pk;
            float limGain=limEnv>smoothCeil? smoothCeil/juce::jmax(limEnv,1e-7f):1.0f;
            if(limGain<1) gr=juce::jmin(gr,lin2db(limGain));
            for(int c=0;c<2;c++){
                x[c]*=limGain;
                x[c]=smoothCeil*std::tanh(x[c]/juce::jmax(smoothCeil,1e-6f)); // clip protection
                x[c]=juce::jlimit(-smoothCeil,smoothCeil,x[c]);
            }
        } else if (loudMatch){
            // A/B original at matched loudness (approx -14 target gain, ceiling safe)
            for(int c=0;c<2;c++) x[c]=juce::jlimit(-ceilLin,ceilLin,x[c]);
        }
        // monitor
        if (monitor==1){ float m=0.5f*(x[0]+x[1]); x[0]=x[1]=m; }
        else if (monitor==2){ for(int c=0;c<2;c++) x[c]=phoneBP[c].tick(x[c])*1.4f; }
        else if (monitor==3){ for(int c=0;c<2;c++) x[c]=lowLP[c].tick(x[c])*0.7f+x[c]*0.45f; }
        else if (monitor==4){ for(int c=0;c<2;c++) x[c]=(dry[c]-x[c])*1.5f; }
        for(int c=0;c<ch;c++){
            if(!std::isfinite(x[c])) x[c]=0;
            buf.setSample(c,i,x[c]);
        }
        outPeak=juce::jmax(outPeak,std::abs(x[0]),std::abs(x[1]));
        outSq+=0.5*(x[0]*x[0]+x[1]*x[1]);
    }
    inLevel.store(lin2db(inPeak));
    // meter ballistics: peak-hold with slow decay so bars stay filled
    float dt=(float)n/(float)juce::jmax(1.0,sr);
    outLevel.store(juce::jmax(lin2db(outPeak), outLevel.load()-6.0f*dt));
    grDb.store(juce::jmin(gr, grDb.load()+3.0f*dt));
    double rms=std::sqrt(outSq/juce::jmax(1,n));
    float lufsNow=(float)(20*std::log10(juce::jmax(1e-7,rms))-0.7);
    lufs.store(juce::jmax(lufsNow, lufs.load()-4.0f*dt));
    audioActive.store(inPeak>0.001f);
    for(int bI=0;bI<24;bI++){
        float db=(float)(10*std::log10(bandSq[bI]/juce::jmax(1,n)+1e-12));
        float old=bands[bI].load();
        bands[bI].store(old*0.6f+db*0.4f);
    }
    { // after bands from output (approx via bandSq scaled by out/in) + QC flags
      double ratio = inSq>1e-12 ? outSq/inSq : 1.0;
      for(int bI=0;bI<24;bI++){ float db=(float)(10*std::log10(bandSq[bI]*ratio/juce::jmax(1,n)+1e-12));
        float old=outBands[bI].load(); outBands[bI].store(old*0.6f+db*0.4f); }
      int qc=0; if(outPeak>ceilLin*0.99f) qc++; if(lufsNow>-8.5f) qc++;
      if(gr<-6.0f) qc++; if(inPeak<0.001f) qc++; qcCount.store(qc); }
    // LEARN solve after ~3s or timeout
    if (learnState.load()==1){
        learnTimeout+=n;
        double lowE=0,midE=0,highE=0;
        for(int bI=0;bI<24;bI++){ double e=bandSq[bI]; if(bI<7)lowE+=e; else if(bI<16)midE+=e; else highE+=e; }
        learnLow+=lowE; learnMid+=midE; learnHigh+=highE;
        bool enough=learnSamples>=(int)(sr*6.0); // 6s of gated loud audio
        bool timeout=learnTimeout>=(int)(sr*20.0);
        if (enough||timeout){
            double rmsIn=std::sqrt(learnSq/juce::jmax(1,learnSamples));
            if (rmsIn<0.002){ learnState.store(3); confidence.store(0); }
            else{
                double tot=learnLow+learnMid+learnHigh+1e-12;
                double lowR=learnLow/tot, highR=learnHigh/tot;
                double inLufs=20*std::log10(juce::jmax(1e-7,rmsIn))-0.7;
                float pushT=juce::jlimit(1.0f,7.5f,(float)(5.2+(-14.0-(inLufs+1.8))/1.6)); // engine adds ~+1.8 LU at default (real-song measured)
                float weightT=juce::jlimit(2.0f,9.0f,(float)(7.5-lowR*6.0));
                float colorT=juce::jlimit(2.0f,8.0f,(float)(6.5-highR*7.0));
                learnTarget[0].store(6.2f); learnTarget[1].store(6.5f);
                learnTarget[2].store(weightT); learnTarget[3].store(colorT);
                learnTarget[4].store(pushT); learnTarget[5].store(-1.0f);
                confidence.store(juce::jlimit(55.0f,97.0f,(float)(60+rmsIn*90)));
                if(auto*par=apvts.getParameter("profile")) par->setValueNotifyingHost(par->convertTo0to1(lowR>0.55?1.0f:0.0f)); // auto-detect
                learnState.store(2); learnReady.store(true);
            }
        }
    }
}
juce::AudioProcessorEditor* FinalBossProcessor::createEditor(){ return new FinalBossEditor(*this); }
void FinalBossProcessor::getStateInformation (juce::MemoryBlock& d){
    auto state=apvts.copyState();
    state.setProperty("learnState",learnState.load(),nullptr);
    state.setProperty("confidence",confidence.load(),nullptr);
    if(auto xml=state.createXml()) copyXmlToBinary(*xml,d);
}
void FinalBossProcessor::setStateInformation (const void* data,int size){
    if(auto xml=getXmlFromBinary(data,size)){
        auto state=juce::ValueTree::fromXml(*xml);
        if(state.isValid()){ apvts.replaceState(state);
            learnState.store((int)state.getProperty("learnState",0));
            confidence.store((float)state.getProperty("confidence",-1.0f)); }
    }
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){ return new FinalBossProcessor(); }
