#!/usr/bin/env python3
"""Motordiagnose (Tuning Owl) menu page, quiet look (approved canvas 2026-12-14).
Header + row rules as ONE picture per group (600 x 370, tuning_layout_gen.py FRAME_H): 58000 / 58001 petrol with a
Soll column, 58002 / 58003 diesel without it. Row names 58100-58113 (TR_* order, tuning_rows.h), 58114 empty row;
150 x 44 px, light grey. usage: de_images_tuning.py --fonts DIR [--dump DIR]"""
from PIL import Image, ImageDraw
from de_images_common import ImageZip, noto, fit_width, draw_tracked, dump_arg

W, H = 600, 370                     # GROUP_W x FRAME_H
ROW0, DY = 76, 49                   # first row top inside the picture (ROW0_Y - HEADER_Y), row pitch
TITLE = {58000: "Luft / Kraftstoff / Zündung", 58001: "Leistung / Zustand",
         58002: "Luft / Kraftstoff", 58003: "Leistung / Zustand"}
CAPS = (("Ist", 162), ("Min", 274), ("Max", 386), ("Soll", 498))     # column left edges (tuning_layout_gen.py)
NAMES = ("Ladedruck bar", "Ansaugluft °C", "Lambda", "Raildruck bar", "Zündwinkel °KW", "ZW-Rückn. °KW",
         "Drehmoment Nm", "Drehzahl 1/min", "Leistung PS", "Kühlmittel °C", "Öldruck bar", "Öltemp. °C",
         "Batterie V", "Klopfen max")
TITLE_C, CAP_C, NAME_C = (185, 198, 205, 255), (159, 176, 185, 255), (201, 211, 216, 255)
RULE, ROW_RULE = (74, 86, 93, 255), (47, 56, 62, 255)

z = ImageZip("TuningOwl")
for num, title in TITLE.items():
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    draw_tracked(im, 2, 30, title, noto(26, 500), TITLE_C)
    for text, x in CAPS if num != 58003 else CAPS[:3]:   # diesel: Soll only for the boost target (left group)
        draw_tracked(im, x + 2, 64, text, noto(21, 400), CAP_C)
    d.rectangle((0, ROW0 - 4, W - 1, ROW0 - 3), fill=RULE)
    for k in range(1, 7):
        y = ROW0 + k * DY - 3
        d.line((0, y, W - 1, y), fill=ROW_RULE)
    z.put(num, im)
for i, name in enumerate(NAMES):
    im = Image.new("RGBA", (150, 44), (0, 0, 0, 0))
    draw_tracked(im, 2, 31, name, fit_width(name, 24, 146, 500), NAME_C)
    z.put(58100 + i, im)
z.put(58114, Image.new("RGBA", (150, 44), (0, 0, 0, 0)))
for i, name in ((15, "Getriebeöl °C"),):              # TR_ATF (appended after the empty row, 2026-12-22)
    im = Image.new("RGBA", (150, 44), (0, 0, 0, 0))
    draw_tracked(im, 2, 31, name, fit_width(name, 24, 146, 500), NAME_C)
    z.put(58100 + i, im)
z.drop(58011)
z.save(dump_arg())
