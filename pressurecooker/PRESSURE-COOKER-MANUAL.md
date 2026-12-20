# GUTTA DA PRESSURE COOKER v1.0.17 — plain English

Chef, your copy. No lock. Do not share.

The compression teacher. Stop all the guessing — every move is a lesson.
Class Is In Session.

Install: quit LUNA, right-click the .pkg, Open, password once, restart LUNA,
RESCAN ALL, search DGUTTA912.

GAIN STAGE first, top lesson: peak sits about -12 before any squeeze,
auto under the hood. Fresh insert zero/A/red. Picking any preset waits
zero/A/red - only LEARN sets the knobs. LEARN again on the same song +
preset holds the exact same numbers, no volume cut.
Use: put it on a vocal, a beat, bass, or the whole mix. Hit LEARN and play
at least 25 seconds of signal, turtle pace - start it at the start or in the
middle on the hard part, it never learns on half a song - slow cook,
gentle squeeze, no pumping, no pops. The knob numbers count gradual to the lesson, never
snap. It reads the pressure, sets all 8 knobs itself, and holds.
A = original. B = cooked. After LEARN click LEVELS for the compression
quiz: press A or B, wrong stays red then OPEN checks, right turns green.

The 8 moves, in order:
INPUT trim in first · THRESHOLD where it grabs · RATIO how hard it squeezes ·
ATTACK catch speed (lets the punch through) · RELEASE let go (in time with
the song, no pumping) · KNEE soft = smooth, hard = obvious ·
MAKEUP bring it back · MIX dry + cooked (parallel squeeze) ·
TASTE seasoning (warm saturation) — starts at zero, LEARN never touches
it, that one is your hand only, like Da Kitchen.
LEARN always lands MIX 100 and RELEASE no slower than 220ms, so it
lets go in time between words and hits. Turning either by hand
(double-tap first) is still yours.

Simple compressor, knobs exact: the gain stage is put back exact at the
output, so B sits at A level minus the squeeze plus MAKEUP, steady from
the first second — no quiet start, no swell. GAIN MATCH (above the
pressure gauge) is OFF unless your hand clicks it on; then it rides B
close to A's loudness so your ear judges the squeeze, not the volume.
Louder ain't better. Ceiling -1 safety only.
Click the pressure gauge to hear ONLY what's being squeezed. Click again
to go back. SIMMER → SQUEEZE → COOK → SERVE. About 2–4 dB of squeeze
(GR) is cooking. Way more and it calls OVERCOOKED.

The PRODUCER IN THE ROOM box stays covered. After LEARN, tap OPEN and he
tells you every move he made plus all the compression rules. Cover him
back up anytime.

Clicking a knob never jumps it. Drag any knob after LEARN and your
spot holds — no roll-back. Double-tap takes control without moving it.
LEARN again resets it.
ZERO button: A original, LEARN red, every knob zero including TASTE,
learned memory cleared. It stays zero till you LEARN fresh.

Presets: AUTO (smart ears hear VOCAL / BEAT / BASS / MIX BUS), or pick
one yourself. Sidechain: route another track to the SIDECHAIN input and
the squeeze follows that track instead — nothing hooked up, it listens
to itself. Ceiling locked at -1, it never busts.

Not passed till your LUNA ear calls it.

Great Vibes script lettering (c) The Great Vibes Pro Project Authors, SIL OFL 1.1.

