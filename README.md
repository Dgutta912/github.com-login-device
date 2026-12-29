// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
# GUTTA SLICER FRESH - local only, NOT PASSED

Built 2026-12-28 from ONLY the two things Gutta sent:
1. C++ reference card: APVTS parameters (sliceLen/cutoff/mix/freeze),
   live FIR + slice ring buffer preallocated in prepareToPlay, zero
   allocations in processBlock, Slider/Button attachments, display
   overlay click-through toBack, controls toFront, FlexBox resized.
2. Technical requirements picture (33052_6_54d3.jpg), transcribed below.

Old Slicer set aside backed up, NOT deleted:
OLD-SLICER-BACKUP-v1020-20261228.tar.gz (face/blueprint/code inside).
Old tree also still at ../gutta-slicer-simple until Gutta says erase.
No press, no send, no charge.

## CC captions - added 2026-12-28 on his order
"CC supposed to be in the code." Embedded whisper.cpp + base.en-q5_1
model (models/, copied into VST3 Resources on Mac build) reads the
vocal centre first go on play: capture starts at first audible
sample, first chunk read at 4s, then 8s chunks, words roll through
the black box in one continuous ribbon (whole words only, current
word white, marked word red text, empty = empty black, no status text inside). LEARN button
optional (arms a fresh read); no typing ever. No light drawn on it.
Seek/loop clears words and re-reads from the landing playhead.
Slice/FIR path is vocal centre (mid) only; stereo side (beat) dry
sample-exact. Mono-centre beat content shares the centre and can be
effected -- honest limit. Caption speed/accuracy on his 2017 Air
unproven; rap over beat can mis-hear. Never fake words.

## His exact face back + ALL pictured buttons - 2026-12-28
Face 33044_1_zss6.jpg embedded byte-identical (sha256 722c4e31...),
full-frame, nothing cropped/repainted/drawn over -- ALL drawing
removed 2026-12-28 (knob tick, B-box swap/inpaint, meter/button/
LEARN lights, bright/dim copies, red word blocks). Plate pixels
exact untouched; only words inside the black box. Controls paint
nothing on pictured rects, wire functions only; knobs/meters/
buttons look exactly as pictured, do not move or light.
Pictured knobs RATE/REPEATS/MIX/LENGTH/DECAY/OUTPUT wired (MIX
default 65% pictured, LENGTH = supplied sliceLen 250ms), A/B,
AUDIO MODE preset, LEARN, CLASS IS IN SESSION teach in black box.
All 21 pictured effects in, each different, only DOUBLE doubles:
REVERSE STUTTER TAPE DEMON ANGEL DOUBLE PHONE RISE CHOP FREEZE
WARP RAT-TAT DOUBLE THROWBACK TIN CAN REEL SLOW HALO BASEMENT
WIPE SOLO AUTO. Tap effect, tap/drag word paints it; WIPE or
right-click erases; tap same word pops off. Vocal centre only,
beat side dry (THROWBACK vocal echo ping-pongs, beat dry under).
AUTO snaps pitch to nearest semitone (f0 estimate at fire).
Honest flags: Mac/LUNA untested, caption speed/accuracy on 2017
Air unproven, mono-centre beat shares centre. NOT PASSED.

## Requirements picture, exact
1. OS: macOS 11+ Big Sur/Monterey/Ventura; Windows 10, 11 64-bit.
2. Formats: VST3, AU, AAX. Tested in Ableton Live, Logic Pro,
   Pro Tools, Reaper, Cubase. (Their claim, not verified by us.)
3. CPU: min Intel Core i5 or Apple M1/M2; recommended i7+ / Apple Silicon.
4. RAM: 8GB min, 16GB+ recommended.
5. Storage: approx 500MB install, SSD recommended.
6. Internet for activation/updates, OpenGL 3.3+, monitor 1280x800 min.

## Conflicts with standing law / his Mac, flagged
- AU+AAX would list duplicates; standing law exactly 1 VST3.
  Fresh local = VST3 only until he orders AU/AAX.
- 500MB vs installer under 100MB law: fresh build is far under 500MB.
- Internet activation: not built, not ordered. Plugin runs offline.
- OpenGL 3.3: not required by this JUCE editor; no OpenGL used.
- His 2017 MacBook Air Monterey 8GB fits OS/RAM minimums in picture.
- Windows build: not built/tested local. Mac/LUNA: not tested.
// DO NOT TOUCH
