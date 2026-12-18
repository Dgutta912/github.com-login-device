# GUTTA SLICER v1.0.1 — plain-English manual

Chop the exact word. Slicer reads your vocal or your beat, you
click/drag the exact word on the waveform, and it chops,
double-chops, or flips that word backwards — on the beat.

## Install
- Mac: double-click **GUTTA SLICER Installer.pkg**. If macOS
  blocks it: right-click the installer, choose Open, then
  Privacy & Security > Open Anyway. Type your password once.
  Restart LUNA, RESCAN ALL, search **DGUTTA912**.
  Old Slicer copies are removed for you first.
- Windows: run **GUTTA-SLICER-Windows-Setup.exe**, then rescan
  plugins in your DAW and search **DGUTTA912**.

## The fast way (class is in session)
1. It opens at **zero, A dry, LEARN red**. That is on purpose.
2. Pick a preset up top — 10 VOCAL, 10 BEAT. The Producer tells
   you why. Knobs wait at zero.
3. Play the song and hit **LEARN**. Let it clock a full
   **25 seconds**, turtle pace. LEARN sets the knobs from YOUR
   song and flips you to B. It never touches REVERSE, OUTPUT,
   or TEXT SIZE.
4. **Click/drag the exact word** on the waveform, then let go.
   **WORD LOCKED** + milliseconds shows. Red block and waveform
   stay put while the song moves. LENGTH/LEARN cannot recut it.
5. Push **CHOP**. Just that locked word repeats, once per repeat,
   with a clean gap after it — no wrap, no keep-going.

## The buttons
- **CHOP** — repeats the frozen word. RATE = chop speed
  (1/32–1/2), REPEATS = how many (1–16), MIX = how much,
  LENGTH = word size (25–1000ms), DECAY = fade out,
  OUTPUT = your trim. Double-tap a knob to take it over.
- **DOUBLE CHOP** — one push, repeats x2 (cap 16). Your REPEATS
  knob does not move. Instant build.
- **REVERSE** — gold = ON. The frozen word plays **backwards**
  on every CHOP, DOUBLE CHOP, and AUTO repeat. New hook from
  the same take, no re-record. A is always the dry original,
  never reversed. It stays on until you turn it off, and it
  saves with your session.
- **SOLO CHOP** — hear the chop alone, full mix.
- **AUTO** — OFF / every 1 bar / every 2 bars, on tempo.
  Stop the song and AUTO, chop, reverb, and watery tails stop
  immediately. No tap-tap over silence.
- **FREEZE WORD / WORD LOCKED** — lock waveform + exact word.
  Push again to unlock and pick a new word.
- **A / B** — A = dry original exact, B = chopped, loudness-matched
  to A so you compare the chop, not a volume jump.
- **ZERO** — back to A dry, LEARN red, every knob zero, word
  cleared. It stays zero. LEARN after ZERO is fresh — no old
  numbers jump back. Your preset/mode/text size stay picked.
- **Knob lock** — after LEARN the learned knobs hold their spots
  (dragging snaps back). **Double-tap a knob** to take it over;
  then it sticks where you put it. OUTPUT is always yours.
- **ADD: ...** — Smart Ear suggests a trick and tells you why
  right in the Producer box. One push adds it AND plays proof
  on your locked word right then (reverse, double, reverb,
  watery). No locked word = it tells you to lock one, no fake
  proof. **OPEN** shows numbered why + all three ADD whys.
- **REVERB** — auto reverb trick: it picks the room size for
  your chop speed (SLAP ROOM / TAIL THROW / BIG KITCHEN).
- **WATERY** — the word swims and rises each repeat. Works on
  vocals and beats. Push again to turn it off.
- **UNDO** — brings the prior chop back exactly: word, settings,
  reverse, all of it. One chop only? UNDO clears back to
  zero/A/red. A good chop is never lost.
- **SNAP ON/OFF** — beat-grid snap. Drag the word and its start
  and length land on the exact tempo grid (your RATE division).
  The grid lines on the waveform show where it will land.
  OFF = free drag, exact samples.
- **TEXT- / TEXT+** — word size for the writing on the face.
  Dragging the plugin corners bigger also grows the words
  (672x420 up to 1050x656).

## Smart Ear modes (top row, next to presets)
- **SMART EAR: FREESTYLE** — you drive manual. Status line
  shows your locked word; ADD plays proof on it.
- **SMART EAR: SONG** — play the song. Status counts seconds
  heard + hits/sec live; suggestions come from that count.
- **SMART EAR: WORDS** — lock one exact word. Status reads
  that word only (milliseconds, bright/mid/dark, peak).
The Producer always tells you why each mode and each
suggestion. Mode saves with your session.

## Under the hood (the honest part)
- Gain-stage to about **-12 first**, always, so the chop has
  headroom and never clips. Soft ceiling at -1.
- Every repeat has anti-click fades on both ends.
- The numbered why at the bottom always says what each move
  does and why. After LEARN there is a short quiz — the RATE
  answer hides until you pick, then it pops back with the lesson.

Mac AU + VST3, Windows VST3. Owner copy, no lock.
