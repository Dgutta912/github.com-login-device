#!/usr/bin/env python3
"""GUTTA HEAT CLIP wearing the MIXTAPE face -> embedded FaceData.h.

Gutta, 2026-12-10 23:04 AKST: "This is how I want it no more
excuses" (transparent red boombox, handle, BOUTIQUE AUDIO pill,
LED GUTTA MIXTAPE, cassette window with S-curve + SAT/BIAS, speakers, DRIVE/WARMTH/OUT).
23:08 AKST: "Mixtape is the heat clip" - same plugin, same
pepper-blueprint clipper job, new face. AU Ghc1 unchanged.

Plate = his exact picture cropped shell+handle, image
(40,40)-(1304,712) -> 1264x672. Only duplicated printed
controls erased so LIVE controls seat in their place:
  - printed tick rings + cap rims (annulus r40..60 at printed
    centres; live cap r44 covers the printed cap centre)
  - tiny gibberish letters beside the knobs (WEK / 110 / II)
  - printed S-curve in the cassette window (live transfer
    curve drawn there; reels, grid, SAT, BIAS stay)
  - baked mascot + flames (diffusion inpaint; Gutta's own
    5-panel mascot art seats there, make_mascot_panels.py)
Fills: analytic quadratic colour field fitted to the panel's
own pixels (knob annuli + gibberish), column interpolation
(curve). No mirrored donors (they clone ghost knobs - caught
on zoom crop, first attempt).

Seat map (plate px, measured): knobs DRIVE (448,572)
WARMTH (626,572) OUT (804,572); window (408,278)-(858,500);
mascot seat (193,68)-(330,356), baked mascot erased
2026-12-11 (his panel art seats there); name plates y ~628..656.
Do not hand-edit FaceData.h; re-run this script instead.
"""
from PIL import Image, ImageDraw, ImageFilter
import numpy as np
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = "/home/hatch/workspace/GUTTA-MIXTAPE-DESIGN-APPROVED-2026-12-10.jpg"
FACE_JPG = os.path.join(HERE, "mixtape-face.jpg")
HDR = os.path.join(ROOT, "Source", "FaceData.h")

CROP = (40, 40, 1304, 712)
KNOBS = [(448, 572), (626, 572), (804, 572)]
WINDOW = (408, 278, 858, 500)
SAT_RECT = (425, 395, 500, 435)
BIAS_RECT = (740, 340, 830, 380)
GIBBERISH = [(486, 600, 558, 630), (662, 600, 734, 630),
             (838, 600, 878, 630), (380, 600, 406, 630),
             (556, 600, 582, 630), (730, 600, 756, 630)]

def _dilate(m, n):
    for _ in range(n):
        x = m.copy()
        x[1:, :] |= m[:-1, :]; x[:-1, :] |= m[1:, :]
        x[:, 1:] |= m[:, :-1]; x[:, :-1] |= m[:, 1:]
        m = x
    return m

