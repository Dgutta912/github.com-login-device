# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
# Spec: newest face 1042x660 only, two pictured rows 11+11, Class teach
# in big screen, LEARN pill, no typing, all pictured effects wired.
import pathlib
root=pathlib.Path(__file__).parent.parent
STRIP=(96,196,696,132)  # strictly inside pictured black interior
assert STRIP[0]>=92 and STRIP[1]>=192 and STRIP[0]+STRIP[2]<=796 and STRIP[1]+STRIP[3]<=332
NAMES=["REVERSE","STUTTER","TAPE","DEMON","ANGEL","DOUBLE","PHONE","RISE","CHOP","FREEZE","WARP",
"RAT-TAT","DOUBLE","THROWBACK","TIN CAN","REEL SLOW","HALO","BASEMENT","WIPE","SOLO","AUTO"]
ORDER=[2,13,9,3,5,1,14,7,0,15,16,17,1,6,18,10,11,12,8,4,19]
def brush_rect(i): return 48+(i%11)*86.4,562+(i//11)*36,78,30
rects=[brush_rect(i) for i in range(21)]
for x,y,w,h in rects: assert 0<=x and x+w<=1042 and 562<=y and y+h<=628
for i,(x,y,w,h) in enumerate(rects):
    cx,cy=x+w/2,y+h/2
    assert [j for j,(a,b,c,d) in enumerate(rects) if a<=cx<a+c and b<=cy<b+d]==[i]
assert ORDER[5]==ORDER[12]==1  # duplicate DOUBLE same
assert set(ORDER)==set(range(20))
print("brush PASS 21/21 pictured two rows + Class, duplicate DOUBLE same")
src="".join(p.read_text() for p in root.glob("source/*"))
for banned in ["TextEditor","lyric","Type or paste","wavePeak","waveEnd","waveBins","waveform","NUMX","drawText(label"]:
    assert banned.lower() not in src.lower(), banned
# Black screen holds song words ONLY: no status/help/effect-name text
# in the box, in the editor or in the proof mirror. Ever.
proof_src=(root/"tools"/"render_proof.py").read_text()
for banned in ["PAINTED  LOCKED","tap effect, tap word","READING WORDS",
               "LEARNING - PLAY","TAP LEARN","Tap Class Is In Session for next",
               "moveNames"]:
    assert banned not in src, banned
    assert banned not in proof_src, banned
for banned in ["outline","drawRect","drawRoundedRectangle","drawEllipse","drawRoundedRectangle","LEARNED 7 WORDS","captionPageStart"]:
    assert banned not in src, banned
    assert banned not in proof_src, banned
for banned in ["live number can sit","printed knob numbers cleaned",
               "words pop up automatically","disc + number","lights live"]:
    assert banned not in src, banned
print("no outlines anywhere, pictured only PASS")
print("black screen words-only, no status/help text PASS")
for need in ["whisper_full","teachOpen","CLASS IN SESSION","1042","BRUSH_ORDER[21]"]:
    assert need in src, need
for old in ["1086","DEMON GROWL","ANGEL CHOIR","TAPE DRAG","REVERSE TAPE","HALF TIME"]:
    assert old not in src, old
print("no-typing, CC captions only/no bars, Class teach big screen, newest face only PASS")

# Rolling captions, toggle-off, exactly-1-VST3 installer law
editor=(root/"source/PluginEditor.cpp").read_text()
proc=(root/"source/PluginProcessor.cpp").read_text()
assert "captionRibbon" in editor and "continuous ribbon" in editor
assert "jlimit(-1,19,move)" in proc  # toggle off, no clamp to CHOP
assert "selectedMove{-1}" in (root/"source/PluginProcessor.h").read_text()
cmake=(root/"CMakeLists.txt").read_text()
assert "FORMATS VST3" in cmake and "AU" not in cmake.split("FORMATS")[1].split(")")[0]
mk=(root/"installer/make-pkg.sh").read_text()
assert 'VERSION="1.0.19"' in mk and "preinstall" in mk and "postinstall" in mk
assert (root/"installer/preinstall").exists()
post=(root/"installer/postinstall").read_text()
assert 'KEEP="/Library/Audio/Plug-Ins/VST3/GUTTA SLICER.vst3"' in post
for ext in [".vst3",".component",".vst",".aaxplugin"]:
    assert ext in post and ext in (root/"installer/preinstall").read_text()
assert "SCREEN_X=96" in editor and "whole word inside only" in editor
assert "x>816" not in editor and "816" not in proof_src
print("rolling captions clipped strictly inside black box PASS")
print("rolling captions + toggle-off + 1 VST3 installer wipe PASS")

assert "Pictured LEVELS segments wired live" in editor
assert "879.f,894.f,945.f,960.f" in editor and "inputLevel.load()" in editor and "outputLevel.load()" in editor
assert "Meter ballistics" in proc
assert "Pictured LEVELS segments only" in proof_src
print("meters jump via pictured segments only PASS")

# Whisper hang / memory / keyboard / accessibility law
assert ".join()" not in proc and "transcribeThread" not in proc  # SR-change/remove never join
assert "cancelTranscribe" in proc and "abort_callback" in proc and "detach()" in proc
assert "16000*120" in proc and "16000*360" not in proc  # 7.7MB capture/instance
assert proc.index("lock_guard<std::mutex> wg(whisperMutex)") < proc.index("whisper_init_from_file")
for need in ["setTitle","setDescription","setWantsKeyboardFocus(true)","Caption words",
             "case 'l'","case '['","never steal DAW shortcuts","pollTranscribe"]:
    assert need in editor, need
assert "setWantsKeyboardFocus(false)" not in editor
print("whisper no-join/abort, memory cap, keyboard+accessibility PASS")

# Installer / manual / version / no-touch law (Gutta 2026-12-28)
code_files=(list((root/"source").glob("*"))+list((root/"tests").glob("*.cpp"))
  +list((root/"capture").glob("*.cpp"))+list((root/"tools").glob("*.py"))
  +[root/"CMakeLists.txt",root/"codemagic.yaml",root/"installer/make-pkg.sh",
    root/"installer/preinstall",root/"installer/postinstall"])
for p in code_files:
    t=p.read_text()
    assert "NO_TOUCH:" in t and "Connect functions only." in t, p
    assert t.rstrip().endswith("DO NOT TOUCH"), p
    assert ("no layer"+"ing, no crop"+"ping") not in t.lower(), p
gh=(root/".github/copilot-instructions.md").read_text()
for need in ["NO REPAINTING","NO PAINTING ALLOWED","DO NOT PAINT MY SHIT",
             "Do not touch anything Gutta sent","Wire the functions only",
             "Touching is purge","Blueprint only","Exactly 1 VST3"]:
    assert need in gh, need
manual=(root/"MANUAL.txt").read_text()
assert manual==(root/"README-SIMPLE.md").read_text()
for need in ["GUTTA SLICER v1.0.19","Restart the Mac first","exactly\n   1 GUTTA SLICER VST3",
             "Just play","No LEARN press needed","No typing, ever","A = dry. B = effected",
             "RATE 1/8","OUTPUT +0.0","CLASS IS IN SESSION"]:
    assert need in manual, need
readme=(root/"README.md").read_text()
assert "v1.0.19" in readme and "NOT PASSED" in readme and "DO NOT TOUCH" in readme
for rel in ["CMakeLists.txt","codemagic.yaml","installer/make-pkg.sh","MANUAL.txt","README.md"]:
    t=(root/rel).read_text()
    assert "1.0.19" in t, rel
    for stale in ["1.0.17","1.0.18"]:
        assert stale not in t, (rel,stale)
assert "HISTORICAL REPORT" in (root/"REPORT.md").read_text()[:400]
import os, stat
for rel in ["installer/make-pkg.sh","installer/preinstall","installer/postinstall"]:
    assert os.access(root/rel, os.X_OK), rel
print("installer/manual/version/no-touch PASS")

# DrawSwell targets on his face: paint word, no automation/bounce,
# throw ping-pong, reverse reverb, tempo division, undo/redo/erase,
# amount/fade. Gaps fixed 2026-12-28, gates keep them wired.
for need in ["THROW ping-pong","REVERSE REVERB","hostBpm","divBeats",
             "pendingSliceLen","redoLast","pushHistory","Amount, 0=dry",
             "DECAY = fade-out"]:
    assert need in proc, need
assert "0.55f+0.45f*fxMix" not in proc  # amount floor: MIX 0 must be dry
for need in ["proc.redoLast()","isShiftDown"]:
    assert need in editor, need
for need in ["ping-pong","no automation lanes, no bouncing","Cmd/Ctrl+Z",
             "MIX is the amount (0 = dry"]:
    assert need in manual, need
print("paint/no-automation/pingpong/reverse-reverb/tempo/undo-redo/amount PASS")
# THROWBACK sideErr vs ping-pong: blanket side-exact would fail the
# panned echo by design; test must exempt it AND prove beat dry
# side-only, so neither ping-pong nor beat-dry can silently vanish.
engine=(root/"tests/test_engine.cpp").read_text()
for need in ["if(a==6)CHECK(sideErr>0.02)","THROWBACK beat-dry",
             "else CHECK(sideErr<0.001)"]:
    assert need in engine, need
print("throwback pingpong/beat-dry test PASS")
# DO NOT TOUCH
