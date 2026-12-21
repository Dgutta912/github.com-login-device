// GUTTA PRO MIC — original DSP. One knob + LEARN.
// LEARN listens to the voice/room/mic in front of it (built around a home
// cardioid condenser like the sE X1 A) and computes a capped correction
// toward a bright, forward, airy professional-studio vocal character:
// controlled low-mids, forward presence, open air, tamed sibilance,
// gentle levelling. No third-party microphone is modelled, named, or
// claimed; the target is a generic character curve and the correction is
// measured from the actual take, so it adapts to any voice/song/room.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace promic {

inline float clampf(float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); }
inline float dbToLin(float db) { return std::pow(10.0f, db / 20.0f); }
inline float linToDb(float lin) { return 20.0f * std::log10(std::max(lin, 1.0e-9f)); }

// RBJ biquad, transposed direct form II.
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    float process(float x) {
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void setPeaking(double sr, float freq, float q, float gainDb) {
        double A = std::pow(10.0, gainDb / 40.0);
        double w = 2.0 * 3.141592653589793 * freq / sr;
        double alpha = std::sin(w) / (2.0 * q), cw = std::cos(w);
        double a0 = 1.0 + alpha / A;
        b0 = float((1.0 + alpha * A) / a0); b1 = float(-2.0 * cw / a0);
        b2 = float((1.0 - alpha * A) / a0); a1 = float(-2.0 * cw / a0);
        a2 = float((1.0 - alpha / A) / a0);
    }
    void setHighShelf(double sr, float freq, float gainDb) {
        double A = std::pow(10.0, gainDb / 40.0);
        double w = 2.0 * 3.141592653589793 * freq / sr;
        double alpha = std::sin(w) / 2.0 * std::sqrt(2.0), cw = std::cos(w);
        double sq = 2.0 * std::sqrt(A) * alpha;
        double a0 = (A + 1.0) - (A - 1.0) * cw + sq;
        b0 = float(A * ((A + 1.0) + (A - 1.0) * cw + sq) / a0);
        b1 = float(-2.0 * A * ((A - 1.0) + (A + 1.0) * cw) / a0);
        b2 = float(A * ((A + 1.0) + (A - 1.0) * cw - sq) / a0);
        a1 = float(2.0 * ((A - 1.0) - (A + 1.0) * cw) / a0);
        a2 = float(((A + 1.0) - (A - 1.0) * cw - sq) / a0);
    }
    void setLowShelf(double sr, float freq, float gainDb) {
        double A = std::pow(10.0, gainDb / 40.0);
        double w = 2.0 * 3.141592653589793 * freq / sr;
        double alpha = std::sin(w) / 2.0 * std::sqrt(2.0), cw = std::cos(w);
        double sq = 2.0 * std::sqrt(A) * alpha;
        double a0 = (A + 1.0) + (A - 1.0) * cw + sq;
        b0 = float(A * ((A + 1.0) - (A - 1.0) * cw + sq) / a0);
        b1 = float(2.0 * A * ((A - 1.0) - (A + 1.0) * cw) / a0);
        b2 = float(A * ((A + 1.0) - (A - 1.0) * cw - sq) / a0);
        a1 = float(-2.0 * ((A - 1.0) + (A + 1.0) * cw) / a0);
        a2 = float(((A + 1.0) + (A - 1.0) * cw - sq) / a0);
    }
    void setHighPass(double sr, float freq, float q = 0.7071f) {
        double w = 2.0 * 3.141592653589793 * freq / sr;
        double alpha = std::sin(w) / (2.0 * q), cw = std::cos(w);
        double a0 = 1.0 + alpha;
        b0 = float(((1.0 + cw) / 2.0) / a0); b1 = float((-(1.0 + cw)) / a0);
        b2 = b0; a1 = float(-2.0 * cw / a0); a2 = float((1.0 - alpha) / a0);
    }
    void setBandPass(double sr, float freq, float q = 1.0f) { // constant 0 dB peak gain
        double w = 2.0 * 3.141592653589793 * freq / sr;
        double alpha = std::sin(w) / (2.0 * q), cw = std::cos(w);
        double a0 = 1.0 + alpha;
        b0 = float(alpha / a0); b1 = 0; b2 = float(-alpha / a0);
        a1 = float(-2.0 * cw / a0); a2 = float((1.0 - alpha) / a0);
    }
};

