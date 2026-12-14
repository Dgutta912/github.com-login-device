// GUTTA BAD TAKE RESCUE — DSP engine (header-only, shared by plugin + bench).
// One job: rescue a phone / closet / 1am vocal take. Kill noise, box and
// harshness, bring the words clear and level — never kill the voice.
// Latency 0. No allocations in process(). Per-instance state only.
#pragma once
#include <cmath>
#include <algorithm>

namespace rescue {

struct Biquad {
    float b0=1,b1=0,b2=0,a1=0,a2=0, x1=0,x2=0,y1=0,y2=0;
    void reset(){x1=x2=y1=y2=0;}
    float process(float x){
        float y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2;
        x2=x1;x1=x;y2=y1;y1=y;return y;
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
inline void coeffsBP(double sr,double f,double q,double c[5]){ // constant 0 dB peak gain
    double w=2*M_PI*f/sr, cw=std::cos(w), sw=std::sin(w), al=sw/(2*q), a0=1+al;
    c[0]=al/a0;c[1]=0;c[2]=-al/a0;c[3]=(-2*cw)/a0;c[4]=(1-al)/a0;
}

struct Params { // all -5..+5, 0 at top of knob
    float clean=0.5f, debox=1.0f, clear=0.25f, level=0.0f; // v1.0.2 gentle factory: pro song near-untouched
};

struct Engine {
    double sr=48000;
    Params p;
    // per channel: hp, debox peak, harsh peak, presence shelf, air shelf
    Biquad hp[2], box[2], harsh[2], pres[2], air[2]; float lpState[2]={0,0};
    Biquad anaBox[2], anaHarsh[2], anaBright[2]; // analysis bandpasses (input)
    float env=0, envPow=0, peakEnv=0, gateGain=1, rideGain=1, matchGain=1; int holdSamples=0;
    float inRms=0, outRms=0;          // slow RMS (power) for A/B match + meters
    float peakIn=0, peakOut=0;
    // LEARN analysis
    bool learning=false;
    double learnTime=0, voicedTime=0;
    double sumPow=0,sumBox=0,sumHarsh=0,sumBright=0; long frames=0;
    float noiseFloor=0.0f; float peakBlk=0; // 0 = no true gap heard
    int learnState=0; // 0 red waiting, 1 orange learning, 2 green rescued
    float learnProgress=0;
    Params learned;
    bool learnJustFinished=false;

    void prepare(double sampleRate){
        sr=sampleRate;
        for(auto*b:{hp,box,harsh,pres,air,anaBox,anaHarsh,anaBright})
            for(int ch=0;ch<2;++ch) b[ch].reset();
        env=0;gateGain=1;rideGain=1;matchGain=1;inRms=outRms=0;
        double c[5];
        coeffsBP(sr,340,0.9,c);  for(int ch=0;ch<2;++ch) anaBox[ch].set(c);
        coeffsBP(sr,3800,0.8,c); for(int ch=0;ch<2;++ch) anaHarsh[ch].set(c);
        coeffsBP(sr,8000,0.7,c); for(int ch=0;ch<2;++ch) anaBright[ch].set(c);
        updateCoeffs(0,0);
    }

    // dynBox/dynHarsh: extra dynamic cut dB from analysis (0..)
    void updateCoeffs(float dynBox,float dynHarsh){
        double c[5];
        float cleanPos=std::clamp(p.clean,0.0f,5.0f), deboxPos=std::clamp(p.debox,0.0f,5.0f);
        coeffsHP(sr,28+cleanPos*14.0f,0.707,c); // trap 808 sub survives        for(int ch=0;ch<2;++ch) hp[ch].set(c); // factory 46Hz: bass survives
        coeffsPeak(sr,280,0.6,-std::min(12.0f,deboxPos*4.6f+dynBox),c);for(int ch=0;ch<2;++ch) box[ch].set(c); // factory -4.6dB + dynamic, cap -12
        coeffsPeak(sr,3400,1.1,-(cleanPos*0.5f+dynHarsh),c);for(int ch=0;ch<2;++ch) harsh[ch].set(c);
        coeffsPeak(sr,6000,0.8,p.clear*2.6f,c);for(int ch=0;ch<2;++ch) pres[ch].set(c); // 0 = neutral
        coeffsHighShelf(sr,10500,p.clear*0.9f,c);for(int ch=0;ch<2;++ch) air[ch].set(c);
    }

    void startLearn(){
        learning=true; learnState=1; learnTime=0; voicedTime=0;
        sumPow=sumBox=sumHarsh=sumBright=0; frames=0; noiseFloor=0.0f; peakBlk=0;
        learnProgress=0; learnJustFinished=false;
    }
    void cancelLearn(){ learning=false; if(learnState==1) learnState=0; learnProgress=0; }

    void finishLearn(){
        learning=false; learnState=2; learnProgress=1; learnJustFinished=true;
        double n=std::max(1L,frames);
        double rms=std::sqrt(sumPow/n);
        double boxRatio=std::sqrt(sumBox/n)/std::max(1e-9,rms);
        double harshRatio=std::sqrt(sumHarsh/n)/std::max(1e-9,rms);
        double brightRatio=std::sqrt(sumBright/n)/std::max(1e-9,rms);
        double noiseDb=noiseFloor>0?20*std::log10(std::max(1e-6,(double)noiseFloor)):-60.0; // no gap heard: don't invent hiss
        // CLEAN from noise floor: quiet room -> gentle, hissy phone -> strong
        learned.clean=(float)std::clamp(0.2+(noiseDb+55.0)*0.05,-0.5,1.5); // capped: never gate words
        // DE-BOX from 340Hz band share
        learned.debox=(float)std::clamp((boxRatio-0.35)*5.0,-1.0,2.5);
        // CLEAR: dull take gets presence, already-harsh take gets less
        learned.clear=(float)std::clamp(1.2-brightRatio*2.0-harshRatio*1.0,-1.5,1.5);
        // LEVEL: lift quiet takes toward -20 dBFS; NEVER turn down (v1.0.2:
        // LEARN level -1 made finished-song B -1.1dB quieter than A).
        double rmsDb=20*std::log10(std::max(1e-9,rms));
        learned.level=(float)std::clamp((-20.0-rmsDb)/2.2,0.0,1.5);
        // PRO-LIKE: loud finished programme + quiet gaps (no hiss floor) =
        // already rescued by somebody. Stay near-untouched, gentle knobs only.
        bool proLike = rmsDb>-18.0 && noiseDb<-48.0 && brightRatio<0.45 && harshRatio<0.60;
        if(proLike){
            learned.clean=std::min(learned.clean,0.5f);
            learned.debox=std::clamp(learned.debox,-0.5f,0.5f);
            learned.clear=std::clamp(learned.clear,-0.5f,0.35f);
            learned.level=0.0f;
        }
        bool finishedQuiet = noiseFloor<=0 && rmsDb>-28.0 && rmsDb<=-18.0
            && boxRatio<0.85 && harshRatio<0.50 && brightRatio<0.40;
        if(finishedQuiet){
            learned.clean=std::min(learned.clean,0.5f);
            learned.debox=std::clamp(learned.debox,-0.5f,0.5f);
            learned.clear=std::clamp(learned.clear,-0.5f,0.5f);
            learned.level=0.0f;
        }
        p=learned;
    }

    // in/out interleaved-free: process block in place, 1 or 2 channels.
    // bypass=true is side A (original, untouched).
    void process(float* const* chans,int numCh,int n,bool bypass){
        float clean01=(p.clean+5)/10.0f;
        // analysis for dynamic cuts (block rate, from input)
        double blkPow=0,blkBox=0,blkHarsh=0,blkBright=0;
        for(int i=0;i<n;++i){
            float m=0; for(int ch=0;ch<numCh;++ch) m+=chans[ch][i];
            m/=numCh;
            blkPow+=m*m;
            float b=anaBox[0].process(m), h=anaHarsh[0].process(m), br=anaBright[0].process(m);
            blkBox+=b*b; blkHarsh+=h*h; blkBright+=br*br;
            peakIn=std::max(peakIn,std::abs(m));
        }
        double blkRms=std::sqrt(blkPow/std::max(1,n));
        double boxR=blkRms>1e-6?std::sqrt(blkBox/n)/blkRms:0;
        double harshR=blkRms>1e-6?std::sqrt(blkHarsh/n)/blkRms:0;
        float dynBox=(float)std::clamp((boxR-0.45)*10.0,0.0,6.0)*std::clamp(p.debox,0.0f,5.0f)/1.6f;
        float dynHarsh=(float)std::clamp((harshR-0.45)*3.5,0.0,2.5)*std::clamp(p.clean,0.0f,5.0f)/2.5f;
        updateCoeffs(dynBox,dynHarsh);

        if(learning){
            learnTime+=n/sr;
            peakBlk=std::max(peakBlk,(float)blkRms);
            if(blkRms>std::max(0.012,peakBlk*0.18)){ // voiced
                voicedTime+=n/sr; sumPow+=blkPow; sumBox+=blkBox;
                sumHarsh+=blkHarsh; sumBright+=blkBright; frames+=n;
            } else if(blkRms>1e-6 && blkRms<peakBlk*0.15 && blkRms<0.04 && (std::sqrt(blkBright/std::max(1,n))/blkRms>0.22 || blkRms<peakBlk*0.05)){
                // true gap only: continuous pro programme between kicks is NOT hiss
                if(noiseFloor<=0) noiseFloor=(float)blkRms; else noiseFloor=std::min(noiseFloor,(float)blkRms*1.5f);
            }
            learnProgress=(float)std::clamp(voicedTime/3.0,0.0,1.0);
            if(voicedTime>=3.0) finishLearn();
            else if(learnTime>12.0) cancelLearn(); // no signal: back to red, never stuck
        }

        // slow RMS tracking for A/B loudness match
        float aRms=(float)std::exp(-(double)n/(sr*1.5));
        inRms=aRms*inRms+(1-aRms)*(float)blkPow/std::max(1,n);

        if(bypass){ // A: original untouched; still track out level for meters
            outRms=inRms; peakOut=peakIn; return;
        }

        // gate/expander + ride targets (block rate, smoothed per sample)
        float threshStatic=std::pow(10.0f,(-46.0f+clean01*16.0f)/20.0f); // v1.0.1: was -28dB at factory, ate quiet words
        float thresh=std::clamp(peakEnv*0.05f,0.0008f,threshStatic);
        float levelGain=std::pow(10.0f,(p.level*1.6f)/20.0f);
        float rideTarget=1.0f;
        if(blkRms>0.008){
            double want=std::pow(10.0,-20.0/20.0)/blkRms;
            rideTarget=(float)std::clamp(want,1.0,blkRms<0.03?4.0:3.0); // lift quiet only, NEVER pull loud/pro down
        }
        float aEnvA=(float)std::exp(-1.0/(sr*0.004)), aEnvR=(float)std::exp(-1.0/(sr*0.140));
        float aGate=(float)std::exp(-1.0/(sr*0.030));
        if(blkRms>0.008){ float aRide=(float)std::exp(-(double)n/(sr*1.2));
            rideGain=aRide*rideGain+(1-aRide)*rideTarget; } else { float aD=(float)std::exp(-(double)n/(sr*0.4)); rideGain=aD*rideGain+(1-aD)*1.0f; } // ride home in gaps, no hiss boost
        // A/B match: B loudness tracks A (slow), LEVEL knob sits after match
        if(blkRms>0.02 && outRms>1e-8f && inRms>1e-8f){ // match freezes in gaps
            float want=std::sqrt(inRms)>0.04f
                ? std::clamp(matchGain*std::clamp(std::sqrt(inRms/outRms),0.8f,1.35f),0.55f,2.6f) : 1.0f;
            float aM=(float)std::exp(-(double)n/(sr*0.8));
            matchGain=aM*matchGain+(1-aM)*want;
        }
        float floorGain=0.08f+0.35f*std::pow(1.0f-clean01,2.0f);
        if(peakEnv>0.30f) floorGain=std::max(floorGain,0.92f); // loud/pro programme: gate barely acts, no cutout/duck
        double outPow=0;
        for(int i=0;i<n;++i){
            float m=0; for(int ch=0;ch<numCh;++ch) m+=chans[ch][i]; m/=numCh;
            float am=std::abs(m);
            float aP=(float)std::exp(-1.0/(sr*(m*m>envPow?0.010:0.060))); // slow env release: breath tails survive
            envPow=aP*envPow+(1-aP)*m*m; env=std::sqrt(envPow);
            peakEnv=std::max(am,peakEnv*(float)std::exp(-1.0/(sr*4.0)));
            if(env>=thresh*1.6f) holdSamples=(int)(sr*0.120); else if(holdSamples>0) --holdSamples;
            float gTarget=(env>=thresh||holdSamples>0)?1.0f:std::max(floorGain,std::pow(env/thresh,2.2f+clean01*1.3f));
            float aG=gTarget>gateGain?(float)std::exp(-1.0/(sr*0.005)):(float)std::exp(-1.0/(sr*(env<thresh*0.35f?0.050:0.150))); // fast open, slow close on tails, quicker in true gaps
            gateGain=aG*gateGain+(1-aG)*gTarget;
            for(int ch=0;ch<numCh;++ch){
                float x=chans[ch][i];
                x=hp[ch].process(x);
                x=box[ch].process(x);
                x=harsh[ch].process(x);
                x=pres[ch].process(x);
                x=air[ch].process(x);
                // hiss duck: when gate closes, top end closes with it
                float er=std::clamp(env/(thresh*2.8f),0.0f,1.0f); float alpha=0.02f+0.98f*er*er*er*gateGain; // hiss top closes in gaps, words open it // hiss duck never muffles words shut
                lpState[ch]+=alpha*(x-lpState[ch]); x=lpState[ch];
                x*=gateGain*rideGain*matchGain*levelGain*std::pow(10.0f,(std::clamp(p.debox,0.0f,5.0f)*0.35f)/20.0f);
                // gentle safety ceiling only (v1.0.2: -1dB squash made loud
                // finished songs come back quieter than A; rescue is not mastering)
                const float ceil=0.95f;
                if(x>ceil) x=ceil+(x-ceil)*0.25f;
                if(x<-ceil) x=-ceil+(x+ceil)*0.25f;
                x=std::clamp(x,-0.98f,0.98f);
                chans[ch][i]=x;
                if(ch==0){ outPow+=x*x; peakOut=std::max(peakOut,std::abs(x)); }
            }
        }
        outRms=aRms*outRms+(1-aRms)*(float)(outPow/std::max(1,n));
    }
};

} // namespace rescue
