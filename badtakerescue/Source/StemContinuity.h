// GUTTA BAD TAKE RESCUE v1.0.50 addendum — stem CONTINUITY law.
// Rendered stems LOCK IN: no pop in/out on restart/stop/play/
// song-switch. Pure logic (no JUCE) so plugin + bench share the
// exact same decisions. Numbers/DSP untouched by this header.
//
// Live fault: stems popped in/out on restart/stop/play. Causes
// in the old audio path, all removed by this law:
//  1. seek/restart snapped cacheMix to 0 AND reset the 10ms
//     output fadeIn to 0 — a silence dip, then stems re-arrived
//     through a 300ms ramp + 120ms solo fade, every restart.
//  2. stop decayed cacheMix (80ms) and solo gains, so every
//     play re-ran the whole arrival fade.
//  3. cache target/readability was decided per BLOCK: one
//     unreadable sample cleared the whole block's stems, and
//     crossing the rendered span edge flipped whole blocks.
//  4. same-rate re-prepare (host stop/start) snapped solo gains
//     to combined and re-armed the insert fade.
//  5. song-switch invalidation only reached the audio thread
//     when the background starter stopped the cache; then
//     rendered=0 flipped the target and stems decayed out.
//
// Law now, ONE gain stage, per sample:
//  - Selection gains (combined/vocal/beat/subs) WALK toward
//    their targets over 60ms, never snap, never oscillate.
//  - Transport stopped/frozen: gains FREEZE latched exactly
//    where they were. Stem buffers read as silence while
//    stopped (no frozen buzz), combined gain stays where it
//    was, so play/restart at a rendered position sounds stems
//    on the FIRST sample — no re-arrival fade, no dip.
//  - Seek/restart inside the rendered span: gains already at
//    target, stems continue at the new position sample 1.
//    Span edge is PREDICTIVE: the processor reports readable
//    here only with >=60ms of rendered span ahead, so gains
//    finish walking to combined exactly as the rendered end
//    arrives (playhead overtaking a still-separating song,
//    song tail) — never a stem->combined step at the edge;
//    arrival likewise waits for 60ms rendered ahead, so no
//    live-edge pop in/out flap. Seek outside the span
//    (pre-roll/gap/past tail): gains walk to the clean
//    combined hold over 60ms (the source jump is the host's
//    seek) and walk back
//    when the span is entered — crossfade, never a snap,
//    never a silent block. Readability is per sample, so a
//    block crossing the span edge crossfades mid-block. While
//    unreadable-and-playing, the first selected stem buffer
//    carries dry combined as fallback (processor read loop),
//    so stem-gain + combined-gain sum stays 1 through the
//    walk: no 60ms silence dip at the span edge.
//  - Song-switch/ZERO/SR/restore invalidation QUARANTINES the
//    old span on the audio thread immediately (generation
//    bump): old stems crossfade to combined over 60ms even
//    while the starter is still stopping the cache, and that
//    cache generation can never sound again — only a fresh
//    LEARN (new cache generation) lifts the quarantine, and
//    its render walks in over the same 60ms. Old stems never
//    pop back in at full level, and a worker segment landing
//    late for the old song stays silent.
//  - First arrival is the same single 60ms walk (was 300ms
//    cache ramp scaling the stem engines' INPUT, then 120ms
//    solo fade — two stacked fades plus engine dynamics
//    settling on faded stems). Stem engines now always hear
//    raw rendered stems, so their state is settled before the
//    gain arrives.
#pragma once
#include <algorithm>
#include <cmath>

namespace stemcont {

static constexpr double kCrossfadeSec = 0.060; // one peaceful walk

struct Gains {
    float c = 1.0f;      // clean combined hold
    float v = 0.0f;      // vocal stem
    float b = 0.0f;      // beat stem (residual)
    float sub[6] = {};   // latched sub-stems 2..5
};

struct Controller {
    Gains g;
    bool latched = false;    // stems arrived and are held
    bool quarantine = false; // invalidated: old span must not sound
    int blockedGen = -1;     // cache generation quarantined

    // ZERO / SR-change / restore: gains back to combined.
    // Quarantine is NOT cleared here — only a fresh LEARN (new
    // cache generation) clears it, so a stale cache can never
    // sound between invalidation and the starter stopping it.
    void hardReset() { g = Gains{}; latched = false; }

    // Song-switch / invalidate: soft. Gains walk to combined on
    // the next playing samples; nothing snaps. cacheGen is the
    // generation that must never sound again (captured at the
    // invalidate call, so a LEARN started after it lifts this).
    void invalidate(int cacheGen) {
        latched = false; quarantine = true; blockedGen = cacheGen;
    }

    static float walk(float cur, float target, float inc) {
        return target > cur ? std::min(target, cur + inc)
             : target < cur ? std::max(target, cur - inc) : cur;
    }

    // One sample. playing=false (stopped/frozen/offline handled
    // by caller): freeze latched gains exactly, return them.
    // readable = rendered stem sample exists at this position.
    Gains step(bool playing, bool readable, bool vocalSel, bool beatSel,
               const bool subSel[6], double sr, int cacheGen) {
        if (!playing) return g; // stop holds the latch, no decay
        if (quarantine) {
            if (cacheGen != blockedGen) quarantine = false; // fresh LEARN
            else readable = false; // old generation never sounds
        }
        bool anySub = false;
        for (int st = 2; st < 6; ++st) anySub = anySub || subSel[st];
        const bool anySel = vocalSel || beatSel || anySub;
        const float inc = 1.0f / (float)std::max(1.0, sr * kCrossfadeSec);
        const float tC = (anySel && readable) ? 0.0f : 1.0f;
        const float tV = (vocalSel && readable) ? 1.0f : 0.0f;
        const float tB = (beatSel && readable) ? 1.0f : 0.0f;
        g.c = walk(g.c, tC, inc);
        g.v = walk(g.v, tV, inc);
        g.b = walk(g.b, tB, inc);
        for (int st = 2; st < 6; ++st)
            g.sub[st] = walk(g.sub[st],
                             (subSel[st] && readable) ? 1.0f : 0.0f, inc);
        // Latch truth: arrived = every gain at its readable
        // target. Leaving (unreadable / deselect) clears the
        // latch only when the walk home completes, so a stop
        // mid-crossfade still resumes from where it froze.
        if (anySel && readable && g.c == tC && g.v == tV && g.b == tB)
            latched = true;
        else if (!anySel || (g.c == 1.0f && g.v == 0.0f && g.b == 0.0f))
            latched = false;
        return g;
    }
};

} // namespace stemcont
