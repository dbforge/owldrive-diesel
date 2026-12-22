#ifndef TUNING_ROWS_H
#define TUNING_ROWS_H
/* TuningOwl row catalogue + customisation (redesign 2026-11-30, the project notes 13).
 * The main page has TR_ROWS rows (0..5 left group, 6..11 right group). Each row shows one catalogue value
 * (TR_*), chosen and ordered by the user on the Customise page and persisted with gauge_prefs.
 * Pure C, header-only, host-tested (tuning_rows_test_main.c). Integer-only, literal divisors only. */
#include "tuning_data.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { TR_BOOST, TR_IAT, TR_AFR, TR_RAIL, TR_TIMING, TR_RETARD, TR_TORQUE, TR_RPM, TR_HP, TR_COOL,
       TR_OILP, TR_OILT, TR_BATT, TR_KNOCK, TR_EMPTY,
       TR_ATF,      /* gearbox oil temperature (B57, appended after TR_EMPTY so saved rows keep their meaning) */
       TR_CAT };
enum { TR_ROWS = 12 };

static const char *const TR_NAME[TR_CAT] = {
    "Ladedruck bar", "Ansaugluft \260C", "Lambda", "Raildruck bar", "Z\374ndwinkel \260KW", "ZW-R\374ckn. \260KW", "Drehmoment Nm",
    "Drehzahl 1/min", "Leistung PS", "K\374hlmittel \260C", "\326ldruck bar", "\326ltemp. \260C", "Batterie V", "Klopfen max",
    "(leer)", "Getriebe\366l \260C" };   /* Latin-1; the menu page shows bar / Lambda / PS (libTuningOwl.cpp converts, tr_fill keeps psi / AFR / hp) */

static const unsigned char TR_DEFAULTS[TR_ROWS] = { TR_BOOST, TR_IAT, TR_AFR, TR_RAIL, TR_TIMING, TR_RETARD,
                                                    TR_TORQUE, TR_RPM, TR_HP, TR_COOL, TR_OILP, TR_OILT };
/* Diesel (B57 DDE, quiet look 2026-12-14): only what the car gives; empty rows instead of spark/knock/oil pressure. */
static const unsigned char TR_DEFAULTS_DIESEL[TR_ROWS] = { TR_BOOST, TR_RAIL, TR_AFR, TR_IAT, TR_ATF, TR_EMPTY,
                                                           TR_TORQUE, TR_HP, TR_RPM, TR_COOL, TR_OILT, TR_OILP };

/* 1 for rows only a petrol engine unit (MG1) fills: spark, spark retard, knock, battery (MG1 block 0x4000) */
static inline int tr_petrol_only(unsigned idx) {
    return idx == TR_TIMING || idx == TR_RETARD || idx == TR_KNOCK || idx == TR_BATT;
}

/* 1 if slot equals defaults (the user never customised it) */
static int tr_is_default(const unsigned char *slot, const unsigned char *def) {
    unsigned i;
    for (i = 0; i < TR_ROWS; ++i) if (slot[i] != def[i]) return 0;
    return 1;
}

/* One displayed row: target / actual / session range, all in (value * scale) units. */
typedef struct {
    int show;            /* 0 = empty row (all three columns blank) */
    int hasT, tgtOk, tgt;
    int actOk, act;
    int seen, lo, hi;
    int scale;           /* 1, 10, 100 or 1000 */
} tr_row;

static void tr_mm(tr_row *r, const mm_t *m) { r->seen = m->seen; r->lo = m->lo; r->hi = m->hi; }

