# GUTTA BLUEPRINT — Master Standard for Gutta Magic Mic (ONE plugin)
**Written 2026-11-29 AKST, at the user's instruction: "Make it into the blueprint and we'll never forget it again."**
**Standing rule (updated 2026-12-01): ONE plugin only — Gutta Magic Mic. Everything else is OUT ("get rid of all the old stuff") — no old plugins, no old designs, no old pictures anywhere in this blueprint or in any build. Magic Mic must follow ALL of this. No exceptions, no missing pieces in pictures or in code. The 12 knobs in §11, the look in §2, the sauce in §3, the presets in §4 — all of it is for Magic Mic.**

**AMENDMENT — FACES ARE FREE (user, 2026-12-02 ~22:11 AKST, supersedes any "all plugins look the same" reading of the family rule): the universal standard locks how a plugin WORKS, not how it LOOKS. Every plugin gets its OWN face, and Gutta can change any face at any time — plugins do NOT have to look alike. What carries to EVERY plugin is functional only: every control present and visible with its label, numbers showing, preset box, A-B, and a LEARN control whose state is visible and readable. The §2 look in this file is MAGIC MIC'S OWN locked design and stays until he changes it; Element keeps its approved oval/UFO face the same way. When he says build a new plugin, the working standards (§3, §13, §14, §15, loudness law, loading, delivery) apply in full — the face is designed fresh with him.**

## 1. Who this is for
- DGUTTA912, rapper/producer, LUNA on Mac. Plugins must work for ANYONE, on any mic, any voice, any laptop (Mac + Windows VST3), any DAW.
- One plugin on a chain must be enough: it learns, sets itself, and sounds finished. No Terminal, no GitHub steps, no fighting the tech for the user or any buyer.
- Delivery: the actual zip file in his Google Drive, with the install steps emailed to guttamusik48@gmail.com — Gmail blocked the plugin zip as an attachment on 2026-12-01; Drive is the route that works. Never a GitHub link: direct GitHub links return 401 for him.

