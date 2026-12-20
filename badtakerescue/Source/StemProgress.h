// GUTTA BAD TAKE RESCUE v1.0.50 — stem progress/prime/tail truth.
// Pure logic (no JUCE, no ORT) so the plugin and the bench share
// the exact same decisions.
//
// Live faults this fixes (Rescue49, Gutta LUNA):
//  1. Stems only kicked on the 3rd start / after click-back twice.
//     Capture+session only started AFTER play was detected, so the
//     top of the first play was lost while the starter woke, copied
//     the model and allocated; the first segment also waited for a
//     full 11s before rendering anything. Fix: LEARN arms capture
//     and primes the session immediately (capture still only
//     records while transport plays+advances), and the FIRST
//     segment prime-renders at 3s captured so the top is covered
//     early; the full segment re-renders over it when 11s lands.
//  2. % stuck at 90-92 after the song was over. Progress divided
//     absolute cache indices (rendered/capWrite), so any anchor
//     offset / uncaptured pre-roll / silence overshoot past the
//     tail held the face under 100 forever. Fix: progress is the
//     rendered span over the CAPTURED span [firstCap, capEnd];
//     a stopped/idle tail render latches 100, and silence
//     overshoot past the tail never unlatches it (only sustained
//     programme beyond the tail extends the song honestly).
//  3. Timer seconds mismatched/froze (18/19/20/12). ETA and % came
//     from different bases, ETA only moved between segments, and
//     the editor never repainted on an ETA-only change. Fix: % and
//     ETA derive from the same remaining span, ETA counts down
//     every second between segment completions, and the editor
//     repaints when the displayed second changes.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace stemprog {

static constexpr int64_t kPrimeSamples = 44100 * 3; // first-segment prime at 3s captured

struct Span {
    int64_t firstCap = -1;   // first captured index (cache coords)
    int64_t capEnd = 0;      // captured end (max written index)
    int64_t renderedFrom = -1;
    int64_t renderedEnd = 0;
    bool latched = false;    // tail finished: 100 / 0s, holds
};

// 0..0.99 while separating, exactly 1 only when latched.
inline float progress01(const Span& s) {
    if (s.latched) return 1.0f;
    if (s.firstCap < 0) return 0.0f;
    double captured = (double)std::max<int64_t>(0, s.capEnd - s.firstCap);
    if (captured < 44100.0) return 0.0f; // under 1s captured: no fake %
    double rendered = (double)std::max<int64_t>(0, s.renderedEnd - s.firstCap);
    return (float)std::clamp(rendered / captured, 0.0, 0.99);
}

// Seconds left from the SAME remaining span as progress01.
// -1 = unknown (no segment timed yet), 0 = latched/done.
inline int etaSec(const Span& s, int64_t stepSamples, long long segDurMs) {
    if (s.latched) return 0;
    if (s.firstCap < 0 || segDurMs <= 0 || stepSamples <= 0) return -1;
    int64_t left = std::max<int64_t>(0, s.capEnd - s.renderedEnd);
    if (left == 0) return 0;
    double segs = std::ceil((double)left / (double)stepSamples); // whole segment renders left
    return std::max(1, (int)std::ceil(segs * (double)segDurMs / 1000.0));
}

// ETA ticking down between segment completions: the face second
// moves every real second instead of freezing for a whole segment.
inline int etaDisplay(int etaAtUpdate, long long elapsedMs) {
    if (etaAtUpdate < 0) return -1;
    long long left = (long long)etaAtUpdate - elapsedMs / 1000;
    return (int)std::max<long long>(0, left);
}

// First segment only: prime-render the captured top early (padded
// segment, finalize to captured end) so a click-back/replay — and
// the held top of the first play — has real stems, not a wait for
// the full 11s + inference. Full segment re-renders over it.
inline bool shouldPrime(bool isFirstSegment, bool alreadyPrimed,
                        int64_t capturedFromStart, int64_t fullSegment) {
    return isFirstSegment && !alreadyPrimed
        && capturedFromStart >= kPrimeSamples
        && capturedFromStart < fullSegment;
}

// Tail finish: transport stopped or capture idle, with captured
// material past the next segment start that has not been
// tail-rendered at this exact captured end.
inline bool shouldTail(int64_t have, int64_t nextStart, bool stopped,
                       long long idleMs, int64_t tailDoneFor) {
    return have > nextStart && (stopped || idleMs > 800)
        && tailDoneFor != have;
}

// READY already covers the whole captured span: latch 100 even if
// the tail render landed exactly on a step boundary.
inline bool shouldLatch(const Span& s) {
    return s.firstCap >= 0 && s.capEnd - s.firstCap > 44100
        && s.renderedEnd >= s.capEnd - 1024;
}

// Silence/overshoot past a latched tail never unlatches READY.
// Only sustained programme beyond the tail is a longer song.
inline bool shouldUnlatch(double beyondProgrammeSec, double beyondRmsDb) {
    return beyondProgrammeSec >= 0.5 && beyondRmsDb > -60.0;
}

// Stems may sound only inside the actually-rendered span — never
// in uncaptured pre-roll before renderedFrom (packed garbage) and
// never past renderedEnd.
inline bool readyAt(const Span& s, double idx) {
    return s.renderedFrom >= 0 && idx >= (double)s.renderedFrom
        && idx < (double)s.renderedEnd;
}

} // namespace stemprog
