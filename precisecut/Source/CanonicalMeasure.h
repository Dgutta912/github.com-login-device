#pragma once
#ifndef GUTTA_CANONICAL_MEASURE_H
#define GUTTA_CANONICAL_MEASURE_H
// CANONICAL MEASUREMENT (SMART P0, 2026-12-19): ONE song read for
// Rescue/Precise/Pressure, byte-identical in all three. Solo = chain
// by construction: every plugin computes this identical read from its
// raw input solo; in the chain a brother may only substitute the SAME
// canonical read (fingerprint identity-checked), never a different
// measurement. Definitions are Rescue's (the supposed numbers came
// from Rescue's 25 s chain read): 25.0 signal-seconds programme-gated
// capture (sparse programme extends 40/60 s exactly as Rescue LEARN),
// fixed-duration frames (512/44100 s, chunked by duration not samples),
// 7-band shape at Precise homes/Q, Pressure dynamics + Precise crest
// from the same counted frames. Rates per-second (SR-invariant).
// Programme gate is relative (frame RMS floor near digital silence
// only) so a quiet vocal LEARN finishes; voiced gate is relative to
// the running programme peak. No JUCE, no alloc in feed().
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES 1
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#ifndef M_PI
#define M_PI 3.14159265358979323846 // GUTTA_M_PI_FALLBACK
#endif

namespace gutta_canon {

struct Read {
    bool valid = false;
    float rel[7] {};        // 7-band shape vs median (origRel)
    float db[7] {};
    float crest = 0;        // Pressure crest: raw peak dB - channel RMS dB
    float origCrest = 0;    // Precise gate crest: peak vs mono signal RMS
    float peakDb = -60, rmsDb = -60;
    float sideR = -1, lowRatio = 0;
    float zcr = 0;          // per-second rate normalised /44100 (thresholds)
    float zcrPerSec = 0, transPerSec = 0, detP95Staged = -40;
    int src = 1;            // Pressure source class 1 vocal 2 beat 3 bass 4 mixbus
    double signalSec = 0, voicedSec = 0, conf = 0;
    // Fingerprint shares (handshake fp): low/high/mud/side/crest.
    float fpLow = -1, fpHigh = -1, fpMud = -1, fpSide = -1, fpCrest = 0;
};

inline bool readFinite(const Read& r) {
    if (!r.valid) return false;
    for (float v : r.rel) if (!std::isfinite(v) || v < -40.0f || v > 40.0f) return false;
    return std::isfinite(r.crest) && r.crest > 0.5f && r.crest < 45.0f
        && std::isfinite(r.origCrest) && r.origCrest > 0.5f && r.origCrest < 45.0f
        && std::isfinite(r.peakDb) && r.peakDb > -90.0f && r.peakDb < 12.0f
        && std::isfinite(r.rmsDb) && r.rmsDb > -120.0f && r.rmsDb < 12.0f
        && std::isfinite(r.lowRatio) && r.lowRatio >= 0.0f && r.lowRatio <= 1.5f
        && std::isfinite(r.zcr) && r.zcr >= 0.0f && r.zcr < 0.6f
        && std::isfinite(r.transPerSec) && r.transPerSec >= 0.0f && r.transPerSec < 200.0f
        && std::isfinite(r.detP95Staged) && r.detP95Staged > -90.0f && r.detP95Staged < 30.0f
        && r.src >= 1 && r.src <= 4;
}

class Measure {
public:
    void prepare(double sampleRate) {
        sr = sampleRate > 0 ? sampleRate : 44100.0;
        frameLen = std::max(16, (int)std::lround(sr * 512.0 / 44100.0));
        double c[5];
        for (int b = 0; b < 7; ++b) { coeffsBP(sr, kBandFreq[b], 0.9, c); ana[b].set(c); }
        reset();
    }
    void reset() {
        for (auto& b : ana) b.reset();
        frameFill = 0; started = false; done = false;
        learnTime = voicedTime = attemptTime = 0;
        peakBlk = 0; peak = 0; crestPeak = 0;
        for (auto& e : bandEnergy) e = 0;
        bandSamples = 0; monoE = 0; crestSignal = 0; midSq = sideSq = 0;
        sumSq = lowSq = 0; signalSamples = 0; trans = 0; zc = 0;
        for (auto& h : hist) h = 0;
        lowL = lowR = 0; detEnvSq = 0; prevEnv = 0; prevSample = 0; armed = true;
        clearFrame();
    }
    bool isDone() const { return done; }
    double progress() const {
        return done ? 1.0 : std::clamp(learnTime / 25.0, 0.0, 0.99);
    }
    double signalSec() const { return learnTime; }
    double attemptSec() const { return attemptTime; }

