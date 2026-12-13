#!/usr/bin/env python3
"""Launch Owl menu page in German: header title and subtitle (60000) and the drag strip's FINISH mark (60001; START stays).
Same places, colours and sizes as the English pictures. usage: de_images_launch.py --fonts DIR [--dump DIR]"""
from de_images_common import ImageZip, noto, fill_rect, draw_tracked, tracked_width, dump_arg

z = ImageZip("LaunchOwl")
im = z.image(60000)
fill_rect(im, (63, 0, im.width, im.height), (0, 0, 0, 0))    # title and subtitle (the red slash ends at x 61)
title = "BESCHLEUNIGUNGSMESSUNG"                              # the app's menu name; condensed until it fits
for width in range(100, 61, -2):
    f = noto(35, 700, width)
    if tracked_width(f, title, 1.5) <= im.width - 64 - 4:
        break
draw_tracked(im, 64, 40, title, f, (226, 234, 244, 255), 1.5)
draw_tracked(im, 63, 62, "0\u2013100 KM/H \u00b7 100\u2013200 KM/H", noto(16), (110, 125, 146, 255), 3.0)
z.put(60000, im)
im = z.image(60001)
fill_rect(im, (936, 130, 1021, 144), im.getpixel((930, 137)))  # FINISH, left of the red finish line at x 1022
f = noto(15)
draw_tracked(im, 1018 - tracked_width(f, "ZIEL", 7), 142, "ZIEL", f, (115, 131, 151, 255), 7)
z.put(60001, im)
z.save(dump_arg())
