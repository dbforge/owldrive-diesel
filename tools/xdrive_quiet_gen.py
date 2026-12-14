# xDrive-Status (XDriveOwl, menu page), "quiet" pictures (user-approved mock-up 2026-12-14; replace the blue
# glowing driveline picture 57000 and its lit shafts 57200..57202):
#   57300 + k (k = 0..10)  car from above in grey line art, front share 5 * k %: the axle with more torque is thicker
#                          and brighter; 57311 = split unknown (both axles alike)
#   57400 + p (p = 0..50)  split bar, front share p % (front light grey, rear white); 57451 = unknown (empty track)
#   57500                  thin divider for the start page
# Rewrites apps/XDriveOwl/XDriveOwl_ALL_Images.zip. Ids must match src/libXDriveOwl.cpp.
#   python tools/xdrive_quiet_gen.py
import io, os, zipfile
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ZIP = os.path.join(ROOT, "apps", "XDriveOwl", "XDriveOwl_ALL_Images.zip")
CAR_W, CAR_H, BAR_W, BAR_H = 540, 250, 540, 18
BODY = (74, 86, 93); FRONT = (201, 211, 216); REAR = (255, 255, 255); TRACK = (43, 52, 57); TYRE = (43, 52, 57)

def car(front_pct, ss=4):
    """front_pct None = unknown: both axles the same mid width."""
    S = ss; im = Image.new("RGBA", (CAR_W * S, CAR_H * S), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    def p(x, y): return (x * S, y * S)
    # body outline (rounded nose on the left = front), prop shaft, gearbox
    d.rounded_rectangle([p(60, 24), p(512, 226)], radius=70 * S, outline=BODY + (255,), width=3 * S)
    d.line([p(128, 125), p(420, 125)], fill=BODY + (255,), width=6 * S)
    d.rectangle([p(236, 110), p(292, 140)], fill=(30, 36, 40, 255), outline=(107, 122, 130, 255), width=2 * S)
    if front_pct is None: wf = wr = 7; cf, cr = FRONT, FRONT
    else:
        share = front_pct / 100.0
        wf = int(round(4 + 14 * share)); wr = int(round(4 + 14 * (1 - share)))
        cf, cr = (FRONT, REAR) if share < 0.5 else (REAR, REAR)
    for x, w, col in ((128, wf, cf), (420, wr, cr)):
        d.line([p(x, 46), p(x, 204)], fill=col + (255,), width=w * S)
        for y in (18, 198):
            d.rounded_rectangle([p(x - 28, y), p(x + 28, y + 34)], radius=6 * S, fill=TYRE + (255,), outline=col + (255,), width=3 * S)
    return im.resize((CAR_W, CAR_H), Image.LANCZOS)

def split(front_pct):
    im = Image.new("RGBA", (BAR_W, BAR_H), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    if front_pct is None:
        d.rectangle([0, 0, BAR_W - 1, BAR_H - 1], fill=TRACK + (255,)); return im
    fw = int(round(BAR_W * front_pct / 100.0))
    if fw > 0: d.rectangle([0, 0, fw - 1, BAR_H - 1], fill=FRONT + (255,))
    d.rectangle([min(fw + 4, BAR_W - 1), 0, BAR_W - 1, BAR_H - 1], fill=REAR + (255,))
    return im

def main():
    pics = {}
    for k in range(11): pics[57300 + k] = car(5 * k)
    pics[57311] = car(None)
    for pc in range(51): pics[57400 + pc] = split(pc)
    pics[57451] = split(None)
    pics[57500] = Image.new("RGBA", (380, 2), BODY + (255,))
    with zipfile.ZipFile(ZIP, "w", zipfile.ZIP_DEFLATED) as z:
        for i in sorted(pics):
            b = io.BytesIO(); pics[i].save(b, "PNG", optimize=True); z.writestr("%d.png" % i, b.getvalue())
    print("pictures:", len(pics))

if __name__ == "__main__":
    main()
