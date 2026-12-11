#!/usr/bin/env python3
"""GUTTA MIXTAPE mascot = Gutta's OWN 6-face art, embedded.

Gutta, 2026-12-11: sent his 5-panel cassette progression
(cool thumbs-up / smirk heat / grin flames / angry fire /
burnt spiral tongue tape-out), graded our overlay drawing
"F - Tape", "still not mines", then ordered: embed HIS panel
art itself, delete all old mascot/face overlay code + old
face art, zero old stuff left.

Source: ~/workspace/user/files/image_2096c9c_99_2jre.jpg
(1493x640, 5 panels). Each panel: dark navy/maroon background
removed by alpha matting (strong-pixel silhouette, closing +
hole fill so black shell/arms/legs survive; warm glow kept as
distance-faded partial alpha; panel 5 lower body keyed against
its uniform maroon floor so legs/shoes/tape survive), trimmed,
saved artwork/mascot-panel{1..5}.png, baked as PNG bytes into
Source/MascotData.h with a uniform-scale destination rect in
plate coordinates (1264x672): same character scale every
state, centre x=260, source baseline y=575 seated at plate
y=330, scale 0.48. Crown/feet/tape visible; title (x>385),
numbers (x>428) and knobs (y>502) never covered.
Do not hand-edit MascotData.h; re-run this script instead.
"""
from PIL import Image
import numpy as np
from scipy import ndimage
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = "/home/hatch/workspace/user/files/image_2096c9c_99_2jre.jpg"
OH_SRC = os.path.join(HERE, "mixtape-oh-approved.webp") # Gutta APPROVED oh, exact art
HDR = os.path.join(ROOT, "Source", "MascotData.h")
BOUNDS = [0, 298, 597, 895, 1194, 1493]
SCALE = 0.48          # plate px per source px, uniform all panels
CENTRE_X = 260.0      # plate x of panel centre (source x=148)
BASELINE_Y = 330.0    # plate y of source baseline y=575
SRC_CENTRE_X = 148.0
SRC_BASELINE_Y = 575.0


def disk(r):
    y, x = np.mgrid[-r:r + 1, -r:r + 1]
    return x * x + y * y <= r * r


def extract(src, panel):
    # Order: 1 cool, 2 smirk, 3 OH (new, generated from his
    # panels), 4 grin, 5 angry, 6 burnt.
    if panel == 2:
        oh = Image.open(OH_SRC).convert("RGB")
        char = oh.crop((30, 230, 1090, 1990)).resize((255, 424), Image.LANCZOS)
        im = Image.new("RGB", (294, 640), (13, 20, 38))
        im.paste(char, (20, 151))
        panel = 1  # matte rules like smirk (no flames)
    else:
        orig = panel if panel < 2 else panel - 1
        x0, x1 = BOUNDS[orig], BOUNDS[orig + 1]
        im = src.crop((x0 + 2, 0, x1 - 2, 640))
        panel = orig
    a = np.asarray(im).astype(np.int16)
    r, g, b = a[:, :, 0], a[:, :, 1], a[:, :, 2]
    mx = a.max(2)
    # Strong foreground: bright, warm-saturated, or neutral-dark
    # (black shell / burnt body). Navy background is blue-dark.
    strong = (mx > 92) | ((r - b) > 42) | \
             ((np.abs(r - b) < 14) & (mx > 40) & (np.abs(r - g) < 22))
    if panel == 4:
        # Burnt lower body sits on a uniform maroon floor
        # (52,25,29); legs/shoes/tape differ from it strongly.
        yy0 = np.arange(640)[:, None]
        dist_bg = np.sqrt((r.astype(float) - 52) ** 2 +
                          (g.astype(float) - 25) ** 2 +
                          (b.astype(float) - 29) ** 2)
        strong |= (yy0 > 395) & (dist_bg > 27)
    # Maroon aura/floor glow is NOT character (Gutta zoom:
    # black behind him, radio gone): exclude dull maroon
    # (bright flames/cracks/red shell all sit above it).
    strong &= ~((r > 35) & (r < 160) & (g < 75) &
                ((r - b) > 18) & ((r - b) < 95))
    strong = ndimage.binary_opening(strong, structure=disk(1))
    sil = ndimage.binary_closing(strong, structure=disk(4))
    # Fill only SMALL holes (reels/eyes); a big filled hole is
    # the glow oval behind him - radio must show there.
    holes = ndimage.binary_fill_holes(sil) & ~sil
    hlab, hn = ndimage.label(holes)
    if hn:
        hsizes = ndimage.sum(holes, hlab, range(1, hn + 1))
        sil |= np.isin(hlab, [i + 1 for i, sz in enumerate(hsizes) if sz < 2500])
    lab, n = ndimage.label(sil)
    sizes = ndimage.sum(sil, lab, range(1, n + 1))
    sil = np.isin(lab, [i + 1 for i, sz in enumerate(sizes) if sz > 350])
    if panel < 4:
        # Shave the dark background fringe off the silhouette.
        sil = ndimage.binary_erosion(sil, structure=disk(2))
    # NO glow aura (Gutta 2026-12-11 zoom: "What the black
    # behind it my radio gone only thing should be there is
    # the lined up tape"): alpha is the silhouette ONLY, so
    # the radio shows through everywhere his character/tape
    # is not. Flames/smoke inside the silhouette stay his.
    alpha = sil.astype(float)
    alpha = ndimage.gaussian_filter(alpha, 0.8)
    alpha = np.where(sil, np.maximum(alpha, 0.97), alpha)
    alpha[alpha < 0.04] = 0.0
    if panel < 4:
        # Floor shadow below the shoes is not character
        # (black bar on the speaker); panel 5 keeps its tape.
        alpha[583:, :] = 0.0
        # Navy floor glow around the shoes likewise.
        yy2 = np.arange(640)[:, None]
        alpha[(yy2 > 500) & (b > r) & (mx < 85)] = 0.0
        # Navy panel background / fringe ring is not him.
        alpha[(b > r + 8) & (mx < 95)] = 0.0
        # Flood the panel background in from the edges: glow
        # oval + ring are background, enclosed shell is not.
        bg_like = (mx < 62) & (b > r - 18)
        blab, bn = ndimage.label(bg_like)
        border = np.unique(np.concatenate(
            [blab[0, :], blab[-1, :], blab[:, 0], blab[:, -1]]))
        alpha[np.isin(blab, border[border > 0])] = 0.0
    out = np.dstack([np.asarray(im), (alpha * 255).astype(np.uint8)])
    img = Image.fromarray(out, "RGBA")
    bbox = img.getchannel("A").point(lambda v: 255 if v > 18 else 0).getbbox()
    return img.crop(bbox), bbox


