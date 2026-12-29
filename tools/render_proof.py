# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
# Proof mirror of newest plate paint (labelled: not packaged binary).
# Pictured face exact; only rolling song words + red paint in the black
# screen, Class lesson when tapped. No pill overlay, no rings, no
# bottom writing, no status text.
from PIL import Image, ImageDraw, ImageFont
import pathlib
root=pathlib.Path(__file__).parent.parent
face=Image.open(root/"assets/face.png").convert("RGB")  # 1042x660 newest plate exact
W,H=face.size; sx,sy=W/1042,H/660
def R(x,y,w,h): return [x*sx,y*sy,(x+w)*sx,(y+h)*sy]
words="I PULL UP POP POP SHOW UP".split()
starts=[i*0.5 for i in range(7)]; end=3.5
marks={2,5}
def font(s):
    try: return ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",int(s*sy))
    except: return ImageFont.load_default()
# Rolling ribbon: same layout law as editor (width+38, anchor 250,
# offset interpolates between word starts -> continuous flow).
F=font(27); widths=[]; xs=[]; cx=0.0
_tmp=ImageDraw.Draw(Image.new("RGB",(10,10)))
for w in words:
    ww=_tmp.textlength(w,font=F)/sx+38.0
    xs.append(cx); widths.append(ww); cx+=ww
def ribbon_offset(t):
    if t<=starts[0]: return xs[0]
    for i in range(len(words)):
        nxt=starts[i+1] if i+1<len(words) else end
        if t<nxt or i+1==len(words):
            frac=max(0.0,min(1.0,(t-starts[i])/max(0.05,nxt-starts[i])))
            next_x=xs[i+1] if i+1<len(words) else cx
            return xs[i]+frac*(next_x-xs[i])
    return cx
def frame(play_t,state="done"):
    im=face.copy(); d=ImageDraw.Draw(im,"RGBA")
    if state=="open":
        return im  # pictured face only, black screen empty
    off=ribbon_offset(play_t)
    # Pictured LEVELS segments only: darken segments above level
    # inside their own pictured rects (same geometry as editor).
    import math as _m
    for side,lvl in enumerate([0.55+0.4*_m.sin(play_t*2.1),0.45+0.4*_m.sin(play_t*2.1+0.7)]):
        db=20*_m.log10(max(lvl,0.00003)); lit=max(0.0,min(35.0,(db+70)/70*35))
        for seg in range(35):
            if seg<lit: continue
            y=318-(seg+1)*6.54
            for cx in ([879,894] if side==0 else [945,960]):
                d.rectangle(R(cx,y,11,5.2),fill=(0,0,0,219))
    # clip words to black screen (draw on screen crop only, fast)
    crop_box=(int(96*sx),int(196*sy),int(792*sx),int(328*sy))  # strictly inside pictured black box
    screen=im.crop(crop_box).convert("RGBA"); sd=ImageDraw.Draw(screen)
    _R=R
    def R2(x,y,w,h):
        r=_R(x,y,w,h); return [r[0]-crop_box[0],r[1]-crop_box[1],r[2]-crop_box[0],r[3]-crop_box[1]]
    for idx in marks:
        x=250+(xs[idx]-off)
        if x+19<96 or x+widths[idx]-19>792: continue  # whole word inside only
        sd.rectangle(R2(x,200,widths[idx],112),fill=(220,25,35,107))
    for i,w in enumerate(words):
        x=250+(xs[i]-off)
        if x+19<96 or x+widths[i]-19>792: continue  # no clipped fragments
        sd.text(((x+widths[i]/2)*sx-crop_box[0],252*sy-crop_box[1]),w,font=F,fill=(255,255,255,255),anchor="mm")
    im.paste(screen.convert("RGB"),crop_box[:2])
    return im
def class_frame():
    im=face.copy(); d=ImageDraw.Draw(im,"RGBA")
    d.rectangle(R(96,196,696,132),fill=(0,0,0))
    d.text((108*sx,215*sy),"CLASS IN SESSION",font=font(20),fill=(255,210,120),anchor="lm")
    lines=["1. LEARN whole song, why: words roll",
           "through like captions and lock exact,",
           "no typing. Effect on the word."]
    for i,line in enumerate(lines):
        d.text((108*sx,(248+i*26)*sy),line,font=font(27),fill=(255,255,255),anchor="lm")
    return im
out=root/"proof"; out.mkdir(exist_ok=True)
class_frame().save(out/"screenshot-class.png")
frame(1.75).save(out/"screenshot-working.png")  # mid-roll, words flowing
frame(0,"open").save(out/"screenshot-default.png")
zoom=frame(1.75).crop((int(70*sx),int(175*sy),int(835*sx),int(360*sy)))
zoom.resize((zoom.width*2,zoom.height*2),Image.LANCZOS).save(out/"screenshot-zoom.png")
import numpy as np
a=np.asarray(frame(0,"open")).astype(int); b=np.asarray(face).astype(int)
spill=int((abs(a-b).sum(2)>0).sum()); print("open spill vs pictured face:",spill); assert spill==0
import numpy as _np
_d=(abs(_np.asarray(frame(1.75)).astype(int)-b).sum(2)>30)
_ys,_xs=_np.where(_d)
print("working diff bbox x",int(_xs.min()),int(_xs.max()),"y",int(_ys.min()),int(_ys.max()))
# diff = words inside black box + darkened pictured meter segments only
_inbox=(_xs>=96)&(_xs<792)&(_ys>=196)&(_ys<328)
_meter=(_xs>=879)&(_xs<972)&(_ys>=89)&(_ys<318)
assert bool((_inbox|_meter).all()), "diff outside black box / pictured meters"
# rolling proof: consecutive frames must shift words smoothly (no page pop)
offs=[ribbon_offset(3.5*i/99) for i in range(100)]
steps=[abs(offs[i+1]-offs[i]) for i in range(99)]
print(f"ribbon offset {offs[0]:.1f}->{offs[-1]:.1f} max step/frame {max(steps):.2f}px")
assert offs[-1]>offs[0]+200 and max(steps)<25
frames=[frame(0,"open")]*10+[frame(3.5*i/149) for i in range(150)]
small=[f.resize((521,330)) for f in frames[::3]]
small[0].save(out/"proof.gif",save_all=True,append_images=small[1:],duration=300,loop=0,optimize=True)
import subprocess, tempfile
with tempfile.TemporaryDirectory() as td:
    for i,fr in enumerate(frames):
        fr.save(f"{td}/f{i:03d}.png")
    subprocess.run(["ffmpeg","-y","-v","error","-framerate","8",
                    "-i",f"{td}/f%03d.png","-c:v","libx264",
                    "-pix_fmt","yuv420p","-r","30",
                    str(out/"proof-20s.mp4")],check=True)
print("proof rendered: rolling words, pictured face only")
# DO NOT TOUCH
