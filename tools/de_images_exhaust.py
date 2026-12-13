#!/usr/bin/env python3
"""Exhaust Owl menu page in German: header subtitle (58000) and the OPEN / CLOSED tiles (AUTO stays AUTO);
drops the DDS logo 59990. Same places, colours and sizes as the English pictures.
usage: de_images_exhaust.py --fonts DIR [--dump DIR]"""
from de_images_common import ImageZip, noto, fill_rect, draw_tracked, tracked_width, dump_arg

IDLE, ACTIVE = (152, 166, 184, 255), (231, 32, 38, 255)
TILES = {58100: ("OFFEN", IDLE), 58101: ("OFFEN", ACTIVE), 58120: ("ZU", IDLE), 58121: ("ZU", ACTIVE)}

z = ImageZip("ExhaustOwl")
im = z.image(58000)
fill_rect(im, (71, 50, im.width, im.height), (0, 0, 0, 0))   # subtitle line (the red slash ends at x 68)
draw_tracked(im, 72, 71, "ABGASKLAPPE", noto(17), (110, 125, 146, 255), 3.5)
z.put(58000, im)
for num, (word, colour) in TILES.items():
    im = z.image(num)
    for y in range(130, 160):                               # card fill of each row, taken left of the text
        fill_rect(im, (24, y, im.width - 24, y + 1), im.getpixel((24, y)))
    f = noto(24)
    draw_tracked(im, (im.width - tracked_width(f, word, 9)) / 2, 153, word, f, colour, 9)
    z.put(num, im)
z.drop(59990)
z.save(dump_arg())
