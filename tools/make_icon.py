#!/usr/bin/env python3
"""Draw the Physical Drummer icon as a 960x540 PNG using only the Python stdlib.

Motif: a snare drum with a glowing physical-modelling waveform across its head,
a brass cymbal behind it and two crossed sticks resting on the shell. Warm gold
(#E8B54A) on deep charcoal; no text, no third-party assets. It reads at menu-tile
size and doubles as the hub card.

Run from the app root:  python tools/make_icon.py [--preview]
Writes firmware/physical-drummer/icon.png and docs/card.png
"""

import math
import struct
import sys
import zlib
from pathlib import Path

W, H = 960, 540
SS = 2
SW, SH = W * SS, H * SS

# palette -------------------------------------------------------------------
BG_TOP = (9, 8, 13)
BG_BOT = (30, 18, 15)
GOLD = (232, 181, 74)
GOLD_HI = (255, 229, 160)
GOLD_DEEP = (168, 113, 34)
BRASS = (203, 143, 52)
BRASS_HI = (250, 206, 120)
BRASS_DARK = (112, 70, 22)
SHELL = (66, 30, 30)
SHELL_HI = (158, 88, 56)
SHELL_DARK = (26, 13, 15)
HEAD = (240, 226, 199)
HEAD_HI = (255, 244, 222)
HEAD_DARK = (178, 154, 120)
CREAM = (255, 246, 226)
WOOD = (190, 132, 80)
WOOD_HI = (236, 190, 138)
WOOD_DARK = (96, 60, 34)
STEEL = (128, 136, 150)
STEEL_HI = (206, 214, 226)
INK = (14, 9, 12)


def clamp(v, lo=0.0, hi=1.0):
    return lo if v < lo else hi if v > hi else v


def put(px, x, y, c, a=1.0):
    if x < 0 or y < 0 or x >= SW or y >= SH or a <= 0:
        return
    i = (y * SW + x) * 3
    if a >= 1:
        px[i] = c[0]
        px[i + 1] = c[1]
        px[i + 2] = c[2]
    else:
        px[i] = int(px[i] * (1 - a) + c[0] * a)
        px[i + 1] = int(px[i + 1] * (1 - a) + c[1] * a)
        px[i + 2] = int(px[i + 2] * (1 - a) + c[2] * a)


def circle(px, cx, cy, r, c, a=1.0):
    """Solid circle with a one-pixel feathered edge."""
    if r <= 0:
        return
    for y in range(max(0, int(cy - r - 1)), min(SH, int(cy + r + 2))):
        for x in range(max(0, int(cx - r - 1)), min(SW, int(cx + r + 2))):
            d = math.hypot(x - cx, y - cy)
            aa = clamp(r + 0.5 - d)
            if aa > 0:
                put(px, x, y, c, a * aa)


def soft(px, cx, cy, r, c, a=1.0, power=0.75):
    """Soft round glow."""
    rr = r * r
    for y in range(max(0, int(cy - r)), min(SH, int(cy + r) + 1)):
        for x in range(max(0, int(cx - r)), min(SW, int(cx + r) + 1)):
            d = (x - cx) ** 2 + (y - cy) ** 2
            if d <= rr:
                put(px, x, y, c, a * (1 - d / rr) ** power)


def ellipse(px, cx, cy, rx, ry, c, a=1.0):
    if rx <= 0 or ry <= 0:
        return
    m = min(rx, ry)
    for y in range(max(0, int(cy - ry - 2)), min(SH, int(cy + ry) + 3)):
        dy = (y - cy) / ry
        for x in range(max(0, int(cx - rx - 2)), min(SW, int(cx + rx) + 3)):
            dx = (x - cx) / rx
            f = math.hypot(dx, dy)
            aa = clamp((1.0 - f) * m + 0.5)
            if aa > 0:
                put(px, x, y, c, a * aa)


