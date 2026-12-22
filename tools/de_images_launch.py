#!/usr/bin/env python3
"""Beschleunigungsmessung (Launch Owl), quiet look (approved canvas 2026-12-14): divider between the list and the
results (60010), rules under the four time rows (60011), progress bar 60100 + k (k = 0..50, white fill on a dark
track). The English header, drag strip and owl pictures are dropped. usage: de_images_launch.py [--dump DIR]"""
from PIL import Image, ImageDraw
from de_images_common import ImageZip, dump_arg

TRACK, FILL, RULE = (51, 61, 67, 255), (242, 245, 247, 255), (51, 61, 67, 255)
BAR_W, BAR_H = 770, 14

z = ImageZip("LaunchOwl")
for n in (59991, 60000, 60001):
    z.drop(n)
im = Image.new("RGBA", (2, 440), RULE)
z.put(60010, im)
im = Image.new("RGBA", (770, 216), (0, 0, 0, 0))     # a rule 50 px below each row's top (car 2026-12-22: at 45 it
d = ImageDraw.Draw(im)                                 # crossed the text)
for k in range(4):
    y = 56 + 52 * k
    d.line((0, y, 769, y), fill=RULE)
z.put(60011, im)
for k in range(51):
    im = Image.new("RGBA", (BAR_W, BAR_H), TRACK)
    w = round(BAR_W * k / 50)
    if w:
        ImageDraw.Draw(im).rectangle((0, 0, w - 1, BAR_H - 1), fill=FILL)
    z.put(60100 + k, im)
z.save(dump_arg())
