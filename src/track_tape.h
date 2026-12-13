#ifndef TRACK_TAPE_H
#define TRACK_TAPE_H
/* Track Owl (menu page) "instrument tapes" (user-approved design, 2026-12-13): integer-only layout math.
 * A value sits in a fixed window; a scale slides past it. The tick marks are a picture chosen by PHASE (how far the
 * scale is shifted inside one major interval); the scale numbers are texts that the page moves. Host-tested. */
#ifdef __cplusplus
extern "C" {
#endif

enum { TT_CAT = 17,                 /* same catalogue and order as TD_NAMES */
       TT_VPX = 64, TT_VPHASES = 16,          /* vertical tape: 64 px per major interval, tick picture every 4 px */
       TT_HPX = 150, TT_HPHASES = 30,         /* engine-speed tape: 150 px per 500 rpm, tick picture every 5 px */
       TT_VNUM = 3, TT_HNUM = 6 };            /* number texts per tape */
enum { TT_OK = 0, TT_COLD = 1, TT_HOT = 2, TT_NONE = 3 };

typedef struct {
    const char *name;      /* at most 6 characters (Latin-1): a column is 168 px and the HMI text is ~24 px per capital (emulator 2026-12-13) */
    const char *unit;      /* drawn into the window frame picture; index = tt_unit_index() */
    long major;            /* one major interval, in the raw unit of track_frame */
    long div; int dec;     /* shown number = raw / div with dec decimals */
    int has_lim; long lo, hi;   /* colour change below lo / above hi (raw) */
} tt_def;
extern const tt_def TT_DEF[TT_CAT];
extern const char *const TT_UNITS[];   /* distinct units, "" first */
enum { TT_NUNITS = 8 };
unsigned tt_unit_index(unsigned cat);

typedef struct { int visible; int rel; char text[12]; } tt_num;   /* rel = px from the window centre (down / right = +) */

/* Format raw / div with dec decimals and a decimal comma (no unit). */
void tt_fmt(char *out, unsigned cap, long raw, long div, int dec);
int  tt_state(unsigned cat, long raw);                     /* TT_OK / TT_COLD / TT_HOT */
/* Vertical tape of catalogue entry cat at value raw: tick phase 0..TT_VPHASES-1 and TT_VNUM number texts. */
void tt_vertical(unsigned cat, long raw, unsigned *phase, tt_num num[TT_VNUM]);
/* Engine-speed tape: tick phase 0..TT_HPHASES-1 and TT_HNUM number texts. */
void tt_rpm(long rpm, unsigned *phase, tt_num num[TT_HNUM]);

#ifdef __cplusplus
}
#endif
#endif
