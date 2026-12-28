// Teach quiz + LEARN measurement + tap-to-copy state. No JUCE dependency.
#pragma once
#include "Dsp.h"
#include <cstdio>
#include <map>
#include <sstream>

namespace gutta {

// ---------- section-scoped JSON snapshot (tap-to-copy) ----------
inline std::string paramsToJson(const Params& p, const std::string& cardId = "all") {
    char b[2048];
    auto sec = [&](const char* id){ return cardId=="all"||cardId==id; };
    std::string s = "{\"app\":\"GUTTA THE ONLY FINAL BOSS\",\"version\":1,\"cardId\":\""+cardId+"\",\"params\":{";
    bool first=true;
    auto add=[&](const char* k,double v){ char t[128]; std::snprintf(t,sizeof t,"%s\"%s\":%.6g",first?"":",",k,v); s+=t; first=false; };
    if(sec("global")){add("in_trim",p.in_trim);add("out_trim",p.out_trim);add("bypass",p.bypass?1:0);}
    if(sec("analog")){add("analog_on",p.analog_on);add("analog_drive",p.analog_drive);add("analog_warmth",p.analog_warmth);add("analog_voice",p.analog_voice);}
    if(sec("dynamics")){add("dyn_on",p.dyn_on);add("dyn_comp",p.dyn_comp);add("dyn_gate_on",p.dyn_gate_on);add("dyn_gate_amt",p.dyn_gate_amt);add("dyn_deess_on",p.dyn_deess_on);add("dyn_deess_amt",p.dyn_deess_amt);add("dyn_focus",p.dyn_focus);}
    if(sec("eq")){add("eq_on",p.eq_on);add("eq_mode",p.eq_mode);add("eq_low",p.eq_low);add("eq_high",p.eq_high);add("eq_air",p.eq_air);}
    if(sec("delay")){add("delay_on",p.delay_on);add("delay_time_ms",p.delay_time_ms);add("delay_sync",p.delay_sync);add("delay_mix",p.delay_mix);add("delay_ducking",p.delay_ducking);add("delay_feedback",p.delay_feedback);}
    if(sec("reverb")){add("reverb_on",p.reverb_on);add("reverb_size",p.reverb_size);add("reverb_decay",p.reverb_decay);add("reverb_mix",p.reverb_mix);add("reverb_predelay",p.reverb_predelay);add("reverb_type",p.reverb_type);}
    (void)b; s += "}}"; return s;
}
// validated restore: only known keys, clamped to layout ranges; false = rejected, p unchanged
inline bool paramsFromJson(const std::string& j, Params& p, std::string* cardOut=nullptr) {
    if(j.find("GUTTA THE ONLY FINAL BOSS")==std::string::npos) return false;
    if(j.find("\"version\":1")==std::string::npos) return false;
    std::string card="all"; auto cp=j.find("\"cardId\":\"");
    if(cp!=std::string::npos){ auto e=j.find('"',cp+10); card=j.substr(cp+10,e-(cp+10)); }
    if(cardOut)*cardOut=card;
    Params q=p; bool any=false;
    auto get=[&](const char* k,double lo,double hi,double& dst){
        std::string key=std::string("\"")+k+"\":"; auto pos=j.find(key); if(pos==std::string::npos)return;
        try{ double v=std::stod(j.substr(pos+key.size())); if(std::isfinite(v)){dst=clampf((float)v,(float)lo,(float)hi);any=true;} }catch(...){} };
    double v;
    #define G(k,lo,hi,field) v=q.field; get(k,lo,hi,v); q.field=(decltype(q.field))v;
    G("in_trim",-24,24,in_trim) G("out_trim",-24,24,out_trim) G("bypass",0,1,bypass)
    G("analog_on",0,1,analog_on) G("analog_drive",0,10,analog_drive) G("analog_warmth",0,10,analog_warmth) G("analog_voice",0,1,analog_voice)
    G("dyn_on",0,1,dyn_on) G("dyn_comp",0,10,dyn_comp) G("dyn_gate_on",0,1,dyn_gate_on) G("dyn_gate_amt",0,100,dyn_gate_amt)
    G("dyn_deess_on",0,1,dyn_deess_on) G("dyn_deess_amt",0,100,dyn_deess_amt) G("dyn_focus",0,1,dyn_focus)
    G("eq_on",0,1,eq_on) G("eq_mode",0,3,eq_mode) G("eq_low",-12,12,eq_low) G("eq_high",-12,12,eq_high) G("eq_air",0,10,eq_air)
    G("delay_on",0,1,delay_on) G("delay_time_ms",1,2000,delay_time_ms) G("delay_sync",0,3,delay_sync)
    G("delay_mix",0,100,delay_mix) G("delay_ducking",0,100,delay_ducking) G("delay_feedback",0,90,delay_feedback)
    G("reverb_on",0,1,reverb_on) G("reverb_size",0,100,reverb_size) G("reverb_decay",0.2,8,reverb_decay)
    G("reverb_mix",0,100,reverb_mix) G("reverb_predelay",0,250,reverb_predelay) G("reverb_type",0,2,reverb_type)
    #undef G
    if(!any) return false; p=q; return true;
}
struct CopyPaste { // undoable restore
    std::string clipboard; std::vector<Params> undo;
    std::string copy(const Params&p,const std::string&card){clipboard=paramsToJson(p,card);return clipboard;}
    bool paste(Params&p){ Params before=p; if(!paramsFromJson(clipboard,p))return false; undo.push_back(before); return true; }
    bool undoRestore(Params&p){ if(undo.empty())return false; p=undo.back(); undo.pop_back(); return true; }
};

// ---------- Teach quiz: cover -> A/B -> pick -> reason ----------
struct Question { const char* q; const char* a; const char* b; int correct; //0=A 1=B
    const char* whyA; const char* whyB; const char* steps; };
inline const std::vector<Question>& questionsFor(int section){ // 0..4
    static const std::vector<Question> all[5] = {
     {{"When does Analog sit in the chain?","First, before Dynamics","Last, after Reverb",0,
       "Right. Saturation first gives Dynamics peaks it can control.",
       "After Reverb it would distort the tail and re-peak the vocal.",
       "1. Drive adds harmonics. 2. Harmonics raise peaks. 3. Comp after it catches them."},
      {"Drive is up but level jumps. Why?","Saturation adds energy","The meter is broken",0,
       "Right. That is why Drive is gain-compensated here.",
       "Meters read real level. Saturation really does add energy.",
       "1. Compare at matched loudness. 2. Louder always sounds 'better'. 3. Judge tone, not volume."}},
     {{"What does GUTTA COMP do?","Controls peaks","Adds echo",0,
       "Right. It turns loud peaks down so the vocal sits steady.",
       "Echo is Delay's job. Comp controls level.",
       "1. Detector hears level. 2. Over threshold = gain down. 3. Makeup evens output."},
      {"Gate chopping word endings?","Amount too high","EQ mode wrong",0,
       "Right. Lower Gate amount so quiet tails stay open.",
       "EQ shapes tone. Chopping is the gate closing early.",
       "1. Watch GR in gaps. 2. Lower amount. 3. Tails should breathe."}},
     {{"Which mode leaves the whole voice?","HOLD","SHARP",0,
       "Right. HOLD is flat at zero, widest shelves.",
       "SHARP adds presence edge. HOLD holds the whole voice.",
       "1. Start HOLD. 2. Low/High for broad moves. 3. Other modes to focus."},
      {"Air knob at 0 means?","Air off, nothing added","Treble cut fully",0,
       "Right. Air only adds above ~12 kHz.",
       "Air never cuts. High knob does the cutting.",
       "1. Air up slow. 2. Listen for sheen. 3. Back off if rasp turns harsh."}},
     {{"How set delay time?","Match the tempo","Random",0,
       "Right. 1/4, 1/8, Dotted lock echoes to the beat.",
       "Random echoes fight the groove.",
       "1. Host BPM sets ms. 2. 1/4 = space. 3. Dotted = bounce."},
      {"Ducking does what?","Pulls delay+reverb down under vocal","Mutes the vocal",0,
       "Right. Tails bloom back in the gaps.",
       "Vocal stays. Only the returns duck.",
       "1. Phrase plays, returns dip. 2. Gap hits, tails rise. 3. Words stay clear."}},
     {{"Room or Hall for a tight vocal?","Room","Hall",0,
       "Right. Room is tight and close.",
       "Hall is big and final, tail lasts longer.",
       "1. Room = close. 2. Hall = big. 3. Plate = sheen."},
      {"Predelay keeps vocal how?","Upfront, tail behind","Buried in tail",0,
       "Right. Gap before tail keeps consonants clear.",
       "No predelay smears words into the tail.",
       "1. Tail waits. 2. Word lands dry first. 3. Space blooms after."}},
    };
    return all[std::min(4,std::max(0,section))];
}
enum class TeachState { Cover, Question, Answered, Reason };
struct TeachBox {
    int section=0, qIndex=0, picked=-1; TeachState state=TeachState::Cover;
    const Question& q() const { auto&v=questionsFor(section); return v[qIndex%(int)v.size()]; }
    void tap(){ // cover->question, answered->reason, reason->next cover
        if(state==TeachState::Cover){state=TeachState::Question;picked=-1;}
        else if(state==TeachState::Answered) state=TeachState::Reason;
        else if(state==TeachState::Reason){state=TeachState::Cover;qIndex++;}
    }
    bool pick(int ab){ if(state!=TeachState::Question)return false; picked=ab; state=TeachState::Answered; return ab==q().correct; }
    bool pickedCorrect() const { return picked==q().correct; }
};

// ---------- LEARN: measured, deterministic, shows its numbers ----------
struct LearnAnalyzer {
    double sr=48000; Biquad essBP; double sumSq=0, essSq=0; long n=0;
    float peak=0; std::array<long,121> hist{}; // 1 dB bins -120..0
    void prepare(double s){sr=s;essBP.bandpass(s,6500,0.8);sumSq=essSq=0;n=0;peak=0;hist={};}
    void feed(const float* x,int count){ for(int i=0;i<count;i++){ float v=x[i];
        sumSq+=(double)v*v; float e=essBP.process(v); essSq+=(double)e*e; n++;
        peak=std::max(peak,std::abs(v));
        int bin=clampf(lin2db(std::abs(v))+120,0,120); hist[(int)bin]++; } }
    struct Proposal { float peakDb,rmsDb,crestDb,noiseDb,essRatioDb;
        float inTrim,gateAmt,deessAmt,compAmt; std::string report; };
    Proposal propose() const {
        Proposal r; r.peakDb=lin2db(peak);
        double rms=n?std::sqrt(sumSq/n):0; r.rmsDb=lin2db((float)rms);
        r.crestDb=r.peakDb-r.rmsDb;
        long need=n/10,acc=0; int bin=0; for(int i=0;i<121;i++){acc+=hist[i]; if(acc>=need){bin=i;break;}}
        r.noiseDb=(float)bin-120.0f;
        r.essRatioDb=10.0f*std::log10((float)std::max(1e-12,essSq/std::max(1e-12,sumSq)));
        r.inTrim=clampf(-10.0f-r.peakDb,-12,12);               // peaks toward -10 dBFS
        r.gateAmt=clampf((r.noiseDb+60.0f)/0.4f,0,100);        // threshold at measured floor
        r.deessAmt=clampf((r.essRatioDb+18.0f)*4.0f,0,100);    // more ess energy = more amount
        r.compAmt=clampf((r.crestDb-8.0f)*0.7f,0,10);          // more crest = more comp
        char buf[512]; std::snprintf(buf,sizeof buf,
          "Measured: peak %.1f dBFS, RMS %.1f, crest %.1f dB, floor %.0f dBFS, ess ratio %.1f dB. "
          "Proposed: IN trim %+.1f dB, Gate %.0f%%, De-esser %.0f%%, GUTTA COMP %.1f. Nothing moves until you apply.",
          r.peakDb,r.rmsDb,r.crestDb,r.noiseDb,r.essRatioDb,r.inTrim,r.gateAmt,r.deessAmt,r.compAmt);
        r.report=buf; return r; }
};

} // namespace gutta
