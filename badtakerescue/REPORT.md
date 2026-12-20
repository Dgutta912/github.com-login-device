# Rescue exact-face fix 2026-12-20
One plugin only. Art byte-identical sha256 cf53dc6b1b9454b46a923efb729200c2ad9fe39bdc1b3fc8416a2107cb671e0f.
Removed thick red center pointers, gold center dots, drag red ellipse, black number boxes, waveform red/white outlines, LEARN thick ring/glow, preset red outline.
Now: thin short red segment inside gold ring + small tick (his baked upper-right tick kept), plain gold numbers on face-matched ground, A gold lit / B red lit (inactive dim gold), thin white before / thin red after on dark, thin gold LEARN arc only while learning.
DSP/processor/brain untouched (BundleHandshake/CanonicalMeasure/SmartEarTempoKey in processor header).
Render eye-checked: render-exact.png (Clean 0.0 De-Box -4.2 Clear 0.1 Level 0.0, A lit).
Bench limit: render mock + source edit, not CI/LUNA built. Gutta LUNA grade final.
Nothing sent/shared/emailed. No other plugins.

## Stem boxes back 2026-12-20
VOCAL green / BEAT red small pills centre under waveforms, gold border, latch lit until clicked again (StemLatch canonical). Click engages stems + B. Knobs show/write vocal column vocal-only, beat column beat-only, combined both/neither (difference preserved) — each numbers remembered in vocal*/beat* params. STEMS % ~seconds / READY centre label from stemProgressUi/stemEtaUi (agree, ready 100/0 in processor). Processor stem separation/mute/no-bleed logic untouched existing. Bench: stem latch logic 5/5 PASS, render-stem-boxes.png eye-checked VOCAL lit green BEAT dark. Art byte-identical cf53dc6b... Limit: bench/render, not CI/LUNA; first-play lock/no-bleed LUNA grade owed.

## Stem design + glitch fix 2026-12-20
His exact design shared_image_2_tfxw.jpg installed byte-identical sha256 f05e2f7a25651a745f019f4c5af351f059a2af64be853cb039f3dfb2cc9d01df (Resources/face-canonical-gutta.jpg). Top VOC/BEAT/DRM/BAS/OTH/GTR + side BEAT/VOCAL all live StemLatch doors (togglePill/toggleBeat/toggleVocal, canonical, latch until clicked again, sub cut/re-add completes group, side=pill same selection). Off boxes not painted (his art exact); lit VOC/VOCAL green, BEAT/subs red. ZERO pictured live (zeroRequest). Knob glow line thick red aligned 27deg/unit inside gold ring, red +numbers (1.3/2.4/0.9/0.5 render), preset/A gold/B orange, red BEFORE/green AFTER, IN/OUT meters, STEMS %/READY. Knobs show/write vocal/beat/combined columns remembered (drag/wheel/double-click routed).
Bench: stem latch 380/380 PASS (10 reps, every pill/side/sub/column). Render render-stem-design.png eye-checked VOC+DRM+VOCAL lit.
Glitch (LUNA numbers right, song jumping tap-tap): audio-thread CPU cuts, DSP/numbers untouched — (1) per-sample gp() string param lookups 8x/sample in stem pass2 hoisted to zeroKnobs once/block; (2) sin/cos/sin per sample in settled A/B output skipped; (3) editor full-face repaint 30->15Hz + level signature quantized. Smooth bench PASS x10 (gain-walk max step <= raw sine +5%, no tap steps). Latency claim check: updateReportedLatency lat=0 constant setLatencySamples(0), no lookahead/delay line in RescueDSP — NO LATENCY on face truthful (reported 0 samples; filters phase only).
Limit: bench/render/source only, not CI/LUNA built. If tap-tap persists in LUNA, next suspect stem separation worker CPU on 2017 Air / buffer size — Gutta grade final. Nothing sent.
