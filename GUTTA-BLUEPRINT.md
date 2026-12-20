# GUTTA BLUEPRINT — Master Standard for Gutta Magic Mic (ONE plugin)
**READ 2X BEFORE BUILDING ANY PLUGIN (Gutta 2026-12-20 cheat code): BinaryData guard valid, paint read-only/load constructor, atomic audio-UI, NaN guards, stopTimer destructor, unique PLUGIN_CODE, re-sign, wipe AU cache. Fix everything before send. LUNA: mono+stereo buses, manufacturer code, auval, ARM off testing, clear LUNA JSON cache in installer/manual.**
**Written 2026-11-29 AKST, at the user's instruction: "Make it into the blueprint and we'll never forget it again."**
**Standing rule (updated 2026-12-01): ONE plugin only — Gutta Magic Mic. Everything else is OUT ("get rid of all the old stuff") — no old plugins, no old designs, no old pictures anywhere in this blueprint or in any build. Magic Mic must follow ALL of this. No exceptions, no missing pieces in pictures or in code. The 12 knobs in §11, the look in §2, the sauce in §3, the presets in §4 — all of it is for Magic Mic.**

**AMENDMENT — FACES ARE FREE (user, 2026-12-02 ~22:11 AKST, supersedes any "all plugins look the same" reading of the family rule): the universal standard locks how a plugin WORKS, not how it LOOKS. Every plugin gets its OWN face, and Gutta can change any face at any time — plugins do NOT have to look alike. What carries to EVERY plugin is functional only: every control present and visible with its label, numbers showing, preset box, A-B, and a LEARN control whose state is visible and readable. The §2 look in this file is MAGIC MIC'S OWN locked design and stays until he changes it; Element keeps its approved oval/UFO face the same way. When he says build a new plugin, the working standards (§3, §13, §14, §15, loudness law, loading, delivery) apply in full — the face is designed fresh with him.**

**PICTURE BEFORE EMAIL (2026-12-14): show Gutta real editor picture, he approves face/symbols, then email. No messed-up plugin reaches him.**

**PAINT GATE — FIRST BUG, NEVER AGAIN (Gutta 2026-12-18): never paint over old paint. Clean surface every time: old paint/design/assets gone completely, corners zoomed. Literal repaint too: no unconditional full-face repaint timer idle/silent/hidden — dirty regions only, pre-scaled/cached images, opaque where possible, CPU idle/playing bench numbers before ship. Team catches it before Gutta does. Fan running hard = bug, not normal.**

## 1. Who this is for
- DGUTTA912, rapper/producer, LUNA on Mac. Plugins must work for ANYONE, on any mic, any voice, any laptop (Mac + Windows VST3), any DAW.
- One plugin on a chain must be enough: it learns, sets itself, and sounds finished. No Terminal, no GitHub steps, no fighting the tech for the user or any buyer.
- Delivery: the actual zip file in his Google Drive, with the install steps emailed to guttamusik48@gmail.com — Gmail blocked the plugin zip as an attachment on 2026-12-01; Drive is the route that works. Never a GitHub link: direct GitHub links return 401 for him.
- **FINAL BOSS delivery (corrected 2026-12-13 ~06:24 AKST, v3.3.3 .command FAILED on his Mac: "no application set to open this document", dragged component never reached LUNA, he deleted it): Mac delivery is a real .pkg installer ("GUTTA FINAL BOSS Installer.pkg", pkgbuild in CI via CMake) that double-clicks in Apple Installer — NEVER a .command, never dragging bundles. Pkg installs unrenamed "GUTTA FINAL BOSS.component" to /Library/Audio/Plug-Ins/Components and "GUTTA FINAL BOSS.vst3" to /Library/Audio/Plug-Ins/VST3, removes old renamed/user copies, clears quarantine + AU cache. Bundle names NEVER renamed (renaming signed AU broke LUNA validation). Windows zip: folder "Final Boss 2" containing "GUTTA FINAL BOSS.vst3" + manual. No folders named AU/VST3 in delivery zips. Packaging/verification: `~/workspace/final-boss-simple/package-delivery.py`.**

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
- **RESIZE** ("make sure it goes up and down — change the size — like a professional"): the editor resizes up AND down from its default; the artwork face scales cleanly with no stretching, and every control stays in its correct place over the face at every size. Renders at the smallest and largest sizes are part of the render check.
- **SIZING LAW (Gutta, 2026-12-16 19:52 AKST — supersedes the old 50–150% range and any "bigger is right-sized" default):** "work on the sizing too like the up and down. Make sure adjust. Because some of them is too big and I can't even see the DAW." On his 1280x800 LUNA screen every editor must (1) open at a default that leaves the DAW visible with no dragging owed — 840x525 for the 840x525-design set (Precise/Pressure/Timer), 840x521 for Rescue's 1000x620 design; (2) shrink below default so he can see more DAW — min 672x420 (Rescue 672x417), never min=default and never a min so big it covers the DAW; (3) grow for detail but still fit 1280x800 with host chrome — max 1050x656 (Rescue 1050x651), never a max that overflows the screen; (4) fixed aspect ratio, whole face + every control scales proportionally, nothing clipped at min/default/max — proven by harness checks on the constrainer limits and every child control inside the bounds at all three sizes.