## 2. The look — every picture, every time
- Glamorous studio background: warm golden light from the top, red velvet curtain drapes both sides, sparkling bokeh.
- Rectangular ornate gold frame (JUCE windows are rectangles — the frame is the face inside, never claim a true oval window). The red sideways-oval design is REJECTED — do not use it.
- Big gold crown on TOP, always visible.
- Jeweled knobs (diamonds, rubies, crystals) with gold numbers ALWAYS visible above each knob — never hover-only.
- **RULE — every new picture must carry EVERYTHING in this blueprint (user, 2026-11-29 17:46 AKST, "it should have been baked into the blueprint — every time you give me a new picture all that stuff should be on that"):** a new picture is never a fresh start that drops earlier features. Every picture must show: the framed royal layout, gold crown on top, big mic in the window, all 12 knobs with gold numbers AND the little down/up labels under every knob, live EQ, preset box popping at the bottom, A-B at the bottom, crown LEARN in the right corner, mic + EQ matching the preset, crown learning. If a picture is missing any of these, it is wrong and must be fixed, not approved.
- Little labels under EVERY knob (user-approved 2026-11-29 17:32 AKST, "two words for what each one of them do"; re-confirmed 17:46 AKST, "don't leave out the little words that tell you what the plugin do"): in small gold letters under the knob name, down = one thing, up = the other. Magic Mic: DRIVE down clean / up grit, BODY down thin / up full, AIR down dark / up bright, DE-ESS down off / up smooth, INPUT down quiet / up loud, OUTPUT down quiet / up loud, MIX down dry / up wet, REVERB down dry / up big, DELAY down off / up echo, CHARACTER down intimate / up big stage, GAIN RIDE down off / up steady, VOICE MEMORY down slow learn / up fast learn. Every knob gets its little two-word down/up label in the picture AND in the code editor. NEVER leave them out of a new picture.
- **Royal + real (user, 2026-11-29 17:43-17:44 AKST, "make it look real / make it look royal / all them knobs at the bottom make that look royal / EQ spectrum should be looking expensive"):** the whole plugin must look real and royal, like a real expensive plugin — rich polished gold, deep red velvet, royal purple accents, realistic light and shadows, ornate gold frame. **PRESET box pops out** — raised, three-dimensional, glowing gold border, big clear gold letters. **EQ spectrum looks expensive** — tall, glowing, realistic gold-to-red bars with a smooth gold curve on top, like real music playing. All 12 knobs look royal and real — polished gold, diamonds and rubies with realistic sparkle.
- LEARN: gold crown button at the BOTTOM, exactly like the crown on top. Gold while learning, thin red progress line, then pops "READY — LEARNED! FINISHED".
- **Layout — FINAL approved cover (user, 2026-11-29 17:42 AKST, "that picture right there"):** use the FRAMED design, NOT the red oval one — rectangular ornate gold frame, gold king-staff microphone lying sideways, 12 jeweled knobs in a row. Bottom row, left to right, exactly where they are in that picture: **EQ live spectrum bottom left, PRESET picker bottom centre, A-B button bottom centre-right, crown LEARN button in the bottom RIGHT HAND CORNER** — big black-and-red crown (gold before LEARN) with READY — LEARNED! FINISHED underneath it. No preset bar at the top, no LEARN pill.
- **CROWN ON READY — NEVER MISS THIS:** the crown stays visible on the READY state. Gold crown before LEARN, big black-and-red crown after LEARN, in every picture and in the code. This was missed repeatedly — it is in the blueprint now.
- After LEARN: crown + window turn black and red and STAY that way after reload (persisted learnDone).
- **CROWN COLOUR FOLLOWS THE MICROPHONE (user, 2026-12-01 ~23:27 AKST — refines the line above):** whatever preset is up, the microphone wears that preset's colour (already the preset colour system) — and when LEARN finishes, the crown turns THE SAME COLOUR AS THE MICROPHONE. Gold crown while idle/learning; on learned: Trap King → red and black (its mic is black/red), Pimp Talk → rose-gold, The King Is Back → purple + gold, I'm Still Here → silver / ice-blue, Sweet Spot → gold family. Applies to all presets ("as for all of them"). The red-and-black flip is the Trap King case of this rule, not a separate rule.
- **LEARN CHANGES ONLY THE CROWN (user, 2026-12-01 ~23:40 AKST — correcting a video that swapped the whole face):** during LEARN, the big microphone in the picture and the whole face DO NOT change colour — the LEARN crown is the ONLY thing that changes. It is GOLD while learning, and when learning finishes it turns the colour of the microphone in the big picture (which never moved). A preset change is a different event from LEARN finishing — never animate LEARN as a preset swap.
- **FINAL CROWN RULE — GOLD WHILE LEARNING, THEN THE MIC'S COLOUR (user, full statement 2026-12-01 ~23:50 AKST — the governing schematic for ALL crowns, ALL presets, supersedes every earlier crown-colour wording):** "Every microphone, every preset should do the same thing when it's time to learn it. It's gold, and then when that preset is pink it should turn pink. If that preset is purple, the crown should turn purple when it finish learning. If it's black, red and black, it should turn red and black when it finish learning." So: the LEARN crown is GOLD while learning on every preset; when LEARN finishes, the crown turns THAT PRESET'S microphone colour — Sweet Spot → gold, Trap King → red and black, Pimp Talk → pink (gold + pink, the mic is rose-gold), The King Is Back → purple (gold + purple), I'm Still Here → silver / ice-blue. The big microphone NEVER changes colour during LEARN — it keeps its preset colour the whole time; only the crown changes.
- LEARN glides the knobs visibly (~0.5s), the gold numbers CHANGE to the learned values, user grabbing a knob mid-glide wins.
- LEARN auto-finishes (Magic Mic 3s), with 10s no-signal timeout, and the learned state never falls back to "LEARN SET".

