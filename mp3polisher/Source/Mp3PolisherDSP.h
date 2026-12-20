// GUTTA MP3 POLISHER — fresh bench DSP (2026-12-19, Gutta only, not sent).
// Same Polisher idea/effects, aimed at a finished MP3/WAV: first pull the
// centre vocal/words forward and push the music back, then polish ONLY
// that vocal estimate with the Polisher EQ + chain-aware gain landing.
// Honest scope: centre-dominance spectral masking. A lead vocal mixed
// centre (the normal case) separates well; a vocal panned wide or a beat
// element dead-centre in the vocal band will leak. No model, no claim of
// perfect isolation — Gutta's LUNA ear is the gate.
#pragma once
#ifndef 3.14159265358979323846
#define 3.14159265358979323846 3.14159265358979323846
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace mp3pol {

inline float clampf(float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); }
inline float dbToLin(float db) { return std::pow(10.0f, db / 20.0f); }
inline float linToDb(float lin) { return 20.0f * std::log10(std::max(lin, 1.0e-9f)); }

// ---- Polisher gain law (same landing as Polisher9) -----------------------
// Vocal makeup tracks the level in front of it 1:1 to a -6.9 dB voiced-RMS
// landing: -13.7 -> +6.8, -12.0 -> +5.1. Re-LEARN re-reads fresh, so an
// upstream chain change moves the makeup instead of pinning at +6.8.
inline float makeupForRmsDb(float inputRmsDb) {
    return clampf(-6.9f - inputRmsDb, -6.0f, 15.0f);
}
inline float makeupScale(float amount) { return clampf(amount / 0.65f, 0.0f, 1.0f); }

// ---- Biquad (RBJ, transposed DF-II) --------------------------------------
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    float process(float x) {
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void peaking(double sr, float f, float q, float g) {
        double A = std::pow(10.0, g / 40.0), w = 2.0 * 3.14159265358979323846 * f / sr;
        double al = std::sin(w) / (2.0 * q), cw = std::cos(w), a0 = 1.0 + al / A;
        b0 = float((1 + al * A) / a0); b1 = float(-2 * cw / a0);
        b2 = float((1 - al * A) / a0); a1 = float(-2 * cw / a0);
        a2 = float((1 - al / A) / a0);
    }
    void highShelf(double sr, float f, float g) {
        double A = std::pow(10.0, g / 40.0), w = 2.0 * 3.14159265358979323846 * f / sr;
        double al = std::sin(w) / 2.0 * std::sqrt(2.0), cw = std::cos(w);
        double sq = 2.0 * std::sqrt(A) * al;
        double a0 = (A + 1) - (A - 1) * cw + sq;
        b0 = float(A * ((A + 1) + (A - 1) * cw + sq) / a0);
        b1 = float(-2 * A * ((A - 1) + (A + 1) * cw) / a0);
        b2 = float(A * ((A + 1) + (A - 1) * cw - sq) / a0);
        a1 = float(2 * ((A - 1) - (A + 1) * cw) / a0);
        a2 = float(((A + 1) - (A - 1) * cw - sq) / a0);
    }
    void lowShelf(double sr, float f, float g) {
        double A = std::pow(10.0, g / 40.0), w = 2.0 * 3.14159265358979323846 * f / sr;
        double al = std::sin(w) / 2.0 * std::sqrt(2.0), cw = std::cos(w);
        double sq = 2.0 * std::sqrt(A) * al;
        double a0 = (A + 1) + (A - 1) * cw + sq;
        b0 = float(A * ((A + 1) - (A - 1) * cw + sq) / a0);
        b1 = float(2 * A * ((A - 1) - (A + 1) * cw) / a0);
        b2 = float(A * ((A + 1) - (A - 1) * cw - sq) / a0);
        a1 = float(-2 * ((A - 1) + (A + 1) * cw) / a0);
        a2 = float(((A + 1) + (A - 1) * cw - sq) / a0);
    }
    void highPass(double sr, float f, float q = 0.7071f) {
        double w = 2.0 * 3.14159265358979323846 * f / sr, al = std::sin(w) / (2.0 * q), cw = std::cos(w);
        double a0 = 1.0 + al;
        b0 = float(((1 + cw) / 2) / a0); b1 = float(-(1 + cw) / a0); b2 = b0;
        a1 = float(-2 * cw / a0); a2 = float((1 - al) / a0);
    }
    void bandPass(double sr, float f, float q = 1.0f) {
        double w = 2.0 * 3.14159265358979323846 * f / sr, al = std::sin(w) / (2.0 * q), cw = std::cos(w);
        double a0 = 1.0 + al;
        b0 = float(al / a0); b1 = 0; b2 = float(-al / a0);
        a1 = float(-2 * cw / a0); a2 = float((1 - al) / a0);
    }
};

