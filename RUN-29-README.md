# Run #29 — ready-to-commit files for Gutta Radio Ready / Vocal King / Element

**Repo:** https://github.com/Dgutta912/github.com-login-device — branch `main`
**Base:** commit `ccd44c7` (Run #27, the working Element template), with the Run #28
LEARN thresholds already folded in (Radio 4.0 s, Element 3.0 s — see §1).
**User approved:** "Okay let's go" — voice call 2026-11-28 22:22 AKST.
**Prepared:** 2026-11-28/29 by Muse. **No repo edits, commits or pushes were made here.**
These files are ready to commit; committing them on `main` triggers Run #29.

**IMPORTANT — line numbers:** the comparison report's line numbers were inflated
(~1.9×) by the browser's page view. Line references in this README are the
**actual lines in the written files** in this folder, verified by grep/diff.

**IMPORTANT — do NOT commit everything in this folder.** Only the 10 source files
in §2 go into the repo. Do **NOT** upload `apply_run29.py` or the `orig-ccd44c7/`
folder (Radio's originals, kept here only so the edits are reproducible) — they
are not part of the repo and would pollute it.

---

## 1. What Run #29 does (in one paragraph)

Element from Run #27 is kept exactly as it was — it works in LUNA — except its
stale LEARN label and the resize cap the user asked for. Radio Ready and Vocal
King are rebuilt to work like Element: Radio's LEARN is rewritten so a learn
pass moves the real knobs (like Element's) instead of hiding the result in
invisible offsets, and its state is plain APVTS XML again; Vocal King's
latency / bus-layout / parameter / identity divergences are removed. All three
editors are reshaped to Element's near-square portrait shape (Radio and Vocal
were long wide rectangles), open small at ~0.78 scale like Element, and resize
50%–100%. The gold crown stays gold while learning and turns red-and-black
once it has learned. Plugin codes, bundle IDs, manufacturer, formats, AU type,
architectures and deployment target are **unchanged**. The workflow's auval
test is **unchanged** (no file for it is included — it already tests all three
AUs with no `|| true`).

---

## 2. Files to commit (10 files — repo-relative paths)

Get these 10 files onto the Mac first (your assistant will give you the
download), then upload them in **one** commit — see §3.

| # | Repo path (upload to exactly this path) | Lines | What changed |
|---|------------------------------------------|-------|--------------|
| 1 | `Source/PluginProcessor.cpp` (Radio Ready) | 1,068 (orig 1,010) | LEARN rewritten to Element pattern; 4.0 s; plain APVTS state |
| 2 | `Source/PluginProcessor.h` (Radio Ready) | 274 (orig 278) | `learn*Points` members deleted |
| 3 | `Source/PluginEditor.cpp` (Radio Ready) | 1,048 (orig 1,019) | New 800×860 shape; "4 SECONDS"; LISTEN crown |
| 4 | `Source/PluginEditor.h` (Radio Ready) | 176 (orig 173) | `designWidth = 800`, `designHeight = 860` |
| 5 | `vocal-king/Source/PluginProcessor.cpp` (Vocal King) | 753 (orig 665) | Latency removed; stereo-only; modern params; bypass |
| 6 | `vocal-king/Source/PluginProcessor.h` (Vocal King) | 178 (orig 177) | `getName()` → `JucePlugin_Name`; `bypassParam` member |
| 7 | `vocal-king/Source/PluginEditor.cpp` (Vocal King) | 945 (orig 911) | New 800×840 shape; resize/open |
| 8 | `vocal-king/Source/PluginEditor.h` (Vocal King) | 118 (orig 116) | `designWidth = 800`, `designHeight = 840` |
| 9 | `gutta-element/Source/PluginEditor.cpp` (Element) | 947 | LEARN label 3 s; resize max 100% |
| 10 | `gutta-element/Source/PluginProcessor.cpp` (Element) | 717 | LEARN minimum 5.0 s → 3.0 s (both branches) |

---

## 3. Exact GitHub-web commit instructions (one commit → one Run #29)

Do this on the Mac, signed in to GitHub as Dgutta912, in the repo
`Dgutta912/github.com-login-device`, branch `main`:

1. Download the 10 files above to the Mac, keeping their folder structure
   (`Source/…`, `vocal-king/Source/…`, `gutta-element/Source/…`).
2. On GitHub, open the repo, make sure the branch is `main`, click
   **Add file → Upload files**.
3. Drag in the three folders `Source/`, `vocal-king/` and `gutta-element/`
   (or drag all 10 files — GitHub keeps the folder paths). GitHub will show
   each file replacing the existing file at the same path. Check the list:
   exactly the 10 files in §2, nothing else — **not** `apply_run29.py`,
   **not** anything from `orig-ccd44c7/`.
4. Scroll down, set the commit message to exactly:
   `Run #29: Radio + Vocal work like Element, LEARN writes the knobs, crown on Listen, near-square editors 50%-100%`
   Leave "Commit directly to the `main` branch" selected.
5. Click **Commit changes**. That one push triggers **Run #29**
   ("Build Mac Plugins"). Wait ~10 minutes, then check the Actions page:
   https://github.com/Dgutta912/github.com-login-device/actions
   Run #29 must be green. If it goes red, open the failed job log — the
   error names the file and line; do not guess, bring the log back.

**Do not commit the files one at a time** — every push triggers a build, so
10 separate commits would make 10 runs. One commit = one Run #29.

### After the build — verify before downloading
- Artifact `DGUTTA-Plugins-Mac` exists and its size/hash are **different**
  from Run #27 (19,047,021 bytes, sha256 `3e1f22e2…`) and Run #28
  (19,047,040 bytes, sha256 `820e5459…`). Same size/hash = same build.
- The artifact must contain all six files: Radio Ready, Vocal King and
  Element, each `.vst3` + `.component`.

---

## 4. File-by-file changes

### 4.1 Radio Ready — `Source/PluginProcessor.cpp` + `.h` (the big one)

**LEARN rewritten to Element's pattern** (report §3.4/§4.1):
- Threshold **10.0 s → 4.0 s in all three finalize branches** (new L386
  button-again, L395 transport-stop, L469 silence-timeout — the silence
  branch is kept). This matches Run #28's processor change.
- `finalizeLearn` (new L523+): the hidden `learnCleanPoints /
  learnAirPoints / learnLoudPoints` mechanism is **deleted**. The same mud/air
  deltas (max 35 pts, deadband 1.5 dB) and the same loudness projection
  (gain ±8 dB, makeup = 18·loud01², target from the `learnTarget` selector
  −14 / −13 / −16 LUFS) are now written to the **real knobs via
  `setValueNotifyingHost`** (new L595/599/603, normalised 0–1, clamped
  0–100). **The knobs now visibly move** — a learn pass is no longer invisible.
  Loud: the desired *effective* Loud is written, so the live Listen
  correction is subtracted before writing the knob (no double-counting).
- `learn*Points` members deleted from `PluginProcessor.h` (orig L236–238)
  and removed from `processBlock` (knob + Listen correction only) and from
  the `runAnalysis` AUTO readouts (Listen correction only). The Listen
  auto-corrections themselves are **untouched**.
- `prepareToPlay`: learned-status inference from the old points removed;
  status is now 0 on load. Consequence (see §6): after a session reload the
  crown starts gold, like Element — the learned values live in the knobs.
- **State is plain APVTS XML again**, like Element: `getStateInformation`
  writes plain APVTS XML only (new L959–968). `setStateInformation` accepts
  plain APVTS XML **and** tolerates the old `GuttaRadioReadyState` wrapper
  (new L970+, wrapper check L1021): its APVTS child is restored, its
  `<Learn>` clean/air/loud points are folded into the real knobs via
  `setValueNotifyingHost`, and measured/target LUFS + applied status
  (→ status 2, crown red/black) are restored. Approximation, documented in
  the code: old loud points are added straight to the knob assuming the
  Listen correction is 0 at load time (true in practice), so the session
  sounds as it did.
- **Not changed:** plugin code `Dgr1`, bundle ID, manufacturer `Dgt9`,
  stereo-only bus layout, latency 0.

### 4.2 Radio Ready — `Source/PluginEditor.cpp` + `.h`

- **New shape (user 22:23 AKST — "change the shape to Element instead of a
  long rectangular, make it like a long, almost like a square"):** design
  **800 × 860** (0.93:1, near-square, Element-like) instead of 940 × 640
  (1.47:1). `designWidth = 800`, `designHeight = 860` (`PluginEditor.h`
  L108–109). The old numbers (940×640, 733×499 opening) appear nowhere.
- **Resize 50%–100%:** `setResizeLimits (400, 430, 800, 860)`, aspect locked
  to 800/860 via `getConstrainer()->setFixedAspectRatio` (new L824–826).
- **Opens like Element:** `setSize (624, 671)` — ~0.78 scale (L827).
- **Reflowed layout** (`layoutContent`, new L997+), vertical stack, all
  25 controls verified inside 800×860 with **zero overlaps**: header y12–64;
  EQ curve (16,72,500,220) + meters (532,72,252,220); knobs row 1
  CLEAN/PUNCH/AIR y312–440, row 2 POCKET/LOUD y452–570 + Pocket panel
  (500,448,284,122); trims + LISTEN crown (390,604,230,52) + bypass
  (636,604,148,52); readout row y676; LEARN crown (28,708,260,52) + target
  selector; learn status line (28,784,756,36). Paint panels updated to match.
  Every original control is present (5 knobs, Input/Output trims, Listen
  crown, Learn crown, bypass, EQ curve, meters, Pocket panel, target
  selector, status/readout labels).
- **LEARN label:** "PLAY AT LEAST 10 SECONDS" → **"PLAY AT LEAST 4 SECONDS"**
  (new L902).
- **LISTEN button is now a crown too** (user 22:21 AKST — "the listen button
  is plain it's not a crown", "the only difference the button supposed to be
  shaped like a crown"): `listenButton.setComponentID ("crownListen")`
  (new L748–749); `drawToggleButton` routes `"crownLearn" || "crownListen"`
  to the **same shared `drawCrownButton`, unchanged** (new L292–295).
  `listenButton.repaint()` added while listening (new L923–924) so its halo
  pulses. **Open decision — see §6:** the crown drawing hardcodes "LEARN"
  on the band, so the LISTEN crown's band also reads LEARN (its own text
  "LISTEN - AUTO" rides beside the crown), and it shares the `learnFinished`
  flag, so it turns red/black after a LEARN pass lands.

### 4.3 Vocal King — `vocal-king/Source/PluginProcessor.cpp` + `.h`

(report §3.1–3.3, §4.2)
- **Latency removed:** `setLatencySamples (1024)` deleted (orig L143 → new
  L190–194, with a comment: removed for Run #29 to match Element's 0
  latency; re-add only if the pitch-shifter delay is measured). The
  pitch-shifter DSP itself is untouched. The 1024-sample window was never
  proven to be the true signal delay, so it was removed, not kept.
- **Bus layout stereo-only:** `isBusesLayoutSupported` (orig L148–156,
  mono OR stereo) → new L199–205: `in == stereo && out == stereo`,
  Element's exact form.
- **Parameters rewritten, Element style:** `createParameterLayout` (orig
  L69–110 → new L70–140): every parameter now `juce::ParameterID("…", 1)` +
  `NormalisableRange` + attributes. Order, IDs, display names, ranges and
  defaults verified exact against the original: cleanup 40, tune 60, key
  Choice C…B default 9 (A), scale Major/Minor/Chromatic default 1 (Minor),
  retune 70, tone 50, dynamics 45, space 25, auto true, output 0
  (−24…+12, "dB"), learn false. Floats use 0.1 interval, "%" labels.
- **APVTS state name:** `"PARAMS"` → `"PARAMETERS"` (new L54).
  Old-state tolerance **implemented**: `setStateInformation` (new L725–750)
  accepts `"PARAMS"` XML and re-roots its values under `"PARAMETERS"`;
  bypass keeps its default (off) in old state. **Preset break is therefore
  avoided for values; only the new bypass param has no old value.**
- **Identity:** `getName()` (orig L49, hard-coded `"Gutta Vocal King"`) →
  `return JucePlugin_Name;` (new L49, `PluginProcessor.h`).
- **Bypass added:** `bypass` bool appended **LAST** in the layout (new
  L133–135, so existing automation order does not shift), fetched in the
  constructor (new L67), member in the header (new L112). Early-return in
  `processBlock` (new L439–458, Element pattern): audio passes through
  untouched, input peak is published into Vocal's actual meter (`outPeak`,
  via its existing compare-exchange loop). Vocal has no input/output level
  arrays and no gain-reduction meter member, so there is no GR value to
  zero — noted in a code comment.
- **LEARN untouched:** still 3.0 s, still writes real params via
  `setValueNotifyingHost` (cleanup/tone/dynamics/space). **No LUFS target
  added** — deliberate design decision (report §4.2 item 2): Vocal LEARN
  sets tone/dynamics/space/cleanup starting points, with no LUFS
  measurement.
- **Not changed:** plugin code `Dgv1`, bundle ID, manufacturer `Dgt9`,
  FORMATS, AU type, architectures, deployment target, VST3 categories,
  `getTailLengthSeconds()` 1.2 (reverb tail kept).

### 4.4 Vocal King — `vocal-king/Source/PluginEditor.cpp` + `.h`

- **New shape (same user instruction as Radio):** design **800 × 840**
  (0.95:1, near-square) instead of 880 × 628. `designWidth = 800`,
  `designHeight = 840` (`PluginEditor.h` L49–50). The old numbers
  (880×628, 686×490 opening, 1320×942 limits) appear nowhere in code except
  two "was …" history comments.
- **Resize 50%–100%:** 400×420 → 800×840, aspect locked to 800/840 via
  `getConstrainer()->setFixedAspectRatio` (Element's exact pattern).
- **Opens like Element:** `setSize (624, 655)` — ~0.78 scale.
- **Reflowed vertical stack**, all panels 12 px apart, every control's
  bounds verified inside 800×840 with no overlaps (one real overlap found
  and fixed during checking — the centre-note rect vs AUTO MIX):
  header 0–84; EQ panel {14,84,560,236} + meter panel {586,84,200,236}
  (Tone EQ curve 408×200, PeakMeter 180×216); knob row A {14,332,772,160}
  CLEANUP/TUNE/RETUNE; row B {14,504,772,160} DYNAMICS/SPACE/OUTPUT
  (cells 257 px wide, knobs larger than the old six-across row); control
  panel {14,676,772,100}: row 1 KEY/SCALE/AUTO MIX, row 2 crown LEARN
  (176×36) + status label (564 px); readout {14,788,772,28}; bottom margin
  24 px. KEY/SCALE boxes narrowed slightly (104→88, 136→120 — longest scale
  "Chromatic" still fits) to clear the "SOFT CEILING -1 dB" note.
- **Crown verified intact:** `learnButton.setComponentID ("crownLearn")`
  (new L606), `startTimerHz (30)` (L627), `consumeLearnAutoFinalized()`
  (L839), `learnFinished = (learnStatus == 2)` (L891), "SING AT LEAST
  3 SECONDS" unchanged. Crown drawing untouched.

### 4.5 Element — `gutta-element/Source/PluginEditor.cpp` + `PluginProcessor.cpp`

The working plugin, preserved — only the two named exceptions:
- **LEARN label:** "PLAY AT LEAST 5 SECONDS" → **"PLAY AT LEAST 3 SECONDS"**
  (editor L775). The processor already accepts 3 s since Run #28; the label
  was stale.
- **LEARN minimum:** 5.0 s → **3.0 s in both finalize branches** of
  `updateLearn` (processor L172 button-again, L175 transport-stop; plus a
  comment-only fix at L127, "~5 s" → "~3 s"). This matches Run #28 on main,
  so the file is self-consistent either way.
- **Resize max capped at 100%:** `setSizeLimits` and `setResizeLimits`
  max changed from `design * 3 / 2` to `design` (editor L928–929, L933–934;
  comment L915 "50%-150%" → "50%-100%"). Full limits now 360×474 → 720×948.
  Kept: `setResizable (true, false)` (L921), fixed aspect ratio,
  `setSize (562, 739)` (L938) — Element still opens at ~0.78 scale.
- **Everything else untouched and verified:** no CMakeLists, bundle ID,
  plugin code `Dge1`, bus layout, latency, parameters, DSP chain, LEARN
  measurement/finalize logic beyond the threshold, state format, or crown
  drawing. `learnButton.setComponentID ("crownLearn")` (L705),
  `learnFinished = (learnStatus == 2)` (L793), whole
  `crownlearn::drawCrownButton` intact.
- Diff of each written file vs its ccd44c7 original shows **only** the lines
  listed above. No `>= 5.0`, no `"5 SECONDS"`, no `* 3) / 2` remain. The only
  remaining `5.0` is the unrelated limiter default `5.0f` (L61).

---

## 5. New design sizes — summary

| Plugin | Design (was) | Aspect (was) | Resize 50%–100% | Opens (~0.78) |
|--------|--------------|--------------|-----------------|---------------|
| Radio Ready | **800×860** (was 940×640) | 0.93:1 (was 1.47:1) | 400×430 → 800×860 | **624×671** |
| Vocal King | **800×840** (was 880×628) | 0.95:1 (was 1.40:1) | 400×420 → 800×840 | **624×655** |
| Element | **720×948** (unchanged) | 0.76:1 | 360×474 → 720×948 | **562×739** |

Radio and Vocal are now Element-like: taller, near-square / portrait-ish,
not long wide rectangles. Element's shape is unchanged.

**Crown behaviour, all three:** gold while idle or learning (pulsing red
halo while it listens); the moment a learn pass has been applied it turns
**red-and-black**. User's words, 22:22 AKST: "when it's learning it stay gold
but when it figure it out and it's learned it turns red and black." Press
crown → status 1, gold, pulsing halo, timer counting; play ≥ threshold
(4 s Radio / 3 s Vocal / 3 s Element) → press again or stop transport →
status 2, crown red/black, knobs moved, "LEARN SET" label; play less than
the threshold → status 3, "TOO SHORT" label with the correct seconds
(4 / 3 / 3).

---

## 6. What could NOT be fully verified, and open decisions

Read this before calling Run #29 done. Nothing below blocks the commit —
the GitHub build is the compile check for all of it.

1. **Not compiled.** There is no JUCE toolchain on this machine. Files were
   verified by exact-match edits, full diffs vs the ccd44c7 originals, brace/
   paren/bracket balance, and layout math only. If the GitHub build goes red,
   the job log names the file and line — bring it back, don't guess.
2. **LISTEN crown band reads "LEARN".** The shared crown drawing hardcodes
   "LEARN" on the band, so Radio's LISTEN crown also shows LEARN on the band
   (its own text "LISTEN - AUTO" rides beside the crown). It also shares the
   `learnFinished` flag, so it turns red/black after a LEARN pass lands, and
   shows the learning state whenever Listen is on. Fixing the band text
   would require parameterising the shared crown drawing — deliberately not
   done here. **Decision needed from the user:** keep it as-is (crown shape
   was the ask), or change the band text for Listen in a follow-up.
3. **Radio crown starts gold after a session reload.** Inherent to the
   Element plain-APVTS pattern: the learned values are in the knobs, the
   "applied" flag is not persisted in new saves (old saves do restore it
   via the legacy wrapper path, §4.1). The sound is correct; only the
   crown colour on reload is gold instead of red/black until the next
   learn pass.
4. **Vocal centre-note width is an estimate** (~231 px at 9.5 pt in a 240 px
   rect). Worth a visual glance at 100% in the Standalone build; if it ever
   clips, drop the font to 9 pt.
5. **Vocal LEARN has no LUFS target** (deliberate — §4.3). If the user wants
   Vocal LEARN to aim at −14 LUFS like Element's, that measurement has to be
   added; as written it sets tone/dynamics/space/cleanup starting points.
6. **The AU rejection itself is most likely Mac-side, not code** (report §5):
   `Dgr1`/`Dgv1` have existed since Runs #11–13 and can stay cached as
   failed, while new code `Dge1` registered cleanly. The code fixes above
   remove every known AU-risk divergence, but they do not by themselves
   clear a stale cache. **Do §7 on the Mac before calling Run #29 good.**

---

## 7. Mac-side steps — do these with the Run #29 install (report §4.3)

On the Mac, quit LUNA first, then in Terminal:

```
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"Gutta Radio Ready.component"
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"Gutta Vocal King.component"
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"Gutta Element.component"
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"Gutta Radio Ready.vst3"
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"Gutta Vocal King.vst3"
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"Gutta Element.vst3"
rm ~/Library/Caches/AudioUnitCache/com.apple.audiounits.cache ~/Library/Caches/AudioUnitCache/com.apple.audiounits.sandboxed.cache
killall -9 AudioComponentRegistrar
rm ~/Library/Application\ Support/Universal\ Audio/workspace/plugin_cache/AUPlug-Ins.json
auval -v aufx Dgr1 Dgt9
auval -v aufx Dgv1 Dgt9
auval -v aufx Dge1 Dgt9
```

Then relaunch LUNA and use Plug-In Manager → New Plug-Ins / Rescan All.

**Acceptance test for Run #29 (all must pass):**
1. `auval` ends **"AU VALIDATION SUCCEEDED"** for Dgr1, Dgv1 **and** Dge1
   on the Mac.
2. Plug-In Manager shows all three as **scanned, not rejected**.
3. Each plugin **opens on a track and passes audio** (appearing in the list
   is not enough — Element "worked" in that sense before).
4. LEARN on each: press crown → gold/pulsing → play ≥ threshold → crown
   red/black, **knobs visibly move**, "LEARN SET" shows.
5. Each editor opens small (~0.78 scale), drags **50% → 100%** and back,
   face undistorted.
6. Radio LISTEN button is crown-shaped, gold while listening.

If auval on the Mac fails for Dgr1/Dgv1 while Dge1 passes, the auval error
text — not another blind rebuild — is the next thing to fix.

---

## 8. What was deliberately NOT changed

- Plugin codes `Dgr1` / `Dgv1` / `Dge1`, manufacturer `Dgt9`, bundle IDs,
  `FORMATS` VST3 AU Standalone, `AU_MAIN_TYPE` aufx, architectures
  `arm64;x86_64`, deployment target 10.13.
- `.github/workflows/build-macos.yml` — no change needed; it already
  auval-tests all three with no `|| true`. No workflow file is included here.
- Vocal King's VST3 category (`Fx Dynamics Eq`) and reverb tail (1.2 s) —
  cosmetic / real tail, not rejection causes.
- Radio's POCKET stage (`processBlock`, verified wired at ccd44c7) and the
  Listen auto-corrections — untouched.
- Element's working code, except the two items in §4.5.

---

## 9. Sources

- Comparison report (base for all changes):
  `~/workspace/goals/plugin-completion/hidden_files/element-vs-others-compare.md`
  (§3.4 LEARN, §4.1 Radio, §4.2 Vocal, §8 Run #29 checklist).
- Source fetched at commit `ccd44c7` via raw GitHub URLs, verified by diff
  against the written files. (The report's line numbers were browser-inflated;
  the line numbers in §4 above are the real file lines.)
- User instructions, voice call 2026-11-28: Run #29 not #28 ("29 is going to
  be right"); crown/LEARN must work on all three; resizable 50%–100%; open
  like Element #27; must work and not be rejected again; LISTEN button must
  be crown-shaped, not plain (22:21 AKST); reshape to Element, near-square
  not a long rectangle (22:23 AKST); crown stays gold while learning, turns
  red-and-black once learned (22:22 AKST); "Okay let's go. Dope." (22:22 AKST).
