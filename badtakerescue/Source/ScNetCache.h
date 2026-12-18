// GUTTA BAD TAKE RESCUE v1.0.35 — embedded stem cache (SCNet int8).
// DECOUPLE LAW (Gutta 2026-12-16): separation has its OWN slow
// under-hood time/progress, separate from LEARN (>=25s cleanup).
// LEARN finishing never rushes/latches separation; separation
// never holds LEARN. Embedded engine both ways: online-quality
// inside the plugin, runs fully offline (his Wi-Fi-off LUNA
// benchmark ~4min), no audio upload, no network code at all.
// v1.0.33 insert-pop fix: cache allocation deferred from prepare
// to LEARN click (was ~334MB zeroed on insert = 229-784ms freeze);
// clears touch the used region only. Render/mask/bleed unchanged.
// v1.0.32 solid-solo/buzz fix (his LUNA: gloomy/dreamy, beat not
// cutting out, idle output buzzing stopped): (1) stopped/frozen
// transport disengages cache -- frozen playhead was re-reading the
// same cache slice every block = looped buzz, full bars, silence in;
// (2) Wiener mask REMOVED: it ate vocal verse -2.7dB in segment
// domain (gloomy/quiet solo); raw model vocal + LF bleed cut only;
// (3) windowed-sinc capture + cubic read resampling (linear 48k<->44.1k
// aliased = buzz/gloom in combined dry too); (4) no soft-clip of
// vocal into beat; (5) ORT 2 threads + utility QoS (chain/CPU).
// v1.0.31: model-load fix (dladdr in processor), position-keyed
// capture (seek/replay), truthful failed/rendering/ready state,
// faster 0.75 step render so cache keeps up on a 2017 Mac.
// LUNA/BandLab workflow, principles only, no proprietary code:
// LEARN captures the song as it plays; a background thread renders
// vocal + instrumental stems offline; playback then plays plain
// cached stems (BEAT/VOCAL buttons mute a cache, zero realtime
// separation). Instrumental = mix - vocal, so stems sum back exact
// and the beat is untouched unless beat knobs move.
// Model: SCNet int8 (MIT, attribution in manual), 4 stems under the
// hood (drums/bass/other/vocals), grouped vocal vs instrumental.
// Bench 2026-12-15: extra model passes do NOT improve (pass2 intro
// -16.0dB = base); Wiener polish pow0.5 does (-16.8dB, verse -0.39dB).
#pragma once
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES 1 // MSVC M_PI
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <chrono>
#include <vector>
#if defined(__APPLE__)
#include <pthread.h>
#endif
#ifdef DGUTTA_HAVE_ORT
#include <onnxruntime_c_api.h>
#endif

