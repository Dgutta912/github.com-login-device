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
// Thread cap (dual-core): ORT intra-op 1 thread on <=4 cores
// (was 2), ISTFTs sequential on the worker (was a fresh thread
// per segment 2-wide), and ONE separation at a time across all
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
#if defined(__APPLE__)
#include <pthread.h>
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
static constexpr int kMaxSec = 360;      // 6 min capture/cache cap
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
    std::atomic<float> stemRms[6]{}; // last segment RMS per stem (proof/face)
    static constexpr int kStep = kSeg * 17 / 20; // 9.35s step, 1.65s overlap
    std::atomic<int64_t> firstCapIdx{-1};
    std::atomic<int64_t> dirtyFrom{INT64_MAX};
    std::atomic<int64_t> capWrite{0};
    std::atomic<int64_t> rendered{0};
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
    int mismatchRun = 0; // audio thread only
    mutable std::atomic<int> audioUsers{0}; // capture/read in-flight gate
    std::atomic<float> progress{0};
    static float sepProgressCandidate(int64_t rendered_, int64_t have) {
        double denom = std::max<double>((double)have, (double)kSr * 20.0);
        return (float)std::clamp((double)rendered_ / denom, 0.0, 0.99);
    }
    // v1.0.46 truthful progress: rendered/captured, allowed to
    // FALL as capture grows (was monotonic bump = face froze at
    // 72 while the worker rendered behind it). 100 only latchReady.
    void setProgress(float cand) {
        progress.store(std::clamp(cand, 0.0f, 0.99f));
    }
    // v1.0.46 heartbeat + queue truth for the face.
    std::atomic<bool> gateQueued{false};
    std::atomic<long long> lastSegmentMs{0};
    std::atomic<long long> lastSegmentDurMs{0};
    static long long nowMs() {
        return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void latchReady() { readyLatched.store(true); progress.store(1.0f); }
    bool updateStreamingReady() { return readyLatched.load(); }
    int64_t startPosHost = 0;
    double hostSr = 44100;
    std::string modelPath;
    // worker workspace (freed when separation ends, never resident
    // for the life of the instance)
    std::vector<std::complex<float>> wsFrame;
    std::vector<uint8_t> wsGtrMask;
    std::vector<float> wsSegW, wsSeg, wsCap[2];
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
    void ensureBlocksUpTo(int64_t idx) {
        if ((int)blocks.size() != kMaxBlocks) blocks.resize(kMaxBlocks);
        int want = (int)std::clamp<int64_t>(idx / kBlock + 1, 0, kMaxBlocks);
        for (int b = 0; b < want; ++b) {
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
    void allocate() {
        if (!readTableReady) buildReadTable();
        ensureBlocksUpTo((int64_t)kBlock * 4 - 1); // ~12s head start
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
        for (int i = 0; i < kSeg; ++i) accW[(size_t)i] += segWeight(start, i);
    }
    // seg = stereo segment buffer [2*kSeg], already normalized.
    void addVocalSegment(const float* seg) {
        for (int i = 0; i < kSeg; ++i) {
            float w = segWeight(accStart, i);
            accVoc[0][(size_t)i] += seg[i] * w;
            accVoc[1][(size_t)i] += seg[kSeg + i] * w;
        }
    }
    void addStemSegment(int s, const float* seg) {
        for (int i = 0; i < kSeg; ++i) {
            float w = segWeight(accStart, i);
            accStem[s][0][(size_t)i] += seg[i] * w;
            accStem[s][1][(size_t)i] += seg[kSeg + i] * w;
        }
    }
    // Pack the final region [accStart, finalizeTo): both overlap
    // contributions are in, divide by true weight sum, quantize.
    void finalizeSegment(int64_t finalizeTo) {
        int64_t n = std::clamp<int64_t>(finalizeTo - accStart, 0, kSeg);
        if (n <= 0) return;
        ensureBlocksUpTo(accStart + n - 1);
        for (int64_t i = 0; i < n; ++i) {
            int64_t k = accStart + i;
            if (k < 0 || k >= kMaxSamples) continue;
            int b = (int)(k >> kBlockShift); int64_t idx = k & (kBlock - 1);
            auto& blk = blocks[(size_t)b];
            float inv = 1.0f / std::max(accW[(size_t)i], 1e-6f);
            store12(blk.data[kPVocL].get(), idx, accVoc[0][(size_t)i] * inv);
            store12(blk.data[kPVocR].get(), idx, accVoc[1][(size_t)i] * inv);
            for (int s = 0; s < 4; ++s) for (int c = 0; c < 2; ++c)
                store12(blk.data[stemPackChan(s, c)].get(), idx,
                        accStem[s][c][(size_t)i] * inv);
        }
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
        allocate();
        if (capTableSr != sr) { // capture sinc for this host rate
            double ratio = (double)kSr / sr;
            buildSincTable(capTable, std::min(1.0, ratio) * 0.94);
            capTableSr = sr;
        }
        capWrite.store(0); rendered.store(0); progress.store(0); readyLatched.store(false); transportPlaying.store(true);
        gateQueued.store(false); lastSegmentMs.store(nowMs()); lastSegmentDurMs.store(0);
        firstCapIdx.store(-1); dirtyFrom.store(INT64_MAX);
        lastCapHostEnd = INT64_MIN; capPrimed = false; histPos = 0; nextOutIdx = 0;
        failed.store(false);
        captureGen.fetch_add(1); songChangedGen.store(-1); mismatchRun = 0;
        // anchor at song start when LEARN is mashed early, so
        // replay-from-the-top hits the cache. Late: 30s before.
        startPosHost = hostPos < (int64_t)(sr * 330) ? 0
                       : hostPos - (int64_t)(sr * 30);
        hostSr = sr;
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
        rendered.store(0); readyLatched.store(false); progress.store(0);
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
                        if (!filledAt(w)) needBlock.store(true); // dropped; worker allocates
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
                            // fingerprint vs packed capture (quant step
                            // 1/1024; same-song replay matches near-exact)
                            float d = std::abs(nl - packedAt(kPCapL, w))
                                    + std::abs(nr - packedAt(kPCapR, w));
                            if (d > 0.04f) {
                                if (++mismatchRun >= 8192
                                    && songChangedGen.load() != captureGen.load()) {
                                    songChangedGen.store(captureGen.load());
                                    rendered.store(0); readyLatched.store(false);
                                    progress.store(0); // v1.0.46 no stale % on song change
                                    capturing.store(false);
                                }
                            } else if (mismatchRun > 0) mismatchRun -= 4;
                        } else {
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
        if (nextOutIdx > rendered.load() + kSr / 4) readyLatched.store(false);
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
        if (k < kTaps/2 || k + kTaps/2 >= rendered.load() || k + kTaps/2 >= kMaxSamples)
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
        auto stem = [&](int chan) {
            double acc = 0;
            for (int j = 0; j < kTaps; ++j)
                acc += coef[j] * packedAt(chan, k - kTaps/2 + 1 + j);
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
        if (k < kTaps/2 || k + kTaps/2 >= rendered.load()
            || k + kTaps/2 >= kMaxSamples) return false;
        double frac = idx - (double)k;
        if (hostSr == (double)kSr || frac < 1e-9) {
            L = packedAt(stemPackChan(s, 0), k);
            R = packedAt(stemPackChan(s, 1), k);
            return true;
        }
        int ph = std::min(kPhases - 1, (int)(frac * kPhases));
        const float* coef = readTable[ph]; double aL=0,aR=0;
        for (int j = 0; j < kTaps; ++j) {
            int64_t kk = k - kTaps/2 + 1 + j;
            aL += coef[j] * packedAt(stemPackChan(s, 0), kk);
            aR += coef[j] * packedAt(stemPackChan(s, 1), kk);
        }
        L = (float)aL; R = (float)aR; return true;
    }
    bool readyAt(int64_t hostPos) const {
        double idx = (double)(hostPos - startPosHost) * (double)kSr / hostSr;
        return idx >= 1 && idx < (double)rendered.load() - kSr/4;
    }
    bool caughtUp() const {
        if (readyLatched.load()) return true;
        int64_t have = capWrite.load();
        return have > kSr && rendered.load() >= have - 1024;
    }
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
        unsigned cores = std::thread::hardware_concurrency();
        return (cores > 0 && cores <= 4) ? 1 : 2;
    }

private:
    void renderLoop() {
#if defined(__APPLE__)
        pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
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
        // bench-genius3: 1 inference thread on <=4-core machines
        // (was 2 + ISTFT helper = oversubscribed dual-core Air).
        // Same model/math; speed re-measure owed on the Air.
        ort->SetIntraOpNumThreads(opts, ortIntraThreads());
        ort->SetSessionGraphOptimizationLevel(opts, ORT_ENABLE_ALL);
        ort->SetInterOpNumThreads(opts, 1);
        ort->SetSessionExecutionMode(opts, ORT_SEQUENTIAL);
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
        int64_t nextStart = -1;
        while (!stopWorker.load() && nextStart < 0) {
            ensureBlocksUpTo(capWrite.load() + kBlock);
            int64_t fc = firstCapIdx.load();
            if (fc >= 0) nextStart = (fc / step) * step;
            else std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        if (nextStart < 0) { rendering.store(false); freeWorkspace(); return; }
        int64_t lastHave = -1; int64_t tailRenderedHave = -1;
        auto lastGrow = std::chrono::steady_clock::now();
        std::vector<float> input((size_t)4 * kBins * kFrames);
        std::vector<std::complex<float>> spec((size_t)2 * kFrames * kBins);
        while (!stopWorker.load()) {
            ensureBlocksUpTo(capWrite.load() + kBlock); // stay ahead of capture
            int64_t dirty = dirtyFrom.exchange(INT64_MAX);
            if (dirty < nextStart) {
                nextStart = (dirty / step) * step;
                if (rendered.load() > nextStart) rendered.store(nextStart);
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
                clearAccumFrom(nextStart);
                tailRenderedHave = -1;
            }
            int64_t have = capWrite.load();
            // v1.0.46 % follows capture growth between segments too
            if (!readyLatched.load())
                setProgress(sepProgressCandidate(rendered.load(), have));
            if (have != lastHave) { lastHave = have;
                lastGrow = std::chrono::steady_clock::now(); }
            bool idle = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - lastGrow).count() > 800;
            bool stopped = !transportPlaying.load();
            if (have < nextStart + kSeg) {
                if (have > nextStart && (idle || stopped) && tailRenderedHave != have) {
                    if (rendered.load() > nextStart) {
                        rendered.store(nextStart);
                        std::this_thread::sleep_for(std::chrono::milliseconds(60));
                        clearAccumFrom(nextStart);
                    }
                    if (!ensureGate()) break;
                    { long long segT0 = nowMs();
                      if (!renderSegment(ort, sess, nextStart, input, spec, have)) break;
                      lastSegmentDurMs.store(nowMs() - segT0);
                      lastSegmentMs.store(nowMs()); }
                    rendered.store(have); samplePeakRss();
                    tailRenderedHave = have;
                    latchReady();
                    lastGrow = std::chrono::steady_clock::now();
                    continue;
                }
                if (have > kSr && rendered.load() >= have - 1024) latchReady();
                updateStreamingReady();
                releaseGate(); // idle/caught-up: second instance may separate
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                continue;
            }
            if (tailRenderedHave >= 0) {
                if (rendered.load() > nextStart) rendered.store(nextStart);
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
                clearAccumFrom(nextStart);
                tailRenderedHave = -1;
            }
            if (!ensureGate()) break;
            { long long segT0 = nowMs();
              if (!renderSegment(ort, sess, nextStart, input, spec, nextStart + step)) break;
              lastSegmentDurMs.store(nowMs() - segT0);
              lastSegmentMs.store(nowMs()); }
            rendered.store(nextStart + step);
            setProgress(sepProgressCandidate(nextStart + step, have));
            updateStreamingReady();
            nextStart += step;
            if (nextStart >= kMaxSamples) break;
        }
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
                       int64_t finalizeTo) {
        int64_t have = capWrite.load();
        // unpack captured segment (unfilled gap = silence, truthful)
        for (int c = 0; c < 2; ++c) if ((int)wsCap[c].size() != kSeg) wsCap[c].assign(kSeg, 0.0f);
        double mean = 0, sq = 0;
        for (int i = 0; i < kSeg; ++i) { int64_t k = start + i;
            float l = (k >= 0 && k < have && filledAt(k)) ? packedAt(kPCapL, k) : 0.0f;
            float r = (k >= 0 && k < have && filledAt(k)) ? packedAt(kPCapR, k) : 0.0f;
            wsCap[0][(size_t)i] = l; wsCap[1][(size_t)i] = r;
            mean += l + r; sq += (double)l*l + (double)r*r; }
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
        if ((int)wsFrame.size() != kNfft) wsFrame.assign(kNfft, {});
        auto& frame = wsFrame;
        for (int ch = 0; ch < 2; ++ch)
            for (int t = 0; t < kFrames; ++t) {
                for (int i = 0; i < kNfft; ++i) {
                    int64_t pos = (int64_t)t * kHop - kNfft/2 + i;
                    float s = (pos >= 0 && pos < kSeg) ? wsCap[ch][(size_t)pos] : 0.0f;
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
        // sources drums0/bass1/other2/vocals3, ch = source*4+(Lre,Lim,Rre,Rim)
        auto specAt = [&](int src,int ch,int tt,int b)->std::complex<float>{
            size_t base = ((size_t)(src*4 + ch*2) * kBins + b) * kFrames + tt;
            return { out[base],
                     out[((size_t)(src*4 + ch*2 + 1) * kBins + b) * kFrames + tt] };
        };
        // sustained mask from OTHER, uint8 (was float 7.8MB);
        // other-rest uses 1-m so the split still sums exact.
        if (wsGtrMask.size() != (size_t)2*kFrames*kBins) wsGtrMask.assign((size_t)2*kFrames*kBins, 0);
        auto& gtrMask = wsGtrMask;
        for (int ch = 0; ch < 2; ++ch)
            for (int b = 0; b < kBins; ++b) {
                double mMean = 0;
                for (int tt = 0; tt < kFrames; ++tt) mMean += std::abs(specAt(2,ch,tt,b));
                mMean /= kFrames;
                float freq = (float)b * kSr / kNfft;
                float band = std::clamp((freq-70.0f)/60.0f,0.0f,1.0f)
                           * std::clamp((6500.0f-freq)/2500.0f,0.0f,1.0f);
                for (int tt = 0; tt < kFrames; ++tt) {
                    float mag = std::abs(specAt(2,ch,tt,b));
                    float sustain = (float)std::clamp(mMean/(mag+1e-9), 0.0, 1.0);
                    float m = band * sustain * sustain;
                    gtrMask[((size_t)ch*kFrames+tt)*kBins+b] =
                        (uint8_t)std::lround(std::clamp(m, 0.0f, 1.0f) * 255.0f);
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
        if (wsSeg.size() != (size_t)2*kSeg) wsSeg.assign((size_t)2*kSeg, 0.0f);
        auto& seg = wsSeg;
        // ISTFT one stem into seg[2*kSeg]; kind: 0 drums 1 bass
        // 2 other-rest 3 gtr-class 4 vocal (LF bleed cut).
        // Sequential on the worker (dual-core cap; was 2-wide with
        // a fresh thread per segment).
        auto istftStem = [&](int kind, float scale){
            std::fill(seg.begin(), seg.end(), 0.0f);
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
                            float m = gtrMask[((size_t)ch*kFrames+tt)*kBins+b] / 255.0f;
                            v = specAt(2, ch, tt, b) * (kind == 3 ? m : 1.0f - m);
                        }
                        frame[(size_t)b] = v * std::sqrt((float)kNfft);
                    }
                    for (int b = 1; b < kNfft/2; ++b)
                        frame[(size_t)(kNfft - b)] = std::conj(frame[(size_t)b]);
                    fft4096(frame.data(), true);
                    for (int i = 0; i < kNfft; ++i) {
                        int64_t pos = (int64_t)tt * kHop - kNfft/2 + i;
                        if (pos >= 0 && pos < kSeg)
                            seg[(size_t)ch*kSeg + pos] += frame[(size_t)i].real();
                    }
                }
            // normalize frame overlap + segment std in place
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < kSeg; ++i)
                    seg[(size_t)ch*kSeg + i] =
                        seg[(size_t)ch*kSeg + i] / std::max(segW[(size_t)i], 1e-6f) * scale;
        };
        double stemPow[6] = {};
        // vocal first: kill-pop + mean removal, then accumulate
        istftStem(4, 1.0f); // kill-pop/mean pre-stdv, as before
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
        for (int s = 0; s < 4; ++s) {
            istftStem(s, (float)stdv); // kinds 0,1,2,3 = drums,bass,other-rest,gtr
            for (int i=0;i<kSeg;++i){
                float eL = seg[(size_t)i], eR = seg[(size_t)kSeg+i];
                stemPow[kStemDrums + s] += (double)eL*eL + (double)eR*eR;
            }
            addStemSegment(s, seg.data());
        }
        finalizeSegment(finalizeTo);
        for (int s = 0; s < 6; ++s)
            stemRms[s].store((float)std::sqrt(stemPow[s] / (2.0 * kSeg)));
        ort->ReleaseValue(inV); ort->ReleaseValue(outV); ort->ReleaseMemoryInfo(mem);
        return true;
    }
#endif
};

} // namespace scnetcache
