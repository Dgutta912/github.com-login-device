# GUTTA BAD TAKE RESCUE v1.0.33 — plain English

Chef, this is YOUR copy. No lock, no machine code, no unlock code.
Do not share. Cousin on hold until you say so.

One job: rescue a phone / closet / 1am vocal take before Da Kitchen
masters it. Works on a live vocal and whole MP3/WAV files.

## Use it
1. Put it before GUTTA FINAL BOSS aka DA KITCHEN.
2. Mash the lifesaver (LEARN), play the song, let it turtle-walk
   about 8 seconds, turtle pace. Red waiting, orange learning, green RESCUED done.
3. A = original. B = rescued, loudness-matched.
4. Lines: thin when nothing playing, build like DAW lines —
   piano subtle, hi-hat/beat hits move them.

## Two little buttons over the meter boxes
- BEAT (left, over IN): push lights red = MUTE BEAT, hear VOCALS only.
- VOCAL (right, over OUT): push lights red = MUTE VOCALS, hear BEAT only.
- Tap lit button again = full mix back. One side at a time.
- Separate boxes period: mute beat, knobs work vocals only and the
  DE-BOX knob reads MUD (mud out of vocals). Mute vocals, knobs work
  beat only, knob reads DE-BOX. Each side remembers its own numbers.
- Vocal air/static between words cut to silence, beat untouched.
- OFFLINE AI STEMS (new): mash LEARN and play the song through.
  While it plays, Rescue renders the split in the background like
  LUNA/BandLab — finished vocal + beat stems cached, then BEAT/VOCAL
  buttons just mute a finished stem. Bottom line tells the truth:
  STEMS RENDERING = keep playing, not clean yet; STEMS READY =
  replay and solo, clean offline stems; STEMS FAILED = model did
  not load, tell Muse. First play-through the buttons use the old
  realtime split until STEMS READY; replay and the stems are the
  clean offline ones. Seek/replay is position-keyed, stems stay
  lined up with the song. Under the hood: Drums /
  Bass / Other / Vocals boxes grouped vocal vs instrumental.
  Honest bench: beat-only intro bleed about -52 dB PULL UP /
  -44 dB Made For This on rendered stems, NOT silent, your LUNA
  ear judges. Solo before the stems cover the playhead is the
  rough realtime split and the face now says SOLO ROUGH - REPLAY
  FOR CLEAN STEMS. Replay = clean solid stems, vocal solo zoned
  up +2.5 dB with mud/kick bleed cut under the voice.
- INSERT LAW (v1.0.33): fresh insert is clean dry, no pop, no
  freeze, no delay shift on the track. Delay only starts once
  stems engage (LEARN done or BEAT/VOCAL), A/B and solo switches
  fade smooth, stop/start and reopened sessions fade in clean.
- IDLE LAW (v1.0.32): transport stopped = silence in, silence out,
  meters fall. No buzzing output sitting still, plays well in a
  chain with your other plugins. Render takes real time on an older
  Mac — let the song play, turtle pace. count only climbs and holds, never backwards; STEMS
  READY latches at 100 and holds, even while the beat keeps
  playing long. Replay for clean solo. Solo only sounds clean once STEMS READY / on replay —
  before that it is the old realtime split, still together.
- Stem model credit: SCNet (MIT licence), checkpoint via
  ZFTurbo/MSST, ONNX export via audiojs. Attribution kept here.
- Bounce/export always full mix with both boxes holding, never a solo.

## Knobs (0 top, -5 left, +5 right, all start at zero)
CLEAN noise down / DE-BOX box out (MUD on vocals) / CLEAR words
clear / LEVEL level steady. Double-click a knob back to 0.
KNOBS LOCK: combined knobs sit at the regular learned numbers and
stay there. Mute a side, set that box's knobs; unmute and knobs
return to the regular numbers, not the solo numbers. Each box
remembers its own set. Drag combined and regular + both boxes move
together, keeping what you did on each side. No switching/turning
on mute/unmute, no reset to zero.
Beat clean: combined playback is your original song plus only the
vocal fix (residual), beat untouched unless you move beat knobs.
No saturation on the beat.

## Install (Mac / LUNA)
Quit LUNA, unzip, RIGHT-CLICK Installer.pkg, choose Open, Install,
Mac password once. Restart LUNA, RESCAN ALL, search DGUTTA912.
No Terminal, no dragging files.

De-pop polish: smoothed mask, soft ceiling, no hard clipping, no idle buzz.
