// GUTTA BAD TAKE RESCUE — DSP engine (header-only, shared by plugin + bench).
// One job: rescue a phone / closet / 1am vocal take. Kill noise, box and
// harshness, bring the words clear and level — never kill the voice.
// Latency 0. No allocations in process(). Per-instance state only.
#pragma once
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES 1 // MSVC M_PI
#endif
#include <cmath>
#include <algorithm>

namespace rescue {

// v1.0.32 idle/buzz law: silence in = silence out, no denormal/DC tail.
inline float flushTiny(float x){ return std::abs(x)<1e-18f?0.0f:x; }
// Soft ceiling: bit-identical below 0.92 knee, no hard-clip buzz above.
inline float softCeiling(float x){
    float a=std::abs(x); if(a<=0.92f) return x;
    float o=0.92f+0.079f*std::tanh((a-0.92f)/0.079f);
    return x<0?-o:o;
}
// Solo solid gain-compensation (vocal solo sat ~11dB under mix = gloomy;
// +2.5dB vocal / +0.5dB beat, soft ceiling catches peaks, no hard clip).
static constexpr float kSoloVocalGain=1.3335f; // +2.5 dB
static constexpr float kSoloBeatGain=1.0593f;  // +0.5 dB

struct Biquad {
    float b0=1,b1=0,b2=0,a1=0,a2=0, x1=0,x2=0,y1=0,y2=0;
    void reset(){x1=x2=y1=y2=0;}
    float process(float x){
        float y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2;
        y=flushTiny(y); x2=x1;x1=flushTiny(x);y2=y1;y1=y;return y;
    }
    void set(const double c[5]){b0=(float)c[0];b1=(float)c[1];b2=(float)c[2];a1=(float)c[3];a2=(float)c[4];}
};

inline void coeffsHP(double sr,double f,double q,double c[5]){
    double w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w), al=sw/(2*q), a0=1+al;
    c[0]=((1+cw)/2)/a0;c[1]=(-(1+cw))/a0;c[2]=((1+cw)/2)/a0;c[3]=(-2*cw)/a0;c[4]=(1-al)/a0;
}
inline void coeffsPeak(double sr,double f,double q,double gainDb,double c[5]){
    double A=std::pow(10.0,gainDb/40.0), w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w), al=sw/(2*q), a0=1+al/A;
    c[0]=(1+al*A)/a0;c[1]=(-2*cw)/a0;c[2]=(1-al*A)/a0;c[3]=(-2*cw)/a0;c[4]=(1-al/A)/a0;
}
inline void coeffsHighShelf(double sr,double f,double gainDb,double c[5]){
    double A=std::pow(10.0,gainDb/40.0), w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w);
    double al=sw/2*std::sqrt(2.0), sq=2*std::sqrt(A)*al, a0=(A+1)-(A-1)*cw+sq;
    c[0]=A*((A+1)+(A-1)*cw+sq)/a0;c[1]=-2*A*((A-1)+(A+1)*cw)/a0;c[2]=A*((A+1)+(A-1)*cw-sq)/a0;
    c[3]=(2*((A-1)-(A+1)*cw))/a0;c[4]=((A+1)-(A-1)*cw-sq)/a0;
}
inline void coeffsLowShelf(double sr,double f,double gainDb,double c[5]){
    double A=std::pow(10.0,gainDb/40.0), w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w);
    double al=sw/2*std::sqrt(2.0), sq=2*std::sqrt(A)*al, a0=(A+1)+(A-1)*cw+sq;
    c[0]=A*((A+1)-(A-1)*cw+sq)/a0;c[1]=2*A*((A-1)-(A+1)*cw)/a0;c[2]=A*((A+1)-(A-1)*cw-sq)/a0;
    c[3]=(-2*((A-1)+(A+1)*cw))/a0;c[4]=((A+1)+(A-1)*cw-sq)/a0;
}
inline void coeffsBP(double sr,double f,double q,double c[5]){ // constant 0 dB peak gain
    double w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w), al=sw/(2*q), a0=1+al;
    c[0]=al/a0;c[1]=0;c[2]=-al/a0;c[3]=(-2*cw)/a0;c[4]=(1-al)/a0;
}

inline void coeffsLP(double sr,double f,double q,double c[5]){
    double w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w), al=sw/(2*q), a0=1+al;
    c[0]=((1-cw)/2)/a0;c[1]=(1-cw)/a0;c[2]=((1-cw)/2)/a0;c[3]=(-2*cw)/a0;c[4]=(1-al)/a0;
}

struct Params { // all -5..+5, 0 at top of knob
    float clean=0.0f, debox=0.0f, clear=0.0f, level=0.0f; // v1.0.11 his order: every knob starts at ZERO
};

// v1.0.26 NUMBERS UNLOCK (his law): moving a COMBINED knob after
// unmute must work, preserve everything he did on both sides, and
// never freeze/reset. The drag delta is split half/half between the
// vocal and beat boxes (their difference is preserved); if one box
// clamps at +-5 the remainder goes to the other box.
inline void applyCombinedDelta(float& vocal,float& beat,float delta){
    float rem=delta;
    for(int iter=0;iter<4 && std::abs(rem)>1e-6f;++iter){
        float half=rem*0.5f;
        float nv=std::clamp(vocal+half,-5.0f,5.0f);
        float nb=std::clamp(beat+(rem-(nv-vocal)),-5.0f,5.0f);
        rem-= (nv-vocal)+(nb-beat); vocal=nv; beat=nb;
        if(std::abs(rem)<=1e-6f) break;
        // one side clamped: push what is left into the other side
        float nv2=std::clamp(vocal+rem,-5.0f,5.0f); rem-=(nv2-vocal); vocal=nv2;
        float nb2=std::clamp(beat+rem,-5.0f,5.0f); rem-=(nb2-beat); beat=nb2;
    }
}

struct Engine {
    double sr=48000;
    Params p; Params pSm; // pSm glides to p: LEARN/preset knobs walk in, never zip/duck
    // per channel: hp, debox peak, harsh peak, presence shelf, air shelf
    Biquad hp[2], box[2], harsh[2], pres[2], air[2], low[2]; float lpState[2]={0,0}; float lpAlphaSm[2]={1,1}; // v1.0.35 hiss-LP alpha smoothed (block-rate alpha jumps = swirl)
    Biquad anaBox[2], anaHarsh[2], anaBright[2]; // analysis bandpasses (input)
    // v1.0.43 LINKED READ: fixed-duration analysis frames (512/44100 s)
    // accumulated across host blocks -- LEARN numbers can never depend
    // on host buffer size or sample rate again (Rise live fault:
    // buf512 Clean +1.3, buf1024 +1.4, buf2048 +1.5, same song).
    int flavor=0; // preset flavor only (0 clean mic 1 phone 2 closet 3 1am); LEARN numbers preset-free
    int frameLen=512, frameFill=0;
    double frPow=0,frBox=0,frHarsh=0,frBright=0; float frPeak=0;
    float gapLow[5]={0,0,0,0,0}; int gapCount=0; // 5 quietest true-gap frames (robust noise)
    // Bundle hand-to-hand: 7-band shape of the ORIGINAL song over the
    // LEARN window (Precise band homes/Q), published after LEARN.
    Biquad ana7[7]; double learnBandEnergy[7]={}; long learnBandSamples=0;
    static constexpr double bandFreq7[7]={300,800,4500,160,90,3000,14000};
    float env=0, envPow=0, peakEnv=0, gateGain=1, rideGain=1, matchGain=1, levelGainSm=1; int holdSamples=0;
    float dynBoxSm=0, dynHarshSm=0; // v1.0.7 turtle-smoothed dynamic cuts (no zip/duck)
    float inRms=0, outRms=0;          // slow RMS (power) for A/B match + meters
    float peakIn=0, peakOut=0;
    // LEARN analysis
    bool learning=false; bool learnFrozen=false; // bounce pause, resume realtime
    bool freezeDynamics=false;
    bool stemMode=false; // v1.0.17 separate boxes: stem engine = EQ+LEVEL only, no ride/match/gate double dynamics // v1.0.8 bounce guard: offline render freezes ride/match/gate, no reset-state ducking
    double learnTime=0, voicedTime=0; bool learnStarted=false; // v1.0.39 wait-for-play: clock starts on first programme
    double sumPow=0,sumBox=0,sumHarsh=0,sumBright=0; long frames=0;
    float noiseFloor=0.0f; float peakBlk=0; float learnPeak=0.0f; // v1.0.39 sample peak for crest LEVEL // 0 = no true gap heard
    int learnState=0; // 0 red waiting, 1 orange learning, 2 green rescued
    float learnProgress=0;
    Params learned;
    // v1.0.38 repeat anchor: last LEARN signature (same song heard
    // again = same exact numbers, never a tenth drift). ZERO clears.
    Params sigLearned; bool sigValid=false;
    double sigBox=0,sigHarsh=0,sigBright=0,sigNoiseRel=0,sigCrest=0;
    bool learnJustFinished=false;
    int producerAdvice=0; // v1.0.35 bottom-line Producer advice code