    // Feed raw input while transport plays+advances (caller gates).
    // Returns true on the block where the canonical window completes.
    bool feed(const float* L, const float* R, int n) {
        if (done || L == nullptr || n <= 0) return false;
        const float detAtk = 1.0f - std::exp(-1.0f / (0.008f * (float)sr));
        const float detRel = 1.0f - std::exp(-1.0f / (0.040f * (float)sr));
        const float lowA = 1.0f - std::exp(-2.0f * (float)M_PI * 200.0f / (float)sr);
        // Transient envelope per-second (was 0.02/sample at 44.1k:
        // tau = -1/(44100*ln(0.98)) s, identical rate at any SR).
        const float envK = 1.0f - std::exp(-1.0f / (0.001123f * (float)sr));
        for (int i = 0; i < n; ++i) {
            float rawL = std::isfinite(L[i]) ? L[i] : 0.0f;
            float rawR = R ? (std::isfinite(R[i]) ? R[i] : 0.0f) : rawL;
            float mono = 0.5f * (rawL + rawR);
            float side = 0.5f * (rawL - rawR);
            float rawMax = std::max(std::abs(rawL), std::abs(rawR));
            frPow += (double)mono * mono;
            for (int b = 0; b < 7; ++b) { float y = ana[b].process(mono); frBand[b] += (double)y * y; }
            frMonoE += (double)mono * mono;
            frMid += (double)mono * mono; frSide += (double)side * side;
            frPeakMono = std::max(frPeakMono, std::abs(mono));
            frRawPeak = std::max(frRawPeak, rawMax);
            // Dynamics state (frame-buffered sums, committed only
            // for counted programme frames).
            frSumSq += 0.5 * ((double)rawL * rawL + (double)rawR * rawR);
            lowL += lowA * (rawL - lowL);
            lowR += lowA * (rawR - lowR);
            frLowSq += 0.5 * ((double)lowL * lowL + (double)lowR * lowR);
            float detSq = rawMax * rawMax;
            detEnvSq += (detSq > detEnvSq ? detAtk : detRel) * (detSq - detEnvSq);
            if (!std::isfinite(detEnvSq) || detEnvSq < 1e-12f) detEnvSq = 0;
            float detDb = 20.0f * std::log10(std::max(1e-4f, std::sqrt(detEnvSq)));
            int bin = std::clamp((int)std::round((detDb + 80.0f) * 2.0f), 0, 160);
            ++frHist[bin];
            prevEnv += envK * (rawMax - prevEnv);
            float runPeak = std::max(peak, frRawPeak);
            float armHi = 0.45f * runPeak, armLo = 0.22f * runPeak;
            if (armed && prevEnv > armHi && runPeak > 0) { ++frTrans; armed = false; }
            else if (!armed && prevEnv < armLo) armed = true;
            if ((rawL >= 0) != (prevSample >= 0)) ++frZc;
            prevSample = rawL;
            if (++frameFill >= frameLen) {
                attemptTime += (double)frameLen / sr;
                if (evalFrame()) return true;
            }
        }
        return false;
    }