def build_plate():
    a = np.asarray(Image.open(SRC).convert("RGB").crop(CROP)).astype(np.float32)
    H, W = a.shape[:2]
    assert (W, H) == (1264, 672)
    yy, xx = np.mgrid[0:H, 0:W]
    rng = np.random.default_rng(11)
    grain = np.asarray(Image.fromarray((rng.random((H, W)) * 255).astype(np.uint8))
                       .filter(ImageFilter.GaussianBlur(0.7))).astype(np.float32) / 255 - 0.5
    out = a.copy()

    # ---- knob annuli + gibberish: analytic panel field ----
    kmask = np.zeros((H, W), bool)
    kdist = np.full((H, W), -99.0)
    for cx, cy in KNOBS:
        rr = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2)
        inside = (rr >= 40) & (rr <= 72) & (yy <= 626)
        d = np.minimum(np.minimum(rr - 40, 72 - rr), 626 - yy)
        kdist = np.maximum(kdist, np.where(inside, d, -99.0))
        kmask |= inside
    for (x0, y0, x1, y1) in GIBBERISH:
        kmask[y0:y1, x0:x1] = True
        d = np.minimum(np.minimum(xx - x0, x1 - 1 - xx),
                       np.minimum(yy - y0, y1 - 1 - yy))
        inside = (xx >= x0) & (xx < x1) & (yy >= y0) & (yy < y1)
        kdist = np.maximum(kdist, np.where(inside, d, -99.0))

    sample = (xx >= 360) & (xx <= 900) & (yy >= 505) & (yy <= 626) & ~kmask
    for cx, cy in KNOBS:
        sample &= (xx - cx) ** 2 + (yy - cy) ** 2 > 78 ** 2
    xn = (xx - 626) / 280.0; yn = (yy - 572) / 70.0
    basis = np.stack([np.ones_like(xn), xn, yn, xn * xn, yn * yn, xn * yn], axis=2)
    coef, *_ = np.linalg.lstsq(basis[sample], a[sample], rcond=None)
    rowstreak = np.asarray(Image.fromarray((rng.random((H, 1)) * 255).astype(np.uint8))
                           .filter(ImageFilter.GaussianBlur(1.2))).astype(np.float32) / 255 - 0.5
    colstreak = np.asarray(Image.fromarray((rng.random((1, W)) * 255).astype(np.uint8))
                           .filter(ImageFilter.GaussianBlur(1.2))).astype(np.float32) / 255 - 0.5
    kfill = (basis @ coef * np.array([1.18,1.05,1.0]) + grain[:, :, None] * 4.0
             + rowstreak[:, :, None] * 3.0 + colstreak[:, :, None] * 2.0)
    al = np.clip(kdist / 3.0, 0, 1)[:, :, None]
    out = np.where(kmask[:, :, None], out * (1 - al) + kfill * al, out)

    # ---- printed S-curve: red-dominant ink in window ----
    r, g, b = a[:, :, 0], a[:, :, 1], a[:, :, 2]
    ink = (r > 145) & (g > 40) & (g < 175) & (b < 95) & (r - b > 100)
    win = np.zeros((H, W), bool)
    win[WINDOW[1]:WINDOW[3], WINDOW[0]:WINDOW[2]] = True
    for (x0, y0, x1, y1) in (SAT_RECT, BIAS_RECT):
        win[y0:y1, x0:x1] = False
    curve = _dilate(ink & win, 4)
    for x in range(WINDOW[0], WINDOW[2]):
        col = curve[:, x]
        if not col.any():
            continue
        ys = np.where(col)[0]
        runs = []
        s = ys[0]; prev = ys[0]
        for y in ys[1:]:
            if y > prev + 1:
                runs.append((s, prev)); s = y
            prev = y
        runs.append((s, prev))
        for (s, e) in runs:
            top = out[max(s - 1, 0), x]; bot = out[min(e + 1, H - 1), x]
            t = (np.arange(s, e + 1) - s + 1) / (e - s + 2)
            out[s:e + 1, x] = top[None, :] * (1 - t[:, None]) + bot[None, :] * t[:, None]
    out[curve] += grain[curve][:, None] * 2.0

    # ---- baked mascot ERASED, radio RESTORED (Gutta
    # 2026-12-11 zoom: "What the black behind it my radio
    # gone only thing should be there is the lined up tape"
    # - the old flat dark seat fill erased the radio).
    # Tight polygon mask around ONLY the baked mascot +
    # flames + fists + feet; tweeter, title frame, circuit
    # chips and speaker rim outside it stay his original
    # pixels. Inside the mask: circuit-board texture cloned
    # (flipped) from the radio's own right-side board, so
    # traces/pads/chips continue behind his panel mascot.
    # No rectangle, no black box, no halo.
    poly = [(232,162),(250,178),(268,160),(282,180),(300,168),
            (306,196),(330,190),(338,220),(358,222),(362,248),
            (348,268),(330,262),(326,300),(318,318),(322,342),
            (296,348),(282,326),(262,330),(250,348),(218,346),
            (210,324),(196,306),(172,308),(162,286),(170,262),
            (186,252),(178,224),(188,196),(208,186),(220,204),
            (228,182)]
    mmask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(mmask).polygon(poly, fill=255)
    # flame tips above the crown line
    ImageDraw.Draw(mmask).rectangle([185, 162, 360, 205], fill=255)
    m = np.asarray(mmask) > 0
    m = _dilate(m, 7)
    m &= (xx >= 158) & (xx <= 368) & (yy >= 160)
    m &= yy < 352 - np.maximum(0, (np.abs(xx - 255) - 70)) * 0.35
    ys, xs = np.where(m)
    my0, my1, mx0, mx1 = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
    donor = Image.open(SRC).convert("RGB").crop(CROP).crop(
        (905, 168, 905 + (mx1 - mx0), 168 + (my1 - my0))
    ).transpose(Image.FLIP_LEFT_RIGHT)
    d = np.asarray(donor).astype(np.float32) * np.array([0.92, 0.95, 0.95])
    mf = np.asarray(Image.fromarray((m * 255).astype(np.uint8))
                    .filter(ImageFilter.GaussianBlur(3))).astype(np.float32) / 255
    al = mf[my0:my1, mx0:mx1][:, :, None]
    out[my0:my1, mx0:mx1] = out[my0:my1, mx0:mx1] * (1 - al) + d * al
    print(f"plate {W}x{H} knob/gibberish {kmask.sum()}px curve {curve.sum()}px mascot erased, radio cloned")
    return np.clip(out, 0, 255).astype(np.uint8)

def main():
    plate = build_plate()
    Image.fromarray(plate).save(FACE_JPG, quality=90)
    data = open(FACE_JPG, "rb").read()
    lines = ["    " + ", ".join(str(c) for c in data[i:i+16]) + ","
             for i in range(0, len(data), 16)]
    hdr = f"""#pragma once

// GUTTA HEAT CLIP artwork, embedded - MIXTAPE face
// (Gutta, 2026-12-10: "Mixtape is the heat clip").
//   mixtapeFace - transparent red boombox, handle, BOUTIQUE
//                 AUDIO, LED GUTTA MIXTAPE, crowned cassette
//                 cassette window (reels/SAT/BIAS), speakers,
//                 DRIVE/WARMTH/OUT name plates. Printed tick
//                 rings, gibberish letters, printed S-curve
//                 and the baked mascot erased; live controls
//                 + Gutta's own panel mascot seat there.
// Generated by artwork/make_mixtape_face.py - do not hand-edit.

static const unsigned char mixtapeFace[] =
{{
{chr(10).join(lines)}
}};
static const int mixtapeFaceSize = {len(data)};
static constexpr int mixtapeFaceW = 1264;
static constexpr int mixtapeFaceH = 672;
"""
    open(HDR, "w").write(hdr)
    print(f"mixtape-face.jpg {len(data)} bytes -> {HDR}")

if __name__ == "__main__":
    main()