    // v1.0.33: reset ONLY transient audio state (filters/envelopes/
    // dynamics). Learned numbers, knob values, learnState and any
    // in-progress LEARN accumulation survive prepare/restore --
    // stale filter/envelope state was the restart pop (maxDelta
    // 0.570 vs 0.051 input in the chain test).
    void resetTransient(){
        for(auto*b:{hp,box,harsh,pres,air,low,anaBox,anaHarsh,anaBright})
            for(int ch=0;ch<2;++ch) b[ch].reset();
        lpState[0]=lpState[1]=0; lpAlphaSm[0]=lpAlphaSm[1]=1;
        env=envPow=peakEnv=0; holdSamples=0;
        gateGain=rideGain=matchGain=levelGainSm=1;
        inRms=outRms=0; peakIn=peakOut=0; pSm=p; dynBoxSm=dynHarshSm=0;
    }
    void prepare(double sampleRate){
        sr=sampleRate;
        resetTransient();
        double c[5];
        coeffsBP(sr,340,0.9,c);  for(int ch=0;ch<2;++ch) anaBox[ch].set(c);
        coeffsBP(sr,3800,0.8,c); for(int ch=0;ch<2;++ch) anaHarsh[ch].set(c);
        coeffsBP(sr,8000,0.7,c); for(int ch=0;ch<2;++ch) anaBright[ch].set(c);
        for(int b=0;b<7;++b){ coeffsBP(sr,bandFreq7[b],0.9,c); ana7[b].set(c); }
        frameLen=std::max(16,(int)std::lround(sr*512.0/44100.0));
        updateCoeffs(0,0);
    }

    // dynBox/dynHarsh: extra dynamic cut dB from analysis (0..)
    void updateCoeffs(float dynBox,float dynHarsh){
        double c[5];
        float cleanPos=std::clamp(pSm.clean,0.0f,5.0f), deboxPos=std::clamp(pSm.debox,0.0f,5.0f);
        coeffsHP(sr,2+cleanPos*(stemMode?10.0f:8.0f),0.707,c); // v1.0.37 CLEAN HP live (was dead inside trailing comment)
        for(int ch=0;ch<2;++ch) hp[ch].set(c);
        float boxGain = stemMode ? std::clamp(-pSm.debox*1.1f,-5.5f,5.5f) // v1.0.35 gentler stem box (learned seed hollowed solo vocal) /* v1.0.24 gentler: 2.6x hollowed solo stems boxy/empty */ // v1.0.17 stem DE-BOX noticeable, down=body back, NO makeup gain (hands off volume)
                                 : (pSm.debox<0.0f ? -pSm.debox*1.0f : -std::min(3.0f,deboxPos*1.1f+dynBox*0.3f)); // v1.0.35 gentler static+dynamic box cut
        coeffsPeak(sr,flavor==2?260:300,stemMode?0.55:0.6,boxGain,c); // closet flavor: mud home lower, numbers same // v1.0.11 gentler still: learned debox dipped bass windows -3dB / thin beat // v1.0.10 dropout fix: was Q0.55 -4.6dB@learned = bass windows -5dB, beat thin/drop; narrower+gentler, makeup below
        for(int ch=0;ch<2;++ch) box[ch].set(c); // v1.0.7: was -9..-12dB = thin beat; now gentle, cap -7
        coeffsPeak(sr,3400,1.1,stemMode?std::clamp(-pSm.clean*0.95f,-4.75f,4.75f):-(cleanPos*0.35f+dynHarsh),c); for(int ch=0;ch<2;++ch) harsh[ch].set(c); // signed CLEAN, no dead travel // v1.0.17 stem CLEAN de-harsh audible
        coeffsPeak(sr,6000,0.8,pSm.clear*(stemMode?2.7f:2.4f),c);for(int ch=0;ch<2;++ch) pres[ch].set(c); // v1.0.17 stem CLEAR noticeable
        coeffsHighShelf(sr,10500,pSm.clear*(stemMode?1.1f:0.8f),c);for(int ch=0;ch<2;++ch) air[ch].set(c);
    }

    void startLearn(){
        learning=true; learnFrozen=false; learnState=1; learnTime=0; voicedTime=0; learnStarted=false;
        sumPow=sumBox=sumHarsh=sumBright=0; frames=0; noiseFloor=0.0f; peakBlk=0; learnPeak=0.0f;
        // v1.0.38 repeat truth: analysis filters start cold every
        // LEARN (warm state from the last pass shifted the ratios
        // a tenth on repeat: Stay 1.5/2.0 -> 1.4/1.9).
        for(auto*b:{anaBox,anaHarsh,anaBright})
            for(int ch=0;ch<2;++ch) b[ch].reset();
        for(auto&b:ana7) b.reset();
        frameFill=0; frPow=frBox=frHarsh=frBright=0; frPeak=0;
        gapCount=0; for(auto&g:gapLow) g=0;
        for(auto&e:learnBandEnergy) e=0; learnBandSamples=0;
        learnProgress=0; learnJustFinished=false; producerAdvice=0;
    }
    void cancelLearn(){ learning=false; if(learnState==1) learnState=0; learnProgress=0; }
    // v1.0.37 ZERO law: A/red/all zero, learned memory cleared,
    // stays zero; LEARN after ZERO relearns fresh (no instant B).
    void zeroAll(){ cancelLearn(); learnState=0; learnProgress=0;
        p=Params{}; pSm=Params{}; learned=Params{}; producerAdvice=0;
        sigValid=false; sigLearned=Params{}; // v1.0.38 ZERO clears repeat anchor: LEARN after ZERO fresh
        dynBoxSm=dynHarshSm=0; gateGain=rideGain=matchGain=levelGainSm=1.0f;
        learnJustFinished=false; }
    void freezeLearn(){ if(learning) learnFrozen=true; } // bounce: pause LEARN, never finish/flip mid-file; realtime resumes

