#!/usr/bin/env python3
"""Pre-compile DSP gate. Fails the build if this is a picture shell.

Fails when:
 - PluginProcessor::processBlock is missing, empty, or clear-only
 - processBlock never modifies the audio buffer / no juce::dsp use
 - no AudioParameterFloat parameters exist
 - PluginEditor draws an image (drawImage/ImageCache/BinaryData) at all
   (native-rebuild law: NO background image), or has no SliderAttachment
 - CMake embeds binary data / image assets
Usage: check_dsp_gate.py [repo_root]
"""
import re
import sys
from pathlib import Path

root = Path(sys.argv[1] if len(sys.argv) > 1 else ".").resolve()
errors = []


def read(rel):
    p = root / rel
    if not p.exists():
        errors.append(f"MISSING {rel}")
        return ""
    return p.read_text(errors="replace")


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    return re.sub(r"//[^\n]*", "", src)


proc = strip_comments(read("source/PluginProcessor.cpp"))
editor = strip_comments(read("source/PluginEditor.cpp")) + strip_comments(read("source/PluginEditor.h"))
cmake = re.sub(r"#[^\n]*", "", read("CMakeLists.txt"))  # strip CMake comments

# --- processBlock body (brace matched) ---
m = re.search(r"::processBlock\s*\([^)]*\)\s*\{", proc)
if not m:
    errors.append("processBlock not found in PluginProcessor.cpp")
    body = ""
else:
    i, depth = m.end(), 1
    while i < len(proc) and depth:
        depth += {"{": 1, "}": -1}.get(proc[i], 0)
        i += 1
    body = proc[m.end():i - 1]

body_nospace = re.sub(r"\s+", "", body)
if len(body_nospace) < 200:
    errors.append(f"processBlock body too small ({len(body_nospace)} chars) - empty/stub shell")
if re.fullmatch(r"(ScopedNoDenormals\w*;?)?(buffer\.clear\(\);?)?(return;)?", body_nospace):
    errors.append("processBlock is clear-only / no-op shell")
modifies = re.search(
    r"(data\[\w+\]\[\w+\]\s*=|buffer\.setSample|getWritePointer|processSample|"
    r"channelData\[\w+\]\s*=|\.process\s*\()", body)
if not modifies:
    errors.append("processBlock never modifies the audio buffer")
if "juce::dsp" not in proc and "dsp::" not in proc:
    errors.append("no juce::dsp usage in PluginProcessor.cpp")
if "AudioParameterFloat" not in proc:
    errors.append("no AudioParameterFloat parameters in PluginProcessor.cpp")

# --- editor: native widgets, attachments, no image ---
if re.search(r"drawImage|ImageCache|BinaryData|getFromMemory", editor):
    errors.append("PluginEditor draws an image (drawImage/ImageCache/BinaryData) - picture shell")
if "SliderAttachment" not in editor:
    errors.append("PluginEditor has no SliderAttachment - knobs not bound to parameters")
for widget in ("Slider", "Label", "ToggleButton"):
    if widget not in editor:
        errors.append(f"PluginEditor missing native juce::{widget}")

# --- CMake: no embedded assets ---
if "juce_add_binary_data" in cmake:
    errors.append("CMakeLists uses juce_add_binary_data - embedded asset shell")
if re.search(r"\.(png|jpe?g|gif|bmp)\b", cmake, re.I):
    errors.append("CMakeLists references an image asset")
if "juce::juce_dsp" not in cmake:
    errors.append("CMakeLists does not link juce::juce_dsp")

if errors:
    print("DSP GATE: FAIL")
    for e in errors:
        print(" -", e)
    sys.exit(1)
print(f"DSP GATE: PASS (processBlock {len(body_nospace)} chars, buffer modified, "
      "juce::dsp + AudioParameterFloat present, SliderAttachment present, no image)")
