#!/usr/bin/env python3
"""Draw the OBI-WAN icon as a 960x540 PNG using only the Python stdlib.

A dark cinematic panel with a blue lightsaber beam, a few stars and a muted
analog waveform.  No third-party libraries, no external assets.

    python tools/make_icon.py
Writes firmware/obi-wan/icon.png
"""

import math
import struct
import zlib
from pathlib import Path

W, H = 960, 540
OUT = Path(__file__).resolve().parent.parent / "firmware" / "obi-wan" / "icon.png"

NIGHT = (7, 9, 14)
PANEL = (15, 18, 26)
PANEL2 = (23, 29, 42)
AMBER = (255, 159, 28)
GOLD = (242, 193, 78)
CREAM = (255, 240, 208)
MUTED = (154, 133, 112)
DIM = (92, 76, 66)
SABER_GLOW = (26, 64, 112)
SABER = (70, 170, 255)
SABER_CORE = (232, 246, 255)
STEEL = (78, 86, 98)


def blank():
    px = bytearray(W * H * 3)
    for y in range(H):
        t = y / H
        for x in range(W):
            u = x / W
            glow = max(0.0, 1.0 - math.hypot((u - 0.72) * 1.7, (t - 0.24) * 2.2))
            r = NIGHT[0] + int(16 * t + 22 * glow)
            g = NIGHT[1] + int(8 * t + 12 * glow)
            b = NIGHT[2] + int(6 * t + 3 * glow)
            i = (y * W + x) * 3
            px[i] = min(255, r)
            px[i + 1] = min(255, g)
            px[i + 2] = min(255, b)
    return px


def put(px, x, y, c):
    if 0 <= x < W and 0 <= y < H:
        i = (y * W + x) * 3
        px[i], px[i + 1], px[i + 2] = c


def rect(px, x, y, w, h, c):
    for yy in range(y, y + h):
        for xx in range(x, x + w):
            put(px, xx, yy, c)


def frame(px, x, y, w, h, c, t=3):
    rect(px, x, y, w, t, c)
    rect(px, x, y + h - t, w, t, c)
    rect(px, x, y, t, h, c)
    rect(px, x + w - t, y, t, h, c)


def line(px, x0, y0, x1, y1, c, thick=1):
    steps = max(abs(x1 - x0), abs(y1 - y0)) * 2 + 1
    for i in range(steps + 1):
        t = i / steps
        x = int(x0 + (x1 - x0) * t + 0.5)
        y = int(y0 + (y1 - y0) * t + 0.5)
        rect(px, x, y, thick, thick, c)


def disc(px, cx, cy, radius, c, thick=0):
    for y in range(cy - radius, cy + radius + 1):
        for x in range(cx - radius, cx + radius + 1):
            d = math.hypot(x - cx, y - cy)
            if d <= radius and d >= radius - thick:
                put(px, x, y, c)


def draw():
    px = blank()
    # Dark cinematic panel with a fine gold edge.
    rect(px, 40, 40, W - 80, H - 80, PANEL)
    frame(px, 40, 40, W - 80, H - 80, GOLD, 3)
    rect(px, 60, 60, W - 120, 3, DIM)
    rect(px, 60, H - 64, W - 120, 2, DIM)

    # A few distant stars and a faint twin-sun arc.
    for x, y in [(118, 96), (218, 132), (388, 84), (520, 168), (684, 92),
                 (824, 150), (892, 248), (128, 318), (432, 288), (786, 366)]:
        disc(px, x, y, 2, MUTED)
        put(px, x, y, CREAM)
    disc(px, 152, 152, 52, GOLD, 4)
    disc(px, 176, 140, 20, AMBER, 3)

    # Muted analog waveform along the bottom: still a synth underneath.
    for x in range(84, 876):
        ph = ((x - 84) / 210) % 1.0
        y = 430 - (ph * 2 - 1) * 20
        rect(px, x, int(y), 2, 3, DIM)
        put(px, x, int(y) + 3, PANEL2)

    # Lightsaber: wide glow, blue blade, hot core.
    line(px, 276, 424, 742, 118, SABER_GLOW, 24)
    line(px, 276, 424, 742, 118, SABER, 11)
    line(px, 276, 424, 742, 118, SABER_CORE, 3)

    # Hilt: dark steel with two gold bands.
    line(px, 188, 492, 276, 424, STEEL, 28)
    line(px, 188, 492, 276, 424, DIM, 14)
    line(px, 214, 472, 236, 456, GOLD, 32)
    line(px, 250, 460, 268, 446, GOLD, 30)

    # Corner ticks.
    for x, y, dx, dy in [(62, 62, 1, 1), (W - 62, 62, -1, 1), (62, H - 62, 1, -1), (W - 62, H - 62, -1, -1)]:
        line(px, x, y, x + 26 * dx, y, GOLD, 2)
        line(px, x, y, x, y + 26 * dy, GOLD, 2)

    return px


def png(px):
    raw = bytearray()
    for y in range(H):
        raw.append(0)
        for x in range(W):
            i = (y * W + x) * 3
            raw.extend(px[i:i + 3])

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
            + chunk(b"IEND", b""))


if __name__ == "__main__":
    OUT.write_bytes(png(draw()))
    print(f"wrote {OUT.relative_to(OUT.parent.parent.parent)} ({OUT.stat().st_size} bytes)")
