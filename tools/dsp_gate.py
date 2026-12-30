#!/usr/bin/env python3
"""Pre-compile DSP gate: fail red on UI-only shell. Usage: dsp_gate.py [root]"""
import pathlib,re,sys
root=pathlib.Path(sys.argv[1] if len(sys.argv)>1 else ".").resolve()
def read(p): return p.read_text(errors="ignore") if p.exists() else ""
src=root/"source"; 
if not src.exists(): src=root/"Source"
proc=read(src/"PluginProcessor.cpp"); ed=read(src/"PluginEditor.cpp")+read(src/"PluginEditor.h")
cm=read(root/"CMakeLists.txt")
yamls=""
for p in [root/"codemagic.yaml",root/".github/workflows/build.yml"]:
    yamls+=read(p)+"\n"
fails=[]
m=re.search(r"processBlock\s*\([^)]*\)\s*\{",proc)
if not m: fails.append("processBlock missing")
else:
    body=proc[m.end():m.end()+20000]
    # strip comments
    body=re.sub(r"//.*","",body); body=re.sub(r"/\*.*?\*/","",body,flags=re.S)
    writes=re.findall(r"(getWritePointer|setSample|addSample|applyGain|engine\.process|fxSample|buffer\.getSample|channelData|outs?\[|out\s*=)",body)
    meaningful=[l for l in body.splitlines() if l.strip() and l.strip() not in "{}"]
    if len(meaningful)<5: fails.append("processBlock empty/stub")
    if meaningful and all("clear" in l or "return" in l for l in meaningful): fails.append("processBlock clear-only")
    if not writes: fails.append("processBlock writes no audio / calls no DSP")
if "AudioParameter" not in proc: fails.append("no AudioParameter* in processor")
if "SliderAttachment" not in ed: fails.append("no SliderAttachment in editor")
ed_nc=re.sub(r"//.*","",ed)
if re.search(r"drawImage|BinaryData|face_(jpg|png)|ImageCache::getFromMemory",ed_nc): fails.append("editor embeds/draws background image")
if re.search(r"juce_add_binary_data.*\.(jpg|png)",cm,re.S): fails.append("CMake embeds face image BinaryData")
if "juce_dsp" not in cm: fails.append("CMake missing juce_dsp")
if "target_sources" not in cm or "PluginProcessor.cpp" not in cm or "PluginEditor.cpp" not in cm:
    fails.append("CMake target_sources missing processor/editor")
if "continue-on-error: true" in yamls or "continue-on-error:true" in yamls: fails.append("continue-on-error true in pipeline")
if yamls.strip():
    if "--strictness-level 5" not in yamls: fails.append("pluginval strictness-level 5 missing")
    up=yamls.find("upload-artifact"); pv=yamls.find("--strictness-level 5")
    if up!=-1 and pv!=-1 and up<pv: fails.append("artifact upload before pluginval")
if fails:
    print("DSP GATE FAIL:"); [print(" -",f) for f in fails]; sys.exit(1)
print("DSP GATE PASS: real processBlock, SliderAttachment, no background image, juce_dsp, pluginval5 gated")
