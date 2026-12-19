# GUTTA MIXTAPE — manual

Version 1.0.5. Same boombox, same sound, same three knobs.
v1.0.5 is a window fix only: switching songs stops the hidden
editor's timer and repaints; fresh repaint when you come back.
New: the crowned cassette man is off the speaker. He stands
on the knob row, walks to whichever knob you drag, turns it
with you, and lights up while he works. His mood face shows
when the setting is not right. Sound/DSP untouched.

Ready-go, every song: the knob numbers live inside the tape
screen, top strip — DRIVE, WARMTH, OUT.

## The walking man

1. Drag **DRIVE**, **WARMTH**, or **OUT** — he walks over
   to that knob and turns it with you.
2. He and the knob light up in the mood colour while he works.
3. Cool face = right. Smirk / OH / grin / angry / burnt =
   not right, too hot. Back the knob down and he calms.
4. OUT never moves the face. He still walks to OUT and
   lights up; the face keeps showing DRIVE/WARMTH heat.

## The three knobs

- **DRIVE** — input gain, -24 to **+24 dB**. Pointer straight
  up reads **0.0 dB**. Turn right and it gets louder and
  dirtier — no hidden compensation cancelling you.
- **WARMTH** — the threshold itself, in dB. Opens at
  **-4.0 dB near 3 o'clock**, straight up reads **-11.1 dB**,
  and it goes all the way down past -51.8. Drag it back and
  he crushes harder and burns up at the end, but the sound
  never cuts out dead. The second number is the same
  threshold as a plain level: -4.0 dB / **0.63**, -11.1 / **0.28**.
- **OUT** — post gain, -12 to +6 dB. **3 o'clock reads
  +0.0 dB**, where it opens. Nothing passes 0 dBFS, sample
  or true peak.

Factory open is ready-go: DRIVE 0.0, WARMTH -4.0, OUT +0.0,
cool face.

## The six faces

1. **Cool, thumbs up** — right. Opens here.
2. **Smirk, heating up** — slightest push past straight up.
3. **OH, both hands up** — hold up.
4. **Grin in flames** — too far.
5. **Angry, full fire** — way too far.
6. **BURNT** — WARMTH dragged back to the end: spiral eyes,
   tape unraveled. Bring WARMTH back and he un-burns.

## Install

- **Mac:** unzip, right-click **GUTTA MIXTAPE Installer.pkg**
  > Open (or Privacy & Security > Open Anyway), password
  once, restart LUNA, RESCAN ALL, search **DGUTTA912**.
  AU + VST3. Older MIXTAPE copies are removed automatically.
- **Windows:** unzip, run **GUTTA-MIXTAPE-v1.0.5-Windows-Setup.exe**,
  restart your DAW, rescan. VST3. Older copies removed
  automatically.

No loose files, no folder dragging.
