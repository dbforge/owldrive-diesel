"""Shared helpers for the German menu-page pictures (tools/de_images_<app>.py).

The scripts open apps/<App>/<App>_ALL_Images.zip, paint over the English words with the picture's own background and
draw the German words in the same place, colour and size. Every run erases the whole text area first, so running a
script twice gives the same pictures. Font: Noto Sans (variable, SIL Open Font License), from Google Fonts
(https://fonts.google.com/noto/specimen/Noto+Sans); pass its folder with --fonts DIR or DE_FONTS=DIR.
Needs Pillow."""
import io, os, sys, zipfile
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def font_dir():
    if "--fonts" in sys.argv:
        return sys.argv[sys.argv.index("--fonts") + 1]
    d = os.environ.get("DE_FONTS")
    if not d:
        sys.exit("pass the folder with NotoSans.ttf: --fonts DIR (or DE_FONTS=DIR)")
    return d


def noto(size, weight=700, width=100):
    f = ImageFont.truetype(os.path.join(font_dir(), "NotoSans.ttf"), size)
    f.set_variation_by_axes([weight, width])
    return f


def tracked_width(font, text, tracking):
    return sum(font.getlength(c) for c in text) + tracking * (len(text) - 1)


def draw_tracked(im, x, baseline, text, font, fill, tracking=0.0):
    """Draw text letter by letter with extra spacing; x = left edge, baseline in pixels."""
    d = ImageDraw.Draw(im)
    for c in text:
        d.text((x, baseline), c, font=font, fill=fill, anchor="ls")
        x += font.getlength(c) + tracking


def fit_width(text, size, max_w, weight=700):
    """Narrowest-needed Noto: full width if it fits, else condense (down to the font's 62 %)."""
    for width in range(100, 61, -2):
        f = noto(size, weight, width)
        if f.getlength(text) <= max_w:
            return f
    return noto(size, weight, 62)


def fill_rect(im, box, rgba):
    """Replace every pixel of box (x0, y0, x1, y1; end exclusive) by rgba (no blending, keeps transparency)."""
    x0, y0, x1, y1 = box
    im.paste(Image.new("RGBA", (x1 - x0, y1 - y0), rgba), (x0, y0))


class ImageZip:
    """Read every picture of apps/<App>/<App>_ALL_Images.zip; save() writes them back under the same names."""

    def __init__(self, app):
        self.path = os.path.join(ROOT, "apps", app, app + "_ALL_Images.zip")
        with zipfile.ZipFile(self.path) as z:
            self.names = [i.filename for i in z.infolist()]
            self.data = {n: z.read(n) for n in self.names}

    def image(self, num):
        return Image.open(io.BytesIO(self.data["%d.png" % num])).convert("RGBA")

    def put(self, num, im):
        b = io.BytesIO()
        im.save(b, "PNG", optimize=True)
        n = "%d.png" % num
        if n not in self.data:               # a new picture
            self.names.append(n)
        self.data[n] = b.getvalue()

    def drop(self, num):
        n = "%d.png" % num
        if n in self.data:
            del self.data[n]
            self.names.remove(n)

    def save(self, dump_dir=None):
        with zipfile.ZipFile(self.path, "w", zipfile.ZIP_DEFLATED) as z:
            for n in self.names:
                z.writestr(n, self.data[n])
        if dump_dir:                         # copies for a contact sheet
            os.makedirs(dump_dir, exist_ok=True)
            for n in self.names:
                open(os.path.join(dump_dir, n), "wb").write(self.data[n])
        print("wrote", os.path.relpath(self.path, ROOT), "(%d pictures)" % len(self.names))


def dump_arg():
    return sys.argv[sys.argv.index("--dump") + 1] if "--dump" in sys.argv else None
