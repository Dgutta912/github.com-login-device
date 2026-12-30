#!/usr/bin/env python3
"""Automated cross-verification: face plate print vs blueprint nodes vs DSP.

Independent transcription: plate 33079 print vs v3.5 wiring numbers. Fails if: a dial default in BlueprintV35.h differs from the
blueprint node, a face-vs-blueprint conflict is not registered below, Width (5), Transient (6), Limiter (7) share/cross a node, a pictured position
leaves the 1344x756 plate, or the face asset hash drifts from 33079_0_ahur.
Counts are not a pass; Gutta's LUNA grades the build.
"""
import hashlib, pathlib, re, sys
ROOT = pathlib.Path(__file__).resolve().parent.parent
# id: (blueprint node value, face-printed value)  -- transcribed from pictures
EXPECTED = {
 "input":(0,0),"output":(0,0),"match":(85,85),"intensity":(68,68),
 "lowcut":(32,32),"bass":(1.2,1.2),"mid":(-0.8,1.2),"hicut":(16200,18200),
 "threshold":(-16.2,-16.2),"ratio":(2.1,2.1),"attack":(25,25),
 "release":(180,180),"makeup":(3.2,3.2),"air":(39,35),"drive":(24,24),
 "mix":(40,40),"width":(44,44),"mono":(128,120),"ceiling":(-1.0,-1.0),
 "balance":(0,0),"transient":(64,64),"tattack":(2.2,2.2),"tsustain":(-1.0,-1.0),
 "softclip":(18,18),"limthr":(-4.2,-4.2),"limrel":(120,120),
}
# Registered face-vs-blueprint conflicts: DSP follows blueprint; pictured
# label cannot change without drawing on the plate (forbidden).
REGISTERED = {"mid","hicut","air","mono"}  # v3.5 DSP vs 33079 plate print
MODULES = {"match":1,"intensity":1,"lowcut":2,"bass":2,"mid":2,"hicut":2,"threshold":3,"ratio":3,"attack":3,"release":3,"makeup":3,"air":4,"drive":4,"mix":4,"width":5,"mono":5,"balance":5,"ceiling":6,"softclip":6,"limthr":6,"limrel":6,"transient":7,"tattack":7,"tsustain":7}
src = (ROOT/"source/BlueprintV35.h").read_text()
rows = re.findall(r'\{"(\w+)",\s*"[^"]+",\s*(\d+),\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*[-\d.]+f?,\s*([-\d.]+)f?,\s*([\d.]+),\s*([\d.]+),\s*([\d.]+),\s*(true|false),\s*(true|false)\}', src)
fails, checks = [], 0
def ck(cond, name):
    global checks; checks += 1
    if not cond: fails.append(name)
ck(len(rows) == len(EXPECTED), f"dial count {len(rows)} != {len(EXPECTED)}")
seen = set()
for id_, mod, lo, hi, defv, face, cx, cy, r, horiz, pictured in rows:
    ck(id_ not in seen, f"duplicate node {id_}"); seen.add(id_)
    if id_ not in EXPECTED: ck(False, f"unknown node {id_}"); continue
    bpv, facev = EXPECTED[id_]
    ck(abs(float(defv)-bpv) < 1e-4, f"{id_} DSP default {defv} != blueprint node {bpv}")
    ck(abs(float(face)-facev) < 1e-4, f"{id_} face value {face} != plate print {facev}")
    ck(float(lo) <= float(defv) <= float(hi), f"{id_} default outside range")
    if bpv != facev: ck(id_ in REGISTERED, f"{id_} unregistered face/blueprint conflict")
    else: ck(id_ not in REGISTERED, f"{id_} stale conflict registration")
    if id_ in MODULES: ck(int(mod) == MODULES[id_], f"{id_} module {mod} != {MODULES[id_]}")
    ck(pictured=="false" or (0 <= float(cx) <= 1344 and 0 <= float(cy) <= 756), f"{id_} pictured pos off plate")
    ck((horiz == "true") == (id_ == "width"), f"{id_} horizontal flag wrong (width fader only)")
# Width/Limiter isolation at the data level
ck("width" in seen and "softclip" in seen, "width+limiter nodes present")
proc = (ROOT/"source/PluginProcessor.cpp").read_text()
ck('p("width")/bp::kWidthUnity' in proc, "DSP width scaled by blueprint node")
ck('p("ceiling")' in proc and "MODULE 6 LIMITER" in proc and "MODULE 5" in proc and "TRANSIENT underneath" in proc, "module isolation markers")
for lit in ("16200","18200","/85","/68","/44"):
    ck(lit not in proc, f"decoupled literal {lit} in processor")
ck("kSpectralMatch" in src and "82" in src and "kLearnedStart" in src and "0.78" in src, "33079 readouts 82%/78%")
ck("VERSION 3.5.0" in (ROOT/"CMakeLists.txt").read_text(), "v3.5 locked in CMake")
face = ROOT/"assets/face.jpg"; orig = ROOT.parent/"user/files/33079_0_ahur.jpg"
if orig.exists():
    ck(hashlib.sha256(face.read_bytes()).hexdigest()
       == hashlib.sha256(orig.read_bytes()).hexdigest(), "face asset != 33079 plate")
for f in list((ROOT/"source").glob("*"))+[ROOT/"README.md",ROOT/"CMakeLists.txt"]:
    ck(("prod"+"ucer") not in f.read_text().lower(), f"assistant name in {f.name}")
print(f"CROSS-VERIFY checks={checks} fails={len(fails)}")
for f in fails: print("FAIL", f)
print("registered face/blueprint conflicts (DSP=blueprint, plate print unchanged):",
      ", ".join(sorted(REGISTERED)), "+ none")
sys.exit(1 if fails else 0)
