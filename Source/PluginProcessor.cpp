#include "PluginProcessor.h"
#include "PluginEditor.h"
using namespace juce;
using APF = AudioParameterFloat; using APB = AudioParameterBool; using APC = AudioParameterChoice;

AudioProcessorValueTreeState::ParameterLayout OnlyFinalBossProcessor::makeLayout(){
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto f=[&](const char*id,const char*name,float lo,float hi,float def){
        p.push_back(std::make_unique<APF>(ParameterID{id,1},name,NormalisableRange<float>(lo,hi),def)); };
    auto b=[&](const char*id,const char*name,bool def){
        p.push_back(std::make_unique<APB>(ParameterID{id,1},name,def)); };
    auto c=[&](const char*id,const char*name,StringArray opts,int def){
        p.push_back(std::make_unique<APC>(ParameterID{id,1},name,opts,def)); };
    f("in_trim","IN Trim",-24,24,0); f("out_trim","OUT Trim",-24,24,0); b("bypass","Bypass",false);
    b("analog_on","Analog On",false); b("dyn_on","Dynamics On",false); b("eq_on","EQ On",false);
    b("delay_on","Delay On",false); b("reverb_on","Reverb On",false);
    f("analog_drive","Drive",0,10,0); f("analog_warmth","Warmth",0,10,0);
    c("analog_voice","Analog Voice",{"Tape","Tube"},1);
    f("dyn_comp","GUTTA COMP",0,10,0); b("dyn_gate_on","Gate",false); f("dyn_gate_amt","Gate Amount",0,100,30);
    b("dyn_deess_on","De-esser",false); f("dyn_deess_amt","De-esser Amount",0,100,40); b("dyn_focus","Focus",false);
    c("eq_mode","EQ Mode",{"HOLD","HALF","EXACT","SHARP"},0);
    f("eq_low","Low",-12,12,0); f("eq_high","High",-12,12,0); f("eq_air","Air",0,10,0);
    f("delay_time_ms","Delay Time",1,2000,375);
    c("delay_sync","Delay Sync",{"Free","1/4","1/8","Dotted"},1);
    f("delay_mix","Delay Mix",0,100,0); f("delay_ducking","Ducking",0,100,0); f("delay_feedback","Feedback",0,90,25);
    f("reverb_size","Size",0,100,50); f("reverb_decay","Decay",0.2f,8,1.8f);
    f("reverb_mix","Reverb Mix",0,100,0); f("reverb_predelay","Predelay",0,250,20);
    c("reverb_type","Reverb Type",{"Room","Hall","Plate"},1);
    return {p.begin(),p.end()};
}
OnlyFinalBossProcessor::OnlyFinalBossProcessor()
 : AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true)
                                   .withOutput("Output",AudioChannelSet::stereo(),true)),
   apvts(*this,nullptr,"PARAMS",makeLayout()) {}