namespace scnetcache {
// v1.0.32: cache may only sound while transport plays AND advances.
inline bool cacheUsable(bool playing,bool advancing){ return playing&&advancing; }

static constexpr int kSr = 44100;
static constexpr int kSeg = 485100;      // 11s segment (model card)
static constexpr int kNfft = 4096, kHop = 1024, kBins = 2049, kFrames = 476;
static constexpr int kMaxSec = 360;      // 6 min capture/cache cap

// v1.0.40 speed: precomputed bit-reversal + twiddle tables
// (bench 4760 FFTs 805ms -> ~520ms, same math). Worker thread only.
struct FftTables {
    int rev[kNfft]; std::complex<float> tw[12][kNfft/2];
    FftTables() {
        for (int i = 0; i < kNfft; ++i) { int r = 0;
            for (int b = 0; b < 12; ++b) r = (r << 1) | ((i >> b) & 1);
            rev[i] = r; }
        for (int st = 0; st < 12; ++st) { int len = 2 << st;
            for (int k = 0; k < len/2; ++k) { double a = -2.0*M_PI*k/len;
                tw[st][k] = {(float)std::cos(a), (float)std::sin(a)}; } }
    }
};
inline const FftTables& fftTables() { static FftTables t; return t; }
inline void fft4096(std::complex<float>* x, bool inverse) {
    const auto& t = fftTables();
    for (int i = 0; i < kNfft; ++i) if (i < t.rev[i]) std::swap(x[i], x[t.rev[i]]);
    for (int st = 0; st < 12; ++st) { int len = 2 << st, half = len/2;
        for (int i = 0; i < kNfft; i += len)
            for (int k = 0; k < half; ++k) {
                auto w = t.tw[st][k]; if (inverse) w = std::conj(w);
                auto u = x[i+k], v = x[i+k+half] * w;
                x[i+k] = u + v; x[i+k+half] = u - v; } }
    if (inverse) { float inv = 1.0f / (float)kNfft;
        for (int i = 0; i < kNfft; ++i) x[i] *= inv; }
}

// Position-keyed stem cache. Audio thread: capture() + read() only,
// no allocation, no locks (atomics + preallocated buffers).
struct StemCache {
    // v1.0.37 SIX-STEM SUPER MODE (automatic at LEARN, same model
    // pass, no extra inference = no drag): 0 VOCAL, 1 BEAT (residual
    // sum), 2 DRUMS, 3 BASS, 4 OTHER, 5 GUITAR/PIANO CLASS.
    // Model gives drums/bass/other/vocals (SCNet MIT weights,
    // attribution in manual; MUSDB training gate stays pre-sale).
    // HTDemucs-6s rejected: weights research-only, cannot ship.
    // Guitar/piano class = own-DSP harmonic-sustained split of
    // OTHER (labelled CLASS, never claimed a true model stem);
    // class + other-rest sum back to OTHER exactly in spec domain.
    static constexpr int kStemVocal=0,kStemBeat=1,kStemDrums=2,
                         kStemBass=3,kStemOther=4,kStemGtrPiano=5;
    std::vector<float> capL, capR;       // captured mix @44.1k
    std::vector<float> vocL, vocR, wsum; // rendered vocal accumulators
    // extra stems int16 x16384 (+-2.0 headroom), uninitialized alloc
    // (pages touched only where rendered): drums,bass,other,gtr
    std::unique_ptr<int16_t[]> stem16[4][2]; size_t stem16Size = 0;
    std::atomic<float> stemRms[6]{}; // last segment RMS per stem (proof/face)
    std::vector<uint8_t> filled;         // capture filled map (seek/gap truth)
    static constexpr int kStep = kSeg * 17 / 20; // v1.0.40 speed (live: too slow, solo never caught playhead): 9.35s step, 1.65s raised-cosine overlap joins (between 2.75 quality and 1.1 speed hack), ~13% fewer segments; background only
    std::atomic<int64_t> firstCapIdx{-1};    // first captured sample idx
    std::atomic<int64_t> dirtyFrom{INT64_MAX}; // re-render needed from here
    std::atomic<int64_t> capWrite{0};    // samples captured @44.1k
    std::atomic<int64_t> rendered{0};    // samples with cache ready
    std::atomic<bool> capturing{false}, rendering{false}, failed{false};
    std::atomic<bool> readyLatched{false}; // v1.0.31 READY holds
    std::atomic<bool> transportPlaying{true};
    mutable std::atomic<int> audioUsers{0}; // v1.0.37 capture/read in-flight gate
    std::atomic<float> progress{0};
    // v1.0.35 separation OWN progress: rendered vs captured with
    // a 45s denominator floor, so the first segment can never
    // fake ~90% (old rendered/have jumped then stuck). Monotonic
    // peak-hold, capped 99; 100 only when the tail truly
    // finishes (latchReady from tail/caught-up, never from LEARN
    // finishing or streaming catch-up). Slow climb = honest.
    static float sepProgressCandidate(int64_t rendered_, int64_t have) {
        double denom = std::max<double>((double)have, (double)kSr * 20.0); // v1.0.40 real % of captured (45s floor crawled fake-slow live)
        return (float)std::clamp((double)rendered_ / denom, 0.0, 0.99);
    }
    void bumpProgress(float cand) {
        cand = std::min(cand, 0.99f);
        float cur = progress.load();
        while (cand > cur && !progress.compare_exchange_weak(cur, cand)) {}
    }
    void latchReady() { readyLatched.store(true); progress.store(1.0f); }
    // v1.0.31 STREAMING READY (his long-play test: beat kept
    // playing, never READY): while playing, rendered can never
    // reach have-1s -- a segment needs kSeg captured and only
    // advances kStep, so rendered sits >=1.1s behind capture by
    // construction. Caught up = within one segment of capture.
    bool updateStreamingReady() {
        // v1.0.35: streaming catch-up is NOT finished separation.
        // It must not latch READY/100 while the tail is still
        // separating (decouple law: READY holds only when the
        // tail finishes). Solo-at-playhead truth is readyAt().
        return readyLatched.load();
    }
    int64_t startPosHost = 0;            // host sample pos at LEARN
    double hostSr = 44100;
    std::string modelPath;
    // v1.0.38 speed: segment workspace reused every render (was
    // ~19MB of vector alloc/free per 11s segment: gtrMask + segW
    // + 5 stem buffers + frame). Same math, same quality/bleed.
    std::vector<std::complex<float>> wsFrame;
    std::vector<float> wsGtrMask, wsSegW, wsSegV, wsSegExtra[4];
    std::thread worker;
    std::atomic<bool> stopWorker{false};

