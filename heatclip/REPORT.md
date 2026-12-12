# GUTTA HEAT CLIP — workshop report (2026-12-09)

**Status: WORKSHOP ONLY.** Source + local proof complete. No push, no
Mac build, no delivery. The Mac build + auval gate still have to happen
through the house pipeline (GitHub house, like Golden Ears), and
**Gutta's LUNA verdict is the final gate** — nothing here is "working"
until he hears it there.

Order (Gutta, 2026-12-09): "Build Heat Clip your way — fixed and
ceiling locked," on a plugin package pasted from another AI (Google AI
Mode), then the design correction: "Better be this" — the approved
faceplate image he sent is the face (see §4).

Identity: product "Gutta Heat Clip", AU code **Ghc1** (fresh — no
collision with Dgm1/Dge1/Dgt1/Dgp1/Dgt2/Dgg1), manufacturer **Dgt9**
(house), bundle `com.dgutta912.heatclip`, VST3 + AU + Standalone,
JUCE 8.0.4.

---

## 1. What was kept from the pasted code

- The DSP heart, verbatim: `shapeSample()` (tanh soft-knee shaper,
  normalised by the ceiling; straight through below 1−knee; tanh knee;
  hard clamp at the ceiling) and the knee law, verbatim:
  `knee = jlimit(0.08, 0.65, 0.12 + (driveDb/24) × 0.45)`.
- The three parameters with the pasted IDs, ranges and defaults:
  DRIVE 0..24 dB (def 6) / CEILING −24..0 dB (def −1.0) /
  OUTPUT −24..+12 dB (def 0).
- The concept: 4× oversampled shaper, live transfer-curve scope with
  TRIM line and KNEE readout, black caps with cream pointers over the
  knobs.
- The CMake shape (repaired — see fix 1).

## 2. The fixes ("my way") and how each is proven

### Fix 1 — the build itself
The pasted CMakeLists had a truncated JUCE fetch
(`GIT_REPOSITORY https://github.com`) — it could not even configure.
Replaced with the house-proven recipe copied from Golden Ears: JUCE
8.0.4 archive-URL FetchContent, universal arm64;x86_64, deployment
target 10.13. Proven: the project configures clean with CMake
(verified in this workshop against the cached JUCE source), and the
full test harness compiles the same processor/editor sources.

### Fix 2 — CEILING IS A PROMISE (the big one)
The pasted code applied OUTPUT **after** the clipper: OUTPUT +12 put
the real peak 12 dB over the ceiling the face promised. The pasted
fine print even admitted it. Restructured chain:

```
DRIVE → 4× oversampled shaper at CEILING
      → OUTPUT gain
      → safety shaper at CEILING − 0.15 dB (still oversampled)
      → baseband weld (same shaper law at CEILING − 0.15 dB + clamp)
      → TRUE-PEAK TAMER: lookahead gain stage; a 4× FIR detector
         measures the actual inter-sample peaks and turns the gain
         down (attack/release smoothed) so the true peak lands under
         CEILING − 0.65 dB in steady state
```

Why it took four measured attempts (all numbers from the harness, not
theory):

1. **As pasted** (IIR halfband oversampler): 299/716 checks failed.
   The JUCE IIR halfband rings several dB on steep programme —
   decimation overshoot sailed past the ceiling (square wave at
   CEILING −1 came out at −0.02 dBFS).
2. **FIR oversampler + baseband weld**: sample peaks then held
   exactly, but the true-peak rig showed overshoots — most of which
   turned out to be **measurement-rig artifacts** (an IIR measurement
   oversampler rings the same way; an unguarded FIR rig rings at
   buffer edges). The rig was rebuilt: 8× FIR oversampler with
   2048-sample guard intervals, validated on sine/square
   (TP ≈ sample peak + 0.1–0.2 dB). Lesson recorded: measure the
   measuring stick first.
3. **Memoryless welds alone cannot hold true peak** on hard-clipped
   content: a per-sample shaper manufactures near-Nyquist hash whose
   inter-sample peaks overshoot (worst cell +3.0 dB over). A second
   oversampled weld pass made it *worse* on real programme (its own
   decimation leaked +0.3–0.55 dB). Both rejected on measurements.
4. **Lookahead tamer with an interpolating detector**: a Lagrange
   detector under-read true peaks of near-Nyquist content by up to
   ~2 dB. Swapping the detector for the 4× FIR oversampler itself
   (detector-only; audio never leaves baseband) closed the gap.
   Margin swept 0.35/0.50/0.65/0.80 dB on the worst cells × three
   programmes; **0.65 dB** is the smallest margin that passes
   everywhere, frozen as a constant.

Proof (suite section [1], gate: sample peak AND true peak ≤ CEILING +
0.05 dB in **every** cell): DRIVE {0,6,12,24} × CEILING {−1,−6,−12} ×
OUTPUT {0,+6,+12} on three programmes — Pull Up Pop Out, Made For
This, and a hot synthetic (55 Hz square + sines + noise at 0 dBFS).
Worst true peaks at the frozen tuning (ceiling −1, OUTPUT +12):
Pull Up Pop Out −1.08 dB (DRIVE 6) / −1.26 (DRIVE 24); synthetic
−1.14…−1.33. Every cell passes. The price, stated plainly: at slammed
settings the tamer audibly works as a gentle limiter (that's what
holding a true-peak promise costs), and the chain reports **168
samples of latency (3.5 ms at 48 kHz)** to the host, which compensates.

`transferSample()` models the settled chain exactly (shaper → output →
safety stages → tamer clamp), and section [2] proves the measured DC
transfer matches it — the scope's curve is the truth (see fix 4).

### Fix 3 — numbers showing (blueprint minimum)
The pasted pills showed names only. Each knob now carries a live
cream-pill value tag with its exact dB setting, updating as you turn.

**Gutta's verdict on the first render, verbatim: "Is not mines then
straight up."** He was right: the first tag placement straddled the
artwork name pills and *covered the printed DRIVE / CEILING / OUTPUT
names* — pixel checks on the tags passed while the names were hidden,
exactly the failure class the gauntlet exists for. Fixed: tags moved
onto the knob caps' lower arcs; the artwork's name pills are now
untouched and fully readable. A permanent check (section [9])
compares the render against the raw artwork in each pill rect:
name-text ink count and pixel match must survive. It does (ink
survives in full, mean abs diff < 2.0 at both render sizes).

### Fix 4 — real BYPASS + honest scope
- **BYPASS**: new bool parameter + amber pill button, top-right of the
  shell (the one free corner; covers no artwork or labels; turns red
  reading BYPASSED when on). Proven bit-identical (section [4],
  including a mid-stream toggle), and the artwork underneath the
  button is pixel-proven untouched when it's off.
- **Scope**: the live curve is drawn inside the artwork's printed
  scope window (the printed curve is covered by the live panel), from
  the same `transferSample()` the suite verifies against hardware
  measurements. Section [3] reads the curve back off the rendered
  pixels: 37/37 columns within tolerance, worst error 0.0199. TRIM
  dashed line, KNEE % (live, from the same knee law), and dB marks are
  redrawn in their printed positions.

### Fix 5 — the line work (pointer + tick rings)
**Gutta's second verdict, on a zoomed crop of the knob row, verbatim:
"Your line work like a drunk tattoo artist."** Also right: the first
build's pointer was a short rounded dash floating midway out the cap
(the pasted code's style), so at different values the three knobs
showed inconsistent little marks at odd angles. Fixed: the pointer is
now **one straight line from the centre toward the rim**, drawn by a
single shared LookAndFeel — same length (0.08r–0.88r), same weight
(4.4 px), same cream colour on every knob.

Proven by pixels (suite section [10], renders at min / mid / max for
all three knobs): pointer angle vs parameter value error **1.90° /
0.99° / 0.12°** (min/mid/max), and the geometry is *identical* across
knobs — pixel counts 117/117/117 (min), 172/172/172 (mid),
115/115/115 (max); extents 39.1/50.0/38.4 the same on every knob.
One measurement lesson inside this fix: the first version of the
check "failed" the angles by ~8° at the extremes — the stick was
wrong, not the pointer. JUCE 8's real rotary sweep is **288°**
(start 1.2π, end 2.8π — read in the JUCE source on disk), not the
270° from memory; against the true sweep every position measures
within ~1.4°. (Same lesson as the true-peak rig: measure the
measuring stick first.)

Tick rings: they are the artwork's own printed rings. The drawn cap
now exactly covers the printed cap (radius matched to the print), so
nothing eats into the ring; a permanent check proves the ring annulus
in the render is pixel-identical to the raw artwork (mean abs diff
< 4.0) with the printed ticks present in their printed amount. (The
artwork's rings are not uniform circles of ticks — some sectors are
empty in the print itself — so the check is "untouched," not
"uniform.")

Honest note: at min/max the pointer's tip dives behind the value tag
on the cap's lower arc (the tag's seat, forced by Fix 3 — the tags
may not cover the name pills). It does so identically on all three
knobs, and the visible line stays straight and consistent.

## 3. Proof totals

**766 checks, 0 failures** (`test-results/suite.log`):

- [1] Ceiling sweep: 36 knob cells × 3 programmes, sample + true peak.
- [2] Shaper honesty: DC transfer vs `transferSample()` + settled
  chain behaviour at defaults.
- [3] Drawn curve vs measured, off the render pixels.
- [4] Bypass bit-identical + mid-stream toggle.
- [5] Sample-rate {44.1/48/96 k} × block {64/512/4096} matrix;
  silence in = exact zeros out; denormal tail decays to exact zero.
- [6] State save/restore round-trip (parameters + render match).
- [7] Soak: 30 processing loops, sample-identical, no drift.
- [8] Zero steady-state audio-thread allocations (measured 0).
- [9] Editor renders at 808×627 (native) and 560×434 + gauntlet pixel
  checks: face artwork present, live scope curve present, all three
  value tags cream-with-text, **name-pill ink survival vs the raw
  artwork**, bypass pill present and artwork-clean beneath it.
- [10] Pointer linework: angle-vs-value at min/mid/max for all three
  knobs (errors ≤ 1.90°), pointer geometry identical across knobs,
  tick-ring annulus pixel-identical to the artwork.

Renders (personally inspected at both sizes, plus crops):
- `test-results/editor-808x627.png`, `test-results/editor-560x434.png`
- `test-results/editor-min-808x627.png`,
  `test-results/editor-mid-808x627.png`,
  `test-results/editor-max-808x627.png`
- `test-results/crop-scope.png`, `test-results/crop-knobs-tags.png`,
  `test-results/crop-knobrow-min.png`,
  `test-results/crop-knobrow-mid.png`,
  `test-results/crop-knobrow-max.png`, `test-results/crop-bypass.png`

**Hold: nothing ships — no push, no Mac build — until Gutta's eye
passes the face.**

