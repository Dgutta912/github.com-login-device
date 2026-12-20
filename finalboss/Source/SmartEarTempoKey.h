#pragma once
#ifndef GUTTA_SMART_EAR_TEMPO_KEY_V3_H
#define GUTTA_SMART_EAR_TEMPO_KEY_V3_H
// GUTTA SMART EAR tempo+key v3 (BENCH ONLY, shared detector).
// One detector for Rescue/Precise/Pressure/Boss/Timer: same header,
// same capture policy, same words. Drop-in for v1 (TempoKey /
// SmartEarTempoKey) and v2 (TempoKeyV2 / SmartEarTempoKeyV2 aliases).
//
// CAPTURE POLICY (agreement law, identical every plugin): pre-processing
// input tap, mono (L+R)/2, anti-alias FIR -> decimate ~11025 Hz, feed
// from LEARN start while playing, hard cap 45 s, min 12 s else UNSURE.
// Words at LEARN finish should use the SAME programme window in every
// plugin (first 25 s recommended: Boss already caps feed at 25 s);
// cross-plugin agreement beyond that is the handshake (below), never
// five separate brains. No DAW BPM. No song-specific answers anywhere:
// every constant below is a stated convention/prior, applied to all.
//
// TEMPO: multi-band onset envelopes (full / low 30-180 / snare-band
// 1500-5000 / chroma-novelty) -> mean-centred unbiased autocorrelation
// -> mild harmonic comb (lag-dominant, subharmonic-penalised; v2 comb
// let dotted/subharmonic members win on multiples alone) + backbeat
// alternation bonus (snare grid even/odd) + disclosed member prior
// (log-normal centre 105 BPM, extra penalty under 70: a convention
// window, evidence can override). Family folding: half/double/dotted
// ratios {1/2,2/3,3/4,1,4/3,3/2,2} are ONE family; implied members
// are scored even if not top candidates, family always shown.
// memberUnsure when member margin < 1.30 or capture halves vote for a
// different member: the chosen member is then a closest guess, words
// say so, never a fake exact. bpmUnsure when family margin < 1.12,
// family score weak, or halves vote outside the family.
// displayBpm is a locked integer (round of refined estimate; handshake
// adoption / lockDisplayBpm hysteresis stop 119/120 word flips).
//
// KEY: per-frame chroma (median+trimmed-mean aggregation, bass-weighted)
// -> Krumhansl-Schmuckler + bass-tonic disambiguation, tuning shift
// searched -30..+30 cents (v2 +-50 let FFT-bin alignment flip roots),
// scored with segment agreement. Capture thirds vote: keyUnsure when
// corr < 0.55, margin < 0.10, segment agreement < 0.5, or chroma peak
// weak. Closest key + alt always shown when unsure.
//
// CONFIDENCE: bpmConf01/memberConf01/keyConf01 are margin/agreement
// mappings in [0,1], NOT calibrated probabilities and NOT proof.
//
// HANDSHAKE: reconcileTempoKey() is the shared adoption rule for
// temp/gutta-bundle-handshake.json. Publisher fields to carry:
// bpm, displayBpm, altBpm, family[], bpmUnsure, memberUnsure,
// bpmConf01, memberConf01, keyRoot, keyMinor, altRoot, altMinor,
// keyUnsure, keyConf01, captureSec, detectorVersion, src, ts, plus
// the existing fingerprint/origRel/postRel guards (caller checks
// fingerprint, passes fingerprintOk). Stale (>6hr/21600 s, v1.0.21 Precise copy), future, self,
// fingerprint-mismatch, or unsure-publisher reads never override a
// confident local read. A confident publisher in the same family (or
// local unsure) is adopted exactly (same displayBpm/words = agreement).
// Confident-but-different family/key = conflict flag + unsure, local
// kept: disagreement is shown, never papered over.
//
// Header-only, no JUCE. feed() audio thread: FIR+decimate+store only,
// no alloc. analyzeBuffer() worker thread with cancel; snapshot()
// message thread. MERGED: capture cap 25 programme s every plugin.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace gutta {

