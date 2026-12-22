/* sport_data.c — lean read-only DME poller for SportOwl. See sport_data.h for the signal list.
 * Decodes are copied from tuning_data.c / trackdeck_data.c (same DIDs, same literal-divisor scalings).
 * Coexists with other apps through the 127.0.0.1:42861 gateway lease (gw_session.h). */
#define _POSIX_C_SOURCE 200112L
#include "sport_data.h"
#include "hsfz_core.h"
#include "gw_session.h"
#include <poll.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

enum { DME = 0x12 };
enum { TICK_MS = 100, STALE_MS = 3000, DEAD_MS = 4000, G_WINDOW_MS = 250, BARO_EVERY = 50 };

enum { SG_N = 5 };
static const hsfz_item SG[SG_N] = { {0x4205, 2}, {0x5717, 2}, {0x5532, 2}, {0x4812, 2}, {0x5822, 1} };
static int s_group_off;      /* the engine unit refused several values in one request: single requests from then on */

/* Diesel (Bosch DDE): the MG1 identifiers mean other things there, so rpm, actual torque and oil temperature come from
 * standard OBD (01 0C, 01 62 % of the reference torque in 01 63, 01 5C) and boost from hsfz_read_charge_hpa().
 * The B57 DDE (car 2026-12-13) refuses 01 62 / 63 / 5C: there only rpm over OBD, torque from its own value
 * (hsfz_dde_read) and oil temperature from the car's data service (libSportOwl.cpp). */
enum { DG_N = 3 };
static const hsfz_item DG[DG_N] = { {0x0C, 2}, {0x62, 1}, {0x5C, 1} };

static unsigned u16(const unsigned char *p, unsigned o) { return ((unsigned)p[o] << 8) | p[o + 1]; }
static int s16(const unsigned char *p, unsigned o) { int v = (int)u16(p, o); return v >= 0x8000 ? v - 0x10000 : v; }
static int iabs(int v) { return v < 0 ? -v : v; }

static unsigned clamp_step(int n, int span_ok) { (void)span_ok; return n < 0 ? 0u : n > SPORT_STEPS ? (unsigned)SPORT_STEPS : (unsigned)n; }
unsigned sport_step_boost(int cpsi) { return clamp_step((cpsi + 62) / 125, 0); }          /* 5000 cpsi / 40 = 125 */
unsigned sport_step_oil(int degC)   { return clamp_step(((degC - 50) * 2 + 2) / 5, 0); }  /* 100 C / 40 = 2.5     */
unsigned sport_step_torque(int nm)  { return clamp_step((nm + 10) / 20, 0); }             /* 800 / 40 = 20        */
unsigned sport_step_hp(int hp)      { return clamp_step((hp + 10) / 20, 0); }
unsigned sport_step_scaled(int v, int hi) { if (hi <= 0 || v <= 0) return 0u; return clamp_step((v * SPORT_STEPS + hi / 2) / hi, 0); }
/* "key": -1.234 -> -1234 (thousandths), integer only; 0 = not found */
static int cds_milli(const char *json, const char *key, int *out) {
    const char *p = strstr(json, key); int neg = 0, v = 0, frac = 0, nd = 0;
    if (!p) return 0;
    p += strlen(key);
    while (*p == '"' || *p == ':' || *p == ' ') ++p;
    if (*p == '-') { neg = 1; ++p; }
    if (*p < '0' || *p > '9') return 0;
    while (*p >= '0' && *p <= '9') { if (v < 100000) v = v * 10 + (*p - '0'); ++p; }
    if (*p == '.') { ++p; while (*p >= '0' && *p <= '9') { if (nd < 3) { frac = frac * 10 + (*p - '0'); ++nd; } ++p; } }
    while (nd < 3) { frac *= 10; ++nd; }
    v = v * 1000 + frac;
    *out = neg ? -v : v;
    return 1;
}
int sport_cds_accel(const char *json, int *lat_mg, int *lon_mg) {
    int la, lo;
    if (!json || !cds_milli(json, "lateral", &la) || !cds_milli(json, "longitudinal", &lo)) return 0;
    *lat_mg = (la * 1000 + (la < 0 ? -4903 : 4903)) / 9807;   /* m/s^2 x1000 -> milli-g, rounded (g = 9.807 m/s^2) */
    *lon_mg = (lo * 1000 + (lo < 0 ? -4903 : 4903)) / 9807;
    return 1;
}
unsigned sport_g2_index(int lat_mg, int lon_mg) {
    const int half = SPORT_G2_N / 2, per = 900 / (SPORT_G2_N / 2);       /* 75 milli-g per picture step */
    int x = lat_mg, y = lon_mg, r2 = x * x + y * y, row, col;           /* left turn (+lateral) -> dot to the right */
    if (r2 > 900 * 900) {                                               /* onto the outer ring, direction kept */
        int lo = 0, hi = 1 << 15;                                       /* integer square root of r2 */
        while (lo < hi) { int m = (lo + hi + 1) / 2; if (m * m <= r2) lo = m; else hi = m - 1; }
        x = x * 900 / lo; y = y * 900 / lo;
    }
    col = half + (x >= 0 ? (x + per / 2) / per : -((-x + per / 2) / per));
    row = half + (y >= 0 ? (y + per / 2) / per : -((-y + per / 2) / per));
    if (col < 0) col = 0;
    if (col > SPORT_G2_N - 1) col = SPORT_G2_N - 1;
    if (row < 0) row = 0;
    if (row > SPORT_G2_N - 1) row = SPORT_G2_N - 1;
    return (unsigned)(row * SPORT_G2_N + col);
}

