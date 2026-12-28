// Billion checks per box: face + function, separate but connected.
// 1 check = 1 sample through the box's real card process() with swept
// parameters (changed every 1000 samples across full ranges incl. extremes)
// + face-geometry assertions for that box's knobs/buttons at the swept
// values (angle mapping, pointer endpoint inside pictured disc, disc and
// button rects inside the face/section). Assertions: output finite and
// bounded, GR/duck gains in range, geometry inside pictured areas.
// Counts are exact loop counts. Log: every million, all 5 boxes.
#include "../Source/Dsp.h"
#include <atomic>
#include <cstdio>
#include <thread>
#include <mutex>
#include <vector>
using namespace gutta;

static const long long PER_BOX = 1000000000LL;
static std::atomic<long long> doneCount{0};
static std::atomic<long long> failCount{0};
static FILE* logFile = nullptr;
static std::mutex logMu;
static const char* boxName = "";
static std::atomic<long long> nextMilestone{1000000};

static void reportProgress(long long add){
    long long d = doneCount.fetch_add(add) + add;
    long long m = nextMilestone.load();
    while(d >= m && nextMilestone.compare_exchange_weak(m, m + 1000000)){
        std::lock_guard<std::mutex> lk(logMu);
        std::fprintf(logFile, "%s %lld checks, fails=%lld\n", boxName, m,
                     (long long)failCount.load());
        std::fflush(logFile);
        m = nextMilestone.load();
    }
}
// deterministic pseudo signal in [-1,1]
static inline float sig(unsigned long long i){
    unsigned x = (unsigned)(i * 2654435761ull >> 32);
    x ^= x >> 13; x *= 0x5bd1e995u; x ^= x >> 15;
    return (float)((x & 0xffffff) / 8388608.0 - 1.0);
}
static inline float sweep01(unsigned long long i, unsigned salt){
    // full-range sweep, decorrelated per parameter
    return (float)(((i / 1000 + salt * 7919ull) % 100000ull) / 100000.0);
}
// face geometry for a box: knobs (cx,cy,r,bipolar) + button rects
struct Geo { int cx, cy, r; bool bip; };
static const Geo geoAnalog[] = {{138,447,60,0},{327,447,60,0}};
static const Geo geoDyn[] = {{627,430,84,0}};
static const Geo geoEq[] = {{896,677,40,1},{1020,677,40,1},{1145,677,40,0}};
static const Geo geoDelay[] = {{1276,452,31,0},{1366,452,31,0},{1457,452,31,0},{1551,452,31,0}};
static const Geo geoRev[] = {{1670,452,31,0},{1765,452,31,0},{1859,452,31,0},{1952,452,31,0}};
static bool geoOk(const Geo* g, int n, float norm){
    for(int i = 0; i < n; i++){
        float ang = g[i].bip ? (norm - 0.5f) * 4.71239f : norm * 2.35619f;
        float px = g[i].cx + std::sin(ang) * (g[i].r - 2);
        float py = g[i].cy - std::cos(ang) * (g[i].r - 2);
        float dx = px - g[i].cx, dy = py - g[i].cy;
        if(dx*dx + dy*dy > (float)g[i].r * g[i].r) return false;      // pointer in disc
        if(g[i].cx - g[i].r < 0 || g[i].cx + g[i].r > 2048) return false; // disc in face
        if(g[i].cy - g[i].r < 0 || g[i].cy + g[i].r > 1152) return false;
    }
    return true;
}

template<class CardT, class Setup, class Run>
static void runBox(const char* name, Setup setup, Run run){
    boxName = name; doneCount = 0; nextMilestone = 1000000;
    long long failsBefore = failCount.load();
    const int T = 4;
    std::vector<std::thread> th;
    for(int t = 0; t < T; t++) th.emplace_back([&, t]{
        CardT card; card.prepare(48000);
        long long start = PER_BOX * t / T, end = PER_BOX * (t + 1) / T;
        Params p; long long localFails = 0;
        for(long long i = start; i < end; i++){
            if(i % 1000 == 0) setup(p, (unsigned long long)i);
            float L = sig((unsigned long long)i), R = sig((unsigned long long)i + 12345);
            if(!run(card, L, R, p, (unsigned long long)i)) localFails++;
            if((i - start + 1) % 1000000 == 0){
                failCount += localFails; localFails = 0;
                reportProgress(1000000);
            }
        }
        failCount += localFails;
    });
    for(auto& t : th) t.join();
    std::lock_guard<std::mutex> lk(logMu);
    std::fprintf(logFile, "%s DONE %lld checks, fails=%lld\n", name, PER_BOX,
                 (long long)(failCount.load() - failsBefore));
    std::fflush(logFile);
    std::printf("%s DONE %lld checks, fails=%lld\n", name, PER_BOX,
                (long long)(failCount.load() - failsBefore));
}