def ellipse_ring(px, cx, cy, rx, ry, t, c, a=1.0):
    """Elliptical band of pixel thickness t along the outline."""
    if rx <= 0 or ry <= 0:
        return
    mean_r = (rx + ry) * 0.5
    inner = 1.0 - t / mean_r
    for y in range(max(0, int(cy - ry - 2)), min(SH, int(cy + ry) + 3)):
        dy = (y - cy) / ry
        for x in range(max(0, int(cx - rx - 2)), min(SW, int(cx + rx) + 3)):
            dx = (x - cx) / rx
            f = math.hypot(dx, dy)
            edge = min(f - inner, 1.0 - f) * mean_r
            aa = clamp(edge + 0.5)
            if aa > 0:
                put(px, x, y, c, a * aa)


def arc(px, cx, cy, rx, ry, a0, a1, width, c, a=1.0):
    steps = max(8, int(abs(a1 - a0) * max(rx, ry) / 2))
    for k in range(steps + 1):
        ang = a0 + (a1 - a0) * k / steps
        circle(px, cx + rx * math.cos(ang), cy + ry * math.sin(ang), width * 0.5, c, a)


def taper(px, x0, y0, x1, y1, w0, w1, c, a=1.0):
    steps = max(2, int(math.hypot(x1 - x0, y1 - y0)))
    for k in range(steps + 1):
        t = k / steps
        circle(px, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t,
               (w0 + (w1 - w0) * t) * 0.5, c, a)


def half_ellipse_lower(px, cx, cy, rx, ry, c, a=1.0):
    m = min(rx, ry)
    for y in range(max(0, int(cy)), min(SH, int(cy + ry) + 3)):
        dy = (y - cy) / ry
        for x in range(max(0, int(cx - rx - 2)), min(SW, int(cx + rx) + 3)):
            dx = (x - cx) / rx
            f = math.hypot(dx, dy)
            aa = clamp((1.0 - f) * m + 0.5)
            if aa > 0:
                put(px, x, y, c, a * aa)


def sparkle(px, cx, cy, r, c, a=0.8):
    soft(px, cx, cy, r * 1.8, c, a * 0.35)
    taper(px, cx - r, cy, cx + r, cy, r * 0.28, r * 0.28, c, a)
    taper(px, cx, cy - r, cx, cy + r, r * 0.28, r * 0.28, c, a)
    circle(px, cx, cy, r * 0.30, CREAM, a)


def background(px):
    gx = [math.exp(-((x / (SW - 1) - 0.52) ** 2) * 3.2) for x in range(SW)]
    for y in range(SH):
        t = y / (SH - 1)
        br = BG_TOP[0] + (BG_BOT[0] - BG_TOP[0]) * t
        bg = BG_TOP[1] + (BG_BOT[1] - BG_TOP[1]) * t
        bb = BG_TOP[2] + (BG_BOT[2] - BG_TOP[2]) * t
        gy = math.exp(-((t - 0.54) ** 2) * 4.2)
        dy = (t - 0.54)
        for x in range(SW):
            dx = x / (SW - 1) - 0.52
            glow = gx[x] * gy
            r = br + 78 * glow
            g = bg + 50 * glow
            b = bb + 20 * glow
            vig = 1.0 - 0.55 * min(1.0, dx * dx * 1.5 + dy * dy * 1.7)
            r *= vig
            g *= vig
            b *= vig
            put(px, x, y, (int(clamp(r, 0, 255)), int(clamp(g, 0, 255)),
                           int(clamp(b, 0, 255))), 1)


# geometry ------------------------------------------------------------------
DCX, DCY = 0.400 * SW, 0.545 * SH       # drum head centre
DRX, DRY = 0.205 * SW, 0.118 * SH       # head radii
DBOT = 0.800 * SH                        # shell bottom
CCX, CCY = 0.735 * SW, 0.345 * SH       # cymbal centre
CRX, CRY = 0.235 * SW, 0.130 * SH       # cymbal radii


def ground(px):
    soft(px, DCX, DBOT + 0.030 * SH, DRX * 1.30, INK, 0.55, 2.0)
    soft(px, DCX, DBOT + 0.010 * SH, DRX * 0.95, GOLD_DEEP, 0.10, 1.4)