// What LEARN decided. All dB, all capped — teaching numbers, shown on face.
struct Correction {
    float mudDb = 0;      // ~250 Hz peaking (proximity / room build-up)
    float boxDb = 0;      // ~500 Hz peaking (boxiness)
    float presenceDb = 0; // ~4 kHz peaking (forward, sits in the beat)
    float airDb = 0;      // 12 kHz high shelf (open top, expensive sheen)
    float bodyDb = 0;     // 150 Hz low shelf (chest, kept under control)
    float deEssDb = 0;    // max dynamic cut 6-9 kHz, >= 0
    float harshDb = 0;    // ~3.2 kHz peaking, <= 0 (harshness/squeak control)
    float compThreshDb = -18.0f;
    float compRatio = 2.5f;
    float makeupDb = 0;   // readout: calculated tracker lift (never hard +6.8)
    float gainCompDb = 0; // hidden EQ/comp net pay-back, not readout
    float inputRmsDb = -60.0f;
    bool learned = false;
};

// v1.0.9 gain tracker: LEARN reads the vocal level actually in
// front of Da Polisher (last in the vocal chain, so upstream
// Century Tube / 1176 / LA-2A moves are already in the read) and
// makeup tracks it 1:1 to a -6.9 dB voiced-RMS landing at the
// PRO 65 sweet spot: vocal -13.7 -> +6.8, vocal -12.0 -> +5.1,
// both land -6.9. Re-LEARN after any chain/vocal change re-reads
// fresh (arm clears the analyser). Caps only stop absurd reads:
// exact landing for voiced RMS -21.9..-0.9 dB. Whole-mix guard
// keeps the v1.0.8 applied-at-sweet-spot lift, never the tracker:
// a finished mix must not be landed like a vocal.
inline float makeupForRmsDb(float inputRmsDb, bool vocalGuard = false) {
    if (vocalGuard)
        return clampf(-11.0f - inputRmsDb, 0.0f, 9.0f) * 0.65f * 0.65f
             + 4.6f * 0.65f; // v1.0.8 stored x 0.65 = same applied lift
    return clampf(-6.9f - inputRmsDb, -6.0f, 15.0f);
}
// Makeup is the level landing, not a volume knob: it reaches the
// full tracked value at the PRO 65 sweet spot and holds there to
// PRO 100 (EQ/comp polish keeps rising, landing does not blow up).
// Below 65 it scales down with PRO; A/ZERO (amount 0) = no makeup.
inline float makeupScale(float amount) {
    return clampf(amount / 0.65f, 0.0f, 1.0f);
}

// v1.0.7 SMART P0: fresh = ZERO exactly. Pre-LEARN correction is all
// zero (no default character hiding under a green B); LEARN replaces
// it with measured numbers, ZERO returns here.
inline Correction defaultCorrection() {
    Correction c; // every dB field 0, learned=false
    c.compThreshDb = -18.0f; c.compRatio = 1.0f; // ratio 1 = no levelling
    return c;
}

// LEARN analyser: 8-band filter bank on the mono sum, voiced frames only.
// No allocation; safe on the audio thread.
struct Analyzer {
    static constexpr int kBands = 8;
    static constexpr float kFreq[kBands] = {125, 250, 500, 1000, 2000, 4000, 8000, 12000};
    // Expected band level (dB re 1 kHz) for a typical sung/rapped voice on a
    // neutral home condenser. Deviation from this is what we correct.
    static constexpr float kExpected[kBands] = {5, 3.5f, 1.5f, 0, -2, -5, -9, -14};
    // Desired deviation: a little leaner low-mids, a little more presence/air
    // than neutral — the bright pro-studio character, in generic terms.
    static constexpr float kDesired[kBands] = {-0.5f, -1.4f, -1.0f, 0, 0.8f, 2.2f, 1.2f, 2.8f};

    std::array<Biquad, kBands> bank;
    std::array<double, kBands> energy{};
    double sumSq = 0; long long voiced = 0; double sr = 48000; float peakLin = 0;
    float gateLin = dbToLin(-45.0f);