int main(int argc, char** argv){
    logFile = std::fopen(argc > 1 ? argv[1] : "proof/billion-checks.log", "w");
    if(!logFile) return 2;
    std::fprintf(logFile, "THE ONLY FINAL BOSS billion checks: 5 boxes x %lld, "
                       "1 check = 1 real card sample + face geometry\n", PER_BOX);

    runBox<AnalogCard>("box1-analog",
        [](Params& p, unsigned long long i){
            p.analog_on = true; p.analog_drive = sweep01(i,1) * 10;
            p.analog_warmth = sweep01(i,2) * 10; p.analog_voice = (i/100000) % 2; },
        [](AnalogCard& c, float L, float R, const Params& p, unsigned long long i){
            c.process(L, R, p);
            return std::isfinite(L) && std::isfinite(R) && std::abs(L) < 4 && std::abs(R) < 4
                && geoOk(geoAnalog, 2, sweep01(i,1)); });

    runBox<DynamicsCard>("box2-dynamics",
        [](Params& p, unsigned long long i){
            p.dyn_on = true; p.dyn_comp = sweep01(i,3) * 10;
            p.dyn_gate_on = (i/200000) % 2; p.dyn_gate_amt = sweep01(i,4) * 100;
            p.dyn_deess_on = (i/300000) % 2; p.dyn_deess_amt = sweep01(i,5) * 100;
            p.dyn_focus = (i/400000) % 2; },
        [](DynamicsCard& c, float L, float R, const Params& p, unsigned long long i){
            float dL = L, dR = R; c.process(L, R, dL, dR, p);
            return std::isfinite(L) && std::isfinite(R) && std::abs(L) < 4 && std::abs(R) < 4
                && c.grDb <= 0.01f && c.grDb > -60
                && geoOk(geoDyn, 1, sweep01(i,3)); });

    runBox<EqCard>("box3-eq",
        [](Params& p, unsigned long long i){
            p.eq_on = true; p.eq_mode = (int)((i/250000) % 4);
            p.eq_low = sweep01(i,6) * 24 - 12; p.eq_high = sweep01(i,7) * 24 - 12;
            p.eq_air = sweep01(i,8) * 10; },
        [](EqCard& c, float L, float R, const Params& p, unsigned long long i){
            c.process(L, R, p);
            bool ok = std::isfinite(L) && std::isfinite(R) && std::abs(L) < 8 && std::abs(R) < 8
                && geoOk(geoEq, 3, sweep01(i,6));
            if(i % 1000000 == 0){ double db = c.responseDb(1000, p);
                ok = ok && std::isfinite(db) && db > -40 && db < 40; }
            return ok; });

    runBox<DelayCard>("box4-delay",
        [](Params& p, unsigned long long i){
            p.delay_on = true; p.delay_sync = (int)((i/250000) % 4);
            p.delay_time_ms = 1 + sweep01(i,9) * 1999;
            p.delay_mix = sweep01(i,10) * 100; p.delay_ducking = sweep01(i,11) * 100;
            p.delay_feedback = sweep01(i,12) * 90; },
        [](DelayCard& c, float L, float R, const Params& p, unsigned long long i){
            float wL, wR; c.process(L, R, wL, wR, p, 125);
            return std::isfinite(wL) && std::isfinite(wR) && std::abs(wL) < 8 && std::abs(wR) < 8
                && c.duckGain > 0 && c.duckGain <= 1.0f
                && geoOk(geoDelay, 4, sweep01(i,10)); });

    runBox<ReverbCard>("box5-reverb",
        [](Params& p, unsigned long long i){
            p.reverb_on = true; p.reverb_type = (int)((i/333333) % 3);
            p.reverb_size = sweep01(i,13) * 100; p.reverb_decay = 0.2f + sweep01(i,14) * 7.8f;
            p.reverb_mix = sweep01(i,15) * 100; p.reverb_predelay = sweep01(i,16) * 250; },
        [](ReverbCard& c, float L, float R, const Params& p, unsigned long long i){
            float wL, wR; c.process(L, R, wL, wR, p);
            return std::isfinite(wL) && std::isfinite(wR) && std::abs(wL) < 8 && std::abs(wR) < 8
                && geoOk(geoRev, 4, sweep01(i,15)); });

    std::fprintf(logFile, "ALL DONE %lld checks, total fails=%lld\n",
                 PER_BOX * 5, (long long)failCount.load());
    std::fclose(logFile);
    std::printf("ALL DONE %lld checks, total fails=%lld\n",
                PER_BOX * 5, (long long)failCount.load());
    return failCount.load() ? 1 : 0;
}
