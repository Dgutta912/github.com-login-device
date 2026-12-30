# MASTER AI native rebuild v3.8.0 (NOT passed until Gutta grades in LUNA)

Native face matching his 33098 layout/sections/labels/red-black colors, built with native widgets only. No background image/PNG/JPG embedded or
drawn anywhere. Native juce::Slider / juce::Label / juce::ToggleButton bound
via APVTS SliderAttachment/ButtonAttachment. Real sample-by-sample DSP in
PluginProcessor::processBlock using juce::dsp IIR filters.

Sections/params:
- EQ: Low Cut 20-300 Hz (32), Air Shelf 0..+6 dB @12 kHz (0), Hi Cut 8-20 kHz (16.2k)
- Compressor: Threshold -40..0 dB (-16.2), Ratio 1-10 (2.1), Attack 1-100 ms (25),
  Release 10-500 ms (180), Makeup 0-12 dB (0)
- Drive: Amount 0-100% (24), Mix 0-100% (40), tanh saturation
- Width: Stereo Width 0-200% (100), Mono Crossover 20-300 Hz (128, lows mono)
- Limiter: Threshold -20..0 dB (-4.2), Ceiling -3..0 dB (-1.0), Release 10-500 ms (120)
- Bypass toggle (true bypass, buffer untouched)

Gates:
- tools/check_dsp_gate.py — pre-compile; fails on empty/clear-only processBlock,
  drawImage editor, missing SliderAttachment/AudioParameterFloat, embedded assets.
- .github/workflows/master-ai-native-mac.yml — gate -> build VST3 only ->
  audio tests -> exactly-1-VST3/0 AU/0 AAX -> pluginval strictness 5 -> upload.
  No continue-on-error; upload only if all prior steps pass. No AU, so no auval.

Old picture build untouched in ~/workspace/master-ai-plugin/.
Not passed until Gutta grades this exact build in his LUNA. No press/send/charge done.

Face v3.7: header input/output/bypass/preset, live spectrum/neural/metrics/stereo panels, 6 sections (AI Calibration, EQ, Dynamics, Drive, Width, Limiter), every pictured knob/slider/button/combo bound to real DSP. Learned %/crest/correlation/meters computed live from audio, not static. Proof: proof/master-ai-face-proof.mp4 (122 frames, every knob swept + toggles/combos).

## v3.8.0 (NOT passed until Gutta grades exact build in LUNA)
Gutta grade v3.7: plain but works, knobs audible, LEARN not seen.
- Opens clean DEFAULT: every knob zero, pointers lined straight up, LEARN 0%.
- Big LEARN button top + DEFAULT button next to it. Mash LEARN -> armed ->
  play -> 25 s measured analysis (RMS/peak/crest/bass-mid-high/side) ->
  knobs turn during play to measured numbers blended toward chosen preset
  style (65% measured / 35% preset), teach-why box shows measured + why.
- Presets Clean/Modern/Loud/Warm: click moves every knob + sound immediately,
  each own tone (measured RMS distinct in tests). DEFAULT zeroes knobs,
  keeps preset as LEARN target.
- Width level-matched: wider not louder (side/mid moves, total RMS held).
- Cleaner: 4x oversampled anti-aliased drive/soft-clip, soft-knee smoothed
  comp, smoothed EQ, soft ceiling approach (never exceeds ceiling).
- Clearer knobs: big white/orange pointer, thick arc from zero, ticks,
  bigger labels + unit readouts. Limiter meter raised clear of knobs,
  Tube/Tape clear of Drive knob.
- Proof: proof/master-ai-learn-proof.mp4 (148 frames: default zero ->
  presets -> DEFAULT -> LEARN armed -> 25 s learning -> learned/teach ->
  knob sweeps), learn-default-full.png, learn-learned-full.png, zooms.
- Tests: ALL AUDIO TESTS PASS incl. learn/preset/default/width level-match.
