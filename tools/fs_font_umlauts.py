#!/usr/bin/env python3
"""Add the German letters (Ä Ö Ü ä ö ü ß, Latin-1 C4 D6 DC E4 F6 FC DF) to the full-screen font src/fullscreen/fs_font_data.c.

The font file was generated from Barlow Condensed SemiBold (SIL OFL 1.1) by a generator that is not in the repository.
This script parses the existing tables, checks that Pillow renders the glyphs already there the same way, and appends the seven letters as glyph indices 97..103 of every size. fs_draw.c maps them.

usage: python3 tools/fs_font_umlauts.py <BarlowCondensed-SemiBold.ttf> [--check]
"""
import re, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

SRC = Path(__file__).resolve().parent.parent / "src/fullscreen/fs_font_data.c"
NEW = "ÄÖÜäöüß"        # appended in this order after index 96 (middle dot)
BASE = 97


def parse(text):
    fonts = re.findall(r"\{(\d+),(\d+),(\d+),fs_g(\d+),fs_a\d+\}", text)
    out = []
    for size, asc, height, tag in fonts:
        a = re.search(r"static const unsigned char fs_a%s\[\] = \{(.*?)\};" % tag, text, re.S).group(1)
        g = re.search(r"static const fs_glyph fs_g%s\[\] = \{(.*?)\n\};" % tag, text, re.S).group(1)
        alpha = [int(x) for x in a.replace("\n", "").split(",") if x.strip()]
        glyphs = [tuple(int(v) for v in m) for m in re.findall(r"\{(-?\d+),(-?\d+),(-?\d+),(-?\d+),(-?\d+),(-?\d+)\}", g)]
        out.append(dict(size=int(size), asc=int(asc), height=int(height), tag=tag, alpha=alpha, glyphs=glyphs))
    return out


def render(font, ch):
    """glyph as (w, h, xo, yo, adv, bytes) in the format of the existing tables: the cell is the advance wide and
    starts at the pen (xo 0); rows are cropped to the ink, yo counts from the ascender line (Pillow anchor 'la')"""
    adv = int(round(font.getlength(ch)))
    asc, desc = font.getmetrics()
    im = Image.new("L", (adv, asc + desc), 0)
    ImageDraw.Draw(im).text((0, 0), ch, font=font, fill=255)
    bb = im.getbbox()
    if not bb:
        return (0, 0, 0, 0, adv, b"")
    rows = im.crop((0, bb[1], adv, bb[3]))
    return (adv, bb[3] - bb[1], 0, bb[1], adv, rows.tobytes())


def glyph_bytes(f, gi):
    off, w, h, xo, yo, adv = f["glyphs"][gi]
    return w, h, xo, yo, adv, bytes(f["alpha"][off:off + w * h])


def check(f, font):
    """mean alpha difference per pixel against the existing glyphs (0 = identical), -1 = geometry differs"""
    diff = n = 0
    for ch in "AHaosu0":
        ref, got = glyph_bytes(f, ord(ch) - 32), render(font, ch)
        if ref[:5] != got[:5]:
            return -1
        diff += sum(abs(a - b) for a, b in zip(ref[5], got[5])); n += len(ref[5])
    return diff / max(1, n)


def main():
    ttf = sys.argv[1]
    text = SRC.read_text()
    fonts = parse(text)
    for f in fonts:
        if len(f["glyphs"]) != BASE:
            sys.exit("fs_g%s has %d glyphs, expected %d (already extended?)" % (f["tag"], len(f["glyphs"]), BASE))
    for f in fonts:
        font = ImageFont.truetype(ttf, f["size"])
        d = check(f, font)
        print("size %2d: difference to the existing glyphs %s" % (f["size"], "GEOMETRY DIFFERS" if d < 0 else "%.2f" % d))
        if d < 0 or d > 8:
            sys.exit("rendering does not match the existing font; nothing written")
        alpha, glyphs = list(f["alpha"]), list(f["glyphs"])
        for ch in NEW:
            w, h, xo, yo, adv, data = render(font, ch)
            glyphs.append((len(alpha), w, h, xo, yo, adv))
            alpha.extend(data)
        a_txt = ",\n".join(",".join(str(v) for v in alpha[i:i + 24]) for i in range(0, len(alpha), 24))
        g_txt = ",".join("{%d,%d,%d,%d,%d,%d}" % g for g in glyphs)
        text = re.sub(r"(static const unsigned char fs_a%s\[\] = \{\n).*?(\n\};)" % f["tag"],
                      lambda m: m.group(1) + a_txt + "," + m.group(2), text, count=1, flags=re.S)
        text = re.sub(r"(static const fs_glyph fs_g%s\[\] = \{\n).*?(\n\};)" % f["tag"],
                      lambda m: m.group(1) + g_txt + "," + m.group(2), text, count=1, flags=re.S)
    if "--check" not in sys.argv:
        text = text.replace("do not edit. Barlow", "do not edit. German letters appended by tools/fs_font_umlauts.py. Barlow", 1)
        SRC.write_text(text)
        print("wrote", SRC)


if __name__ == "__main__":
    main()