// ---- Correction (same teaching numbers as Polisher) ----------------------
struct Correction {
    float bodyDb = 0, mudDb = 0, boxDb = 0, harshDb = 0;
    float presenceDb = 0, airDb = 0, deEssDb = 0;
    float compThreshDb = -18.0f, compRatio = 1.0f;
    float makeupDb = 0, inputRmsDb = -60.0f;
    bool learned = false;
};
inline Correction zeroCorrection() { return Correction{}; }

// LEARN analyser: 8 bands on the VOCAL ESTIMATE only (music already pushed
// back), voiced frames only, long learn — 16 s of voiced audio, same as
// Pro Mic. Silence between phrases does not count toward the clock.
struct Analyzer {
    static constexpr int kBands = 8;
    static constexpr float kFreq[kBands]  = {125, 250, 500, 1000, 2000, 4000, 8000, 12000};
    static constexpr float kExpect[kBands]= {5, 3.5f, 1.5f, 0, -2, -5, -9, -14};
    static constexpr float kDesire[kBands]= {-0.5f, -1.4f, -1.0f, 0, 0.8f, 2.2f, 1.2f, 2.8f};
    static constexpr double kNeedSeconds = 16.0;

    std::array<Biquad, kBands> bank;
    std::array<double, kBands> energy{};
    double sumSq = 0; long long voiced = 0; double sr = 48000;

    void prepare(double sampleRate) {
        sr = sampleRate;
        for (int i = 0; i < kBands; ++i) bank[i].bandPass(sr, kFreq[i], 1.0f);
        clear();
    }
    void clear() { energy.fill(0); sumSq = 0; voiced = 0; for (auto& b : bank) b.reset(); }
    bool feed(float x) {
        std::array<float, kBands> y;
        for (int i = 0; i < kBands; ++i) y[i] = bank[i].process(x);
        if (std::abs(x) < dbToLin(-45.0f)) return false;
        for (int i = 0; i < kBands; ++i) energy[i] += double(y[i]) * y[i];
        sumSq += double(x) * x; ++voiced;
        return voiced >= (long long)(sr * kNeedSeconds);
    }
    double progress() const {
        return clampf(float(voiced / std::max(1.0, sr * kNeedSeconds)), 0.0f, 1.0f);
    }
    Correction finish() const {
        Correction c = zeroCorrection();
        if (voiced < (long long)(sr * 2.0)) return c; // not enough voice: honest zero
        std::array<float, kBands> dev;
        float ref = linToDb(float(std::sqrt(energy[3] / double(voiced))));
        for (int i = 0; i < kBands; ++i)
            dev[i] = (linToDb(float(std::sqrt(energy[i] / double(voiced)))) - ref) - kExpect[i];
        auto cutStrong = [&](int i, float cap) {
            float excess = dev[i] - kDesire[i];
            float f = excess > 1.5f ? 1.05f : 0.6f;
            return clampf(-f * excess, -cap, 1.5f);
        };
        auto boostStrong = [&](int i, float base, float cap) {
            float deficit = kDesire[i] - dev[i];
            float f = deficit > 1.0f ? 0.95f : 0.6f;
            return clampf(base + f * deficit, -0.5f, cap);
        };
        c.bodyDb = cutStrong(0, 3.5f);
        c.mudDb = cutStrong(1, 7.0f);
        c.boxDb = cutStrong(2, 5.5f);
        c.presenceDb = boostStrong(5, 1.4f, 5.0f);
        c.harshDb = clampf(-1.7f * (dev[5] - dev[4]) - 0.5f, -6.0f, 0.0f);
        c.presenceDb = clampf(c.presenceDb + 0.45f * c.harshDb, 0.0f, 5.0f);
        c.airDb = boostStrong(7, 2.4f, 6.5f);
        c.deEssDb = clampf(3.0f + 0.8f * (dev[6] - dev[5]), 1.5f, 7.0f);
        c.inputRmsDb = linToDb(float(std::sqrt(sumSq / double(voiced))));
        c.compThreshDb = clampf(c.inputRmsDb + 4.0f, -30.0f, -8.0f);
        c.compRatio = 2.5f;
        c.makeupDb = makeupForRmsDb(c.inputRmsDb);
        c.learned = true;
        return c;
    }
};

