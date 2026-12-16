# GUTTA MIXTAPE — manual

Version 1.0.2. Same boombox, same sound as 1.0.1 — this
update only fixes two chain bugs: stopping/starting the
song no longer punches a tiny silence hole, and a big
buffer/block from the DAW can no longer crash it.
Inserting it mid-song fades in clean, no hole, no pop.
The mixtape boombox, same red and black, on
an all-black background with red screws. Black and red music
notes dance and blink with the beat in the black band inside
the handle, and the lights flash each face's own mood —
cool stays calm and on-time, hotter faces flash faster. His
face changes like always; the face itself never blinks.
Three knobs, one cassette window, nothing else. No bypass
button, no presets. (Your DAW's own bypass still works.)

Ready-go, every song: the knob numbers
live inside the tape screen, top strip — DRIVE, WARMTH, OUT.

## The three knobs

- **DRIVE** — input gain, -24 to **+24 dB**
  Pointer straight up reads
  **0.0 dB**. Turn right and it gets louder and dirtier —
  no hidden compensation cancelling you. His face squinches
  at the slightest touch past straight up.
- **WARMTH** — the threshold itself, in dB. Opens at **-4.0 dB near 3 o'clock**,
  straight up reads **-11.1 dB**, and it goes all the way
  down past -51.8. Drag it back and he crushes harder and
  burns up at the end, but the sound never cuts out dead:
  below -14 makeup lifts the crushed signal back to an
  audible floor. The second number is the same threshold
  as a plain level: -4.0 dB / **0.63**, -11.1 / **0.28**.
  Turn it BACKWARD (left, more negative): threshold drops,
  curve bends hard, face makes faces — way down he goes
  spiral-eyed. Forward (right, toward 0): ceiling rises,
  clean shave, face fine.
- **OUT** — post gain, -12 to +6 dB.
  All the way back is quiet, never silent: no knob on
  MIXTAPE cuts the sound out. No music playing, the
  mascot sits cool no matter where the knobs are.
  3 o'clock reads **+0.0 dB**, where it opens. OUT never
  moves the face. Nothing passes 0 dBFS, sample or true peak.

Factory open is ready-go: DRIVE 0.0, WARMTH -4.0,
OUT +0.0, cool face. Peaks shave to the -4 threshold;
loudness stays about where it was on a hot track.

## The cassette window

The orange curve is the real transfer. The dashed line
across is your WARMTH threshold; the standing dashed line
is where the driven signal reaches it. The bright dot is
your signal right now, riding the curve. SAT and BIAS are
printed on the tape. Your three knob numbers sit in the
strip at the top of the screen.

## The cassette mascot — your six faces

The mascot is your own panel art, top-left. He answers the
DRIVE and WARMTH knobs the instant you touch them, and the
real distortion too:

1. **Cool, thumbs up** — right. Opens here.
2. **Smirk, heating up** — slightest push past straight up.
3. **OH, both hands up** — hold up.
4. **Grin in flames** — too far.
5. **Angry, full fire** — way too far.
6. **BURNT** — WARMTH (2nd knob) dragged back to the end:
   charred black, crown still gold, spiral eyes, tongue out,
   smoke curling, tape unraveled at his feet and spilling
   burnt inside the tape window. That's the burnt-up
   end. Bring WARMTH back and he un-burns.

Back the knobs down and he calms back through the faces.

## The move

On the drum bus or master before your final limiter:
DRIVE up until peaks sit at the threshold and density
rises — bench drums: +6 DRIVE took RMS up about +3 dB
with peaks held at -4. More DRIVE is saturation on
purpose; the face tells you when it's too much. Want the
ceiling higher? WARMTH forward toward 0, then OUT to taste.

## Install note (Mac)

Drag the **GUTTA MIXTAPE.component file itself** (not the
AU folder around it) into /Library/Audio/Plug-Ins/Components,
and GUTTA MIXTAPE.vst3 into /Library/Audio/Plug-Ins/VST3.
In LUNA the AU lists under manufacturer **DGUTTA912**.