## 4. The face — design correction applied

Per Gutta's "Better be this," the face is **his approved artwork
itself** (house poster-face method, like Twin Clip / Golden Ears):
the photo was cropped to the shell's outer edge (image px
(171,116)–(979,743) → 808×627 face), baked in as binary data, and the
real controls are seated on it by a fractional seat map measured off
the artwork: knob caps centred on the printed knobs (cap-only
LookAndFeel; the artwork's printed tick rings serve as the scale),
scope drawn inside the printed scope window, name pills left as
printed. Editor opens at the face's native 808×627 and resizes with
locked aspect (480×372 … 1212×940).

**Trade, stated plainly:** the pasted code's code-drawn 16×14
front-facing dragon and its flame-pulse animation are **dropped** —
the approved artwork's dragon is a different, better dragon (side
profile, red mane, crown, sunglasses, flame, gloved hand) and it is
**static**. The live motion on this face is the scope, the knobs, the
tags, and the bypass pill.

## 5. Honest limits

- **Not Mac-built yet.** No AU/VST3 binaries exist; auval has not run.
  That happens through the house pipeline next, and the auval gate is
  not waived for this plugin.
- **LUNA is the final court.** All proof above is the workshop bench
  (plus the measurement-rig lesson baked in). If it misbehaves in his
  LUNA, it stays in the shop.
- The synthetic programme in [1] is deliberately abusive (aliased
  square-wave hash at 0 dBFS) — harsher than any real master. It
  passes, but at slammed settings the tamer's gain work on such
  material is audible limiting, not free loudness.
- Latency 168 samples (3.5 ms @ 48 k) is higher than Twin Clip's
  1 ms — the cost of the FIR oversampling + true-peak lookahead that
  make the ceiling promise real. It is reported to the host correctly.
- The ceiling promise is kept by landing *under* the set number
  (about 0.65 dB under at the tamer, worst measured true peak
  0.08 dB under a −1 ceiling) — the manual says this out loud.

## 6. RE-FACE ROUND (2026-12-10) — the boombox, the cassette, the presets

**Held for Gutta's eye. Workshop only: no push, no Mac build, no
delivery.** The engine did not change — the only processor additions
are the mascot readout plumbing and the preset parameter, both
read-only taps on the existing chain. All 766 standing checks stayed
green throughout; the suite now totals **834 checks, 0 failures**.

### 6.1 Design supersession

- The amber dragon face (approved 2026-12-09) is **superseded** and
  retired as the face (file kept). Gutta, on the blue boombox render:
  **"This the one tho but the mic is 🔥"** — the boombox won; the
  crowned mic mascot was parked, the crowned **cassette** is the
  mascot.
- A recolour amendment ("Make red and black") was then itself
  superseded: Gutta recoloured the art himself and sent
  `DESIGN-V3-redblack-boombox-FINAL-2026-12-10.jpg` — smoked black +
  crimson-red chassis, red LED header, red CRT scope, RED cassette,
  red tick rings hugging the knobs, and four preset buttons in the
  middle row (TRAP KING drawn lit). **V3 is the FINAL face and is
  baked as-is** — no hue work was done or needed.

### 6.2 Artwork production

- Plate: boombox cropped to the shell edge, image (95,112)–(1078,798)
  → **983×686** (editor native 983×686, resizable 560×391 … 1474×1029,
  fixed aspect).
- The presentation callouts (chips, caption text, leader lines) are
  printed OVER the unit in the render. They were removed by diffusion
  inpainting from the artwork's own surrounding pixels. The leader
  lines' true positions were measured with a bright-neutral pixel
  scan (plate coords: mascot x=48, header x=480, scope x=741, TRIM
  x=807, KNEE x=732 — the eyeball estimates were up to 30 px off and
  the first patch round missed; the scan is the authority). The two
  leader segments crossing the scope bezel's light top frame were
  re-seated with the frame's own per-row tones. A whisper of texture
  (σ≈2.5) over the inpainted areas keeps big fills from reading as
  CG-smooth slabs against the detailed PCB.
- Sprites: the 8 cassette states extracted from the V2 sheet on ONE
  union rect (275×295 final) so the mascot never jumps seat, and
  recoloured to the FINAL art's red cassette: low-saturation body
  pixels mapped onto a red ramp keyed by luminance; the gold crown,
  orange flame/stripes and black shades keep their own colours
  (expressions and escalation identical). The union rect's bottom
  was capped three times against the sheet's printed state labels
  (378 → 360 → 350): SLAMMED's label top sits at cell y≈352 and its
  sliver showed under the sprite twice before the cap cleared it —
  verified gone in the final crops.

### 6.3 The tick verdict — fixed and now a permanent check

Gutta, on the previous knob row: **"Small but them lines stay got
space from the circle"** → corrected **"Still I meant"**: the tick
marks were too small AND floated with a gap off the knob circle. The
FINAL art's printed rings show the seating he means: measured off
the plate, tick inner radius ≈ 52 against a 47 cap radius (gap ≈ 5),
ticks ≈ 13 long, hugging the cap. The knobs now DRAW their rings at
that seating (inner = cap + 4.5 native px, minors 11.5 / majors 15
long, red, identical on all three knobs). New permanent checks in
[10]: median tick inner radius per knob measures **gap 5.0 px** on
all three, tick length **11.0–11.5 px**, seating identical across
knobs (< 2.5 px spread), plus a proof the ring is drawn live (its
phases differ from the print). The old "annulus pixel-identical to
the artwork" check was retired — the drawn ring now legitimately
overlays the print at near-identical radii. Pointers also changed
to the FINAL art's red and stay one clean straight line: PCA-measured
angle errors **1.69° / 0.00° / 1.83°** (min/mid/max), identical
geometry across knobs (the min/max measurement now uses a principal-
axis fit because the value tag occludes the pointer's middle run —
a centroid read 3.4° of phantom error there).

### 6.4 The cassette is the meter (reactive mascot)

The processor already bent every sample through three shaper stages;
the readout taps that work without touching the DSP: per-sample
normalised bend is accumulated inside the existing oversampled and
weld loops (plus the true-peak tamer's pull, weighted softer), the
block max maps through bend/(bend+1.2), and an envelope with ~10 ms
attack / ~250 ms release (Twin Clip ballistics law) drives an
8-state machine — IDLE (0.35 s of input under −80 dBFS), CLEAN,
WARM, DRIVE, CRUNCH, HOT, CLIP, SLAMMED — with 0.05 downward
hysteresis so neighbours don't flicker. Measured on a −1 dBFS sine
(new section [11], all asserted):

| drive | 0 | 3 | 6 | 12 | 24 |
|---|---|---|---|---|---|
| settled state | WARM (2) | DRIVE (3) | CRUNCH (4) | CLIP (6) | SLAMMED (7) |

Monotonic throughout; a 3 s hold at drive 24 never leaves 7;
**bypass at drive 24 falls back to CLEAN (1)** on its own (bypass
feeds the meter zeros — the audio path is untouched and still
bit-identical); silence returns it to IDLE. Editor renders prove
the faces: SLAMMED shows 3,585 flame px in the window vs 765 for
CLEAN (the hand flame only). The window's interior matte was
re-drawn in the sheet's own near-black so the sprite sits naturally.

### 6.5 Preset buttons (new in the FINAL art)

Four REAL buttons seated on the artwork's printed buttons (2 px
bleed), each recalling a DRIVE/CEILING/OUTPUT landing through the
APVTS so the host sees the moves; knobs stay live afterwards:

| preset | DRIVE | CEILING | OUTPUT | the name's argument |
|---|---|---|---|---|
| TRAP KING | 18.0 | −1.0 | +2.0 | hottest — full push, loud out |
| PIMP TALK | 7.0 | −1.0 | 0.0 | smoothest — gentle knee territory, no makeup |
| THE KING IS BACK | 13.0 | −1.0 | +1.0 | bold/front — heavy drive, a step of makeup |
| I'M STILL HERE | 4.0 | −1.0 | 0.0 | gentlest — a kiss of warmth |

CEILING is −1.0 on all four: no name argues with the wall — the
welded ceiling is the plugin's whole point, and heat is what the
names trade in. **The light is honest** (A-B rules): it is COMPUTED
from the live knob values — turn any knob off a landing and the
light goes out by itself, and the stored `preset` parameter is kept
in step with that truth so a saved session restores the same light
(proven in [12]: recall → save → restore returns landing, parameter
and lit button). The plugin **opens on TRAP KING** (factory defaults
drive 18 / ceiling −1 / output +2 / preset 1) because the artwork
draws that button lit — the render check reads mean R 228.8 lit vs
63.0 dark. The welded ceiling was re-proven at each preset's exact
landing on the hot synthetic (the [1] grid doesn't contain these
cells): true peaks **−1.23 / −1.44 / −1.34 / −1.43 dB** at the −1
ceiling, sample peaks lower still.

### 6.6 Bugs caught by the bench this round

- Editor segfault on open: `resized()` dereferenced the preset
  buttons before they existed (the constructor's `setSize` fires it
  early) — null-guarded, and the constructor now calls `resized()`
  again after all children exist (a same-size `setSize` does not
  re-fire it; the buttons were boundless 0×0 until that call).
- First plate patches missed the annotation geometry by up to 30 px
  (estimates vs the pixel scan) — the scan-measured mask is now
  what's baked into `artwork/make_face_data.py`.

### 6.7 Renders (test-results/)