    void prepare(double sampleRate) {
        sr = sampleRate;
        for (int i = 0; i < kBands; ++i) bank[i].setBandPass(sr, kFreq[i], 1.0f);
        clear();
    }
    void clear() { energy.fill(0); sumSq = 0; voiced = 0; peakLin = 0; for (auto& b : bank) b.reset(); }

    // Feed one mono sample. Returns true when enough voiced audio collected.
    bool feed(float x, double needSeconds = 16.0) {
        std::array<float, kBands> y;
        for (int i = 0; i < kBands; ++i) y[i] = bank[i].process(x);
        if (std::abs(x) < gateLin) return false; // silence / between phrases: don't learn
        for (int i = 0; i < kBands; ++i) energy[i] += double(y[i]) * y[i];
        sumSq += double(x) * x; ++voiced; peakLin = std::max(peakLin, std::abs(x));
        return voiced >= (long long)(sr * needSeconds);
    }
    double progress(double needSeconds = 16.0) const {
        return clampf(float(voiced / std::max(1.0, sr * needSeconds)), 0.0f, 1.0f);
    }

    // v1.0.8 vocal-only guard: whole-mix/beat reads (canonical src
    // mixbus or wide-stereo non-vocal, decided by the processor from
    // the shared canonical measure) must not saturate the harsh/air
    // floors the way a vocal correction can. Guard caps only those
    // floors; a vocal read (guard=false) is byte-for-byte the v1.0.7
    // numbers. Solo = chain: guard reads this plugin's own input.
    Correction finish(bool vocalGuard = false) const {
        Correction c = defaultCorrection();
        if (voiced < (long long)(sr * 2.0)) return c; // not enough voice: stay honest
        std::array<float, kBands> dev;
        float ref = linToDb(float(std::sqrt(energy[3] / double(voiced))));
        for (int i = 0; i < kBands; ++i) {
            float bandDb = linToDb(float(std::sqrt(energy[i] / double(voiced))));
            dev[i] = (bandDb - ref) - kExpected[i];
        }
        auto fix = [&](int i, float cap) {
            return clampf(0.7f * (kDesired[i] - dev[i]), -cap, cap);
        };
        // Da Polisher correction: firmer de-mud/de-box + clarity/air than
        // v1.0.1 (Gutta A/B: still muddy) ONLY where measured excess/deficit
        // is real; near-target bands move gently so clean takes stay full.
        auto cutStrong = [&](int i, float cap, float fHi = 1.05f) {
            float excess = dev[i] - kDesired[i];
            float f = excess > 1.0f ? fHi : 0.6f;
            return clampf(-f * excess, -cap, 1.5f);
        };
        auto boostStrong = [&](int i, float base, float cap) {
            float deficit = kDesired[i] - dev[i];
            float f = deficit > 1.0f ? 0.95f : 0.6f;
            return clampf(base + f * deficit, -0.5f, cap);
        };
        c.bodyDb     = cutStrong(0, 3.5f);
        c.mudDb      = cutStrong(1, 7.5f, 1.18f); // mud OUT (Gutta 2026-12-20: still muddy)
        c.boxDb      = cutStrong(2, 6.0f, 1.15f);
        c.presenceDb = boostStrong(5, 1.4f, 5.0f);
        // Harshness/squeak: 4 kHz hot vs 2 kHz -> narrow 3.2 kHz cut, so
        // presence/air can polish without turning brittle. Any voice.
        c.harshDb = clampf(-1.7f * (dev[5] - dev[4]) - 0.5f, -6.0f, 0.0f);
        c.presenceDb = clampf(c.presenceDb + 0.45f * c.harshDb, 0.0f, 5.0f);
        c.airDb      = boostStrong(7, 2.4f, 6.5f);
        // Sibilance: 8 kHz hotter than expected vs presence -> deeper de-ess.
        float sib = dev[6] - dev[5];
        c.deEssDb = clampf(3.0f + 0.8f * sib, 1.5f, 7.0f);
        c.inputRmsDb = linToDb(float(std::sqrt(sumSq / double(voiced))));
        c.compThreshDb = clampf(c.inputRmsDb + 4.0f, -30.0f, -8.0f);
        c.compRatio = 2.5f;
        if (vocalGuard) {
            // Not a vocal in front of it: gentle, no floor saturation.
            c.harshDb = clampf(c.harshDb, -2.5f, 0.0f);
            c.airDb = clampf(c.airDb, 0.0f, 2.5f);
            c.presenceDb = clampf(c.presenceDb, 0.0f, 2.5f);
        }
        // v1.0.10 gain land (Gutta 2026-12-20: clean/EQ right but
        // muddy + going up too loud): tracker total lift stays
        // 1:1 to -6.9 (-12.0 -> +5.1 total, -13.7 -> +6.8 total),
        // but makeup now pays for the EQ's own net gain at the
        // PRO 65 sweet spot (presence/air boosts were stacking on
        // top of full makeup = loud jump past the landing).
        // Cuts land full at 65 (see rebuild), boosts at 0.65^0.7.
        {
            // Measured EQ net for THIS voice: band-energy shares x
            // applied band gains at PRO 65. Mud cuts remove real
            // energy, presence/air add it; makeup pays the net so
            // total lift = tracker, landing holds, no loud jump.
            const float aCut = 1.0f, aBoost = std::pow(0.65f, 0.7f);
            const float bandGain[kBands] = {
                c.bodyDb * aCut, c.mudDb * aCut, c.boxDb * aCut, 0.0f,
                c.harshDb * 0.5f * aCut, c.presenceDb * aBoost,
                c.airDb * 0.6f * aBoost, c.airDb * aBoost};
            double shareSum = 0, netLin = 0;
            for (int i = 0; i < kBands; ++i) shareSum += energy[i];
            if (shareSum > 0)
                for (int i = 0; i < kBands; ++i)
                    netLin += (energy[i] / shareSum)
                            * std::pow(10.0, bandGain[i] / 10.0);
            const float eqNetDb = netLin > 0
                ? clampf(float(10.0 * std::log10(netLin)), -4.0f, 4.0f) : 0.0f;
            // Levelling comp will pull ~this much at the sweet
            // spot; makeup pre-pays it so RMS still lands -6.9.
            const float envDb = linToDb(peakLin) - 2.0f;
            const float overDb = envDb - c.compThreshDb;
            const float grDb = overDb > 0
                ? clampf(-overDb * (1.0f - 1.0f / c.compRatio) * 0.65f,
                         -3.0f, 0.0f) : 0.0f;
            c.makeupDb = makeupForRmsDb(c.inputRmsDb, vocalGuard);
            c.gainCompDb = vocalGuard ? 0.0f : -(eqNetDb + grDb);
        }
        c.learned = true;
        return c;
    }
};