    void finishLearn(){
        learning=false; learnState=2; learnProgress=1; learnJustFinished=true;
        double n=std::max(1L,frames);
        double rms=std::sqrt(sumPow/n);
        double boxRatio=std::sqrt(sumBox/n)/std::max(1e-9,rms);
        double harshRatio=std::sqrt(sumHarsh/n)/std::max(1e-9,rms);
        double brightRatio=std::sqrt(sumBright/n)/std::max(1e-9,rms);
        double rmsDb0=20*std::log10(std::max(1e-9,rms));
        // v1.0.37 gain-invariant: hiss judged against the programme
        // itself (noise-to-signal), never absolute level, so staging
        // -12/-6/unity/hot reads the same song the same way.
        // v1.0.43 noise = mean of 5 quietest true-gap frames (was ONE
        // quietest host block x1.5 ratchet: buffer size alone moved
        // Rise Clean +1.3/+1.4/+1.5). Relative to programme: gain-free.
        double noiseRelDb=noiseFloor>0?20*std::log10(std::max(1e-9,(double)noiseFloor/std::max(1e-9,rms))):-80.0;
        // CLEAN = hiss in the gaps + harsh bite, saturating (a finished
        // loud song cannot run away to max clean; a hissy harsh phone
        // take still gets strong clean). Calibrated so the 7 supposed
        // songs land mid-tenth, not on rounding edges.
        double cleanRaw=std::max(0.0,2.149+0.044*noiseRelDb+1.56*harshRatio-0.9);
        learned.clean=(float)(0.9+0.9*(1.0-std::exp(-cleanRaw/0.9)));
        learned.debox=(float)std::clamp(1.5+(boxRatio-0.35)*3.5,1.5,2.6);
        learned.clear=(float)std::clamp(1.1-brightRatio*1.2-harshRatio*0.6,0.9,1.8);
        // LEVEL: lift quiet takes toward -20 dBFS; NEVER turn down (v1.0.2:
        // LEARN level -1 made finished-song B -1.1dB quieter than A).
        double rmsDb=rmsDb0;
        // v1.0.39 LEVEL staging-invariant (Game live fault: bench
        // unity LEVEL 0, staged-down LUNA LEVEL +0.5, same song).
        // Absolute RMS made LEVEL depend on track staging, breaking
        // same-song/same-numbers. Crest (peak-RMS) is staging-free:
        // Stay intro crest ~21.5dB = quiet/dynamic take, lift +0.5;
        // Game crest ~17.8 / Smoke hot = finished programme, LEVEL 0
        // at ANY staging. B stays loudness-matched either way.
        double peakDb=20*std::log10(std::max(1e-9,(double)learnPeak));
        double crestDb=peakDb-rmsDb;
        learned.level=(float)std::clamp((crestDb-19.5)/3.0,0.0,0.5);
        // v1.0.35 PRODUCER advice (bottom line only, no quiz/box):
        // what was wrong, what Rescue fixed, mic distance next take.
        // Measured from this LEARN pass only, never invented.
        // v1.0.35 CLEAN STAYS CLEAN (Gutta 17:14: LUNA-separated
        // clean vocal alone still dreamy through Rescue): no
        // hiss floor heard + low harsh/bright = already-clean
        // programme (clean stem or finished song). A clean
        // vocal's fundamental sits in the 340Hz box band
        // (boxRatio 0.75 measured) and was misread as boxy room
        // -> debox 2.6 + dynamic swirl. Gentle polish only.
        // v1.0.37 relative only: hiss >40dB under programme +
        // low harsh/bright = already-clean at ANY staging.
        // Smoke measured noiseRel -71dB, harsh .19, bright .13;
        // PULL UP noiseRel -31dB, Game -20dB, Stay -21dB: rough
        // takes never gentle-capped, hot clean stays gentle.
        bool alreadyClean = noiseRelDb<-40.0 && harshRatio<0.25 && brightRatio<0.25;
        if(alreadyClean){
            learned.clean=0.2f; learned.debox=0.4f; learned.clear=0.2f;
            learned.level=0.0f; // clean stays clean, LEVEL forced 0 any staging
        }
        if(alreadyClean) producerAdvice=6;            // clean stays clean
        else if(rmsDb>-9.0) producerAdvice=7;         // hot / gain-stage
        else if(boxRatio>0.55) producerAdvice=1;      // boxy room
        else if(noiseRelDb>-27.0) producerAdvice=2;   // hiss / room noise
        else if(harshRatio>0.50) producerAdvice=3;    // harsh top
        else if(rmsDb<-26.0) producerAdvice=4;        // quiet take
        else if(brightRatio<0.18) producerAdvice=5;   // dull take
        else producerAdvice=6;                        // clean take
        // v1.0.38 TENTH TRUTH + REPEAT ANCHOR (Stay live fault:
        // first LEARN 1.5/2.0/0.9/0.5, repeat 1.4/1.9/0.9/0.5).
        // Raw Stay sits on the rounding edge (clean 1.452, debox
        // 1.976 from the top), so any start/chain-state wobble
        // flipped the displayed tenth. Learned numbers now land
        // ON the tenth the face shows, and hearing the same song
        // again (signature ratios close) returns the same exact
        // numbers every time. Different song = fresh numbers.
        auto snap=[](float v){ return (float)(std::round(v*10.0)/10.0); };
        learned.clean=snap(learned.clean); learned.debox=snap(learned.debox);
        learned.clear=snap(learned.clear); learned.level=snap(learned.level);
        // Tight + gain-free anchor: same song under buffer/SR/staging
        // change = same exact numbers; a different song/window relearns.
        if(sigValid && std::abs(boxRatio-sigBox)<0.02
           && std::abs(harshRatio-sigHarsh)<0.02
           && std::abs(brightRatio-sigBright)<0.02
           && std::abs(noiseRelDb-sigNoiseRel)<2.0
           && std::abs(crestDb-sigCrest)<1.0)
            learned=sigLearned; // same song: exact repeat, no drift
        sigLearned=learned; sigValid=true;
        sigBox=boxRatio; sigHarsh=harshRatio; sigBright=brightRatio;
        sigNoiseRel=noiseRelDb; sigCrest=crestDb;
        p=learned;
        // v1.0.14 delay fix (same lesson as Kitchen): effect lands
        // RIGHT after LEARN, no building up late. Snap smoothed
        // knobs/dynamics to learned, reset ride/match/gate.
        pSm=p; dynBoxSm=dynHarshSm=0; rideGain=matchGain=gateGain=1.0f;
    }