    bool freshZeroed = false; // v1.0.33 allocate() already zeroed
    bool allocated() const { return !capL.empty(); }
    size_t allocatedBytes() const {
        return (capL.size()+capR.size()+vocL.size()+vocR.size()+wsum.size())*sizeof(float)
             + filled.size() + stem16Size*4*2*sizeof(int16_t);
    }
    // v1.0.33 INSERT STALL FIX: allocate() is called at LEARN click
    // (message thread) only, never from prepareToPlay. First prepare
    // used to zero ~334MB = 229-784ms insert freeze per instance.
    void allocate() {
        if (!readTableReady) buildReadTable();
        size_t n = (size_t)kSr * kMaxSec;
        if (capL.size() != n) { capL.assign(n,0); capR.assign(n,0);
            vocL.assign(n,0); vocR.assign(n,0); wsum.assign(n,0);
            filled.assign(n,0); freshZeroed = true; }
        if (stem16Size != n) { stem16Size = n;
            for (auto& s : stem16) for (auto& c : s)
                c.reset(new int16_t[n]()); } // zeroed, background thread only
    }
    // Clear accumulators from `from` to the used region only (the
    // old full 6-minute clear ran on every dirty/tail re-render).
    void clearAccumFrom(int64_t from) {
        int64_t used = std::max(capWrite.load(), rendered.load()) + kSeg;
        int64_t end = std::min<int64_t>((int64_t)vocL.size(), std::max(from, used));
        for (int64_t k = from; k < end; ++k) {
            vocL[(size_t)k] = 0; vocR[(size_t)k] = 0; wsum[(size_t)k] = 0;
            for (auto& s : stem16) for (auto& c : s) if (c) c[(size_t)k] = 0;
        }
    }
    // message thread (LEARN click): reset + start capture/render
    void startLearn(int64_t hostPos, double sr, const std::string& model) {
        stop();
        allocate();
        if (!freshZeroed) { // v1.0.33 clear used region only, not 334MB
            int64_t used = std::min<int64_t>((int64_t)capL.size(),
                std::max(capWrite.load(), rendered.load()) + kSeg);
            std::fill(vocL.begin(), vocL.begin()+used, 0.0f);
            std::fill(vocR.begin(), vocR.begin()+used, 0.0f);
            std::fill(wsum.begin(), wsum.begin()+used, 0.0f);
            std::fill(filled.begin(), filled.begin()+used, (uint8_t)0);
            std::fill(capL.begin(), capL.begin()+used, 0.0f);
            std::fill(capR.begin(), capR.begin()+used, 0.0f);
            for (auto& s : stem16) for (auto& c : s)
                if (c) std::fill(c.get(), c.get()+used, (int16_t)0);
        }
        freshZeroed = false;
        capWrite.store(0); rendered.store(0); progress.store(0); readyLatched.store(false); transportPlaying.store(true);
        firstCapIdx.store(-1); dirtyFrom.store(INT64_MAX);
        lastCapHostEnd = INT64_MIN; capPhase = 0; capPrimed = false; histPos = 0; nextOutIdx = 0;
        failed.store(false);
        // v1.0.31 anchor at song start when LEARN is mashed early in
        // the timeline, so replay-from-the-top hits the cache. Late
        // timeline: anchor 30s before the click.
        startPosHost = hostPos < (int64_t)(sr * 330) ? 0
                       : hostPos - (int64_t)(sr * 30);
        hostSr = sr;
        modelPath = model; stopWorker.store(false);
        capturing.store(true); rendering.store(true);
        worker = std::thread([this]{ renderLoop(); });
    }
    void stop() {
        // v1.0.37 background-thread only (starter owns join/alloc):
        // close the audio gate first, wait out in-flight capture/read,
        // then join + clear. Message thread never waits here.
        stopWorker.store(true); capturing.store(false);
        rendered.store(0); readyLatched.store(false); progress.store(0);
        while (audioUsers.load() > 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (worker.joinable()) worker.join();
        rendering.store(false);
    }
    ~StemCache() { stop(); }

    // audio thread: append input (host sr -> 44.1k windowed-sinc,
    // anti-aliased; v1.0.31 linear interp aliased HF into buzz/gloom,
    // and combined dry came from that aliased capture too)
    double capPhase = 0; float capPrevL = 0, capPrevR = 0; // legacy, unused
    int64_t lastCapHostEnd = INT64_MIN; int64_t lastWriteEnd = 0;
    // sinc capture state: input history ring (host domain, rel. anchor)
    static constexpr int kHist = 256;
    float histL[kHist] = {}, histR[kHist] = {};
    int64_t histPos = 0;        // next input index to write (rel anchor)
    int64_t nextOutIdx = 0;     // next 44.1k output index to emit
    bool capPrimed = false;
    float histAt(const float* h, int64_t idx) const {
        if (idx < 0 || idx >= histPos || idx < histPos - kHist) return 0.0f;
        return h[(size_t)(idx & (kHist - 1))];
    }
    // v1.0.31 POSITION-KEYED capture: samples land at their song
    // position, so seek/replay/loop overwrite the same place instead
    // of appending and shifting every stem out of line (v1.0.28 bug).
    void capture(int64_t hostPos, const float* L, const float* R, int n, bool playing = true) {
        transportPlaying.store(playing);
        audioUsers.fetch_add(1);
        struct Guard{ StemCache* s; ~Guard(){ s->audioUsers.fetch_sub(1); } } guard{this};
        if (!capturing.load() || !playing) return; // stopped/silence never overwrites cache
        double ratio = (double)kSr / hostSr;
        bool contiguous = capPrimed && (hostPos == lastCapHostEnd);
        if (!contiguous) {
            int64_t rel = hostPos - startPosHost;
            histPos = rel; nextOutIdx = (int64_t)std::llround((double)rel * ratio);
            capPrimed = true;
            int64_t fc = firstCapIdx.load();
            if (fc < 0 || nextOutIdx < fc) firstCapIdx.store(nextOutIdx);
            if (rel < 0) { lastCapHostEnd = hostPos + n; capPrimed = false; return; }
        }
        const double cutoff = std::min(1.0, ratio) * 0.94;
        const int half = 12; // 24-tap windowed sinc
        for (int i = 0; i < n; ++i) {
            histL[(size_t)(histPos & (kHist - 1))] = L[i];
            histR[(size_t)(histPos & (kHist - 1))] = R[i];
            ++histPos;
            // emit every output whose sinc window is fully in history
            while (true) {
                double p = (double)nextOutIdx / ratio; // host-domain centre
                if (p + half >= (double)histPos) break;
                int64_t w = nextOutIdx;
                if (w >= (int64_t)capL.size()) { capturing.store(false); break; }
                if (w >= 0 && !filled[(size_t)w]) { // first-capture-wins
                    float nl, nr;
                    if (hostSr == (double)kSr) { nl = histAt(histL, w); nr = histAt(histR, w); }
                    else {
                        double accL = 0, accR = 0, wsumS = 0;
                        int64_t c = (int64_t)std::floor(p);
                        for (int64_t k = c - half + 1; k <= c + half; ++k) {
                            double d = p - (double)k;
                            double sinc = std::abs(d) < 1e-9 ? cutoff
                                : std::sin(M_PI * cutoff * d) / (M_PI * d);
                            double win = 0.5 + 0.5 * std::cos(M_PI * d / half); // Hann
                            double coef = sinc * win;
                            accL += coef * histAt(histL, k);
                            accR += coef * histAt(histR, k);
                            wsumS += coef;
                        }
                        double inv = wsumS != 0 ? 1.0 / wsumS : 0.0;
                        nl = (float)(accL * inv); nr = (float)(accR * inv);
                    }
                    if (w < rendered.load()) { // gap fill inside rendered ground only
                        int64_t d = dirtyFrom.load();
                        while (w < d && !dirtyFrom.compare_exchange_weak(d, w)) {}
                    }
                    capL[(size_t)w] = nl; capR[(size_t)w] = nr;
                    filled[(size_t)w] = 1;
                }
                ++nextOutIdx;
            }
        }
        lastWriteEnd = nextOutIdx; lastCapHostEnd = hostPos + n;
        int64_t cw = capWrite.load();
        while (nextOutIdx > cw && !capWrite.compare_exchange_weak(cw, nextOutIdx)) {}
    }
    // audio thread: cached stems at host position; false = not ready
    // (caller falls back to realtime split, never silence/glitch)
    // v1.0.32 windowed-sinc read table (1024 phases x 24 taps, built in
    // allocate() off audio thread): cubic read still imaged 18kHz at
    // -7.6dB; sinc read is the buzz/gloom killer at 48k/96k sessions.
    static constexpr int kPhases = 1024, kTaps = 24;
    float readTable[kPhases][kTaps] = {};
    bool readTableReady = false;
    void buildReadTable() {
        const double cutoff = 0.94; const int half = kTaps / 2;
        for (int ph = 0; ph < kPhases; ++ph) {
            double frac = (double)ph / kPhases; double sum = 0;
            for (int j = 0; j < kTaps; ++j) {
                double d = frac - (j - half + 1);
                double sinc = std::abs(d) < 1e-9 ? cutoff
                    : std::sin(M_PI * cutoff * d) / (M_PI * d);
                double win = 0.5 + 0.5 * std::cos(M_PI * d / half);
                readTable[ph][j] = (float)(sinc * win); sum += sinc * win;
            }
            for (int j = 0; j < kTaps; ++j) readTable[ph][j] /= (float)sum;
        }
        readTableReady = true;
    }
    bool read(int64_t hostPos, int i, float& vL, float& vR,
              float& bL, float& bR, float& dryL, float& dryR) const {
        audioUsers.fetch_add(1);
        struct Guard{ const StemCache* s; ~Guard(){ s->audioUsers.fetch_sub(1); } } guard{this};
        double idx = (double)(hostPos + i - startPosHost) * (double)kSr / hostSr;
        int64_t k = (int64_t)std::floor(idx);
        if (k < kTaps/2 || k + kTaps/2 >= rendered.load() || k + kTaps/2 >= (int64_t)capL.size())
            return false;
        double frac = idx - (double)k;
        if (hostSr == (double)kSr || frac < 1e-9) { // bit-clean 44.1k
            vL = vocL[(size_t)k] / std::max(wsum[(size_t)k], 1e-6f);
            vR = vocR[(size_t)k] / std::max(wsum[(size_t)k], 1e-6f);
            dryL = capL[(size_t)k]; dryR = capR[(size_t)k];
            bL = dryL - vL; bR = dryR - vR;
            return true;
        }
        int ph = std::min(kPhases - 1, (int)(frac * kPhases));
        const float* coef = readTable[ph];
        auto stem = [&](const std::vector<float>& a, const std::vector<float>& w) {
            double acc = 0;
            for (int j = 0; j < kTaps; ++j) {
                int64_t kk = k - kTaps/2 + 1 + j;
                acc += coef[j] * a[(size_t)kk] / std::max(w[(size_t)kk], 1e-6f);
            }
            return (float)acc;
        };
        auto plain = [&](const std::vector<float>& a) {
            double acc = 0;
            for (int j = 0; j < kTaps; ++j) acc += coef[j] * a[(size_t)(k - kTaps/2 + 1 + j)];
            return (float)acc;
        };
        vL = stem(vocL, wsum); vR = stem(vocR, wsum);
        // v1.0.32 NO soft-clip here: clipping vocal peaks pushed vocal
        // residue into beat solo. Peak safety is softCeiling at output.
        dryL = plain(capL); dryR = plain(capR);
        bL = dryL - vL; bR = dryR - vR; // residual: sums back exact
        auto fl = [](float x){ return std::abs(x)<1e-18f?0.0f:x; };
        vL=fl(vL); vR=fl(vR); bL=fl(bL); bR=fl(bR); dryL=fl(dryL); dryR=fl(dryR);
        return true;
    }
    // v1.0.37 super-stem read (audio thread, no alloc/lock).
    // Vocal/beat reuse read(); extra stems sinc-read int16 cache.
    bool readStem(int stem, int64_t hostPos, int i, float& L, float& R) const {
        if (stem == kStemVocal || stem == kStemBeat) {
            float vL,vR,bL,bR,dL,dR;
            if (!read(hostPos, i, vL, vR, bL, bR, dL, dR)) return false;
            L = stem == kStemVocal ? vL : bL; R = stem == kStemVocal ? vR : bR;
            return true;
        }
        int s = stem - kStemDrums; if (s < 0 || s > 3 || !stem16[s][0]) return false;
        audioUsers.fetch_add(1);
        struct Guard{ const StemCache* sc; ~Guard(){ sc->audioUsers.fetch_sub(1); } } guard{this};
        double idx = (double)(hostPos + i - startPosHost) * (double)kSr / hostSr;
        int64_t k = (int64_t)std::floor(idx);
        if (k < kTaps/2 || k + kTaps/2 >= rendered.load()
            || k + kTaps/2 >= (int64_t)stem16Size) return false;
        auto at = [&](int ch, int64_t kk){
            return (float)stem16[s][ch][(size_t)kk] / 16384.0f
                 / std::max(wsum[(size_t)kk], 1e-6f); };
        double frac = idx - (double)k;
        if (hostSr == (double)kSr || frac < 1e-9) { L = at(0,k); R = at(1,k); return true; }
        int ph = std::min(kPhases - 1, (int)(frac * kPhases));
        const float* coef = readTable[ph]; double aL=0,aR=0;
        for (int j = 0; j < kTaps; ++j) {
            int64_t kk = k - kTaps/2 + 1 + j;
            aL += coef[j] * at(0,kk); aR += coef[j] * at(1,kk);
        }
        L = (float)aL; R = (float)aR; return true;
    }
    bool readyAt(int64_t hostPos) const {
        double idx = (double)(hostPos - startPosHost) * (double)kSr / hostSr;
        return idx >= 1 && idx < (double)rendered.load() - kSr/4; // v1.0.32 0.25s margin (fade lookahead only): clean solo sooner on replay
    }
    // v1.0.31: render caught up with everything captured (song end /
    // stopped) = READY truth even if playhead sits past the cache.
    bool caughtUp() const {
        if (readyLatched.load()) return true;
        int64_t have = capWrite.load();
        // v1.0.35 tail truly finished only (was have-1s: could
        // call READY with the last second unseparated).
        return have > kSr && rendered.load() >= have - 1024;
    }
    // samples of rendered cache ahead of host pos (44.1k domain)
    int64_t cacheAhead(int64_t hostPos) const {
        double idx = (double)(hostPos - startPosHost) * (double)kSr / hostSr;
        return rendered.load() - (int64_t)idx;
    }

private:
    void renderLoop() {
#if defined(__APPLE__)
        // v1.0.32 background render must never starve the audio chain
        pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#endif
#ifdef DGUTTA_HAVE_ORT
        const OrtApi* ort = OrtGetApiBase()->GetApi(ORT_API_VERSION);
        OrtEnv* env = nullptr; OrtSession* sess = nullptr;
        OrtSessionOptions* opts = nullptr;
        if (ort->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "rescue", &env) ||
            ort->CreateSessionOptions(&opts)) { failed.store(true); return; }
        ort->SetIntraOpNumThreads(opts, 2); // v1.0.38 Gutta speed order (almost play song twice): 2 inference threads, utility QoS above keeps audio/chain first; same model/math, no quality/bleed change
        ort->SetSessionGraphOptimizationLevel(opts, ORT_ENABLE_ALL);
        ort->SetInterOpNumThreads(opts, 1);
        ort->SetSessionExecutionMode(opts, ORT_SEQUENTIAL);
        ort->EnableCpuMemArena(opts);
        ort->EnableMemPattern(opts);
#if defined(_WIN32)
        std::wstring widePath(modelPath.begin(), modelPath.end()); // ORT Windows takes wchar_t*
        if (ort->CreateSession(env, widePath.c_str(), opts, &sess)) {
#else
        if (ort->CreateSession(env, modelPath.c_str(), opts, &sess)) {
#endif
            failed.store(true); rendering.store(false); return; }
        const int step = kStep; // v1.0.31 step0.75: ~1/3 less render work
        // Wait for first capture, start at its segment (LEARN mashed
        // mid-song must not render minutes of silence from zero).
        int64_t nextStart = -1;
        while (!stopWorker.load() && nextStart < 0) {
            int64_t fc = firstCapIdx.load();
            if (fc >= 0) nextStart = (fc / step) * step;
            else std::this_thread::sleep_for(std::chrono::milliseconds(25)); // v1.0.38 counter starts sooner
        }
        if (nextStart < 0) { rendering.store(false); return; }
        int64_t lastHave = -1; int64_t tailRenderedHave = -1;
        auto lastGrow = std::chrono::steady_clock::now();
        std::vector<float> input((size_t)4 * kBins * kFrames);
        std::vector<std::complex<float>> spec((size_t)2 * kFrames * kBins);
        while (!stopWorker.load()) {
            // Dirty ground (seek/new audio in rendered region):
            // rewind and re-render from there, clearing accumulators
            // (read() divides by wsum, so a single fresh contribution
            // is full level; sequential overlap rebuilds after).
            int64_t dirty = dirtyFrom.exchange(INT64_MAX);
            if (dirty < nextStart) {
                nextStart = (dirty / step) * step;
                // v1.0.31 thread-safe: pull rendered back FIRST so
                // audio read() falls back, let in-flight blocks
                // finish, only then clear accumulators.
                if (rendered.load() > nextStart) rendered.store(nextStart);
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
                clearAccumFrom(nextStart);
                tailRenderedHave = -1;
            }
            int64_t have = capWrite.load();
            if (have != lastHave) { lastHave = have;
                lastGrow = std::chrono::steady_clock::now(); }
            bool idle = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - lastGrow).count() > 800; // v1.0.38 tail READY sooner after stop (was 2s)
            bool stopped = !transportPlaying.load();
            if (have < nextStart + kSeg) {
                // v1.0.31 tail: ANY partial tail (even <=1s) renders
                // on stop/idle; cursor does NOT advance past it, so
                // resume re-renders this segment instead of skipping
                // a 9.9s gap. READY latches and holds.
                if (have > nextStart && (idle || stopped) && tailRenderedHave != have) {
                    if (rendered.load() > nextStart) {
                        rendered.store(nextStart);
                        std::this_thread::sleep_for(std::chrono::milliseconds(60));
                        clearAccumFrom(nextStart);
                    }
                    if (!renderSegment(ort, sess, nextStart, input, spec)) break;
                    rendered.store(have);
                    tailRenderedHave = have;
                    latchReady();
                    lastGrow = std::chrono::steady_clock::now();
                    continue;
                }
                if (have > kSr && rendered.load() >= have - 1024) latchReady();
                updateStreamingReady();
                std::this_thread::sleep_for(std::chrono::milliseconds(30)); // v1.0.38 segment pickup sooner (was 120ms)
                continue;
            }
            if (tailRenderedHave >= 0) {
                // capture resumed past a tail render: clear that
                // segment (guarded) and render it for real.
                if (rendered.load() > nextStart) rendered.store(nextStart);
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
                clearAccumFrom(nextStart);
                tailRenderedHave = -1;
            }
            if (!renderSegment(ort, sess, nextStart, input, spec)) break;
            rendered.store(nextStart + step);
            // v1.0.35 own-time progress: climbs slow, holds,
            // caps 99; only tail finish latches 100/READY.
            bumpProgress(sepProgressCandidate(nextStart + step, have));
            updateStreamingReady();
            nextStart += step;
            if (nextStart >= (int64_t)capL.size()) break;
        }
        if (sess) ort->ReleaseSession(sess);
        if (opts) ort->ReleaseSessionOptions(opts);
        if (env) ort->ReleaseEnv(env);
#else
        failed.store(true); // no ORT in this build: realtime fallback
#endif
        rendering.store(false);
    }
#ifdef DGUTTA_HAVE_ORT
    bool renderSegment(const OrtApi* ort, OrtSession* sess, int64_t start,
                       std::vector<float>& input,
                       std::vector<std::complex<float>>& spec) {
        // normalize like bench (mean/std over segment), reflect-free:
        // zero pad past capture end (tail only)
        double mean = 0, sq = 0; int64_t have = capWrite.load();
        for (int i = 0; i < kSeg; ++i) { int64_t k = start + i;
            float l = k < have ? capL[(size_t)k] : 0, r = k < have ? capR[(size_t)k] : 0;
            mean += l + r; sq += (double)l*l + (double)r*r; }
        mean /= (2.0 * kSeg);
        double stdv = std::sqrt(std::max(1e-12, sq / (2.0 * kSeg) - mean * mean));
        // v1.0.31 speed: near-silent segment (intro/outro gaps) needs
        // no inference; vocal is silence, weights still accumulate so
        // read() stays valid and joins stay smooth.
        if (stdv < 1e-4) {
            const int step0 = kStep; const int ov0 = kSeg - step0;
            for (int i = 0; i < kSeg; ++i) { int64_t k = start + i;
                if (k >= (int64_t)capL.size()) break;
                float w = 1.0f;
                if (start > 0 && i < ov0) { float x=(float)M_PI*0.5f*(float)i/ov0; w=std::sin(x)*std::sin(x); }
                if (i >= step0) { float x=(float)M_PI*0.5f*(float)(i-step0)/ov0; w=std::min(w, std::cos(x)*std::cos(x)); }
                wsum[(size_t)k] += w;
            }
            return true;
        }
#ifdef DGUTTA_FIXED_STD
        stdv = DGUTTA_FIXED_STD;
#endif
        // STFT both channels, no window, 1/sqrt(N) (bench identity)
        if((int)wsFrame.size()!=kNfft) wsFrame.assign(kNfft,{});
        auto& frame = wsFrame;
        for (int ch = 0; ch < 2; ++ch)
            for (int t = 0; t < kFrames; ++t) {
                for (int i = 0; i < kNfft; ++i) {
                    int64_t k = start + (int64_t)t * kHop - kNfft/2 + i;
                    float s = (k >= 0 && k < have)
                        ? (ch ? capR[(size_t)k] : capL[(size_t)k]) : 0.0f;
                    frame[(size_t)i] = {(float)((s - mean) / stdv), 0};
                }
                fft4096(frame.data(), false);
                float inv = 1.0f / std::sqrt((float)kNfft);
                for (int b = 0; b < kBins; ++b) {
                    auto v = frame[(size_t)b] * inv;
                    spec[((size_t)ch * kFrames + t) * kBins + b] = v;
                    input[((size_t)(ch*2) * kBins + b) * kFrames + t] = v.real();
                    input[((size_t)(ch*2+1) * kBins + b) * kFrames + t] = v.imag();
                }
            }
        int64_t dims[4] = {1, 4, kBins, kFrames};
        OrtMemoryInfo* mem = nullptr; OrtValue* inV = nullptr; OrtValue* outV = nullptr;
        if (ort->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mem)) return false;
        bool ok = !ort->CreateTensorWithDataAsOrtValue(mem, input.data(),
                        input.size() * sizeof(float), dims, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inV);
        const char* inNames[] = {"mix_spec"}; const char* outNames[] = {"stems_spec"};
        // model io names verified at build time; fallback below
        if (ok && ort->Run(sess, nullptr, inNames, (const OrtValue* const*)&inV, 1, outNames, 1, &outV)) {
            char* n0 = nullptr; OrtAllocator* alloc = nullptr;
            ort->GetAllocatorWithDefaultOptions(&alloc);
            ort->SessionGetInputName(sess, 0, alloc, &n0);
            const char* in2[] = {n0};
            char* o0 = nullptr; ort->SessionGetOutputName(sess, 0, alloc, &o0);
            const char* out2[] = {o0};
            ok = !ort->Run(sess, nullptr, in2, (const OrtValue* const*)&inV, 1, out2, 1, &outV);
            if (n0) alloc->Free(alloc, n0);
            if (o0) alloc->Free(alloc, o0);
        }
        float* out = nullptr;
        if (ok) ok = !ort->GetTensorMutableData(outV, (void**)&out);
        if (!ok) { failed.store(true);
            if (inV) ort->ReleaseValue(inV); if (outV) ort->ReleaseValue(outV);
            ort->ReleaseMemoryInfo(mem); return false; }
        // v1.0.37 SIX-STEM SUPER: sources drums0/bass1/other2/
        // vocals3, channels source*4 + (Lre,Lim,Rre,Rim). Same one
        // inference pass; extra ISTFTs run on the background thread
        // only (separation own time, playback never drags).
        // Guitar/piano CLASS: own-DSP harmonic-sustained mask on
        // OTHER spec (stable bins = strings/keys class, transient/
        // unstable = other-rest); masks sum to 1 per bin.
        auto specAt = [&](int src,int ch,int tt,int b)->std::complex<float>{
            size_t base = ((size_t)(src*4 + ch*2) * kBins + b) * kFrames + tt;
            return { out[base],
                     out[((size_t)(src*4 + ch*2 + 1) * kBins + b) * kFrames + tt] };
        };
        // sustained mask from OTHER (mean magnitude per bin/ch)
        if(wsGtrMask.size()!=(size_t)2*kFrames*kBins) wsGtrMask.assign((size_t)2*kFrames*kBins,0.0f);
        auto& gtrMask = wsGtrMask;
        for (int ch = 0; ch < 2; ++ch)
            for (int b = 0; b < kBins; ++b) {
                double mean = 0;
                for (int tt = 0; tt < kFrames; ++tt) mean += std::abs(specAt(2,ch,tt,b));
                mean /= kFrames;
                float freq = (float)b * kSr / kNfft;
                float band = std::clamp((freq-70.0f)/60.0f,0.0f,1.0f)
                           * std::clamp((6500.0f-freq)/2500.0f,0.0f,1.0f);
                for (int tt = 0; tt < kFrames; ++tt) {
                    float mag = std::abs(specAt(2,ch,tt,b));
                    float sustain = (float)std::clamp(mean/(mag+1e-9), 0.0, 1.0);
                    gtrMask[((size_t)ch*kFrames+tt)*kBins+b] =
                        band * sustain * sustain;
                }
            }
        if((int)wsSegW.size()!=kSeg) wsSegW.assign(kSeg,0.0f); else std::fill(wsSegW.begin(),wsSegW.end(),0.0f);
        auto& segW = wsSegW;
        // ISTFT one stem into seg[2*kSeg]; kind: 0 drums 1 bass
        // 2 other-rest 3 gtr-class 4 vocal (LF bleed cut)
        auto istftStem = [&](int kind, std::vector<float>& seg){
            std::vector<std::complex<float>> frame((size_t)kNfft); // v1.0.40 own frame: ISTFTs run 2-wide
            if(seg.size()!=(size_t)2*kSeg) seg.assign((size_t)2*kSeg,0.0f); else std::fill(seg.begin(),seg.end(),0.0f);
            for (int ch = 0; ch < 2; ++ch)
                for (int tt = 0; tt < kFrames; ++tt) {
                    for (int b = 0; b < kBins; ++b) {
                        std::complex<float> v;
                        if (kind <= 1) v = specAt(kind, ch, tt, b);
                        else if (kind == 4) {
                            v = specAt(3, ch, tt, b);
                            float freq = (float)b * kSr / kNfft;
                            v *= std::clamp((freq - 70.0f) / 80.0f, 0.05f, 1.0f);
                        } else {
                            float m = gtrMask[((size_t)ch*kFrames+tt)*kBins+b];
                            v = specAt(2, ch, tt, b) * (kind == 3 ? m : 1.0f - m);
                        }
                        frame[(size_t)b] = v * std::sqrt((float)kNfft);
                    }
                    for (int b = 1; b < kNfft/2; ++b)
                        frame[(size_t)(kNfft - b)] = std::conj(frame[(size_t)b]);
                    fft4096(frame.data(), true);
                    for (int i = 0; i < kNfft; ++i) {
                        int64_t pos = (int64_t)tt * kHop - kNfft/2 + i;
                        if (pos >= 0 && pos < kSeg) {
                            seg[(size_t)ch*kSeg + pos] += frame[(size_t)i].real();
                            if (kind == 4 && ch == 0) segW[(size_t)pos] += 1.0f;
                        }
                    }
                }
        };
        auto& segV = wsSegV; auto& segExtra = wsSegExtra;
        // v1.0.40 speed: 5 ISTFTs 2-wide (inference already done;
        // utility QoS keeps LUNA/chain first on the 2-core Air).
        { std::thread t1([&]{ istftStem(4, segV); istftStem(0, segExtra[0]); istftStem(1, segExtra[1]); });
          istftStem(2, segExtra[2]); istftStem(3, segExtra[3]);
          t1.join(); }
        // kill-pop vocal only (as v1.0.32, measured)
        for (int ch=0; ch<2; ++ch) {
            float* v = &segV[(size_t)ch*kSeg];
            for (int i=2;i<kSeg-2;++i){
                float iw=1.0f/std::max(segW[(size_t)i],1e-6f);
                float d1=std::abs((v[i+1]-v[i])*iw);
                float dp=std::abs((v[i-1]-v[i-2])*iw), dn=std::abs((v[i+2]-v[i+1])*iw);
                if (d1>0.06f && dp<0.036f && dn<0.036f) v[i+1]=0.5f*(v[i]+v[i+2]);
            }
        }
        double mL=0,mR=0;
        for (int i=0;i<kSeg;++i){ float iw=1.0f/std::max(segW[(size_t)i],1e-6f);
            mL+=segV[(size_t)i]*iw; mR+=segV[(size_t)kSeg+i]*iw; }
        mL/=kSeg; mR/=kSeg;
        const int step = kStep; const int overlap = kSeg - step;
        double stemPow[6] = {};
        for (int i = 0; i < kSeg; ++i) { int64_t k = start + i;
            if (k >= (int64_t)capL.size()) break;
            float w = 1.0f;
            if (start > 0 && i < overlap) { float x=(float)M_PI*0.5f*(float)i/overlap; w=std::sin(x)*std::sin(x); }
            if (i >= step) { float x=(float)M_PI*0.5f*(float)(i-step)/overlap; w=std::min(w, std::cos(x)*std::cos(x)); }
            float invW = 1.0f / std::max(segW[(size_t)i], 1e-6f);
            float vL = (segV[(size_t)i] * invW - (float)mL) * (float)stdv;
            float vR = (segV[(size_t)kSeg + i] * invW - (float)mR) * (float)stdv;
            vocL[(size_t)k] += vL * w;
            vocR[(size_t)k] += vR * w;
            wsum[(size_t)k] += w;
            stemPow[kStemVocal] += (double)vL*vL + (double)vR*vR;
            float mixL = k < have ? capL[(size_t)k] : 0.0f;
            float beatL = mixL - vL;
            stemPow[kStemBeat] += (double)beatL*beatL;
            for (int s = 0; s < 4; ++s) {
                float eL = segExtra[s][(size_t)i] * invW * (float)stdv;
                float eR = segExtra[s][(size_t)kSeg + i] * invW * (float)stdv;
                stemPow[kStemDrums + s] += (double)eL*eL + (double)eR*eR;
                if (stem16[s][0] && k < (int64_t)stem16Size) {
                    auto add16 = [&](int ch, float v){
                        int32_t cur = stem16[s][ch][(size_t)k];
                        int32_t nv = cur + (int32_t)std::lround(v * w * 16384.0f);
                        stem16[s][ch][(size_t)k] = (int16_t)std::clamp(nv, -32768, 32767);
                    };
                    add16(0, eL); add16(1, eR);
                }
            }
        }
        for (int s = 0; s < 6; ++s)
            stemRms[s].store((float)std::sqrt(stemPow[s] / (2.0 * kSeg)));
        ort->ReleaseValue(inV); ort->ReleaseValue(outV); ort->ReleaseMemoryInfo(mem);
        return true;
    }
#endif
};

} // namespace scnetcache