// Stereo processor. amount 0..1 (the one knob). 0 = dry (bit-transparent
// except the safety ceiling). No allocation in process().
struct Processor {
    double sr = 48000;
    Correction corr = defaultCorrection();    // target (what LEARN/ZERO decided)
    Correction corrCur = defaultCorrection(); // smoothed toward target, per block
    float amount = 0.0f;                      // target (PRO x A/B)
    float amountCur = 0.0f;                   // smoothed, ~30 ms ramp (no pop)
    bool stateResetPending = false;
    float mixCur = 0.0f; // per-sample wet/dry crossfade (A/B, ZERO)
    // per-channel filters: hpf, body/undertone, mud, box, harsh, presence, air
    // filt = live coefficients+state; filtTgt = target coefficients.
    // Live coefficients lerp to target PER SAMPLE: no zipper, no step.
    Biquad filt[2][7];
    Biquad filtTgt[2][7];
    Biquad deEssBand[2];
    Biquad deEssTgt[2];
    float compEnv = 0, deEssEnv = 0, gainSmooth = 1.0f;

    void prepare(double sampleRate) {
        sr = sampleRate; resetState(); snapToTarget();
    }
    // ZERO law: filter/comp/de-ess state truly cleared, not just gains.
    void resetState() {
        for (int ch = 0; ch < 2; ++ch) {
            for (int f = 0; f < 7; ++f) filt[ch][f].reset();
            deEssBand[ch].reset();
        }
        compEnv = deEssEnv = 0; gainSmooth = 1.0f;
        stateResetPending = false;
    }
    void requestStateReset() { stateResetPending = true; }
    void snapToTarget() {
        corrCur = corr; amountCur = amount;
        mixCur = clampf(amount / 0.05f, 0.0f, 1.0f);
        rebuild();
        for (int ch = 0; ch < 2; ++ch) {
            for (int f = 0; f < 7; ++f) copyCoeffs(filt[ch][f], filtTgt[ch][f]);
            copyCoeffs(deEssBand[ch], deEssTgt[ch]);
        }
    }
    static void copyCoeffs(Biquad& dst, const Biquad& src) {
        dst.b0 = src.b0; dst.b1 = src.b1; dst.b2 = src.b2;
        dst.a1 = src.a1; dst.a2 = src.a2; // state z1/z2 untouched
    }
    // Target coefficients from target correction/amount. Called only
    // when a target actually changed — never per block by default.
    void rebuild() {
        // v1.0.10: mud/box/body/harsh CUTS reach full measured
        // value at PRO 65 (was 74% = mud left in, then makeup
        // lifted it). Presence/air boosts keep the gradual
        // pow curve so grit/character still rides the knob.
        const float aCut = clampf(amount / 0.65f, 0.0f, 1.0f);
        const float aBoost = std::pow(amount, 0.7f);
        for (int ch = 0; ch < 2; ++ch) {
            filtTgt[ch][0].setHighPass(sr, 70.0f);
            filtTgt[ch][1].setLowShelf(sr, 120.0f, corr.bodyDb * aCut);
            filtTgt[ch][2].setPeaking(sr, 260.0f, 1.25f, corr.mudDb * aCut);
            filtTgt[ch][3].setPeaking(sr, 500.0f, 1.3f, corr.boxDb * aCut);
            filtTgt[ch][4].setPeaking(sr, 3200.0f, 1.4f, corr.harshDb * aCut);
            filtTgt[ch][5].setPeaking(sr, 4500.0f, 0.9f, corr.presenceDb * aBoost);
            filtTgt[ch][6].setHighShelf(sr, 12000.0f, corr.airDb * aBoost);
            deEssTgt[ch].setBandPass(sr, 7500.0f, 0.8f);
        }
    }
    void setAmount(float a) {
        a = clampf(a, 0.0f, 1.0f);
        if (std::abs(a - amount) > 1.0e-6f) { amount = a; rebuild(); }
    }
    void setCorrection(const Correction& c) { corr = c; rebuild(); }
    // The makeup actually applied right now — the face readout shows
    // THIS, measured, never a fixed picture mapping.
    float appliedMakeupDb() const {
        return corrCur.makeupDb * makeupScale(amountCur);
    }

