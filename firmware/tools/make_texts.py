"""Builds main/texts.h and assets/font_more.bin from texts.json. Run it after changing a text:
    python3 tools/make_texts.py
Needs Pillow with Raqm, Noto Sans CJK and DejaVu Sans Condensed.

The display knows nothing about scripts, everything is settled here:
- Arabic: every word is one picture, letters joined, under a code of its own (from U+E000), and the words stand in the order they are seen.
- Chinese: characters that Japanese uses too, but draws differently, get a code of their own (from U+F000).
"""
import json, re, struct
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
NOTO, DEJAVU = "/usr/share/fonts/opentype/noto/NotoSansCJK-%s.ttc", "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed%s.ttf"
STYLES = [(500, 26), (500, 36), (700, 26), (700, 36)]
AS_IS = {"T_hm", "T_msl"}  # labels under a clock: hours stay on the left, as in 12:34
texts = json.loads((HERE / "texts.json").read_text())

latin = (HERE.parent / "assets/font.bin").read_bytes()
known = set()
for i in range(struct.unpack("<I", latin[4:8])[0]):
    size, n, at = struct.unpack("<H", latin[10 + 24 * i:12 + 24 * i])[0], struct.unpack("<H", latin[12 + 24 * i:14 + 24 * i])[0], struct.unpack("<I", latin[16 + 24 * i:20 + 24 * i])[0]
    if size == 26: known = {struct.unpack("<H", latin[at + 12 * k:at + 12 * k + 2])[0] for k in range(n)}

draw = {}  # code -> (script, what to draw)
words = {}
def word(w):
    if w not in words:
        words[w] = 0xE000 + len(words)
        draw[words[w]] = ("ar", w)
    return chr(words[w])
def arabic(s, keep):
    parts = re.split(r"( +)", s)
    if not keep: parts = parts[::-1]
    out = ""
    for p in parts:
        # inside a word: numbers and places for names are read from left to right, everything else is Arabic
        bits = [b for b in re.split(r"((?:\+|/|\{\w\}|[0-9A-Za-z·…-])+)", p) if b]
        out += "".join(b if re.fullmatch(r"(?:\+|/|\{\w\}|[0-9A-Za-z·…\- ])+", b) else word(b) for b in reversed(bits))
    return out
for s in texts["ja"].values():
    for c in s:
        if ord(c) not in known: draw[ord(c)] = ("ja", c)
own = {}
def chinese(c):
    if ord(c) in known: return c
    if ord(c) in draw and draw[ord(c)][0] == "ja" and "\u4e00" <= c <= "\u9fff":
        if c not in own:
            own[c] = chr(0xF000 + len(own))
            draw[ord(own[c])] = ("zh", c)
        return own[c]
    draw.setdefault(ord(c), ("zh", c))
    return c
shown = {l: dict(t) for l, t in texts.items()}
shown["zh"] = {k: "".join(map(chinese, s)) for k, s in texts["zh"].items()}
shown["ar"] = {k: arabic(s, k in AS_IS) for k, s in texts["ar"].items()}
for l, t in shown.items():
    for k, s in t.items():
        bad = [c for c in re.sub(r"\{\w\}", "", s) if ord(c) not in known and ord(c) not in draw]
        assert not bad, (l, k, bad)

keys = list(texts["en"])
esc = lambda s: '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'
o = "// Made by tools/make_texts.py from tools/texts.json: change the texts there.\n// Machine translated drafts except English and German: corrections by native speakers are welcome.\n#pragma once\n"
o += "enum { " + ", ".join("L_" + l for l in texts) + ", L_COUNT };\nenum {\n    " + ", ".join(k for k in keys if k[0] == "T") + ",\n    " + ", ".join(k for k in keys if k[0] == "M") + ",\n    TEXTS\n};\n"
o += "static const char *const TEXT[L_COUNT][TEXTS] = {\n"
for l, t in shown.items():
    o += f"    [L_{l}] = {{\n" + "".join(f"        [{k}] = {esc(s)},{'' if s == texts[l][k] else '  // ' + texts[l][k]}\n" for k, s in t.items()) + "    },\n"
(HERE.parent / "main/texts.h").write_text(o + "};\n")

# same format as font.bin: head, one entry per style, glyph tables, then the pictures with 16 steps of grey
glyphs, pictures = [], []
for weight, size in STYLES:
    bold = weight == 700
    fonts = {"ja": ImageFont.truetype(NOTO % ("Bold" if bold else "Medium"), size * 0.88, index=0),
             "zh": ImageFont.truetype(NOTO % ("Bold" if bold else "Medium"), size * 0.88, index=2),
             "ar": ImageFont.truetype(DEJAVU % ("-Bold" if bold else ""), size * 0.84, layout_engine=ImageFont.Layout.RAQM)}
    assert fonts["ja"].getname()[0].endswith("JP") and fonts["zh"].getname()[0].endswith("SC")
    table, px = b"", b""
    for cp in sorted(draw):
        script, s = draw[cp]
        f, kw = fonts[script], {"direction": "rtl", "language": "ar"} if script == "ar" else {}
        im = Image.new("L", (400, 120))
        ImageDraw.Draw(im).text((40, 70), s, font=f, fill=255, anchor="ls", **kw)
        x0, y0, x1, y1 = im.getbbox()
        w, h = x1 - x0, y1 - y0
        assert w < 256 and h < 256, s
        table += struct.pack("<HHbbBBI", cp, round(f.getlength(s, **kw) * 64), x0 - 40, y0 - 70, w, h, len(px))
        p = im.load()
        for y in range(y0, y1):
            row = [min(15, (p[x, y] + 8) // 17) for x in range(x0, x1)] + [0]
            px += bytes(row[k] | row[k + 1] << 4 for k in range(0, w, 2))
    glyphs.append(table); pictures.append(px + bytes(-len(px) % 4))
at = 8 + 24 * len(STYLES)
head, body = b"RTF1" + struct.pack("<I", len(STYLES)), b""
for (weight, size), g, p in zip(STYLES, glyphs, pictures):
    head += struct.pack("<HHHHIIII", weight, size, len(draw), 0, at, at + len(g), at + len(g), 0)
    body += g + p
    at += len(g) + len(p)
(HERE.parent / "assets/font_more.bin").write_bytes(head + body)
print(len(texts), "languages,", len(draw), "extra pictures per style,", len(head + body) // 1024, "KB")
