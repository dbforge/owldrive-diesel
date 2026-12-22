# Motorinstrumente / Track Owl (menu page), "quiet list" design (user-approved mock-up 2026-12-14; replaces the
# instrument tapes of tools/trackowl_tape_gen.py): engine speed as one wide slanted bar with its red zone across the
# top, under it two columns of three values, each a name, the value and a thin bar. No tiles, frames or logo.
# Writes apps/TrackOwl/TrackOwl.xml and apps/TrackOwl/TrackOwl_ALL_Images.zip. The ids and positions here must match
# the constants at the top of src/libTrackOwl.cpp. Texts are head-unit labels (its own font); only the engine-speed
# scale numbers are drawn into a picture.
#   OWL_FONT=/path/to/NotoSans.ttf python tools/trackowl_list_gen.py      (Noto Sans, SIL OFL; Google Fonts)
import io, os, zipfile
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_XML = os.path.join(ROOT, "apps", "TrackOwl", "TrackOwl.xml"); OUT_ZIP = os.path.join(ROOT, "apps", "TrackOwl", "TrackOwl_ALL_Images.zip")

# ---- layout (page area 1280 x 480) ----
X0, W = 70, 1140                     # engine-speed bar
RPM_Y, BAR_Y, BAR_H, SCALE_Y = 4, 62, 22, 90
RPM_MAX, RPM_RED, RPM_STEP = 5000, 4500, 100   # diesel in general
COLS = (70, 685); COL_W = 525        # value rows: two columns of three
ROW_Y0, ROW_DY = 150, 84
VAL_X = 300                          # value text, from the column start
LBL_H = 49                           # the head unit's minimum text height
ROWS = 6
ID_RPM, ID_SCALE, ID_ROW = 64000, 64090, 64100   # rpm bar 64000 + step (0..50); row bars 64100 + 64 * colour + step (0..32)
# petrol engines (2026-12-22, the MG1 cars keep their range): 0..7000 rpm, red from 6500; bar 64300 + step (0..70), scale 64091
P_MAX, P_RED, ID_RPM_P, ID_SCALE_P = 7000, 6500, 64300, 64091
# B57 with four turbos (M550d, DDE 0F 1F E8; 2026-12-23: turns to 5500 rpm): 0..6000, red from 5500; bar 64400 + step, scale 64092
Q_MAX, Q_RED, ID_RPM_Q, ID_SCALE_Q = 6000, 5500, 64400, 64092
STEPS = 32                           # td_step() in src/trackdial_tables.c: 0..32

INK = (201, 211, 216); TRACK = (43, 52, 57); LIVE = (226, 231, 234); RED = (230, 40, 30)
ROW_COLOURS = [LIVE, (108, 182, 255), (255, 90, 60)]   # normal, cold, too hot (tt_state)

def font(size):
    for f in (os.environ.get("OWL_FONT", ""), "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf"):
        if os.path.isfile(f):
            return ImageFont.truetype(f, size)
    raise SystemExit("set OWL_FONT to a TrueType font (Noto Sans)")