def cymbal(px):
    # stand, angled behind the drum
    taper(px, CCX, CCY + CRY * 0.55, CCX - 0.085 * SW, 0.95 * SH,
          0.011 * SW, 0.009 * SW, INK, 1.0)
    taper(px, CCX - 2 * SS, CCY + CRY * 0.55, CCX - 0.085 * SW - 2 * SS,
          0.95 * SH, 0.004 * SW, 0.003 * SW, STEEL, 0.55)

    soft(px, CCX, CCY, CRX * 1.10, GOLD, 0.055, 1.2)
    ellipse(px, CCX, CCY, CRX, CRY, BRASS_DARK, 1.0)
    ellipse(px, CCX, CCY + 2 * SS, CRX * 0.985, CRY * 0.985, BRASS, 0.97)
    # lathed grooves
    for f, col, a in ((0.24, BRASS_HI, 0.16), (0.36, BRASS_DARK, 0.20),
                      (0.48, BRASS_HI, 0.16), (0.60, BRASS_DARK, 0.18),
                      (0.72, BRASS_HI, 0.14), (0.84, BRASS_DARK, 0.16)):
        ellipse_ring(px, CCX, CCY, CRX * f, CRY * f, 2.0 * SS, col, a)
    # worn sheen upper left, darker lower right
    soft(px, CCX - 0.30 * CRX, CCY - 0.34 * CRY, CRX * 0.55, BRASS_HI, 0.30, 1.3)
    soft(px, CCX + 0.24 * CRX, CCY + 0.42 * CRY, CRX * 0.62, BRASS_DARK, 0.28, 1.2)
    # outer rim
    ellipse_ring(px, CCX, CCY, CRX, CRY, 3.4 * SS, GOLD_HI, 0.85)
    ellipse_ring(px, CCX, CCY, CRX * 0.972, CRY * 0.972, 1.8 * SS, BRASS_DARK, 0.55)
    arc(px, CCX, CCY, CRX * 0.985, CRY * 0.985, math.pi * 1.05, math.pi * 1.62,
        2.6 * SS, GOLD_HI, 0.95)
    # bell
    bell_rx, bell_ry = CRX * 0.155, CRY * 0.34
    ellipse(px, CCX, CCY - 2 * SS, bell_rx, bell_ry, BRASS, 1.0)
    ellipse_ring(px, CCX, CCY - 2 * SS, bell_rx, bell_ry, 2.4 * SS, BRASS_HI, 0.70)
    soft(px, CCX - bell_rx * 0.22, CCY - bell_ry * 0.30, bell_rx * 0.55,
         CREAM, 0.45, 1.3)
    circle(px, CCX, CCY - 2 * SS, 2.2 * SS, GOLD_HI, 0.9)