`editor-983x686-default.png` (opens on TRAP KING, IDLE cassette),
`editor-983x686.png` + `editor-620x433.png` (working settings),
`editor-min/mid/max-983x686.png` (pointer proof), crops:
`crop-knobs-tags.png`, `crop-scope.png`, `crop-presets.png`,
`crop-presets-lit.png` (I'M STILL HERE lit), `crop-mascot.png`,
`crop-mascot-clean.png`, `crop-mascot-slammed.png`,
`crop-bypass.png`, `editor-mascot-clean.png`,
`editor-mascot-slammed.png`. All inspected at zoom before this
section was written. **Next step is Gutta's eye on these renders;
the Mac build + auval happen only after he passes the face.**

## 7. FINISH ROUND (2026-12-10) — the smudge patches are gone

Gutta called the team back in ("Finish running the plugins. And
whatever get done first we'll test them out."). The one confessed
flaw blocking Heat Clip was the baked plate: blurry smudge patches
(centre + corners) left by erasing the presentation callouts printed
across his DESIGN-V3 artwork. His law stands: if the built face is
not his exact picture, it is not his. **No pictures were sent to
Gutta this round** (his standing words/numbers-only order); renders
below were inspected in the workshop only.

### 7.1 Cause

The §6.2 plate masked five huge rectangles over the callout blocks
and pyramid-diffusion-filled them. Diffusion cannot recreate PCB
traces, chips, screws or shell detail — it averages its way to
smooth blur, so every rectangle read as a smudge against the
detailed shell, worst at the centre PRESETS block and the corners.
The callout ink itself is thin (cream/white text, chips, leader
lines, dots); the rectangles erased far more artwork than the
callouts ever covered.

### 7.2 Rebuild (artwork/make_face_data.py, build_plate rewritten)

Same crop, same plate geometry — image (95,112)–(1078,798) →
**983×686**, editor seats untouched, **tick seating untouched**
(measured gap still 5.0 px, tick length 11.0–11.5 px, §6.3 — his
"tick lines stay small with space from the circle" spec; whether
the tick fix passes is still his call, not claimed here).

1. **Pixel-tight mask** of the callout ink itself: cream/white ink
   detected per zone (threshold per zone type so silver pins/jacks
   survive), dilated 2 px, plus leader lines at width 3 and dots at
   their measured positions. Mask = 64,578 px = **9.58% of the
   plate**; the other ~90% is his artwork's own untouched pixels.
2. **Background callouts** (top/bottom backdrop): harmonic fill +
   matched grain — the backdrop is a smooth gradient, so this is
   invisible there and only there.
3. **Shell callouts**: exemplar-based fill (Criminisi patch match,
   7×7 patches, 2,413 patches) cloning real shell texture into the
   erased strokes, donors restricted to the same panel band
   (KNEE/TRIM/PRESETS/header/mascot/scope) so texture matches its
   neighbourhood.
4. **Polish pass** for remnants the tight mask leaves: ghost text
   rows in the top corners (per-row backdrop colour), header leader
   dot (dial-strip transplant), bottom leader stubs at their true
   scan-measured x (342/480/619 — not the knob centres), KNEE leader
   dash and mascot leader line (row interpolation).

Iterations honestly recorded: exemplar-only left ghost speckle in
the backdrop and nicked the header "T" (leader mask too wide);
harmonic panel fill left a grey cloud at TRIM. The hybrid above is
what shipped into the plate. Two residues remain visible only at
2× zoom and read as design detail, stated plainly: a small warm
speck on the header dial strip where the leader dot sat, and
patchier-than-print dark texture in the bottom-right KNEE panel
(cloned texture, no rectangle, no blur). Neither is a smudge patch;
both are his eye's call if he zooms there.

### 7.3 Proof

Zoom inspection, crop by crop, native 983×686 and small 620×433:
centre, all four corners, header, scope surround, mascot window,
preset row, knob row, bypass corner — **no smudge rectangle visible
at either size**; callout text/chips/leader lines are gone; header
reads GUTTA / HEAT CLIP intact; PIMP TALK intact.

Permanent anti-smudge check added as suite section **[13]**
(tests/main.cpp): gradient-texture ratio inside each former callout
zone vs the shell ring around it, plus dead-smooth 16×16 block
fraction, at native and small size. Calibrated against the old
plate, which it would have caught in every zone:

| zone | old ratio | old dead | new ratio (983 / 620) | new dead (983 / 620) |
|---|---|---|---|---|
| TRIM | 0.178 | 0.84 | 0.727 / 0.497 | 0.00 / 0.00 |
| PRESETS | 0.058 | 1.00 | 0.370 / 0.324 | 0.06 / 0.04 |
| KNEE | 0.137 | 1.00 | 1.011 / 0.977 | 0.00 / 0.00 |

Gates: ratio > 0.25 and dead blocks < 0.35, both sizes, all zones.

**Full suite re-run: 847 checks, 0 failures** (`test-results/suite.log`)
— all 834 standing checks green (ceiling welded, drawn curve 29/29
worst err 0.0301, mascot states, preset landings and per-preset true
peaks −1.23/−1.44/−1.34/−1.43 dB, pointer/tick geometry), plus the
13 new anti-smudge checks. Engine, DSP, editor seats and control
seating are unchanged; only the plate pixels, the plate builder,
and the new check changed.

## 8. SHIP PREP (prepared, NOT executed — main agent runs this)

Heat Clip has never been pushed: repo `Dgutta912/github.com-login-device`
has no `heatclip/` folder and no Heat Clip workflow yet. Nothing
below was executed in the finish round — no push, no Mac build, no
delivery, no user contact.

### 8.1 Exact push list (local → repo `heatclip/`)

Push every file below (all are new to the repo). `Source/FaceData.h`
is ~1.7 MB — push it **separately** (large batches have failed with
HTTP 413 before; the connector also rejects binary files, which is
why artwork JPGs stay out and the baked header goes in).

| repo path | local md5 (2026-12-10 finish round) |
|---|---|
| `heatclip/CMakeLists.txt` | `2150ceee03adaaeb822997bc10dc3158` |
| `heatclip/HEATCLIP-MANUAL.md` | `3788c77deab2da44502078d6a8c6a89f` |
| `heatclip/Source/FaceData.h` | `2b2431625f5065a390e5a4b027586ab0` |
| `heatclip/Source/PluginEditor.cpp` | `16f8817d42c1002489dfb2e5d64027cf` |
| `heatclip/Source/PluginEditor.h` | `add9855368e45c2f5b9e6364d8ea70da` |
| `heatclip/Source/PluginProcessor.cpp` | `341ffd591752e5c6d2e6afd4fcfdbc50` |
| `heatclip/Source/PluginProcessor.h` | `3a3153231f0740647172ee7bc7c03120` |
| `heatclip/tests/CMakeLists.txt` | `a354ab6140b1fc3ff20e09e9523ac946` |
| `heatclip/tests/main.cpp` | `75564f493884ce01cdb94a791d343fd6` |
| `heatclip/tests/test_defines.h` | `a2cb9f7543c2018e1ae31f466cdc04e6` |

Do NOT push: design JPGs, `artwork/face.jpg`, `artwork/sprites.jpg`
(binaries — baked into FaceData.h), `tests/build/`, `test-results/`,
this REPORT.md (house convention: repo folders carry source, CMake,
tests, manual). Note `tests/CMakeLists.txt` reuses JUCE from a local
workshop path — tests are for the record; CI builds the plugin only.
`artwork/make_face_data.py` (md5 `4e47c31fb4c7a22385569c3651f957d8`)
stays local with the artwork it reads.

### 8.2 Workflow file (create via GitHub web UI — connector cannot)

Path: `.github/workflows/build-heatclip.yml`, modelled on the proven
Golden Ears workflow. Artefact paths follow the CMake target
`GuttaHeatClip` / product "Gutta Heat Clip" — verify on first run.

```yaml
name: Build Gutta Heat Clip
on:
  workflow_dispatch:
  push:
    paths: ["heatclip/**", ".github/workflows/build-heatclip.yml"]
jobs:
  build:
    runs-on: macos-14
    steps:
      - uses: actions/checkout@v4
      - name: Configure
        run: cmake -S heatclip -B build-heatclip -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
      - name: Build
        run: cmake --build build-heatclip --config Release
      - name: Sign and validate (auval gate)
        run: |
          AU="build-heatclip/GuttaHeatClip_artefacts/Release/AU/Gutta Heat Clip.component"
          VST3="build-heatclip/GuttaHeatClip_artefacts/Release/VST3/Gutta Heat Clip.vst3"
          codesign --force --deep --sign - "$AU" "$VST3"
          mkdir -p ~/Library/Audio/Plug-Ins/Components
          cp -R "$AU" ~/Library/Audio/Plug-Ins/Components/
          killall -9 AudioComponentRegistrar || true
          auval -v aufx Ghc1 Dgt9
      - name: Upload
        uses: actions/upload-artifact@v4
        with:
          name: DGUTTA-HeatClip-Mac
          path: |
            build-heatclip/GuttaHeatClip_artefacts/Release/AU/Gutta Heat Clip.component
            build-heatclip/GuttaHeatClip_artefacts/Release/VST3/Gutta Heat Clip.vst3
```

Do not weaken or remove the auval gate (`aufx Ghc1 Dgt9`).

### 8.3 Delivery (after a green Mac build + auval pass)

1. Verify downloaded artefact SHA256 against the GitHub digest.
2. Zip `.component` + `.vst3` + `HEATCLIP-MANUAL.md` (papers included).
3. Upload to Drive; trash any superseded zip.
4. ⭐ VERY IMPORTANT email: Drive link, install recipe, Terminal
   one-liner (`xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins; sudo xattr -dr com.apple.quarantine /Library/Audio/Plug-Ins; rm -rf ~/Library/Caches/AudioUnitCache`),
   usage notes, 847-check + auval proof, 168-sample latency and
   ceiling-lands-under disclosures, not-notarized disclosure.
5. Tell Gutta in chat the moment the email lands. Words/numbers
   only — no render picture unless he asks (standing order).
6. Reference video (mascot states + presets, standing reference-
   video law) still owed before/with delivery.
7. **His LUNA verdict is the final gate.** Do not claim Heat Clip
   "works" before it. V-Crown starts only after Heat Clip's face
   passes his eye (queue law).

## 9. FIX ROUND (2026-12-10, after Gutta's LUNA verdict) — handle, no presets, three-zone fire, numbers audit, Windows

Gutta tested the delivered build on MAIN Insert 1. Verbatim:
"Radio handle missing make sure them numbers right also face does
react that's a plus", then on the voice call: kill the presets
("I want the face to do the teaching. I don't need no presets"),
fire reads three ways ("right, too hot or just terrible"), a
numbers diagram like all his plugins, send him the fixed-face
picture, and "build it for Windows too."

### 9.1 Handle restored (his exact pixels)

Cause: the plate crop top (image y=112) chopped the chrome handle
at its posts; the grip top sits at image y~96. Fix: crop extended
up 34 px — image (95,78)-(1078,798) → plate **983x720**. The handle
is the artwork's own pixels at 1:1 (no hand-drawn handle, no
regenerated face); every shell pixel below is unchanged, shifted
down 34. Editor seats shifted with it (controls seated exactly as
before relative to the shell); native size 983x720 fits his
1280x800 screen, resize limits 560x410 … 1040x762 (max fits the
screen). Callout remnants in the new strip cleaned (caption
slivers, retro leader dot above the left post, header leader seam
through the grip row-interpolated — ribs are horizontal).
Pixel proof (suite [9]): grip chrome rail 1,665 px, left post
832 px, right post 586 px; render vs his design artwork
meanAbsDiff 1.80 (left) / 1.17 (right) across the handle bbox.
Permanent checks added.

### 9.2 Presets killed

Four live buttons, recall/light code, and the printed buttons are
gone. Printed button rects (measured x 342-406 / 416-476 /
488-548 / 560-620, y 463-505) erased from the plate; the panel is
a blank brushed plate, frame + screws intact. This also kills the
ghost lettering Gutta saw: the live buttons had been seated
~25 px off the printed ones (seat map was wrong), so printed names
peeked out above/behind — with no buttons at all there is nothing
to peek. Panel proof: cream lettering px 0, bright-red px 0, in
plate and render (permanent checks [9]/[12]).
Opening default: **DRIVE 6.0 / CEILING -1.0 / OUTPUT +0.0**.
DRIVE/CEILING/OUTPUT/BYPASS parameter IDs unchanged — saved
session values survive (proven [12]). The PRESET parameter remains
in the APVTS layout ONLY for host/session compatibility: inert,
no UI, writing it moves no knob and changes no sample
(bit-identical, proven [12]). Manual rewritten (no presets).

### 9.3 Fire = three readings

Envelope → exactly three zones, one cassette face each:
RIGHT (WARM sprite) activity < 0.50; TOO HOT (HOT sprite)
0.50-0.82; TERRIBLE (SLAMMED sprite) >= 0.82; silence IDLE;
0.05 falling hysteresis. Measured on a -1 dBFS sine, ceiling -1,
output 0 (suite [11]): drive 0/3/6 → RIGHT (activity
0.024/0.255/0.453), 9/12/15 → TOO HOT (0.602/0.713/0.794),
18/21/24 → TERRIBLE (0.852/0.895/0.925). Monotonic, 3 s hold no
flicker, bypass at drive 24 falls back to RIGHT, silence to IDLE.
Flame px SLAMMED 4,369 vs RIGHT 935. His word that the face
reacts in LUNA is ground truth; the bench re-proves transitions.

### 9.4 Numbers audit (new suite section [14])

- Value tags: full stepped-range format sweep — worst
  |shown-actual| 0.0001 dB on all three knobs, zero format faults;
  live tags in a real editor match APVTS values at 4 settings
  incl. extremes. One lie caught and fixed: OUTPUT at zero could
  read "+-0.0 dB" — formatDb now kills -0.0 ("+0.0 dB").
- KNEE %: face vs knee fitted from measured DC bend — 12/23/34/
  46/57% shown vs 12.1/23.3/34.6/45.8/57.1% measured (drive
  0/6/12/18/24), worst gap 0.6 points.
- TRIM line: dash row vs claimed ceiling row — err 0.3/0.2/1.0/
  0.4 px at ceiling -1/-6/-12/-18. Audit caught the dashes being
  swallowed by the curve glow at low ceilings: TRIM now draws
  OVER the curve, brighter (alpha 0x88→0xcc).
- Scope curve: drawn vs transferSample at 4 settings, 29/29,
  27/29, 29/29, 29/29 columns true, worst err 0.0434 ([2] proves
  transferSample vs the audio path; [3] the original setting).
- Ceiling promise at the four former preset landings: true peaks
  -1.23/-1.44/-1.34/-1.43 dB at ceiling -1 (unchanged).

**Full suite: 857 checks, 0 failures** (`test-results/suite.log`).
Tick seating unchanged (gap 5.0 px, length 11.0-11.5, identical
across knobs — his tick verdict still his call, not claimed).
Pointer angle errors unchanged 1.69/0.00/1.83 deg. Anti-smudge
zones re-based to the taller plate, all green.

### 9.5 Diagram + picture for Gutta

`~/workspace/GUTTA-Heat-Clip-DIAGRAM.png` (house style, fixed-face
render, every number called out with what it should read sitting
right; all values from the audit above). Fixed-face render:
`test-results/editor-983x720-default.png`. Main agent sends both
(he explicitly asked for the picture this round).

### 9.6 Ship notes (main agent runs this)

Changed files vs repo `heatclip/` (push these; FaceData.h
separately as before): HEATCLIP-MANUAL.md, Source/FaceData.h,
Source/PluginEditor.cpp, Source/PluginEditor.h,
Source/PluginProcessor.cpp, Source/PluginProcessor.h,
tests/main.cpp. CMakeLists.txt / tests/CMakeLists.txt /
tests/test_defines.h unchanged. The Mac workflow already exists
in the repo (runs-on macos-latest — §8.2's macos-14 was corrected
live); auval gate `aufx Ghc1 Dgt9` unchanged, must re-pass.
Windows: new workflow `.github/workflows/build-heatclip-windows.yml`
(windows-latest, cmake build heatclip/, upload VST3 as
DGUTTA-HeatClip-Windows) — ready-to-paste text is in the fix-round
report to the main agent. No Windows auval exists; final proof is
a Windows DAW and the delivery email must say so. Source
portability scan for MSVC: no GNU-isms, no designated initializers,
no `auto&` bank-style traps found; CMake OSX flags are inert on
Windows; FORMATS includes AU (JUCE skips AU off-Mac). First
Windows run is the proof, not this scan.

Honest remaining flaws: faint vertical seams where the printed
button gaps were on the blank panel (reads as panel segmentation);
the two §7.2 residues (header speck, bottom-right texture) still
there at 2x zoom; tick seating verdict still Gutta's to give.

## 10. KNOB FIX ROUND (2026-12-10) — ghost knobs, small ticks with space

Gutta, on the §9 fixed-face render: "Look at that pic and those
knobs." He was right again. The live knobs were seated at
x 285/467/648 while the printed knobs in his artwork sit at
x 342/480/618 (all y 586) — offsets of 57/13/30 px — so every
live knob had a printed ghost twin peeking out behind it, and
the 37 long red ticks crowded into the neighbouring rings.

### 10.1 Method

- **Printed knobs erased from the plate**: annulus r38-73 around
  each printed centre (cap rim + whole printed tick ring),
  clipped at y<=642 so the name pills are untouched. Fill is an
  analytic panel reconstruction (quadratic colour field fitted
  to the panel's own unmasked pixels + radial extension of the
  panel colours just outside each ring, angularly smoothed,
  brushed residual + grain, feathered) — exemplar fill was tried
  first and cloned PCB fragments into a ring this size, so it
  was rejected on inspection. The annulus is erased in the
  polish pass, NOT the exemplar mask, so every other plate fill
  reproduces exactly as §9 (changed pixels outside the annuli:
  173 JPEG-noise px). The radio stays his; only the duplicated
  printed controls go.
- **Live knobs reseated** exactly on the printed centres
  (342/480/618, 586), aligned over the name pills. Cap r46
  covers the printed cap centre.
- **Ticks redone to his standing spec** ("them lines stay got
  space from the circle"): 25 ticks, inner r53 (7 px clear gap
  from the cap), minors 6 / majors 9 long, outer r62 < half the
  138 px spacing — adjacent rings cannot overlap at native or
  minimum size.
- **Pointer/tag**: pointer shortened to r6-r38 (same 4.4 px
  width, identical on all knobs, sweep untouched — 288-degree
  JUCE sweep, CEILING -1.0 still points lower-right) and value
  tags reseated just under the caps (+34). The pointer's lowest
  reach (~31 px at min/max) never crosses the tag; it used to
  dive behind it at the extremes.
- Everything else from §9 intact: handle, no presets,
  three-zone fire, numbers truth, opening DRIVE 6 / CEILING -1 /
  OUTPUT 0, parameter IDs stable. Diagram regenerated on the
  new face (`artwork/make_diagram.py`, callouts re-aimed at the
  true knob seats).

### 10.2 Pixel proof (suite [10], permanent checks)

- Ghost: bright-red printed-tick pixels in plate annulus
  r50-72 = **0 / 0 / 0**; render beyond the drawn ring
  (r65-72) = **0 / 0 / 0**. One clean knob per control.
- Ticks: inner r53.5 (gap **7.5 px**), median length **5.5 px**
  (minors 6 / majors 9 by construction), outer r59 < 69
  half-spacing, identical across knobs, ring 453/454/453 px.
- Pointer: extent 37.8/38.1/36.6 (min/mid/max), width
  4.20/3.87/4.15 px (PCA minor axis), **identical across knobs**
  at every position; angle error 0.00/0.00/0.22 deg.
- Pointer vs tag: **0 pointer-colour px** inside the tag rect
  at min and max, all three knobs.
- Name pills: ink survival + pixel match vs plate, as before.
- **Full suite: 873 checks, 0 failures** (857 standing +
  16 new), numbers audit [14] re-run green.

### 10.3 Ship notes

Changed vs repo `heatclip/` (FaceData.h separately):
Source/FaceData.h, Source/PluginEditor.cpp, tests/main.cpp.
Manual unchanged. Renders: `editor-983x720-default.png` (new
face), min/mid/max, `crop-knobs-tags.png`, small 620x454.
Diagram: `~/workspace/GUTTA-Heat-Clip-DIAGRAM.png` regenerated.

Honest remaining flaws: a soft glow halo remains around each
knob where the printed tick glow was (reads as panel lighting,
mean annulus colour matches the original); the §9 residues
(blank-panel seams, header speck, bottom-right texture) are
unchanged; pointer sweep direction at CEILING -1.0 is still
Gutta's call, not changed here.

## 11. BEHAVIOUR RE-VOICE (2026-12-10) — model the Chili pepper functions

Gutta A/B'd Heat Clip vs Cymatics CHILI CLIP on the same MAIN
(Heat Insert 1, Chili Insert 2, knobs in the same spots; photos
`user/files/d5e0ec49...jpg`, `ad6c332d...jpg`). Chili: gentle
diagonal curve, pepper cool. Heat Clip: curve squashed flat,
cassette on fire at DRIVE 11.9 / CEILING -5.9 / OUTPUT -4.9,
KNEE 34%. His words: "soon as I put it on the music jumped all
the way up to the max... that shit is distorted. It don't sound
good. It's loud. The meter jumping past the red" / "y'all need
to model that chili pepper functions. Because whatever function
y'all been using are not working" / "see where them lines at and
see where my lines at and see why mine's on fire and that chili
still sitting over there cool as hell" / "All my plugins."
Recorded as blueprint §18 (behaviour law, all plugins).

### 11.1 Cause

DRIVE was raw pre-gain into a ceiling-normalised shaper with zero
compensation: factory default (6/-1/0) measured **+4.7/+5.0 LU**
louder than the mix fed in (Pull Up Pop Out / Made For This
masters), transfer flat at -1.65 dB for every input from -6 to
0 dBFS. Photo settings: transfer flat at -10.80 dB from -12 dBFS
in — a brick wall, exactly his photo. The fire meter was
worst-sample bend, which saturates on any hot programme, so the
cassette screamed whenever music played.

### 11.2 The re-voice (engine only; face/knobs/seats untouched)

1. **DRIVE taper** like the pro's input gain:
   `effectiveDriveDb = 24*(drive/24)^2` — opening 6 = +1.5 dB
   real push, half knob = +6 dB, full = +24 dB.
2. **Loudness compensation**: post-shaper trim
   `12*eff/(eff+10)` dB, fitted on his masters. DRIVE = heat,
   OUTPUT = volume.
3. **Wider knee**: 0.30..0.75 (was 0.12..0.57); KNEE % on the
   face is still the measured bend (audit refit, worst gap
   0.6 points: 30/41/52/64/75 shown vs 30.1/41.3/52.6/63.8/75.1).
4. **Fire = measured distortion ratio** (RMS error the shapers
   introduce / RMS signal, main + safety stages), zones
   RIGHT < 0.10, TOO HOT 0.10-0.45, TERRIBLE >= 0.45,
   0.02 falling hysteresis. Tamer no longer feeds the fire
   (gain riding is not distortion).

Parameter IDs/ranges/defaults unchanged (opens DRIVE 6 /
CEILING -1 / OUTPUT 0); saved session values survive; ceiling
weld + bypass bit-identical re-proven by the standing suite.

### 11.3 Measured proof (new suite [15], BS.1770 LUFS in-harness)

Programme loudness delta vs mix fed in, CEILING -1 / OUTPUT 0:

| DRIVE | 0 | 3 | 6 (opens) | 9 | 12 | 18 | 24 |
|---|---|---|---|---|---|---|---|
| Pull Up Pop Out (-12.14 LUFS in) | +0.05 | -0.03 | **-0.15** | -0.12 | +0.10 | +1.14 | +2.43 |
| Made For This (-10.96 LUFS in) | +0.13 | +0.07 | **-0.02** | +0.08 | +0.41 | +1.34 | +1.93 |

Before: +4.7/+5.0 LU at the opening, +11.0/+10.3 LU at DRIVE 24.
Now: no jump on insert, flat to half knob, gentle rise after.
Permanent gates: |delta| <= 0.5 LU at default, <= +3 LU and
>= -1 LU everywhere, <= 1.6 LU between steps.

Transfer (dB in -> dB out), before -> after:
- Default 6/-1/0: -20->-14.00 -12->-6.00 -6->-1.65 -3->-1.65
  0->-1.65 (brick) -> **-20->-20.07 -12->-12.07 -6->-6.08
  -3->-3.72 0->-2.75** (diagonal, bends at the top like the
  Chili line).
- Photo 11.9/-5.9/-4.9: -20->-13.05 -12->-10.80 -6->-10.80
  (brick) -> **-20->-23.45 -12->-16.51 -6->-15.29 -3->-15.25
  0->-15.25**. His turned-down ceiling/output now actually turn
  the sound down (loudness delta -7.2/-6.9 LU, peak -14.8/-13.8)
  instead of the old -0.2 LU "loud anyway."

Fire truth: on his masters the opening reads RIGHT, DRIVE 12
TOO HOT, DRIVE 24 TERRIBLE; **photo settings read TOO HOT, not
full-blaze** (activity 0.28/0.43). Sine THD at zone boundaries
(-1 dBFS, ceiling -1): drive 0 THD 3.2% RIGHT, 6 THD 7.7%
(activity 0.141 - a constant full-scale tone is hotter than
programme, so TOO HOT there is honest; on music the opening is
RIGHT), 12 THD 20.7% TOO HOT, 18 THD 35.2% TERRIBLE, 24 THD
43.7% TERRIBLE.

**Full suite: 935 checks, 0 failures** (`test-results/suite.log`)
— ceiling sweep, transfer honesty, bypass, matrix, state, soak,
allocations, editor/gauntlet, drawn curve (29/29, worst err
0.0104), fire, no-presets, anti-smudge, numbers audit, behaviour.
Manual + diagram regenerated (KNEE 30/41/75, level-matched
opening, fire guide DRIVE ~9 RIGHT / ~12 TOO HOT / 18+ TERRIBLE).

### 11.4 Ship notes

Changed vs repo `heatclip/`: Source/PluginProcessor.cpp,
Source/PluginProcessor.h, Source/PluginEditor.cpp,
tests/main.cpp, HEATCLIP-MANUAL.md. FaceData.h unchanged this
round. Mac workflow + auval `aufx Ghc1 Dgt9` must re-pass;
Windows workflow per §9.6. No push/build/email from the bench —
main agent ships Mac+Windows and emails him. His LUNA verdict
is the final gate; the head-to-head vs the pepper on his MAIN
is the test that counts.

Honest remaining flaws: photo-settings transfer still flattens
above -6 dBFS in (ceiling -5.9 + output -4.9 is a low wall by
his own knob choices — the curve now gets there diagonally
instead of living there); DRIVE tag shows knob dB, real pre-gain
is tapered (manual states the taper plainly); §9/§10 residues
(panel seams, header speck, knob glow halo, tick verdict) stand.

## 12. FACE/SOUND/STABILITY AUDIT (2026-12-10 ~21:15 AKST)

Gutta: "Fix my clip I'm done that look how all kinds of line pop
up boxes messed up whole plugin trash" — scope widened to
face + sound + stability ("Everything it could").

### Actually broken (face)
1. **Scope box overflowed its frame on every side.** Live plot
   rect was 652,246 271x251; printed CRT screen interior is
   ~660,255-915,490. The dark plot square stuck out past the
   frame left/bottom/right and the curve tail exited
   bottom-left outside the screen — his "lines pop up, boxes
   messed up," literally. Fixed: plot seated inside the
   screen (666,260 250x226), ALL scope drawing clipped to a
   rounded screen rect, curve/TRIM mapping padded 8px so
   nothing touches the frame. Printed-curve sliver at the
   right edge covered by the widened plot.
2. **Mascot matte covered the window frame + PLAY strip top.**
   Seat was 28,232 274x242; inset to 34,246 254x208, inside
   the printed window, strip fully clear.
3. Regression check added: zero curve-amber pixels outside
   the scope screen rect (4px frame margin for printed glow).
   Test seats/mappings updated to the new geometry; drawn
   curve + TRIM row truth re-proven at the new seats.

### Checked clean
- Knobs/ticks/tags/name pills: seated, spaced, readable
  (zoom-inspected). Handle restored. Blank panel: no ghost
  lettering (seams/slits are plate texture, §9 residue).
- Sound vs Chili standard (§11, re-run): opens -0.15/-0.02 LU
  on his masters, diagonal transfer, fire RIGHT at opening /
  TOO HOT photo settings, ceiling welded every sweep cell,
  bypass bit-identical.
- Stability: soak 30x4s hot, SR/block matrix, state
  round-trip, silence/denormal tail, 0 allocations in 200
  steady-state blocks. Editor open/close covered by render
  sections. CPU: suite programme renders real-time on VM.
- **936 checks, 0 failures** (`test-results/suite-audit5.log`).

### Ship notes
Changed: Source/PluginEditor.cpp, tests/main.cpp only.
FaceData.h/processor untouched. Main agent ships Mac+Windows;
his LUNA head-to-head vs the pepper remains the final gate.

## 13. 22:20 HEAD-TO-HEAD EVIDENCE — STALE INSTALL VERDICT (2026-12-10)

Gutta photo+video vs CHILI CLIP (Heat MAIN Insert 1, Chili
Insert 2): preset buttons TRAP KING / PIMP TALK / THE KING IS
BACK / I'M STILL HERE on the face, ghost knob beside DRIVE,
KNEE 12% (photo, DRIVE 0.0 / CEILING -4.1 / OUTPUT -2.0) and
46% (video), curve steep-then-flat, tick rings hugging knobs.

**Verdict: stale install, not a shipped defect.** Proof:
1. Source grep: no preset names anywhere in Source/ (only the
   inert host-compat PRESET parameter + comments). Panel is
   blank artwork; suite [12] pixel audit: 0 cream lettering px,
   0 button-red px.
2. Shipped Mac binary (GUTTA-Heat-Clip-Mac.zip) strings:
   0 occurrences of TRAP KING / PIMP TALK / KING IS BACK /
   STILL HERE in the .component.
3. KNEE 12% is impossible in current build: kneeForDrive floor
   is 0.30, face reads 30% at DRIVE 0 (old law was 0.12..0.57 —
   his face is the pre-re-voice build, first delivery).
4. Fresh render at his exact photo settings
   (`editor-gutta-photo-settings.png`, zoom-inspected): no
   preset buttons, blank panel, ONE knob per control (no
   ghost), ticks small with clear gap from caps, KNEE 30%,
   curve diagonal bending under the TRIM dash.
5. Transfer at 0/-4.1/-2 measured: -20->-22.00, -12->-14.00,
   -6->-8.04, -3->-6.38, 0->-6.11 dB; slope -20..-6 =
   1.00 dB/dB (diagonal, not squashed). Top sits below TRIM
   because OUTPUT -2.0 pulls it down — truthful, by his knob.

New permanent suite [16] testGuttaPhotoSettings: KNEE floor/
ceiling, photo-settings transfer monotonic + slope > 0.65 +
top respects ceiling+output, renders at his settings.
**Full suite: 941 checks, 0 failures**
(`test-results/suite-photo-full.log`).

Fix needed is install-side, not code: replace BOTH .component
and .vst3 with the scope-fix delivery, quarantine line, rescan
— LUNA may be loading the old AU while the new VST3 sits
unused (or vice versa). No source change this round except
tests/main.cpp [16].

## 14. PEPPER BLUEPRINT REBUILD (2026-12-10 ~22:39 AKST)

Gutta pasted the Cymatics Chili Clipper page as the spec:
"Not wasting my time I just gave you a blueprint. Your way
hasn't worked." Rebuilt to exactly that job, boombox face,
nothing added. Suite section [17] is the permanent proof.

### What changed
1. **Three knobs, pepper names**: INPUT GAIN / THRESHOLD /
   POST. Parameter IDs unchanged (drive/ceiling/output) and
   ranges/defaults unchanged (6.0 / -1.0 / +0.0), so saved
   sessions restore; only display names + face pills changed.
   Live cream pills drawn over the printed DRIVE/CEILING/
   OUTPUT pills (122x36 native, fully covering — first seat
   let printed pill tops peek as ghost words, caught on the
   zoom crop and reseated; scope clip region also had to be
   save/restored or it ate the pills).
2. **Real-time graph**: live dot (in peak -> out peak,
   instant attack / ~250 ms release) riding the transfer
   curve + standing dashed THRESHOLD line at the input amp
   where driven signal hits the clamp. TRIM/KNEE readouts
   kept. Processor publishes in/out block peaks (atomics).
3. **Fire OFF when bypassed**: zone/sprite/activity zero the
   instant bypass engages (was: decayed to RIGHT). Suite
   [11] expectation updated; [17] re-proves.
4. **Auto-size on open**: default editor 820x601 (was native
   983x720, which LUNA chrome + dock could cut on 1280x800).
   Resizable, aspect locked, max 1040x762.
5. Engine unchanged from §11 re-voice (tapered input gain,
   loudness compensation, wide knee, ceiling weld + TP
   tamer, bypass bit-identical) — that IS the pepper
   behaviour, now wearing the pepper's names and graph.

### Drum-bus shave bench ([17], synthetic kick/snare/808,
120 BPM, peaks -0.3 dBFS, crest 15.47 dB, THRESHOLD -1, POST 0)
INPUT GAIN 3.0 shaves **1.56 dB** peak, RMS -0.23 dB,
TP -1.86; 4.5 shaves **1.95 dB**, RMS -0.34 dB — the page's
1.5-2 dB pre-limiter shave, loudness preserved. Factory
open (6/-1/0) on drums: RMS -0.45 dB, peak -2.80 — no jump.
Masters no-jump/diagonal/fire re-proven by [15]/[16].