    // in-place stereo (or mono: pass same pointer twice with mono=true)
    void process(float* L, float* R, int n, bool mono = false) {
        // Smooth amount + correction toward targets (~30 ms). A/B flip,
        // ZERO and LEARN-finish all ride this ramp: no step, no pop.
        {
            const float k = 1.0f - std::exp(-float(n) / (0.030f * float(sr)));
            float maxDelta = std::abs(amount - amountCur);
            amountCur += k * (amount - amountCur);
            if (std::abs(amount - amountCur) < 1.0e-4f) amountCur = amount;
            auto lerpF = [&](float& cur, float tgt) {
                maxDelta = std::max(maxDelta, std::abs(tgt - cur));
                cur += k * (tgt - cur);
                if (std::abs(tgt - cur) < 1.0e-4f) cur = tgt;
            };
            lerpF(corrCur.mudDb, corr.mudDb);     lerpF(corrCur.boxDb, corr.boxDb);
            lerpF(corrCur.presenceDb, corr.presenceDb); lerpF(corrCur.airDb, corr.airDb);
            lerpF(corrCur.bodyDb, corr.bodyDb);   lerpF(corrCur.deEssDb, corr.deEssDb);
            lerpF(corrCur.harshDb, corr.harshDb); lerpF(corrCur.makeupDb, corr.makeupDb);
            lerpF(corrCur.gainCompDb, corr.gainCompDb);
            lerpF(corrCur.compThreshDb, corr.compThreshDb);
            lerpF(corrCur.compRatio, corr.compRatio);
            (void)maxDelta;
            if (stateResetPending && amountCur < 0.01f) resetState();
        }
        const float mixTarget = clampf(amount / 0.05f, 0.0f, 1.0f);
        if (amountCur <= 0.0001f && amount <= 0.0001f && mixCur <= 0.0001f) {
            resetState(); // pristine while dry: ZERO truly resets
            return; // A / ZERO / fresh: dry bit-untouched, no ceiling
        }
        const float kCoeff = 1.0f - std::exp(-1.0f / (0.030f * float(sr)));
        const float kMix = 1.0f - std::exp(-1.0f / (0.008f * float(sr)));
        const float atk = std::exp(-1.0f / (0.005f * float(sr)));
        const float rel = std::exp(-1.0f / (0.120f * float(sr)));
        const float dAtk = std::exp(-1.0f / (0.001f * float(sr)));
        const float dRel = std::exp(-1.0f / (0.060f * float(sr)));
        const float ceilLin = dbToLin(-1.0f);
        for (int i = 0; i < n; ++i) {
            // Per-sample coefficient + mix smoothing: A/B, ZERO,
            // LEARN-finish and knob sweeps never step (pop law).
            for (int ch = 0; ch < 2; ++ch) {
                for (int f = 0; f < 7; ++f) {
                    auto& b = filt[ch][f]; const auto& t = filtTgt[ch][f];
                    b.b0 += kCoeff * (t.b0 - b.b0); b.b1 += kCoeff * (t.b1 - b.b1);
                    b.b2 += kCoeff * (t.b2 - b.b2); b.a1 += kCoeff * (t.a1 - b.a1);
                    b.a2 += kCoeff * (t.a2 - b.a2);
                }
                auto& b = deEssBand[ch]; const auto& t = deEssTgt[ch];
                b.b0 += kCoeff * (t.b0 - b.b0); b.b1 += kCoeff * (t.b1 - b.b1);
                b.b2 += kCoeff * (t.b2 - b.b2); b.a1 += kCoeff * (t.a1 - b.a1);
                b.a2 += kCoeff * (t.a2 - b.a2);
            }
            mixCur += kMix * (mixTarget - mixCur);
            if (std::abs(mixTarget - mixCur) < 1.0e-4f) mixCur = mixTarget;
            const float wetMix = mixCur;
            float dryL = L[i], dryR = mono ? L[i] : R[i];
            float x[2] = {dryL, dryR};
            float sib = 0;
            for (int ch = 0; ch < 2; ++ch) {
                for (int f = 0; f < 7; ++f) x[ch] = filt[ch][f].process(x[ch]);
                sib = std::max(sib, std::abs(deEssBand[ch].process(x[ch])));
            }
            // dynamic de-ess: duck the whole signal a touch only on sibilance
            deEssEnv = sib > deEssEnv ? dAtk * deEssEnv + (1 - dAtk) * sib
                                      : dRel * deEssEnv + (1 - dRel) * sib;
            float sibDb = linToDb(deEssEnv);
            float over = sibDb - (corrCur.compThreshDb + 6.0f);
            float deGainDb = over > 0 ? -std::min(corrCur.deEssDb * amountCur, over * 0.7f) : 0.0f;
            // gentle levelling compressor (linked)
            float peak = std::max(std::abs(x[0]), std::abs(x[1]));
            compEnv = peak > compEnv ? atk * compEnv + (1 - atk) * peak
                                     : rel * compEnv + (1 - rel) * peak;
            float envDb = linToDb(compEnv);
            float grDb = envDb > corrCur.compThreshDb
                ? -(envDb - corrCur.compThreshDb) * (1.0f - 1.0f / std::max(1.0f, corrCur.compRatio)) * amountCur : 0.0f;
            float target = dbToLin(grDb + deGainDb
                                   + (corrCur.makeupDb + corrCur.gainCompDb) * makeupScale(amountCur));
            gainSmooth = 0.995f * gainSmooth + 0.005f * target;
            float yL = x[0] * gainSmooth, yR = x[1] * gainSmooth;
            // soft ceiling at -1 dBFS
            auto soft = [&](float v) {
                float a = std::abs(v);
                if (a <= ceilLin) return v;
                return std::copysign(std::min(0.98f, ceilLin + (a - ceilLin) * 0.05f), v);
            };
            L[i] = clampf(dryL * (1.0f - wetMix) + soft(yL) * wetMix, -1.0f, 1.0f);
            if (!mono) R[i] = clampf(dryR * (1.0f - wetMix) + soft(yR) * wetMix, -1.0f, 1.0f);
        }
    }
};

} // namespace promic
