#!/usr/bin/env python3
"""GUTTA MIXTAPE numbers diagram - pepper-scale spots (REPORT s17)."""
from PIL import Image, ImageDraw, ImageFont
import os
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RENDER = os.path.join(ROOT, "test-results", "editor-mixtape-pepper-numbers.png")
OUT = "/home/hatch/workspace/GUTTA-MIXTAPE-DIAGRAM.png"
W,H = 1680,1020
img = Image.new("RGB",(W,H),(5,5,8)); d = ImageDraw.Draw(img)
F="/usr/share/fonts/truetype/dejavu/"
title=ImageFont.truetype(F+"DejaVuSerif-Bold.ttf",42)
head=ImageFont.truetype(F+"DejaVuSans-Bold.ttf",21)
body=ImageFont.truetype(F+"DejaVuSans.ttf",17)
foot=ImageFont.truetype(F+"DejaVuSans.ttf",20)
GOLD=(232,184,75); CREAM=(240,235,225); RED=(240,60,45)
t="GUTTA MIXTAPE - WHAT SITTING RIGHT LOOKS LIKE"
d.text(((W-d.textlength(t,title))/2,20),t,font=title,fill=GOLD)
face=Image.open(RENDER).convert("RGB"); fw=900; fh=int(face.height*fw/face.width)
face=face.resize((fw,fh),Image.LANCZOS); fx,fy=(W-fw)//2,86
img.paste(face,(fx,fy)); d.rectangle([fx-2,fy-2,fx+fw+2,fy+fh+2],outline=GOLD,width=2)
S=fw/1264.0
def pt(x,y): return (fx+x*S, fy+y*S)
calls=[
 ("L",110,"STARTS COOL",["Dim = right. Warm glow =","too hot. Fire = terrible.","Off when bypassed."],(250,230)),
 ("L",260,"NUMBERS IN SCREEN",["DRIVE / WARMTH / OUT in dB,","top strip of the tape screen.","No oval lights under knobs."],(630,292)),
 ("L",410,"SAT + BIAS",["Tape words for the pepper's","TRIM + KNEE jobs. Printed","in the design."],(470,410)),
 ("L",560,"DRIVE -12..+12 dB",["Pointer straight up = 0.0,","like the pepper. Opens clean,","no jump. Hot around +5/+6."],(448,572)),
 ("R",110,"S-CURVE",["The real transfer over the","reels. Diagonal = clean,","bend = clipping."],(700,390)),
 ("R",260,"WARMTH -22.2..0 dB",["Pointer straight up = -11.1,","like pepper threshold.","Opens -4.0 near 3 o'clock.",
"Backward soft, forward hard."],(626,572)),
 ("R",410,"OUT -26..+6 dB",["Pointer at 3 o'clock = +0.0,","like pepper POST. That is","where it opens."],(804,572)),
 ("R",560,"CEILING LOCKED -1",["No knob breaks it - sample","or true peak. No presets.","The face does the teaching."],(1150,640)),
]
BW,BH=310,112
for side,by,hd,lines,(tx,ty) in calls:
    bx=18 if side=="L" else W-18-BW
    d.rounded_rectangle([bx,by,bx+BW,by+BH],10,fill=(16,16,22),outline=(150,115,45))
    d.text((bx+14,by+10),hd,font=head,fill=GOLD)
    for i,ln in enumerate(lines): d.text((bx+14,by+42+i*24),ln,font=body,fill=CREAM)
    px,py=pt(tx,ty); ex=bx+BW if side=="L" else bx; ey=by+BH//2
    mx=(ex+36 if side=="L" else ex-36) if ty>500 else (ex+px)/2
    d.line([(ex,ey),(mx,ey),(mx,py),(px,py)],fill=RED,width=2)
    d.ellipse([px-5,py-5,px+5,py+5],fill=RED)
f="Opens DRIVE 0.0 / WARMTH -4.0 / OUT +0.0 dB - same spots as the pepper, level-matched, no jump."
d.text(((W-d.textlength(f,foot))/2,H-52),f,font=foot,fill=CREAM)
img.save(OUT); print(OUT, img.size)