**Full suite: 947 checks, 0 failures**
(`test-results/suite-blueprint.log`). Renders zoom-inspected:
`editor-blueprint-820x601.png`, `editor-blueprint-983x720.png`,
`crop-knobs-blueprint.png`, `crop-scope-blueprint.png` — no
ghost knobs, no preset buttons, no ghost words, scope
contained, pointers one clean line, ticks small with space.

### Ship notes
Changed: Source/PluginProcessor.cpp, Source/PluginProcessor.h,
Source/PluginEditor.cpp, Source/PluginEditor.h, tests/main.cpp,
HEATCLIP-MANUAL.md. FaceData.h unchanged. AU Ghc1 identity
unchanged; auval must re-pass. Param display-name change is
the only session-visible change (values/IDs identical).
Honest flaws: live dot is block-peak based (not waveform);
§9/§10 plate residues stand; his LUNA head-to-head vs the
pepper is still the final gate — and his install must be the
new build (KNEE floor 30%, INPUT GAIN pill = the tell).

## 15. MIXTAPE FACE (2026-12-10 ~23:04-23:08 AKST)

Gutta sent the MIXTAPE boombox design: "This is how I want
it no more excuses" / "Zoom in and out get it right" /
"Line by line" — then the correction: "Mixtape is the heat
clip." Same plugin, same pepper-blueprint job, AU Ghc1 /
com.dgutta912.heatclip unchanged, wearing the MIXTAPE face.
His gate: he sees renders/numbers FIRST, grades before ship.

