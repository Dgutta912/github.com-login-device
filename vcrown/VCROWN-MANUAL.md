# GUTTA V-CROWN — Vocal Processor · Plain-English Manual (prototype draft)

V-Crown is a whole vocal chain in one plugin. You can turn knobs like
normal, press the crown and let it set itself up, or type orders in the
bar — "brighter", "more tune", "clean it up" — and it moves the knobs
and tells you exactly what it changed.

Put it on your lead vocal track. One V-Crown, first in the chain.

## The fastest way to use it (quick fix)
1. Put V-Crown on the vocal.
2. Press the **crown** (top right) while you sing or rap for 3 seconds.
   It listens, sets the whole chain for your voice, and the crown turns
   red and black when it's ready: **LEARNED**.
3. If it suggests a key (readback: **KEY A MINOR**), you can type
   `use that key` to lock tuning to that key — or ignore it. It never
   locks a key on you by itself. Out of the box it tunes chromatic,
   which works with no music knowledge at all.

## Telling the chain what to do
Type in the bar and press Enter. It understands a set list of orders
(below) — it is a phrase book, not AI, and it will honestly say
"don't know '...'" instead of guessing. Every order reads back
short: what moved, and the number it landed on. You can stack orders:
`brighter and more tune`. Add "a little" or "way" to change how big the
move is: `a little brighter`, `way more reverb`. Numbers work too:
`tune 80`, `reverb 30`.

**Starting points:** `start clean` · `trap vocal` · `smooth vocal` ·
`big stage` · `bedroom` · `set me up` (same as pressing the crown)

**Tune:** `more tune` · `less tune` · `hard tune` (robot) ·
`natural tune` · `tune off` / `tune on` · `key of a minor` ·
`chromatic` / `major` / `minor` · `use that key`

**Cleanup:** `clean it up` · `less noise` · `more gate` · `less gate` ·
`tame the s` · `less boxy` · `cut the rumble`

**Tone:** `brighter` · `darker` · `more bass` · `thinner` ·
`more body` · `more grit` · `cleaner tone` · `more air` · `less air`

**Dynamics:** `more comp` · `less comp` · `even it out` ·
`more punch` · `softer`

**Space:** `more reverb` · `less reverb` · `more echo` · `less echo` ·
`wider` · `narrower` · `drier` · `wetter`

**Level & history:** `louder` · `quieter` · `undo` · `redo` ·
`compare` · `bypass`

## The five pages
- **TUNE** — autotune. AMOUNT is how hard it pulls you to the note,
  RETUNE is how fast (fast = robot steps, slow = natural glide),
  HUMANIZE leaves small misses alone so it doesn't sound embalmed.
  The screen shows your pitch: amber line is where you sang, red line
  is where it put you. If there's no line, it didn't hear a note — it
  never draws a pitch it didn't measure. KEY/SCALE buttons cycle.
- **CLEANUP** — RUMBLE kills room boom, GATE quiets the room between
  lines, DE-ESS smooths harsh S sounds, DE-BOX takes the cardboard out.
- **TONE** — LOW / MID / HIGH EQ with the curve drawn live, GRIT adds
  bite without just getting louder, AIR opens the top.
- **DYNAMICS** — COMP squeezes, RIDE evens your level out word to
  word, PUNCH makes hits hit harder.
- **SPACE** — REVERB and DELAY (dotted-1/8, follows your song tempo),
  WIDTH spreads the echoes only — your dry voice stays dead centre.

Every page has an ON/OFF. Turning a page off never kills the others.

## COMPARE, UNDO, MANUAL
- **COMPARE** flips between two full sounds, A and B. Dial one in,
  flip, dial the other, flip back and forth to pick the winner.
- **UNDO / REDO** walk back every change — typed orders, crown LEARN,
  and knob grabs all count.
- **MANUAL** turns the command bar off. Knobs only until you press it
  again.

## Honest limits (read this part)
- **Latency:** V-Crown delays your vocal by **1,152 samples — 24 ms at
  48 kHz** — because tuning needs to hear the note before it can fix
  it. Your DAW lines everything back up automatically when mixing.
  If you record while monitoring through it and it feels late, record
  dry and turn V-Crown on after.
- **Tune is monophonic.** It fixes one lead voice. Stacked doubles and
  ad-libs on the same track will confuse it — put it on the lead.
  Correction tops out at ±6 semitones; past that it stops pulling
  rather than turning you into a chipmunk. Formants move with pitch,
  so big corrections change your voice's character — that's the
  hard-tune sound, use AMOUNT to taste.
- **Ceiling:** the output never goes past −1 dB. Ever. Turn OUTPUT up
  and it gets louder against that ceiling, it does not clip past it.
- **It opens level-matched.** Putting V-Crown on a track at its
  opening settings should not jump your volume. If it does on your
  song, that's a bug — tell us the song and the settings.
- Cleanup is a gate and filters, not magic noise removal. A loud room
  is still a loud room.
- This is a **prototype build**, not notarized by Apple yet — install
  needs the one-time quarantine-clear step in the delivery email.
