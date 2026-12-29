# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
import pathlib, hashlib
root=pathlib.Path(__file__).parent
src="".join(p.read_text() for p in (root/"source").glob("*"))
for need in ["AudioProcessorValueTreeState apvts","sliceLen","cutoff","freeze",
 "prepareToPlay","designFIRLowpassWindowMethod","SliderAttachment","ButtonAttachment",
 "captionBox.toBack()","toFront (false)","startLearn","maybeChunkTranscribe",
 "whisper_full","CaptionBox","pendingWordsClear","const float side",
 # His exact face back, pictured controls wired, no paint/overlay:
 "BinaryData::face_jpg","InvisibleSlider","ClickBox","brushRect",
 # All pictured effects in and different, only DOUBLE doubles:
 "fireMove","fxSample","addMark","eraseMarkAt","REVERSE","THROWBACK",
 "CLASS IS IN SESSION","painted"]:
    assert need in src, need
for banned in ["setAlpha (0","WaveformOverlay","waveform.toBack","drawRect","drawEllipse","outline",
 # Drawing is purge: no altered plate pixels anywhere in editor.
 "brightFace","dimFace","swapFace","liveFace","drawFaceRegion","rotatedIndicator",
 "cleanPatch","indicator","setPixelAt","interpolatedWith","fillRect","fillAll",
 "presetFlash","inpaint"]:
    assert banned not in src, banned
proc=(root/"source/PluginProcessor.cpp").read_text()
body=proc.split("processBlock (juce::AudioBuffer")[1].split("getStateInformation")[0]
for banned in ["new ","make_unique","push_back","getRawParameterValue","getParameter (",".assign","resize"]:
    assert banned not in body, banned
# Face asset byte-identical to what Gutta sent.
face=hashlib.sha256((root/"assets/face.jpg").read_bytes()).hexdigest()
assert face=="722c4e318f7d65b11a8e4e6564d192cd82c53aa3c4779fd2ab61d872c2579600", face
# Pictured rects partitioned, no overlap: buttons/knobs/learn/ab/preset
OX,OY=140,36
rects=[]
for i in range(21):
    rects.append((48+(i%11)*86.4+OX,562+(i//11)*36+OY,78,30))
rects.append((912+OX,598+OY,78,30))          # CLASS
rects += [(217+OX,134+OY,238,28),(485+OX,134+OY,34,28),
          (521+OX,134+OY,34,28),(597+OX,134+OY,205,28)]
for a in range(len(rects)):
    for b in range(a+1,len(rects)):
        x1,y1,w1,h1=rects[a]; x2,y2,w2,h2=rects[b]
        assert not (x1<x2+w2 and x2<x1+w1 and y1<y2+h2 and y2<y1+h1),(a,b)
print("fresh face+effects check PASS (counts not proof)")
# DO NOT TOUCH