### Face (his exact picture, plate 1264x672)
Transparent red shell + circuit board, handle inside frame,
BOUTIQUE AUDIO pill, LED GUTTA MIXTAPE, crowned pixel
cassette mascot top-left, tweeters/screws, big speakers,
cassette window (reels/grid/SAT/BIAS printed), DRIVE/
WARMTH/OUT screwed name plates. Erased from plate only:
printed tick rings (annulus r40-72, analytic panel fill),
gibberish letters (WEK/110/II zones, 0 cream px proven),
printed S-curve (column-interp fill). Art-match vs design:
header 2.27 / speaker 1.33 / mascot 11.11 meanAbsDiff
(mascot = idle dim only). Live knobs seat on printed
centres (448/626/804, 572): black cap r44 red ring, ONE
clean red pointer (angle err <0.25 deg, identical geometry
all knobs), 25 small ticks gap 7.5-8 px, length 5.5 px,
no ghost knobs (0-1 bright-red annulus px). Value tags
6.0 dB / 40% / +0.0 dB between cap and plate. Auto-size
980x521 open (fits 1280x800 + chrome/dock), aspect-locked
640x340..1120x596.

### Knob mapping (session compat)
DRIVE = input gain (id drive, 0-24, def 6). WARMTH = NEW
param (0-100, def 40): knee/threshold character — knee =
drive-base law x (0.65+0.80*w), threshold = ceiling -
0.4*w dB. OUT = post (id output). Ceiling id/range/def
unchanged, now hidden weld ceiling (THRESHOLD promise
-1 dB sample+true peak unmoved by warmth; proven warmth
0/100 x drive 6/24 x OUT +12: TP <= -1.16). Old sessions
(no warmth param) restore knobs + WARMTH 40 (proven).
Display names DRIVE/WARMTH/OUT.