## 3. The sound — the "sauce" (pro standard)
- **Intelligent gain riding:** after LEARN, gentle level riding keeps the vocal/instrument present at target loudness, no pumping, no clipping.
- **Automatic latency compensation:** report true latency to the host so everything stays locked to the beat in LUNA, no matter the chain. No hard-coded wrong latency.
- **A-B button:** one tap flips between the user's current sound (A) and the learned / preset pro sound (B). Both sets are kept.
- **Input trim with soft clip:** input hits the sweet spot without distorting, whatever mic or laptop is used.
- **One-touch Character knob:** intimate bedroom to big stage in one knob.
- **Voice memory (the stand-out):** the plugin learns the voice over time, not just in one session — it remembers how that voice sounds and what settings it keeps, and gets closer to that signature sound every time it opens. Works for ANY voice, any singer/rapper who uses it, on any mic.
- **Chain safety (Run 45):** no audio-thread allocations, no shared state between instances, correct latency, LEARN survives re-prepare. It must not distort or drown the vocal in a chain.
- **Loudness:** -14 LUFS target, -1 dBFS ceiling. LEARN moves capped (knobs ±20, loudness ±4-5 dB). **CLARIFIED 2026-12-03 (v5, after Gutta's v4 LUNA test): the caps are ABSOLUTE from the pre-LEARN baseline — the knob values in place when LEARN was first pressed — never per-press relative.** v4 capped each press at ±20 from the CURRENT knob, so repeated presses stacked (measured: BODY walked 60 → 17 over 3 presses in the harness, and to 91.3 on his material; OUTPUT hit 93.2, slamming the limiter so the other knobs felt dead — his words: LEARN was "mashing it"). The baseline is captured on the LEARN rising edge, re-anchors only when the knobs no longer hold the last LEARN result (user tweak / preset / A-B flip made a new sound), and is persisted in the session state so a restored session keeps the same anchor. Repeat presses refine inside the one fixed window and converge; they can never stack past it.

## 4. Presets — Magic Mic
Main presets (gold picker at the BOTTOM, in the popping gold box, survives reload, LEARN can override after):
0. GUTTA Sweet Spot (default — the factory sweet spot)
1. GUTTA Trap King (trap, hard, punchy, unchanged)
2. GUTTA Pimp Talk (R&B, smooth pimp-talk, slick — spelled G-U-T-T-A, never "Gutter", Velvet name dropped)
3. The King Is Back (comeback, bold, loud, front-and-centre)
4. GUTTA I'm Still Here (present, confident, the king never left)

Magic Mic reverb/delay presets (built-in, off by default, LEARN auto-sets to sweet spot):
- Reverb: GUTTA Bedroom (intimate, short, clean — user's chosen name), GUTTA Crown Plate, GUTTA Velvet Hall, GUTTA Trap Room
- Delay: GUTTA Trap Slap, GUTTA Pimp Echo, GUTTA King Delay, GUTTA Still Here Echo

## 5. Magic Mic — specific
- Models the Neumann TLM 103 and Lauten Atlantis FC-387 character (TLM 103: +4 dB presence above 5 kHz; Atlantis: 75 Hz bass peak, three voicings Forward/Neutral/Gentle). Never claims to BE those mics — "in the character of".
- Works on ANY mic (sE X1 S, Blue, others). LEARN measures the actual input mic — de-boxes (200-500 Hz), tames air, sets Drive/Body/Air/De-Ess/Output. User's sE sounds a little boxy — remove boxiness.
- **Preset colour — mic + EQ go together, all gold at the base (user, 2026-11-29 17:45 AKST, re-confirmed):** change the preset and THREE things change together: (1) the microphone in the big window changes to that preset's mic, (2) the EQ spectrum changes to the colour of that microphone, (3) the frame, preset box and title stay gold — the gold is what ties it together — while the knobs take the preset colour along with the mic and EQ (per the 2026-12-01 preset-face photos and §11). Sweet Spot: gold mic, gold EQ. Trap King: black mic with red jewels, red EQ with gold. Pimp Talk: rose-gold mic, pink-red EQ with gold. The King Is Back: royal gold mic, purple + gold EQ. I'm Still Here: silver mic, ice-blue EQ with gold. The mic in the big window and the EQ always match each other and the preset, never a different colour.
- **The crown should be LEARNING (user, 2026-11-29 17:42 AKST — "don't forget the crown should be learning"):** the crown LEARN button is not just a picture — it shows the learning happening. Gold crown while it is learning, with a thin red progress line filling as it learns, then it pops black-and-red and says READY — LEARNED! FINISHED. That learning state must be visible in the picture AND working in the code.
- Built-in reverb + delay, at pro settings: reverb short plate ~1.0s, 30ms pre-delay, mix 10-20%, HPF/LPF filtered; delay dotted-1/8, feedback 20-30%, filtered, 321ms at 140 BPM. Checked against the best pro plugins (Valhalla VintageVerb, Waves H-Reverb, FabFilter Pro-R 2, Soundtoys EchoBoy, Valhalla Delay, Waves H-Delay — see Best Pro Vocal Reverb and Delay Presets page). Honest limit: settings are published pro recipes, not a side-by-side test against the actual pro plugins (Muse cannot run those here); the real test is in LUNA.
- LEARN never switches the model — user picks the model, LEARN tunes it to the mic.

## 6. Build order (updated 2026-12-01 — supersedes all earlier orders)
1. Gutta Magic Mic ONLY. Nothing else builds, nothing else ships.

## 7. What "done" means — check before any delivery
- Both Magic Mic bundles (VST3 + AU) in the artifact, verified by sha256.
- In LUNA: Magic Mic scanned (not rejected, not missing), AU + VST3, design matches the approved pictures, LEARN finishes/glides/changes numbers/flips red-black/stays, no chain glitch.
- Gatekeeper: builds are ad-hoc signed, NOT notarized — Terminal xattr clear is still the workaround until/unless the user buys an Apple Developer account ($99/yr). Never promise notarization is done.
- Windows VST3: doable (no Mac-only code), needs a windows-latest workflow job. Never claim Windows/Chrome support until a Windows build is green. A plugin does NOT run inside a Chrome browser tab.

## 8. History — why this file exists
- 2026-11-29: user repeatedly found pictures/code missing promised features (crown on Ready, DELAY knob, gain riding, latency, A-B, input trim, character, voice memory). He said: "We should have baked that in. The blueprint." / "Make it into the blueprint and we'll never forget it again."
- This file is the fix. Any new feature the user approves gets added HERE first, then into code, then into pictures — in that order.

## 9. Everything that went wrong — and the fix (user: "everything we know")
This section is the user's words, 2026-11-29 17:25 AKST: everything I said I would do, everything he asked for, and all the stuff we knew that went wrong — the glitching — must be in the blueprint. The plugin must stand up against industry-standard plugins, download with no problems, work on everything, be binary (universal), VST loading straight up, AU loading straight up. We knew why it didn't work: we had to keep putting stamps on it (quarantine / Gatekeeper / ad-hoc codesign). He does NOT want to keep doing that anymore.

### 9a. Glitches that must never come back
- Chain glitch (Run 44 report): with other plugins on the same track, crackling, dropping out, stuttering, sound going weird. Fix in code (Run 45): no audio-thread allocations, no shared analyser/state between instances, per-instance state only, coefficient updates only on change, correct latency, LEARN survives re-prepare. Must be re-tested in LUNA with a full chain before any delivery is called done.
- Distorting / drowning vocals in a chain: LEARN moves capped (±20 pts, loudness ±4-5 dB), -1 dBFS ceiling, gain riding (section 3). Test Magic Mic in a real chain on a real song before delivery.
- LEARN not finishing / gold staying gold / needing a second press: auto-finish timer (Magic Mic 3s), 10s no-signal timeout, transport-stop guard, permanent READY. Never ship a build where LEARN can silently not finish.
- Robotic vocal: Magic Mic has no tune stage and no tune knob; nothing in Magic Mic may retune a voice robotically.
- Designs looking plain/old in LUNA vs the approved mockups: if a build in LUNA still looks plain, STOP and get a real screenshot/photo of the in-LUNA UI and compare it to the mockups and the code before rebuilding again. Do not generate new mockups instead of diagnosing.
- VST3s hard to put in / Gatekeeper blocking AUs and VST3s at different times, auval failing "Fatal error. Open component result. Negative one." — see 9b/9c.

### 9b. Loading — VST3 and AU must load straight up
- VST3: must load straight up in LUNA, no extra steps, on Mac and on Windows.
- AU: must load straight up in LUNA on Mac — scanned, not rejected, not missing. AU code: Magic Mic aufx Dgm1 Dgt9. Manufacturer Dgt9.
- Before any delivery, the build must pass auval on the GitHub runner for every AU, and the user must confirm both Magic Mic bundles scan in LUNA Plug-In Manager.
- Stale AU cache rule: never reuse an AU code path that has been cached as failed — a fresh code registers cleanly, while a code cached as failed needs the full cache-clear path (delete AudioUnitCache, delete LUNA AUPlug-Ins.json, killall AudioComponentRegistrar, restart the whole Mac, rescan ALL) before concluding the build is broken.

### 9c. The "stamps" — Gatekeeper / quarantine / codesign (the thing he does NOT want to keep doing)
- Root cause, plain: every download gets macOS quarantine, and the plugins are ad-hoc signed, NOT Apple-notarized. That is why macOS/LUNA says "can't be opened because Apple cannot check it for malicious software", even after a scan said ready, and why xattr -dr com.apple.quarantine had to be run again and again on system + user folders.
- The workaround (NOT the goal): quit LUNA, folder-wide sudo xattr on /Library/Audio/Plug-Ins/Components/, /Library/Audio/Plug-Ins/VST3/, ~/Library/Audio/Plug-Ins/Components/, ~/Library/Audio/Plug-Ins/VST3/, delete caches, restart the whole Mac, rescan. Per-file xattr fails with "no such file" when bundle names differ — use folder-wide lines.
- The real fix — the only one that makes downloads work with no problems for him AND for buyers: an Apple Developer account ($99/yr) with a Developer ID certificate + notarization of every build. Having a Mac / an Apple ID does NOT count. No decision has been made yet on buying it — this is an open decision for the user, and it must be asked plainly once, not promised as done.
- Until notarization happens, every delivery email MUST say honestly: "not notarized yet, you will need the quarantine-clear step this once" — never pretend the stamps are gone. A rebuild alone does NOT fix Gatekeeper.

### 9d. Binary / works on everything
- Universal binary: macOS arm64 + Intel (x86_64), deployment target 10.13 (Monterey fix). Every Mac build must be universal — verify the artifact contains both architectures, do not ship an arm64-only build.
- Windows: VST3 only (AU is Mac-only by definition). Windows build needs a windows-latest workflow job, no OSX architectures flag, collect only .vst3 (+ Standalone .exe), no codesign. No Windows build has ever run — do NOT claim Windows works until that job is green and the .vst3 is verified.
- "Works on everything" means: Mac + Windows laptop, any DAW that takes VST3/AU — NOT inside a Chrome browser tab. A VST3/AU plugin does not run in Chrome; that would be a different product (a web app).
- Stand up against industry-standard plugins: same loudness (-14 LUFS), same clean load, same one-tap presets, same LEARN behaviour as the best pro plugins (Waves, Valhalla, FabFilter, Soundtoys, UAD — see the Best Pro Vocal Reverb and Delay Presets page). The real A/B test is in the user's LUNA: same vocal, his plugin vs a pro plugin. No true side-by-side has been done yet from here — Muse cannot run pro plugins — and that must be said honestly, never faked.

### 9e. Download with no problems
- The zip the user gets must be the actual file in his Google Drive (Gmail blocked the plugin zip as an attachment on 2026-12-01), ready to download and drop into the DAW — no GitHub link (401 for him), no upload/commit steps for him, no Terminal if notarization is done, and the one quarantine-clear step clearly spelled out if it is not. The install steps go in an email; the file itself travels by Drive.
- Every delivery must be verified first: both bundles present, sha256 recorded, artifact size recorded, run URL recorded. Never deliver a build that was not verified.

## 10. All the yeses — one checklist (user, 2026-11-29 17:46-17:47 AKST, "everything that I said that I wanted to be done to it, all the yeses should have had in the blueprint… put that all together in the blueprint, that way we don't have to keep doing this")
**Magic Mic must be PROFESSIONALLY READY TO GO — finished, sellable, ready to use — except for the Apple notarization, which is the one open thing. The user will keep doing the quarantine stamp (xattr) for now until he gets the Apple Developer thing, but other than that, nothing else may be half-done, missing, or "coming later". Check every item below before any picture is approved or any build is delivered:**
1. Framed royal design — rectangular ornate gold frame, NOT the red oval. Glamorous studio background, gold crown on top, big mic in the window.
2. All 12 knobs, jeweled, gold numbers ALWAYS visible, with the little two-word down/up labels under EVERY knob, in the picture AND in the code. Never dropped.
3. Bottom row, left to right: EQ bottom left, PRESET bottom centre, A-B bottom centre-right, crown LEARN in the bottom RIGHT corner. No preset bar at the top, no LEARN pill.
4. PRESET box pops out — raised, glowing gold border, big gold letters. Five presets, exactly: GUTTA Sweet Spot, GUTTA Trap King, GUTTA Pimp Talk, The King Is Back, GUTTA I'm Still Here. Nothing else changes on them — the user loves them as they are.
5. EQ looks expensive — tall, glowing, realistic gold-to-red bars with a smooth gold curve, like real music playing.
6. Crown IS the LEARN button. Gold while learning, thin red progress line, then pops black-and-red, READY — LEARNED! FINISHED underneath, stays that way after reload. Crown stays visible on READY, never missing.
7. LEARN glides the knobs, numbers CHANGE, auto-finishes (3s), never silently fails.
8. Change the preset and the mic in the big window pops up and changes to that preset's mic, AND the EQ changes to match that mic's colour. Frame stays gold; mic, knobs and EQ take the preset colour together. That mic change IS the animation.
9. The sauce: intelligent gain riding, automatic latency compensation, A-B, input trim with soft clip, Character knob, voice memory.
10. Sound: -14 LUFS target, -1 dBFS ceiling, no chain glitch, doesn't distort or drown the vocal.
11. Loads straight up: VST3 + AU scanned in LUNA, not rejected, not missing. Universal binary, deployment 10.13.
12. Delivery: actual zip in his Google Drive (Gmail blocks the plugin attachment), install steps by email, both bundles verified by sha256. Honest line every time: not notarized yet, quarantine-clear step needed this once, until the Apple Developer account is bought.
13. Mic character: TLM 103 / Atlantis character, any mic, de-boxing, built-in reverb + delay at pro settings, reverb presets GUTTA Bedroom / Crown Plate / Velvet Hall / Trap Room, delay presets Trap Slap / Pimp Echo / King Delay / Still Here Echo.
14. Scope: Magic Mic ONLY — nothing else builds, nothing else ships.

**If any item on this list is missing from a picture or a build, it is NOT ready — fix it before showing it as done.**

## 11. Magic Mic — the 12 knobs and what each one does (confirmed 2026-12-01 from the NEW photos)
The user sent the new design photos on 2026-12-01 and confirmed: these 12 knobs, with these jobs, are the blueprint. The OLD 4-knob Magic Mic design (GAIN / TONE / WARMTH / MIX, 2026-11-29) is OUT — never use it, never describe Magic Mic from it.
1. **DRIVE** (down clean / up grit) — saturation: clean at the bottom, grit and bite at the top.
2. **BODY** (down thin / up full) — low-mid weight: thins the voice out or makes it full and thick.
3. **AIR** (down dark / up bright) — top end: dark and closed or bright, clear and open.
4. **DE-ESS** (down off / up smooth) — de-esser: smooths harsh S and T sounds.
5. **INPUT** (down quiet / up loud) — input level into the plugin, with soft clip so a hot mic doesn't distort ugly.
6. **OUTPUT** (down quiet / up loud) — final level out; loudness aims at -14 LUFS, ceiling locked at -1 dBFS.
7. **MIX** (down dry / up wet) — blends the raw vocal against the fully processed vocal.
8. **REVERB** (down dry / up big) — the built-in reverb space (GUTTA Bedroom / Crown Plate / Velvet Hall / Trap Room presets).
9. **DELAY** (down off / up echo) — the built-in delay/echo (Trap Slap / Pimp Echo / King Delay / Still Here Echo presets).
10. **CHARACTER** (down intimate / up big stage) — one knob from close, intimate bedroom vocal to big stage.
11. **GAIN RIDE** (down off / up steady) — intelligent gain riding: keeps the vocal level steady, quiet words up, loud parts controlled, no pumping or clipping.
12. **VOICE MEMORY** (down slow learn / up fast learn) — how fast the plugin learns and remembers the singer's voice across sessions.
Same 12 jobs on every preset. Changing the preset changes the mic in the window, the knob colours and the EQ colour together (Sweet Spot gold/gold, Trap King black-red/red, Pimp Talk rose-gold/pink-red, The King Is Back purple+gold, I'm Still Here silver/ice-blue) — the knob functions never change.

## 12. Scope change (2026-12-01, voice call — supersedes §6 build order and the 2026-11-30 proposed order)
ONE plugin only: **Gutta Magic Mic**. "Get rid of all the old stuff" — everything else is OUT of the build and the delivery. This blueprint stays as the standard for everything that gets built. The Magic Mic-only build recipe is ~/workspace/build-macos-MAGIC-MIC-ONLY.yml (builds only magic-mic/, auval gate on Dgm1 only, artifact DGUTTA-Magic-Mic-Mac). The recipe paste LANDED on 2026-12-01 (commit 1000ef2) and fired run #82 — the workflow on GitHub now builds Magic Mic only.

## 13. The DSP — Magic Mic signal chain, spelled out (added 2026-12-01, at the user's asking)
"DSP" = the actual audio processing, in the order the sound runs through it. Every stage is driven by the knob in §11 — no stage exists without a knob, no knob exists without a stage.
1. **INPUT** — input trim into a soft clip (tanh): a hot mic rounds off instead of distorting ugly.
2. **Analysis (always running)** — the plugin measures the vocal: level/loudness, brightness, crest, boxiness (energy at 200–500 Hz), and sibilance. This feeds the live EQ spectrum display and everything LEARN decides.
3. **De-box / cleanup** — cuts the measured boxiness (200–500 Hz) and tames harsh air; set by LEARN from the actual mic in front of it, works on any mic.
4. **BODY** — low-mid weight EQ: thin at the bottom, full at the top.
5. **DRIVE** — saturation: clean at the bottom, grit and bite at the top.
6. **DE-ESS** — sibilance-band compression: smooths harsh S and T sounds, off at the bottom.
7. **AIR** — high-shelf presence: dark at the bottom, bright and open at the top.
8. **Mic character** — the chosen model colours the sound: TLM 103 character (+4 dB presence above 5 kHz) or Atlantis character (75 Hz bass peak, Forward/Neutral/Gentle). LEARN never switches the model — it tunes the model to the mic.
9. **CHARACTER** — intimate (close, dry, bedroom) to big stage (wide, spacious) in one knob.
10. **GAIN RIDE** — slow, gentle gain riding toward the target loudness: quiet words come up, loud parts are held, no pumping, no clipping.
11. **REVERB + DELAY** — built-in, at the pro settings in §5: plate ~1.0 s, ~30 ms pre-delay, mix 10–20%, filtered; delay dotted-1/8 (321 ms at 140 BPM), feedback 20–30%, filtered. MIX blends dry against the whole processed sound.
12. **OUTPUT** — final gain into the limiter: −14 LUFS target, ceiling locked at −1 dBFS, hard clamp behind it. Nothing passes −1.
- **LEARN (the crown)** — 3 seconds of listening sets Drive/Body/Air/De-Ess/Input/Output starting points from the analysis, capped ABSOLUTE from the pre-LEARN baseline (knobs ±20, loudness ±4–5 dB — see section 3 clarification, 2026-12-03), glides the knobs visibly, flips the crown black-and-red, and the result persists after reload.
- **A-B** — two full parameter sets kept; one tap flips between the user's sound (A) and the learned/preset sound (B).
- **Voice Memory** — the learned profile of the singer's voice persists across sessions and blends in on open; the knob sets how fast it learns.
- **Safety rules** — true latency reported to the host (this chain reports 0), no allocations on the audio thread, no shared state between instances, coefficients update only when a value changes, LEARN survives re-prepare.

## 14. POP UP AND WORK — the pro solidity standard (added 2026-12-01, at the user's order, benchmark: iZotope VocalSynth 2)
The user's words: "That plug-in pops up and works in DAWs. I need mine to do the same exact thing." Why a pro plugin like VocalSynth 2 stays solid in any DAW — and the law for every DGUTTA build from now on:
1. **It pops up.** The editor opens fast, at a sane size, paints its full face immediately, and survives open/close/open and resize without crash, hang, or blank windows.
2. **Sound passes from the first block.** No warm-up silence, no dead meters. If audio is coming in, audio is going out — at every sample rate (44.1k/48k/96k) and block size the host offers, and on every bus layout the host offers.
3. **Every stage is independent.** Any single stage/knob can be zeroed, maxed, or bypassed without silencing or breaking the others. No stage can latch the plugin silent.
4. **MIX at 0 is the true dry voice.** The dry path is never dropped by the wet path.
5. **Presets load clean, mid-playback.** Switching any preset while audio runs never silences, spikes past the ceiling, or NaNs.
6. **It is a good citizen in a chain.** Inserting it never disturbs other plugins; REMOVING it leaves the session and the rest of the chain exactly as they were. Two instances never share state.
7. **State recalls perfectly.** Save/reload reproduces the same sound and the same face (including the learned crown state).
8. **Stop/start safe.** Host suspend/resume and re-prepare never latch silence or corrupt state.
PROOF RULE: none of this is claimed from reading code. Each item is proven in a host-style harness (instantiate → paint → render → remove) with measured numbers, plus Apple's auval, before any build is delivered — and the user's own LUNA test remains the final verdict.

## 15. THE CHECKS — quadruple check, every control, resize, fix it now (added 2026-12-01, the user's orders)
- **QUADRUPLE CHECK before any build reaches the user** ("you need a triple quadruple check to make sure them old designs are not in there"): (1) SOURCE SWEEP — grep the whole source tree for superseded-design remnants (old draw routines, old colour constants, old knob layouts, old design assets); remove what is found and report it. (2) ASSET CHECK — list the artwork actually embedded in the built binary by name and size; only currently approved design imagery may be in there. (3) RENDER CHECK — render the REAL editor offscreen to an image and compare it against the approved design pictures item by item; a code read is not a render. (4) PACKAGE CHECK — the delivery archive contains only bundles built from the current source, nothing old.
- **EVERY CONTROL PROVEN** ("if you're testing it up against a professional plugin, everything should work"): every knob, switch, picker, A-B, LEARN and BYPASS is individually verified to change the sound or the measured output. Existing on the face or being wired to a parameter is NOT proof. Every report lists each control with a verdict: verified-working (and how), broken (with the cause), or untestable here (said plainly).
- **RESIZE** ("make sure it goes up and down — change the size — like a professional"): the editor resizes across its full 50–150% range; the artwork face scales cleanly with no stretching, and every control stays in its correct place over the face at every size. Renders at the smallest and largest sizes are part of the render check.
- **FIX IT NOW** ("if you see something that's wrong and why it might not work, fix it now"): anything found wrong during inspection, harness tests, or the pro comparison is fixed in the same pass, not listed for later. The report records what was found AND what was fixed (file and line); anything that genuinely cannot be fixed at that stage is flagged plainly.
- **SIDE-BY-SIDE**: every verification report compares Magic Mic against the §14 pro behaviours one by one — what the professional does, what Magic Mic does, the fix where it falls short. The pros' source code is closed; the comparison is behavioural and is never claimed as code inspection.

## 16. AMENDMENT — BOTTOM-ROW STYLING ONLY (user, 2026-12-03, from a design reference picture another AI sent him)
His words: "I don't want my design to change. I just like how he got it set up. I want to still keep our same design but change it to look more like his — exotic and updated." Then narrowed: "Just the bottom part. Just the EQ, the presets and the AB. Nothing else, because I like our designs already." So the v3 face he approved ("super good" in LUNA) stays exactly as designed — same layout, same mic, same knobs, everything above the bottom row pixel-for-pixel ours. ONLY the styling of the three bottom-row boxes borrows the reference's richer, more ornate/exotic setup:
1. **EQ box** — gold vertical bars lit up, a RED glowing curve over them (replacing the gold curve), and the dB scale (0dB / −12dB / −24dB / −36dB / −48dB) down the left, frequency numbers along the bottom. EQ function unchanged (already proven).
2. **Preset box** — near-black ornate box with a gold frame and a SMALL GOLD CROWN sitting on top centre of the box. Inside: "GUTTA" in gold serif caps on the first line, the preset name in a BIG ELEGANT GOLD SCRIPT (flowing cursive, like the reference's "Trap King") on the second line. This REPLACES the v3 clean gold serif preset lettering (he called it "ugly") and supersedes the earlier Old English/blackletter idea entirely — blackletter is OUT, script is the lettering now. Raised, glowing gold frame discipline stays. **Implementation law (added 2026-12-03, v5): the preset box is a FULLY CUSTOM-PAINTED component with exactly one paint path (the Element pass-3 pattern) — never a stock ComboBox with a custom LookAndFeel draw.** The v4 ComboBox version rendered perfectly in the offscreen harness but painted as a washed-out WHITE/YELLOW BLANK rectangle in Gutta's restored LUNA session (his photo: "fix that gold big ass box in the middle of my preset"). The custom component paints the black ornate face + crown + GUTTA + script identically in every state — fresh, restored session, any preset, any window size — and must never render bright/blank.
3. **A-B box** — the two A / B buttons as chunky squares with thick gold outlines inside their own framed box ("A-B" above them, active one lit), with the red BYPASS pill under them inside the same box. A-B and BYPASS behaviour unchanged.
**Explicitly OUT of this amendment:** the LEARN crown box/panel bottom-right stays exactly as ours is — it is NOT restyled. Nothing above the bottom row changes.
**Gate:** design renders of the real editor face with these updates go to him FIRST (chat + email); no build or push until he approves the renders.
