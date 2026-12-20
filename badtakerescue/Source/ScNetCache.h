// GUTTA BAD TAKE RESCUE — embedded stem cache (SCNet int8).
// DECOUPLE LAW (Gutta 2026-12-16): separation has its OWN slow
// under-hood time/progress, separate from LEARN (>=25s cleanup).
// LEARN finishing never rushes/latches separation; separation
// never holds LEARN. Embedded engine both ways: online-quality
// inside the plugin, runs fully offline, no audio upload, no
// network code at all. Model: SCNet int8 (MIT, attribution in
// manual), 4 stems under the hood (drums/bass/other/vocals),
// grouped vocal vs instrumental. Instrumental = mix - vocal, so
// stems sum back and the beat is untouched unless beat knobs move.
// Guitar/piano CLASS = own-DSP harmonic-sustained split of OTHER
// (labelled CLASS, never claimed a true model stem); class +
// other-rest sum back to OTHER exactly in spec domain.
//
// bench-genius3 CACHE REWRITE (bench only, NOT passed; was
// ~587MB/instance resident zeroed at LEARN = swap/freeze on the
// 8GB dual-core Air): packed 12-bit blocks allocated ON DEMAND as
// the song is captured/rendered, never 6min fixed, never zeroed
// untouched. 12 channels (cap L/R, vocal L/R, 4 extra stems L/R)
// x 1.5 bytes = 18 bytes/sample = 0.79MB/s: a 4min song packs to
// ~194MB allocated incl. filled bitmap, Game (215s) ~175MB.
// Quant step 1/1024 (range +-2.0 headroom like old int16 stems),
// max error 1/2048 = -66dBFS, RMS quant noise ~-71dBFS: below
// model bleed, same lossy class
// as the old int16 stems (step 1/16384) but 8x coarser — Gutta
// ear in LUNA is the gate, bench numbers in the report.
// Overlap-add accumulators are float WORKSPACE for one segment
// window only (worker thread, freed when separation ends); a
// region is packed only once final (both overlap contributions
// in, divided by the true weight sum), so read() never divides
// by wsum and there is no wsum array. Beat stays the residual
// cap-vocal from the packed values: VOC+BEAT = packed cap exact.
// v1.0.47 SPEED (live v1.0.46: stems ~2x song length, 46% at
// song end on the 2017 dual-core Air): ORT intra-op 2 threads
// on his class (was 1 on <=4 cores), worker QOS_USER_INITIATED
// (was UTILITY = throttled behind the DAW), real-FFT packing
// (half-size FFT for STFT+ISTFT, portable Mac/Windows instead
// of blind vDSP), ISTFTs 2-wide in parallel while ORT idles,
// redundant other-rest ISTFT dropped (other-rest = capture -
// vocal - drums - bass - guitar-class in the time domain, sum
// exact, measured corr 0.983 / diff -48.5dBFS vs masked rest
// on Made For This), blocked spec transpose (was cache-hostile
// strided gather), preallocated ORT in/out values reused every
// segment (arena stays OFF: 2.1GB retained measured), segment
// weight table (was trig per sample per stem). ONE separation
// at a time across all
// Rescue instances (static gate; a second instance captures and
// queues, its % honestly waits). Audio thread: capture()+read()
// only, no alloc, no locks, no trig (sinc tables prebuilt off
// thread), block lookup is shift+array.
#pragma once
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES 1 // MSVC M_PI
#endif
#include <algorithm>
#if !defined(_WIN32)
#include <sys/resource.h> // merged: ORT peak RSS instrument
#endif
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
#include "StemProgress.h"
#if defined(__APPLE__)
#include <pthread.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#ifdef DGUTTA_HAVE_ORT
#include <onnxruntime_c_api.h>
#endif