### Window + mascot truth
Live transfer curve over reels (drawn-vs-measured proven
[3]/[14]), threshold dash row proven, standing threshold
line, live dot, SAT % = DRIVE share, BIAS % = WARMTH,
both change with knobs (proven). Fire three readings from
measured distortion ratio; glow/flame tongues over baked
mascot, dim idle, dimmer + off bypassed. Fire TERRIBLE
edge recalibrated 0.45 -> 0.48 for the warmth knee
(photo settings activity 0.436 read TOO HOT, not blaze).

### Numbers (factory DRIVE 6 / WARMTH 40 / OUT 0)
No jump: PullUpPopOut -0.15 LU, MadeForThis -0.02 LU,
drums RMS -0.46 dB. Drum shave: DRIVE 3.0 shaves 1.64 dB,
RMS -0.24, TP -1.94 (page's 1.5-2 dB class). Warmth
transfer @DRIVE12: -3 dB in -> -5.53 (W0) / -5.83 (W50) /
-6.21 (W100). Bypass bit-identical, fire off instantly.

**Full suite: 960 checks, 0 failures**
(`test-results/suite-mixtape-full.log`), sections [9]/[10]
reworked to MIXTAPE geometry, [18] new. Manual rewritten.
Diagram: ~/workspace/GUTTA-Heat-Clip-MIXTAPE-DIAGRAM.png.

### Honest flaws
- Knob annulus fill reads as flat dark mounting discs at
  zoom (analytic field; circuit texture not cloned there).
- Curve top-right touches printed BIAS "B" at factory.
- Mascot printed flames are baked art; only glow/dim/
  tongues are live. Idle dim is a translucent overlay.
- Live dot is block-peak based, not waveform.
- Old face files still in artwork/ (face.jpg, sprites.jpg,
  make_face_data.py) — not embedded, not referenced by
  tests anymore; delete on his word (old-stuff purge).
- auval + his LUNA verdict still the gate. NOT passed,
  NOT shipped: renders/numbers checkpoint for his grading.

## 16. SIZE FIX (2026-12-11 ~00:14 AKST LUNA verdict)

Gutta loaded the MIXTAPE face: "so big I can barely see
what it says... stuff going out of the screen... stuff at
the bottom and I can't even read it." 980x521 default was
too big inside LUNA on 1280x800 (chrome/headers/dock), and
a host-restored oversized editor could persist.

Fix: default open 760x404; resize limits 680x362..880x468
(aspect locked); oversized/undersized restored size clamped
on first show (visibility/parent change, once — later
resizing is his option). Value tags enlarged (76x26 native,
was 58x19), SAT/BIAS readout font up, BYPASS font scales
with pill. Suite [17] grown: exact default, restored
1264x672 clamped to 880x467 on show, undersized raised to
minimum; [18] renders default/min/max + simulated LUNA
1280x800 bounds (face wholly inside, margins all round).
Zoom-inspected: DRIVE/WARMTH/OUT plates + 6.0 dB / 40% /
+0.0 dB tags readable at default.

**Full suite: 963 checks, 0 failures**
(`test-results/suite-sizefix.log`). Renders:
editor-mixtape-default-760x404.png,
editor-mixtape-in-luna-1280x800.png,
editor-mixtape-min-680x362.png, editor-mixtape-max-880x468.png,
crop-sizefix-knobrow-2x.png. NOT shipped — he grades first.
Known flaw stands: curve tip touches printed BIAS at factory.

## 17. PEPPER NUMBERS FIX ROUND (2026-12-11 ~00:46 AKST)

Gutta's head-to-head photo (Chili Clip Insert 2, MIXTAPE
Insert 1): pepper INPUT top = 0.0 dB vs his DRIVE top =
12.0 dB; pepper THRESHOLD top = -11.1 dB vs his WARMTH 50%;
pepper POST 3 o'clock = 80%, 0.0 dB vs his OUT +5.3 dB.
Order: same numbers at same spots. Also: oval lights under
knobs removed, numbers inside tape screen; fire starts
cool; name is GUTTA MIXTAPE inside too. Tape-unravel is
NOT implemented (proof video only).

### Mapping (measured in suite [19], pointer spots)
| spot | DRIVE | WARMTH | OUT |
|---|---|---|---|
| min | -12.0 | -22.2 | -26.0 dB |
| top | **0.0** | **-11.1** | -10.0 dB |
| 3 o'clock | +7.5 | -4.2 | **+0.0 dB** |
| max | +12.0 | 0.0 | +6.0 dB |

Bold = pepper-measured spots, matched exactly. Pepper
min/max were NOT measured; endpoints are our choice
(linear dB ranges), disclosed. Face names stay
DRIVE/WARMTH/OUT. DRIVE is now truthful input gain dB
(negative = trim); WARMTH reads threshold-style dB and
maps internally to the 0..100 knee/bias character
(top = 50%). Factory = pepper spots 0.0 / -11.1 / +0.0,
opens clean: masters +0.04/+0.13 LU, zone RIGHT/cool,
drums RMS -0.12 dB, peak shave at DRIVE +3 = 1.72 dB.
Face turns TOO HOT at drive ~5.2-6 on his masters
(pepper face changes ~5.2). Old sessions: IDs unchanged,
plain values clamp into new ranges (e.g. old DRIVE 6 now
means +6 dB input - hotter than before; disclosed).

### Face changes
- Oval value lights under knobs GONE (pixel-audited
  <40 cream px). Three numbers in a strip inside the top
  frame of the tape screen: 0.0 / -11.1 / +0.0 dB factory.
- SAT/BIAS printed labels kept (his design; TRIM/KNEE
  question unclarified - flagged). SAT/BIAS % values
  removed so no % numbers compete with the dB readouts.
- FIRE STARTS COOL: zone idle/RIGHT dimmed hard, no glow
  (factory flame px 1105 -> 1 by the suite predicate);
  glow only zone TOO HOT, tongues TERRIBLE, off bypassed.
  Baked printed flames still faintly visible under dim -
  honest flaw, art itself carries flames.
- TAPE UNRAVEL: NOT in the plugin. It was briefly drawn
  in this round, then removed before grading — the unravel
  idea is a separate proof video only, and Gutta rejected
  it in-plugin ("too much"). Suite [19] now gates the
  opposite: hot window tape-brown px below reels must not
  grow vs cool. Mascot faces carry the reading.
- NAME: PRODUCT_NAME + getName() = GUTTA MIXTAPE; file
  names will follow product name on build. AU code Ghc1,
  manufacturer Dgt9, bundle com.dgutta912.heatclip KEPT
  for session recall. Manual renamed MIXTAPE-MANUAL.md.
- SIZE: 760x404 default + clamp-on-open already in (§16),
  re-proven; whole face in simulated LUNA 1280x800.

Suite [19] new (mapping table, name, cool flame px,
no-unravel px gate); [9]/[10]/[14]/[15]/[17]/[18] reworked to
pepper scale. Renders: editor-mixtape-pepper-numbers.png,
crop-mixtape-window-pepper.png, crop-mixtape-knobs-pepper.png,
crop-mixtape-window-hot.png, crop-mixtape-window-cool.png,
editor-mixtape-default-760x404.png,
editor-mixtape-in-luna-1280x800.png. Zoom-inspected.
NOT shipped - he grades first. auval + LUNA verdict gate.

