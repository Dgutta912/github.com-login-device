// GUTTA BAD TAKE RESCUE v1.0.41 bench — stem LATCH law, one place.
// Selections stay lit until clicked again, many together.
// VOC green, BEAT red grouped beat/drums/bass/other/guitar.
// Corner BEAT/VOCAL and the VOC/BEAT pills are the SAME two
// selections (two doors, one light): clicking either door toggles
// the effective selection and clears BOTH sources when turning off,
// so a lit button can never need a second mash to die.
// Sub-button: cut that instrument, rest keeps sounding. Re-adding
// the fourth sub completes the group: BEAT light comes back on.
// Pure logic (no JUCE) so editor + harness share the exact truth.
#pragma once
#include <algorithm>

namespace stemlatch {
// mask bits: 0 VOC, 1 BEAT, 2 DRM, 3 BAS, 4 OTH, 5 GTR
static constexpr int kBeatGroup = 0x3e; // bits 1..5
static constexpr int kSubs = 0x3c;      // bits 2..5

struct State {
    int mask = 0;          // 0..63 (param stores -1 for none)
    bool muteBeat = false; // corner VOCAL lit: hear vocals
    bool muteWords = false;// corner BEAT lit: hear beat
};

inline bool vocalOn(const State& s) { return s.muteBeat || (s.mask & 1); }
inline bool beatOn(const State& s) {
    return s.muteWords || (s.mask & 2) || (s.mask & kSubs) == kSubs;
}
inline bool subOn(const State& s, int i) { // i = 2..5, sounding via group counts
    return (s.mask & (1 << i)) || beatOn(s);
}
inline bool anyOn(const State& s) { return vocalOn(s) || beatOn(s) || (s.mask & kSubs); }

// Toggle VOC (pill 0 or corner VOCAL).
inline State toggleVocal(State s) {
    if (vocalOn(s)) { s.muteBeat = false; s.mask &= ~1; }
    else { s.muteBeat = true; s.mask |= 1; }
    return s;
}
// Toggle BEAT group (pill 1 or corner BEAT). Turning off clears the
// whole group incl. subs (they were lit as the group); VOC stays.
inline State toggleBeat(State s) {
    if (beatOn(s)) { s.muteWords = false; s.mask &= ~kBeatGroup; }
    else { s.muteWords = true; s.mask |= kBeatGroup; }
    return s;
}
// Toggle one sub instrument (pill i = 2..5).
inline State toggleSub(State s, int i) {
    if (subOn(s, i)) {
        // Cut this instrument, rest of the beat keeps sounding.
        // From full group/corner: remaining three subs stay latched.
        // From sub-only latch: just this sub drops.
        if (beatOn(s)) s.mask = (s.mask & ~kBeatGroup) | (kSubs & ~(1 << i));
        else s.mask &= ~(1 << i);
        s.muteWords = false; // full beat no longer sounding
    } else {
        s.mask |= (1 << i);
        if ((s.mask & kSubs) == kSubs) { // group complete again
            s.mask |= 2; s.muteWords = true; // BEAT light back on
        }
    }
    return s;
}
// Pill click dispatcher: 0 VOC, 1 BEAT, 2..5 subs.
inline State togglePill(State s, int i) {
    if (i == 0) return toggleVocal(s);
    if (i == 1) return toggleBeat(s);
    return toggleSub(s, i);
}

// Canonical form: every door/light/param tells the same story.
// Split-brain triples (corner BEAT lit, mask subs clear, vocal
// latched — host automation / old-session restore) normalize to
// the effective selection the audio already hears: beatOn means
// the whole beat group is latched and its sub lights are lit.
inline State canonicalize(State s) {
    bool v = vocalOn(s), b = beatOn(s);
    if (v) { s.mask |= 1; s.muteBeat = true; }
    else { s.mask &= ~1; s.muteBeat = false; }
    if (b) { s.mask |= kBeatGroup; s.muteWords = true; }
    else {
        s.mask &= ~2; s.muteWords = false;
        if (!(s.mask & kSubs)) s.mask &= ~kBeatGroup;
    }
    s.mask &= 0x3f;
    return s;
}
inline bool isCanonical(const State& s) {
    State c = canonicalize(s);
    return c.mask == s.mask && c.muteBeat == s.muteBeat && c.muteWords == s.muteWords;
}
// Selection words for the status line: light = audio = words.
inline const char* selectionWords(const State& s) {
    bool v = vocalOn(s), b = beatOn(s), subs = (s.mask & kSubs) != 0 && !b;
    if (v && b) return "VOC+BEAT LATCHED";
    if (v && subs) return "VOC+SUBS LATCHED";
    if (v) return "VOCAL ONLY LATCHED";
    if (b) return "BEAT ONLY LATCHED";
    if (subs) return "SUBS ONLY LATCHED";
    return "NO STEM LATCHED";
}

// Knob column the face must show / a drag must write, so inside =
// knob = words: vocal-only hears vocal box, beat/subs-only hears
// beat box, both-or-neither hears the regular combined numbers
// (drag moves both boxes, difference preserved).
// 0 regular, 1 vocal, 2 beat.
inline int knobColumn(const State& s) {
    bool v = vocalOn(s), b = beatOn(s) || (s.mask & kSubs);
    if (v && !b) return 1;
    if (b && !v) return 2;
    return 0;
}
} // namespace stemlatch