namespace scnetcache {
// cache may only sound while transport plays AND advances.
inline bool cacheUsable(bool playing,bool advancing){ return playing&&advancing; }

static constexpr int kSr = 44100;
static constexpr int kSeg = 485100;      // 11s segment (model card)
static constexpr int kNfft = 4096, kHop = 1024, kBins = 2049, kFrames = 476;
static constexpr int kMaxSec = 720;      // v1.0.47 anchor window cap
static constexpr int kPreSec = 330;      // replay-top room before LEARN press
static constexpr int64_t kMaxSamples = (int64_t)kSr * kMaxSec;
static constexpr int kBlockShift = 17;   // 131072 samples = 2.97s
static constexpr int kBlock = 1 << kBlockShift;
static constexpr int kMaxBlocks = (int)((kMaxSamples + kBlock - 1) / kBlock);
static constexpr int kPackChans = 12;    // cap2 + vocal2 + stems8
enum PackChan { kPCapL=0, kPCapR=1, kPVocL=2, kPVocR=3 }; // stems: 4+s*2+ch
inline int stemPackChan(int s, int ch) { return 4 + s * 2 + ch; }

// 12-bit packing, scale 1024 (range +-2.0). Two samples / 3 bytes.
inline int16_t quant12(float v) {
    long q = std::lround(v * 1024.0f);
    return (int16_t)std::clamp(q, -2048L, 2047L);
}
inline void store12(uint8_t* base, int64_t idx, float v) {
    uint16_t u = (uint16_t)(quant12(v) & 0x0FFF);
    size_t b = (size_t)(idx * 3 / 2);
    if ((idx & 1) == 0) {
        base[b] = (uint8_t)(u & 0xFF);
        base[b + 1] = (uint8_t)((base[b + 1] & 0xF0) | ((u >> 8) & 0x0F));
    } else {
        base[b] = (uint8_t)((base[b] & 0x0F) | ((u << 4) & 0xF0));
        base[b + 1] = (uint8_t)((u >> 4) & 0xFF);
    }
}
inline float load12(const uint8_t* base, int64_t idx) {
    size_t b = (size_t)(idx * 3 / 2);
    uint16_t u = ((idx & 1) == 0)
        ? (uint16_t)(base[b] | ((base[b + 1] & 0x0F) << 8))
        : (uint16_t)(((base[b] >> 4) & 0x0F) | (base[b + 1] << 4));
    int q = (u & 0x0800) ? (int)u - 4096 : (int)u;
    return (float)q / 1024.0f;
}

// precomputed bit-reversal + twiddle tables. Worker thread only.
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

// v1.0.47 real-FFT packing: STFT input and ISTFT output are
// real, so a half-size (2048) complex FFT does the whole job.
// Same scaling as fft4096 (forward unscaled, inverse 1/4096).
// Harness-proven against fft4096 on random frames.
struct FftTables2048 {
    int rev[2048]; std::complex<float> tw[11][1024];
    std::complex<float> wN[2048]; // exp(-2pi i k/4096)
    FftTables2048() {
        for (int i = 0; i < 2048; ++i) { int r = 0;
            for (int b = 0; b < 11; ++b) r = (r << 1) | ((i >> b) & 1);
            rev[i] = r;
            double a = -2.0*M_PI*i/4096.0;
            wN[i] = {(float)std::cos(a), (float)std::sin(a)}; }
        for (int st = 0; st < 11; ++st) { int len = 2 << st;
            for (int k = 0; k < len/2; ++k) { double a = -2.0*M_PI*k/len;
                tw[st][k] = {(float)std::cos(a), (float)std::sin(a)}; } }
    }
};
inline const FftTables2048& fftTables2048() { static FftTables2048 t; return t; }
inline void fft2048(std::complex<float>* x, bool inverse) {
    const auto& t = fftTables2048();
    for (int i = 0; i < 2048; ++i) if (i < t.rev[i]) std::swap(x[i], x[t.rev[i]]);
    for (int st = 0; st < 11; ++st) { int len = 2 << st, half = len/2;
        for (int i = 0; i < 2048; i += len)
            for (int k = 0; k < half; ++k) {
                auto w = t.tw[st][k]; if (inverse) w = std::conj(w);
                auto u = x[i+k], v = x[i+k+half] * w;
                x[i+k] = u + v; x[i+k+half] = u - v; } }
    if (inverse) { float inv = 1.0f / 2048.0f;
        for (int i = 0; i < 2048; ++i) x[i] *= inv; }
}
// x[4096] real -> bins[2049] complex, fft4096-forward scaling.
// z is scratch[2048].
inline void fftRealForward(const float* x, std::complex<float>* bins,
                           std::complex<float>* z) {
    for (int n = 0; n < 2048; ++n) z[n] = {x[2*n], x[2*n+1]};
    fft2048(z, false);
    const auto& t = fftTables2048();
    for (int k = 0; k < 2048; ++k) {
        float a = z[k].real(), b = z[k].imag();
        float c = z[(2048 - k) & 2047].real(), d = z[(2048 - k) & 2047].imag();
        float er = 0.5f*(a+c), ei = 0.5f*(b-d);
        float orr = 0.5f*(b+d), oi = -0.5f*(a-c);
        float wr = t.wN[k].real(), wi = t.wN[k].imag();
        bins[k] = {er + wr*orr - wi*oi, ei + wr*oi + wi*orr};
    }
    bins[2048] = {z[0].real() - z[0].imag(), 0.0f};
}
// bins[2049] Hermitian -> x[4096] real, fft4096-inverse scaling.
inline void fftRealInverse(const std::complex<float>* bins, float* x,
                           std::complex<float>* z) {
    const auto& t = fftTables2048();
    for (int k = 0; k < 2048; ++k) {
        float ar = bins[k].real(), ai = bins[k].imag();
        float br = (k == 0 ? bins[2048].real() : bins[2048-k].real());
        float bi = (k == 0 ? 0.0f : -bins[2048-k].imag()); // conj
        float er = 0.5f*(ar+br), ei = 0.5f*(ai+bi);
        float wr = t.wN[k].real(), wi = -t.wN[k].imag(); // conj(wN)
        float qr = 0.5f*(ar-br), qi = 0.5f*(ai-bi);
        float orr = wr*qr - wi*qi, oi = wr*qi + wi*qr;
        z[k] = {er - oi, ei + orr}; // e + i*o
    }
    fft2048(z, true); // 1/2048; packed real/imag each carry 1/2
    for (int n = 0; n < 2048; ++n) { x[2*n] = z[n].real(); x[2*n+1] = z[n].imag(); }
}

// Position-keyed stem cache. Audio thread: capture() + read() only,
// no allocation, no locks (atomics + preallocated blocks).
struct StemCache {
    // SIX-STEM SUPER MODE (automatic at LEARN, same model pass):
    // 0 VOCAL, 1 BEAT (residual sum), 2 DRUMS, 3 BASS, 4 OTHER,
    // 5 GUITAR/PIANO CLASS.
    static constexpr int kStemVocal=0,kStemBeat=1,kStemDrums=2,
                         kStemBass=3,kStemOther=4,kStemGtrPiano=5;
    struct Block {
        std::unique_ptr<uint8_t[]> data[kPackChans]; // packed12, uninit
        std::unique_ptr<uint8_t[]> filledBits;       // zeroed, 1 bit/sample
    };
    std::vector<Block> blocks; // sized kMaxBlocks once, entries on demand
    std::atomic<int> blocksAllocated{0};
    std::atomic<bool> needBlock{false}; // capture dropped: worker allocate
    std::atomic<int64_t> needBlockIdx{0}; // v1.0.47 where capture dropped
    std::atomic<float> stemRms[6]{}; // last segment RMS per stem (proof/face)
    // v1.0.48 SMART P0 stems faster: step 9.35s -> 9.9s
    // (overlap 1.65s -> 1.1s, still sin^2/cos^2 partition of
    // unity, sum exact). Made 188.4s: 20 -> 19 segments (-5%
    // inference). No extra threads. Air/fan + bleed at joins
    // still Gutta LUNA gate; local ORT segbench unavailable
    // this run (no linux ORT lib), stated plain in report.
    static constexpr int kStep = kSeg * 18 / 20; // 9.9s step, 1.1s overlap
    std::atomic<int64_t> firstCapIdx{-1};
    std::atomic<int64_t> dirtyFrom{INT64_MAX};
    std::atomic<int64_t> capWrite{0};
    std::atomic<int64_t> rendered{0};
    std::atomic<int64_t> renderedFrom{-1}; // v1.0.50 first rendered idx: stems never sound before it
    std::atomic<long long> etaUpdatedMs{0}; // v1.0.50 ETA heartbeat anchor
    // v1.0.50 programme energy written beyond a latched tail:
    // silence overshoot keeps READY 100, real programme extends.
    std::atomic<double> beyondSq{0}; std::atomic<int64_t> beyondCount{0};
    std::atomic<bool> capturing{false}, rendering{false}, failed{false};
    std::atomic<bool> readyLatched{false};
    std::atomic<bool> transportPlaying{true};
    // MERGED freeze-next: ONE stem cache across Rescue instances.
    // Second instance LEARN numbers still learn; separation refuses
    // (deferredSecond, zero cache) until first ZERO/remove.
    std::atomic<bool> deferredSecond{false};
    std::atomic<long long> ortPeakRssKb{0};
    bool holdsCacheSlot = false; // starter thread only
    static std::atomic<int>& cacheSlot() { static std::atomic<int> g{0}; return g; }
    void releaseCacheSlot() {
        if (holdsCacheSlot) { holdsCacheSlot = false; cacheSlot().store(0); }
    }
    void samplePeakRss() {
#if !defined(_WIN32)
        struct rusage ru{};
        if (getrusage(RUSAGE_SELF, &ru) == 0) {
#if defined(__APPLE__)
            long long kb = (long long)(ru.ru_maxrss / 1024);
#else
            long long kb = (long long)ru.ru_maxrss;
#endif
            long long cur = ortPeakRssKb.load();
            while (kb > cur && !ortPeakRssKb.compare_exchange_weak(cur, kb)) {}
        }
#endif
    }
    // Song-change fingerprint: capture is position-keyed and
    // first-capture-wins, so a new song on the same instance
    // would sound the old song's stems. Incoming audio is
    // compared with the packed capture at the same position;
    // sustained mismatch = different song/take/level: stems
    // stop sounding at once (rendered=0) and the processor
    // invalidates + rearms LEARN. Generation-guarded so a
    // LEARN already pressed for the new song is never killed.
    std::atomic<int> captureGen{0};
    std::atomic<int> songChangedGen{-1};
    int mismatchRun = 0; // audio thread only (legacy counter)
    // v1.0.47 scale-invariant fingerprint: correlation over an
    // 8192-sample window, not absolute difference. A level or
    // chain-EQ change upstream (same song, new gain/shape) used
    // to sustain d>0.04 and kill ready stems; correlation stays
    // high for the same song at any gain, near zero for another.
    double fpSxx=0, fpSyy=0, fpSxy=0; int fpCount=0; // audio only
    std::atomic<float> fpLastCorr{1.0f};
    std::atomic<int> fpWindows{0}, fpBadWindows{0};
    mutable std::atomic<int> audioUsers{0}; // capture/read in-flight gate
    std::atomic<float> progress{0};
    // v1.0.50 span truth (was rendered/capWrite absolute indices:
    // anchor offset/pre-roll/silence overshoot stuck the face at
    // 90-92% after the song was over). % and ETA share one span.
    stemprog::Span spanNow() const {
        return {firstCapIdx.load(), capWrite.load(),
                renderedFrom.load(), rendered.load(),
                readyLatched.load()};
    }
    void refreshProgressEta() {
        auto sp = spanNow();
        if (!sp.latched) setProgress(stemprog::progress01(sp));
        etaSec.store(stemprog::etaSec(sp, kStep, lastSegmentDurMs.load()));
        etaUpdatedMs.store(nowMs());
    }
    // v1.0.46 truthful progress: rendered/captured, allowed to
    // FALL as capture grows (was monotonic bump = face froze at
    // 72 while the worker rendered behind it). 100 only latchReady.
    void setProgress(float cand) {
        progress.store(std::clamp(cand, 0.0f, 0.99f));
    }
    // v1.0.46 heartbeat + queue truth for the face.
    std::atomic<bool> gateQueued{false};
    std::atomic<int> etaSec{-1}; // v1.0.47 heartbeat: ~seconds left, -1 unknown
    std::atomic<long long> lastSegmentMs{0};
    std::atomic<long long> lastSegmentDurMs{0};
    static long long nowMs() {
        return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void latchReady() { readyLatched.store(true); progress.store(1.0f); etaSec.store(0); etaUpdatedMs.store(nowMs()); }
    bool updateStreamingReady() { return readyLatched.load(); }
    int64_t startPosHost = 0;
    double hostSr = 44100;
    std::string modelPath;
    // worker workspace (freed when separation ends, never resident
    // for the life of the instance)
    std::vector<std::complex<float>> wsFrame;
    std::vector<uint8_t> wsGtrMask;
    std::vector<float> wsMag; // v1.0.48 gtr mask mag cache (one sqrt pass)
    std::vector<float> wsSegW, wsSeg, wsCap[2];
    // v1.0.47 parallel ISTFT buffers (vocal/drums/bass/gtr +
    // residual other reuses vocal buffer after accumulate)
    std::vector<float> wsSegs[4];
    std::vector<std::complex<float>> wsZ[2], wsBins[2], wsBlock[2];
    std::vector<float> wsFrameReal[2], wsInvW;
    std::vector<float> accVoc[2], accStem[4][2], accW;
    int64_t accStart = -1; // accum window [accStart, accStart+kSeg)
    std::thread worker;
    std::atomic<bool> stopWorker{false};

    bool allocated() const { return blocksAllocated.load() > 0; }
    size_t packedBytes() const {
        size_t per = (size_t)kPackChans * (kBlock * 3 / 2) + kBlock / 8;
        return per * (size_t)blocksAllocated.load();
    }
    size_t workspaceBytes() const {
        size_t n = wsFrame.capacity() * sizeof(std::complex<float>)
                 + wsGtrMask.capacity() + sizeof(readTable) + sizeof(capTable);
        n += (wsSegW.capacity() + wsSeg.capacity() + accW.capacity()) * sizeof(float);
        for (auto& v : wsCap) n += v.capacity() * sizeof(float);
        for (auto& v : accVoc) n += v.capacity() * sizeof(float);
        for (auto& s : accStem) for (auto& v : s) n += v.capacity() * sizeof(float);
        return n;
    }
    static constexpr size_t ortIoBytes() {
        return (size_t)(4 + 16) * kBins * kFrames * sizeof(float)
             + (size_t)2 * kFrames * kBins * sizeof(std::complex<float>);
    }
    size_t allocatedBytes() const {
        return packedBytes() + workspaceBytes()
             + (rendering.load() ? ortIoBytes() : 0);
    }
    // worker/starter thread only. Allocates blocks up to sample idx.
    void ensureBlocksUpTo(int64_t idx) { ensureBlocksRange(0, idx); }
    // v1.0.47 allocate ONLY the blocks a range touches: the
    // anchor sits up to kPreSec before the LEARN press, so
    // allocating 0..capture would touch hundreds of MB of
    // filled-bitmaps for empty pre-roll. Packed data pages are
    // uninit (resident only when written) either way.
    void ensureBlocksRange(int64_t lo, int64_t hi) {
        if ((int)blocks.size() != kMaxBlocks) blocks.resize(kMaxBlocks);
        int b0 = (int)std::clamp<int64_t>(lo / kBlock, 0, kMaxBlocks);
        int want = (int)std::clamp<int64_t>(hi / kBlock + 1, 0, kMaxBlocks);
        for (int b = b0; b < want; ++b) {
            if (blocks[(size_t)b].data[0]) continue;
            blocks[(size_t)b].filledBits.reset(new uint8_t[kBlock / 8]());
            for (int c = kPackChans - 1; c >= 1; --c)
                blocks[(size_t)b].data[c].reset(new uint8_t[kBlock * 3 / 2]); // uninit: pages touched on write only
            // data[0] published LAST: audio capture keys off it and
            // must never see a half-built block.
            blocks[(size_t)b].data[0].reset(new uint8_t[kBlock * 3 / 2]);
            blocksAllocated.fetch_add(1);
        }
        needBlock.store(false);
    }
    void freeBlocks(bool releaseSlot = true) { // starter/destructor, audio gated by stop()
        for (auto& b : blocks) {
            for (auto& d : b.data) d.reset();
            b.filledBits.reset();
        }
        blocksAllocated.store(0);
        if (releaseSlot) releaseCacheSlot();
    }
    void freeWorkspace() { // worker, separation over
        auto drop = [](auto& v) { v.clear(); v.shrink_to_fit(); };
        drop(wsFrame); drop(wsGtrMask); drop(wsSegW); drop(wsSeg); drop(accW);
        drop(wsInvW);
        for (auto& v : wsSegs) drop(v);
        for (auto& v : wsZ) drop(v);
        for (auto& v : wsBins) drop(v);
        for (auto& v : wsBlock) drop(v);
        for (auto& v : wsFrameReal) drop(v);
        for (auto& v : wsCap) drop(v);
        for (auto& v : accVoc) drop(v);
        for (auto& s : accStem) for (auto& v : s) drop(v);
        accStart = -1;
    }
    bool filledAt(int64_t k) const {
        int b = (int)(k >> kBlockShift);
        if (b < 0 || b >= (int)blocks.size() || !blocks[(size_t)b].filledBits) return false;
        int64_t i = k & (kBlock - 1);
        return (blocks[(size_t)b].filledBits[(size_t)(i >> 3)] >> (i & 7)) & 1;
    }
    float packedAt(int chan, int64_t k) const {
        int b = (int)(k >> kBlockShift);
        if (b < 0 || b >= (int)blocks.size() || !blocks[(size_t)b].data[chan]) return 0.0f;
        return load12(blocks[(size_t)b].data[chan].get(), k & (kBlock - 1));
    }
    // bench/test helper: pack one sample directly (starter/worker
    // thread only, never audio). Harness fills DC/sine truth here.
    void debugSetSample(int64_t k, float capL, float capR, float vocL, float vocR,
                        const float stems[4][2]) {
        ensureBlocksUpTo(k);
        int b = (int)(k >> kBlockShift); int64_t i = k & (kBlock - 1);
        auto& blk = blocks[(size_t)b];
        store12(blk.data[kPCapL].get(), i, capL);
        store12(blk.data[kPCapR].get(), i, capR);
        store12(blk.data[kPVocL].get(), i, vocL);
        store12(blk.data[kPVocR].get(), i, vocR);
        for (int s = 0; s < 4; ++s) for (int c = 0; c < 2; ++c)
            store12(blk.data[stemPackChan(s, c)].get(), i, stems[s][c]);
        blk.filledBits[(size_t)(i >> 3)] |= (uint8_t)(1u << (i & 7));
    }
    // sinc tables (read + capture), built off the audio thread.
    static constexpr int kPhases = 1024, kTaps = 24;
    float readTable[kPhases][kTaps] = {};
    float capTable[kPhases][kTaps] = {};
    bool readTableReady = false;
    double capTableSr = 0;
    static void buildSincTable(float table[kPhases][kTaps], double cutoff) {
        const int half = kTaps / 2;
        for (int ph = 0; ph < kPhases; ++ph) {
            double frac = (double)ph / kPhases; double sum = 0;
            for (int j = 0; j < kTaps; ++j) {
                double d = frac - (j - half + 1);
                double sinc = std::abs(d) < 1e-9 ? cutoff
                    : std::sin(M_PI * cutoff * d) / (M_PI * d);
                double win = 0.5 + 0.5 * std::cos(M_PI * d / half);
                table[ph][j] = (float)(sinc * win); sum += sinc * win;
            }
            for (int j = 0; j < kTaps; ++j) table[ph][j] /= (float)sum;
        }
    }
    void buildReadTable() { buildSincTable(readTable, 0.94); readTableReady = true; }
    // starter thread: tables + first blocks only. The old
    // allocate() zeroed 587MB here; this touches ~9MB.
    // v1.0.47 head start AROUND the capture point (anchor may
    // sit kPreSec earlier): first play never drops samples
    // waiting for the worker to allocate from zero.
    void allocate(int64_t aroundIdx = 0) {
        if (!readTableReady) buildReadTable();
        ensureBlocksRange(std::max<int64_t>(0, aroundIdx - kBlock),
                          aroundIdx + (int64_t)kBlock * 4 - 1);
    }
    // worker only: dirty/tail re-render resets the accum window.
    // Packed data is overwritten on re-finalize; read() is gated
    // by rendered (pulled back first by the caller).
    void clearAccumFrom(int64_t) { accStart = -1; }

    // ---- segment overlap-add (worker thread; harness-testable) ----
    static float segWeight(int64_t start, int i) {
        const int ov = kSeg - kStep;
        float w = 1.0f;
        if (start > 0 && i < ov) { float x = (float)M_PI * 0.5f * (float)i / ov; w = std::sin(x) * std::sin(x); }
        if (i >= kStep) { float x = (float)M_PI * 0.5f * (float)(i - kStep) / ov; w = std::min(w, std::cos(x) * std::cos(x)); }
        return w;
    }
    // v1.0.47 precomputed weights (was trig per sample per stem:
    // 6x485k sin/cos per segment). [0]=first segment, [1]=rest.
    static const float* segWeightTable(bool first) {
        static float tbl[2][kSeg];
        static bool built = false;
        if (!built) { built = true;
            for (int i = 0; i < kSeg; ++i) {
                tbl[0][i] = segWeight(0, i);
                tbl[1][i] = segWeight(kStep, i);
            } }
        return tbl[first ? 0 : 1];
    }
    void ensureAccum() {
        if ((int)accW.size() == kSeg) return;
        accW.assign(kSeg, 0.0f);
        for (auto& v : accVoc) v.assign(kSeg, 0.0f);
        for (auto& s : accStem) for (auto& v : s) v.assign(kSeg, 0.0f);
        accStart = -1;
    }
    // Begin segment at `start`: shift previous tail contribution
    // into the window head, or start clean (first/dirty/tail).
    void beginSegment(int64_t start) {
        ensureAccum();
        const int ov = kSeg - kStep;
        if (accStart == start - kStep) {
            auto shift = [&](std::vector<float>& a) {
                std::memmove(a.data(), a.data() + kStep, (size_t)ov * sizeof(float));
                std::fill(a.begin() + ov, a.end(), 0.0f);
            };
            shift(accW);
            for (auto& v : accVoc) shift(v);
            for (auto& s : accStem) for (auto& v : s) shift(v);
        } else {
            std::fill(accW.begin(), accW.end(), 0.0f);
            for (auto& v : accVoc) std::fill(v.begin(), v.end(), 0.0f);
            for (auto& s : accStem) for (auto& v : s) std::fill(v.begin(), v.end(), 0.0f);
        }
        accStart = start;
        const float* wt = segWeightTable(start == 0);
        for (int i = 0; i < kSeg; ++i) accW[(size_t)i] += wt[i];
    }
    // seg = stereo segment buffer [2*kSeg], already normalized.
    void addVocalSegment(const float* seg) {
        const float* wt = segWeightTable(accStart == 0);
        for (int i = 0; i < kSeg; ++i) {
            float w = wt[i];
            accVoc[0][(size_t)i] += seg[i] * w;
            accVoc[1][(size_t)i] += seg[kSeg + i] * w;
        }
    }
    void addStemSegment(int s, const float* seg) {
        const float* wt = segWeightTable(accStart == 0);
        for (int i = 0; i < kSeg; ++i) {
            float w = wt[i];
            accStem[s][0][(size_t)i] += seg[i] * w;
            accStem[s][1][(size_t)i] += seg[kSeg + i] * w;
        }
    }
    // Pack the final region [accStart, finalizeTo): both overlap
    // contributions are in, divide by true weight sum, quantize.
    void finalizeSegment(int64_t finalizeTo) {
        int64_t n = std::clamp<int64_t>(finalizeTo - accStart, 0, kSeg);
        if (n <= 0) return;
        ensureBlocksRange(accStart, accStart + n - 1);
        if ((int)wsInvW.size() != kSeg) wsInvW.assign(kSeg, 0.0f);
        for (int64_t i = 0; i < n; ++i)
            wsInvW[(size_t)i] = 1.0f / std::max(accW[(size_t)i], 1e-6f);
        // v1.0.47 channel-sequential packing (was per-sample x10
        // channels with block divide each): same values, same
        // quantizer, cache-sequential writes.
        auto packChan = [&](int chan, const std::vector<float>& acc) {
            int64_t i = 0;
            while (i < n) {
                int64_t k = accStart + i;
                if (k < 0 || k >= kMaxSamples) { ++i; continue; }
                int b = (int)(k >> kBlockShift);
                int64_t idx = k & (kBlock - 1);
                int64_t run = std::min<int64_t>(n - i, kBlock - idx);
                uint8_t* base = blocks[(size_t)b].data[chan].get();
                for (int64_t j = 0; j < run; ++j)
                    store12(base, idx + j,
                            acc[(size_t)(i + j)] * wsInvW[(size_t)(i + j)]);
                i += run;
            }
        };
        packChan(kPVocL, accVoc[0]); packChan(kPVocR, accVoc[1]);
        for (int s = 0; s < 4; ++s) for (int c = 0; c < 2; ++c)
            packChan(stemPackChan(s, c), accStem[s][c]);
    }

    // message/starter thread: reset + start capture/render
    void startLearn(int64_t hostPos, double sr, const std::string& model) {
        stop();
        if (!holdsCacheSlot) {
            int expect = 0;
            if (!cacheSlot().compare_exchange_strong(expect, 1)) {
                deferredSecond.store(true); failed.store(true);
                capturing.store(false); rendering.store(false);
                return;
            }
            holdsCacheSlot = true;
        }
        deferredSecond.store(false);
        freeBlocks(false); // fresh song, fresh blocks; own slot held
        // v1.0.47 anchor kPreSec BEFORE the press (was: 0 if
        // press <330s else 30s before -- replay to a clip top
        // earlier than that read/ready=false, stems "not
        // working" until a later play). Wherever the clip
        // starts within kPreSec before the press, replay-top
        // lands inside the cache. Capture point idx is known
        // here, so head-start blocks go around IT.
        startPosHost = hostPos - std::min<int64_t>(hostPos, (int64_t)(sr * kPreSec));
        if (startPosHost < 0) startPosHost = 0;
        allocate((int64_t)std::llround((double)(hostPos - startPosHost)
                                       * (double)kSr / sr));
        if (capTableSr != sr) { // capture sinc for this host rate
            double ratio = (double)kSr / sr;
            buildSincTable(capTable, std::min(1.0, ratio) * 0.94);
            capTableSr = sr;
        }
        capWrite.store(0); rendered.store(0); renderedFrom.store(-1); progress.store(0); readyLatched.store(false); transportPlaying.store(false); beyondSq.store(0); beyondCount.store(0);
        gateQueued.store(false); etaSec.store(-1); lastSegmentMs.store(nowMs()); lastSegmentDurMs.store(0);
        fpSxx = fpSyy = fpSxy = 0; fpCount = 0; fpLastCorr.store(1.0f);
        firstCapIdx.store(-1); dirtyFrom.store(INT64_MAX);
        lastCapHostEnd = INT64_MIN; capPrimed = false; histPos = 0; nextOutIdx = 0;
        failed.store(false);
        captureGen.fetch_add(1); songChangedGen.store(-1); mismatchRun = 0;
        hostSr = sr; // startPosHost set above (v1.0.47 anchor)
        modelPath = model; stopWorker.store(false);
        capturing.store(true); rendering.store(true);
        worker = std::thread([this]{ renderLoop(); });
    }
    void stop() {
        // background-thread only (starter owns join): close the
        // audio gate first, wait out in-flight capture/read, join.
        // Message thread never waits here. Blocks are freed by the
        // caller (startLearn/ZERO) after stop, never under audio.
        stopWorker.store(true); capturing.store(false);
        rendered.store(0); renderedFrom.store(-1); readyLatched.store(false); progress.store(0); etaSec.store(-1); beyondSq.store(0); beyondCount.store(0);
        while (audioUsers.load() > 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (worker.joinable()) worker.join();
        rendering.store(false);
    }
    // ZERO/invalidate: stop, free packed blocks, release the one
    // cache slot so another Rescue instance can claim separation.
    void stopAndRelease() {
        stop(); freeBlocks(true);
        deferredSecond.store(false); failed.store(false);
    }
    ~StemCache() { stop(); releaseCacheSlot(); }

    // audio thread: append input (host sr -> 44.1k windowed-sinc
    // table, anti-aliased; no trig, no alloc, no lock). Position-
    // keyed: seek/replay/loop overwrite the same place. First
    // capture wins. Missing block (seek jumped past allocation):
    // sample dropped, gap stays unfilled, worker allocates and a
    // replay fills it (dirty re-render). Never allocates here.
    int64_t lastCapHostEnd = INT64_MIN; int64_t lastWriteEnd = 0;
    static constexpr int kHist = 256;
    float histL[kHist] = {}, histR[kHist] = {};
    int64_t histPos = 0;        // next input index to write (rel anchor)
    int64_t nextOutIdx = 0;     // next 44.1k output index to emit
    bool capPrimed = false;
    float histAt(const float* h, int64_t idx) const {
        if (idx < 0 || idx >= histPos || idx < histPos - kHist) return 0.0f;
        return h[(size_t)(idx & (kHist - 1))];
    }
    void capture(int64_t hostPos, const float* L, const float* R, int n, bool playing = true) {
        transportPlaying.store(playing);
        audioUsers.fetch_add(1);
        struct Guard{ StemCache* s; ~Guard(){ s->audioUsers.fetch_sub(1); } } guard{this};
        if (!capturing.load() || !playing) return;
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
        const int half = kTaps / 2;
        bool wroteBeyondRendered = false; // v1.0.47 genuine extension only
        for (int i = 0; i < n; ++i) {
            histL[(size_t)(histPos & (kHist - 1))] = L[i];
            histR[(size_t)(histPos & (kHist - 1))] = R[i];
            ++histPos;
            while (true) {
                double p = (double)nextOutIdx / ratio;
                if (p + half >= (double)histPos) break;
                int64_t w = nextOutIdx;
                if (w >= kMaxSamples) { capturing.store(false); break; }
                if (w >= 0) {
                    int b = (int)(w >> kBlockShift);
                    if (b >= (int)blocks.size() || !blocks[(size_t)b].data[0]) {
                        if (!filledAt(w)) { needBlock.store(true); needBlockIdx.store(w); } // dropped; worker allocates
                    } else {
                        float nl, nr;
                        if (hostSr == (double)kSr) { nl = histAt(histL, w); nr = histAt(histR, w); }
                        else {
                            double frac = p - std::floor(p);
                            int ph = std::min(kPhases - 1, (int)(frac * kPhases));
                            const float* coef = capTable[ph];
                            double accL = 0, accR = 0;
                            int64_t c = (int64_t)std::floor(p);
                            for (int j = 0; j < kTaps; ++j) {
                                int64_t kk = c - half + 1 + j;
                                accL += coef[j] * histAt(histL, kk);
                                accR += coef[j] * histAt(histR, kk);
                            }
                            nl = (float)accL; nr = (float)accR;
                        }
                        if (filledAt(w)) {
                            // v1.0.47 fingerprint = correlation over
                            // 8192 filled samples (was absolute
                            // d>0.04 sustained: a level/chain
                            // change on the SAME song killed ready
                            // stems). Same song at any gain/EQ
                            // shape correlates high; a different
                            // song/take correlates near zero.
                            double cx = packedAt(kPCapL, w), cy = packedAt(kPCapR, w);
                            fpSxx += cx*cx + cy*cy;
                            fpSyy += (double)nl*nl + (double)nr*nr;
                            fpSxy += cx*nl + cy*nr;
                            if (++fpCount >= 8192) {
                                double denom = std::sqrt(std::max(1e-18, fpSxx * fpSyy));
                                double corr = fpSxy / denom;
                                fpLastCorr.store((float)corr);
                                fpWindows.fetch_add(1);
                                // Only judge windows with real
                                // programme on both sides; silence
                                // vs silence proves nothing.
                                bool programme = fpSxx > 8192 * 1e-6
                                              && fpSyy > 8192 * 1e-6;
                                if (programme && corr < 0.85) {
                                    fpBadWindows.fetch_add(1);
                                    if (++mismatchRun >= 2
                                        && songChangedGen.load() != captureGen.load()) {
                                        songChangedGen.store(captureGen.load());
                                        rendered.store(0); readyLatched.store(false);
                                        progress.store(0); etaSec.store(-1);
                                        capturing.store(false);
                                    }
                                } else mismatchRun = 0;
                                fpSxx = fpSyy = fpSxy = 0; fpCount = 0;
                            }
                        } else {
                            if (w >= rendered.load()) { wroteBeyondRendered = true;
                                if (readyLatched.load()) {
                                    beyondSq.store(beyondSq.load() + (double)nl*nl + (double)nr*nr);
                                    beyondCount.fetch_add(2); } }
                            if (w < rendered.load()) {
                                int64_t d = dirtyFrom.load();
                                while (w < d && !dirtyFrom.compare_exchange_weak(d, w)) {}
                            }
                            int64_t idx = w & (kBlock - 1);
                            auto& blk = blocks[(size_t)b];
                            store12(blk.data[kPCapL].get(), idx, nl);
                            store12(blk.data[kPCapR].get(), idx, nr);
                            blk.filledBits[(size_t)(idx >> 3)] |= (uint8_t)(1u << (idx & 7));
                        }
                    }
                }
                ++nextOutIdx;
            }
        }
        // v1.0.50 unlatch ONLY on sustained programme past a
        // latched tail (was: any write past rendered+0.25s, so
        // silence overshoot after the song unlatched READY and
        // the face fell to 90-92% and stayed there).
        if (wroteBeyondRendered && readyLatched.load()) {
            double rms = beyondCount.load() > 0
                ? std::sqrt(beyondSq.load() / (double)beyondCount.load()) : 0.0;
            double rmsDb = 20.0 * std::log10(std::max(1e-9, rms));
            if (stemprog::shouldUnlatch((double)beyondCount.load() / kSr, rmsDb)) {
                readyLatched.store(false);
                beyondSq.store(0); beyondCount.store(0);
            }
        } else if (!readyLatched.load()) { beyondSq.store(0); beyondCount.store(0); }
        lastWriteEnd = nextOutIdx; lastCapHostEnd = hostPos + n;
        int64_t cw = capWrite.load();
        while (nextOutIdx > cw && !capWrite.compare_exchange_weak(cw, nextOutIdx)) {}
    }
    // audio thread: cached stems at host position; false = not
    // ready (caller holds clean combined, never silence/glitch).
    // Packed values are final/normalized: no wsum division here.
    bool read(int64_t hostPos, int i, float& vL, float& vR,
              float& bL, float& bR, float& dryL, float& dryR) const {
        audioUsers.fetch_add(1);
        struct Guard{ const StemCache* s; ~Guard(){ s->audioUsers.fetch_sub(1); } } guard{this};
        double idx = (double)(hostPos + i - startPosHost) * (double)kSr / hostSr;
        int64_t k = (int64_t)std::floor(idx);
        // v1.0.47 head/tail truth: sample 0 and the last rendered
        // sample are readable (was k<12 and k+12>=rendered =
        // stems dead at the very top and last ~0.25s... the
        // readyAt margin made it 0.25s). Sinc taps outside
        // [0,rendered) read as silence, never uninit packed data.
        if (k < renderedFrom.load() || k >= rendered.load() || k >= kMaxSamples)
            return false;
        double frac = idx - (double)k;
        if (hostSr == (double)kSr || frac < 1e-9) { // 44.1k direct
            vL = packedAt(kPVocL, k); vR = packedAt(kPVocR, k);
            dryL = packedAt(kPCapL, k); dryR = packedAt(kPCapR, k);
            bL = dryL - vL; bR = dryR - vR; // residual: sums back exact
            return true;
        }
        int ph = std::min(kPhases - 1, (int)(frac * kPhases));
        const float* coef = readTable[ph];
        const int64_t rend = rendered.load();
        auto stem = [&](int chan) {
            double acc = 0;
            for (int j = 0; j < kTaps; ++j) {
                int64_t kk = k - kTaps/2 + 1 + j;
                if (kk >= 0 && kk < rend) acc += coef[j] * packedAt(chan, kk);
            }
            return (float)acc;
        };
        vL = stem(kPVocL); vR = stem(kPVocR);
        dryL = stem(kPCapL); dryR = stem(kPCapR);
        bL = dryL - vL; bR = dryR - vR;
        auto fl = [](float x){ return std::abs(x)<1e-18f?0.0f:x; };
        vL=fl(vL); vR=fl(vR); bL=fl(bL); bR=fl(bR); dryL=fl(dryL); dryR=fl(dryR);
        return true;
    }
    bool readStem(int stem, int64_t hostPos, int i, float& L, float& R) const {
        if (stem == kStemVocal || stem == kStemBeat) {
            float vL,vR,bL,bR,dL,dR;
            if (!read(hostPos, i, vL, vR, bL, bR, dL, dR)) return false;
            L = stem == kStemVocal ? vL : bL; R = stem == kStemVocal ? vR : bR;
            return true;
        }
        int s = stem - kStemDrums; if (s < 0 || s > 3) return false;
        audioUsers.fetch_add(1);
        struct Guard{ const StemCache* sc; ~Guard(){ sc->audioUsers.fetch_sub(1); } } guard{this};
        double idx = (double)(hostPos + i - startPosHost) * (double)kSr / hostSr;
        int64_t k = (int64_t)std::floor(idx);
        if (k < renderedFrom.load() || k >= rendered.load() || k >= kMaxSamples) return false;
        double frac = idx - (double)k;
        if (hostSr == (double)kSr || frac < 1e-9) {
            L = packedAt(stemPackChan(s, 0), k);
            R = packedAt(stemPackChan(s, 1), k);
            return true;
        }
        int ph = std::min(kPhases - 1, (int)(frac * kPhases));
        const float* coef = readTable[ph]; double aL=0,aR=0;
        const int64_t rend = rendered.load();
        for (int j = 0; j < kTaps; ++j) {
            int64_t kk = k - kTaps/2 + 1 + j;
            if (kk < 0 || kk >= rend) continue;
            aL += coef[j] * packedAt(stemPackChan(s, 0), kk);
            aR += coef[j] * packedAt(stemPackChan(s, 1), kk);
        }
        L = (float)aL; R = (float)aR; return true;
    }
    bool readyAt(int64_t hostPos) const {
        double idx = (double)(hostPos - startPosHost) * (double)kSr / hostSr;
        // v1.0.47 top sample and tail sample count as ready
        // (was idx>=1 and 0.25s tail margin = dead at both ends).
        return stemprog::readyAt(spanNow(), idx);
    }
    bool caughtUp() const { return stemprog::shouldLatch(spanNow()); }
    int64_t cacheAhead(int64_t hostPos) const {
        double idx = (double)(hostPos - startPosHost) * (double)kSr / hostSr;
        return rendered.load() - (int64_t)idx;
    }
    // ONE separation at a time across instances (dual-core cap).
    static std::atomic<int>& sepGate() { static std::atomic<int> g{0}; return g; }
    bool gateHeld = false; // worker thread only
    bool tryAcquireGate() {
        if (gateHeld) return true;
        int expect = 0;
        if (sepGate().compare_exchange_strong(expect, 1)) { gateHeld = true; return true; }
        return false;
    }
    void releaseGate() { if (gateHeld) { gateHeld = false; sepGate().store(0); } }
    // Blocking acquire for the worker; false = stop requested.
    // An idle caught-up instance releases the gate (below), so a
    // second Rescue instance is never starved forever by the first.
    bool ensureGate() {
        while (!tryAcquireGate()) {
            gateQueued.store(true); // v1.0.46 face says QUEUED, not SEPARATING
            if (stopWorker.load()) { gateQueued.store(false); return false; }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        gateQueued.store(false);
        return true;
    }
    static int ortIntraThreads() {
        // v1.0.47: 2 on his dual-core class (was 1 on <=4 cores
        // = half the machine idle while stems took 2x the song).
        // Local bench: 1thr 7.3s vs 2thr 5.4s per segment.
        // Audio thread still wins: it is realtime priority,
        // this worker is user-initiated, never realtime.
        return 2;
    }

private:
    void renderLoop() {
#if defined(__APPLE__)
        // v1.0.47 USER_INITIATED (was UTILITY: macOS throttles
        // utility work behind the DAW = stems at ~0.46x realtime
        // live). He pressed LEARN and is waiting on these stems;
        // that is user-initiated work by definition.
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0);
#elif defined(_WIN32)
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
        // dual-core cap: queue behind any other separating instance
        if (!ensureGate()) { rendering.store(false); return; }
        struct GateGuard { StemCache* s; ~GateGuard() { s->releaseGate(); } } gateGuard{this};
#ifdef DGUTTA_HAVE_ORT
        const OrtApi* ort = OrtGetApiBase()->GetApi(ORT_API_VERSION);
        OrtEnv* env = nullptr; OrtSession* sess = nullptr;
        OrtSessionOptions* opts = nullptr;
        if (ort->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "rescue", &env) ||
            ort->CreateSessionOptions(&opts)) { failed.store(true); freeWorkspace(); return; }
        // v1.0.47 2 inference threads (see ortIntraThreads).
        // Same model/math; Air segment time is the LUNA gate.
        ort->SetIntraOpNumThreads(opts, ortIntraThreads());
        ort->SetSessionGraphOptimizationLevel(opts, ORT_ENABLE_ALL);
        ort->SetInterOpNumThreads(opts, 1);
        ort->SetSessionExecutionMode(opts, ORT_SEQUENTIAL);
        // v1.0.47 denormals flushed (int8 dequant tails can go
        // denormal = 10-100x slow paths on Intel). Intra-op
        // spinning OFF: on a dual-core, spinning ORT threads
        // steal the cores from the parallel ISTFT/STFT phase.
        ort->AddSessionConfigEntry(opts, "session.set_denormal_as_zero", "1");
        ort->AddSessionConfigEntry(opts, "session.intra_op.allow_spinning", "0");
        // MERGED ARENA CAP (measured, ort-arena.py): arena+pattern
        // ON retained 2,146MB RSS; OFF ~418MB retained, identical
        // output. OFF always; transient peak remains LUNA gate.
        ort->DisableCpuMemArena(opts);
        ort->DisableMemPattern(opts);
        samplePeakRss();
#if defined(_WIN32)
        std::wstring widePath(modelPath.begin(), modelPath.end());
        if (ort->CreateSession(env, widePath.c_str(), opts, &sess)) {
#else
        if (ort->CreateSession(env, modelPath.c_str(), opts, &sess)) {
#endif
            failed.store(true); rendering.store(false); freeWorkspace(); return; }
        const int step = kStep;
        // v1.0.47 preallocated ORT in/out, reused every segment
        // (was CreateTensor/Run-alloc/Release churn per segment
        // with the arena OFF). Output buffer 16xbinsxframes.
        std::vector<float> ortInput((size_t)4 * kBins * kFrames);
        std::vector<float> ortOutput((size_t)16 * kBins * kFrames);
        OrtMemoryInfo* ortMem = nullptr;
        OrtValue* ortInV = nullptr; OrtValue* ortOutV = nullptr;
        { int64_t inDims[4] = {1, 4, kBins, kFrames};
          int64_t outDims[4] = {1, 16, kBins, kFrames};
          if (!ort->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &ortMem)) {
              ort->CreateTensorWithDataAsOrtValue(ortMem, ortInput.data(),
                  ortInput.size() * sizeof(float), inDims, 4,
                  ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &ortInV);
              ort->CreateTensorWithDataAsOrtValue(ortMem, ortOutput.data(),
                  ortOutput.size() * sizeof(float), outDims, 4,
                  ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &ortOutV);
          } }
        int64_t nextStart = -1;
        releaseGate(); // v1.0.50 primed+armed at LEARN, gate only for inference
        while (!stopWorker.load() && nextStart < 0) {
            ensureBlocksRange(std::max<int64_t>(0, capWrite.load() - kBlock),
                              capWrite.load() + kBlock);
            int64_t fc = firstCapIdx.load();
            if (fc >= 0) nextStart = (fc / step) * step;
            else std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        if (nextStart < 0) { rendering.store(false); freeWorkspace(); return; }
        int64_t lastHave = -1; int64_t tailRenderedHave = -1;
        int64_t primedStart = -1; // v1.0.50 first-segment prime done for this start
        const int64_t firstSegStart = nextStart;
        auto lastGrow = std::chrono::steady_clock::now();
        std::vector<float>& input = ortInput; // preallocated above
        std::vector<std::complex<float>> spec((size_t)2 * kFrames * kBins);
        while (!stopWorker.load()) {
            // stay ahead of capture, around it (anchor pre-roll
            // blocks are never allocated/touched)
            ensureBlocksRange(std::max<int64_t>(0, capWrite.load() - kBlock),
                              capWrite.load() + kBlock);
            if (needBlock.load()) {
                int64_t nb = needBlockIdx.load();
                ensureBlocksRange(std::max<int64_t>(0, nb - kBlock), nb + kBlock);
                needBlock.store(false);
            }
            int64_t dirty = dirtyFrom.exchange(INT64_MAX);
            if (dirty < nextStart) {
                nextStart = (dirty / step) * step;
                if (primedStart >= nextStart) primedStart = -1;
                if (rendered.load() > nextStart) rendered.store(nextStart);
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
                clearAccumFrom(nextStart);
                tailRenderedHave = -1;
            }
            int64_t have = capWrite.load();
            // v1.0.50 % + ETA from the same captured span, every
            // worker pass; face ETA counts down between passes.
            refreshProgressEta();
            if (have != lastHave) { lastHave = have;
                lastGrow = std::chrono::steady_clock::now(); }
            bool idle = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - lastGrow).count() > 800;
            bool stopped = !transportPlaying.load();
            if (have < nextStart + kSeg) {
                // v1.0.50 PRIME: first segment renders its captured
                // top at 3s (padded) instead of waiting 11s+infer;
                // full segment re-renders over it below. Capture was
                // armed at the LEARN push, so the top is real audio.
                if (stemprog::shouldPrime(nextStart == firstSegStart,
                        primedStart == nextStart, have - nextStart, kSeg)
                    && !readyLatched.load()) {
                    if (!ensureGate()) break;
                    { long long segT0 = nowMs();
                      if (!renderSegment(ort, sess, nextStart, input, spec, have, ortInV, ortOutV, ortOutput.data())) break;
                      lastSegmentDurMs.store(nowMs() - segT0);
                      lastSegmentMs.store(nowMs()); }
                    if (renderedFrom.load() < 0) renderedFrom.store(nextStart);
                    rendered.store(have); primedStart = nextStart;
                    samplePeakRss(); refreshProgressEta();
                    continue;
                }
                if (stemprog::shouldTail(have, nextStart, stopped,
                        std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - lastGrow).count(),
                        tailRenderedHave)) {
                    if (rendered.load() > nextStart) {
                        rendered.store(nextStart);
                        std::this_thread::sleep_for(std::chrono::milliseconds(60));
                        clearAccumFrom(nextStart);
                    }
                    if (!ensureGate()) break;
                    { long long segT0 = nowMs();
                      if (!renderSegment(ort, sess, nextStart, input, spec, have, ortInV, ortOutV, ortOutput.data())) break;
                      lastSegmentDurMs.store(nowMs() - segT0);
                      lastSegmentMs.store(nowMs()); }
                    if (renderedFrom.load() < 0) renderedFrom.store(nextStart);
                    rendered.store(have); samplePeakRss();
                    tailRenderedHave = have;
                    latchReady(); refreshProgressEta();
                    lastGrow = std::chrono::steady_clock::now();
                    continue;
                }
                if (have > kSr && rendered.load() >= have - 1024) latchReady();
                updateStreamingReady();
                releaseGate(); // idle/caught-up: second instance may separate
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                continue;
            }
            if (tailRenderedHave >= 0 || primedStart == nextStart) {
                if (rendered.load() > nextStart) rendered.store(nextStart);
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
                clearAccumFrom(nextStart);
                tailRenderedHave = -1;
            }
            if (!ensureGate()) break;
            { long long segT0 = nowMs();
              if (!renderSegment(ort, sess, nextStart, input, spec, nextStart + step, ortInV, ortOutV, ortOutput.data())) break;
              lastSegmentDurMs.store(nowMs() - segT0);
              lastSegmentMs.store(nowMs()); }
            if (renderedFrom.load() < 0) renderedFrom.store(nextStart);
            rendered.store(nextStart + step);
            refreshProgressEta();
            updateStreamingReady();
            nextStart += step;
            if (nextStart >= kMaxSamples) break;
        }
        if (ortInV) ort->ReleaseValue(ortInV);
        if (ortOutV) ort->ReleaseValue(ortOutV);
        if (ortMem) ort->ReleaseMemoryInfo(ortMem);
        if (sess) ort->ReleaseSession(sess);
        if (opts) ort->ReleaseSessionOptions(opts);
        if (env) ort->ReleaseEnv(env);
#else
        failed.store(true); // no ORT in this build: realtime fallback
#endif
        freeWorkspace(); // workspace never resident past separation
        rendering.store(false);
    }
#ifdef DGUTTA_HAVE_ORT
    // finalizeTo = nextStart+step (full) or have (tail).
    bool renderSegment(const OrtApi* ort, OrtSession* sess, int64_t start,
                       std::vector<float>& input,
                       std::vector<std::complex<float>>& spec,
                       int64_t finalizeTo,
                       OrtValue* preInV = nullptr, OrtValue* preOutV = nullptr,
                       float* preOut = nullptr) {
        int64_t have = capWrite.load();
        // unpack captured segment (unfilled gap = silence, truthful)
        // v1.0.47 block-sequential (was per-sample filledAt/packedAt
        // with block divides x2 channels).
        for (int c = 0; c < 2; ++c) if ((int)wsCap[c].size() != kSeg) wsCap[c].assign(kSeg, 0.0f);
        double mean = 0, sq = 0;
        for (int i = 0; i < kSeg; ++i) { wsCap[0][(size_t)i] = 0.0f; wsCap[1][(size_t)i] = 0.0f; }
        for (int64_t i = 0; i < kSeg; ) {
            int64_t k = start + i;
            if (k < 0 || k >= have) { ++i; continue; }
            int b = (int)(k >> kBlockShift);
            if (b >= (int)blocks.size() || !blocks[(size_t)b].data[0]) {
                i += std::min<int64_t>(kSeg - i, kBlock - (k & (kBlock - 1)));
                continue;
            }
            int64_t idx = k & (kBlock - 1);
            int64_t run = std::min<int64_t>({(int64_t)kSeg - i, kBlock - idx, have - k});
            const uint8_t* bits = blocks[(size_t)b].filledBits.get();
            const uint8_t* dL = blocks[(size_t)b].data[kPCapL].get();
            const uint8_t* dR = blocks[(size_t)b].data[kPCapR].get();
            for (int64_t j = 0; j < run; ++j) {
                int64_t ii = idx + j;
                if ((bits[(size_t)(ii >> 3)] >> (ii & 7)) & 1) {
                    float l = load12(dL, ii), r = load12(dR, ii);
                    wsCap[0][(size_t)(i + j)] = l; wsCap[1][(size_t)(i + j)] = r;
                    mean += l + r; sq += (double)l*l + (double)r*r;
                }
            }
            i += run;
        }
        mean /= (2.0 * kSeg);
        double stdv = std::sqrt(std::max(1e-12, sq / (2.0 * kSeg) - mean * mean));
        beginSegment(start);
        if (stdv < 1e-4) { // near-silent: no inference, weights still land
            finalizeSegment(finalizeTo); // acc holds prev tail only, normalized
            return true;
        }
#ifdef DGUTTA_FIXED_STD
        stdv = DGUTTA_FIXED_STD;
#endif
        // v1.0.47 STFT: real-FFT packing, both channels in
        // parallel (ORT idles during STFT), blocked transpose
        // into model layout [ch][bin][frame] (was strided
        // scatter per bin). spec[ch][frame][bin] stays the
        // frame-major working copy.
        for (int w = 0; w < 2; ++w) {
            if ((int)wsZ[w].size() != 2048) wsZ[w].assign(2048, {});
            if ((int)wsBins[w].size() != kBins) wsBins[w].assign(kBins, {});
            if ((int)wsFrameReal[w].size() != kNfft) wsFrameReal[w].assign(kNfft, 0.0f);
        }
        auto stftChan = [&](int ch) {
            float* fr = wsFrameReal[ch].data();
            const float inv = 1.0f / std::sqrt((float)kNfft);
            const float invStd = (float)(1.0 / stdv);
            for (int t = 0; t < kFrames; ++t) {
                for (int i = 0; i < kNfft; ++i) {
                    int64_t pos = (int64_t)t * kHop - kNfft/2 + i;
                    float s = (pos >= 0 && pos < kSeg) ? wsCap[ch][(size_t)pos] : 0.0f;
                    fr[i] = (s - (float)mean) * invStd;
                }
                fftRealForward(fr, wsBins[ch].data(), wsZ[ch].data());
                std::complex<float>* dst = &spec[((size_t)ch * kFrames + t) * kBins];
                for (int b = 0; b < kBins; ++b) dst[b] = wsBins[ch][(size_t)b] * inv;
            }
            // blocked transpose spec[frame][bin] -> input[bin][frame]
            for (int b0 = 0; b0 < kBins; b0 += 64) {
                int bEnd = std::min(kBins, b0 + 64);
                for (int b = b0; b < bEnd; ++b) {
                    float* inRe = &input[((size_t)(ch*2) * kBins + b) * kFrames];
                    float* inIm = &input[((size_t)(ch*2+1) * kBins + b) * kFrames];
                    for (int t = 0; t < kFrames; ++t) {
                        auto v = spec[((size_t)ch * kFrames + t) * kBins + b];
                        inRe[t] = v.real(); inIm[t] = v.imag();
                    }
                }
            }
        };
        { std::thread th([&]{ stftChan(1); }); stftChan(0); th.join(); }
        // v1.0.47 preallocated in/out values reused; fallback to
        // per-segment allocation only if prealloc Run refuses.
        OrtMemoryInfo* mem = nullptr; OrtValue* inV = preInV; OrtValue* outV = preOutV;
        bool ownValues = false;
        const char* inNames[] = {"mix_spec"}; const char* outNames[] = {"stems_spec"};
        bool ok = false;
        if (inV && outV)
            ok = !ort->Run(sess, nullptr, inNames, (const OrtValue* const*)&inV, 1,
                           outNames, 1, &outV);
        float* out = ok ? preOut : nullptr;
        if (!ok) {
            int64_t dims[4] = {1, 4, kBins, kFrames};
            inV = nullptr; outV = nullptr; ownValues = true;
            if (ort->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mem))
                return false;
            ok = !ort->CreateTensorWithDataAsOrtValue(mem, input.data(),
                        input.size() * sizeof(float), dims, 4,
                        ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inV);
            if (ok && ort->Run(sess, nullptr, inNames, (const OrtValue* const*)&inV, 1,
                               outNames, 1, &outV)) {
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
            if (ok) ok = !ort->GetTensorMutableData(outV, (void**)&out);
        }
        if (!ok || !out) { failed.store(true);
            if (ownValues) {
                if (inV) ort->ReleaseValue(inV); if (outV) ort->ReleaseValue(outV);
                if (mem) ort->ReleaseMemoryInfo(mem);
            }
            return false; }
        // sources drums0/bass1/other2/vocals3, ch = source*4+(Lre,Lim,Rre,Rim)
        // sustained mask from OTHER, uint8, layout [ch][bin][frame]
        // (v1.0.47: sequential write here, sequential read in the
        // blocked ISTFT gather; was [ch][frame][bin] strided both).
        if (wsGtrMask.size() != (size_t)2*kFrames*kBins) wsGtrMask.assign((size_t)2*kFrames*kBins, 0);
        auto& gtrMask = wsGtrMask;
        for (int ch = 0; ch < 2; ++ch)
            for (int b = 0; b < kBins; ++b) {
                const float* re = &out[((size_t)(2*4 + ch*2) * kBins + b) * kFrames];
                const float* im = &out[((size_t)(2*4 + ch*2 + 1) * kBins + b) * kFrames];
                if (wsMag.size() != (size_t)kFrames) wsMag.assign(kFrames, 0.0f);
                double mMean = 0;
                for (int tt = 0; tt < kFrames; ++tt) {
                    wsMag[(size_t)tt] = std::sqrt(re[tt]*re[tt] + im[tt]*im[tt]);
                    mMean += wsMag[(size_t)tt];
                }
                mMean /= kFrames;
                float freq = (float)b * kSr / kNfft;
                float band = std::clamp((freq-70.0f)/60.0f,0.0f,1.0f)
                           * std::clamp((6500.0f-freq)/2500.0f,0.0f,1.0f);
                uint8_t* mDst = &gtrMask[((size_t)ch*kBins+b)*kFrames];
                for (int tt = 0; tt < kFrames; ++tt) {
                    float mag = wsMag[(size_t)tt]; // cached, same value
                    float sustain = (float)std::clamp(mMean/(mag+1e-9), 0.0, 1.0);
                    float m = band * sustain * sustain;
                    mDst[tt] = (uint8_t)std::lround(std::clamp(m, 0.0f, 1.0f) * 255.0f);
                }
            }
        // frame-overlap weight, deterministic: compute once
        if ((int)wsSegW.size() != kSeg) {
            wsSegW.assign(kSeg, 0.0f);
            for (int tt = 0; tt < kFrames; ++tt)
                for (int i = 0; i < kNfft; ++i) {
                    int64_t pos = (int64_t)tt * kHop - kNfft/2 + i;
                    if (pos >= 0 && pos < kSeg) wsSegW[(size_t)pos] += 1.0f;
                }
        }
        auto& segW = wsSegW;
        for (int w = 0; w < 4; ++w)
            if (wsSegs[w].size() != (size_t)2*kSeg) wsSegs[w].assign((size_t)2*kSeg, 0.0f);
        // ISTFT one stem into segBuf[2*kSeg]; kind: 0 drums 1 bass
        // 3 gtr-class 4 vocal (LF bleed cut). v1.0.47: NO kind 2
        // (other-rest ISTFT dropped; residual below). Real-FFT
        // inverse + blocked gather from [bin][frame] layout.
        // workerSlot picks the per-thread scratch (0/1).
        auto istftStem = [&](int kind, float scale, std::vector<float>& segBuf,
                             int workerSlot){
            std::fill(segBuf.begin(), segBuf.end(), 0.0f);
            const float sqrtN = std::sqrt((float)kNfft);
            for (int ch = 0; ch < 2; ++ch) {
                const int src = kind == 4 ? 3 : kind == 3 ? 2 : kind;
                const float* reBase = &out[((size_t)(src*4 + ch*2) * kBins) * kFrames];
                const float* imBase = &out[((size_t)(src*4 + ch*2 + 1) * kBins) * kFrames];
                // gather frames in blocks of 64: per bin, 64
                // sequential frame values (cache-friendly), into
                // frame-major bins block [64][kBins]
                auto& block = wsBlock[workerSlot];
                if (block.size() != (size_t)64*kBins) block.assign((size_t)64*kBins, {});
                for (int t0 = 0; t0 < kFrames; t0 += 64) {
                    int tEnd = std::min(kFrames, t0 + 64);
                    for (int b = 0; b < kBins; ++b) {
                        const float* re = reBase + (size_t)b * kFrames + t0;
                        const float* im = imBase + (size_t)b * kFrames + t0;
                        float mul = sqrtN;
                        if (kind == 4) {
                            float freq = (float)b * kSr / kNfft;
                            mul *= std::clamp((freq - 70.0f) / 80.0f, 0.05f, 1.0f);
                        }
                        if (kind == 3) {
                            const uint8_t* mRow = &gtrMask[((size_t)ch*kBins+b)*kFrames + t0];
                            for (int t = t0; t < tEnd; ++t) {
                                float m = mRow[t - t0] / 255.0f * mul;
                                block[((size_t)(t - t0)) * kBins + b] =
                                    {re[t - t0] * m, im[t - t0] * m};
                            }
                        } else {
                            for (int t = t0; t < tEnd; ++t)
                                block[((size_t)(t - t0)) * kBins + b] =
                                    {re[t - t0] * mul, im[t - t0] * mul};
                        }
                    }
                    for (int t = t0; t < tEnd; ++t) {
                        fftRealInverse(&block[((size_t)(t - t0)) * kBins],
                                       wsFrameReal[workerSlot].data(),
                                       wsZ[workerSlot].data());
                        const float* fr = wsFrameReal[workerSlot].data();
                        int64_t base = (int64_t)t * kHop - kNfft/2;
                        int i0 = (int)std::max<int64_t>(0, -base);
                        int i1 = (int)std::min<int64_t>(kNfft, kSeg - base);
                        float* dst = &segBuf[(size_t)ch*kSeg + base];
                        for (int i = i0; i < i1; ++i) dst[i] += fr[i];
                    }
                }
            }
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < kSeg; ++i)
                    segBuf[(size_t)ch*kSeg + i] =
                        segBuf[(size_t)ch*kSeg + i] / std::max(segW[(size_t)i], 1e-6f) * scale;
        };
        double stemPow[6] = {};
        // v1.0.47 ISTFTs 2-wide while ORT idles: vocal+drums,
        // then bass+guitar-class. Other-rest is NOT ISTFT'd.
        { std::thread th([&]{ istftStem(0, (float)stdv, wsSegs[1], 1); });
          istftStem(4, 1.0f, wsSegs[0], 0); th.join(); }
        { std::thread th([&]{ istftStem(3, (float)stdv, wsSegs[3], 1); });
          istftStem(1, (float)stdv, wsSegs[2], 0); th.join(); }
        // vocal kill-pop + mean removal, then accumulate
        auto& seg = wsSegs[0];
        for (int ch=0; ch<2; ++ch) {
            float* v = &seg[(size_t)ch*kSeg];
            for (int i=2;i<kSeg-2;++i){
                float d1=std::abs(v[i+1]-v[i]);
                float dp=std::abs(v[i-1]-v[i-2]), dn=std::abs(v[i+2]-v[i+1]);
                if (d1>0.06f && dp<0.036f && dn<0.036f) v[i+1]=0.5f*(v[i]+v[i+2]);
            }
        }
        double mL=0,mR=0;
        for (int i=0;i<kSeg;++i){ mL+=seg[(size_t)i]; mR+=seg[(size_t)kSeg+i]; }
        mL/=kSeg; mR/=kSeg;
        for (int i=0;i<kSeg;++i){
            seg[(size_t)i] = (seg[(size_t)i] - (float)mL) * (float)stdv;
            seg[(size_t)kSeg+i] = (seg[(size_t)kSeg+i] - (float)mR) * (float)stdv;
            float vL = seg[(size_t)i], vR = seg[(size_t)kSeg+i];
            stemPow[kStemVocal] += (double)vL*vL + (double)vR*vR;
            float beatL = wsCap[0][(size_t)i] - vL;
            stemPow[kStemBeat] += (double)beatL*beatL;
        }
        addVocalSegment(seg.data());
        // v1.0.47 other-rest = capture - vocal - drums - bass -
        // guitar-class (time domain, into the freed vocal
        // buffer). Sum of all stems = capture exact; measured
        // vs masked other-rest on Made For This: corr 0.983,
        // diff -48.5dBFS, RMS +0.2dB. One ISTFT saved/segment.
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < kSeg; ++i)
                seg[(size_t)ch*kSeg + i] = wsCap[ch][(size_t)i]
                    - seg[(size_t)ch*kSeg + i]
                    - wsSegs[1][(size_t)ch*kSeg + i]
                    - wsSegs[2][(size_t)ch*kSeg + i]
                    - wsSegs[3][(size_t)ch*kSeg + i];
        // stem order for add: 0 drums(wsSegs1) 1 bass(wsSegs2)
        // 2 other-rest(seg) 3 gtr(wsSegs3)
        const std::vector<float>* stemBufs[4] = {&wsSegs[1], &wsSegs[2], &seg, &wsSegs[3]};
        for (int s = 0; s < 4; ++s) {
            const auto& sb = *stemBufs[s];
            for (int i=0;i<kSeg;++i){
                float eL = sb[(size_t)i], eR = sb[(size_t)kSeg+i];
                stemPow[kStemDrums + s] += (double)eL*eL + (double)eR*eR;
            }
            addStemSegment(s, sb.data());
        }
        finalizeSegment(finalizeTo);
        for (int s = 0; s < 6; ++s)
            stemRms[s].store((float)std::sqrt(stemPow[s] / (2.0 * kSeg)));
        if (ownValues) {
            if (inV) ort->ReleaseValue(inV); if (outV) ort->ReleaseValue(outV);
            if (mem) ort->ReleaseMemoryInfo(mem);
        }
        return true;
    }
#endif
};

} // namespace scnetcache