def drum(px):
    span = DBOT - DCY
    # shell body with cylindrical shading and a lacquer sheen
    for y in range(int(DCY), int(DBOT) + 1):
        t = (y - DCY) / span
        hw = DRX * (0.996 + 0.020 * t)
        ao = 0.70 + 0.30 * math.sin(math.pi * clamp(t))
        for x in range(int(DCX - hw), int(DCX + hw) + 1):
            u = (x - DCX) / hw
            light = 0.40 + 0.60 * math.sin(math.pi * clamp((u + 1) * 0.5))
            spec = 0.34 * math.exp(-(((u + 0.30) / 0.20) ** 2)) * (0.55 + 0.45 * math.sin(math.pi * t))
            grain = 0.040 * math.sin(y * 0.052 + x * 0.013) + \
                    0.020 * math.sin(y * 0.017 - x * 0.031)
            f = (0.36 + 0.72 * light) * ao
            r = SHELL[0] * f + SHELL_HI[0] * spec + grain * SHELL_HI[0]
            g = SHELL[1] * f + SHELL_HI[1] * spec + grain * SHELL_HI[1]
            b = SHELL[2] * f + SHELL_HI[2] * spec + grain * SHELL_HI[2]
            put(px, x, y, (int(clamp(r, 0, 255)), int(clamp(g, 0, 255)),
                           int(clamp(b, 0, 255))), 1)
    # bottom cap
    half_ellipse_lower(px, DCX, DBOT, DRX * 0.996, DRY * 0.86, SHELL_DARK, 0.96)
    ellipse_ring(px, DCX, DBOT, DRX * 0.996, DRY * 0.86, 3.2 * SS, GOLD_DEEP, 0.70)
    arc(px, DCX, DBOT, DRX * 0.996, DRY * 0.86, math.pi * 0.10, math.pi * 0.90,
        1.8 * SS, GOLD, 0.55)
    # top head
    ellipse(px, DCX, DCY, DRX, DRY, HEAD, 1.0)
    soft(px, DCX - 0.22 * DRX, DCY - 0.28 * DRY, DRX * 0.72, HEAD_HI, 0.26, 1.25)
    soft(px, DCX + 0.28 * DRX, DCY + 0.36 * DRY, DRX * 0.60, HEAD_DARK, 0.20, 1.2)
    soft(px, DCX, DCY, DRX * 0.96, HEAD_DARK, 0.10, 2.6)
    # top hoop
    ellipse_ring(px, DCX, DCY, DRX, DRY, 7.0 * SS, GOLD, 0.96)
    ellipse_ring(px, DCX, DCY, DRX * 0.986, DRY * 0.986, 2.2 * SS, GOLD_DEEP, 0.60)
    arc(px, DCX, DCY, DRX * 0.999, DRY * 0.999, math.pi * 1.03, math.pi * 1.60,
        3.4 * SS, GOLD_HI, 0.95)
    arc(px, DCX, DCY, DRX * 0.999, DRY * 0.999, math.pi * 0.12, math.pi * 0.88,
        2.0 * SS, GOLD_DEEP, 0.55)
    # tension rods and lugs
    for u in (-0.86, -0.47, 0.47, 0.86):
        xt = DCX + u * DRX
        ytop = DCY + DRY * math.sqrt(max(0.0, 1 - u * u)) * 0.92
        ybot = DBOT - DRY * 0.28
        taper(px, xt, ytop, xt, ybot, 3.4 * SS, 3.4 * SS, INK, 0.55)
        taper(px, xt, ytop, xt, ybot, 1.8 * SS, 1.8 * SS, GOLD_DEEP, 0.95)
        taper(px, xt - 1.1 * SS, ytop, xt - 1.1 * SS, ybot, 0.9 * SS, 0.9 * SS,
              GOLD_HI, 0.55)
        ly = DCY + 0.44 * span
        circle(px, xt, ly, 0.011 * SW, GOLD_DEEP, 0.95)
        circle(px, xt, ly, 0.008 * SW, GOLD, 0.95)
        circle(px, xt - 0.002 * SW, ly - 0.002 * SW, 0.003 * SW, GOLD_HI, 0.75)


def waveform(px):
    x0, x1 = DCX - 0.80 * DRX, DCX + 0.80 * DRX
    ybase = DCY - 0.01 * DRY
    amp0 = 0.56 * DRY
    pts = []
    n = 240
    for k in range(n + 1):
        t = k / n
        env = (1.0 - t) ** 1.05
        amp = amp0 * env + 1.0 * SS
        y = ybase + amp * math.sin(math.tau * 3.3 * t)
        pts.append((x0 + (x1 - x0) * t, y, env))
    for x, y, env in pts:
        soft(px, x, y, (8.0 + 5.0 * env) * SS, GOLD, 0.022, 1.4)
    # engraved dark-amber line with a lit top edge: reads on the cream head
    for x, y, env in pts:
        circle(px, x, y, (2.5 + 1.0 * env) * SS, GOLD_DEEP, 0.90)
    for x, y, env in pts:
        circle(px, x - 0.6 * SS, y - 0.8 * SS, (1.1 + 0.4 * env) * SS,
               GOLD_HI, 0.92)
    # impact point where the head is struck
    soft(px, x0, ybase, 0.030 * SW, GOLD, 0.10, 1.6)
    circle(px, x0, ybase, 2.4 * SS, GOLD_DEEP, 0.95)
    circle(px, x0 - 0.6 * SS, ybase - 0.6 * SS, 0.9 * SS, CREAM, 0.90)