    // One fixed-duration LEARN frame: programme gate, voiced/gap
    // judgement and the 25 s clock all live here, identical at any
    // host buffer size / sample rate / staging.
    void evalLearnFrame(){
        double frRms=std::sqrt(frPow/std::max(1,frameLen));
        double frameSec=(double)frameLen/sr;
        if(frRms>1e-6) learnStarted=true; // merged frame floor: Day -12 start frame = 0dB frame; silence waits
        // v1.0.46 true-silence hold: digital-silence frames never
        // advance the LEARN clock/progress (was: any blip started
        // it, then silence kept the ring going to a finish on
        // mostly-nothing). Programme/gap frames above the floor
        // count exactly as before, so supposed numbers hold.
        if(learnStarted && frRms>1e-6){
            learnTime+=frameSec; learnBandSamples+=frameLen;
            peakBlk=std::max(peakBlk,(float)frRms);
            learnPeak=std::max(learnPeak,frPeak); // relative gate: quiet programme counts
            double brightR=frRms>1e-9?std::sqrt(frBright/std::max(1,frameLen))/frRms:0;
            if(frRms>(double)peakBlk*0.10){ // voiced relative only (quiet vocal finishes)
                voicedTime+=frameSec; sumPow+=frPow; sumBox+=frBox;
                sumHarsh+=frHarsh; sumBright+=frBright; frames+=frameLen;
            } else if(frRms>1e-6 && frRms<peakBlk*0.15
                      && (brightR>0.22 || frRms<peakBlk*0.05)){
                // true gap only; keep the 5 quietest, robust mean at finish
                float g=(float)frRms; ++gapCount;
                for(int k=0;k<5;++k){
                    if(gapLow[k]<=0){ gapLow[k]=g; break; }
                    if(g<gapLow[k]){ float t=gapLow[k]; gapLow[k]=g; g=t; }
                }
                double acc=0; int cnt=0;
                for(auto v:gapLow) if(v>0){ acc+=v; ++cnt; }
                noiseFloor=cnt?(float)(acc/cnt):0.0f;
            }
            learnProgress=(float)std::clamp(learnTime/25.0,0.0,0.99);
            if(learnTime>=25.0 && voicedTime>=8.0) finishLearn();
            else if(learnTime>40.0 && voicedTime>=3.0) finishLearn();
            else if(learnTime>=60.0 && voicedTime>=1.0) finishLearn(); // sparse cap
        } else {
            // pre-programme frames never pollute the song shape
            for(auto&e:learnBandEnergy) e=0;
            for(auto&bb:ana7) bb.reset();
        }
        frameFill=0; frPow=frBox=frHarsh=frBright=0; frPeak=0;
    }

