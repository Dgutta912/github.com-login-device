#!/bin/sh
# FACE EXACT grep: must return 0 hits (Gutta, 2026-12-27).
# Blueprint, wire knobs only: face image + pictured knob disc pixels
# rotated are the only moving pixels allowed, every box. No EQ line, meters,
# teach/badge text, captions — nothing added.
cd "$(dirname "$0")/.." || exit 2
hits=$(grep -nE "repaint|fillRect|fillRoundedRectangle|drawRoundedRectangle|drawText|drawFittedText|strokePath|fillPath|fillEllipse|drawEllipse|addCentredArc|setColour|tinted|eqGrid|EQ_CURVE|ffe08a|255, ?224|d\.line\(|d\.text\(|rounded_rectangle|button_img" \
  Source/PluginEditor.cpp Source/PluginEditor.h tools/render_proof.py)
if [ -n "$hits" ]; then echo "$hits"; echo "FAIL: face-exact violation found"; exit 1; fi
echo "PASS: face-exact grep = 0 hits"
