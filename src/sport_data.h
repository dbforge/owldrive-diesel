#ifndef SPORT_DATA_H
#define SPORT_DATA_H
#include <signal.h>   /* sig_atomic_t */

/* SportOwl data layer (new app 2026-11-30, the project notes 7 + 13): the iDrive-7-style sport display.
 * READ-ONLY. A LEAN poller (6 reads per cycle, so the bars move quickly even over the cable-free tunnel):
 *   boost     DME 22 4205 (abs hPa, u16*20/256) minus barometric (OBD 01 33)      -> centi-psi
 *   oil temp  DME 22 F075 @5 (s16, deci-Kelvin)                                   -> degC
 *   torque    DME 22 5717 (s16, deci-Nm, delivered)                               -> Nm
 *   rpm       DME 22 4000 @6 (u16 / 2)
 *   power     Nm * rpm / 7121 (same formula as TuningOwl: deci-Nm * rpm / 71210) -> hp
 *   speed     OBD 01 0D (km/h) -> longitudinal g from the speed change over a fixed 250 ms window (coarse;
 *             the real chassis-sensor value is a CDS property whose format is not verified yet).
 * Same DIDs + scalings as tuning_data.c (SGBD-grounded, car-proven for 4205/5717/4000). Integer-only,
 * literal divisors only. Session peaks are tracked here and cleared when *reset changes.
 * Diesel (hsfz_engine_diesel(), e.g. B57 in the M550d): rpm 01 0C, torque 01 62 x 01 63, oil temp 01 5C, boost
 * hsfz_read_charge_hpa(); g from the speed change only (the DME acceleration values are MG1 identifiers). */
#ifdef __cplusplus
extern "C" {
#endif

enum { SP_BOOST, SP_OILT, SP_TORQUE, SP_RPM, SP_SPEED, SP_BARO, SP_LAT, SP_GEAR, SP_N };   /* bit i of valid = value i fresh */

typedef struct {
    volatile unsigned seq;      /* odd = write in progress */
    int connected;
    unsigned valid;
    int boost_cpsi;             /* gauge pressure, centi-psi (negative = vacuum) */
    int oilt_C;
    int torque_Nm;
    unsigned rpm;
    int hp;
    int speed_kph;
    int long_mg;                /* longitudinal acceleration, milli-g (+ = accelerating) */
    int lat_mg;                 /* lateral acceleration, milli-g (DME 22 4812; sign CAR-VERIFY); valid bit SP_LAT */
    int boost_peak_cpsi, torque_peak_Nm, hp_peak, oilt_peak_C, g_peak_mg;   /* session peaks */
    int grouped;                /* 1 = the five plain values came in one request this round */
    int gear;                   /* B57: 1..8, 0 = standing / N / P (EGS 22 DA2E); valid bit SP_GEAR */
} sport_frame;

int sport_poll_run(const char *host, unsigned port, sport_frame *frame,
                   volatile sig_atomic_t *running, volatile sig_atomic_t *reset);

/* Bar position 0..SPORT_STEPS for a value on the scale lo..hi (clamped). Literal-free of runtime division
 * by a variable: callers pass the span as a constant via the helpers below. */
enum { SPORT_STEPS = 40 };
unsigned sport_step_boost(int cpsi);     /* 0..50 psi   */
unsigned sport_step_oil(int degC);       /* 50..150 C   */
unsigned sport_step_torque(int nm);      /* 0..800 Nm   */
unsigned sport_step_hp(int hp);          /* 0..800 hp   */
unsigned sport_step_scaled(int v, int hi);  /* 0..hi on any scale (hi > 0) */
unsigned sport_step_g(int mg);           /* -900..+900 milli-g -> 0..40 (20 = centre) */

/* g circle in two directions (2026-12-22). The car data service sends "driving.acceleration" as
 * {"acceleration":{"lateral":-0.00,"longitudinal":0.00}} (key names seen on the car; unit assumed m/s^2, ISO axes:
 * longitudinal + = speeding up, lateral + = to the left). sport_cds_accel reads both into milli-g (integer only);
 * returns 1 when both were found. sport_g2_index gives the dot picture 0..SPORT_G2_N^2-1 (row * N + col, centre
 * row/col 12): the dot moves the way the body is pushed, down when speeding up, right in a left turn; the vector is
 * limited to 900 milli-g (the outer ring). */
enum { SPORT_G2_N = 25 };
int sport_cds_accel(const char *json, int *lat_mg, int *lon_mg);
unsigned sport_g2_index(int lat_mg, int lon_mg);

/* Hold of a shown value, like the OEM sport displays: after a pull the value stays at its top for a moment, then
 * falls to the live value (car wish 2026-12-14: torque went straight back to 0 Nm on lifting off). One call per
 * display frame (150 ms): new tops are taken at once, the top stays SPORT_HOLD_FRAMES frames (about 2 s), then
 * moves a third of the way to the live value per frame (about 1 s to fall). An invalid value counts as 0. */
enum { SPORT_HOLD_FRAMES = 14 };
typedef struct { int v; unsigned age; } sport_hold;
int sport_hold_step(sport_hold *h, int live, int valid);

#ifdef __cplusplus
}
#endif
#endif