    Read read() const {
        Read r;
        if (bandSamples <= 0 || signalSamples <= 0) return r;
        float sorted[7];
        for (int b = 0; b < 7; ++b) {
            double mean = bandEnergy[b] / (double)bandSamples;
            r.db[b] = (float)(10.0 * std::log10(std::max(1e-12, mean)));
            sorted[b] = r.db[b];
        }
        std::sort(sorted, sorted + 7);
        float mid = sorted[3];
        for (int b = 0; b < 7; ++b) r.rel[b] = r.db[b] - mid;
        double n = (double)signalSamples;
        r.rmsDb = (float)(10.0 * std::log10(sumSq / n + 1e-12));
        r.peakDb = 20.0f * std::log10(std::max(1e-9f, peak));
        r.crest = r.peakDb - r.rmsDb;
        float crestRmsDb = (float)(10.0 * std::log10(monoE / std::max(1.0, crestSignal) + 1e-18));
        r.origCrest = 20.0f * std::log10(std::max(1e-9f, crestPeak)) - crestRmsDb;
        r.lowRatio = (float)(lowSq / std::max(1e-12, sumSq));
        r.zcrPerSec = (float)(zc / std::max(0.1, n / sr));
        r.zcr = r.zcrPerSec / 44100.0f;
        r.transPerSec = (float)(trans / std::max(0.1, n / sr));
        double tot = midSq + sideSq;
        r.sideR = tot > 0 ? (float)(sideSq / tot) : -1.0f;
        float stage = std::round(std::clamp(-12.0f - r.peakDb, -18.0f, 18.0f) * 10.0f) / 10.0f;
        long total = 0; for (auto h : hist) total += h;
        r.detP95Staged = -40.0f;
        if (total > 0) {
            double want = 0.95 * (double)total; long acc = 0;
            for (int i = 0; i < 161; ++i) {
                if (acc + hist[i] >= want) {
                    double frac = hist[i] > 0
                        ? std::clamp((want - (double)acc) / (double)hist[i], 0.0, 1.0) : 0.0;
                    r.detP95Staged = -80.0f + 0.5f * (float)i - 0.25f + 0.5f * (float)frac + stage;
                    break;
                }
                acc += hist[i];
            }
        }
        bool dynamicFullMix = r.crest > 16.0f && r.crest <= 26.0f
                           && r.lowRatio >= 0.12f && r.lowRatio <= 0.88f && r.zcr > 0.006f;
        bool steadyFullMix = r.crest >= 7.0f && r.crest <= 17.0f
                          && r.lowRatio > 0.40f && r.zcr > 0.006f;
        bool broadbandLowMix = r.zcr > 0.02f && r.crest >= 7.0f && r.lowRatio > 0.55f;
        r.src = 1;
        if (dynamicFullMix || steadyFullMix || broadbandLowMix) r.src = 4;
        else if (r.lowRatio > 0.55f) r.src = 3;
        else if (r.crest > 12.0f || r.transPerSec > 4.0f) r.src = 2;
        else if (r.crest < 7.0f && r.lowRatio > 0.25f && r.zcr > 0.006f) r.src = 4;
        double eTot = 0; for (auto e : bandEnergy) eTot += e;
        if (eTot > 0) {
            // fpLow fourth-root share: raw band share is not EQ-
            // invariant in chain (Made cooked .761 vs orig .624,
            // diff .137 > fpMatch .06, Pressure rejected brother
            // and makeup drifted a tenth). Fourth root: cooked
            // diff .045 pass; wrong songs separated by mud/side/
            // crest (measured). Identity must survive chain EQ.
            r.fpLow = (float)std::pow((bandEnergy[3] + bandEnergy[4]) / eTot, 0.25);
            r.fpHigh = (float)((bandEnergy[5] + bandEnergy[6]) / eTot);
            r.fpMud = (float)((bandEnergy[0] + bandEnergy[1]) / eTot);
        }
        r.fpSide = r.sideR >= 0 ? r.sideR : 0.0f;
        r.fpCrest = r.origCrest;
        r.signalSec = learnTime; r.voicedSec = voicedTime;
        r.conf = std::clamp(std::min(learnTime / 25.0, 1.0)
                          * std::clamp(voicedTime / 8.0, 0.0, 1.0), 0.0, 1.0);
        r.valid = readFinite(r) || (bandSamples > 0 && signalSamples > 0
                  && std::isfinite(r.crest) && std::isfinite(r.origCrest));
        // valid only when the full finite/range sanity passes at finish;
        // partial reads (provisional) carry valid=false unless sane.
        r.valid = readFinite(r);
        return r;
    }

private:
    struct Biquad {
        float b0=1,b1=0,b2=0,a1=0,a2=0,x1=0,x2=0,y1=0,y2=0;
        void reset(){x1=x2=y1=y2=0;}
        float process(float x){
            float y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2;
            if (std::abs(y)<1e-18f) y=0;
            x2=x1;x1=(std::abs(x)<1e-18f?0:x);y2=y1;y1=y;return y;
        }
        void set(const double c[5]){b0=(float)c[0];b1=(float)c[1];b2=(float)c[2];a1=(float)c[3];a2=(float)c[4];}
    };
    static void coeffsBP(double sr,double f,double q,double c[5]){
        double w=2*M_PI*f/sr,cw=std::cos(w),sw=std::sin(w),al=sw/(2*q),a0=1+al;
        c[0]=al/a0;c[1]=0;c[2]=-al/a0;c[3]=(-2*cw)/a0;c[4]=(1-al)/a0;
    }
    static constexpr double kBandFreq[7] = {300,800,4500,160,90,3000,14000};
    void clearFrame() {
        frameFill = 0; frPow = 0; frMonoE = frMid = frSide = 0;
        frSumSq = frLowSq = 0; frPeakMono = frRawPeak = 0;
        frTrans = 0; frZc = 0;
        for (auto& e : frBand) e = 0;
        for (auto& h : frHist) h = 0;
    }
    bool evalFrame() {
        double frRms = std::sqrt(frPow / std::max(1, frameLen));
        double frameSec = (double)frameLen / sr;
        if (frRms > 1e-6) started = true;
        if (started && frRms > 1e-6) {
            learnTime += frameSec;
            bandSamples += frameLen; signalSamples += frameLen;
            for (int b = 0; b < 7; ++b) bandEnergy[b] += frBand[b];
            monoE += frMonoE; midSq += frMid; sideSq += frSide;
            sumSq += frSumSq; lowSq += frLowSq;
            trans += frTrans; zc += frZc;
            for (int i = 0; i < 161; ++i) hist[i] += frHist[i];
            peak = std::max(peak, frRawPeak);
            crestPeak = std::max(crestPeak, frRawPeak);
            float sigGate = std::max(1.0e-6f, crestPeak * 3.1623e-5f);
            if (frPeakMono > sigGate) crestSignal += frameLen;
            peakBlk = std::max(peakBlk, (float)frRms);
            if (frRms > (double)peakBlk * 0.10) voicedTime += frameSec;
            if ((learnTime >= 25.0 && voicedTime >= 8.0)
                || (learnTime > 40.0 && voicedTime >= 3.0)
                || (learnTime >= 60.0 && voicedTime >= 1.0)) {
                done = true; clearFrame(); return true;
            }
        } else {
            // True-silence frame: excluded, never wipes the capture.
            for (auto& b : ana) b.reset();
        }
        clearFrame();
        return false;
    }
    double sr = 44100.0; int frameLen = 512;
    Biquad ana[7];
    bool started = false, done = false, armed = true;
    double learnTime = 0, voicedTime = 0, attemptTime = 0;
    float peakBlk = 0, peak = 0, crestPeak = 0;
    double bandEnergy[7] {}; long bandSamples = 0;
    double monoE = 0, crestSignal = 0, midSq = 0, sideSq = 0;
    double sumSq = 0, lowSq = 0; long signalSamples = 0;
    long trans = 0, zc = 0; long hist[161] {};
    float lowL = 0, lowR = 0, detEnvSq = 0, prevEnv = 0, prevSample = 0;
    int frameFill = 0; double frPow = 0, frBand[7] {};
    double frMonoE = 0, frMid = 0, frSide = 0, frSumSq = 0, frLowSq = 0;
    float frPeakMono = 0, frRawPeak = 0; long frTrans = 0, frZc = 0;
    long frHist[161] {};
};

} // namespace gutta_canon
#endif