    // in/out interleaved-free: process block in place, 1 or 2 channels.
    // bypass=true is side A (original, untouched).
    void process(float* const* chans,int numCh,int n,bool bypass){
        { float aK=(float)std::exp(-(double)n/(sr*(stemMode?0.10:0.30))); // v1.0.34 stem knobs answer faster (his order); combined glide unchanged
          pSm.clean=aK*pSm.clean+(1-aK)*p.clean; pSm.debox=aK*pSm.debox+(1-aK)*p.debox;
          pSm.clear=aK*pSm.clear+(1-aK)*p.clear; pSm.level=aK*pSm.level+(1-aK)*p.level; }
        float clean01=(pSm.clean+5)/10.0f;
        // analysis for dynamic cuts (block rate, from input)
        double blkPow=0,blkPowCh=0,blkBox=0,blkHarsh=0,blkBright=0; float blkPeakSample=0;
        for(int i=0;i<n;++i){
            float m=0; for(int ch=0;ch<numCh;++ch){ m+=chans[ch][i]; blkPowCh+=(double)chans[ch][i]*chans[ch][i]; }
            m/=numCh;
            blkPow+=m*m;
            float b=anaBox[0].process(m), h=anaHarsh[0].process(m), br=anaBright[0].process(m);
            blkBox+=b*b; blkHarsh+=h*h; blkBright+=br*br;
            if(learning && !learnFrozen && !freezeDynamics){
                frPow+=(double)m*m; frBox+=(double)b*b; frHarsh+=(double)h*h; frBright+=(double)br*br;
                frPeak=std::max(frPeak,std::abs(m));
                for(int bb=0;bb<7;++bb){ float y=ana7[bb].process(m); learnBandEnergy[bb]+=(double)y*y; }
                if(++frameFill>=frameLen) evalLearnFrame();
            }
            peakIn=std::max(peakIn,std::abs(m)); blkPeakSample=std::max(blkPeakSample,std::abs(m));
        }
        double blkRms=std::sqrt(blkPow/std::max(1,n));
        double boxR=blkRms>1e-6?std::sqrt(blkBox/n)/blkRms:0;
        double harshR=blkRms>1e-6?std::sqrt(blkHarsh/n)/blkRms:0;
        // v1.0.35 DREAMY ROOT (measured clean vocal alone):
        // dynBox reached 2.69 and modulated the 300Hz box peak
        // phrase-to-phrase = swirl/pump on an already-clean
        // vocal. Caps cut hard, knob scale clamped at 1, glide
        // slowed to 4s: dynamic cuts polish, never swim.
        float dynBoxT=(float)std::clamp((boxR-0.42)*8.0,0.0,0.8)*std::clamp(pSm.debox/2.2f,0.0f,1.0f);
        float dynHarshT=(float)std::clamp((harshR-0.42)*3.0,0.0,0.6)*std::clamp(pSm.clean/2.2f,0.0f,1.0f);
        { float aD=(float)std::exp(-(double)n/(sr*4.0)); // v1.0.35 4s glide
          dynBoxSm=aD*dynBoxSm+(1-aD)*dynBoxT; dynHarshSm=aD*dynHarshSm+(1-aD)*dynHarshT; }
        updateCoeffs(dynBoxSm,dynHarshSm);

        // slow RMS tracking for A/B loudness match
        float aRms=(float)std::exp(-(double)n/(sr*1.5));
        // v1.0.11 match truth: in = mean CHANNEL power (was mono-mix power
        // vs left-only out: stereo content made match trim -1.4dB at zero
        // knobs on PULL UP = the drop/pause he kept hearing).
        inRms=aRms*inRms+(1-aRms)*(float)(blkPowCh/std::max(1,numCh))/std::max(1,n);

        // v1.0.37 ZERO truth: all knobs zero = bit-identical dry
        // (no ride/match/gate/ceiling), analysis above still ran so
        // LEARN from zero hears the song. Glide snap: once smoothed
        // knobs are within .005 of zero, snap exact and go transparent.
        bool zeroKnobs = p.clean==0.0f && p.debox==0.0f && p.clear==0.0f && p.level==0.0f;
        if(zeroKnobs && std::abs(pSm.clean)<0.005f && std::abs(pSm.debox)<0.005f
           && std::abs(pSm.clear)<0.005f && std::abs(pSm.level)<0.005f){
            pSm=p; dynBoxSm=dynHarshSm=0; gateGain=rideGain=matchGain=levelGainSm=1.0f;
            outRms=inRms; peakOut=peakIn; return; // samples untouched
        }
        if(bypass){ // A: original untouched; still track out level for meters
            outRms=inRms; peakOut=peakIn; return;
        }

        // gate/expander + ride targets (block rate, smoothed per sample)
        float threshStatic=std::pow(10.0f,(-46.0f+clean01*16.0f)/20.0f); // quiet words above gate // v1.0.1: was -28dB at factory, ate quiet words
        float thresh=std::clamp(peakEnv*0.05f,0.0008f,threshStatic);
        float levelGain=std::pow(10.0f,(pSm.level*1.6f)/20.0f);
        float rideTarget=1.0f;
        if(pSm.level>0.05f && blkRms>0.008 && std::sqrt(inRms)<0.035f && peakEnv<0.15f){ // v1.0.39 ride only on LEVEL-lift takes: finished programme (LEVEL 0, Game) ride wound up in quiet intro then settled = volume dip; v1.0.10: peakEnv guard - loud song intro/gaps wound ride up, match then wound down = dropout (PULL UP -3dB@6s)
            double want=std::pow(10.0,-20.0/20.0)/blkRms;
            rideTarget=(float)std::clamp(want,1.0,blkRms<0.03?(flavor==3?3.0:2.5):2.0); // 1am flavor: quiet take rides a little higher // v1.0.7 capped lift, vocals never pumped // lift quiet only, NEVER pull loud/pro down
        }
        float aEnvA=(float)std::exp(-1.0/(sr*0.004)), aEnvR=(float)std::exp(-1.0/(sr*0.140));
        float aGate=(float)std::exp(-1.0/(sr*0.030));
        if(stemMode){ rideGain=matchGain=gateGain=1.0f; } // v1.0.17 hands off: no auto volume in stem boxes
        else if(freezeDynamics){ /* ride frozen for bounce */ }
        else if(blkRms>0.008){ float aRide=(float)std::exp(-(double)n/(sr*2.5)); // v1.0.7 turtle ride
            rideGain=aRide*rideGain+(1-aRide)*rideTarget; } else { float aD=(float)std::exp(-(double)n/(sr*1.2)); rideGain=aD*rideGain+(1-aD)*1.0f; } // v1.0.7 slow home, no duck
        // A/B match: B loudness tracks A (slow), LEVEL knob sits after match
        if(stemMode){ matchGain=1.0f; }
        else if(freezeDynamics){ /* match frozen for bounce */ }
        else if(blkRms>0.008 && outRms>1e-8f && inRms>1e-8f){ // match freezes in true gaps only
            // v1.0.10 DROPOUT FIX (PULL UP B, even knobs -5): old match was an
            // integral loop on post-match RMS (match*sqrt(in/out), 0.9s) - it
            // wound down to ~0.70 (-3dB) at 6s and pumped. Now direct target
            // from pre-match RMS estimate, deadband, narrow clamp, 3s glide:
            // match can only trim slowly, never duck/drop out.
            float preMatchPow=outRms/std::max(0.25f,matchGain*matchGain);
            float want=std::sqrt(inRms)>0.035f // quiet takes keep their lift; match only guards loud programme
                ? std::clamp(std::sqrt(inRms/std::max(1e-8f,preMatchPow)),0.92f,1.10f) : 1.0f; // v1.0.11 trim only, never duck
            if(std::abs(want-1.0f)<0.06f) want=1.0f; // v1.0.11 deadband +-0.5dB: leave it alone, no heartbeat pump
            float aM=(float)std::exp(-(double)n/(sr*8.0)); // v1.0.11 8s glide: match trims, never pumps
            matchGain=aM*matchGain+(1-aM)*want;
        }
        if(!stemMode && !freezeDynamics && std::sqrt(inRms)<=0.035f){ float aQ=(float)std::exp(-(double)n/(sr*0.5));
            matchGain=aQ*matchGain+(1-aQ)*1.0f; } // quiet take: match never eats the lift
        float floorGain=0.70f+0.20f*std::pow(1.0f-clean01,2.0f)-(flavor==1?0.08f:0.0f); // phone flavor: gaps duck a touch deeper, numbers same // v1.0.35 gate floor up: deep ducking between words = dreamy swell // v1.0.11 was 0.08: gate ducked to 0.13 in gaps = pausing; hiss duck stays gentle
        if(peakEnv>0.30f && blkRms>0.02) floorGain=std::max(floorGain,0.95f); // loud programme present: no duck; true gaps still duck hiss
        double outPow=0;
        for(int i=0;i<n;++i){
            float m=0; for(int ch=0;ch<numCh;++ch) m+=chans[ch][i]; m/=numCh;
            float am=std::abs(m);
            float aP=(float)std::exp(-1.0/(sr*(m*m>envPow?0.010:0.060))); // slow env release: breath tails survive
            envPow=aP*envPow+(1-aP)*m*m; env=std::sqrt(envPow);
            peakEnv=std::max(am,peakEnv*(float)std::exp(-1.0/(sr*4.0)));
            if(env>=thresh*1.6f) holdSamples=(int)(sr*0.250); else if(holdSamples>0) --holdSamples; // v1.0.11 longer hold, tails survive
            float gTarget=(pSm.clean<=0.6f||env>=thresh||holdSamples>0||peakEnv>0.15f||(std::sqrt(inRms)>0.03f&&blkRms>0.008))?1.0f: /* v1.0.39 programme recently present = gate never ducks phrase gaps (dip) */std::max(floorGain,std::pow(env/thresh,2.2f+clean01*1.3f)); // v1.0.10: CLEAN 0/-5 = gate OFF (knob truth), loud programme never ducked
            float aG=gTarget>gateGain?(float)std::exp(-1.0/(sr*0.005)):(float)std::exp(-1.0/(sr*(env<thresh*0.35f?0.150:0.350))); // v1.0.11 slow close, no pause // fast open, slow close on tails, quicker in true gaps
            gateGain=(stemMode||freezeDynamics||pSm.clean<=0.6f)?1.0f:aG*gateGain+(1-aG)*gTarget; // v1.0.35 gentle CLEAN = gate fully off
            { float aL=(float)std::exp(-1.0/(sr*0.030)); levelGainSm=aL*levelGainSm+(1-aL)*levelGain; } // v1.0.23 balance glide per-sample, no zipper static
            for(int ch=0;ch<numCh;++ch){
                float x=chans[ch][i];
                { float hpOut=hp[ch].process(x); // state always warm
                  float blend=std::clamp(pSm.clean*2.0f,0.0f,1.0f); // v1.0.37 bypassed at CLEAN 0, live as CLEAN rises
                  x=x+(hpOut-x)*blend; }
                x=box[ch].process(x);
                x=harsh[ch].process(x);
                x=pres[ch].process(x);
                x=air[ch].process(x);
                // hiss duck: when gate closes, top end closes with it
                float er=std::clamp(env/(thresh*2.8f),0.0f,1.0f);
                // v1.0.35 hiss-LP was a dreamy source: alpha swung
                // 0.25..1 at block rate = top-end swimming. Now
                // floor 0.80, gentle CLEAN bypasses it, and alpha
                // glides per-sample (50ms) so it can never zip/swirl.
                float alphaT=(stemMode||pSm.clean<=0.6f)?1.0f:(flavor==1?0.72f:0.80f)+0.20f*er*er*er*gateGain; // phone flavor: darker hiss top
                if(blkRms>0.008 && (peakEnv>0.15f||std::sqrt(inRms)>0.03f)) alphaT=std::max(alphaT,0.97f);
                { float aA=(float)std::exp(-1.0/(sr*0.050));
                  lpAlphaSm[ch]=aA*lpAlphaSm[ch]+(1-aA)*alphaT; }
                lpState[ch]+=lpAlphaSm[ch]*(x-lpState[ch]); x=lpState[ch];
                x*=gateGain*rideGain*matchGain*levelGainSm*(stemMode?1.0f:std::pow(10.0f,(std::clamp(pSm.debox,0.0f,5.0f)*0.35f )/20.0f)); // v1.0.17 stem: DE-BOX adds no makeup volume
                // gentle safety ceiling only (v1.0.2: -1dB squash made loud
                // finished songs come back quieter than A; rescue is not mastering)
                if(stemMode){ /* v1.0.27 BEAT CLEAN: NO saturation/clamp in stem path (tanh>0.60 was literally distorting beat peaks). Safety only at 0.999 below. */ }
                else {
                    const float ceil=0.89f;
                    if(x>ceil) x=ceil+(x-ceil)*0.25f;
                    if(x<-ceil) x=-ceil+(x+ceil)*0.25f;
                }
                x=flushTiny(std::clamp(x,-0.999f,0.999f)); // v1.0.32 denormal/DC flush: idle tail dies to exact silence
                chans[ch][i]=x;
                outPow+=(double)x*x/numCh; if(ch==0) peakOut=std::max(peakOut,std::abs(x)); // v1.0.11 mean channel power, matches inRms
            }
        }
        outRms=aRms*outRms+(1-aRms)*(float)(outPow/std::max(1,n));
    }
};