struct TempoKey {
    bool valid = false;
    float bpm = 0, altBpm = 0, bpmConf = 0;   // bpmConf = family margin (v1/v2 compat)
    int displayBpm = 0;                        // locked integer for words/face
    int keyRoot = -1;                          // 0=C .. 11=B
    bool minor = true;
    float keyCorr = 0, keyMargin = 0;
    int altRoot = -1; bool altMinor = true;
    float captureSec = 0;
    float family[6] = {}; int familyN = 0;
    float familyScore = 0, bpmMargin = 0, memberMargin = 0;
    bool bpmUnsure = true, memberUnsure = true, keyUnsure = true;
    int tuningCents = 0;
    float bpmConf01 = 0, memberConf01 = 0, keyConf01 = 0;
    float keySegAgree = 0, memberSegAgree = 0;
    int detectorVersion = 3;
    int source = 0;                            // 0 local, 1 handshake-adopted
    bool conflict = false;                     // confident reads disagreed
    std::string words() const {
        char b[640]; std::string fam;
        for (int i = 0; i < familyN; ++i) { char t[24];
            std::snprintf(t, sizeof t, "%s%d", i ? "/" : "", (int)std::lround(family[i])); fam += t; }
        static const char* n[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        std::string key = keyRoot >= 0 ? std::string(n[keyRoot]) + (minor ? " minor" : " major") : "?";
        std::string alt = altRoot >= 0 ? std::string(n[altRoot]) + (altMinor ? " minor" : " major") : "?";
        const char* mem = memberUnsure ? ", member unsure - half/double/dotted feel is yours" : "";
        const char* conf = conflict ? " Set reads conflict - unsure." : "";
        if (!valid && captureSec < 12) std::snprintf(b, sizeof b, "SMART EAR: BPM/key unsure (capture %.0fs under 12s floor) - estimate, your ear is boss.", captureSec);
        else if (!valid) std::snprintf(b, sizeof b, "SMART EAR: BPM/key unsure (no signal) - estimate, your ear is boss.");
        else if (bpmUnsure && keyUnsure) std::snprintf(b, sizeof b, "SMART EAR: BPM unsure (closest family %s), key unsure (closest %s / %s) - estimate, your ear is boss.%s", fam.c_str(), key.c_str(), alt.c_str(), conf);
        else if (bpmUnsure) std::snprintf(b, sizeof b, "SMART EAR: BPM unsure (closest family %s), key %s (alt %s) - estimate, your ear is boss.%s", fam.c_str(), key.c_str(), alt.c_str(), conf);
        else if (keyUnsure) std::snprintf(b, sizeof b, "SMART EAR: about %d BPM (family %s%s), key unsure (closest %s / %s) - estimate, your ear is boss.%s", displayBpm, fam.c_str(), mem, key.c_str(), alt.c_str(), conf);
        else std::snprintf(b, sizeof b, "SMART EAR: about %d BPM (family %s%s), key %s (alt %s) - estimate, your ear is boss.%s", displayBpm, fam.c_str(), mem, key.c_str(), alt.c_str(), conf);
        return b;
    }
    const char* keyName() const {
        static const char* n[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        return keyRoot >= 0 ? n[keyRoot] : "?";
    }
};
using TempoKeyV2 = TempoKey;

// Display hysteresis: relearn of the same song keeps the same integer
// unless the estimate really moved (>1 BPM). Stops 119/120 flips.
inline int lockDisplayBpm(int prevDisplay, float bpm) {
    if (bpm <= 0) return prevDisplay;
    if (prevDisplay > 0 && std::abs(bpm - (float)prevDisplay) <= 1.0f) return prevDisplay;
    return (int)std::lround(bpm);
}

struct TempoKeyHandshake {
    bool present = false;
    double ts = 0;                 // epoch seconds, publisher clock
    std::string src;               // e.g. "RESCUE"/"PRECISE"/"BOSS"/"TIMER"
    bool fingerprintOk = false;    // caller: origRel/postRel/fingerprint match
    TempoKey read;
};

inline bool sameFamilyBpm(float a, float b) {
    if (a <= 0 || b <= 0) return false;
    double r = a / b;
    static const double ratios[] = {0.5, 2.0/3, 0.75, 1.0, 4.0/3, 1.5, 2.0};
    for (double t : ratios) if (std::abs(r - t) / t < 0.03) return true;
    return false;
}

// Shared adoption rule (P0 documented law): adopt only a sure
// publisher, or when local is unsure and same family; confident
// different-family/key = conflict flag + keep local; unsure never
// overrides confident. Freshness 3600s, fingerprint mandatory.
inline TempoKey reconcileTempoKey(const TempoKey& local, const TempoKeyHandshake& hs,
                                  double nowSec, const char* selfSrc) {
    if (!hs.present || !hs.read.valid || !hs.fingerprintOk) return local;
    if (hs.ts <= 0 || nowSec - hs.ts > 3600.0 || hs.ts - nowSec > 60.0) return local;
    if (selfSrc && hs.src == selfSrc) return local;
    const bool pubSure = !hs.read.bpmUnsure && !hs.read.keyUnsure;
    const bool locSure = local.valid && !local.bpmUnsure && !local.keyUnsure;
    if (locSure && pubSure && !sameFamilyBpm(local.bpm, hs.read.bpm)) {
        TempoKey out = local; out.conflict = true; return out;
    }
    if (!pubSure && locSure) return local;
    if (!pubSure && local.valid && !sameFamilyBpm(local.bpm, hs.read.bpm)) return local;
    TempoKey out = hs.read; out.source = 1; out.conflict = false; return out;
}

class SmartEarTempoKey {
public:
    // MERGED capture (chainfix3 V3 maths + genius3 compat): two
    // preallocated buffers, append-only published count, feed() never
    // allocates/prepares. resetForLearn() switches buffer so a worker
    // snapshot of the old prefix can never be overwritten. Capture
    // cap = first 25 programme seconds in EVERY plugin (words law).
    static constexpr double kCaptureSec = 25.0;
    void prepare(double sampleRate) {
        double nsr = sampleRate > 0 ? sampleRate : 44100.0;
        int ndec = std::max(1, (int)std::lround(nsr / 11025.0));
        double ndsr = nsr / ndec;
        if (!cap[0].empty() && std::abs(ndsr - dsr) < 0.01) { sr = nsr; dec = ndec; return; }
        sr = nsr; dec = ndec; dsr = ndsr;
        size_t capN = (size_t)(kCaptureSec * dsr) + 64;
        cap[0].assign(capN, 0.0f); cap[1].assign(capN, 0.0f);
        count.store(0); active.store(0);
        fir.assign(129, 0.0); double fc = 0.45 * dsr / sr, sum = 0;
        for (int i = 0; i < 129; ++i) { double m = i - 64;
            double sinc = (m == 0) ? 2 * fc : std::sin(2 * 3.14159265358979323846 * fc * m) / (3.14159265358979323846 * m);
            fir[i] = sinc * (0.54 - 0.46 * std::cos(2 * 3.14159265358979323846 * i / 128.0)); sum += fir[i]; }
        for (auto& v : fir) v /= sum;
        ring.assign(129, 0.0f); ringPos = 0; phase = 0;
    }
    void reset() { resetForLearn(); }
    void resetForLearn() {
        int a = active.load(std::memory_order_relaxed);
        active.store(a ^ 1, std::memory_order_relaxed);
        count.store(0, std::memory_order_release);
        std::fill(ring.begin(), ring.end(), 0.0f); ringPos = 0; phase = 0;
    }
    void feed(float mono) {
        if (ring.empty() || cap[0].empty()) return; // never prepare on audio thread
        ring[ringPos] = mono; ringPos = (ringPos + 1) % 129;
        if (++phase < dec) return; phase = 0;
        size_t n = count.load(std::memory_order_relaxed);
        if (n >= (size_t)(kCaptureSec * dsr) || n >= cap[0].size()) return;
        double acc = 0; int idx = ringPos - 1; if (idx < 0) idx += 129;
        for (int i = 0; i < 129; ++i) { acc += fir[i] * ring[idx]; if (--idx < 0) idx += 129; }
        cap[active.load(std::memory_order_relaxed)][n] = (float)acc;
        count.store(n + 1, std::memory_order_release); // publish after write
    }
    void feedBlock(const float* l, const float* r, int n) {
        for (int i = 0; i < n; ++i) feed(r ? 0.5f * (l[i] + r[i]) : l[i]);
    }
    size_t size() const { return count.load(std::memory_order_acquire); }
    double decimatedRate() const { return dsr; }
    double captureSec() const { return dsr > 0 ? (double)size() / dsr : 0.0; }
    // Message thread: copy the published immutable prefix. Audio may
    // append beyond it or reset to the other buffer; neither touches
    // the prefix being copied.
    std::vector<float> snapshot() const {
        size_t n = size();
        const auto& b = cap[active.load(std::memory_order_acquire)];
        if (n > b.size()) n = b.size();
        return std::vector<float>(b.begin(), b.begin() + (long)n);
    }

    TempoKey analyze(const std::atomic<bool>* cancel = nullptr, size_t maxCount = 0) const {
        auto snap = snapshot();
        size_t n = maxCount > 0 ? std::min(maxCount, snap.size()) : snap.size();
        return analyzeBuffer(snap.data(), n, dsr, cancel);
    }
    static TempoKey analyzeBuffer(const float* buf, size_t bufSize, double dsr,
                                  const std::atomic<bool>* cancel = nullptr) {
        TempoKey out;
        out.captureSec = (float)(bufSize / dsr);
        if (out.captureSec < 12.0f) return out;
        double rms = 0; for (size_t vi = 0; vi < bufSize; ++vi) { float v = buf[vi]; rms += (double)v * v; }
        rms = std::sqrt(rms / std::max<size_t>(1, bufSize));
        if (rms < 1e-5) return out;                    // silence: unsure, never fake
        const int N = 2048, hop = 256;
        if ((int)bufSize < N + hop * 200) return out;
        int frames = ((int)bufSize - N) / hop;
        int bins = N / 2 + 1;
        std::vector<float> mag((size_t)frames * bins);
        std::vector<std::complex<double>> fft(N);
        std::vector<double> win(N);
        for (int i = 0; i < N; ++i) win[i] = 0.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * i / (N - 1));
        for (int f = 0; f < frames; ++f) {
            if (cancel && (f & 63) == 0 && cancel->load(std::memory_order_relaxed)) return out;
            for (int i = 0; i < N; ++i) fft[i] = buf[(size_t)f * hop + i] * win[i];
            fftInPlace(fft);
            for (int b = 0; b < bins; ++b) mag[(size_t)f * bins + b] = (float)std::abs(fft[b]);
        }
        { double ss = 0; for (float v : mag) ss += (double)v * v;   // gain invariance
          double m = std::sqrt(ss / std::max<size_t>(1, mag.size()));
          if (m > 0) for (auto& v : mag) v = (float)(v / m); }
        double fps = dsr / hop;
        // ---- frame chroma per tuning shift + envelopes ----
        static const int shifts[7] = {-30,-20,-10,0,10,20,30};
        // chroma[shift][pc*frames+f], bass likewise
        std::vector<double> chroma((size_t)7 * 12 * frames, 0.0), bassCh((size_t)7 * 12 * frames, 0.0);
        struct BinW { int pc[7]; double w[7]; bool bass; bool use; };
        std::vector<BinW> bw(bins);
        for (int b = 0; b < bins; ++b) {
            double fr = b * dsr / N; bw[b].use = (fr >= 55 && fr <= 4200); bw[b].bass = fr < 220;
            if (!bw[b].use) continue;
            double fw = fr > 110 ? 1.0 / (1.0 + std::log2(fr / 110.0)) : 1.0;
            for (int s = 0; s < 7; ++s) {
                double midi = 69 + 12 * std::log2(fr / 440.0) - shifts[s] / 100.0;
                int pc = ((int)std::lround(midi)) % 12; if (pc < 0) pc += 12;
                double dev = std::abs(midi - std::lround(midi));
                bw[b].pc[s] = pc;
                bw[b].w[s] = std::exp(-0.5 * std::pow(dev / 0.35, 2)) * fw;
            }
        }
        for (int f = 0; f < frames; ++f)
            for (int b = 0; b < bins; ++b) {
                if (!bw[b].use) continue;
                double pw = (double)mag[(size_t)f * bins + b] * mag[(size_t)f * bins + b];
                for (int s = 0; s < 7; ++s) {
                    chroma[((size_t)s * 12 + bw[b].pc[s]) * frames + f] += bw[b].w[s] * pw;
                    if (bw[b].bass) bassCh[((size_t)s * 12 + bw[b].pc[s]) * frames + f] += bw[b].w[s] * pw;
                }
            }
        // envelopes: full / low / snare flux + chroma novelty (shift 0)
        std::vector<double> envFull, envLow, envSnr, envChr;
        {
            std::vector<double> flux(frames - 1, 0), lowF(frames - 1, 0), snrF(frames - 1, 0);
            for (int f = 1; f < frames; ++f) {
                double sFull = 0, sLow = 0, sSnr = 0;
                for (int b = 0; b < bins; ++b) {
                    double d = std::log1p(20.0 * mag[(size_t)f * bins + b])
                             - std::log1p(20.0 * mag[(size_t)(f - 1) * bins + b]);
                    if (d <= 0) continue;
                    double fr = b * dsr / N;
                    sFull += d;
                    if (fr >= 30 && fr < 180) sLow += d;
                    if (fr >= 1500 && fr < 5000) sSnr += d;
                }
                flux[f - 1] = sFull; lowF[f - 1] = sLow; snrF[f - 1] = sSnr;
            }
            auto normEnv = [](std::vector<double> v) {
                double mx = 1e-9; for (double x : v) mx = std::max(mx, x);
                std::vector<double> srt = v;
                std::nth_element(srt.begin(), srt.begin() + srt.size() / 2, srt.end());
                double med = srt[srt.size() / 2] / mx;
                for (auto& x : v) x = std::max(0.0, x / mx - med);
                return v;
            };
            envLow = normEnv(lowF); envSnr = normEnv(snrF);
            std::vector<double> fullRaw = normEnv(flux);
            envFull.assign(frames - 1, 0.0);
            for (size_t i = 0; i < envFull.size(); ++i) envFull[i] = fullRaw[i] + 0.7 * envLow[i];
            // chroma novelty at shift index 3 (0 cents)
            envChr.assign(frames - 1, 0.0);
            std::vector<double> prev(12, 0), cur(12, 0);
            for (int f = 0; f < frames; ++f) {
                double sum = 0;
                for (int pc = 0; pc < 12; ++pc) { cur[pc] = chroma[((size_t)3 * 12 + pc) * frames + f]; sum += cur[pc]; }
                if (sum > 0) for (auto& v : cur) v /= sum;
                if (f > 0) { double nov = 0; for (int pc = 0; pc < 12; ++pc) nov += std::max(0.0, cur[pc] - prev[pc]);
                             envChr[f - 1] = nov; }
                prev = cur;
            }
            envChr = normEnv(envChr);
        }
        // ---- tempo scoring ----
        struct Acs { std::vector<double> full, low, snr, chr; };
        auto makeAcs = [](const std::vector<double>& F, const std::vector<double>& L,
                          const std::vector<double>& S, const std::vector<double>& C) {
            Acs a; a.full = autocorr(F); a.low = autocorr(L); a.snr = autocorr(S); a.chr = autocorr(C); return a;
        };
        Acs acs = makeAcs(envFull, envLow, envSnr, envChr);
        auto comb = [&](const std::vector<double>& ac, double bpm) {
            double lag = fps * 60.0 / bpm;
            return acAt(ac, lag) + 0.35 * acAt(ac, 2 * lag) + 0.20 * acAt(ac, 3 * lag)
                 + 0.15 * acAt(ac, 4 * lag) - 0.30 * acAt(ac, lag / 2);
        };
        auto prior = [](double bpm) {
            double p = std::exp(-0.5 * std::pow(std::log2(bpm / 105.0), 2));
            if (bpm < 70) p *= std::exp(-0.5 * std::pow(std::log2(bpm / 70.0) / 0.35, 2));
            return p;
        };
        std::function<double(const Acs&, double)> scoreCore = [&](const Acs& a, double bpm) {
            return prior(bpm) * (comb(a.full, bpm) + 0.25 * comb(a.low, bpm)
                               + 0.45 * comb(a.snr, bpm) + 0.15 * comb(a.chr, bpm));
        };
        auto altBonus = [&](double bpm) {   // backbeat alternation, snare grid
            double P = fps * 60.0 / bpm; int L = (int)envSnr.size();
            double bestMean = -1, bestAlt = 0;
            for (double ph = 0; ph < P; ph += 0.5) {
                double sum = 0, sumE = 0, sumO = 0; int n = 0, nE = 0, nO = 0;
                for (double t = ph; t < L; t += P, ++n) {
                    int idx = (int)t; double v = envSnr[idx];
                    if (idx > 0) v = std::max(v, envSnr[idx - 1]);
                    if (idx + 1 < L) v = std::max(v, envSnr[idx + 1]);
                    sum += v; if (n % 2 == 0) { sumE += v; ++nE; } else { sumO += v; ++nO; }
                }
                if (n < 6) continue;
                double mean = sum / n;
                if (mean > bestMean) { bestMean = mean;
                    bestAlt = (nE && nO) ? std::abs(sumE / nE - sumO / nO) / std::max(mean, 1e-9) : 0; }
            }
            return std::min(0.12, 0.15 * std::max(0.0, bestAlt - 0.4));
        };
        auto refine = [&](const Acs& a, double bpm, double width = 1.02) {
            double lo = bpm / width, hi = bpm * width;
            for (int i = 0; i < 28; ++i) {
                double m1 = lo + (hi - lo) / 3, m2 = hi - (hi - lo) / 3;
                if (scoreCore(a, m1) < scoreCore(a, m2)) lo = m1; else hi = m2;
            }
            return (lo + hi) / 2;
        };
        struct Cand { double score, bpm; };
        std::vector<Cand> cands;
        for (double bpm = 40; bpm <= 220.01; bpm += 0.25) { if (cancel && cancel->load(std::memory_order_relaxed)) return out; cands.push_back({scoreCore(acs, bpm), bpm}); }
        std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b){ return a.score > b.score; });
        std::vector<Cand> top;
        for (auto& c : cands) {
            bool nearVal = false;
            for (auto& t : top) if (std::abs(std::log2(c.bpm / t.bpm)) <= 0.06) nearVal = true;
            if (!nearVal) top.push_back(c);
            if (top.size() >= 16) break;
        }
        for (auto& c : top) c.score += altBonus(c.bpm);
        std::sort(top.begin(), top.end(), [](const Cand& a, const Cand& b){ return a.score > b.score; });
        static const double ratios[] = {0.5, 2.0/3, 0.75, 1.0, 4.0/3, 1.5, 2.0};
        auto familyOf = [&](double anchorBpm, std::vector<Cand>& members) {
            double anchor = refine(acs, anchorBpm);
            members.clear();
            for (double r : ratios) {
                double implied = anchor * r;
                if (implied < 40 || implied > 220) continue;
                double rb = refine(acs, implied, 1.01);
                members.push_back({scoreCore(acs, rb) + altBonus(rb), rb});
            }
            std::sort(members.begin(), members.end(),
                      [](const Cand& a, const Cand& b){ return a.score > b.score; });
            double support = 0; for (size_t i = 1; i < members.size(); ++i) support += std::max(0.0, members[i].score);
            return members.empty() ? 0.0 : members[0].score + 0.35 * std::min(support, std::max(0.0, members[0].score));
        };
        std::vector<Cand> members;
        double famScore = familyOf(top[0].bpm, members);
        // Family margin vs best UNRELATED candidate: shoulders within
        // ~7% of the anchor/members are the same peak, not a rival
        // family (v3 first cut counted Day 126 shoulder vs 120 and
        // called every song bpmUnsure).
        double rivalScore = 0;
        for (size_t i = 1; i < top.size(); ++i) {
            if (std::abs(std::log2(top[i].bpm / top[0].bpm)) <= 0.10) continue;
            if (sameFamilyBpm((float)top[i].bpm, (float)top[0].bpm)) continue;
            bool nearMember = false;
            for (auto& m : members) if (std::abs(std::log2(top[i].bpm / m.bpm)) <= 0.10) nearMember = true;
            if (nearMember) continue;
            rivalScore = top[i].score; break;
        }
        out.bpm = (float)members[0].bpm;
        out.displayBpm = (int)std::lround(members[0].bpm);
        out.altBpm = members.size() > 1 ? (float)members[1].bpm : 0;
        out.familyN = 0;   // display: plausible members only, no 215 clutter
        for (auto& m : members) {
            if (out.familyN >= 6) break;
            if (m.bpm > 190 || m.score < 0.45 * members[0].score) continue;
            out.family[out.familyN++] = (float)m.bpm;
        }
        if (out.familyN == 0) out.family[out.familyN++] = (float)members[0].bpm;
        out.familyScore = (float)famScore;
        out.bpmMargin = rivalScore > 0 ? (float)(members[0].score / rivalScore) : 9.9f;
        out.memberMargin = members.size() > 1 && members[1].score > 0
                         ? (float)(members[0].score / members[1].score) : 9.9f;
        out.bpmConf = out.bpmMargin;
        // capture halves vote (member + family)
        {
            int half = (int)envFull.size() / 2;
            auto slice = [](const std::vector<double>& v, int a, int b) {
                return std::vector<double>(v.begin() + a, v.begin() + b); };
            int memberVotes = 0, familyVotes = 0;
            for (int h = 0; h < 2; ++h) {
                int a = h * half, b = h ? (int)envFull.size() : half;
                Acs ha = makeAcs(slice(envFull,a,b), slice(envLow,a,b), slice(envSnr,a,b), slice(envChr,a,b));
                double bestScore = -1e18, bestBpm = 0;
                for (auto& m : members) { double s = scoreCore(ha, m.bpm);
                    if (s > bestScore) { bestScore = s; bestBpm = m.bpm; } }
                if (std::abs(std::log2(bestBpm / members[0].bpm)) < 0.03) ++memberVotes;
                // half's own top candidate in family?
                double topScore = -1e18, topBpm = 0;
                for (double bpm = 40; bpm <= 220.01; bpm += 0.5) {
                    double s = scoreCore(ha, bpm);
                    if (s > topScore) { topScore = s; topBpm = bpm; } }
                if (sameFamilyBpm((float)topBpm, (float)members[0].bpm)) ++familyVotes;
            }
            out.memberSegAgree = memberVotes / 2.0f;
            out.bpmUnsure = famScore < 0.35 || out.bpmMargin < 1.12f || familyVotes == 0;
            out.memberUnsure = out.memberMargin < 1.30f || memberVotes == 0;
            out.bpmConf01 = clamp01(0.10 + 0.50 * std::min(1.0, famScore / 1.2)
                                    + 0.30 * std::log2(std::min(4.0f, out.bpmMargin)) / 2.0
                                    + 0.10 * (familyVotes / 2.0f));
            out.memberConf01 = clamp01(0.2 + 1.1 * (out.memberMargin - 1.0f) + 0.3 * out.memberSegAgree);
            if (out.bpmUnsure) out.bpmConf01 = std::min(out.bpmConf01, 0.45f);
            if (out.memberUnsure) out.memberConf01 = std::min(out.memberConf01, 0.5f);
        }
        // ---- key ----
        static const double majP[12] = {6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88};
        static const double minP[12] = {6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17};
        struct KS { double adj, corr; int root; bool minor; };
        auto aggChroma = [&](const std::vector<double>& C, int s, int f0, int f1, double outv[12]) {
            int n = f1 - f0; std::vector<double> col(n);
            for (int pc = 0; pc < 12; ++pc) {
                const double* src = &C[((size_t)s * 12 + pc) * frames + f0];
                std::copy(src, src + n, col.begin());
                std::vector<double> srt = col;
                std::nth_element(srt.begin(), srt.begin() + n / 2, srt.end());
                double median = srt[n / 2];
                int tn = std::max(1, (int)(0.9 * n));
                std::nth_element(srt.begin(), srt.begin() + tn, srt.end());
                double trim = 0; for (int i = 0; i < tn; ++i) trim += srt[i];
                outv[pc] = median + trim / tn;
            }
        };
        std::function<std::vector<KS>(int,int,int,double*)> ksAt = [&](int s, int f0, int f1, double* peakOut) {
            double ch[12], ba[12];
            aggChroma(chroma, s, f0, f1, ch); aggChroma(bassCh, s, f0, f1, ba);
            double cs = 0, bs = 0; for (int i = 0; i < 12; ++i) { cs += ch[i]; bs += ba[i]; }
            double combv[12], bassn[12], peak = 0;
            for (int i = 0; i < 12; ++i) { bassn[i] = bs > 0 ? ba[i] / bs : 0;
                combv[i] = cs > 0 ? 0.75 * ch[i] / cs + 0.25 * bassn[i] : 0; peak = std::max(peak, combv[i]); }
            if (peakOut) *peakOut = peak;
            double cm = 0; for (double v : combv) cm += v; cm /= 12;
            double cv = 0; for (double v : combv) cv += (v - cm) * (v - cm);
            std::vector<KS> res;
            for (int root = 0; root < 12; ++root)
                for (int mode = 0; mode < 2; ++mode) {
                    const double* prof = mode ? minP : majP;
                    double pm = 0; for (int i = 0; i < 12; ++i) pm += prof[i]; pm /= 12;
                    double num = 0, pv = 0;
                    for (int i = 0; i < 12; ++i) {
                        double p = prof[(i - root + 12) % 12];
                        num += (combv[i] - cm) * (p - pm); pv += (p - pm) * (p - pm);
                    }
                    double corr = num / std::sqrt(cv * pv + 1e-18);
                    int rel = mode ? (root + 3) % 12 : (root + 9) % 12;
                    double adj = corr + 0.35 * (bassn[root] - bassn[rel])
                                     + 0.20 * (combv[root] - combv[rel]);
                    res.push_back({adj, corr, root, mode == 1});
                }
            std::sort(res.begin(), res.end(), [](const KS& a, const KS& b){ return a.adj > b.adj; });
            return res;
        };
        double bestShiftScore = -1e18, bestPeak = 0, bestAgree = 0;
        std::vector<KS> bestKs;
        for (int s = 0; s < 7; ++s) {
            double peak = 0;
            auto ks = ksAt(s, 0, frames, &peak);
            double agree = 0;
            for (int seg = 0; seg < 3; ++seg) {
                auto sk = ksAt(s, seg * frames / 3, (seg + 1) * frames / 3, nullptr);
                if (sk[0].root == ks[0].root && sk[0].minor == ks[0].minor) agree += 1.0;
                else if (sk[0].root == ks[0].root) agree += 0.5;
                else if (sk[0].minor != ks[0].minor &&
                         ((sk[0].root - ks[0].root + 12) % 12 == 3 ||
                          (sk[0].root - ks[0].root + 12) % 12 == 9)) agree += 0.5;
            }
            agree /= 3.0;
            double score = ks[0].adj + 0.10 * agree - 0.0015 * std::abs(shifts[s]);
            if (score > bestShiftScore) {
                bestShiftScore = score; bestKs = ks; bestPeak = peak;
                bestAgree = agree; out.tuningCents = shifts[s];
            }
        }
        out.keyRoot = bestKs[0].root; out.minor = bestKs[0].minor;
        out.keyCorr = (float)bestKs[0].corr;
        out.altRoot = bestKs[1].root; out.altMinor = bestKs[1].minor;
        out.keyMargin = (float)(bestKs[0].adj - bestKs[1].adj);
        out.keySegAgree = (float)bestAgree;
        out.keyUnsure = out.keyCorr < 0.55f || out.keyMargin < 0.10f ||
                        bestAgree < 0.5 || bestPeak < 0.13;
        out.keyConf01 = clamp01(0.1 + 0.45 * out.keyCorr + 1.2 * out.keyMargin + 0.25 * (float)bestAgree);
        if (out.keyUnsure) out.keyConf01 = std::min(out.keyConf01, 0.5f);
        out.valid = true;
        return out;
    }
