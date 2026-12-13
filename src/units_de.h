#ifndef UNITS_DE_H
#define UNITS_DE_H
/* German display units, shared by the menu-page plugins and the full-screen renderer. The data layers keep their
 * internal units (centi-psi, hp); the pages convert here. Strings for the head unit are Latin-1 (as "\260C" in ID6
 * Apps): \260 degree, \344 ae, \366 oe, \374 ue, \304 Ae, \326 Oe, \334 Ue, \337 ss. German decimal comma.
 * Integer-only, literal divisors only (no __aeabi_idiv / soft-FP on the car). Header-only. */
#include <stdio.h>

/* boost gauge pressure: centi-psi (data layers: hPa * 29 / 20) -> millibar */
static inline int de_mbar_from_cpsi(int cpsi) { return cpsi * 20 / 29; }
/* power: hp (Nm * rpm / 7121) -> PS (Nm * rpm / 7023) */
static inline int de_ps_from_hp(int hp) { return hp * 1014 / 1000; }

/* value with `dec` decimals (0..3) and a decimal comma: de_fixed(b, n, 125, 2) -> "1,25", (-5, 1) -> "-0,5" */
static inline void de_fixed(char *out, unsigned cap, int v, int dec) {
    int a = v < 0 ? -v : v;
    const char *s = v < 0 ? "-" : "";
    switch (dec) {
    case 1:  snprintf(out, cap, "%s%d,%01d", s, a / 10, a % 10); break;
    case 2:  snprintf(out, cap, "%s%d,%02d", s, a / 100, a % 100); break;
    case 3:  snprintf(out, cap, "%s%d,%03d", s, a / 1000, a % 1000); break;
    default: snprintf(out, cap, "%s%d", s, a); break;
    }
}
/* boost in bar with two decimals from centi-psi: 1450 -> "1,00" */
static inline void de_bar_from_cpsi(char *out, unsigned cap, int cpsi) { de_fixed(out, cap, de_mbar_from_cpsi(cpsi) / 10, 2); }

#endif