- **LETTERING LAW (Gutta, 2026-12-16):** Rescue and Slicer use the same lettering as the kitchen set - GUTTA white bold sans with gold crown, plugin name in red script (serif bold italic), same label/number lettering throughout. One set, one lettering.
- **TEACHING FORMAT LAW (Gutta, 2026-12-16):** step-by-step - each step says WHAT was done + WHY right then, then NEXT step. Never save all the why for the end. Producer/quiz text big enough to read at the default 840-wide size (producer/why >=13pt design, quiz >=14pt), centered, nothing overlapping or dipping out of its box (LEARN/OPEN letters painted once only, quiz answers centered in the quiz panel, OPEN centered in the producer box).
- **DELIVERY LAW (Gutta, 2026-12-16):** every plugin ships Mac AU + VST3 AND Windows VST3 with installer. No plugin is delivery-ready on Mac-only CI.
- **FIX IT NOW** ("if you see something that's wrong and why it might not work, fix it now"): anything found wrong during inspection, harness tests, or the pro comparison is fixed in the same pass, not listed for later. The report records what was found AND what was fixed (file and line); anything that genuinely cannot be fixed at that stage is flagged plainly.
- **SIDE-BY-SIDE**: every verification report compares Magic Mic against the §14 pro behaviours one by one — what the professional does, what Magic Mic does, the fix where it falls short. The pros' source code is closed; the comparison is behavioural and is never claimed as code inspection.

## 16. AMENDMENT — BOTTOM-ROW STYLING ONLY (user, 2026-12-03, from a design reference picture another AI sent him)
His words: "I don't want my design to change. I just like how he got it set up. I want to still keep our same design but change it to look more like his — exotic and updated." Then narrowed: "Just the bottom part. Just the EQ, the presets and the AB. Nothing else, because I like our designs already." So the v3 face he approved ("super good" in LUNA) stays exactly as designed — same layout, same mic, same knobs, everything above the bottom row pixel-for-pixel ours. ONLY the styling of the three bottom-row boxes borrows the reference's richer, more ornate/exotic setup:
1. **EQ box** — gold vertical bars lit up, a RED glowing curve over them (replacing the gold curve), and the dB scale (0dB / −12dB / −24dB / −36dB / −48dB) down the left, frequency numbers along the bottom. EQ function unchanged (already proven).
2. **Preset box** — near-black ornate box with a gold frame and a SMALL GOLD CROWN sitting on top centre of the box. Inside: "GUTTA" in gold serif caps on the first line, the preset name in a BIG ELEGANT GOLD SCRIPT (flowing cursive, like the reference's "Trap King") on the second line. This REPLACES the v3 clean gold serif preset lettering (he called it "ugly") and supersedes the earlier Old English/blackletter idea entirely — blackletter is OUT, script is the lettering now. Raised, glowing gold frame discipline stays. **Implementation law (added 2026-12-03, v5): the preset box is a FULLY CUSTOM-PAINTED component with exactly one paint path (the Element pass-3 pattern) — never a stock ComboBox with a custom LookAndFeel draw.** The v4 ComboBox version rendered perfectly in the offscreen harness but painted as a washed-out WHITE/YELLOW BLANK rectangle in Gutta's restored LUNA session (his photo: "fix that gold big ass box in the middle of my preset"). The custom component paints the black ornate face + crown + GUTTA + script identically in every state — fresh, restored session, any preset, any window size — and must never render bright/blank.
3. **A-B box** — the two A / B buttons as chunky squares with thick gold outlines inside their own framed box ("A-B" above them, active one lit), with the red BYPASS pill under them inside the same box. A-B and BYPASS behaviour unchanged.
**Explicitly OUT of this amendment:** the LEARN crown box/panel bottom-right stays exactly as ours is — it is NOT restyled. Nothing above the bottom row changes.
**Gate:** design renders of the real editor face with these updates go to him FIRST (chat + email); no build or push until he approves the renders.

## 17. BUILD ORDER — BOXES FIRST, ARTWORK SECOND (user, 2026-12-05)

His words: "Cook the boxes 1st then cook the artwork around it." Standing law for every plugin from now on: lay out and prove the FUNCTIONAL boxes first (readouts, preset box, plates, knob seats, analyzer window — real sizes, real margins, at HIS window size), and only then create/fit the artwork AROUND those boxes. Never bake artwork first and squeeze live overlays into printed frames — that inversion caused the Throne overlay wars (rounds 3–9: slivers, doubled edges, margins that vanished at his size). Faces are still free (§ header amendment) — this section governs the ORDER of construction, not the look.

## QUICK-FIX LAW (Gutta, 2026-12-08)
Every GUTTA plugin is a QUICK FIX built for people who don't know music that well. It must work right in one press, easy to use WITHOUT really understanding music. LEARN therefore makes the whole right decision itself — for ANY voice, from ANY starting knob state: it sets every control it needs (including MIX/blend controls a beginner wouldn't know to open), carves where the voice lives AND opens presence/air for voices that sit low. No plugin may depend on the user knowing which knob unblocks it. If a learned result can be blocked or spoiled by a knob position a beginner could plausibly leave behind, LEARN owns that knob.