def slanted(w, h, fill_w, ss=4, rmax=RPM_MAX, rred=RPM_RED):
    """Engine-speed bar: dark track, white fill up to fill_w, red zone from RPM_RED (see-through where not reached)."""
    S = ss; im = Image.new("RGBA", (w * S, h * S), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    k = 12 * S
    def para(x0, x1, col):
        if x1 <= x0: return
        d.polygon([(x0 + k, 0), (x1, 0), (x1 - k, h * S), (x0, h * S)], fill=col)
    para(0, w * S, TRACK + (255,))
    red0 = int(w * S * rred / rmax)
    para(red0, w * S, RED + (140,))
    para(0, int(fill_w * S), LIVE + (255,))
    if fill_w * S > red0: para(red0, int(fill_w * S), RED + (255,))
    return im.resize((w, h), Image.LANCZOS)

def scale(rmax=RPM_MAX):
    im = Image.new("RGBA", (W, 34), (0, 0, 0, 0)); d = ImageDraw.Draw(im); f = font(19)
    for r in range(0, rmax + 1, 500):
        x = int(round((W - 2) * r / rmax))
        d.rectangle([x, 0, x + 1, 6 if r % 1000 else 9], fill=INK + (255,))
        if r % 1000 == 0:
            t = str(r); tw = d.textlength(t, font=f)
            d.text((min(max(0, x - tw / 2), W - tw), 10), t, font=f, fill=INK + (255,))
    return im

def row_bar(step, col):
    im = Image.new("RGBA", (COL_W, 6), TRACK + (255,)); d = ImageDraw.Draw(im)
    fw = int(round(COL_W * step / float(STEPS)))
    if fw: d.rectangle([0, 0, fw - 1, 5], fill=col + (255,))
    return im

def build_zip():
    pics = {}
    for s in range(RPM_MAX // RPM_STEP + 1): pics[ID_RPM + s] = slanted(W, BAR_H, W * s * RPM_STEP / float(RPM_MAX))
    pics[ID_SCALE] = scale()
    for s in range(P_MAX // RPM_STEP + 1): pics[ID_RPM_P + s] = slanted(W, BAR_H, W * s * RPM_STEP / float(P_MAX), rmax=P_MAX, rred=P_RED)
    pics[ID_SCALE_P] = scale(P_MAX)
    for s in range(Q_MAX // RPM_STEP + 1): pics[ID_RPM_Q + s] = slanted(W, BAR_H, W * s * RPM_STEP / float(Q_MAX), rmax=Q_MAX, rred=Q_RED)
    pics[ID_SCALE_Q] = scale(Q_MAX)
    for ci, col in enumerate(ROW_COLOURS):
        for s in range(STEPS + 1): pics[ID_ROW + 64 * ci + s] = row_bar(s, col)
    with zipfile.ZipFile(OUT_ZIP, "w", zipfile.ZIP_DEFLATED) as z:
        for i in sorted(pics):
            b = io.BytesIO(); pics[i].save(b, "PNG", optimize=True); z.writestr("%d.png" % i, b.getvalue())
    return len(pics)

def props(x, y, w, h, vis=False):
    return ('<properties><property id="20" value="%d" /><property id="21" value="%d" /><property id="9" value="%d" /><property id="10" value="%d" />%s</properties>'
            % (x, y, w, h, '<property id="3" value="true" />' if vis else ""))

def build_xml():
    models, comps = [], []
    def img(cid, mid, first, x, y, w, h):
        models.append('      <imageIdModel id="%d" imageId="%d" />' % (mid, first))
        comps.append('        <image id="%d" model="%d">%s</image>' % (cid, mid, props(x, y, w, h, True)))
    def lbl(cid, mid, x, y, w):
        models.append('      <raDataModel id="%d" modelType="Richtext" />' % mid)
        comps.append('        <label id="%d" model="%d">%s</label>' % (cid, mid, props(x, y, w, LBL_H)))
    # engine speed: name 300 (model 70), value 301 (71), bar 302 (72), scale 303 (73)
    lbl(300, 70, X0, RPM_Y, 400)
    lbl(301, 71, X0 + W - 260, RPM_Y, 260)
    img(302, 72, ID_RPM, X0, BAR_Y, W, BAR_H)
    img(303, 73, ID_SCALE, X0, SCALE_Y, W, 34)
    # rows k = 0..5 (column k % 2, line k / 2): name 400+10k (model 200+10k), value +1, bar +2
    for k in range(ROWS):
        x = COLS[k % 2]; y = ROW_Y0 + (k // 2) * ROW_DY; c, m = 400 + 10 * k, 200 + 10 * k
        lbl(c, m, x, y, VAL_X - 10)
        lbl(c + 1, m + 1, x + VAL_X, y, COL_W - VAL_X)
        img(c + 2, m + 2, ID_ROW, x, y + 56, COL_W, 6)
    cfg = ""
    for k in range(ROWS):
        models.append('      <raDataModel id="%d" modelType="Richtext" />' % (120 + k))
        cfg += '          <label id="%d" model="%d" />\n          <button id="%d" action="%d" text="\u00c4ndern" />\n' % (520 + k, 120 + k, 500 + k, 90 + k)
    cfg += '          <button id="599" action="48" text="Standard wiederherstellen" />\n'
    acts = ['      <hmiAction id="10" target="100" />', '      <hmiAction id="32" target="105" />', '      <raAction id="48" />']
    acts += ['      <raAction id="%d" />' % (90 + k) for k in range(ROWS)]
    xml = ("<?xml version='1.0' encoding='utf-8'?>\n"
           "<!-- Motorinstrumente (Track Owl, menu page): quiet list. Generated by tools/trackowl_list_gen.py - do not edit by hand.\n"
           "     %d components on the main page (the head unit shows at most 60). -->\n"
           "<pluginApps>\n  <pluginApp applicationType=\"VehicleInformation\" applicationWeight=\"204\" text=\"Motorinstrumente\">\n"
           "    <entryButton id=\"1\" action=\"10\"><properties><property id=\"23\" value=\"2\" /></properties></entryButton>\n"
           "    <actions>\n%s\n    </actions>\n    <models>\n%s\n    </models>\n    <hmiStates>\n"
           "      <hmiState id=\"100\" text=\"Motorinstrumente\">\n        <optionComponents>\n"
           "          <button id=\"34\" action=\"32\" text=\"Anzeigen w\u00e4hlen\" />\n"
           "        </optionComponents>\n        <components>\n%s\n        </components>\n      </hmiState>\n"
           "      <hmiState id=\"105\" parentId=\"100\" text=\"Anzeigen w\u00e4hlen\">\n        <components>\n%s        </components>\n      </hmiState>\n"
           "    </hmiStates>\n  </pluginApp>\n</pluginApps>\n") % (len(comps), "\n".join(acts), "\n".join(models), "\n".join(comps), cfg)
    io.open(OUT_XML, "w", encoding="utf-8", newline="\n").write(xml)
    return len(comps)

if __name__ == "__main__":
    print("pictures:", build_zip(), " main-page components:", build_xml())