def sticks(px):
    for (x0, y0, x1, y1) in (
        (0.140 * SW, 0.910 * SH, 0.630 * SW, 0.550 * SH),
        (0.680 * SW, 0.910 * SH, 0.190 * SW, 0.550 * SH),
    ):
        taper(px, x0, y0, x1, y1, 0.0235 * SW, 0.0125 * SW, INK, 0.75)
        taper(px, x0, y0, x1, y1, 0.0190 * SW, 0.0095 * SW, WOOD, 1.0)
        taper(px, x0, y0, x1, y1, 0.0080 * SW, 0.0035 * SW, WOOD_DARK, 0.55)
        taper(px, x0 - 0.004 * SW, y0 - 0.004 * SW, x1 - 0.003 * SW,
              y1 - 0.003 * SW, 0.0055 * SW, 0.0022 * SW, WOOD_HI, 0.70)
        circle(px, x1, y1, 0.0105 * SW, WOOD_DARK, 0.9)
        circle(px, x1, y1, 0.0082 * SW, CREAM, 0.95)
        circle(px, x1 - 0.0016 * SW, y1 - 0.0016 * SW, 0.0030 * SW, HEAD_HI, 0.9)


def details(px):
    for u, v, r, a in (
        (0.540, 0.150, 0.012, 0.55),
        (0.905, 0.205, 0.010, 0.50),
        (0.845, 0.510, 0.008, 0.40),
        (0.305, 0.255, 0.009, 0.45),
        (0.735, 0.760, 0.007, 0.35),
        (0.170, 0.610, 0.007, 0.30),
    ):
        sparkle(px, u * SW, v * SH, r * SW, GOLD, a)


def draw():
    px = bytearray(SW * SH * 3)
    background(px)
    ground(px)
    cymbal(px)
    drum(px)
    waveform(px)
    sticks(px)
    details(px)

    out = bytearray(W * H * 3)
    for y in range(H):
        for x in range(W):
            r = g = b = 0
            for dy in range(SS):
                for dx in range(SS):
                    i = ((y * SS + dy) * SW + (x * SS + dx)) * 3
                    r += px[i]
                    g += px[i + 1]
                    b += px[i + 2]
            n = SS * SS
            j = (y * W + x) * 3
            out[j] = r // n
            out[j + 1] = g // n
            out[j + 2] = b // n
    return out


def png(rgb):
    raw = bytearray()
    for y in range(H):
        raw.append(0)
        raw.extend(rgb[y * W * 3:(y + 1) * W * 3])

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + \
            struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
            + chunk(b"IEND", b""))


def preview(rgb, cols=96):
    ramp = " .:-=+*#%@"
    rows = max(1, int(cols * H / W / 2.0))
    for ry in range(rows):
        line = ""
        for rx in range(cols):
            x = min(W - 1, int(rx * W / cols))
            y = min(H - 1, int(ry * H / rows))
            j = (y * W + x) * 3
            lum = (rgb[j] * 0.299 + rgb[j + 1] * 0.587 + rgb[j + 2] * 0.114) / 255.0
            line += ramp[min(len(ramp) - 1, int(lum * len(ramp)))]
        print(line)


def main():
    root = Path(__file__).resolve().parents[1]
    rgb = draw()
    data = png(rgb)
    icon = root / "firmware" / "physical-drummer" / "icon.png"
    icon.parent.mkdir(parents=True, exist_ok=True)
    icon.write_bytes(data)
    card = root / "docs" / "card.png"
    card.parent.mkdir(parents=True, exist_ok=True)
    card.write_bytes(data)
    print("wrote %s" % icon)
    print("wrote %s" % card)
    if "--preview" in sys.argv[1:]:
        preview(rgb)


if __name__ == "__main__":
    main()