## 18. MIXTAPE FACES (2026-12-11 ~01:03-01:13 AKST)

Gutta rejected the tape unravel ("too much", covers knobs,
no flames around the head) and sent five pepper face
photos. Order: original design, mascot FACE reacts like
the pepper ladder. Unravel overlay removed completely
(editor + [19] checks now prove NO unravel: tape-brown px
below reels cool 540 / hot 522, ~equal).

### Five faces (confirmed order)
1 COOL grin = baked art, flames dimmed down (radial dark
wash + mascot silhouette redrawn from his plate so body/
crown stay bright; flame-strip px beside body 150 vs
1118 at fire). 2 OH (brows up, wide eyes, round mouth).
3 TEETH CLENCHED, eyes squeezed. 4 WORRIED / SIDE-EYE
(brows up middle, pupils cut side, grimace). 5 FIRE /
TERRIBLE (steep angry brows, narrowed eyes, open yell,
baked flames full + live glow + flame tongues). Flames/
glow ONLY state 5; heat wash on body only 3-4. Label
repainted in its own stripe colours under states 2-5 so
no baked features ghost through. Bypass/silence = cool,
dimmer (off). Zoom-inspected mascot crops all five.

### State drive
Same measured distortion activity; edges 0.04 / 0.10 /
0.25 / 0.48 (RIGHT splits cool/oh, TOO HOT splits
clenched/worried, TERRIBLE = fire), downward hysteresis
0.02, rises at once. Hot-sine sweep: face1 at -12/-6,
2 at 0 (act 0.052), 3 at +2 (0.175), 4 at +4..6
(0.311/0.434), 5 at +8..12 (0.541/0.702); descending
never below ascending at same drive; bypass at 12 drops
5 -> 1. Factory/silence face 1. Pepper numbers, name,
760x404, in-window readouts, no presets, ceiling/bypass/
shave all unchanged and re-proven.

### Reaction video
~/workspace/mixtape-faces-reaction.mp4 (760x404, 24 fps,
8.58 s, 231 KB): DRIVE sweeps -6 -> +12 -> -6 feeding a
hot sine through the real processor/editor paint; faces
ladder 1->2->3->4->5 (turns at drive -0.1/+1.1/+3.2/+6.9)
and back down 5->4->3->2->1 (+6.3/+2.6/+0.2/-1.2,
hysteresis visible), knob pointer + in-window numbers +
curve moving. Extracted frames verified by eye.

Suite [20] new (mapping, hysteresis sweep, cool factory/
silence/bypass, flame-strip audit, label-change audit,
renders editor-mixtape-face1-cool..face5-fire.png at 760
+ crop-mixtape-face*.png 2x). [19] flame audit moved to
strips beside the body (crown gold is not flame).
**Full suite: 1001 checks, 0 failures**
(`test-results/suite-mixtape-faces.log`). Manual updated.
Honest flaws: faint baked flame-edge glow still visible
beside body/fists in states 1-4 (dimmed ~7x vs fire, not
erased - it is in his artwork); face overlays are drawn
linework, crisper than the pixel art at big zoom; curve
tip still touches printed BIAS at factory. NOT shipped -
he grades first (video + renders). auval + LUNA gate.

## 19. Pepper out-of-box defaults + threshold semantics (2026-12-11 additions)

Gutta measured the pepper live: out of the box INPUT 0.0 dB
straight up, THRESHOLD ~-4.0 dB near 3 o'clock, POST 80% =
0.0 dB at 3 o'clock; THRESHOLD straight up = -11.1 dB.
Factory now opens exactly there: DRIVE 0.0 (up) / WARMTH
-4.0 (near 3 o'clock) / OUT +0.0 (3 o'clock); WARMTH top
still reads -11.1 dB. WARMTH character mapping inverted to
threshold semantics: lower dB = more bend (top -11.1 = 50%,
-22.2 = 100% soft/early, 0 = 0% hard/late), so turning
WARMTH backward makes the face and forward is fine, like
the pepper. Face checks (hot sine): input -4.3 -> face 1
(calm, act 0.000); drive +3 clockwise from up -> face 3
(act 0.225); warmth -22.2 backward -> face 2 (0.084) vs
warmth 0 forward -> face 1 (0.024). No-jump re-proven at
new factory: PullUpPopOut +0.05 LU, MadeForThis +0.12 LU,
zone RIGHT/cool; drums RMS -0.11 dB. NO tape unravel, NO
flames around head except face 5 (his reversal) - gated
in [19]/[20]. Manual + diagram updated (opens -4.0).
**Full suite: 1005 checks, 0 failures**
(`test-results/suite-mixtape-defaults.log`). NOT shipped -
he grades picture/video first; auval + LUNA gate.

## 18. Pepper fix round (2026-12-11, Gutta LUNA verdict: "does nothing to clip")

Root causes: (1) loudness compensation cancelled DRIVE; (2) WARMTH only
nudged a knee 0.4 dB under a hidden -1 ceiling; (3) ranges half the
pepper's (DRIVE +12 vs +24, threshold -22.2 vs past -51.8); (4) face
driven only by distortion ratio, so it moved late; (5) five faces,
pepper has six.

Fixes: compensation removed; WARMTH is the actual clip threshold
(-60..0 dB, skew taper: top -11.1, factory -4.0 near 3 o'clock,
second readout = threshold linear 0.63/0.28/0.00 like pepper);
DRIVE -24..+24; safety/weld/tamer cap = min(0 dBFS, WARMTH+OUT) so
peaks hold at threshold+OUT; bypass button removed from face (host
bypass + session param still bit-identical); six faces (cool/oh/
teeth/worried/spiral/fire) driven early by knob heat DRIVE-WARMTH
(factory heat 4.0 cool, +0.5 touch = oh, INPUT 6.7 oh, THRESH -12.4
teeth, INPUT 14.3 worried, THRESH -51.8 spiral, INPUT 22.2 fire),
activity can raise, OUT never moves face, spiral overrides fire
when threshold dragged under -28. AU: Info.plist verified correct
(aufx/Ghc1/Dgt9, DGUTTA912: GUTTA MIXTAPE); added explicit
AU_MAIN_TYPE + AU_SANDBOX_SAFE. Likely AU-not-showing cause is
install/cache (AU folder wrapper vs .component itself, stale
AudioUnitCache, or listing under manufacturer DGUTTA912) — manual
now says so. Not proven in LUNA.

Measured proof (bench drums, in peak -0.30 dBFS, RMS -15.77 dB):
factory 0/-4/0 peak -4.56 RMS -16.15 (-0.38) face 1;
DRIVE +6 peak -4.50 RMS -12.67 (+3.09) face 2;
DRIVE +12 peak -4.55 RMS -9.98 (+5.78) face 4;
DRIVE +24 peak -4.55 RMS -7.07 (+8.70) face 6;
WARMTH -11.1 peak -7.44 RMS -19.36 face 2;
WARMTH -30/OUT +6 peak -9.80 RMS -26.87 face 5 spiral.
Suite: 1036 checks, 0 failures (new section [21] gauntlet).
Proof video ~/workspace/mixtape-fix-proof.mp4 (DRIVE -6→+24→0,
then WARMTH -4→-51.8 spiral); face stills test-results/
editor-mixtape-face1..6-*.png. NOT shipped — Gutta grades first.

Remaining flaws: curve tip still touches BIAS label at factory;
in-screen numbers small at 760; baked flames faint under cool dim;
factory peak drops to -4.56 on hot programme (pepper-true threshold,
RMS near level-matched but peak lower — OUT/WARMTH-forward restores);
activity meter reads low on sparse drums (knob face leads there);
AU/LUNA behaviour unproven until his test.