## 18. MODEL THE PRO'S FUNCTIONS — BEHAVIOUR LAW (Gutta, 2026-12-10, Heat Clip vs CHILI CLIP A/B)

His words, from the call after A/B'ing GUTTA HEAT CLIP against Cymatics CHILI CLIP on the same MAIN channel with knobs in the same spots: "y'all need to model that chili pepper functions. Because whatever function y'all been using are not working" / "see where them lines at and see where my lines at and see why mine's on fire and that chili still sitting over there cool as hell" / "soon as I put it on the music jumped all the way up to the max... Put my cassette tape on man that shit is distorted. It don't sound good. It's loud. The meter jumping past the red." / "I ain't never heard of a hot cassette and a cold chili... That is not right." This law covers ALL his plugins, not just Heat Clip ("All my plugins").

1. **Model the pro's FUNCTIONS, not just the face.** The benchmark plugin's behaviour is the spec: knob tapers, transfer-curve shape, loudness behaviour, meter/reaction ballistics. A face that looks like the pro while the functions behave differently is a failure. Study the pro's lines (curve shape, where it bends) against ours before shipping.
2. **Opens level-matched, no jump on insert.** Putting the plugin on a track must not leap the loudness (measured: programme loudness delta at factory default within ~0.5 LU, no audible distortion). Quick-fix law applies to the opening state, not just LEARN.
3. **Drive/heat knobs are level-matched.** Turning heat up adds density and character, not a loudness leap; compensation is built into the function, measured as loudness-vs-knob on real programme. The user should never have to chase the volume back down.
4. **Gentle diagonal transfer.** At pro-like knob positions the curve bends like the pro's line — diagonal with a soft knee — never a brick wall that squashes everything above a low threshold flat.
5. **The reactive face reads REAL state — cool when cool.** Mascots/meters/fire are driven by measured audio state (actual distortion/clip amount on programme), calibrated so normal working settings read calm like the pepper, and only genuinely destroyed audio reads extreme. A face screaming while the sound is fine is lying, and lying is not working.
6. **Knobs seated right automatically, sized right on open** (same call): "it should automatically be sized right soon as you put it in the dock... it's easy it should be already set right. And you can move it if you want to adjust it or anything. But them knobs should be automatically right. All my plugins are a quick fix." Whole face visible at his screen size with no corner-dragging owed by him; resizing afterwards is his option, never a requirement.

## 19. MIXTAPE WIN + PLAY WELL WITH OTHERS — GOLDEN RULE (Gutta, 2026-12-11 ~15:01–16:40 AKST)

His order: "save that blueprint since we finally got one that's almost working. What it did work." First plugin to pass his LUNA test alone. Recorded exactly as he graded it — bench numbers never outrank this.

### 19a. The win — GUTTA MIXTAPE v5 in his LUNA (his numbers, his words)
- **Factory open:** cool face, thumb up. DRIVE straight up **0.0**, WARMTH near 3 o'clock **-4.0 dB / 0.63**, OUT 3 o'clock **+0.0 dB**. Opens like the pepper, sized right, name reads **GUTTA MIXTAPE** only — no Heat Clip showing anywhere he can see (DAW name, files, manual, install steps).
- **DRIVE 4.4 dB:** hands go up in the air — OH face. Face ladder alive, reacts at slight touch like the pepper.
- **WARMTH walked back (counterclockwise), DRIVE still 4.4:** **-8.8** = on fire, both hands up; **-11.8 dB / 0.2** (straight up) = fire worse; **-29** and **-33.8** = burnt, tape out — and **sound stayed alive** (the old build cut out here; this one does not). Bring WARMTH back forward and it un-burns.
- **OUT test:** pulled all the way back counterclockwise = level went down; pushed forward = level went up. **Face did not move from OUT** — OUT is level only, like the pepper's POST.
- **Cool check:** DRIVE **-0.8**, WARMTH **-4.3 / 0.61**, OUT **+6** = still thumb up, cool. OUT maxed does not heat the face.
- His verdict: "Look like it's working now" / "I want to say that it's working" / "Stop it man... I can't believe it finally happened" / "we got one down." Then he closed out to play with it and see if it acts up along the way.