def main():
    src = Image.open(SRC).convert("RGB")
    arrays, rects = [], []
    for panel in range(6):
        img, bbox = extract(src, panel)
        # Destination rect in plate coordinates (uniform scale).
        dx = CENTRE_X + (bbox[0] + 2 - SRC_CENTRE_X) * SCALE
        dy = BASELINE_Y + (bbox[1] - SRC_BASELINE_Y) * SCALE
        dw = (bbox[2] - bbox[0]) * SCALE
        dh = (bbox[3] - bbox[1]) * SCALE
        rects.append((dx, dy, dw, dh))
        # Bake at ~2x destination size for clean scaling.
        baked = img.resize((round(dw * 2), round(dh * 2)), Image.LANCZOS)
        path = os.path.join(HERE, f"mascot-panel{panel + 1}.png")
        baked.save(path, optimize=True)
        data = open(path, "rb").read()
        lines = ["    " + ", ".join(str(c) for c in data[i:i + 16]) + ","
                 for i in range(0, len(data), 16)]
        arrays.append(
            f"static const unsigned char mascotPanel{panel + 1}[] =\n{{\n"
            + "\n".join(lines)
            + f"\n}};\nstatic const int mascotPanel{panel + 1}Size = {len(data)};")
        print(f"panel{panel + 1} bbox{bbox} dest({dx:.0f},{dy:.0f},{dw:.0f}x{dh:.0f}) "
              f"png {len(data)} bytes")
    rect_lines = "\n".join(
        f"    {{ {dx:.1f}f, {dy:.1f}f, {dw:.1f}f, {dh:.1f}f }},"
        for dx, dy, dw, dh in rects)
    hdr = f"""#pragma once

// GUTTA MIXTAPE mascot - Gutta's OWN 6-face art, embedded
// (2026-12-11: "still not mines" -> embed his panels, delete
// all old overlay drawing + old face art, zero old left).
//   panel1 cool thumbs-up    panel2 smirk heat
//   panel3 grin flames       panel4 angry fire
//   panel5 burnt spiral, tongue out, tape unraveled at feet
// Background alpha-matted out; destination rects are plate
// coordinates (1264x672), uniform character scale, crown /
// feet / tape visible, title/numbers/knobs never covered.
// Generated by artwork/make_mascot_panels.py - do not hand-edit.

{chr(10).join(arrays)}

// Destination rect per panel, plate px: x, y, w, h.
static constexpr float mascotPanelRect[6][4] =
{{
{rect_lines}
}};
"""
    open(HDR, "w").write(hdr)
    print(f"-> {HDR}")


if __name__ == "__main__":
    main()