// v1.0.35 Producer advice bottom-line text (wrong / fixed / mic
// distance). Bottom line ONLY: no quiz, no box, face frozen.
// v1.0.36 WHY deeper: second bottom line only, same codes, no
// DSP change. Each WHY says what was wrong, why every fix is
// there (CLEAN noise / DE-BOX-MUD 300Hz box / CLEAR 6K words /
// LEVEL steady), and the mic move for the next take.
inline const char* producerAdviceText(int code){
    switch(code){
        case 1: return "PRODUCER: BOXY - TOO CLOSE? MIC BACK 6-8 IN";
        case 2: return "PRODUCER: HISSY TAKE - CLEANED - GET CLOSER TO MIC";
        case 3: return "PRODUCER: HARSH - TOO CLOSE? BACK OFF MIC";
        case 4: return "PRODUCER: QUIET TAKE - LIFTED - RECORD NEAR -12";
        case 5: return "PRODUCER: DULL TAKE - BRIGHTENED - MIC 6 IN ON-AXIS";
        case 6: return "PRODUCER: TAKE WAS CLEAN - JUST POLISHED IT";
        case 7: return "PRODUCER: TAKE HOT - PULL SONG TO -12, LEARN AGAIN";
        default: return "";
    }
}

// v1.0.36 Producer WHY (second bottom line, fits 924px at 12pt).
inline const char* producerAdviceWhyText(int code){
    switch(code){
        case 1: return "WHY: 300HZ MUD HID WORDS (TOO CLOSE = PROXIMITY). CLEAN DOWN, DE-BOX/MUD OUT, CLEAR FRONT, LEVEL STEADY. MIC BACK.";
        case 2: return "WHY: HISS FILLED GAPS. CLEAN DUCKS IT, DE-BOX/MUD OPENS, CLEAR FRONT, LEVEL STEADY. MIC CLOSER, 6 IN.";
        case 3: return "WHY: 3.4K BITE SHARP (TOO CLOSE?). CLEAN TAMES, DE-BOX/MUD KEEPS BODY, CLEAR GENTLE, LEVEL STEADY. MIC BACK.";
        case 4: return "WHY: TAKE TOO QUIET. LEVEL LIFTS, CLEAN DOWN, DE-BOX/MUD OUT, CLEAR FRONT. MIC 6 IN, RECORD -12.";
        case 5: return "WHY: NO TOP, WORDS BURIED. CLEAR LIFTS 6K+, DE-BOX/MUD OPENS, CLEAN DOWN, LEVEL STEADY. MIC 6 IN ON-AXIS.";
        case 6: return "WHY: NOTHING BROKEN. CLEAN/DE-BOX/MUD/CLEAR GENTLE, LEVEL STEADY. SAME MIC SPOT NEXT TAKE.";
        case 7: return "WHY: HOT, NO HEADROOM. PULL TO -12, CLEAN/DE-BOX/MUD/CLEAR/LEVEL THEN WORK. LEARN AGAIN.";
        default: return "";
    }
}