### 19b. THE BUG — golden rule: PLAY WELL WITH OTHERS (same day, ~15:24 AKST)
- **What he saw:** MIXTAPE works, but with MIXTAPE in the session his bought Chili Pepper clipper started glitching the same way MIXTAPE used to (dancing / acting up) — it never did that before MIXTAPE went in. He took MIXTAPE out and the pepper worked again. None of his other plugins mess up until MIXTAPE is put in. His call: "I still gotta be a bug in our plugin... other than that, it works."
- **His golden rule, his words:** "gotta play well with others. If it don't play well with others, you gotta find out what that is" / "that's one of my golden rules already" / "it's lonely at the top — that plugin need to be in there with the rest of them because if my mixtape is the only one on there, it's going to be lonely at the top" / "my plugin is a beast though... It got to be tame."
- **LAW (all plugins, from now on): a plugin that only works alone is NOT done.** Coexistence is a shipping gate, same rank as §14 pop-up-and-work: the build must sit in a real session WITH pro plugins (his Chili Pepper first) — same track and other tracks, both editors open, playing and idle — with no glitching, dancing, cut-outs, or CPU spikes in ANY plugin, ours or theirs. Inserting ours must not disturb theirs; removing ours must leave the session exactly as it was. Beast, but tame. No fix ships on a guess: cause proven first, then fix, then his LUNA re-test with the pepper in the session is the verdict.
- **Suspects to prove/disprove in the shop (code read 2026-12-11, NOT proven — do not ship a "fix" off this list):**
  1. **Editor repaint load (prime suspect):** 30 Hz timer calls full-editor `repaint()` unconditionally (`PluginEditor.cpp` timerCallback) — every frame redraws the whole 1264×672 face image scaled, mascot panel scaled, curve, readouts, even in silence with nothing changing. On his 2017 Air (i5, 8 GB) that can starve the shared message/GUI thread LUNA and every other plugin editor live on — the pepper's face would stutter/dance exactly like he described, and removing MIXTAPE frees the thread. Fix candidates: repaint only dirty regions (mascot seat, window, readouts), skip repaint when nothing changed (idle + knobs still), pre-scale/cache face+panel images at editor size instead of scaling per paint, lower timer when idle.
  2. **Per-paint allocations:** burnt-tape drawing builds strand vectors/paths from scratch every paint; curve path rebuilt every paint. Message-thread churn, worse at burnt settings.
  3. **Audio CPU:** 4× oversampling (2 stages) + true-peak tamer with a second 4× detector oversampler, per-sample tanh shapers — heavy for a clipper on an old i5; if the audio thread runs hot, other plugins in the chain glitch first. Measure CPU % in LUNA vs the pepper; consider 2× or cheaper filter.
  4. **Image decode is NOT per-paint** (face + 6 panels decode once in the editor constructor — verified in code) — but they are large (FaceData ~1 MB, MascotData ~4.3 MB embedded); decode-on-open cost and memory are worth a look, not the prime suspect.
  5. **Denormals:** guarded (`ScopedNoDenormals` in processBlock, tail-to-zero test exists) — unlikely, keep guarded.
  6. **Identity:** AU Ghc1 / manufacturer Dgt9, bundle `com.dgutta912.heatclip` (internal only), PRODUCT_NAME "GUTTA MIXTAPE" — no collision with Cymatics expected; verify no duplicate old Heat Clip bundle still installed alongside (two bundles, one code) confusing LUNA.
  7. **Threading:** no custom threads found; atomics for meter/face state. Editor reads params via raw pointers — standard. Low suspect.

### 19c. Lessons that made it work — bake into every plugin
1. **Idle = cool.** Silence / stopped transport = calm face (face 1, thumb up) NO MATTER where the knobs sit. Knob position alone must never cycle a reactive face in silence — that was the idle dance. Activity drives heat only when programme is actually present.
2. **Same body, same spot, every face.** All reactive-face panels normalized to one identical body rect (shell-bbox normalization) — no jumping size between faces, no dancing. Cool small / burnt big is a fail.
3. **No knob may cut the sound out.** WARMTH/threshold and OUT both carry an audible floor: full-back is quiet/crushed/burnt, never dead. Worst combo (both all the way back) still passes audible programme. A control that silences the track is broken, full stop (extends §14.3).
4. **OUT is level only.** Range **-12 to +6 dB**, 3 o'clock = 0.0, smooth down/up — and OUT NEVER moves the face/meter reaction. Only the heat knobs (DRIVE/WARMTH) move the face.
5. **Name is the name, everywhere visible.** GUTTA MIXTAPE in the DAW, on the files, in the manual and install steps — old working names (Heat Clip) must not show anywhere the user sees. Internal bundle IDs may stay for session compatibility; visible names may not.
6. **Factory = the pro's factory.** Open at the benchmark's out-of-box spots (DRIVE 0.0 / WARMTH -4.0 / OUT +0.0), cool face, level-matched, sized right — he compared knob-for-knob against the pepper and it matched. That comparison is the test (§18).

