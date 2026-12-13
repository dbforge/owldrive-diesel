# Track Owl (menu page), "instrument tapes" (user-approved 2026-12-13): writes build/TrackOwl/TrackOwl.xml and the
# picture set build/TrackOwl/TrackOwl_ALL_Images.zip. The layout numbers here must match build/src/track_tape.h and
# the constants at the top of build/src/libTrackOwl.cpp.
# German texts and units (bar, km/h, 1/min, \u00b0C, %, \u00b0KW, g). Writes apps/TrackOwl/ of this repository.
#   OWL_FONT=/path/to/NotoSans.ttf python tools/trackowl_tape_gen.py      (Noto Sans, SIL OFL; Google Fonts)
import io, os, zipfile
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_XML = os.path.join(ROOT, "apps", "TrackOwl", "TrackOwl.xml"); OUT_ZIP = os.path.join(ROOT, "apps", "TrackOwl", "TrackOwl_ALL_Images.zip")

# ---- layout (page area 1240 x 450, as the old page used) ----
RX, RY, RW, RH = 40, 18, 1160, 78          # engine-speed tape
RCX = RX + RW // 2                         # 620: window centre
TAPES, CW = 7, 150
GAP = (RW - TAPES * CW) / float(TAPES - 1)
TY, TH = 122, 272                          # vertical tapes
TCY = TY + TH // 2                         # 258: window centre
VPX, VPH, HPX, HPH = 64, 16, 150, 30       # px per major / tick pictures per major (track_tape.h)
LBL_H = 49                                 # the head unit's minimum text height

# ---- picture ids ----
ID_VT, ID_HT, ID_VF, ID_HF, ID_LOGO = 64100, 64200, 64300, 64400, 59991
UNITS = ["", "bar", "km/h", "1/min", "\u00b0C", "%", "\u00b0KW", "g"]          # track_tape.c TT_UNITS (same order)
COLOURS = [("orange", (255, 90, 31)), ("white", (223, 231, 238)), ("green", (61, 220, 132)), ("cyan", (34, 211, 238)),
           ("amber", (251, 191, 36)), ("cold", (74, 163, 255)), ("hot", (255, 59, 48)), ("none", (58, 64, 75)),
           ("magenta", (232, 60, 200)), ("purple", (150, 100, 250))]      # rows 8, 9 (user 2026-12-13); rows 0 and 1 are no longer offered
PANEL, BG, MUTE, LINE = (21, 25, 32, 255), (13, 15, 19, 255), (127, 138, 153, 255), (58, 64, 75, 255)

def font(size):
    for f in (os.environ.get("OWL_FONT", ""), "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf"):
        if os.path.isfile(f):
            return ImageFont.truetype(f, size)
    return ImageFont.load_default()

