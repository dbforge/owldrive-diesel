# Sport Owl (menu page), German picture texts (2026-12-13): rewrites the scale pictures under the four bars in German
# units (bar, \u00b0C, Nm, PS, decimal comma), puts a comma into the g-circle labels and drops the DDS logo (59990) and
# the scale pictures no longer used. Rewrites apps/SportOwl/SportOwl_ALL_Images.zip in place; running it twice gives
# the same pictures. The scale ids and ranges must match render() in src/libSportOwl.cpp.
#   OWL_FONT=/path/to/NotoSans.ttf python tools/de_images_sport.py      (Noto Sans, SIL OFL; Google Fonts)
import io, os, zipfile
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ZIP = os.path.join(ROOT, "apps", "SportOwl", "SportOwl_ALL_Images.zip")
INK = (201, 211, 216, 255)
X0, X1, AXIS_Y, TICK_Y1, TEXT_Y = 19, 309, 30, 38, 46     # axis line rows 30..31, 2-px ticks down to row 38 (as drawn before)

def bar(hi, step, dec):
    return [("%d" % v if dec == 0 or v == 0 else ("%.*f" % (dec, v)).replace(".", ",")) for v in frange(hi, step)]

def frange(hi, step):
    n = int(round(hi / float(step)))
    return [k * step for k in range(n + 1)]

SCALES = {   # id: (tick labels, unit)
    62322: (bar(2.0, 0.5, 1), "bar"), 62300: (bar(2.5, 0.5, 1), "bar"), 62323: (bar(3.0, 0.5, 1), "bar"), 62324: (bar(4.0, 1.0, 1), "bar"),
    62301: (["50", "75", "100", "125", "150"], "\u00b0C"),
    # Right column (torque, power; x 880): no unit after the scale. It ran past the right edge of the screen on the
    # car (2026-12-13), and the value above the bar already says Nm / PS. 1000 Nm in 200s: the diesel's own size.
    62334: (bar(700, 100, 0), None), 62302: (bar(800, 200, 0), None), 62332: (bar(1000, 200, 0), None),
    62333: (bar(1200, 300, 0), None), 62335: (bar(1400, 350, 0), None),
    62342: (bar(600, 200, 0), None), 62303: (bar(800, 200, 0), None), 62343: (bar(1000, 250, 0), None),
    62344: (bar(1200, 300, 0), None), 62345: (bar(1400, 350, 0), None),
}
DROP = (59990, 62320, 62321, 62330, 62331, 62340, 62341)   # DDS logo; psi/hp scales nothing shows

def font(size):
    for f in (os.environ.get("OWL_FONT", ""), "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf"):
        if os.path.isfile(f):
            return ImageFont.truetype(f, size)
    raise SystemExit("set OWL_FONT to a TrueType font (Noto Sans)")

def scale(template, labels, unit):
    """Keep the slanted bar (rows 0..29) of the old picture, draw axis, ticks, numbers and unit anew."""
    im = Image.new("RGBA", template.size, (0, 0, 0, 0))
    im.paste(template.crop((0, 0, template.width, AXIS_Y)), (0, 0))
    d = ImageDraw.Draw(im); f = font(21 if len(labels) <= 6 else 19)
    d.rectangle([X0, AXIS_Y, X1 + 1, AXIS_Y + 1], fill=INK)
    n = len(labels) - 1; right = 0
    for k, t in enumerate(labels):
        x = X0 + int(round(k * (X1 - X0) / float(n)))
        d.rectangle([x, AXIS_Y, x + 1, TICK_Y1], fill=INK)
        w = d.textlength(t, font=f)
        left = max(4, x + 1 - w / 2.0)
        d.text((left, TEXT_Y), t, font=f, fill=INK); right = left + w
    if unit:
        d.text((max(330, right + 8), TEXT_Y), unit, font=font(21), fill=INK)
    return im