## 20. PIXEL-FOR-PIXEL LAW (Gutta, 2026-12-11 ~17:33–17:37 AKST, FINAL BOSS face)

His words: "I told you to zoom in — if you're not zooming in all the way in looking at everything pixel for pixel you're not doing it right" / "I'm talking about from now on out pixel for pixel" / "Don't send me nothing else you can look at that and tell it ain't right" / "if I'm supposed to be the boss and you're the employee you're supposed to listen to me not go off and do your own thing that's when you get fired." Context: FINAL BOSS shop faces graded "not alike / nth alike / sloppy" three rounds — whole top wrong (pills beside QC too big), EQ lines in unison instead of his formation, boxes/words not lined up, knobs grey vs his black. Face trust gates function trust: "If you can't get my picture right do you really expect me to think yall gonna get the plugin function right?"

**LAW (all plugins, from now on):**
1. **His sent picture is the spec, pixel for pixel.** Before showing him any face/proof, zoom all the way in and check everything against his picture — top to bottom, every pill, box, word, line formation, knob colour/size — at thumbnail AND zoom crops, side-by-side at the same size, overlay diff where possible.
2. **Don't show what ain't right.** If it doesn't look like his picture, it stays in the shop. No "close enough" proofs, no showing work he can tell ain't right. If stuck, report the exact blocker instead of a proof.
3. **Use his pixels where the face is static.** Approved design artwork/mockup is the face itself (exact regions/sprites cropped from his picture); live layers only where movement or truth requires (meters, lanes, moved controls). Redrawing his face from scratch in code and drifting is the failure this law exists to kill.
4. **Reactive lines keep his formation.** Each lane/line has its own character like his picture (e.g. FINAL BOSS: VOX smooth hills, DRUMS spiky, 808 low hills, MUSIC low smooth) from real analysis — lines moving in unison is a fail, and painted/fake readings are still lying (§18.5): truth items (real confidence, honest bus/badge, dB vs dBTP) are covered/redrawn minimally and said plainly, never faked to match the picture.
5. **Boss/employee:** he designs, Muse builds what he sent. Going off and doing our own thing with his design is a firing offence — deviations need his word first.

## 21. BAD TAKE RESCUE stem law (Gutta, 2026-12-15)
- Functions first; picture can be fixed after functions hold. Locked original face never changes except straight treble/head symbols above the line.
- Vocal air cut: air/static between words cut to silence, solid smooth, no chopping; beat untouched.
- Separate stem boxes: beat knob DE-BOX, vocal knob same spot MUD (mud out of vocals); other knobs/names stay same. Numbers never add volume/knobs.
- Stem separation count kept and reported (v1.0.22: 6 separations); kill muted DNA dead both ways, honest bleed dB, never claim silent unless measured.
- DAW lines: piano subtle visible, hi-hat/beat pops; LEARN centred under lifesaver; replay after LEARN and editor close/reopen no glitch.
- Recipe audit 3 passes: delete what he said don't work, keep what works, stop changing paint/recipe.

### Rescue rules written 3x (Gutta order 2026-12-15, before next function)
1. MUD RULE: beat box knob reads DE-BOX; vocal box same knob reads MUD, mud out of vocals; separate boxes, never touch each other.
2. MUD RULE: beat box knob reads DE-BOX; vocal box same knob reads MUD, mud out of vocals; separate boxes, never touch each other.
3. MUD RULE: beat box knob reads DE-BOX; vocal box same knob reads MUD, mud out of vocals; separate boxes, never touch each other.
1. SYMBOLS RULE: treble clef left end + speaking head right end, both straight, same size, above the line above meter boxes, push lights, no eyes/circles/rectangles/names, head never cut off.
2. SYMBOLS RULE: treble clef left end + speaking head right end, both straight, same size, above the line above meter boxes, push lights, no eyes/circles/rectangles/names, head never cut off.
3. SYMBOLS RULE: treble clef left end + speaking head right end, both straight, same size, above the line above meter boxes, push lights, no eyes/circles/rectangles/names, head never cut off.
- FACE/MOTOR: lines/design from v1.0.11 sell copy face (hood only); motor/functions are the newest build and stay. Finish newest design first; idea for 11 later, do not back-port now.
- v1.0.23 SUPERSEDES SYMBOLS RULE (Gutta 2026-12-15): music symbols deleted, he does not want them anymore. Pull v1.0.11 gold design face exact unchanged (lines, setup, lifesaver, knobs, letters); only addition = two little buttons over the meter boxes (BEAT left over IN, VOCAL right over OUT, push lights red = that side muted). Delete all old rogue faces. Keep all functions (stem separation, MUD vocal/DE-BOX beat, vocal air cut). Picture first, show Gutta, no email until he approves. Cousin hold.
- v1.0.23 stability (Gutta 2026-12-15): EQ lines thin idle, build like DAW; vocal mud out, no air between words; stable on song switch/balance, no static breakup (same-rate re-prepare keeps learned state, per-sample level glide, solid mask/air gates); turtle not rabbit — go over a couple times, email only after checks, no design picture needed once face approved.
- Rescue preset LEARN lock (2026-12-15): pick preset = back to A red, LEARN restart red, face knobs zero, only preset setting changes; vocal/beat stem + volume locked untouched separate. LEARN learns that preset, name/color stay locked green, no flip back. Pick another preset = same restart, LEARN again learns new. Da Kitchen same afterwards — PARKED note, do not build Kitchen preset lock until Gutta calls it.


