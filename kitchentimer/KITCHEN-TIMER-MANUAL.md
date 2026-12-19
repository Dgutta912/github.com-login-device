# GUTTA KITCHEN TIMER v1.0.7 - plain-English manual

Gutta's idea, Muse design. Reverb + delay in one learning plugin.
Fifth in the set: Rescue -> Precise Cut -> Pressure Cooker ->
KITCHEN TIMER -> Final Boss last. Space goes on after the squeeze,
the Boss seals it loud. Stop all the guessing. Every move is a
lesson. Class Is In Session.

## Install (Mac)
1. Unzip. Right-click "GUTTA KITCHEN TIMER Installer.pkg" -> Open.
2. Password once. Restart LUNA. RESCAN ALL. Search DGUTTA912.
Both AU and VST3 install. Not notarized yet, so right-click Open
the first time is the way in.

## Use it
1. GAIN STAGE first (Lesson #1): pull the track peak to about -12.
   Too hot fights you; LEARN stages it under the hood too.
2. Fresh insert sits zero / A / red, dry and exact. Pick a preset
   (AUTO, VOCAL, HOOK, BEAT, HALL) - it waits zero/A/red.
3. Play the song, hit LEARN. It clocks your song a turtle 25
   seconds from the start or the middle hard part, times the room and echo to your tempo, flips to B.
   A = dry, B = timed, same loudness so you judge space, not volume.
4. Tap OPEN for the Producer box lesson, then tap the box to walk
   the WHY pages: SPACE, TIME, ECHO, WET, OUTPUT and reverb-vs-delay,
   taught from YOUR learned numbers. Tap LEVELS for the quiz: your
   answer fades while it locks in, then pops back right (green) or
   wrong (red) with the explanation, then OPEN unlocks.
5. Tap a knob NAME to SOLO that one job (tap again = off): SPACE =
   reverb only, TIME = one echo (hear placement), ECHO = repeats
   only, WET = space only no dry, OUTPUT = dry trim only. No pops.
6. Double-tap any slider to take control; your spot holds.

## The five sliders
- SPACE 0-100% - room size / decay: how long the room rings.
- TIME 1/8 to 1/2 - echo time synced to tempo: 1/8, 1/8., 1/4,
  1/4., 1/2. Dotted 1/8 is the classic vocal echo.
- ECHO 0-70% - repeats/feedback: how many echoes. 2-3 is cooking.
- WET 0-60% - how much space. A little goes far.
- OUTPUT -12 to +6 dB - trim, yours; LEARN never touches it.
Reverb = the room wash that glues you back. Delay = countable
repeats on tempo that answer in the gaps. Solo each and hear it.

Under the hood LEARN's sweet-spot finder sets duck (space dips under your voice, blooms in gaps), pre-delay (gap before the room, keeps
words upfront), damping (tail goes dark, no hiss) and wet filters
(no mud in the tail). Ceiling locked at -1. Repeat LEARN on the
same song gives the exact same numbers.

v1.0.7 is a connections fix only: same face, same sound, same
LEARN numbers. Timer never writes the set's genre (Precise Cut owns
that), LEARN arms on the press and only clocks while the song is
playing, picking a preset clears learned memory like ZERO, and the
room math runs cooler on the laptop.

v1.0.6 is a window fix only: when LUNA hides this plugin's window
(song switch), the editor stops its timer, dismisses the preset
dropdown popup, and repaints nothing while hidden; showing it again
redraws the whole face clean. Same face, same sound, same numbers.

v1.0.5 is a CPU fix only: the face now redraws just the meters
and lit arcs/bars while the song plays instead of repainting the
whole window up to 20 times a second, so it runs cooler/quieter
on the laptop. Same face, same sound, same LEARN numbers.

Owner copy, no lock. Verdict is Gutta's LUNA ear - bench is not passed.

## Sizing
Opens 840x525 so the DAW stays visible on a 1280x800 screen. Drag the corner down to 672x420 or up to 1050x656; the whole face scales together, nothing gets cut off.


## Plugin windows in LUNA (host-controlled)

LUNA owns every floating plugin window — no plugin can close or hide
its own host window, and these plugins do not fake it. Before switching
songs press **Shift+W** to hide all floating windows (Shift+W again
brings them back; opening a new plugin window brings hidden ones back
too), or press **Command+W** repeatedly to close the topmost floating
window. **Command+Shift+W** closes the session. A yellow outline on an
insert plate means LUNA still has that plugin window open.