private:
    static float clamp01(double v) { return (float)std::max(0.0, std::min(0.97, v)); }
    static std::vector<double> autocorr(const std::vector<double>& env) {
        int L = (int)env.size();
        std::vector<double> ac(L, 0.0);
        if (L < 2) return ac;
        double mean = 0; for (double v : env) mean += v; mean /= L;
        for (int lag = 0; lag < L; ++lag) {
            double s = 0;
            for (int i = 0; i + lag < L; ++i) s += (env[i] - mean) * (env[i + lag] - mean);
            ac[lag] = s / (L - lag);            // unbiased: no short-lag favour
        }
        double a0 = ac[0];
        if (a0 > 0) for (auto& v : ac) v /= a0;
        return ac;
    }
    static double acAt(const std::vector<double>& ac, double lag) {
        if (lag < 0 || lag >= (double)ac.size() - 1) return 0.0;
        int i = (int)lag; double fr = lag - i;
        return ac[i] * (1 - fr) + ac[i + 1] * fr;
    }
    static void fftInPlace(std::vector<std::complex<double>>& a) {
        int n = (int)a.size();
        for (int i = 1, j = 0; i < n; ++i) {
            int bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(a[i], a[j]);
        }
        for (int len = 2; len <= n; len <<= 1) {
            double ang = -2 * 3.14159265358979323846 / len;
            std::complex<double> wlen(std::cos(ang), std::sin(ang));
            for (int i = 0; i < n; i += len) {
                std::complex<double> w(1, 0);
                for (int j = 0; j < len / 2; ++j) {
                    auto u = a[i + j], v = a[i + j + len / 2] * w;
                    a[i + j] = u + v; a[i + j + len / 2] = u - v; w *= wlen;
                }
            }
        }
    }
    double sr = 44100, dsr = 11025;
    int dec = 4, phase = 0, ringPos = 0;
    std::vector<double> fir;
    std::vector<float> ring;
    std::vector<float> cap[2];
    mutable std::atomic<size_t> count{0};
    mutable std::atomic<int> active{0};
};
using SmartEarTempoKeyV2 = SmartEarTempoKey;

} // namespace gutta
#endif