## Rescue v1.0.26 numbers unlock + under-hood boxes (2026-12-15)
- Numbers must NOT lock/stick after unmute. Combined display adds
  vocal+beat; dragging combined moves both boxes half/half,
  preserving each side's work/difference; clamp remainder goes to
  the other box. Never reset to zero on mute/unmute.
- Under the hood (face unchanged, BEAT/VOCAL buttons only):
  Vocals/Bass/Drums/Other internal boxes grouped vocal vs
  instrumental, like his LUNA lines (Vocal, Bass, Drums, Other,
  Vocal, Instrumental; only first vocal unmuted in his test).
- LEARN deep pass caches separation background for replay/bounce.
  Bench honest: deep cache neutral so far, bleed ~-5.7 dB PULL UP,
  not silent, not LUNA-class yet. His LUNA ear is final gate.


## Rescue v1.0.27 (2026-12-15, his LUNA test)
- KNOBS LOCK: combined knobs sit at regular learned numbers, stay put. Solo set writes that box only; unmute returns regular numbers (not solo set, not vocal+beat sum). Supersedes sum display.
- BEAT CLEAN: no tanh saturation/clamp in stem path; combined = original delayed + stem-engine deltas only (residual, beat bit-clean); beat EQ baseline-relative (seeded numbers silent until moved); soft masks, true-second tracker/smoothing; latency 1023 reported truthfully.


## Rescue PRINTER / COPY TAKE knob (Gutta idea, 2026-12-15 ~12:13 AKST — BLUEPRINT ONLY, not this build)
- His words/idea: Bad Take Rescue like a printer/copy — save the take, record another take, compare, keep the better one, like LUNA takes. "That's the rescue right there."
- NOT in v1.0.28 / current build: this build is stem separator only. Do not add, do not break frozen v1.0.11 face + BEAT/VOCAL buttons for this. Future build only when Gutta calls it.
- Design (future): one little knob/button — COPY/PRINT take. Press = save current take (audio + Rescue numbers/stem cache snapshot) as Take 1; record/play again = Take 2; knob flips/compare A-B takes loudness-matched; keep better, trash other. Never lose a take by starting over.
- Rules when built: takes stay separate boxes, numbers per take remembered, switching never resets knobs to zero, beat untouched, session save/restore keeps takes, bounce prints kept take only.

## Rescue copier/printer — update build only (Gutta, 2026-12-15)
Bad Take Rescue future update: printer/copier knob saves/copies a vocal take, record another, keep 2-3 takes, choose better. NOT in stem-separator build — stems first, one thing at a time.

