# GUTTA SLICER v1.0.13 — Manual

**Pick a word. Push a preset. It fires on that word every play.**

Silver face: mark the word on the waveform, push CHOP, DOUBLE CHOP or REVERSE, then set the chop with the knobs.

1. **PICK WORD** — click a caption word box, it turns **yellow**
2. **PUSH PRESET** — click a preset, it pops into the box and **locks** (REV / RR↑ / CHOP / UNDR / SCRW / SPIN)
3. **DOUBLE-CLICK** the box to **unlock**

Formats: **AU** and **VST3**, Mac (Apple Silicon + Intel, macOS 11 or newer) and Windows.
Works in any DAW that takes AU or VST3.

---

## Install

### Mac
1. Open **GUTTA SLICER Installer.pkg** (right-click → Open the first time if macOS asks,
   then **System Settings → Privacy & Security → Open Anyway** if it still blocks it).
2. Enter your password once and let it finish. The installer removes every older
   GUTTA SLICER by itself — you never drag files or delete anything by hand.
3. Restart your DAW, rescan plugins, and search **DGUTTA912** or **GUTTA SLICER**.

### Windows
1. Run **GUTTA-SLICER-v1.0.13-Windows-Setup.exe** and click through. It removes the older
   GUTTA SLICER VST3 by itself before installing the new one.
2. Restart your DAW, rescan plugins, and search **DGUTTA912** or **GUTTA SLICER**.

One installer box, every time. Never loose plugin files, never folder dragging.

v1.0.13 is the **real-words** update, same approved face. The boxes
now read the **actual words being sung** — any language, as sung,
never translated — read on your own computer by a built-in word
reader (Whisper base, multilingual). Nothing is uploaded, ever.
The installer puts the word model in **once** (about 57 MB, shared
by the AU and VST3), so this installer is bigger than the old ones:
that is the reader, not bloat. Your locked words stay locked
through stop, restart, relearn and reopening the session — the
real words stay in the boxes. Stopping never mutes your track.
Honest limits: rap over a loud beat will mishear some words (the
producer line never pretends otherwise), word timing is caption
grade (about a tenth or two of a second), and reading runs in the
background behind the song — on an older Mac the fan will work
while it reads, and words land a little behind the playhead.
If the word model ever goes missing, the producer box says so
plainly and the boxes fall back to WORD 01, WORD 02… timing —
reinstall v1.0.13 to get real words back. Never fake lyrics.

---

## Use it

### 1. LEARN the song (or just play)
Press **LEARN**, then play the song from the top. LEARN reads slow
(~40 s): BPM + locked key land. The word reader keeps going past
LEARN — it reads the whole song in the background, window by
window, so vocals that start late still get read. The producer
box shows **Reading words… N%** while it works; real words land
in the boxes as it goes and follow the song. Or skip LEARN: press
play and the words still read themselves — you drive either way.
First play through a song is the reading pass; after that the
words are there, and they stay when you save and reopen.

### 2. PICK WORD = YELLOW
Click a caption word box. It turns yellow — picked, nothing locked
yet. Drag across boxes to mark a longer piece by hand.

### 3. PUSH PRESET
With a word marked, push one of the five big buttons:

- **REVERSE RISER** — the word swells up backwards into itself. The famous
  build-up, right at the top of the song or before any line.
- **CHOP** — cuts the word into pieces on the beat.
- **DOUBLE** — the word hits twice.
- **REVERSE** — the word plays backwards.
- **WATERY** — the word goes underwater, only that word, not the whole song.

The buttons light up while you push them — they don't stay stuck on.
The move locks into the word box instead. Every time you press play, that
exact word does that exact move, no button pushing. Restart the song:
it fires again, same spot.

Want more? Push **?** and the preset box opens: **24 presets, 12 VOCAL
and 12 BEAT**, including **SCREW** (screwed down deep) and **SPIN**
(spinback). Click one and it pops into your yellow box and locks.
**Double-click** a locked box to unlock it — the word stays picked.

### Producer box
The **PRODUCER** box watches your song and suggests a move, with the why
right under it. Like the idea? Push **USE IT**. Don't like it? Ignore it
and push your own — you drive.

### A / B, ZERO, UNDO
- **A** is your song untouched. **B** is your song with the moves. A
  fresh insert opens on **A** lit gold, B dark, nothing firing. Locking
  a move or preset lights **B** gold; flip back to A any time to hear the
  difference fair and square.
- **ZERO** wipes every move, the captured song and the BPM back to
  clean, back on **A**, and relearns from the start. No old numbers
  sneak back in.
- **UNDO** takes back the last chop/move you made. One push, one step back.

The bottom line always tells you the truth: which word is selected, what
mode you're in, and the **OUT** level meter.

---

## Silver-face controls

Fresh insert opens at the pictured numbers: **RATE 1/8, REPEATS 4,
MIX 65%, LENGTH 250ms, DECAY 85%, OUTPUT +0.0**. Drag a knob up/down
(Shift = fine, mouse wheel works), double-tap a knob to put its
pictured number back.

- **RATE** — chop slice speed: 1/32, 1/16, 1/8, 1/4, 1/2, 1/1.
- **REPEATS** — how many hits, 1 to 16.
- **MIX** — how much chop vs song under the word. 0% = song only,
  100% = chop only, 65% = both sitting together.
- **LENGTH** — word size the move works on, 50 to 1000ms. Clicking
  the waveform marks one LENGTH-sized word; dragging stretches it.
- **DECAY** — how fast repeats fade out.
- **OUTPUT** — final trim, -12 to +12 dB. +0.0 is untouched.
- **Preset box (AUTO - VOCAL)** — click to cycle presets, each click
  locks it into your marked word (Shift-click goes backwards).
  Closed it cycles the 12 VOCAL presets; push **OPEN** for all 24
  including BEAT, plus the Class Is In Session steps.
- **FREEZE** — loops your marked chop until you push it again.
- **SOLO CHOP** — hear the chop alone, song silent under the word.
- **AUTO** — on: every word you mark locks the Smart Ear pick by
  itself. Off: you push every move.
- **A** = song untouched. **B** = chopped. **LEARN** reads the song.
  Double-click the waveform to unlock the marked word.

The face is Gutta's exact art, so the printed numbers on the picture
stay the pictured defaults even after you turn a knob — trust your
ears and the sound changing, the knobs are real.

## Quick fixes

- **Plugin not showing in the DAW:** restart the DAW and rescan all plugins.
  Search **DGUTTA912**. On Mac, make sure you opened the .pkg with
  right-click → Open and approved it in Privacy & Security.
- **Word not firing:** check the word box says **LOCKED — FIRES EVERY PLAY**
  and that **B** is lit gold, not A.
- **Strip empty / no words to cut:** press **LEARN**, go to the top of
  the song, and play the whole song once. The waveform paints in as it
  plays; then drag across a word.
- **Wrong word marked:** click the right box in YOUR WORDS, or drag on the
  strip again. **UNDO** steps back if a move landed wrong.
- **Starting over:** push **ZERO**, press **LEARN**, play the song once.

---

## The idea

Other stutter plugins make you fight knobs and timelines. GUTTA SLICER is
the simple one: mark the word, push the move, it does it — every play,
locked in that spot. Smart ears suggest, you choose.

Word reading by whisper.cpp + ggml + OpenAI Whisper base model
weights, all MIT-licensed — full notice in THIRD-PARTY-LICENSES.md,
installed next to this manual. 100% offline: no audio leaves
your computer.

**GUTTA SLICER v1.0.13 — DGUTTA912**