/* Fill *r for catalogue value idx from frame f. Same arithmetic as the fixed page it replaces. */
static void tr_fill(unsigned idx, const tuning_frame *f, tr_row *r) {
    int v = (int)f->valid;
    int f4000 = (v & (1 << TS_4000)) != 0, ff02c = (v & (1 << TS_F02C)) != 0;
    int ff075 = (v & (1 << TS_F075)) != 0, oil_ok = ff02c || ff075;
    int frpm = f4000 || (v & (1 << TS_DOBD)) != 0;   /* rpm, intake air, coolant: MG1 block 0x4000 or diesel OBD */
    r->show = 1; r->hasT = 0; r->tgtOk = 0; r->tgt = 0; r->actOk = 0; r->act = 0;
    r->seen = 0; r->lo = 0; r->hi = 0; r->scale = 1;
    switch (idx) {
    case TR_BOOST: { int baro = f->baro_hpa > 0 ? f->baro_hpa : 1013;          /* hPa gauge -> psi*10 */
        r->hasT = 1; r->tgtOk = (v & (1 << TS_4AB0)) != 0; r->tgt = (f->boost_tgt_hpa - baro) * 29 / 200;
        r->actOk = (v & (1 << TS_4205)) != 0;              r->act = (f->boost_act_hpa - baro) * 29 / 200;
        r->seen = f->mm[MM_BOOST].seen; r->lo = (f->mm[MM_BOOST].lo - baro) * 29 / 200;
        r->hi = (f->mm[MM_BOOST].hi - baro) * 29 / 200; r->scale = 10; break; }
    case TR_IAT:    r->actOk = frpm; r->act = f->iat_dC; tr_mm(r, &f->mm[MM_IAT]); r->scale = 10; break;
    case TR_AFR:    r->hasT = 1; r->tgtOk = (v & (1 << TS_4704)) != 0; r->tgt = f->afr_tgt_x100;
                    r->actOk = (v & (1 << TS_5640)) != 0; r->act = f->afr_act_x100;
                    tr_mm(r, &f->mm[MM_AFR]); r->scale = 100; break;
    case TR_RAIL:   r->hasT = 1; r->tgtOk = (v & (1 << TS_56C1)) != 0; r->tgt = f->rail_tgt_dbar;
                    r->actOk = (v & (1 << TS_5658)) != 0; r->act = f->rail_act_dbar;
                    tr_mm(r, &f->mm[MM_RAIL]); r->scale = 10; break;
    case TR_TIMING: r->hasT = 1; r->tgtOk = (v & (1 << TS_59FD)) != 0; r->tgt = f->timing_tgt_ddeg;
                    r->actOk = f4000; r->act = f->timing_act_ddeg;
                    tr_mm(r, &f->mm[MM_TIMING]); r->scale = 10; break;
    case TR_RETARD: r->actOk = (v & (1 << TS_554A)) != 0; r->act = f->retard_ddeg;
                    tr_mm(r, &f->mm[MM_RETARD]); r->scale = 10; break;
    case TR_TORQUE: r->hasT = 1; r->tgtOk = f4000; r->tgt = f->torque_tgt_dNm;
                    r->actOk = (v & (1 << TS_5717)) != 0; r->act = f->torque_act_dNm;
                    tr_mm(r, &f->mm[MM_TORQUE]); r->scale = 10; break;
    case TR_RPM:    r->actOk = frpm; r->act = (int)f->rpm; tr_mm(r, &f->mm[MM_RPM]); break;
    case TR_HP:     r->hasT = 1; r->tgtOk = f4000; r->tgt = f->hp_tgt;
                    r->actOk = ((v & (1 << TS_5717)) != 0) && frpm; r->act = f->hp_act;
                    tr_mm(r, &f->mm[MM_HP]); break;
    case TR_COOL:   r->hasT = 1; r->tgtOk = (v & (1 << TS_4310)) != 0; r->tgt = f->cool_tgt_dC;
                    r->actOk = frpm; r->act = f->cool_act_dC; tr_mm(r, &f->mm[MM_COOL]); r->scale = 10; break;
    case TR_OILP:   r->hasT = 1; r->tgtOk = ff02c; r->tgt = f->oilp_tgt_cbar;
                    r->actOk = oil_ok || (v & (1 << TS_DOIL)) != 0; r->act = f->oilp_act_cbar; tr_mm(r, &f->mm[MM_OILP]); r->scale = 100; break;
    case TR_OILT:   r->actOk = oil_ok; r->act = f->oilt_C; tr_mm(r, &f->mm[MM_OILT]); break;
    case TR_ATF:    r->actOk = (v & (1 << TS_DATF)) != 0; r->act = f->atf_dC; tr_mm(r, &f->mm[MM_ATF]); r->scale = 10; break;
    case TR_BATT:   r->actOk = f4000; r->act = f->batt_cV; r->scale = 100; break;
    case TR_KNOCK: { int i, mx = -1, lo = 0, hi = 0, seen = 0;                 /* worst cylinder, V*ms */
        for (i = 0; i < 8; ++i) {
            const mm_t *m = &f->mm[TUNING_MM_KN(i)];
            if (f->cyl_absent & (1u << i)) continue;
            if (f->knock_mVms[i] > mx) mx = f->knock_mVms[i];
            if (m->seen) {
                if (!seen || m->lo < lo) lo = m->lo;
                if (!seen || m->hi > hi) hi = m->hi;
                seen = 1;
            }
        }
        r->actOk = f4000 && mx >= 0; r->act = mx; r->seen = seen; r->lo = lo; r->hi = hi; r->scale = 1000; break; }
    default: r->show = 0; break;                                               /* TR_EMPTY / out of range */
    }
}

/* Move row k one place up (dir < 0) or down (dir > 0) by swapping with its neighbour.
 * Returns the row's new index (unchanged at the ends). */
static unsigned tr_move(unsigned char *slot, unsigned k, int dir) {
    unsigned char t;
    unsigned j;
    if (k >= TR_ROWS) return k;
    if (dir < 0) { if (k == 0) return k; j = k - 1; }
    else         { if (k + 1 >= TR_ROWS) return k; j = k + 1; }
    t = slot[k]; slot[k] = slot[j]; slot[j] = t;
    return j;
}

#ifdef __cplusplus
}
#endif
#endif
