/* Host check for sport_hold_step: a pull to 900 Nm, then lifting off (0 Nm). Prints OK/FAIL lines. Host-only. */
#include "sport_data.h"
#include <stdio.h>

static int bad;
static void check(const char *what, int ok) { printf("  %s %s\n", ok ? "OK  " : "FAIL", what); if (!ok) bad = 1; }

int main(void) {
    sport_hold h = {0, 0}; int k, v = 0, seen_mid = 0;
    check("rises at once", sport_hold_step(&h, 500, 1) == 500 && sport_hold_step(&h, 900, 1) == 900);
    for (k = 0; k < SPORT_HOLD_FRAMES; ++k) v = sport_hold_step(&h, 0, 1);
    check("holds the top about 2 s after lifting off", v == 900);
    for (k = 0; k < 30; ++k) { v = sport_hold_step(&h, 0, 1); if (v > 0 && v < 900) seen_mid = 1; }
    check("then falls smoothly to the live value", seen_mid && v == 0);
    sport_hold_step(&h, 700, 1);
    check("a new pull is taken at once", h.v == 700 && h.age == 0);
    for (k = 0; k < SPORT_HOLD_FRAMES + 30; ++k) v = sport_hold_step(&h, 300, 0);
    check("invalid counts as 0", v == 0);
    for (k = 0; k < SPORT_HOLD_FRAMES + 30; ++k) v = sport_hold_step(&h, -40, 1);
    check("negative live value counts as 0", v == 0);
    puts(bad ? "1 FAILED" : "hold checks passed");
    return bad;
}
