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
saved artwork/mascot-panel{1..6}.png, baked as PNG bytes into
Source/MascotData.h. NO-DANCING normalization (Gutta LUNA
video 2026-12-11: "plugin dancing" - mascot jumped size/
position between faces): each panel is scaled by its
CASSETTE BODY bbox (shell only, flames/hands/crown/tape
excluded), not image bbox / uniform scale. His panels draw
the shell at different sizes/centres (OH 150x208, others
~160x226, centre x 152-162); per-panel sx/sy maps every
shell onto ONE target body rect in plate coordinates
(1264x672): x224.6 y167.7 w76.8 h108.5, centre x263, body
bottom (feet anchor) y276.2. Flames/hands extend past the
shell freely; crown/feet/tape visible; title (x>385),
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
# Cassette-shell bbox per face, extract-image coords (panel
# crop is x+2, so source-panel x minus 2; OH canvas direct).
# Measured on 10px-grid enlargements of his art, shell incl.
# 3D side, excl. crown/arms/legs/flames/tape.
BODY = [
    (80, 237, 240, 463),   # 1 cool   160x226 cx160
    (70, 240, 230, 463),   # 2 smirk  160x223 cx150
    (82, 262, 232, 470),   # 3 OH     150x208 cx157 (was small)
    (70, 235, 230, 463),   # 4 grin   160x228 cx150
    (70, 235, 230, 463),   # 5 angry  160x228 cx150
    (70, 240, 230, 463),   # 6 burnt  160x223 cx150
]
# One target shell rect for every face, plate px.
BODY_DEST = (224.6, 167.7, 76.8, 108.5)  # centre 263, bottom 276.2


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
        # Destination rect: shell -> BODY_DEST exactly, whole
        # image (flames/hands/tape) rides the same sx/sy.
        bx0, by0, bx1, by1 = BODY[panel]
        sx = BODY_DEST[2] / (bx1 - bx0)
        sy = BODY_DEST[3] / (by1 - by0)
        dx = BODY_DEST[0] + (bbox[0] - bx0) * sx
        dy = BODY_DEST[1] + (bbox[1] - by0) * sy
        dw = (bbox[2] - bbox[0]) * sx
        dh = (bbox[3] - bbox[1]) * sy
        rects.append((dx, dy, dw, dh))
        print(f"  body {bx1-bx0}x{by1-by0} sx{sx:.3f} sy{sy:.3f} "
              f"-> dest body {BODY_DEST}")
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
// coordinates (1264x672). NO DANCING: every panel scaled by
// its cassette-shell bbox onto one target body rect
// (mascotBodyRect, identical all faces), same centre + feet
// anchor; flames/hands extend past the shell. Crown/feet/
// tape visible, title/numbers/knobs never covered.
// Generated by artwork/make_mascot_panels.py - do not hand-edit.

{chr(10).join(arrays)}

// Destination rect per panel, plate px: x, y, w, h.
static constexpr float mascotPanelRect[6][4] =
{{
{rect_lines}
}};

// Cassette-shell rect per panel, plate px - IDENTICAL for
// all six faces (no-dancing anchor, gauntlet-checked).
static constexpr float mascotBodyRect[6][4] =
{{
{chr(10).join('    { %.1ff, %.1ff, %.1ff, %.1ff },' % BODY_DEST for _ in range(6))}
}};
"""
    open(HDR, "w").write(hdr)
    print(f"-> {HDR}")


if __name__ == "__main__":
    main()
