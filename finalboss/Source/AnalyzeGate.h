// GUTTA analyze gate — bench-genius3 freeze-next (bench only, NOT
// passed; Gutta LUNA/eye/ear is the gate).
// Chain LEARN finishes nearVal together: five SmartEar analyze workers
// must never run at once on a <=4-core machine (dual-core Air) and
// fight LUNA audio/message threads. One global gate across ALL
// plugin instances AND plugin binaries: POSIX flock slot files in
// the temp dir (each plugin is its own .component dylib in LUNA, so
// a plain static would only gate within one plugin). flock releases
// automatically if a host/plugin dies — no stale lock can wedge
// LEARN forever. Slots: 1 on <=4 cores, 2 above. A short stagger
// after the previous release keeps back-to-back analyzes from
// landing as one CPU wall. Waiting respects the caller's cancel
// flag, so remove/close mid-queue never joins behind a full
// analyze. Numbers are untouched: analyze maths identical, only
// WHEN it runs changes (preset/numbers-reset laws hold).
#pragma once
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>
#if defined(__APPLE__)
#include <pthread.h>
#endif
#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace gutta_analyze_gate {

// Utility QoS for every background worker (macOS). Linux bench:
// SCHED_BATCH so the intent is real here too, failure ignored.
inline void utilityQoS()
{
#if defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#elif defined(__linux__)
    sched_param sp{}; sp.sched_priority = 0;
    pthread_setschedparam(pthread_self(), SCHED_BATCH, &sp);
#endif
}

inline int slotCount()
{
    if (const char* e = std::getenv("DGUTTA_ANALYZE_SLOTS")) {
        int n = std::atoi(e);
        if (n >= 1 && n <= 4) return n; // bench override only
    }
    unsigned cores = std::thread::hardware_concurrency();
    return (cores > 0 && cores <= 4) ? 1 : 2;
}

// Bench proof counters (per-process; flock is the cross-binary truth).
inline std::atomic<int>& cur()       { static std::atomic<int> v{0}; return v; }
inline std::atomic<int>& maxCur()    { static std::atomic<int> v{0}; return v; }
inline std::atomic<long long>& acquisitions() { static std::atomic<long long> v{0}; return v; }
inline std::atomic<long long>& totalWaitMs()  { static std::atomic<long long> v{0}; return v; }
inline std::atomic<long long>& lastReleaseMs(){ static std::atomic<long long> v{0}; return v; }

inline long long nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Guard {
    bool held = false;
    int fd = -1;
    Guard() = default;
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;
    ~Guard() { release(); }
    void release()
    {
        if (!held) return;
        held = false;
        lastReleaseMs().store(nowMs());
        cur().fetch_sub(1);
#if !defined(_WIN32)
        if (fd >= 0) { ::flock(fd, LOCK_UN); ::close(fd); fd = -1; }
#endif
    }
};

// Blocks (worker thread only, NEVER audio/message) until a slot is
// free or *cancel turns true. Returns false when cancelled: caller
// must drop the job, never analyze anyway.
inline bool acquire(Guard& g, const std::atomic<bool>* cancel)
{
    const long long t0 = nowMs();
    const int slots = slotCount();
    for (;;) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return false;
#if defined(_WIN32)
        int c = cur().load();
        if (c < slots && cur().compare_exchange_weak(c, c + 1)) {
            g.held = true; break;
        }
#else
        bool got = false;
        for (int s = 0; s < slots && !got; ++s) {
            const char* tmp = std::getenv("TMPDIR");
            char path[512];
            std::snprintf(path, sizeof path, "%s/gutta-analyze-gate-%d-%d.lock",
                          (tmp && tmp[0]) ? tmp : "/tmp", (int)::getuid(), s);
            int fd = ::open(path, O_CREAT | O_RDWR, 0600);
            if (fd < 0) continue;
            if (::flock(fd, LOCK_EX | LOCK_NB) == 0) {
                g.fd = fd; g.held = true; got = true;
            } else {
                ::close(fd);
            }
        }
        if (got) break;
#endif
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
#if !defined(_WIN32)
    int c = cur().fetch_add(1) + 1;
#else
    int c = cur().load();
#endif
    int m = maxCur().load();
    while (c > m && !maxCur().compare_exchange_weak(m, c)) {}
    acquisitions().fetch_add(1);
    totalWaitMs().fetch_add(nowMs() - t0);
    // Stagger: at least 120ms of quiet after the previous analyze
    // released before this one starts chewing (cancel still wins).
    for (;;) {
        long long since = nowMs() - lastReleaseMs().load();
        if (lastReleaseMs().load() == 0 || since >= 120) break;
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            g.release();
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}

} // namespace gutta_analyze_gate
