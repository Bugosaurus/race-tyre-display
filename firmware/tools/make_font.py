#!/usr/bin/env python3
"""Turns Barlow Condensed (SIL Open Font License) into the small bitmap font file for the display.
Usage: make_font.py Medium.ttf Medium-ext.ttf Bold.ttf Bold-ext.ttf out.bin (ext: the file with the letters from 0x100 on)"""
import struct, sys
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

FULL = [chr(c) for c in range(32, 127)] + [chr(c) for c in range(0xA1, 0x100) if c != 0xAD] + [chr(c) for c in range(0x100, 0x180)] + list("–—…€")
MID = [chr(c) for c in range(32, 127)] + list("€£§°`´¨¿¡·")  # also the large key preview
BIG = list(" -.:0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ")
JOBS = [(500, 26, FULL), (500, 36, FULL), (700, 26, FULL), (700, 36, FULL), (700, 60, MID), (700, 140, BIG)]
K = 8  # drawn large and averaged down, so that no hinting bends the letters
fonts = []
for weight, size, chars in JOBS:
    base = 1 if weight == 500 else 3
    f, ext = [ImageFont.truetype(sys.argv[base + i], size * K, layout_engine=ImageFont.Layout.RAQM) for i in (0, 1)]
    has, more = [set(TTFont(sys.argv[base + i]).getBestCmap()) for i in (0, 1)]
    chars = sorted(c for c in set(chars) if ord(c) in has | more)
    pick = lambda c: f if ord(c) in has else ext
    adv = {c: pick(c).getlength(c) for c in chars}
    glyphs, px = [], bytearray()
    for c in chars:
        x0, y0, x1, y1 = pick(c).getbbox(c, anchor="ls")
        gx, gy = x0 // K, y0 // K
        w, h = -(-x1 // K) - gx, -(-y1 // K) - gy
        if x1 <= x0 or y1 <= y0: w = h = gx = gy = 0
        assert -128 <= gx < 128 and -128 <= gy < 128 and w < 256 and h < 256
        off = len(px)
        if w:
            im = Image.new("L", (w * K, h * K)); ImageDraw.Draw(im).text((-gx * K, -gy * K), c, font=pick(c), fill=255, anchor="ls")
            v = [round(p * 15 / 255) for p in im.reduce(K).tobytes()]
            for r in range(h):
                row = v[r * w:(r + 1) * w] + [0] * (w & 1)
                px += bytes(row[i] | row[i + 1] << 4 for i in range(0, len(row), 2))
        glyphs.append(struct.pack("<HHbbBBI", ord(c), round(adv[c] * 64 / K), gx, gy, w, h, off))
    kern = []
    plain = [c for c in chars if ord(c) < 127]
    for i, a in enumerate(plain):
        for j, b in enumerate(plain):
            d = round((f.getlength(a + b) - adv[a] - adv[b]) * 64 / K)
            if d: kern.append(struct.pack("<HHhH", ord(a), ord(b), d, 0))
    while len(px) % 4: px.append(0)
    fonts.append((weight, size, glyphs, kern, bytes(px)))
pos = 8 + 24 * len(fonts); head = struct.pack("<4sI", b"RTF1", len(fonts)); body = b""
for weight, size, glyphs, kern, px in fonts:
    g = pos + len(body); body += b"".join(glyphs)
    k = pos + len(body); body += b"".join(kern)
    p = pos + len(body); body += px
    head += struct.pack("<HHHHIIII", weight, size, len(glyphs), len(kern), g, k, p, 0)
open(sys.argv[5], "wb").write(head + body)
print(len(head + body), "bytes", [(w, s, len(g), len(k)) for w, s, g, k, _ in fonts])