def vticks(phase):
    """Vertical tape: majors every 64 px, three minors between; the major just under the value sits phase*4 px below the centre."""
    im = Image.new("RGBA", (CW, TH), PANEL); d = ImageDraw.Draw(im)
    off = phase * (VPX // VPH); c = TH // 2
    for k in range(-4, 5):
        y = c + off - k * VPX
        d.rectangle([CW - 24, y - 1, CW - 1, y], fill=MUTE)
        for q in (1, 2, 3):
            d.rectangle([CW - 10, y - 1 + q * 16, CW - 1, y + q * 16], fill=LINE)
    return im

def hticks(phase):
    im = Image.new("RGBA", (RW, RH), PANEL); d = ImageDraw.Draw(im)
    off = phase * (HPX // HPH); c = RW // 2
    for k in range(-5, 6):
        x = c - off + k * HPX
        d.rectangle([x - 1, RH - 22, x, RH - 1], fill=MUTE)
        for q in (1, 2, 3, 4):
            d.rectangle([x - 1 + q * 30, RH - 10, x + q * 30, RH - 1], fill=LINE)
    return im

def frame(w, h, rgb, unit, marker=False):
    im = Image.new("RGBA", (w, h + (12 if marker else 0)), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    d.rectangle([0, 0, w - 1, h - 1], fill=BG, outline=rgb + (255,), width=3)
    if unit:
        f = font(17); tw = d.textlength(unit, font=f)
        d.text((w - 10 - tw, h - 28), unit, font=f, fill=MUTE)
    if marker:
        d.polygon([(w // 2, h + 11), (w // 2 - 9, h + 1), (w // 2 + 9, h + 1)], fill=rgb + (255,))
    return im

def build_zip():
    old = {}
    if os.path.isfile(OUT_ZIP):
        with zipfile.ZipFile(OUT_ZIP) as z:
            if "%d.png" % ID_LOGO in z.namelist():
                old[ID_LOGO] = z.read("%d.png" % ID_LOGO)
    assert ID_LOGO in old, "the owl logo picture (59991.png) must be in the existing zip"
    pics = {}
    for p in range(VPH): pics[ID_VT + p] = vticks(p)
    for p in range(HPH): pics[ID_HT + p] = hticks(p)
    for ci, (_, rgb) in enumerate(COLOURS):
        for ui, u in enumerate(UNITS): pics[ID_VF + ci * 8 + ui] = frame(CW + 8, 60, rgb, u)
        pics[ID_HF + ci] = frame(238, 90, rgb, "1/min", marker=True)
    with zipfile.ZipFile(OUT_ZIP, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("%d.png" % ID_LOGO, old[ID_LOGO])
        for i in sorted(pics):
            b = io.BytesIO(); pics[i].save(b, "PNG", optimize=True); z.writestr("%d.png" % i, b.getvalue())
    return len(pics) + 1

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
    # engine speed: ticks 300 (model 60), numbers 310..315 (61..66), frame 301 (67), value 302 (68)
    img(300, 60, ID_HT, RX, RY, RW, RH)
    for n in range(6): lbl(310 + n, 61 + n, RX + 20 + n * 150, RY + 6, 110)
    img(301, 67, ID_HF + 7, RCX - 119, RY - 6, 238, 102)
    lbl(302, 68, RCX - 100, RY + 14, 150)
    # seven tapes: ticks 400+10i (model 200+10i), numbers +1..+3, frame +4, value +5, name +6
    for i in range(TAPES):
        x = int(round(RX + i * (CW + GAP))); c, m = 400 + 10 * i, 200 + 10 * i
        img(c, m, ID_VT, x, TY, CW, TH)
        for n in range(3): lbl(c + 1 + n, m + 1 + n, x + 12, TCY - 110 + n * 60, 100)
        img(c + 4, m + 4, ID_VF + 7 * 8, x - 4, TCY - 30, CW + 8, 60)
        lbl(c + 5, m + 5, x + 12, TCY - 24, 110)
        lbl(c + 6, m + 6, x, TY + TH + 4, CW + 16)
    models.append('      <imageIdModel id="996" imageId="%d" />' % ID_LOGO)
    comps.append('        <image id="9960" model="996">%s</image>' % props(1208, 409, 28, 32, True))
    models.append('      <raDataModel id="110" modelType="Richtext" />')
    cfg = ""
    for k in range(TAPES):
        models.append('      <raDataModel id="%d" modelType="Richtext" />' % (120 + k))
        cfg += '          <label id="%d" model="%d" />\n          <button id="%d" action="%d" text="\u00c4ndern" />\n' % (520 + k, 120 + k, 500 + k, 90 + k)
    cfg += '          <button id="599" action="48" text="Standard wiederherstellen" />\n'
    acts = ['      <hmiAction id="10" target="100" />', '      <hmiAction id="31" target="104" />', '      <hmiAction id="32" target="105" />', '      <raAction id="48" />']
    acts += ['      <raAction id="%d" />' % (40 + c) for c in range(6)] + ['      <raAction id="%d" />' % (90 + k) for k in range(TAPES)]
    colours = "".join('          <button id="%d" action="%d" text="%s" />\n' % (390 + c, 40 + c, n) for c, n in enumerate(["Bernstein", "Gr\u00fcn", "Cyan", "Magenta", "Lila", "Wei\u00df"]))   # no Red / Orange / Blue: state colours and too close to them
    assert len(comps) <= 60, len(comps)
    xml = ("<?xml version='1.0' encoding='utf-8'?>\n"
           "<!-- Track Owl (menu page): instrument tapes. Generated by tools/trackowl_tape_gen.py - do not edit by hand.\n"
           "     %d components on the main page (the head unit shows at most 60). -->\n"
           "<pluginApps>\n  <pluginApp applicationType=\"VehicleInformation\" applicationWeight=\"204\" text=\"Track Owl\">\n"
           "    <entryButton id=\"1\" action=\"10\"><properties><property id=\"23\" value=\"2\" /></properties></entryButton>\n"
           "    <actions>\n%s\n    </actions>\n    <models>\n%s\n    </models>\n    <hmiStates>\n"
           "      <hmiState id=\"100\" text=\"Track Owl\">\n        <optionComponents>\n"
           "          <button id=\"33\" action=\"31\" text=\"Rahmenfarbe\" />\n          <button id=\"34\" action=\"32\" text=\"Anzeigen w\u00e4hlen\" />\n"
           "        </optionComponents>\n        <components>\n%s\n        </components>\n      </hmiState>\n"
           "      <hmiState id=\"104\" parentId=\"100\" text=\"Rahmenfarbe\">\n        <components>\n          <label id=\"389\" model=\"110\" />\n%s        </components>\n      </hmiState>\n"
           "      <hmiState id=\"105\" parentId=\"100\" text=\"Anzeigen w\u00e4hlen\">\n        <components>\n%s        </components>\n      </hmiState>\n"
           "    </hmiStates>\n  </pluginApp>\n</pluginApps>\n") % (len(comps), "\n".join(acts), "\n".join(models), "\n".join(comps), colours, cfg)
    io.open(OUT_XML, "w", encoding="utf-8", newline="\n").write(xml)
    return len(comps)

if __name__ == "__main__":
    print("pictures:", build_zip(), " main-page components:", build_xml())