unsigned sport_step_g(int mg)       { int n = mg + 900; if (n < 0) n = 0; return clamp_step((n + 22) / 45, 0); }  /* 1800/40 = 45 */

int sport_poll_run(const char *host, unsigned port, sport_frame *frame,
                   volatile sig_atomic_t *running, volatile sig_atomic_t *reset) {
    sport_frame L;
    uint64_t last_ms[SP_N];
    sig_atomic_t last_reset = reset ? *reset : 0;
    unsigned i, cycle = 0, rounds = 0; int grp_fail = 0;
    int fd, yielded = 0, baro_hpa = 1013, abs_hpa = 0, have_abs = 0;
    int have_g = 0, g_speed = 0, g_direct = 0, ref_nm = 0; uint64_t g_at = 0;
    gw_session S;

    memset(&L, 0, sizeof L);
    for (i = 0; i < SP_N; ++i) last_ms[i] = 0;
    hsfz_set_cancel(running);

    while (hsfz_run_ok()) {
        L.connected = 0; frame->seq++; frame->connected = 0; frame->seq++;
        fd = gw_session_open(&S, host, port);
        if (fd < 0) return 0;
        L.connected = 1; have_g = 0; rounds = 0; grp_fail = 0; hsfz_note_dme(fd);

        { uint64_t last_ok = hsfz_mono_ms();
          while (hsfz_run_ok()) {
            uint64_t now = hsfz_mono_ms();
            unsigned char b[128];
            int n, any = 0, tq_fresh = 0, rpm_fresh = 0;

            if (reset && *reset != last_reset) {
                L.boost_peak_cpsi = 0; L.torque_peak_Nm = 0; L.hp_peak = 0; L.oilt_peak_C = 0; L.g_peak_mg = 0;
                last_reset = *reset;
            }

            if (hsfz_engine_diesel()) {
                unsigned got = 0, k; unsigned char v[DG_N * 4]; int tq = 0, lam = 0;
                hsfz_dde_check(fd);                     /* another diesel unit: are the B57 values right there too? */
                const int dde = hsfz_dde_known();
                const unsigned dg_n = dde ? 1u : (unsigned)DG_N;             /* B57: rpm only, the rest is refused */
                if (!dde && !ref_nm && hsfz_read_obd(fd, DME, 0x63, b, 2) >= 2) ref_nm = (int)u16(b, 0);
                if (!dde && rounds && !s_group_off && grp_fail < 2) {
                    unsigned refused = 0, m = hsfz_read_group(fd, DME, 1, DG, DG_N, v, &refused);
                    if (m == (1u << DG_N) - 1u) { got = m; grp_fail = 0; }
                    else if (refused || m) s_group_off = 1;
                    else ++grp_fail;
                }
                if (!got) for (k = 0; k < dg_n; ++k) {
                    if (hsfz_read_obd(fd, DME, DG[k].id, b, DG[k].len) >= (int)DG[k].len) { memcpy(v + 4 * k, b, DG[k].len); got |= 1u << k; }
                }
                L.grouped = (!dde && got == (1u << DG_N) - 1u && rounds && !s_group_off && !grp_fail) ? 1 : 0;
                if (got & 1u) { L.rpm = u16(v, 0) >> 2; last_ms[SP_RPM] = now; any = 1; rpm_fresh = 1; }
                if ((got & 2u) && ref_nm) { L.torque_Nm = ((int)v[4] - 125) * ref_nm / 100; last_ms[SP_TORQUE] = now; any = 1; tq_fresh = 1; }
                if (dde && (hsfz_dde_read(fd, &tq, &lam, 0, 0) & 1u)) { L.torque_Nm = tq; last_ms[SP_TORQUE] = now; any = 1; tq_fresh = 1; }
                if (got & 4u) { L.oilt_C = (int)v[8] - 40; last_ms[SP_OILT] = now; any = 1; }
                n = hsfz_read_charge_hpa(fd, DME);
                if (n >= 0) { abs_hpa = n; have_abs = 1; last_ms[SP_BOOST] = now; any = 1; }
                if (dde && (rounds & 1u)) {             /* gear every second round (EGS 22 DA2E) */
                    int g = hsfz_egs_gear(fd);
                    if (g >= 0) { L.gear = g; last_ms[SP_GEAR] = now; any = 1; } }
                g_direct = 0; ++rounds;
            } else {
            n = hsfz_read_did(fd, DME, 0x4000, b, sizeof b);            /* omnibus block: rpm at offset 6 */
            if (n >= 8) { L.rpm = u16(b, 6) >> 1; last_ms[SP_RPM] = now; any = 1; rpm_fresh = 1; }

            /* The five plain values: 4205 boost (absolute), 5717 delivered torque (deci-Nm), 5532 / 4812 acceleration,
             * 5822 oil temperature. First round: one request each (the proven way, values appear at once). From the
             * second round: all five in ONE request; a refusal or two rounds without an answer -> single requests again.
             * car 2026-12-04: F075 is a test routine, never answered as a read. Plain value: 0x5822 TEMP_OEL u8 raw-60.
             * Acceleration straight from the DME (car 2026-12-05: the speed-derived value stepped in 0.11 g).
             * 22 5532 FZG_LAENGSBESCHL s16 0.001 m/s2 ; 22 4812 FAHRZEUG_QUERBESCHLEUNIGUNG s16 1/640 m/s2.
             * milli-g = m/s2 * 101.97.  A fresh value also keeps SP_SPEED fresh (it gates the g display). */
            { unsigned got = 0, k; unsigned char v[SG_N * 4];
              if (rounds && !s_group_off && grp_fail < 2) {
                  unsigned refused = 0, m = hsfz_read_group(fd, DME, 0, SG, SG_N, v, &refused);
                  if (m == (1u << SG_N) - 1u) { got = m; grp_fail = 0; }
                  else if (refused || m) s_group_off = 1;
                  else ++grp_fail;
              }
              if (!got) for (k = 0; k < SG_N; ++k) {
                  if (k == 4 && !((cycle & 3u) == 0 || !last_ms[SP_OILT])) continue;   /* slow value: every 4th round keeps the g-meter quick */
                  n = hsfz_read_did(fd, DME, SG[k].id, b, sizeof b);
                  if (n >= (int)SG[k].len) { memcpy(v + 4 * k, b, SG[k].len); got |= 1u << k; }
              }
              L.grouped = (got == (1u << SG_N) - 1u && rounds && !s_group_off && !grp_fail) ? 1 : 0;
              if (got & 1u)  { abs_hpa = (int)u16(v, 0) * 20 / 256; have_abs = 1; last_ms[SP_BOOST] = now; any = 1; }
              if (got & 2u)  { L.torque_Nm = s16(v, 4) / 10; last_ms[SP_TORQUE] = now; any = 1; tq_fresh = 1; }
              if (got & 4u)  { L.long_mg = s16(v, 8) * 102 / 1000; g_direct = 1; last_ms[SP_SPEED] = now; any = 1; }
              else g_direct = 0;
              if (got & 8u)  { L.lat_mg = s16(v, 12) * 51 / 320; last_ms[SP_LAT] = now; any = 1; }
              if (got & 16u) { L.oilt_C = (int)v[16] - 60; last_ms[SP_OILT] = now; any = 1; }
              ++rounds; }
            }   /* MG1 */

            if (!g_direct || (cycle & 3u) == 0) {
                n = hsfz_read_obd(fd, DME, 0x0D, b, 1);                 /* vehicle speed */
                if (n >= 1) { L.speed_kph = (int)b[0]; if (!g_direct) last_ms[SP_SPEED] = now; any = 1; }
            }

            if (cycle == 0 || !last_ms[SP_BARO]) {                      /* barometric: changes slowly */
                n = hsfz_read_obd(fd, DME, 0x33, b, 1);
                if (n >= 1) { baro_hpa = (int)b[0] * 10; last_ms[SP_BARO] = now; any = 1; }
            }
            if (++cycle >= BARO_EVERY) cycle = 0;

            if (have_abs) L.boost_cpsi = (abs_hpa - baro_hpa) * 29 / 20;          /* hPa -> centi-psi (x1.45) */
            if (rpm_fresh && tq_fresh) L.hp = L.torque_Nm * (int)L.rpm / 7121;     /* same as TuningOwl */

            /* longitudinal g from the speed change over a fixed ~250 ms window (constant divisor) */
            if (!g_direct && last_ms[SP_SPEED] == now) {
                if (!have_g) { g_speed = L.speed_kph; g_at = now; have_g = 1; }
                else if (now - g_at >= G_WINDOW_MS) {
                    L.long_mg = (L.speed_kph - g_speed) * 28316 / 250;
                    g_speed = L.speed_kph; g_at = now;
                }
            }

            if (last_ms[SP_BOOST] == now && L.boost_cpsi > L.boost_peak_cpsi) L.boost_peak_cpsi = L.boost_cpsi;
            if (tq_fresh && L.torque_Nm > L.torque_peak_Nm) L.torque_peak_Nm = L.torque_Nm;
            if (rpm_fresh && tq_fresh && L.hp > L.hp_peak) L.hp_peak = L.hp;
            if (last_ms[SP_OILT] == now && L.oilt_C > L.oilt_peak_C) L.oilt_peak_C = L.oilt_C;
            if (iabs(L.long_mg) > L.g_peak_mg) L.g_peak_mg = iabs(L.long_mg);
            if (last_ms[SP_LAT] == now && iabs(L.lat_mg) > L.g_peak_mg) L.g_peak_mg = iabs(L.lat_mg);

            if (any) last_ok = now;
            else if (hsfz_link_dead(now, last_ok, DEAD_MS)) break;

            L.valid = 0;
            for (i = 0; i < SP_N; ++i) if (last_ms[i] && now - last_ms[i] < STALE_MS) L.valid |= 1u << i;

            if (!hsfz_run_ok()) break;
            frame->seq++;
            frame->connected = L.connected; frame->valid = L.valid;
            frame->boost_cpsi = L.boost_cpsi; frame->oilt_C = L.oilt_C; frame->torque_Nm = L.torque_Nm;
            frame->rpm = L.rpm; frame->hp = L.hp; frame->speed_kph = L.speed_kph; frame->long_mg = L.long_mg; frame->lat_mg = L.lat_mg;
            frame->boost_peak_cpsi = L.boost_peak_cpsi; frame->torque_peak_Nm = L.torque_peak_Nm;
            frame->hp_peak = L.hp_peak; frame->oilt_peak_C = L.oilt_peak_C; frame->g_peak_mg = L.g_peak_mg; frame->grouped = L.grouped; frame->gear = L.gear;
            frame->seq++;

            if (gw_session_pinged(&S)) { yielded = 1; break; }
            { uint64_t el = hsfz_mono_ms() - now; int idle = el < TICK_MS ? (int)(TICK_MS - el) : 2; poll(0, 0, idle); }
          }
        }
        gw_session_close(&S);
        if (!hsfz_run_ok()) return 0;
        L.connected = 0; frame->seq++; frame->connected = 0; frame->seq++;
        if (yielded) { yielded = 0; gw_session_backoff(); }
    }
    return 0;
}

int sport_hold_step(sport_hold *h, int live, int valid) {
    if (!valid || live < 0) live = 0;
    if (live >= h->v) { h->v = live; h->age = 0; return h->v; }
    if (h->age < SPORT_HOLD_FRAMES) { ++h->age; return h->v; }
    {
        int d = (h->v - live) / 3;
        h->v -= d > 0 ? d : h->v - live;
    }
    return h->v;
}
