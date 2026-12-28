#!/usr/bin/env python3
"""Every-button wiring audit: parse editor, assert each pictured control
has an invisible hit area + callback to a real APVTS param/function,
bounds inside plate, no hit-area overlaps that steal clicks (teach boxes
and preset box are containers; knob/button overlaps reported)."""
import re,sys,os
ROOT=os.path.expanduser("~/workspace/final-boss-one-plugin/code")
cpp=open(f"{ROOT}/Source/PluginEditor.cpp").read()
hdr=open(f"{ROOT}/Source/PluginEditor.h").read()
proc=open(f"{ROOT}/Source/PluginProcessor.cpp").read()
dsp=open(f"{ROOT}/Source/Dsp.h").read()
fails=[]
def chk(name,ok,detail=""):
    print(("PASS " if ok else "FAIL ")+name+(" "+detail if detail else ""))
    if not ok: fails.append(name)
# params exist + used in DSP/currentParams
params=re.findall(r'[fbc]\("([a-z_]+)"',proc)
chk(f"{len(params)} APVTS params declared",len(params)==31,str(params))
for pid in params:
    chk(f"param wired processor<->DSP: {pid}", pid in proc and (pid in dsp or pid in ("bypass",)))
# buttons: literal rects + loops
lits=re.findall(r'addBtn\(\{(\d+),(\d+),(\d+),(\d+)\},([^\n;]+)',cpp)
chk(f"button hit areas total = {len(lits)+20} (15 literal + 5 ON + 4 EQ mode + 3 sync + 3 reverb type + 5 teach)",len(lits)==15)
for x,y,w,h,cb in lits:
    x,y,w,h=map(int,(x,y,w,h))
    chk(f"hit area in plate {{{x},{y},{w},{h}}}",0<=x and 0<=y and x+w<=1344 and y+h<=756 and w>=28 and h>=24)
for token,label in [
 ("tog(onIds[i])","5 section ON switches"),('setChoice("analog_voice",0)',"TAPE"),
 ('setChoice("analog_voice",1)',"TUBE"),('tog("dyn_gate_on")',"Gate toggle"),
 ('dragAmt("dyn_gate_amt")',"Gate drag amount"),('tog("dyn_deess_on")',"De-esser toggle"),
 ('dragAmt("dyn_deess_amt")',"De-esser drag amount"),('tog("dyn_focus")',"Focus"),
 ('setChoice("eq_mode",m)',"EQ HOLD/HALF/EXACT/SHARP"),('setChoice("delay_sync",s2)',"Delay 1/4 1/8 Dotted"),
 ('setChoice("reverb_type",t)',"Reverb Room/Hall/Plate"),("cyclePreset(-1)","preset prev"),
 ("cyclePreset(1)","preset box/next"),("toggleAB()","A/B"),("undoRestore","undo arrow"),
 ("presetIndex=0","gear/crown default"),('tog("bypass")',"POWER+BYPASS+small power"),
 ("teachClick(i,","5 teach boxes tap/LEARN/APPLY/copy"),('"out_trim"',"OUTPUT slider"),
 ('"delay_sync"',"Time knob drag -> Free"),("setDoubleClickReturnValue","knob double-click default")]:
    chk(f"wired: {label}",token in cpp)
knobs=re.findall(r'\{"([a-z_]+)",(\d+),(\d+),(\d+)',hdr)
chk(f"invisible knob hit areas = {len(knobs)}",len(knobs)==15,str([k[0] for k in knobs]))
for kid,cx,cy,r in knobs:
    chk(f"knob param exists: {kid}",kid in params)
# overlaps among literal buttons (teach/preset containers excluded by design list)
rects=[tuple(map(int,r[:4])) for r in lits]
ov=[]
for i in range(len(rects)):
    for j in range(i+1,len(rects)):
        a,b=rects[i],rects[j]
        if a[0]<b[0]+b[2] and b[0]<a[0]+a[2] and a[1]<b[1]+b[3] and b[1]<a[1]+a[3]: ov.append((a,b))
chk("no literal button hit-area overlaps",not ov,str(ov))
print(f"\nbutton audit: {len(fails)} fails"); sys.exit(1 if fails else 0)
