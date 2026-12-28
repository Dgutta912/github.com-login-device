#!/bin/sh
# FACE EXACT grep: must return 0 hits (Gutta, 2026-12-27).
# Blueprint, wire knobs only: face image + pictured knob disc pixels
# rotated are the only moving pixels allowed, every box. No EQ line, meters,
# teach/badge text, captions — nothing added.
cd "$(dirname "$0")/.." || exit 2
files="Source/PluginEditor.cpp Source/PluginEditor.h"
[ -f tools/render_proof.py ] && files="$files tools/render_proof.py"
hits=$(grep -nE "fillRect|fillRoundedRectangle|drawRoundedRectangle|drawText|drawFittedText|strokePath|fillPath|fillEllipse|drawEllipse|addCentredArc|setColour|tinted|eqGrid|EQ_CURVE|ffe08a|255, ?224|d\.line\(|d\.text\(|rounded_rectangle|button_img" \
  $files)
if [ -n "$hits" ]; then echo "$hits"; echo "FAIL: face-exact violation found"; exit 1; fi
# repaint allowed ONLY on the afterClick button-light refresh line
# (JUCE-required to show pictured button light change; no timer,
# no face repaint). Exactly that one line, nothing else.
rp=$(grep -n "repaint" Source/PluginEditor.cpp Source/PluginEditor.h | grep -v "afterClick" || true)
if [ -n "$rp" ]; then echo "$rp"; echo "FAIL: repaint outside JUCE-required button-light refresh"; exit 1; fi
rpc=$(grep -n "repaint" Source/PluginEditor.cpp Source/PluginEditor.h | wc -l | tr -d ' ')
if [ "$rpc" -gt 1 ]; then echo "FAIL: repaint count $rpc > 1 button-light refresh line"; exit 1; fi
echo "PASS: face-exact grep = 0 hits"
