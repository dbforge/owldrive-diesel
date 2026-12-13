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
    62322: (bar(2.0, 0.5, 1), "bar"), 62300: (bar(2.5, 0.5, 1), "bar"), 62323: (bar(3.0, 0.5, 1), "bar"),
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


def comma(im):
    """g circle: '0.9 g' / '0.6 g' -> '0,9 g' / '0,6 g' (tail under the 2x2 dot at x 215..216)."""
    px = im.load()
    for dot_y in (63, 113):
        for x, y, a in ((215, dot_y + 2, 255), (216, dot_y + 2, 255), (215, dot_y + 3, 255), (214, dot_y + 4, 230), (215, dot_y + 4, 120)):
            px[x, y] = INK[:3] + (a,)
    return im

def main():
    with zipfile.ZipFile(ZIP) as z:
        pics = {n: z.read(n) for n in z.namelist()}
    template = Image.open(io.BytesIO(pics["62300.png"])).convert("RGBA")
    new = {i: scale(template, l, u) for i, (l, u) in SCALES.items()}
    new[62310] = comma(Image.open(io.BytesIO(pics["62310.png"])).convert("RGBA"))
    for i in DROP: pics.pop("%d.png" % i, None)
    for i, im in new.items():
        b = io.BytesIO(); im.save(b, "PNG", optimize=True); pics["%d.png" % i] = b.getvalue()
    with zipfile.ZipFile(ZIP, "w", zipfile.ZIP_DEFLATED) as z:
        for n in sorted(pics): z.writestr(n, pics[n])
    print("pictures:", len(pics), " rewritten:", len(new), " dropped:", len(DROP))

if __name__ == "__main__":
    main()
