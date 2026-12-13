/* Host test for track_tape.c */
#include "track_tape.h"
#include <stdio.h>
#include <string.h>
static int checks, fails;
static void check(int c, const char *m) { ++checks; if (!c) { ++fails; printf("  FAIL %s\n", m); } else printf("  OK   %s\n", m); }
static const tt_num *find(const tt_num *n, unsigned cnt, const char *t) { unsigned i; for (i = 0; i < cnt; ++i) if (n[i].visible && !strcmp(n[i].text, t)) return &n[i]; return 0; }
int main(void) {
    char b[16]; unsigned ph; tt_num v[TT_VNUM], h[TT_HNUM]; unsigned i, cat; long raw; int bad;
    tt_fmt(b, sizeof b, 1420, 100, 1); check(!strcmp(b, "14,2"), "format 14,2 (decimal comma)");
    tt_fmt(b, sizeof b, 1040, 10, 0);  check(!strcmp(b, "104"), "format 104");
    tt_fmt(b, sizeof b, -35, 10, 1);   check(!strcmp(b, "-3,5"), "format -3,5");
    tt_fmt(b, sizeof b, 170, 1000, 2); check(!strcmp(b, "0,17"), "format 0,17");
    tt_fmt(b, sizeof b, 1250, 1000, 2); check(!strcmp(b, "1,25"), "boost 1250 mbar -> 1,25");
    tt_fmt(b, sizeof b, 1045, 10, 0);  check(!strcmp(b, "105"), "format rounds half up");
    check(tt_state(4, 690) == TT_COLD && tt_state(4, 700) == TT_OK && tt_state(4, 1150) == TT_OK && tt_state(4, 1151) == TT_HOT, "coolant 70 .. 115 C");
    check(tt_state(16, 699) == TT_COLD && tt_state(16, 1250) == TT_OK && tt_state(16, 1251) == TT_HOT, "oil 70 .. 125 C");
    check(tt_state(5, 599) == TT_COLD && tt_state(5, 1101) == TT_HOT, "gearbox 60 .. 110 C");
    check(tt_state(1, 4500) == TT_OK && tt_state(1, 4501) == TT_HOT && tt_state(1, 0) == TT_OK, "engine speed: red above 4500 only (diesel)");
    check(tt_state(0, -500) == TT_OK && tt_state(2, 999) == TT_OK, "no limits for boost and speed");
    tt_vertical(4, 960, &ph, v);                          /* coolant 96 C: base 90, 6/10 of 64 px = 38 -> phase 9, off 36 */
    check(ph == 9, "coolant 96: phase 9");
    check(find(v, TT_VNUM, "110") && find(v, TT_VNUM, "110")->rel == 36 - 128, "110 sits 92 px above the centre");
    check(find(v, TT_VNUM, "80") && find(v, TT_VNUM, "80")->rel == 36 + 64, "80 sits 100 px below");
    check(!find(v, TT_VNUM, "90") && !find(v, TT_VNUM, "100"), "90 and 100 are behind the window");
    tt_vertical(3, 410, &ph, v);                          /* oil pressure 4.1 bar, major 0.5 */
    check(find(v, TT_VNUM, "4,5") || find(v, TT_VNUM, "5,0") || find(v, TT_VNUM, "3,5"), "oil pressure scale has one decimal");
    tt_vertical(0, 1300, &ph, v);                         /* boost 1,30 bar, major 0,5 bar */
    check(find(v, TT_VNUM, "2,0") || find(v, TT_VNUM, "0,5") || find(v, TT_VNUM, "2,5"), "boost scale in bar with one decimal");
    tt_vertical(11, -35, &ph, v);                         /* timing -3.5 deg, major 5: base -5 */
    check(ph == (unsigned)((15 * 64 / 50) * 16 / 64), "negative value: phase from the major below");
    bad = 0;
    for (cat = 0; cat < (unsigned)TT_CAT; ++cat)
        for (raw = -3000; raw <= 20000; raw += 7) {
            unsigned n = 0, j;
            tt_vertical(cat, raw, &ph, v);
            if (ph >= (unsigned)TT_VPHASES) bad |= 1;
            for (i = 0; i < (unsigned)TT_VNUM; ++i) if (v[i].visible) {
                int a = v[i].rel < 0 ? -v[i].rel : v[i].rel; ++n;
                if (a <= 56 || a >= 108) bad |= 2;
                for (j = 0; j < i; ++j) if (v[j].visible && !strcmp(v[j].text, v[i].text)) bad |= 4;
            }
            if (n < 1) bad |= 8;
        }
    check(!(bad & 1), "sweep: phase always in range");
    check(!(bad & 2), "sweep: numbers never behind the window or outside the tape");
    check(!(bad & 4), "sweep: no number twice");
    check(!(bad & 8), "sweep: at least one number always shown");
    tt_rpm(4350, &ph, h);                                 /* base 4000, 350/500 of 150 = 105 -> phase 21 */
    check(ph == 21, "4350 rpm: phase 21");
    check(find(h, TT_HNUM, "5000") && find(h, TT_HNUM, "5000")->rel == 300 - 105, "5000 sits 195 px right of the centre");
    check(find(h, TT_HNUM, "3500") && find(h, TT_HNUM, "3500")->rel == -150 - 105, "3500 sits 255 px left");
    check(!find(h, TT_HNUM, "4500") && !find(h, TT_HNUM, "4000"), "4000 and 4500 are behind the window");
    { unsigned c5 = 0; for (i = 0; i < (unsigned)TT_HNUM; ++i) c5 += h[i].visible ? 1u : 0u; check(c5 >= 3, "at least three engine-speed numbers shown"); }
    tt_rpm(700, &ph, h);
    bad = 0; for (i = 0; i < (unsigned)TT_HNUM; ++i) if (h[i].visible && h[i].text[0] == '-') bad = 1;
    check(!bad && find(h, TT_HNUM, "0"), "idle: no negative numbers, 0 is shown");
    for (i = 0; i < (unsigned)TT_CAT; ++i) if (strlen(TT_DEF[i].name) > 6) fails++, printf("  FAIL name too long %s\n", TT_DEF[i].name);
    check(tt_unit_index(2) == 2 && tt_unit_index(7) == 0 && tt_unit_index(16) == 4, "unit index");
    printf("\n%d checks, %s\n", checks, fails ? "FAILED" : "ALL PASSED");
    return fails != 0;
}