## 22. GUTTA PRECISE CUT law (Gutta, 2026-12-15 night — design v14 approved, built locally + harness pass, Mac CI pending workflow, not shipped/passed)
- **What it is:** simple learning EQ for a two-track or in session; any beat instantly right, carves space so the vocal sits clean. Not beat-making. Kitchen terms (he cooks for a living, chef), quick but delicious, less work. Smart EQ teaches like a producer in the room. No pro-standards/rules box on this one — teacher only says what it had to do, per song.
- **Top rule, built into the dynamics, first thing automatically on every EQ: CUT BEFORE BOOST.** Seven teaching names in order: MUD, BOXY, HARSH (cuts first), then WARMTH, PUNCH, PRESENCE, AIR (season). Names on the face, NOT frequency numbers (no 1K/300K) — the names already teach. LEARN reads the beat, knows when it needs a little mud cut and when it don't, hits the muscle parts; dynamics breathes with the beat. Holds/stands up after it learns and after balance, same as all his plugins.
- **Two sidechains, bus inside the EQ** (most plugins one sidechain + messy bus routing; he don't want that): SC1 VOCAL carves PRESENCE/BOXY when vocal present, SC2 KICK ducks MUD/PUNCH; nothing hooked up, internal band ears still drive it. LUNA aux routing unproven until his LUNA test.
- **Bundle color law:** plugins in a set/bundle must be the same colors, or close to the same — burgundy/dirty-red is NOT it. Precise Cut wears the **same color as FINAL BOSS**: gray design (sample Final Boss's actual gray/black/red palette), **black knobs** like Final Boss, red accents stay where they are. **No yellow circles/rings around knobs** (don't like that color there), no burgundy anywhere.
- **Title law:** gold crown + GUTTA dragged down even/close to the crown (not way high, not uneven); "Precise Cut" in the same red Kitchen script lettering as "aka Da Kitchen", brought down a little smaller and lower so it fits fully inside the box (dope, just was too big/outside the box). Name is GUTTA PRECISE CUT — spell Gutta, never "Gutter" (transcript error).
- **EQ law — 2078:** dots only jumping in the EQ, no yellow line across the top, no name spelled in the dots, no thin lying lines. It needs to look like it's coming from the year **2078** — futuristic dots (glow/depth), truthfully driven by the real EQ/dynamics. Same design/layout stays; only the polish goes future.
- **Controls:** Boss-style small round knob caps sliding side-to-side on a line at the bottom, lines-on-paper — no vertical sliders, no old-school arcade bars. LEVELS IN/OUT like Da Kitchen; meter peak ticks contained inside the meter well, no red line sticking outside. A = original, B = carved, LEARN, BREATHE (dynamics), OUTPUT trim.
- **Producer box:** PRODUCER IN THE ROOM at the bottom, **covered by default** so they can't see inside yet; outside of the cover says **"Class Is In Session"** in the same Kitchen script letters (not Chef's Classes/lessons — he changed his mind). After LEARN they get the option to OPEN it and see what he did; cover him back up anytime. That covered box is the attraction when people see the EQ.
- **Genre presets:** presets are different genre types because the smart ears read what kind of genre/vibe it is through the dynamics; LEARN auto-detects, no preset-picking burden, pill shows the detected genre (e.g. AUTO · GUTTA RAP). **Three genre presets + last one ALL GENRES:** GUTTA R&B, GUTTA RAP, third genre TBD by Gutta (do not invent it), plus GUTTA ALL GENRES so any buyer — classical, jazz, techno, whatever they choose — is covered; it'll notice everything. His people mostly do rap and R&B; All Genres is for everybody else.
- **Remove ALL old stuff:** when a design changes, the old paint/design is gone completely — no remnants left in corners, edges, source, or assets. Quadruple-check (see §15) every render item by item, **corners zoomed** — v10 failed this: old paint left in the right-hand corner top and bottom. Clean corners fully before showing him.
- **Pace law (2026-12-15):** when he's dictating changes, write notes and change NOTHING until he says he's done; then change everything at once. Don't jump forward, don't stray off the blueprint, don't change anything up unless he tells you.
- **State:** design previews v1–v11 only (840×525 from v3); v1 face ugly/rejected, v10 gray Final-Boss colors look good to him except corner paint, v11 = corners cleaned + 2078 dot glow, awaiting his grade. Real editor not yet rebuilt to this face, nothing built/shipped/passed from the previews; his LUNA eye/ear is the final gate. Spec: `~/workspace/gutta-blade-plugin/SPEC-2026-12-15.md`, night notes: `~/workspace/gutta-blade-plugin/NOTES-2026-12-15-night.md`.

## LAW 2026-12-15: Gutta first
All plugins come to Gutta first, nobody else. Never send his stuff to anybody without his permission. Always ask. Anything else unacceptable.

## LAW 2026-12-15 identical set
All plugins identical coordinated kitchen tools design/layout until Gutta decides otherwise.

LAW 2026-12-15 fresh zero: every plugin fresh insert A, all knobs lined up zero off top, LEARN red; LEARN moves, B/green. Check before ship.

LAW 2026-12-16 test behind team: before send, Muse tests on songs behind team claims; compressor right on go, no ifs/buts.

⭐ VERY IMPORTANT future: talk-to-plugin voice in class, answer quiz / tell it moves. Later update, current 4 first.
Read + talk both.
Voice simple yes/no answers.
Voice quiz asks, user answers, wrong -> press OPEN check.
OPEN red till correct answer -> green.
Quiz push answer buttons too, voice optional.
Box black, wrong red, right green.
Quiz A/B all plugins.

CORRECTION 2026-12-16 00:15 AKST: A/B press-answer quiz only on GUTTA PRECISE CUT (EQ) and GUTTA DA PRESSURE COOKER (compression), not all plugins. Learn EQ + compression and Da Kitchen covers everything else. Box stays black after LEARN until answer pressed; wrong = red + press OPEN, right = green. Talk-to-plugin saved for later update.