## v1.0.5 - WHY, SOLO, quiz fade
WHY: after LEARN, tap OPEN and the Producer page tells you why every
move was made, tied to your numbers - gain stage why, INPUT why it
stays zero, THRESHOLD where it grabs and why that line, RATIO how hard
and why, ATTACK/RELEASE/KNEE/MAKEUP/MIX why, each with its range.
Every knob shows value + unit (dB, ms, :1, %, /10) and its range at
both ends of the slider. No EQ in this plugin, so numbers + ranges
live on the compression moves instead.
SOLO: click SOLO under any knob to hear that move alone, click it
again for the full cook. INPUT/MAKEUP/TASTE solo is that stage only.
THRESHOLD/RATIO/ATTACK/RELEASE/KNEE solo uses a fixed reference
squeeze and only that knob moves, so you hear exactly what it does
(threshold = where it grabs, ratio = how hard). MIX solo is the
dry + cooked blend. Switching solo crossfades, no pop. Gain-match
rides out while soloing so level moves stay honest to your ear.
QUIZ: no answers on the front page. Whatever the question asks about
fades off the face while you answer - you can't read it off the knob.
Right or wrong it pops back up, then OPEN shows the answer + why.

## Sizing
Opens 840x525 so the DAW stays visible on a 1280x800 screen. Drag the corner down to 672x420 or up to 1050x656; the whole face scales together, nothing gets cut off.

## v1.0.7 - hot full-mix law, ZERO, knob hold, red line repeat
A hot finished song (like Smoke That) now reads MIX BUS, never BASS:
gentle glue only — threshold 7 dB under the staged peak, ratio 2,
attack 45, release 200, knee 18, small makeup, MIX 100. Bass-only
still reads BASS. Ears hear both channels now.
ZERO button added (see above). Dragging a knob after LEARN holds your
spot, no roll-back. The red line ticks around the pressure gauge
while LEARN cooks, every time. After, the red mark stays where it
landed - only the hand goes back down, the red never disappears
(ZERO or a fresh LEARN clears it). Even mad squeeze (threshold all
the way down, ratio all the way up) stays audible, never cuts out.
Old saved LEARN numbers from before v1.0.7 are dropped — LEARN fresh.


## v1.0.14 LEARN timer + handshake session
LEARN slow-cooks at least 25 seconds of signal of signal (was 25), teacher and
progress scaled to match, no-signal wait scaled to 120 seconds. The
bundle hand-to-hand read now stays good for a 6-hour session (was
10 minutes), fingerprint guard unchanged — reaching Pressure late in
the chain still lands the same numbers. Same face.

## v1.0.13 window fix
When LUNA hides this plugin window, its timer stops and any open preset menu closes; showing it again restarts clean. Same face, same sound, same LEARN numbers.

## Plugin windows in LUNA (host-controlled)

LUNA owns every floating plugin window — no plugin can close or hide
its own host window, and these plugins do not fake it. Before switching
songs press **Shift+W** to hide all floating windows (Shift+W again
brings them back; opening a new plugin window brings hidden ones back
too), or press **Command+W** repeatedly to close the topmost floating
window. **Command+Shift+W** closes the session. A yellow outline on an
insert plate means LUNA still has that plugin window open.

## v1.0.15 — SMART P0 connected body
- LEARN is the canonical 25 signal-second read: solo dynamics = chain dynamics exact (Makeup holds solo too), start or middle of the same song. Quiet vocal LEARN finishes on the relative programme gate.
- Capture only while transport plays and advances (offline bounce allowed); seek/loop/song-switch mid-LEARN restarts clean; stopped = progress 0.
- ZERO/preset/new LEARN retracts the pressure group. Wrong-song handshake is rejected by fingerprint.

## v1.0.16 — same song, start or middle, holds
- A quiet intro (beat) and the full body (mix bus) of one song can
  measure like two different songs. LEARN again further into the
  same song now recognises the same session (playhead moved
  forward + same tempo family) and holds the exact same numbers.
  A different song still relearns fresh. ZERO/preset clears the
  session memory.

## v1.0.17 — simple compressor (100 NICCO fault)
Numbers hit supposed exact but B sat quiet and swelled: the gain stage
was only put back by a slow servo capped by makeup. Now the stage is
restored exact, servo off by default and reset every LEARN, stage reads
the signal actually heard (Rescue-processed in chain = raw solo squeeze),
no hidden squeeze cap or preset saturation. LEARN numbers unchanged.
