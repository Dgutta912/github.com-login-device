#!/bin/sh
# ZERO DRAWING (Gutta 2026-12-28): plate pixels only, static. Invisible wire only.
# Ban every paint/draw/repaint/brighten path except the ONE editor paint
# that draws his exact plate once. Knob/Btn/OutSlider paint bodies are empty.
cd "$(dirname "$0")/.." || exit 2
hits=$(grep -nE "fillRect|fillRoundedRectangle|drawRoundedRectangle|drawText|drawFittedText|strokePath|fillPath|fillEllipse|drawEllipse|addCentredArc|setColour|tinted|reduceClipRegion|addTransform|getClippedImage|createCopy|lightNative|picturedLit|stateFn|afterClick|repaint|drawFn|OutValue|drawTeach|drawPreset|eqGrid|EQ_CURVE" \
  Source/PluginEditor.cpp Source/PluginEditor.h | grep -v "^[^:]*:[0-9]*: *//" || true)
if [ -n "$hits" ]; then echo "$hits"; echo "FAIL: drawing over plate found"; exit 1; fi
n=$(grep -c "drawImage" Source/PluginEditor.cpp Source/PluginEditor.h | awk -F: '{t+=$NF} END{print t}')
if [ "$n" != "1" ]; then echo "FAIL: drawImage count=$n, must be exactly 1 (plate once)"; exit 1; fi
grep -q "g.drawImage(face,getLocalBounds().toFloat());" Source/PluginEditor.cpp || { echo "FAIL: plate draw line changed"; exit 1; }
grep -q "void paint(juce::Graphics&) override {}" Source/PluginEditor.h || { echo "FAIL: knob paint not empty"; exit 1; }
grep -q "void paintButton(juce::Graphics&,bool,bool) override {}" Source/PluginEditor.h || { echo "FAIL: button paint not empty"; exit 1; }
echo "PASS: zero drawing — 1 plate drawImage, knob/button/slider paint empty, no repaint/brighten/clip/transform"