// ---- Vocal extractor: centre-dominance spectral mask ---------------------
// STFT 2048 / hop 512. Per bin: mid = (L+R)/2 carries the centre vocal,
// side = (L-R)/2 carries wide music. Mask keeps bins where mid dominates
// side inside the vocal band, with temporal smoothing so it does not
// chatter. Output is the polished-vocal path; the processor blends it
// against the dry mix by PRO amount so the beat is never destroyed at
// low settings — at PRO sweet spot the vocal sits right and clean on top.
struct VocalExtractor {
    static constexpr int kFft = 2048, kHop = 512;
    double sr = 48000;
    std::vector<float> inL, inR, outAcc, winSum, window;
    std::vector<float> maskSmooth;
    int writePos = 0, readPos = 0, filled = 0;
    static constexpr int kBuf = 16384;

    void prepare(double sampleRate) {
        sr = sampleRate;
        inL.assign(kBuf, 0); inR.assign(kBuf, 0);
        outAcc.assign(kBuf, 0); winSum.assign(kBuf, 0);
        window.resize(kFft);
        for (int i = 0; i < kFft; ++i)
            window[i] = 0.5f - 0.5f * std::cos(2.0f * float(3.14159265358979323846) * i / (kFft - 1));
        maskSmooth.assign(kFft / 2 + 1, 0.0f);
        writePos = readPos = filled = 0;
    }
    int latency() const { return kFft; }

    static void fft(std::vector<std::complex<float>>& a, bool inverse) {
        int n = (int)a.size();
        for (int i = 1, j = 0; i < n; ++i) {
            int bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(a[i], a[j]);
        }
        for (int len = 2; len <= n; len <<= 1) {
            float ang = 2.0f * float(3.14159265358979323846) / len * (inverse ? 1.0f : -1.0f);
            std::complex<float> wlen(std::cos(ang), std::sin(ang));
            for (int i = 0; i < n; i += len) {
                std::complex<float> w(1, 0);
                for (int k = 0; k < len / 2; ++k) {
                    auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wlen;
                }
            }
        }
        if (inverse) for (auto& v : a) v /= float(n);
    }

    // Vocal-band weight: words live ~120 Hz–8 kHz; below/above is music.
    float bandWeight(float freq) const {
        if (freq < 90.0f) return 0.05f;
        if (freq < 160.0f) return 0.05f + 0.95f * (freq - 90.0f) / 70.0f;
        if (freq <= 8000.0f) return 1.0f;
        if (freq >= 12000.0f) return 0.15f;
        return 1.0f - 0.85f * (freq - 8000.0f) / 4000.0f;
    }