def g_circle(size=380, ss=4):
    """g circle drawn anew (car wish 2026-12-14): same rings, cross and side arcs as before, the labels '0,9 g' and
    '0,6 g' moved up-right just outside their rings, where no line crosses them."""
    S = size * ss; c = S / 2.0
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    GREY, DARK = (143, 151, 156, 255), (91, 104, 112, 255)
    def ring(r, w, col):
        d.ellipse([c - (r + w / 2.0) * ss, c - (r + w / 2.0) * ss, c + (r + w / 2.0) * ss, c + (r + w / 2.0) * ss], outline=col, width=int(w * ss))
    d.rectangle([c - 1 * ss, 26 * ss, c + 1 * ss, 354 * ss], fill=DARK)          # cross
    d.rectangle([20 * ss, c - 1 * ss, 360 * ss, c + 1 * ss], fill=DARK)
    ring(148.5, 3, INK); ring(98.5, 3.5, INK); ring(49.5, 5, GREY)   # 0,9 / 0,6 / 0,3 g (150 px = 0,9 g)
    R, W = 168, 8                                                                 # side arcs, +-25 degrees
    box = [c - (R + W / 2.0) * ss, c - (R + W / 2.0) * ss, c + (R + W / 2.0) * ss, c + (R + W / 2.0) * ss]
    d.arc(box, -25, 25, fill=GREY, width=W * ss); d.arc(box, 155, 205, fill=GREY, width=W * ss)
    im = im.resize((size, size), Image.LANCZOS)
    t = ImageDraw.Draw(im); f = font(17)
    t.text((299, 60), "0,9 g", font=f, fill=INK)                                  # outer ring meets 45 deg at (295, 85)
    t.text((262, 99), "0,6 g", font=f, fill=INK)                                  # middle ring meets 45 deg at (260, 120)
    t.text((228, 135), "0,3 g", font=f, fill=INK)                                 # inner ring meets 45 deg at (225, 155)
    return im

def comma(im):
    """g circle: '0.9 g' / '0.6 g' -> '0,9 g' / '0,6 g' (tail under the 2x2 dot at x 215..216)."""
    px = im.load()
    for dot_y in (63, 113):
        for x, y, a in ((215, dot_y + 2, 255), (216, dot_y + 2, 255), (215, dot_y + 3, 255), (214, dot_y + 4, 230), (215, dot_y + 4, 120)):
            px[x, y] = INK[:3] + (a,)
    return im

LIVE = (226, 231, 234)      # live bar: white like the OEM sport displays (was grey 143,151,156)
HOLD_ALPHA = 0.36           # hold bar: the same white, see-through, up to the value of the last seconds

def recolor(im, rgb, alpha=1.0):
    """Same bar shape (alpha mask), new colour."""
    out = Image.new("RGBA", im.size, (0, 0, 0, 0)); src = im.load(); dst = out.load()
    for y in range(im.height):
        for x in range(im.width):
            a = src[x, y][3]
            if a: dst[x, y] = rgb + (int(round(a * alpha)),)
    return out

def bars(pics):
    """62000..62040 live fill in white; 62400..62440 (new) the hold fill drawn under it (car wish 2026-12-14: after a
    pull the value fell straight back to 0 Nm; the OEM displays keep the top for a moment)."""
    out = {}
    for k in range(41):
        name = "%d.png" % (62000 + k)
        fill = Image.open(io.BytesIO(pics[name])).convert("RGBA")
        out[62400 + k] = recolor(fill, LIVE, HOLD_ALPHA) if fill.getbbox() else fill
        out[62000 + k] = recolor(fill, LIVE) if fill.getbbox() else fill
    return out

def main():
    with zipfile.ZipFile(ZIP) as z:
        pics = {n: z.read(n) for n in z.namelist()}
    template = Image.open(io.BytesIO(pics["62300.png"])).convert("RGBA")
    new = {i: scale(template, l, u) for i, (l, u) in SCALES.items()}
    new[62310] = g_circle()
    new.update(bars(pics))
    for i in DROP: pics.pop("%d.png" % i, None)
    for i, im in new.items():
        b = io.BytesIO(); im.save(b, "PNG", optimize=True); pics["%d.png" % i] = b.getvalue()
    with zipfile.ZipFile(ZIP, "w", zipfile.ZIP_DEFLATED) as z:
        for n in sorted(pics): z.writestr(n, pics[n])
    print("pictures:", len(pics), " rewritten:", len(new), " dropped:", len(DROP))

if __name__ == "__main__":
    main()