// v1.0.14 stronger stem separation toward completely silent (oversubtract+gate). v1.0.13 MUTE BEAT / MUTE WORDS — stem-like extraction (his order:
// single video/MP3/WAV, pull words and beat apart almost like stems).
// v1.0.12 band split failed his LUNA test on PULL UP: the beat melody
// sits center in the voice band, so mute-beat still played beat loud.
// Now: STFT (1024/256) repeating-beat spectral mask (REPET-style).
// A per-bin background tracker learns the looping beat (falls fast,
// rises over ~10s); words = spectral residual above that repeating
// background, weighted to the voice band + center dominance.
// beat = everything the words mask does not take, plus stereo sides.
// Monitor-only on B realtime; offline bounce always full mix.
// Buttons OFF = dry rescued signal, bit-unchanged (crossfade out).
// Solo listen carries ~1024-sample analysis delay; full mix does not.
struct MonitorSplit {
    static constexpr int N=1024, H=256, BINS=N/2+1; // v1.0.25 anti-dreamy: shorter window = less phase smear/swirl in solos
    double sr=48000;
    float inMid[N]={}, inSide[N]={}; int fill=0;
    float olaWords[N]={}, olaBeat[N]={}, olaSide[N]={}, olaWordSide[N]={}, olaNorm[N]={};
    float outWords[H]={}, outBeat[H]={}, outSide[H]={}, outWordSide[H]={}; int outPos=H;
    float bg[BINS]={}; bool bgInit=false;
    float maskSm[BINS]={};
    // v1.0.26 UNDER THE HOOD (his LUNA lines): four internal boxes
    // Vocals / Bass / Drums / Other, grouped vocal vs instrumental
    // (bass+drums+other) under the same two BEAT/VOCAL buttons.
    // Joint complementary masks sum back to the mix.
    float prevMag[BINS]={};
    double boxEnergy[4]={0,0,0,0}; // vocal,bass,drums,other shares (bench truth)
    // v1.0.26 LEARN DEEP PASS (LUNA lesson): while LEARN turtle-walks
    // the song, collect whole-pass per-bin statistics; at LEARN finish
    // cache that deep background so replay/bounce apply the cached
    // separation instead of re-learning from zero. Live/first play
    // still uses the realtime tracker. No proprietary code copied.
    bool deepLearning=false, deepCached=false;
    float deepMin[BINS]={}, deepMean[BINS]={}; long deepHops=0;
    void startDeepLearn(){ deepLearning=true; deepCached=false; deepHops=0;
        for(int b=0;b<BINS;++b){ deepMin[b]=1e9f; deepMean[b]=0; } }
    void cancelDeepLearn(){ deepLearning=false; }
    void finishDeepLearn(){
        if(deepHops<50){ deepLearning=false; return; }
        for(int b=0;b<BINS;++b){
            float lo=std::min(deepMin[b],deepMean[b]);
            // deep background: between the quietest repeating floor
            // and the whole-pass mean (geometric blend), never above mean
            bg[b]=std::min(deepMean[b], std::sqrt(std::max(lo,1e-9f)*std::max(deepMean[b],1e-9f))*1.35f);
            maskSm[b]=0;
        }
        bgInit=true; deepLearning=false; deepCached=true;
    }
    float soloGain=0.0f; // crossfade dry<->solo
    // v1.0.25 STEM COUNT (his order 2026-12-15: separate ~20 times,
    // start high, cut back down, BOTH vocal and beat, report count):
    // 20 counted separations every hop. Pass 1 repeating-beat residual
    // at full strength; passes 2-20 alternate vocal/beat residual
    // subtraction with strength descending high->low, so early passes
    // kill the other stem's DNA and late passes only polish, leaving
    // body (no boxy hollow, no dreamy swirl from over-sharpening).
    static constexpr int kSeparationPasses=20;
    float wordEnvPow=0, wordPeak=0, airGain=1; int airHold=0; bool prepared=false;
    int soloSide=0; // v1.0.20: 1=solo words (beat cut dead), 2=solo beat (words cut dead), 0=combined untouched
    // v1.0.33 solo mask blend: the solo mask exponent used to flip
    // in one hop = content jump/pop even with output crossfade.
    // Blend 80ms in/out; vocal<->beat direct switch fades through
    // combined first, so stem content never jumps.
    float soloBlend=0.0f; int soloBlendSide=0;
    float win[N]={};
    struct Cpx{float re,im;};
    Cpx buf[N];
    // v1.0.33: transient split state only. Learned beat background,
    // mask and deep cache survive (numbers/boxes law); stale OLA /
    // input / dry-ring samples were restart/seek pops.
    void resetTransient(){
        fill=0; outPos=H; soloGain=0.0f;
        for(int i=0;i<N;++i) inMid[i]=inSide[i]=olaWords[i]=olaBeat[i]=olaSide[i]=olaWordSide[i]=olaNorm[i]=0;
        for(int i=0;i<H;++i) outWords[i]=outBeat[i]=outSide[i]=outWordSide[i]=0;
        for(int i=0;i<4096;++i) dryRing[i]=0; dryPos=0;
        wordEnvPow=0; wordPeak=0; airGain=1; airHold=0; soloBlend=0; soloBlendSide=0;
    }
    void prepare(double sampleRate){
        // v1.0.23 replay/reopen no-glitch: same-rate re-prepare keeps
        // learned beat background + mask (replay after LEARN must not
        // re-learn from zero and glitch); buffers still reset clean.
        bool keepBg = prepared && sampleRate==sr && bgInit;
        sr=sampleRate; prepared=true;
        for(int i=0;i<N;++i) win[i]=0.5f-0.5f*std::cos(2.0*M_PI*i/N);
        bgInit=keepBg;
        resetTransient();
        if(!keepBg){ for(int i=0;i<BINS;++i) bg[i]=maskSm[i]=prevMag[i]=0; deepCached=false; deepLearning=false; }
    }
    void fft(Cpx* x,bool inverse){
        for(int i=1,j=0;i<N;++i){ int bit=N>>1;
            for(;j&bit;bit>>=1) j^=bit; j^=bit;
            if(i<j) std::swap(x[i],x[j]); }
        for(int len=2;len<=N;len<<=1){
            double ang=2.0*M_PI/len*(inverse?1:-1);
            Cpx wl{(float)std::cos(ang),(float)std::sin(ang)};
            for(int i=0;i<N;i+=len){ Cpx w{1,0};
                for(int k=0;k<len/2;++k){
                    Cpx u=x[i+k], v{x[i+k+len/2].re*w.re-x[i+k+len/2].im*w.im,
                                    x[i+k+len/2].re*w.im+x[i+k+len/2].im*w.re};
                    x[i+k]={u.re+v.re,u.im+v.im};
                    x[i+k+len/2]={u.re-v.re,u.im-v.im};
                    w={w.re*wl.re-w.im*wl.im, w.re*wl.im+w.im*wl.re};
                } } }
        if(inverse) for(int i=0;i<N;++i){ x[i].re/=N; x[i].im/=N; }
    }
    // one hop: analyze inMid/inSide, emit H samples into out*
    Cpx hopM[N], hopS[N], hopW[N], hopBt[N], hopWS[N]; // v1.0.32 per-instance (multi-instance/chain safe, no shared static)
    void hop(){
        {   // v1.0.33 advance solo mask blend (80ms)
            float step=(float)H/std::max(1.0f,(float)(sr*0.080));
            if(soloSide!=0 && soloBlendSide==0) soloBlendSide=soloSide;
            if(soloSide==soloBlendSide && soloSide!=0) soloBlend=std::min(1.0f,soloBlend+step);
            else { soloBlend=std::max(0.0f,soloBlend-step);
                   if(soloBlend<=0.0f) soloBlendSide=soloSide; }
        }
        Cpx* M=hopM; Cpx* S=hopS; Cpx* W=hopW; Cpx* Bt=hopBt; Cpx* WS=hopWS;
        for(int i=0;i<N;++i){ M[i]={inMid[i]*win[i],0}; S[i]={inSide[i]*win[i],0}; }
        fft(M,false); fft(S,false);
        for(int b=0;b<BINS;++b){
            float mag=std::sqrt(M[b].re*M[b].re+M[b].im*M[b].im);
            float smag=std::sqrt(S[b].re*S[b].re+S[b].im*S[b].im);
            if(!bgInit) bg[b]=mag;
            // v1.0.32 sweep: faster rise/stronger oversub cut bleed
            // -5->-10dB but ate vocal verse -50% -- rejected, solid
            // vocal wins, clean solo is the rendered cache.
            else { double tau = mag<bg[b] ? 0.35 : 7.0; float coef=(float)(1.0-std::exp(-(double)H/(sr*tau))); bg[b]+=(mag-bg[b])*coef; }
            if(deepLearning){ deepMin[b]=std::min(deepMin[b]*1.0006f,mag);
                deepMean[b]+=(mag-deepMean[b])*(deepHops<200?1.0f/(deepHops+1):0.005f); }
            float freq=(float)(b*sr/N);
            // v1.0.24 FULL stems, not hollow: wide band, soft Wiener-style
            // mask, complementary words+beat=1 so combined reconstructs
            // the song and neither solo is spectrally holed/boxy.
            float band=std::clamp((freq-55.0f)/70.0f,0.0f,1.0f)
                      *std::clamp((14000.0f-freq)/5000.0f,0.25f,1.0f);
            // Separation 1 (HIGH): repeating-beat residual, strong.
            float res=std::max(mag-2.30f*bg[b],0.0f);
            float vm=res/(mag+1e-9f);
            float dom=mag/(mag+smag+1e-9f);
            vm=std::pow(std::clamp(vm*1.70f,0.0f,1.0f),1.60f)*band*(0.30f+0.70f*dom);
            // v1.0.26 four-box priors (joint, complementary):
            // BASS box = low repeating energy -> not vocal.
            // DRUMS box = broadband transient flux -> not vocal.
            // OTHER box = harmonic repeating background -> not vocal.
            float bgRatio=std::clamp(bg[b]/(mag+1e-9f),0.0f,1.0f);
            float bassW=std::clamp((190.0f-freq)/130.0f,0.0f,1.0f)*bgRatio;
            float flux=std::clamp((mag-prevMag[b])/(mag+1e-9f),0.0f,1.0f);
            float drumW=flux*std::clamp((freq-900.0f)/2500.0f,0.15f,1.0f);
            float otherW=bgRatio*std::clamp((freq-190.0f)/300.0f,0.0f,1.0f);
            vm*= (1.0f-0.88f*bassW)*(1.0f-0.28f*drumW)*(1.0f-0.15f*otherW); // tuned: stronger priors ate words, bleed worse
            prevMag[b]=mag;
            // Separations 2-20: BOTH stems, strength cuts back down.
            // Each pass subtracts the other stem's leaked share from
            // this stem (vocal pass, then beat pass), alpha descending
            // 0.50 -> 0.04. Magnitudes only; mask rebuilt each pass so
            // words+beat stay complementary and combined reconstructs.
            float wMag=mag*std::clamp(vm,0.0f,1.0f), bMag=std::max(mag-wMag,0.0f);
            for(int pass=2;pass<=kSeparationPasses;++pass){
                float t=(float)(pass-2)/(float)(kSeparationPasses-2); // 0..1
                float alpha=0.70f*(1.0f-t)+0.04f*t; // start high, cut down
                if(pass%2==0) wMag=std::max(wMag-alpha*bMag*vm,0.0f);       // vocal: kill beat DNA
                else          bMag=std::max(bMag-alpha*wMag*(1.0f-vm),0.0f); // beat: kill vocal DNA
                vm=wMag/(wMag+bMag+1e-9f);
            }
            vm=std::clamp(vm,0.0f,1.0f); // v1.0.27 SOFT mask only: no 0/1 threshold (hard edges = musical-noise distortion)
            { float aUp=(float)(1.0-std::exp(-(double)H/(sr*0.012))), aDn=(float)(1.0-std::exp(-(double)H/(sr*0.030))); maskSm[b]+=(vm>maskSm[b]?aUp:aDn)*(vm-maskSm[b]); } // v1.0.27 time-smoothed in true seconds, less hop-rate wobble on beat
            float m=std::clamp(maskSm[b],0.0f,1.0f);
            { float beatShare=(1.0f-m)*mag; float bw=std::clamp((190.0f-freq)/130.0f,0.0f,1.0f);
              float dw=std::clamp(flux,0.0f,1.0f)*(1.0f-bw);
              boxEnergy[0]+= (double)m*mag; boxEnergy[1]+=(double)beatShare*bw;
              boxEnergy[2]+=(double)beatShare*(1.0f-bw)*dw;
              boxEnergy[3]+=(double)beatShare*(1.0f-bw)*(1.0f-dw); }
            // solo: mild extra separation only (hard pow holed the
            // remaining stem = boxy/empty in his LUNA test)
            float mWords=m, mBeat=1.0f-m;
            // v1.0.32 realtime solo solid (his ear: beat not cutting out,
            // dreamy): stronger exponent + soft floor cut on the OTHER
            // stem's DNA. Combined (soloSide 0) untouched/complementary.
            if(soloBlendSide==1){ float s=std::pow(m,2.00f)*std::clamp((m-0.04f)/0.20f,0.12f,1.0f);
                mWords=m+(s-m)*soloBlend; }
            else if(soloBlendSide==2){ float s=std::pow(1.0f-m,1.60f)*std::clamp(((1.0f-m)-0.04f)/0.20f,0.12f,1.0f);
                mBeat=(1.0f-m)+(s-(1.0f-m))*soloBlend; }
            float wsF = mWords*(freq>4500.0f?1.0f:0.6f); // HF side goes to words, beat side HF residual cut
            if(soloBlendSide==2) wsF=wsF+(std::pow(m,1.5f)-wsF)*soloBlend; // word side subtracted from beat side: no vocal DNA in stereo sides
            W[b]={M[b].re*mWords,M[b].im*mWords}; WS[b]={S[b].re*wsF,S[b].im*wsF};
            Bt[b]={M[b].re*mBeat,M[b].im*mBeat};
            if(b>0&&b<N/2){ W[N-b]={W[b].re,-W[b].im}; Bt[N-b]={Bt[b].re,-Bt[b].im}; WS[N-b]={WS[b].re,-WS[b].im}; }
        }
        bgInit=true; if(deepLearning) ++deepHops;
        fft(W,true); fft(Bt,true); fft(S,true); fft(WS,true);
        for(int i=0;i<N;++i){
            olaWords[i]+=W[i].re*win[i]; olaBeat[i]+=Bt[i].re*win[i];
            olaSide[i]+=S[i].re*win[i]; olaWordSide[i]+=WS[i].re*win[i]; olaNorm[i]+=win[i]*win[i];
        }
        for(int i=0;i<H;++i){
            float norm=std::max(olaNorm[i],0.30f); // v1.0.23 restart edge guard: tiny norm = 20x blast/static
            outWords[i]=olaWords[i]/norm; outBeat[i]=olaBeat[i]/norm; outSide[i]=olaSide[i]/norm; outWordSide[i]=olaWordSide[i]/norm;
        }
        // shift OLA + input by hop
        for(int i=0;i<N-H;++i){ olaWords[i]=olaWords[i+H]; olaBeat[i]=olaBeat[i+H];
            olaSide[i]=olaSide[i+H]; olaWordSide[i]=olaWordSide[i+H]; olaNorm[i]=olaNorm[i+H];
            inMid[i]=inMid[i+H]; inSide[i]=inSide[i+H]; }
        for(int i=N-H;i<N;++i) olaWords[i]=olaBeat[i]=olaSide[i]=olaWordSide[i]=olaNorm[i]=0;
        fill=N-H; outPos=0;
    }
    // v1.0.14 two-knobs-in-one: emit words and beat stems separately
    // so each stem runs its own remembered knob settings, then sum.
    // v1.0.27 RESIDUAL (better than LUNA): also emit the original
    // delayed by the split latency, so combined = origDelayed +
    // (vocalProcessed-vocalRaw) + (beatProcessed-beatRaw). Beat
    // itself is never re-synthesised in combined playback.
    float dryRing[4096]={}; int dryPos=0; static constexpr int kDryDelay=1023; // measured in bench1027 null test
    void split(float* const* chans,int numCh,int n,float* wL,float* wR,float* bL,float* bR,float* dL=nullptr,float* dR=nullptr){
        for(int i=0;i<n;++i){
            float L=chans[0][i]; float R=numCh>1?chans[1][i]:L;
            if(dL){ dryRing[dryPos]=L; dryRing[dryPos+2048]=R;
                int rp=(dryPos-kDryDelay+2048)&2047; dL[i]=dryRing[rp]; dR[i]=dryRing[rp+2048]; dryPos=(dryPos+1)&2047; }
            inMid[fill]=0.5f*(L+R); inSide[fill]=0.5f*(L-R); ++fill;
            if(fill>=N) hop();
            float w=0,b=0,s=0,ws=0;
            if(outPos<H){ w=outWords[outPos]; b=outBeat[outPos]; s=outSide[outPos]; ws=outWordSide[outPos]; ++outPos; }
            // v1.0.23 VOCAL AIR CUT (his idea): air/static between
            // words cut to silence, solid smooth gate, BEAT UNTOUCHED
            // (gate touches vocal stem only, beat samples identical).
            float wm=0.5f*((w+ws)+(w-ws));
            float aE=(float)std::exp(-1.0/(sr*(wm*wm>wordEnvPow?0.008:0.090)));
            wordEnvPow=aE*wordEnvPow+(1-aE)*wm*wm;
            float wEnv=std::sqrt(wordEnvPow);
            wordPeak=std::max(wEnv,wordPeak*(float)std::exp(-1.0/(sr*4.0)));
            float thresh=std::clamp(wordPeak*0.12f,0.008f,0.026f); // v1.0.24 gentler: high thresh ate quiet words/tails = gone
            if(wEnv>=thresh) airHold=(int)(sr*0.380); else if(airHold>0) --airHold;
            float gT=(airHold>0||wEnv>=thresh)?1.0f
                    :std::max(0.02f,std::pow(std::clamp(wEnv/(thresh*0.85f),0.0f,1.0f),2.0f)); // v1.0.32 lower air floor: beat bleed between words cuts deeper
            if(wEnv<thresh*0.35f && airHold<=0) gT=0.0f; // true silence between words only
            float aG=(float)std::exp(-1.0/(sr*(gT>airGain?0.008:0.180))); // solid air cut, no chop/static
            airGain=aG*airGain+(1-aG)*gT;
            wL[i]=flushTiny((w+ws)*airGain); wR[i]=flushTiny((w-ws)*airGain); bL[i]=flushTiny(b+(s-ws)); bR[i]=flushTiny(b-(s-ws)); // v1.0.32 idle exact silence
        }
    }
};

} // namespace rescue