    void processFrame(int start) {
        std::vector<std::complex<float>> L(kFft), R(kFft);
        for (int i = 0; i < kFft; ++i) {
            int idx = (start + i) % kBuf;
            L[i] = inL[idx] * window[i];
            R[i] = inR[idx] * window[i];
        }
        fft(L, false); fft(R, false);
        std::vector<std::complex<float>> V(kFft);
        for (int k = 0; k <= kFft / 2; ++k) {
            auto mid = 0.5f * (L[k] + R[k]);
            auto side = 0.5f * (L[k] - R[k]);
            float m = std::abs(mid), s = std::abs(side);
            float dominance = (m * m) / (m * m + 2.5f * s * s + 1.0e-12f);
            float freq = float(k) * float(sr) / kFft;
            float target = std::pow(dominance, 1.5f) * bandWeight(freq);
            float& sm = maskSmooth[k];
            sm += (target > sm ? 0.45f : 0.18f) * (target - sm); // fast open, slow close
            V[k] = mid * sm * 2.0f; // mid was halved; vocal back to full level
            if (k > 0 && k < kFft / 2) V[kFft - k] = std::conj(V[k]);
        }
        fft(V, true);
        for (int i = 0; i < kFft; ++i) {
            int idx = (start + i) % kBuf;
            outAcc[idx] += V[i].real() * window[i];
            winSum[idx] += window[i] * window[i];
        }
    }

    // Push one stereo sample, pull one vocal-estimate sample (latency kFft).
    float processSample(float l, float r) {
        inL[writePos] = l; inR[writePos] = r;
        writePos = (writePos + 1) % kBuf;
        ++filled;
        if (filled >= kFft && (filled - kFft) % kHop == 0)
            processFrame((writePos - kFft + kBuf) % kBuf);
        float out = 0.0f;
        if (filled > kFft) {
            int idx = (writePos - kFft - 1 + kBuf * 2) % kBuf;
            float w = winSum[idx];
            out = w > 1.0e-4f ? outAcc[idx] / w : 0.0f;
            outAcc[idx] = 0; winSum[idx] = 0;
        }
        return out;
    }
};

// ---- Polisher stage on the vocal estimate --------------------------------
struct PolisherStage {
    double sr = 48000;
    Correction corr = zeroCorrection(), corrCur = zeroCorrection();
    float amount = 0, amountCur = 0, mixCur = 0;
    Biquad filt[7], filtTgt[7], deEssBand, deEssTgt;
    float compEnv = 0, deEssEnv = 0, gainSmooth = 1.0f;
    bool resetPending = false;

    void prepare(double sampleRate) { sr = sampleRate; resetState(); snap(); }
    void resetState() {
        for (auto& f : filt) f.reset();
        deEssBand.reset(); compEnv = deEssEnv = 0; gainSmooth = 1.0f;
        resetPending = false;
    }
    void snap() {
        corrCur = corr; amountCur = amount;
        mixCur = clampf(amount / 0.05f, 0.0f, 1.0f);
        rebuild();
        for (int i = 0; i < 7; ++i) copyCoeffs(filt[i], filtTgt[i]);
        copyCoeffs(deEssBand, deEssTgt);
    }
    static void copyCoeffs(Biquad& d, const Biquad& s) {
        d.b0 = s.b0; d.b1 = s.b1; d.b2 = s.b2; d.a1 = s.a1; d.a2 = s.a2;
    }
    void rebuild() {
        float a = std::pow(amount, 0.7f);
        filtTgt[0].highPass(sr, 70.0f);
        filtTgt[1].lowShelf(sr, 120.0f, corr.bodyDb * a);
        filtTgt[2].peaking(sr, 260.0f, 1.25f, corr.mudDb * a);
        filtTgt[3].peaking(sr, 500.0f, 1.3f, corr.boxDb * a);
        filtTgt[4].peaking(sr, 3200.0f, 1.4f, corr.harshDb * a);
        filtTgt[5].peaking(sr, 4500.0f, 0.9f, corr.presenceDb * a);
        filtTgt[6].highShelf(sr, 12000.0f, corr.airDb * a);
        deEssTgt.bandPass(sr, 7500.0f, 0.8f);
    }
    void setAmount(float a) {
        a = clampf(a, 0.0f, 1.0f);
        if (std::abs(a - amount) > 1.0e-6f) { amount = a; rebuild(); }
    }
    void setCorrection(const Correction& c) { corr = c; rebuild(); }
    float appliedMakeupDb() const { return corrCur.makeupDb * makeupScale(amountCur); }

