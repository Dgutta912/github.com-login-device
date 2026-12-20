# GUTTA BAD TAKE RESCUE v1.0.50 — plain English

Chef, this is YOUR copy. No lock, no machine code, no unlock code.
Do not share. Cousin on hold until you say so.

One job: rescue a phone / closet / 1am vocal take before Da Kitchen
masters it. Works on a live vocal and whole MP3/WAV files.

## Use it
1. Put it before GUTTA FINAL BOSS aka DA KITCHEN.
2. Gain-stage first (Lesson #1): pull the dragged-in song down to
   about -12, not 0, then mash the lifesaver (LEARN), play the
   song, let it turtle-walk at least 25 seconds, turtle pace.
   Start it at the top or at the hard middle part, either way.
   LEARN is cleanup only. Stem separation runs on its OWN slow
   under-hood time (bottom line: SEPARATING % - OWN TIME) and
   keeps going after LEARN turns green — slow is working, same
   lesson as LUNA separating offline with Wi-Fi off. Red
   waiting, orange learning, green RESCUED done. Same song +
   same preset LEARNed again = exact same numbers, no volume cut.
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
- NOT in v1.0.39: selecting vocal words / cutting spaces out,
  and beat-side producer-tag removal. No timeline editor in
  this build; face stays frozen v1.0.11+BEAT/VOCAL. Solo vocal
  is the rendered stem as-is (no word-space cutting claimed).
- OFFLINE STEMS + SOLO WAITING (v1.0.35 decouple): mash LEARN and
  play the song through. Rescue renders clean vocal + beat stems
  in the background and caches them by song position. BEAT/VOCAL
  solo NEVER plays a rough realtime split anymore. If you solo
  before the clean stems cover where the playhead is, Rescue
  HOLDS the clean full mix and the bottom line says SOLO WAITING
  - CLEAN MIX HELD - KEEP PLAYING. Keep playing / replay from
  the top, and when the clean stems arrive they crossfade in
  smooth, no pop, no dreamy/swirl, no song change. SEPARATING
  % climbs slow on its own time, never jumps to 100 early;
  STEMS READY only when the tail truly finishes, then it holds.
  Replay and solo clean. Beat/vocal only, like always.
  STEMS FAILED = model did not load, tell Muse; solo then holds
  the clean mix, never garbage. MASH LEARN FIRST = solo pressed
  before LEARN, clean mix held. Seek/loop to a spot the stems
  have not covered yet = back to SOLO WAITING clean hold until
  they cover it. Honest bench on rendered stems: beat-only intro
  bleed about -52 dB PULL UP / -44 dB Made For This (prior
  bench, not re-measured in v1.0.39 harness), NOT silent,
  your LUNA ear judges. Vocal solo zoned up +2.5 dB with mud/kick
  bleed cut under the voice. Stem knobs answer quicker now.
- INSERT / CHAIN LAW (v1.0.35): zero latency always, insert
  mid-song fades in clean, no delay shift, no pop/change/cut to
  Precise Cut + Pressure Cooker + Final Boss in the chain.
  Stop/start and reopened sessions fade in clean, numbers hold.
- IDLE LAW: transport stopped = silence in, silence out, meters
  fall, no buzz sitting still. Render takes real time on an
  older Mac — let the song play, turtle pace. Count only climbs
  and holds; STEMS READY latches and holds.
- Stem model credit: SCNet (MIT licence), checkpoint via
  ZFTurbo/MSST, ONNX export via audiojs. Attribution kept here.
- Bounce/export always full mix with both boxes holding, never a solo.
- CLEAN STAYS CLEAN (v1.0.35): plain acapella / already-clean
  vocal stem through Rescue stays solid, no dreamy/swirl. LEARN
  hears clean and only polishes gentle; zero knobs on B is near
  untouched. Rough phone/closet takes still get full rescue.
- PRODUCER WORD + WHY (v1.0.39): after LEARN, the bottom line
  tells you plain what was wrong and the mic move for the next
  take (boxy room / hiss / harsh / quiet / dull / hot / clean),
  and the second bottom line says WHY: what was wrong and why
  each fix is there. CLEAN = noise/hiss down in the gaps so
  words are not buried (too much can eat soft word tails).
  DE-BOX (MUD on the vocal solo) = cuts the room pile-up around
  300Hz that hides words; turn it back DOWN toward 0 if the
  voice/beat goes thin, that brings body back. CLEAR = lifts
  around 6kHz + air so words sit front and cut through (too
  much turns harsh/sharp). LEVEL = lifts a quiet take and holds
  it steady, loudness-matched so B is better, not just louder.
  Mic lesson rides with it: boxy/harsh = back off, hissy/dull =
  closer / 6 inches on-axis, quiet or hot = record near -12 so
  LEARN has clean headroom. Bottom lines only, no quiz, no box
  popping up, face unchanged.
- ONLINE + OFFLINE, HONEST: the separation engine lives INSIDE
  the plugin. It works with Wi-Fi on and Wi-Fi off, same sound
  both ways. Nothing uploads, no audio leaves your Mac, there
  is no network code in it at all. Try it offline like LUNA.

## Knobs (0 top, -5 left, +5 right, all start at zero)
CLEAN noise down / DE-BOX box out (MUD on vocals) / CLEAR words
clear / LEVEL level steady. Double-click a knob back to 0.
KNOBS LOCK: combined knobs sit at the regular learned numbers and
stay there. Mute a side, set that box's knobs; unmute and knobs
return to the regular numbers, not the solo numbers. Each box
remembers its own set. Drag combined and regular + both boxes move
together, keeping what you did on each side. No switching/turning
on mute/unmute, no reset to zero.
Combined playback is always the clean rescued mix that works.
Mash a stem button ON, then OFF: you land back on that exact
clean mix, no dreamy residue, no tail. Stem-box knobs shape the
solo stem; regular knobs shape the combined mix.

## Install (Mac / LUNA)
Quit LUNA, unzip, RIGHT-CLICK Installer.pkg, choose Open, Install,
Mac password once. Restart LUNA, RESCAN ALL, search DGUTTA912.
No Terminal, no dragging files.

Bad Take Rescue was Muse's idea at Gutta's ask, built for Gutta.
De-pop polish: peaceful crossfades, soft ceiling, no hard clipping, no idle buzz.

## Sizing
Opens 840x521 so the DAW stays visible on a 1280x800 screen. Drag the corner down to 672x417 or up to 1050x651; the whole face scales together, nothing gets cut off.

## v1.0.39 fixes
- ZERO button (beside A/B): A/red/all knobs zero including both
  stem boxes, learned memory cleared, stays zero. LEARN after
  ZERO relearns fresh — B and new numbers only when LEARN
  finishes, never instant old numbers.
- LEARN start no longer freezes the DAW (background start).
- Already-clean songs read gentle +0.2/+0.4/+0.2, LEVEL 0.0,
  GUTTA CLEAN MIC at any staging (-12, -6, unity, hot).
- All knobs at zero = exact original sound, nothing touching it.
- CLEAN high-pass actually works as CLEAN rises; bypassed at 0.
- OUT meter label readable.

## v1.0.47 fixes
- Stems separate FASTER: both cores on the job, worker no longer
  throttled behind the DAW, leaner stem math. Bottom line shows
  SEPARATING % plus ~time LEFT, counted from the last piece's real
  time. Target: stems done by song end, not another full play.
- STEMS READY means ready: replay from the top and solo vocal,
  beat, or any sub right away — head and tail included, wherever
  the clip starts. Turning the track or chain up/down no longer
  tricks Rescue into thinking it is a new song.
- Knob law: CLEAN, DE-BOX and CLEAR can move a little to clean
  the stems, and your move STAYS when you take the vocal/beat
  selection off, replay, or reopen the session.
- LEVEL is locked once LEARN sets it. Already cleaned and
  leveled — no turning up/boost anymore, can't play with levels.
  LEARN numbers do not change.

## v1.0.46 fixes
- LEARN pops the second you push the lifesaver: LEARNING shows right
  away, progress holds at 0 until you press play. Nothing runs while
  stopped or on silence; stop mid-LEARN holds, play resumes same count.
- Stems % tells the truth now (no freeze at 72): it can move down as
  more song is captured, QUEUED/SLOW/HELD show plain on the bottom line.
  100% only when stems are really ready.

## v1.0.40 fixes
- Stem buttons LATCH: each stays lit until you click it again,
  many together. VOC lights green. BEAT lights red and lights
  the whole beat group at once (beat/drums/bass/other/guitar);
  click a sub-stem off to cut that instrument out.
- LEARN after STEMS READY relearns fresh (no dead LEARN).
- Stem rendering faster, counter is real percent of captured.

## Six-stem super mode (automatic)
LEARN separates six stems under the hood in the same pass:
VOC vocal, BEAT full beat, DRM drums, BAS bass, OTH other,
GTR guitar/piano class. Tap a pill top-right to solo that stem
(tap again = full mix). Solo holds the clean full mix until the
stems cover where you are playing (SOLO WAITING), then fades in.
Honest: drums/bass/other/vocal are model stems; GTR is a
guitar/piano CLASS split from OTHER by Rescue's own code, not a
separate model stem — strings/keys-type sounds land there, and
GTR + OTH always add back to the full OTHER. Stem model credit:
SCNet (MIT licence, weights author-confirmed MIT), checkpoint
via Music-Source-Separation-Training, ONNX export by audiojs.
Trained on MUSDB18-HQ (educational use) — sale gate stays open
until that is settled or the model is swapped.


## Plugin windows in LUNA (host-controlled)

LUNA owns every floating plugin window — no plugin can close or hide
its own host window, and these plugins do not fake it. Before switching
songs press **Shift+W** to hide all floating windows (Shift+W again
brings them back; opening a new plugin window brings hidden ones back
too), or press **Command+W** repeatedly to close the topmost floating
window. **Command+Shift+W** closes the session. A yellow outline on an
insert plate means LUNA still has that plugin window open.

## v1.0.48 — SMART P0 connected body
- LEARN capture only while the transport plays and advances (offline bounce allowed). Seek/loop/song-switch mid-LEARN restarts capture clean. Stopped + audio = progress stays 0.
- One canonical 25 signal-second song read, shared hand-to-hand in the rescue group with fingerprint + confidence. Rescue never writes genre. ZERO/preset/new LEARN retracts its group so brothers go solo.
- Same song start or middle holds the same exact numbers. Stems: faster separation work, same stems, no extra threads.

## v1.0.50 — stems lock in first play, % tells the truth
- Mash LEARN (stopped or playing), press play ONCE: stems start
  building from the top of that first play. No third start, no
  click-back needed. The first piece lands early, then the rest
  follows on its own slow time.
- SEPARATING % and the seconds LEFT count the same song span, so
  they agree. Seconds tick down every second, never freeze. At
  song end it reaches 100% / STEMS READY and holds there — stop,
  replay, solo right away, head and tail included.
- Stems LOCK IN: stop / restart / seek inside the song and the
  vocal/beat solo stays put, no pop in/out, no dip. A new song
  clears the old stems clean (full mix held until its own stems
  cover you, SOLO WAITING as before).
- Same song, start or middle, holds: a quiet intro and the full
  body of one song can measure like two different songs. LEARN
  again further into the same song recognises the same session
  and holds the exact same numbers. A different song still
  relearns fresh. ZERO/preset clears the session memory.
- Smaller box: the stem engine + model now install ONCE, shared,
  instead of copied inside both AU and VST3 — same sound, the
  installer just is not too big to virus-scan anymore. The
  installer wipes every old Rescue copy (AU + VST3) first, so no
  duplicate version is left to skew LEARN.

## LUNA showing / testing (read this)
1. **ARM OFF while testing:** LUNA hides/disables third-party AU/VST3
   plugins on ARM (Accelerated Realtime Monitoring) tracks. Turn ARM
   OFF in the top toolbar, or the plugin looks missing/dead.
2. After installing, quit + reopen LUNA. The installer already cleared
   LUNA's scan cache (AUPlug-Ins.json / Plug-Ins.vst3.json), the macOS
   AU cache, and quarantine — no Terminal needed.
3. Still not showing? LUNA Plug-In Manager: enable VST3 if you want
   that format, hit **New Plug-Ins / Rescan** next to this plugin,
   search **DGUTTA912**. Mono and stereo tracks both supported.