## 19. BURNT TAPE OUT — 2ND KNOB TO THE END (2026-12-11)
Gutta grading proof: "when it goes back to end the cassette
tape should look like its out almost like pepper look burnt
up" + correction "2nd knob I meant" + his own 5-panel mascot
progression art (panel 5: charred black/grey body, crown
still gold, spiral eyes, tongue out, smoke, tape unraveled
at feet; panels cropped to artwork/mixtape-panel1..5-reference.jpg).
Implemented: burntAmount ramps WARMTH -28 -> -51.8 (full at
pepper's measured end, stays to -60). Cassette window: scorch
wash, scorched tape ribbons spilling off both reels looping/
piling inside the window, charred bottom, flickering embers —
clipped to plot, under curve, readouts paint after (numbers/
knobs never covered; containment pixel check drive/out knob
diff 0.000). Mascot: panel-5 match — body/arms/feet charred
(crown gold), glowing cracks, label charred, spiral eyes,
tongue out past burn 0.45, smoke wisps, tape loops on the
ground at his feet. Window char/ember px cool 6835 ->
mid(-40) 12770 -> end(-51.8) 19993; mascot tape-out diff
28.84. Suite 1040 checks, 0 failures. Proof video re-rendered
(DRIVE sweep, then WARMTH -4 -> -51.8 burnt hold); stills
editor-mixtape-warmth-end-burnt.png, crop-mixtape-warmth-end-burnt.png,
face5-spiral still now rendered at WARMTH -51.8 truthfully.
NOT pushed/emailed — Gutta grades. Flaws: window tape loops
read stylised/horseshoe at 760; mascot is overlay-drawn on
his baked art (not his panel art itself, crown not tilted);
LUNA/auval unproven until ship round.

## 20. TAPE REDO after Gutta grade "F - Tape" (2026-12-11)
His zoom verdict on §19: orange horseshoe/scribble loops,
smudge mascot — not his panel 5. Redo: tape is now filled
RIBBON geometry (tape::drawStrand) — width twists narrow/
wide along each strand (tape rolling edge-on), dark brown
flat body, dark scorched edge, broken sheen only where the
flat catches light, soft shadow; 15 window strands (reel
spills with S-kinks, tilted tangled loops, front crossings,
trailing ends) + 9 mascot strands (body spill + ground pile
at feet), all crossing over/under, contained (knob diff
0.000). Mascot: second dark wash kills baked flames in
burnt state (panel 5 has none), cracks/smoke subdued.
Zoom-inspected personally: mascot crop, window crop, full
760 + 1264 vs panel 5 — tape now reads as tangled brown
ribbon pile in both places, no orange arcs. Honest flaws:
mascot is still overlay on small baked art (crown/flame
edges at fists not panel-clean, crown not tilted); window
pile sits low in window. Suite 1040 checks, 0 failures;
burnt char px cool 6835 -> mid 8821 -> end 12290; mascot
diff 31.07. Proof video re-rendered 13.7s. NOT pushed/
emailed — Gutta grades.

## 21. HIS PANEL ART EMBEDDED, OLD DELETED (2026-12-11)
Gutta graded §20 tape redo "kinda dope still not mines",
sent his 5-panel art again: "Ask yourself does that look
like what I sent you" -> "Delete it out 0 of old": delete
ALL old mascot/face overlay drawing code + old face art,
zero old left, only his panel art faces remain.
Done: artwork/make_mascot_panels.py crops his 5 panels
(image_2096c9c_99_2jre.jpg), alpha-mattes the dark
background (strong-pixel silhouette + closing/hole-fill so
black shell/arms/legs survive; warm glow distance-faded
partial alpha; panel5 lower body keyed vs its maroon floor
so legs/shoes/tape survive), bakes PNGs into
Source/MascotData.h with uniform-scale dest rects (plate
coords, centre x260, baseline y330, scale 0.48; crown/
feet/tape visible, title/numbers/knobs never covered).
Editor drawMascotPanel only picks/draws his panel:
1 cool=panel1 thumbs-up, 2 oh=panel2 smirk, 3 teeth=
panel3 grin flames, 4 worried + 6 fire=panel4 angry fire,
5 spiral/burnt WARMTH-end=panel5 burnt tongue tape-out.
Bypassed = panel1 dimmed. Window burnt tape pile kept.
DELETED: entire overlay drawMascotFace (silhouette, label
repaint, drawn eyes/brows/mouths/teeth/spirals/tongue,
flame tongues, char wash/cracks, smoke, mascot tape
strands/embers), baked mascot erased from boombox plate
(make_mixtape_face.py dark-seat fill, FaceData.h regen),
artwork/face.jpg, sprites.jpg, make_face_data.py,
mixtape-panel1..5-reference.jpg, mixtape-grid.png.
Verified: grep Source/artwork/tests for drawMascotFace/
silhouette/sprites/make_face_data/panel-reference/grid =
no references; art-match check now asserts old baked
mascot seat differs from design (meanAbsDiff 77.82).
Suite 1038 checks, 0 failures (flame checks consolidated
for panel aura: face1 397, face2 374, face3 1535,
face4/6 3309, face5 131 flame px; label diffs 47-62).
Proof video ~/workspace/mixtape-fix-proof.mp4 re-rendered
(DRIVE sweep through panels, WARMTH to -51.8 burnt hold,
final frame inspected = panel5); stills editor-mixtape-
face1..6 + mascot crops. NOT pushed/emailed - Gutta grades.
Honest flaws: bg removal is matting, not his original
alpha - glow aura edge/bottom floor-glow patch visible at
zoom on panels 3/4, dark seat fill behind mascot is a
flat dark panel (tweeter right edge eaten), mascot reads
small at 760 (body ~35px) though expression/crown/tape
legible; LUNA/auval unproven until ship round.

## 22. RADIO RESTORED BEHIND MASCOT (2026-12-11)
Gutta zoomed burnt mascot: "What the black behind it my
radio gone only thing should be there is the lined up
tape" - flat dark seat fill (§21) erased radio detail,
plus panel glow aura. Fix: seat fill deleted entirely.
Plate: tight polygon mask around ONLY baked mascot/flames/
fists/feet (tweeter, title frame, chips, speaker rim keep
original pixels), inside cloned flipped circuit texture
from radio's own right board - traces/pads/chips continue
behind his panel. Panels: glow alpha killed (silhouette
only), dull maroon/navy aura + floor shadow excluded,
small-hole fill only, background flood-keyed from edges
(no glow oval/ring/black box). Zoom-inspected all 5
states + burnt: radio circuit/tweeter/speaker visible
around character, only mascot + tape at feet over it.
Suite 1038 checks, 0 failures. Proof stills + contact
sheet crop-mixtape-all-faces-radio.png, video re-rendered
(face sequence). NOT pushed/emailed - Gutta grades.
Flaws: matte eats some leg/arm darkness (thin legs),
shell bottom partly transparent at zoom, panel5 smoke/
aura shapes remain his art; LUNA/auval unproven.

## 23. SIX FACES IN GUTTA ORDER, NO-BOX VERSION FIRST (2026-12-11)
Gutta made framed-box variants (mascot in inset TV window
top-left) then chose current version first: mascot standing
on radio, black box fully gone; BOXED DESIGN ON STANDBY
(not implemented in shipped face; variants in
~/workspace/user/files/image_74df4026_103_69ey.jpg etc).
Six faces exact order: 1 cool thumbs-up (panel1), 2 smirk
(panel2), 3 OH (Gutta-APPROVED art
artwork/mixtape-oh-approved.webp, both hands palms out,
mouth open O, wide eyes), 4 grin flames (panel3),
5 angry fire (panel4), 6 burnt spiral (panel5, WARMTH end
only). Knob/activity mapping remapped so burnt never
appears pre-fire and angry is state 5. Proof video sequence
verified 1-2-3-4-5-6, no repeats/out-of-order; contact
sheet crop-mixtape-all-faces-radio.png same order.
Suite 1039 checks (pre-OH-swap full) / render 311, 0 fail.
NOT pushed/emailed - Gutta grades. LUNA/auval unproven.

## 24. NO DANCING + WARMTH AUDIBLE FLOOR (2026-12-11 LUNA)
Gutta LUNA video: "plugin dancing" - mascot jumped size/
position between faces; middle knob (WARMTH) turned back,
sound cut out. Ingredients checked (blueprint §18 level-
matched/quick-fix): (1) panels were uniform-scale 0.48 but
his shell is drawn at different sizes/centres per panel
(OH 150x208, others ~160x226, centre x152-162) = dancing.
Fix: make_mascot_panels.py scales each panel by its
CASSETTE-SHELL bbox (flames/hands/crown/tape excluded) onto
ONE target body rect plate (224.6,167.7,76.8x108.5, centre
x263, feet anchor y276.2); mascotBodyRect identical all six,
gauntlet-checked. (2) cap was WARMTH+OUT, so WARMTH -60
capped output at -60 dB = silence by design. Fix: audible
floor - below WARMTH -14 makeup gain lifts the crushed
signal back to a -14 dB peak floor (capDb/warmthMakeupDb);
above -14 pepper behaviour untouched, burnt face/tape at
the end unchanged. Drums sweep settled (in peak -0.30 RMS
-15.77): WARMTH 0 peak-0.64/RMS-15.51, -4 -4.56/-16.39,
-11.1 -11.62/-19.53, -14 -14.56/-21.10 (quietest), -20
-14.55/-18.95, -28 -14.54/-17.39, -40 -14.54/-16.54,
-51.8 -14.65/-16.57, -60 -14.67/-16.77. Never dead; burnt
end RMS within 0.4 dB of factory. Suite 1066 checks, 0
failures. Proof: contact sheet with body outline
crop-mixtape-all-faces-radio.png, six-face overlay
crop-mixtape-faces-overlay-nodance.png, video
~/workspace/mixtape-fix-proof.mp4 sequence 1-2-3-4-5-6.
NOT pushed/emailed - Gutta grades. Flaws: crown/hand/flame
extents still vary (his art), burnt shoes sit slightly
lower/wider; WARMTH dip at -14 (RMS -21) before makeup
rises; LUNA/auval unproven until ship round.

## 25. IDLE COOL + OUT AUDIBLE FLOOR (2026-12-11 LUNA, old build)
Gutta rechecked OLD shipped build: mascot dancing even
without music playing; OUT knob all the way back cuts
sound out, middle knob too; not part of design. Pepper
standard: INPUT+THRESHOLD set right, OUT down = music
down smooth, back up loud, face does NOT change from OUT.
Root causes: editor drew max(knobFace, activityFace) and
processor idle also used knobFace, so knob position alone
cycled faces in silence; OUT range -26 dB (cap -30 at
factory) read as cut out.
Fix: signalPresent gate - idle silence (under -60 dBFS,
0.35 s) = face 1 COOL regardless of knobs, editor uses
processor face only + stopped-transport idle frames fall
cool, burnt tape window gated on signal too. OUT range
-12..+6 dB skew taper (3 o'clock still 0.0, top -7.3),
effectiveOutputDb clamp, combined peak floor -18 dB
(floorMakeupDb) so WARMTH-end + OUT-end together never
dead. Bench drums: OUT -12 peak-16.56/RMS-28.39, -6
-10.56/-22.39, 0 -4.56/-16.39, +6 -0.53/-11.14; worst
combo WARMTH-60/OUT-12 peak-18.67/RMS-20.77. Pepper OUT
sweep sine DRIVE+6/WARMTH-4: RMS -18.13 at -12 rising
smooth 2 dB/step to -1.72 at +6, face 4 unchanged whole
sweep. WARMTH sweep unchanged §24, never dead. Idle soak
10 s hot knobs silence face COOL throughout; programme
wakes to burnt 6, silence back to cool. Suite 1088 full
+ 360 render, 0 failures. Proof video starts 1 s idle
hot-knob silence COOL then six faces in order; idle still
editor-mixtape-idle-cool.png. NOT pushed/emailed.
Flaws: OUT all-back is quiet (-28 RMS drums) by design
floor, not loud; LUNA/auval unproven until ship round.

## 26. PLAY WELL WITH OTHERS + FINAL CLEAN (2026-12-11)
Gutta LUNA: MIXTAPE works alone (blueprint 19a numbers),
but his Chili Pepper glitched only while MIXTAPE was in
the session; removing MIXTAPE fixed the pepper. Golden
rule: play well with others, beast but tame, lonely at
the top is not done. Prime suspect (19b): editor timer
30 Hz unconditional full-face repaint even in silence,
starving shared GUI thread on his 2017 Air.
Fix: timer repaints only on change - silence + still
knobs = NO repaint, timer drops to 4 Hz poll; active =
cassette-window dirty rect only (live dot/curve/readouts,
dot quantized to whole px), mascot seat only when face
changes; ember flicker bucketed, burnt only. Paint is
clip-aware; face + 6 panels pre-scaled once per resize
(1:1 blit, no per-frame resampling); burnt tape strands
cached per plot rect (no per-paint vector rebuild).
All 19a behaviour exact (factory 0.0/-4.0/0.63/+0.0,
ladder, idle cool, burnt sound alive, OUT level only).
Gauntlet [26] repaint budget: idle 700 ms = 2 repaint
requests (first refresh) + 3 skipped frames vs ~21 full
repaints old; full paint 1.167 ms / 307040 px vs window-
dirty 0.353 ms / 30480 px (10% pixels, 3.3x cheaper);
idle knob move +1 repaint then +0 while still, face
stays COOL. Suite 1098 checks, 0 failures.
Cleanup at his order: old MIXTAPE/Heat Clip zips, proofs,
crops, superseded diagrams/test-results trashed
(recoverable); kept blueprint, working source, his panel
+ OH art, approved design, manual, diagram, final build.
LUNA + pepper coexistence verdict is his - not claimed.
