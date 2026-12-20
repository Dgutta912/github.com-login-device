# GUTTA MP3 POLISHER v1.0.1 — Gutta only (bench, not sent)

Same Polisher. This one is for an MP3/WAV file: it reads only the
vocal/words in the file, none of the music, polishes the words with
the same EQ/effects as the regular Polisher, and sits them right
and clean over the beat. Tell them apart by the knob: this one says
**MP3** in the little knob. The regular Polisher knob is blank.

## How to use it
1. Put it on the MP3/WAV track. It opens at ZERO (A, red, dry).
2. Mash **LEARN**, then press play. LEARN arms first and only learns
   while the song plays. It listens long enough to learn — 16 seconds
   of actual words; silence between phrases does not count.
3. When it says **B POLISHED**, turn **PRO** to about **65**. That is
   the sweet spot: words clean, sitting right, gain landed.
4. **A** hears the file as it was. **B** hears the polished words.
   **ZERO** puts everything back to zero and relearns from start.

## Gain — dialed in
The makeup reads the vocal level in front of it and tracks it 1:1
to land at -6.9: vocal at -13.7 gets +6.8, vocal at -12 gets +5.1.
Change something in front of it, mash LEARN again, and it re-reads
fresh — it does not sit pinned at +6.8. No volume knob; PRO past 65
adds polish, not loudness.

## Honest limits
The words are pulled out by centre-dominance masking: a lead vocal
mixed in the centre (the normal case) separates clean. A vocal
panned wide, or a beat sound dead-centre in the vocal range, can
leak through. Bench proof is synthetic; your LUNA ear is the gate.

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
