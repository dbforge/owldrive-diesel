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
    {   int la = 1, lo = 1;
        const char *car = "{\"acceleration\":{\"lateral\":-0.00,\"longitudinal\":0.00}}";
        check("CDS acceleration as on the car (2026-12-22)", sport_cds_accel(car, &la, &lo) && la == 0 && lo == 0);
        check("m/s^2 -> milli-g", sport_cds_accel("{\"acceleration\":{\"lateral\":4.9035,\"longitudinal\":-9.807}}", &la, &lo)
              && la == 500 && lo == -1000);
        check("cut payload is not used", !sport_cds_accel("{\"acceleration\":{\"lateral\":-0.00,\"longitudin", &la, &lo));
        check("centre", sport_g2_index(0, 0) == 12u * 25u + 12u);
        check("speeding up: dot down", sport_g2_index(0, 300) == 16u * 25u + 12u);
        check("braking hard: dot at the top ring", sport_g2_index(0, -1200) == 0u * 25u + 12u);
        check("left turn: dot right", sport_g2_index(450, 0) == 12u * 25u + 6u + 12u);
        check("diagonal limited to the ring", sport_g2_index(-900, 900) == (12u + 8u) * 25u + 12u - 8u);
    }
    puts(bad ? "1 FAILED" : "hold checks passed");
    return bad;
}
