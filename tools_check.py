# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
import pathlib, hashlib
root=pathlib.Path(__file__).parent
src="".join(p.read_text() for p in (root/"source").glob("*"))
for need in ["AudioProcessorValueTreeState apvts","sliceLen","cutoff","freeze",
 "prepareToPlay","designFIRLowpassWindowMethod","SliderAttachment","ButtonAttachment",
 "startLearn","maybeChunkTranscribe",
 "whisper_full","CaptionBox","pendingWordsClear","const float side",
 # Native widgets only, no background image (2026-12-29 litmus):
 "juce::Slider","juce::TextButton","juce::Label","DEFAULT","defaultButton",
 # All pictured effects in and different, only DOUBLE doubles:
 "fireMove","fxSample","addMark","eraseMarkAt","REVERSE","THROWBACK",
 "CLASS IS IN SESSION","painted","dladdr"]:
    assert need in src, need
for banned in ["setAlpha (0","WaveformOverlay","waveform.toBack","drawEllipse",
 # Drawing is purge: no invented shapes/text over plate. Pictured
 # pixels only may move/light (cap disc, dim/bright clipped rects).
 "swapFace","liveFace","drawFaceRegion","rotatedIndicator",
 "cleanPatch","indicator","interpolatedWith",
 "inpaint","drawEllipse","drawLine","drawText","drawImage","BinaryData::","InvisibleSlider"]:
    assert banned not in src, banned
proc=(root/"source/PluginProcessor.cpp").read_text()
body=proc.split("processBlock (juce::AudioBuffer")[1].split("getStateInformation")[0]
for banned in ["new ","make_unique","push_back","getRawParameterValue","getParameter (",".assign","resize"]:
    assert banned not in body, banned
# Face asset kept on disk untouched, NOT embedded (native-widget law).
# Spec-derived regressions for v1.1.0 picture grade faults:
proc_src=(root/"source/PluginProcessor.cpp").read_text()
assert '"B Effected", false' in proc_src          # pictured A dry at open
assert proc_src.index("dladdr") < proc_src.index("GUTTA_SLICER_MODEL")  # bundle model first
assert "pendingFires" in proc_src                  # same-block marks queue
assert "restoringState" in proc_src                # preset restore guard
cmake=(root/"CMakeLists.txt").read_text()
assert "VERSION 1.2.1" in cmake and "ggml-base.en-q5_1.bin" in cmake
assert "Producer in the room" not in src and "PRODUCER" not in src
print("fresh native-widget+effects check PASS (counts not proof)")
# DO NOT TOUCH
