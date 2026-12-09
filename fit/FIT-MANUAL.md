# GUTTA FIT — Plain-English Manual

**What it is:** an automatic EQ for a 2-track beat. You know how a
2-track comes already mixed and "ready" — and then your vocal has
nowhere to sit? FIT listens to the beat AND your vocal, figures out
where your voice lives, and carves that space out of the beat's EQ
for you. The vocal drops in like it was mixed there.

**Where it goes:** on the **beat track / beat bus** — the track the
2-track plays on. NOT on your vocal.

**The one thing you have to route:** your **vocal goes to FIT's
sidechain**. FIT never touches the vocal's sound — it only LISTENS
to it. The sidechain is its ear. No vocal in the sidechain, no fit.

---

## The one-button way (start here)

1. Put FIT on the beat.
2. Send your vocal to FIT's sidechain (your DAW's sidechain routing
   on the beat track — pick the vocal as the source).
3. Play a loud part where the vocal is singing/rapping.
4. Press the gold crown — **LEARN**.
5. Done. It listens for about 3 seconds and sets the EQ and the
   level by itself.

Press LEARN on a part where the vocal is actually performing — it
fits what it hears.

## If LEARN says NO VOCAL HEARD

That means no vocal reached the sidechain. Check the sidechain
routing first — that's the fix 99 times out of 100. FIT refuses to
guess: if it can't hear the voice, it won't touch the beat.

## The knobs

- **LOW** — the beat's low end (the shelf under ~120 Hz). LEARN sets
  it; you can ride it after.
- **LOW MID** — the mud zone (~400 Hz). This is where a 2-track
  usually buries a voice. LEARN cuts here when your vocal lives here.
- **PRESENCE** — the clarity zone (~3 kHz) where words cut through.
  LEARN cuts the beat here when your vocal is strong here — and
  also when your vocal sits low or buried here, so your words
  still come out on top either way.
- **AIR** — the top shelf (~9 kHz up). Brightness and breath.
  Same rule: if your voice has real top end but the beat is
  sitting on it, LEARN makes room.
- **FIT** — how much of the fit you hear. **100%** = the full carve
  LEARN found. Back it off to **50%** and you hear half the carve.
  **0%** = the beat passes through untouched, exactly as it came in.

The little number boxes under the knobs always show the exact value.

## The screen

- The **grey curve (BEAT)** and **gold curve (VOCAL)** show where
  each one's energy lives, band by band.
- The **white EQ curve** is what FIT is doing to the beat right now.
  Where it dips, that's the pocket your vocal is sitting in.
- **BEAT / VOCAL / OUT** readouts show the levels in and out.
- **TRIM** shows the level move LEARN made so the vocal sits right
  against the beat — the beat comes down (or up) a touch so the
  voice is on top, not buried and not floating.

## Presets

- **GUTTA Two Track** — the all-round starting carve (default).
- **GUTTA Vocal First** — deeper carve. The voice wins, period.
- **GUTTA Beat Heavy** — gentle carve, keeps the beat fat.
- **GUTTA Radio Fit** — carved and bright, radio-style.
- **GUTTA Still Fittin'** — strong but musical.

## A-B and BYPASS

- **A-B** — flip between two settings to hear which one wins. B
  remembers what LEARN found, so you can compare "my settings" vs
  "the crown's."
- **BYPASS** — the whole plugin off, the beat passes through
  untouched, bit for bit.

## Good to know

- FIT adds **no latency** and never touches the vocal — the output
  is the beat only, EQ'd. Your vocal stays on its own track, dry
  and exactly as you recorded it.
- LEARN never stacks — press it ten times, it still lands in the
  same place. If you grab a knob while it's learning, your hand wins.
- The carve LEARN finds **stays** until you change it — when the
  vocal stops, the beat keeps the fitted EQ. That's on purpose:
  it's a fitted beat, not a ducker. Bypass it for an intro or a
  beat-only section if you want the beat full-fat there.
- One FIT on the beat, one vocal in the sidechain at a time — same
  routing rule as Pocket: flip the sidechain between verse and hook
  if they're on different tracks.