    // Mono vocal in -> polished mono vocal out. Caller blends with dry mix.
    float processSample(float dry) {
        const float k = 1.0f - std::exp(-1.0f / (0.030f * float(sr)));
        amountCur += k * (amount - amountCur);
        auto lerpF = [&](float& cur, float tgt) { cur += k * (tgt - cur); };
        lerpF(corrCur.mudDb, corr.mudDb); lerpF(corrCur.boxDb, corr.boxDb);
        lerpF(corrCur.presenceDb, corr.presenceDb); lerpF(corrCur.airDb, corr.airDb);
        lerpF(corrCur.bodyDb, corr.bodyDb); lerpF(corrCur.deEssDb, corr.deEssDb);
        lerpF(corrCur.harshDb, corr.harshDb); lerpF(corrCur.makeupDb, corr.makeupDb);
        lerpF(corrCur.compThreshDb, corr.compThreshDb);
        lerpF(corrCur.compRatio, corr.compRatio);
        if (resetPending && amountCur < 0.01f) resetState();
        const float mixTarget = clampf(amount / 0.05f, 0.0f, 1.0f);
        const float kMix = 1.0f - std::exp(-1.0f / (0.008f * float(sr)));
        mixCur += kMix * (mixTarget - mixCur);
        if (amountCur <= 0.0001f && amount <= 0.0001f && mixCur <= 0.0001f) {
            resetState();
            return dry; // ZERO/A: bit-untouched
        }
        for (int i = 0; i < 7; ++i) {
            auto& b = filt[i]; const auto& t = filtTgt[i];
            b.b0 += k * (t.b0 - b.b0); b.b1 += k * (t.b1 - b.b1);
            b.b2 += k * (t.b2 - b.b2); b.a1 += k * (t.a1 - b.a1);
            b.a2 += k * (t.a2 - b.a2);
        }
        copyCoeffsSmooth(deEssBand, deEssTgt, k);
        float x = dry;
        for (auto& f : filt) x = f.process(x);
        float sib = std::abs(deEssBand.process(x));
        const float dAtk = std::exp(-1.0f / (0.001f * float(sr)));
        const float dRel = std::exp(-1.0f / (0.060f * float(sr)));
        deEssEnv = sib > deEssEnv ? dAtk * deEssEnv + (1 - dAtk) * sib
                                  : dRel * deEssEnv + (1 - dRel) * sib;
        float over = linToDb(deEssEnv) - (corrCur.compThreshDb + 6.0f);
        float deGainDb = over > 0 ? -std::min(corrCur.deEssDb * amountCur, over * 0.7f) : 0.0f;
        const float atk = std::exp(-1.0f / (0.005f * float(sr)));
        const float rel = std::exp(-1.0f / (0.120f * float(sr)));
        float peak = std::abs(x);
        compEnv = peak > compEnv ? atk * compEnv + (1 - atk) * peak
                                 : rel * compEnv + (1 - rel) * peak;
        float envDb = linToDb(compEnv);
        float grDb = envDb > corrCur.compThreshDb
            ? -(envDb - corrCur.compThreshDb) * (1.0f - 1.0f / std::max(1.0f, corrCur.compRatio)) * amountCur
            : 0.0f;
        float target = dbToLin(grDb + deGainDb + corrCur.makeupDb * makeupScale(amountCur));
        gainSmooth = 0.995f * gainSmooth + 0.005f * target;
        float y = x * gainSmooth;
        const float ceilLin = dbToLin(-1.0f);
        if (std::abs(y) > ceilLin)
            y = std::copysign(std::min(0.98f, ceilLin + (std::abs(y) - ceilLin) * 0.05f), y);
        return clampf(dry * (1.0f - mixCur) + y * mixCur, -1.0f, 1.0f);
    }
    static void copyCoeffsSmooth(Biquad& b, const Biquad& t, float k) {
        b.b0 += k * (t.b0 - b.b0); b.b1 += k * (t.b1 - b.b1);
        b.b2 += k * (t.b2 - b.b2); b.a1 += k * (t.a1 - b.a1);
        b.a2 += k * (t.a2 - b.a2);
    }
};

} // namespace mp3pol
