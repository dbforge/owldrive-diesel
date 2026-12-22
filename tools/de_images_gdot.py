# Sport Owl g circle, two directions (2026-12-22): the car data service gives lateral and longitudinal acceleration
# ("driving.acceleration"), so the dot moves in both directions. Pictures 63000 + 25 * row + col (25 x 25 grid,
# 326 x 326, drawn over the g circle at x 493, y 65): the dot of the old one-direction strip (62220) put at
# (13 + col * 300/24, 13 + row * 300/24). Centre = row 12, col 12. Must match kDot2D0 / SPORT_G2_N in libSportOwl.cpp.
# Rewrites apps/SportOwl/SportOwl_ALL_Images.zip in place; running it twice gives the same pictures.
import io, os, zipfile
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ZIP = os.path.join(ROOT, "apps", "SportOwl", "SportOwl_ALL_Images.zip")
N, SIZE, BASE = 25, 326, 63000

def main():
    with zipfile.ZipFile(ZIP) as z:
        pics = {n: z.read(n) for n in z.namelist()}
    strip = Image.open(io.BytesIO(pics["62220.png"])).convert("RGBA")
    dot = strip.crop(strip.getbbox())
    dw, dh = dot.size
    for r in range(N):
        for c in range(N):
            im = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
            cx, cy = 13 + round(c * 300 / (N - 1)), 13 + round(r * 300 / (N - 1))
            im.paste(dot, (cx - dw // 2, cy - dh // 2), dot)
            b = io.BytesIO(); im.save(b, "PNG", optimize=True); pics["%d.png" % (BASE + r * N + c)] = b.getvalue()
    with zipfile.ZipFile(ZIP, "w", zipfile.ZIP_DEFLATED) as z:
        for n in sorted(pics): z.writestr(n, pics[n])
    print("pictures:", len(pics), " dot", dot.size)

if __name__ == "__main__":
    main()