gutta::Params OnlyFinalBossProcessor::currentParams() const {
    gutta::Params p; auto g=[&](const char*id){return apvts.getRawParameterValue(id)->load();};
    p.in_trim=g("in_trim");p.out_trim=g("out_trim");p.bypass=g("bypass")>0.5f;
    p.analog_on=g("analog_on")>0.5f;p.dyn_on=g("dyn_on")>0.5f;p.eq_on=g("eq_on")>0.5f;
    p.delay_on=g("delay_on")>0.5f;p.reverb_on=g("reverb_on")>0.5f;
    p.analog_drive=g("analog_drive");p.analog_warmth=g("analog_warmth");p.analog_voice=(int)g("analog_voice");
    p.dyn_comp=g("dyn_comp");p.dyn_gate_on=g("dyn_gate_on")>0.5f;p.dyn_gate_amt=g("dyn_gate_amt");
    p.dyn_deess_on=g("dyn_deess_on")>0.5f;p.dyn_deess_amt=g("dyn_deess_amt");p.dyn_focus=g("dyn_focus")>0.5f;
    p.eq_mode=(int)g("eq_mode");p.eq_low=g("eq_low");p.eq_high=g("eq_high");p.eq_air=g("eq_air");
    p.delay_time_ms=g("delay_time_ms");p.delay_sync=(int)g("delay_sync");
    p.delay_mix=g("delay_mix");p.delay_ducking=g("delay_ducking");p.delay_feedback=g("delay_feedback");
    p.reverb_size=g("reverb_size");p.reverb_decay=g("reverb_decay");p.reverb_mix=g("reverb_mix");
    p.reverb_predelay=g("reverb_predelay");p.reverb_type=(int)g("reverb_type");
    return p;
}
void OnlyFinalBossProcessor::applyParams(const gutta::Params& p,bool preserveIn){
    auto s=[&](const char*id,float v){ if(auto*par=apvts.getParameter(id))
        par->setValueNotifyingHost(par->convertTo0to1(v)); };
    if(!preserveIn)s("in_trim",p.in_trim);
    s("out_trim",p.out_trim);s("bypass",p.bypass?1:0);
    s("analog_on",p.analog_on);s("dyn_on",p.dyn_on);s("eq_on",p.eq_on);s("delay_on",p.delay_on);s("reverb_on",p.reverb_on);
    s("analog_drive",p.analog_drive);s("analog_warmth",p.analog_warmth);s("analog_voice",(float)p.analog_voice);
    s("dyn_comp",p.dyn_comp);s("dyn_gate_on",p.dyn_gate_on);s("dyn_gate_amt",p.dyn_gate_amt);
    s("dyn_deess_on",p.dyn_deess_on);s("dyn_deess_amt",p.dyn_deess_amt);s("dyn_focus",p.dyn_focus);
    s("eq_mode",(float)p.eq_mode);s("eq_low",p.eq_low);s("eq_high",p.eq_high);s("eq_air",p.eq_air);
    s("delay_time_ms",p.delay_time_ms);s("delay_sync",(float)p.delay_sync);
    s("delay_mix",p.delay_mix);s("delay_ducking",p.delay_ducking);s("delay_feedback",p.delay_feedback);
    s("reverb_size",p.reverb_size);s("reverb_decay",p.reverb_decay);s("reverb_mix",p.reverb_mix);
    s("reverb_predelay",p.reverb_predelay);s("reverb_type",(float)p.reverb_type);
}
bool OnlyFinalBossProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    auto in=l.getMainInputChannelSet(), out=l.getMainOutputChannelSet();
    return (in==AudioChannelSet::mono()||in==AudioChannelSet::stereo())
        && (out==AudioChannelSet::mono()||out==AudioChannelSet::stereo());
}
void OnlyFinalBossProcessor::prepareToPlay(double sr,int block){
    sampleRate=sr;
    engine.prepare(sr,block,getTotalNumInputChannels(),getTotalNumOutputChannels());
    setLatencySamples(engine.latencySamples());
    analyzer.prepare(sr); scratchIn.assign((size_t)block,0); scratchOut.assign((size_t)block,0);
}
void OnlyFinalBossProcessor::processBlock(AudioBuffer<float>& buf,MidiBuffer&){
    ScopedNoDenormals noDenormals;
    if(auto*ph=getPlayHead()) if(auto pos=ph->getPosition()) if(pos->getBpm()) engine.bpm=*pos->getBpm();
    int n=buf.getNumSamples(), inCh=getTotalNumInputChannels(), outCh=getTotalNumOutputChannels();
    if(learnArmed.load()) analyzer.feed(buf.getReadPointer(0),n);
    if((int)scratchIn.size()<n){ scratchIn.assign((size_t)n,0); scratchOut.assign((size_t)n,0); }
    const float* ins[2]={buf.getReadPointer(0), inCh>1?buf.getReadPointer(1):buf.getReadPointer(0)};
    float* outs[2]={buf.getWritePointer(0), outCh>1?buf.getWritePointer(1):scratchOut.data()};
    // mono-in: engine reads ins[1] as duplicate; in-place safe (reads before writes per sample)
    engine.process(ins,outs,n,currentParams());
    inPeak.store(engine.inPeak); outPeak.store(engine.outPeak); grDb.store(engine.dyn.grDb);
}
AudioProcessorEditor* OnlyFinalBossProcessor::createEditor(){ return new OnlyFinalBossEditor(*this); }
void OnlyFinalBossProcessor::getStateInformation(MemoryBlock& d){
    auto xml=apvts.copyState().createXml(); copyXmlToBinary(*xml,d); }
void OnlyFinalBossProcessor::setStateInformation(const void* data,int size){
    if(auto xml=getXmlFromBinary(data,size))
        if(xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(ValueTree::fromXml(*xml)); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter(){ return new OnlyFinalBossProcessor(); }
