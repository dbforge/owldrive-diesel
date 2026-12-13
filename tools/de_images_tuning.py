#!/usr/bin/env python3
"""Tuning Owl menu page in German: table headers 58000 / 58001 and row names 58100-58113 (58114 = empty row).
Same places, colours and sizes as the English pictures. usage: de_images_tuning.py --fonts DIR [--dump DIR]"""
from de_images_common import ImageZip, noto, fit_width, fill_rect, draw_tracked, dump_arg

TITLE = {58000: "LUFT / KRAFTSTOFF / ZÜNDUNG", 58001: "LEISTUNG / ZUSTAND"}
COLUMNS = (("Soll", 136), ("Ist", 252), ("Min", 369), ("Max", 485))     # left edge = column rule + 6 px
# order = TR_* in src/tuning_rows.h; short forms from the glossary (128 x 44 px pictures)
NAMES = ("Ladedruck", "Ansaugl. °C", "Lambda", "Rail", "Zündw.", "ZW-Rückn.", "Moment",
         "Drehzahl", "PS ber.", "Kühlm. °C", "Öl bar", "Öl °C", "Batt. V", "Klopfen")
BLUE, GREY, AMBER = (79, 195, 247, 255), (150, 160, 172, 255), (255, 179, 0, 255)

z = ImageZip("TuningOwl")
for num, title in TITLE.items():
    im = z.image(num)
    fill_rect(im, (0, 0, im.width, 64), (0, 0, 0, 0))       # header band above the rule at y 67
    draw_tracked(im, 1, 23, title, noto(25), BLUE)
    for text, x in COLUMNS:
        draw_tracked(im, x, 56, text, noto(19, 400), GREY)
    z.put(num, im)
for i, name in enumerate(NAMES):
    im = z.image(58100 + i)
    fill_rect(im, (0, 0, im.width, im.height), (0, 0, 0, 0))
    draw_tracked(im, 2, 30, name, fit_width(name, 26, im.width - 4), AMBER)
    z.put(58100 + i, im)
z.save(dump_arg())