LEARN TRUTH LAW 2026-12-16: Same song + same preset, mashing LEARN again must land same settings, not totally different. LEARN reads original input, not its own processed output. If it changes every time it is lying. Hold after learn.
All plugins: repeat LEARN same preset (e.g. R&B) returns same numbers. Choosing ALL GENRES lines knobs back to zero/A/red waiting before LEARN.
Repeat LEARN must not cut volume down / restage again.
All plugins: gain staging first, teach it; auto-stage hot beat so it sits right.
Bundle title: Gutta Cooking Lessons. Gain staging first is key lesson; don't buy if don't want learn.
Gutta Cooking Lessons in design, names, commercial video.
Testing 3 times ain't enough; test functions many times before send.
Every function tested 10x apiece, every song, all genres, sidechains included, holding.
Gain staging everything is part of learning, first lesson.
GAIN STAGE. GAIN STAGE. GAIN STAGE. GAIN STAGE. Top focus, force learn.
GUTTA MIXTAPE first plugin worked, never get rid.
MIXTAPE later: music notes background blink dance beat, red/black stays.
MIXTAPE faces change no blink, lights react faces.
Each MIXTAPE face own light mood/tone flash, smart beat read.
MIXTAPE repaint later boombox same background all black red/black notes.
Drop Thu night/Fri morning 12-1, all together if ready, site.
MIXTAPE repaint detail 2026-12-16: red screws in all-black background; boombox itself stays same red/black.
MIXTAPE notes detail 2026-12-16: black/red music notes blink in/out dancing with beat; cool/right = blink on time with beat, off = speed up a little; everything else stays same. Emoji faces do NOT blink — faces change, lights react to each face, each face/mode own light mood/tone/flash, smart beat read.
Launch plan 2026-12-16: site set up by Thursday night 2026-12-17, drop Friday morning 2026-12-18 between 12-1am, all together if ready, at least first plugin out. Nothing live until plugins right in his LUNA + Gutta says go.

- Rescue movie idea 2026-12-16: instead of boat, Gutta walks into studio, puts on apron, somebody in vocal booth, he comes to save them.
- Apron, headphones, desk, fix bad take.
- Throw life raft in studio, no water boat.
- Prices 2026-12-16 B: Precise $125 Cooker $150 bundle $575
- Precise v1.0.4 LUNA works quiz sidechain widen, mud boxy harsh warmth sound alike volume-like need distinct.
- BREATHE must move LEARN quiz.
- Order Rescue Precise Cooker Boss MIXTAPE separate.
- Cooker slow LEARN bass.
- Cooker release cap.
- Rescue LEARN slow stem knobs faster.
- LEARN +4s turtle.
- Boss time untouched.
- 2026-12-16 cousin Precise Cut try copy: no password, no-share block, he can try; Gutta first shares.

## LAW 2026-12-16 18:38-18:46 AKST: real teaching, all plugins
- Teaching in-depth WHY: explain why every move was made (why BREATHE added, why MUD taken out), not just what changed. Telling != teaching.
- Numbers + ranges on EQ (frequency range per band).
- Solo each function like Final Boss: solo whatever is on, check what each function is doing.
- Quiz: no answers on front page. Whatever the question asks about, that answer/number/function fades out while answering; right or wrong it pops back up after and gives the answer + why. Asking a number that's visible on the face is cheating, not teaching.
- Learning optional, plugin still dope without it.
- Scope: Precise/Pressure/Timer full; Rescue Producer-why only, no quiz, face frozen; Final Boss perfect — audit only, no build/timer touch without Gutta explicit; MIXTAPE simple separate, audit only.
- EQ: keep names, range numbers right above names (Jay idea, credit Jay).
- TEACHING STANDARDS 2026-12-16: rocket-engineer: small steps, scaffold, demo not lecture, specific feedback, quiz check, start zero.

## Song recognition law (2026-12-16)
From now on, before any plugin ships, verify song/genre recognition on real songs across genres and start points. Wrong recognition = plugin does not work, even if knob numbers look right.

- Song-first testing (2026-12-17): Gutta sends song, Muse gives supposed numbers, Gutta compares in LUNA. No pictures needed.

## Lego Brain Law (2026-12-18)
Plugins know when bundle plugins are with them, reach out, connect like Legos, stronger together. Final Boss strong alone, holds them, stronger together. Hidden brain/memory under hood always thinking, every function touching.

## Lego Brain Law (2026-12-18)
Plugins know when bundle plugins are with them, reach out, connect like Legos, stronger together. Final Boss strong alone, holds them, stronger together. Hidden brain/memory under hood always thinking, every function touching.
