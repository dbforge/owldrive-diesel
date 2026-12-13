/* See track_tape.h. Integer-only. */
#include "track_tape.h"
#include <stdio.h>
#include <string.h>

/* Distinct units in the order of the frame pictures (tools/trackowl_tape_gen.py UNITS); Latin-1 \260 = degree. */
const char *const TT_UNITS[TT_NUNITS] = {"", "bar", "km/h", "1/min", "\260C", "%", "\260KW", "g"};

/* order = TD_NAMES: BOOST RPM SPEED OILPRESS COOLANT TRANS INTAKE AFR RAIL LOAD THROTTLE TIMING G FUELST FUELLT PEAKBOOST OILTEMP.
 * Raw units as trackdial_raw(): boost in mbar, lambda in milli-lambda (German units, 2026-12-13). */
const tt_def TT_DEF[TT_CAT] = {
    {"LADEDR",   "bar",  500,  1000, 2, 0, 0, 0},
    {"DREHZ",    "1/min", 500, 1,   0, 1, -1000000, 4500},  /* diesel: red above 4500 1/min (was 6500 for the B58) */
    {"TEMPO",    "km/h", 10,   1,   0, 0, 0, 0},
    {"\326LDR.",  "bar",  50,   100, 1, 0, 0, 0},
    {"K\334HLM.", "\260C", 100,  10,  0, 1, 700, 1150},    /* user 2026-12-13: 70 .. 115 C */
    {"GETR.",    "\260C", 100,  10,  0, 1, 600, 1100},
    {"ANSAUG",   "\260C", 100,  10,  0, 0, 0, 0},
    {"LAMBDA",   "",     100,  1000, 2, 0, 0, 0},
    {"RAIL",     "bar",  10000, 100, 0, 0, 0, 0},
    {"LAST",     "%",    100,  10,  0, 0, 0, 0},
    {"DK",       "%",    100,  10,  0, 0, 0, 0},
    {"Z\334NDW.", "\260KW", 50,  10,  1, 0, 0, 0},
    {"BESCHL",   "g",    200,  1000, 2, 0, 0, 0},
    {"GK KZ",    "%",    50,   10,  1, 0, 0, 0},
    {"GK LG",    "%",    50,   10,  1, 0, 0, 0},
    {"MAX LD",   "bar",  500,  1000, 2, 0, 0, 0},
    {"\326LTEMP", "\260C", 100,  10,  0, 1, 700, 1250},    /* user 2026-12-13: 70 .. 125 C */
};

unsigned tt_unit_index(unsigned cat) {
    unsigned i;
    if (cat >= (unsigned)TT_CAT) return 0;
    for (i = 0; i < (unsigned)TT_NUNITS; ++i) if (!strcmp(TT_UNITS[i], TT_DEF[cat].unit)) return i;
    return 0;
}

void tt_fmt(char *out, unsigned cap, long raw, long div, int dec) {
    long scale = dec == 2 ? 100 : dec == 1 ? 10 : 1;
    long v, a, ip, fp;
    int neg;
    if (!cap) return;
    if (div <= 0) div = 1;
    v = raw * scale;                                   /* round to the shown precision, half away from zero */
    v = v >= 0 ? (v + div / 2) / div : -((-v + div / 2) / div);
    neg = v < 0; a = neg ? -v : v; ip = a / scale; fp = a % scale;
    if (dec == 2)      snprintf(out, cap, "%s%ld,%02ld", neg ? "-" : "", ip, fp);     /* German decimal comma */
    else if (dec == 1) snprintf(out, cap, "%s%ld,%ld", neg ? "-" : "", ip, fp);
    else               snprintf(out, cap, "%s%ld", neg ? "-" : "", ip);
}

int tt_state(unsigned cat, long raw) {
    if (cat >= (unsigned)TT_CAT || !TT_DEF[cat].has_lim) return TT_OK;
    if (raw < TT_DEF[cat].lo) return TT_COLD;
    if (raw > TT_DEF[cat].hi) return TT_HOT;
    return TT_OK;
}

static long floor_to(long v, long m) {                  /* largest multiple of m that is <= v, also below zero */
    long q = v / m;
    if (v % m != 0 && v < 0) --q;
    return q * m;
}

/* Decimals for scale numbers: enough to tell two neighbouring majors apart, never more than the value's own. */
static int scale_dec(const tt_def *d) {
    if (d->major % d->div == 0) return 0;
    if ((d->major * 10) % d->div == 0) return d->dec < 1 ? 1 : 1;
    return 2;
}

void tt_vertical(unsigned cat, long raw, unsigned *phase, tt_num num[TT_VNUM]) {
    static const int ks[4] = {2, 1, 0, -1};            /* majors above (+) and below (-) the one just under the value */
    const tt_def *d;
    long base, off;
    unsigned i, n = 0;
    for (i = 0; i < (unsigned)TT_VNUM; ++i) { num[i].visible = 0; num[i].rel = 0; num[i].text[0] = 0; }
    *phase = 0;
    if (cat >= (unsigned)TT_CAT) return;
    d = &TT_DEF[cat];
    base = floor_to(raw, d->major);
    off = (raw - base) * TT_VPX / d->major;             /* 0..63: how far the major at `base` sits BELOW the centre */
    *phase = (unsigned)(off * TT_VPHASES / TT_VPX);
    off = (long)*phase * (TT_VPX / TT_VPHASES);         /* numbers follow the tick picture exactly */
    for (i = 0; i < 4u && n < (unsigned)TT_VNUM; ++i) {
        int rel = (int)off - ks[i] * TT_VPX;
        int a = rel < 0 ? -rel : rel;
        if (a > 56 && a < 108) {                        /* clear of the window (text is ~40 px tall, emulator 2026-12-13) and of the tape ends */
            num[n].visible = 1; num[n].rel = rel;
            tt_fmt(num[n].text, sizeof num[n].text, base + ks[i] * d->major, d->div, scale_dec(d));
            ++n;
        }
    }
}

void tt_rpm(long rpm, unsigned *phase, tt_num num[TT_HNUM]) {
    long base, off;
    unsigned i, n = 0;
    int k;
    for (i = 0; i < (unsigned)TT_HNUM; ++i) { num[i].visible = 0; num[i].rel = 0; num[i].text[0] = 0; }
    if (rpm < 0) rpm = 0;
    if (rpm > 20000) rpm = 20000;
    base = floor_to(rpm, 500);
    off = (rpm - base) * TT_HPX / 500;                  /* 0..149: how far the major at `base` sits LEFT of the centre */
    *phase = (unsigned)(off * TT_HPHASES / TT_HPX);
    off = (long)*phase * (TT_HPX / TT_HPHASES);
    for (k = -3; k <= 4 && n < (unsigned)TT_HNUM; ++k) {
        int rel = k * TT_HPX - (int)off;
        int a = rel < 0 ? -rel : rel;
        long v = base + (long)k * 500;
        if (a > 165 && a < 530 && v >= 0) {             /* clear of the window (230 wide) and inside the tape */
            num[n].visible = 1; num[n].rel = rel;
            snprintf(num[n].text, sizeof num[n].text, "%ld", v);
            ++n;
        }
    }
}
