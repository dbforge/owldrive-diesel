/* TuningOwl — NBT Evo HMI plugin (bmw::PluginApp). READ-ONLY live-tuning monitor for the car's Bosch
 * MG1 DME (DME8FF_R, B58). Shows Target/Requested vs Actual (+ session Min/Max) per tuning parameter,
 * over two pages: "Tuning" (air/fuel/spark | power/vitals) and "Knock" (per-cyl knock + misfire).
 * Data runs IN-PROCESS on a poller thread (tuning_data.c over the shared hsfz_core, 42861 lease).
 * UDS service 0x22 + OBD 0x01 only — no writes, no actuation. Signal map: the project notes.
 *
 * Redesign 2026-11-30 (the project notes 13): no logging; navigation buttons are on the pages; the 12 main-page
 * rows are customisable (value per row + order) on page 103, persisted in rows.prefs (gauge_prefs).
 * Models: value columns 100 + g*4 + c (g = left/right group, c = target/actual/min/max; 6-line texts),
 *   name image 140+r (row r 0..11) ·
 *   page2 70-75 knock cyl1-6 · 80-85 misfire cyl1-6 · 69 knock alert · 95 probe report ·
 *   customise 159 status, 160-171 row list.
 * Actions: 23 reset session min/max · 26 probe · 28/29 probe prev/next · 60 next row · 61 previous row ·
 *   62 change value · 63 move up · 64 move down · 65 defaults. (24/27/30 are page jumps in the XML.)
 * All values SGBD-authoritative but car-UNVERIFIED until model 50 reports "verified". Integer/fixed-point. */
#include "plugin_factory.h"
#include "hsfz_core.h"
#include "report_pager.h"
#include "gw_resolve.h"
#include "gw_lease.h"            /* 42861 gateway lease for the one-shot DID probe (coexist with other apps) */
#include "tuning_data.h"
#include "tuning_rows.h"
#include "gauge_prefs.h"         /* row selection persistence (host-tested) */
#include "cds_ext.h"
#include "units_de.h"           /* German units: PS */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

namespace {
const unsigned kPoll = 0x54554E44u;          /* "TUND" */
const unsigned kProbe = 0x50524F42u;         /* "PROB" — DID-probe UI messages */
const unsigned kDataUpdateMessage = 0x40000003u;
const unsigned kGatewayPort = 6801u;
const unsigned kUiPeriodMs = 250u;
const char kGatewayFile[] = "/var/opt/hmi/data/ID5/Plugins/TuningOwl/gateway-ip.txt";
const char kPrefsFile[] = "/var/opt/hmi/data/ID5/Plugins/TuningOwl/rows.prefs";
const unsigned kKnockButton = 714u;         /* page 102 button "Klopfen" (tuning_layout_gen.py: 711 + 3) */
const unsigned kNameImage0 = 58100u;        /* + TR_* index; build/tuning_art_gen.py */

struct PollCtx {
    char host[16];
    unsigned port;
    tuning_frame *frame;
    volatile sig_atomic_t *cancel;
    volatile sig_atomic_t *reset;
};

extern "C" void *tuning_thread(void *arg) {
    PollCtx *c = static_cast<PollCtx *>(arg);
    tuning_poll_run(c->host, c->port, c->frame, c->cancel, c->reset);
    delete c;
    return 0;
}

/* one-shot DID-probe worker (read-only): reserve the gateway, run tuning_debug_report, pipe the text back. */
struct DbgCtx {
    char host[16];
    unsigned port;
    int writefd;
    volatile sig_atomic_t *cancel;
};

extern "C" void *tuning_dbg_thread(void *arg) {
    DbgCtx *c = static_cast<DbgCtx *>(arg);
    char buf[4096]; buf[0] = 0;
    int lock = gw_reserve();                  /* one diagnostic client at a time (coexist with other apps) */
    if (lock < 0) strncpy(buf, "Diagnose belegt. Bitte erneut versuchen.", sizeof buf - 1);
    else { tuning_debug_report(c->host, c->port, buf, sizeof buf, c->cancel); close(lock); }
    unsigned n = 0; while (n < sizeof buf && buf[n]) ++n;
    if (n) { ssize_t w = write(c->writefd, buf, n); (void)w; }
    close(c->writefd);
    delete c;
    return 0;
}

/* One table cell: at most CELL_MAX characters, because a value wider than its column WRAPS onto a second line
 * and shifts every row below it (seen in the emulator 2026-11-30: each column is one 6-line text). A value that
 * is too long loses its decimals (rounded toward zero); if it is still too long it is cut. */
enum { CELL_MAX = 5 };
void fxnum(char *b, unsigned n, int v, int scale);
void cellnum(char *b, unsigned n, int v, int scale) {
    fxnum(b, n, v, scale);
    if (strlen(b) <= (size_t)CELL_MAX) return;
    { int w = scale == 10 ? v / 10 : scale == 100 ? v / 100 : scale == 1000 ? v / 1000 : v;   /* literal divisors */
      snprintf(b, n, "%d", w); }
    if (strlen(b) > (size_t)CELL_MAX) b[CELL_MAX] = 0;
}

/* signed fixed-point integer (v / scale) -> "W,D.." (German decimal comma); scale 1=int, 10=.1, 100=.01, 1000=.001 */
void fxnum(char *b, unsigned n, int v, int scale) {
    int a = v < 0 ? -v : v; const char *s = v < 0 ? "-" : "";
    if (scale <= 1)        snprintf(b, n, "%s%d", s, a);
    else if (scale == 10)  snprintf(b, n, "%s%d,%d", s, a / 10, a % 10);
    else if (scale == 100) snprintf(b, n, "%s%d,%02d", s, a / 100, a % 100);
    else                   snprintf(b, n, "%s%d,%03d", s, a / 1000, a % 1000);
}

/* German units for the menu page (tr_fill keeps psi / AFR / hp, which the full-screen page also uses):
 * boost in bar from the raw hPa (centibar, scale 100), Lambda = AFR / 14.7, PS from hp. Literal divisors only. */
void de_row(unsigned idx, const tuning_frame *f, tr_row *w) {
    if (idx == (unsigned)TR_BOOST) {
        int baro = f->baro_hpa > 0 ? f->baro_hpa : 1013;
        w->tgt = (f->boost_tgt_hpa - baro) / 10; w->act = (f->boost_act_hpa - baro) / 10;
        w->lo = (f->mm[MM_BOOST].lo - baro) / 10; w->hi = (f->mm[MM_BOOST].hi - baro) / 10; w->scale = 100;
    } else if (idx == (unsigned)TR_AFR) {
        w->tgt = w->tgt * 100 / 1470; w->act = w->act * 100 / 1470; w->lo = w->lo * 100 / 1470; w->hi = w->hi * 100 / 1470;
    } else if (idx == (unsigned)TR_HP) {
        w->tgt = de_ps_from_hp(w->tgt); w->act = de_ps_from_hp(w->act); w->lo = de_ps_from_hp(w->lo); w->hi = de_ps_from_hp(w->hi);
    }
}

}  // namespace

class TuningOwl : public bmw::PluginApp {
    pthread_t tid_;
    bool active_;
    volatile sig_atomic_t cancel_;
    volatile sig_atomic_t resetReq_;
    tuning_frame frame_;
    unsigned generation_;
    unsigned char slot_[TR_ROWS];            /* catalogue value (TR_*) shown in each row */
    unsigned nameImg_[TR_ROWS];              /* image id last sent per row (0 = none yet) */
    unsigned cursor_;                        /* selected row on the Customise page */
    int diesel_;                             /* -1 unknown, 0 petrol, 1 diesel (header picture, default rows, no Soll) */
    char colTxt_[8][160];                    /* last text sent per value column (model 100 + k) */
    unsigned visMask_;           /* bit per registered HMI state currently visible; poll iff != 0 (pause-polling) */
    int cdsCoolC_, cdsOilC_;     /* CDS (cable-free) coolant/oil temp, whole degC */
    unsigned cdsGot_;            /* bit0 = coolant seen, bit1 = oil seen */
    bool cdsSub_;                /* subscribed flag */
    pthread_t dtid_;             /* one-shot DID-probe worker (debug page) */
    bool dactive_;
    int dpipe_;
    unsigned dgen_;
    volatile sig_atomic_t dcancel_;
    enum { DRESULT_CAP = 4096 };
    char dresult_[DRESULT_CAP];
    size_t dused_;
    int dpage_;                              /* probe-report page (Prev/Next in the option bar); report_pager.h */
    void showProbePage() {
        char page[1024];
        rp_page(dresult_, dused_, &dpage_, page, sizeof page);
        set(95u, page);
    }
    bool doProbePrev(const bmw::Parcel &) { if (dused_ && dpipe_ < 0) { if (dpage_ > 0) --dpage_; showProbePage(); } return true; }
    bool doProbeNext(const bmw::Parcel &) { if (dused_ && dpipe_ < 0) { ++dpage_; showProbePage(); } return true; }

    void set(unsigned id, const char *v) { updateModel(id, bmw::BasicString<char>(v)); }

    /* One value column (k = 0..7) -> model 100 + k; sent only when its text changed. */
    void setcol(unsigned k, const char *v) {
        if (strncmp(v, colTxt_[k], sizeof colTxt_[k]) == 0) return;
        strncpy(colTxt_[k], v, sizeof colTxt_[k] - 1); colTxt_[k][sizeof colTxt_[k] - 1] = 0;
        set(100u + k, v);
    }

    /* CDS push for "engine.temperature" -> cable-free coolant/oil fallback. Push-only (ONE subscribe) = watchdog-safe.
     * Plain aligned-int members: safe to read in render() on whatever thread the push arrives (ARMv7 aligned-word
     * access is atomic; worst case a one-frame-stale temp). No framework calls in the callback. */
    bool onCdsTemp(const bmw::BasicString<unsigned short> &valore) {
        char j[160];
        cdsext::u16_to_ascii(cdsext::u16data(valore), j, sizeof j);
        int c = cdsCoolC_, o = cdsOilC_;
        unsigned g = cdsext::parse_engine_temperature(j, &c, &o);
        if (g & 1u) { cdsCoolC_ = c; cdsGot_ |= 1u; }
        if (g & 2u) { cdsOilC_ = o; cdsGot_ |= 2u; }
        return true;
    }
    void cdsSubscribe() {
        if (cdsSub_) return;
        bmw::BasicString<char> nm("engine.temperature");
        cdsext::CdsDelegate cb; cb.m_obj = this;
        cb.m_exec = &cdsext::CdsDelegate::execImpl<TuningOwl, &TuningOwl::onCdsTemp>;
        cdsext::cdsAddPropertyChangedEventHandler(this, nm, 0u, cb);
        cdsSub_ = true;
    }
    void cdsUnsubscribe() {
        if (!cdsSub_) return;
        bmw::BasicString<char> nm("engine.temperature");
        cdsext::cdsRemovePropertyChangedEventHandler(this, nm);
        cdsSub_ = false;
    }

    bool onResetButton(const bmw::Parcel &) { ++resetReq_; return true; }

    /* HMI visibility (event 11) — pause the poller + UI loop while off-screen; resume on return. onInit still
     * starts the poller, so if event 11 is never delivered on this HU the behaviour is today's always-on (safe).
     * Proven pattern from the shipped BoostDeck/ShiftDeck/RoadJet (addHandler(state,11,...) + readBool). */
    bool onVis(const bmw::Parcel &e, unsigned bit) {
        bool vis; if (!e.readBool(vis)) return true;
        unsigned nm = vis ? (visMask_ | bit) : (visMask_ & ~bit);
        if (nm == visMask_) return true;
        visMask_ = nm;
        if (visMask_) { if (!active_) { startPoller(); render(); postPoll(); } }
        else stopPoller();
        return true;
    }
    bool onVisMain(const bmw::Parcel &e) { return onVis(e, 1u); }   /* "Tuning" page, hmiState 100 */
    bool onVisMore(const bmw::Parcel &e) { return onVis(e, 2u); }   /* "Knock" sub-page, hmiState 101 */

    /* ---- Customise page (103): choose the value of each row and move rows; saved on every change ---- */
    void showNames() {
        for (unsigned r = 0; r < (unsigned)TR_ROWS; ++r) {
            unsigned image = kNameImage0 + slot_[r];
            if (image != nameImg_[r]) { updateModel(140u + r, bmw::ImageID(image)); nameImg_[r] = image; }
        }
    }
    void showCfg(const char *note) {
        char b[64];
        for (unsigned r = 0; r < (unsigned)TR_ROWS; ++r) {
            snprintf(b, sizeof b, "%s %c%u  %s", r == cursor_ ? ">" : "  ", r < 6u ? 'L' : 'R',
                     r < 6u ? r + 1u : r - 5u, TR_NAME[slot_[r] < TR_CAT ? slot_[r] : TR_EMPTY]);
            set(160u + r, b);
        }
        set(159u, note);
    }
    void cfgChanged(const char *note) {
        gauge_prefs_save(kPrefsFile, slot_, (unsigned)TR_ROWS);
        showNames(); showCfg(note);
    }
    bool cfgNext(const bmw::Parcel &) { cursor_ = cursor_ + 1u >= (unsigned)TR_ROWS ? 0u : cursor_ + 1u; showCfg("Zeile gew\344hlt."); return true; }
    bool cfgPrev(const bmw::Parcel &) { cursor_ = cursor_ == 0u ? (unsigned)TR_ROWS - 1u : cursor_ - 1u; showCfg("Zeile gew\344hlt."); return true; }
    bool cfgChange(const bmw::Parcel &) {
        /* TR_ATF (gearbox oil, B57 only) is the last entry: other engines cycle without it, as before. A diesel skips
         * what only a petrol engine unit gives (spark, knock, battery from the MG1 block). */
        unsigned n = 0;
        do gauge_slot_cycle(slot_, cursor_, (unsigned)TR_ROWS, diesel_ == 1 ? (unsigned)TR_CAT : (unsigned)TR_ATF);
        while (diesel_ == 1 && ++n < (unsigned)TR_CAT && tr_petrol_only(slot_[cursor_]));
        cfgChanged("Wert ge\344ndert und gespeichert.");
        return true;
    }
    bool cfgUp(const bmw::Parcel &)   { cursor_ = tr_move(slot_, cursor_, -1); cfgChanged("Zeile nach oben verschoben und gespeichert."); return true; }
    bool cfgDown(const bmw::Parcel &) { cursor_ = tr_move(slot_, cursor_, 1);  cfgChanged("Zeile nach unten verschoben und gespeichert."); return true; }
    bool cfgReset(const bmw::Parcel &) {
        gauge_slots_reset(slot_, diesel_ == 1 ? TR_DEFAULTS_DIESEL : TR_DEFAULTS, (unsigned)TR_ROWS);
        cursor_ = 0u;
        cfgChanged("Standardzeilen wiederhergestellt und gespeichert.");
        return true;
    }

    tuning_frame snapshot() {
        tuning_frame f; unsigned s0, s1; int tries = 0;
        do { s0 = frame_.seq; f = frame_; s1 = frame_.seq; ++tries; }
        while ((s0 & 1u || s0 != s1) && tries < 6);
        return f;
    }

    void postPoll() {
        bmw::Parcel d; d.writeUInt32(kPoll); d.writeUInt32(generation_);
        post(bmw::Message(kDataUpdateMessage, d), kUiPeriodMs);
    }

    /* Diesel: the "Klopfen" button of the probe page (component 714, tools/tuning_layout_gen.py) is hidden, a diesel
     * has no knock or misfire values. RHMI property 3 = visible (the XML sets it to true on images). */
    void hideKnockButton() { setProperty(kKnockButton, 3u, bmw::Parcel(false)); }

    /* Once the engine type is known: diesel header pictures (no Soll caption, 58002/58003), and the diesel rows
     * unless the user has customised the rows (prefs equal to the petrol defaults count as untouched). */
    void checkEngine() {
        if (diesel_ >= 0 || !hsfz_engine_known()) return;
        diesel_ = hsfz_engine_diesel() ? 1 : 0;
        if (diesel_ != 1) return;
        updateModel(40u, bmw::ImageID(58002u)); updateModel(41u, bmw::ImageID(58003u));
        hideKnockButton();
        if (tr_is_default(slot_, TR_DEFAULTS)) {
            gauge_slots_reset(slot_, TR_DEFAULTS_DIESEL, (unsigned)TR_ROWS);
            showNames(); showCfg("Zeile w\344hlen, dann Wert \344ndern oder Zeile verschieben.");
        }
    }

    void render() {
        checkEngine();
        tuning_frame f = snapshot();
        char b[112];
        int v = f.valid;
        int f4000 = (v & (1 << TS_4000)) != 0, ff02c = (v & (1 << TS_F02C)) != 0;
        int ff075 = (v & (1 << TS_F075)) != 0, oil_ok = ff02c || ff075;

        /* ---- Page 1: 12 customisable rows. Each value COLUMN of a group is ONE 6-line text (models 100 + g*4 + c;
         *      c = 0 target, 1 actual, 2 min, 3 max): the HMI draws a fixed 49 px per line, matching the name pictures.
         *      An empty cell is a single space so the line is kept. ---- */
        for (unsigned g = 0; g < 2u; ++g) {
            char col[4][160]; unsigned len[4] = {0u, 0u, 0u, 0u};
            for (unsigned k = 0; k < 6u; ++k) {
                unsigned r = g * 6u + k, idx = slot_[r];
                char cell[4][28];
                tr_row w;
                tr_fill(idx, &f, &w);
                de_row(idx, &f, &w);
                cell[0][0] = cell[1][0] = cell[2][0] = cell[3][0] = 0;
                if (w.show) {
                    if (w.hasT && (diesel_ != 1 || slot_[r] == TR_BOOST)) {   /* diesel: only the boost target is known (22 42C8) */
                        if (w.tgtOk) cellnum(cell[0], sizeof cell[0], w.tgt, w.scale); else strcpy(cell[0], "--"); }
                    if (w.actOk) cellnum(cell[1], sizeof cell[1], w.act, w.scale); else strcpy(cell[1], "--");
                    if (w.seen) { cellnum(cell[2], sizeof cell[2], w.lo, w.scale); cellnum(cell[3], sizeof cell[3], w.hi, w.scale); }
                    /* CDS cable-free fallback: override the ACTUAL cell when the gateway value is stale */
                    if (idx == (unsigned)TR_COOL && !f4000 && !(v & (1 << TS_DOBD)) && (cdsGot_ & 1u)) snprintf(cell[1], sizeof cell[1], "%d*", cdsCoolC_);
                    if (idx == (unsigned)TR_OILT && !oil_ok && (cdsGot_ & 2u)) snprintf(cell[1], sizeof cell[1], "%d*", cdsOilC_);
                }
                for (unsigned c = 0; c < 4u; ++c) {
                    int n = snprintf(col[c] + len[c], sizeof col[c] - len[c], "%s%s", cell[c][0] ? cell[c] : " ", k < 5u ? "\n" : "");
                    if (n > 0) len[c] += (unsigned)n;
                    if (len[c] >= sizeof col[c]) len[c] = sizeof col[c] - 1u;
                }
            }
            for (unsigned c = 0; c < 4u; ++c) setcol(g * 4u + c, col[c]);
        }

        /* ---- Page 2: per-cylinder knock + misfire ---- */
        if (diesel_ == 1) {                    /* a diesel has no knock control, and its unit gives no misfire counters */
            for (unsigned i = 0; i < 6; ++i) { set(70u + i, " "); set(80u + i, " "); }
            set(69u, " ");                     /* the page is not reachable there (button hidden), kept empty anyway */
        } else {
        if (f.cylinders == 8) {
            /* V8 (two engine units): the page has six lines per column, so the first four carry two cylinders each */
            const int f4000b = (v & (1u << TS_4000B)) != 0;
            for (unsigned i = 0; i < 6; ++i) {
                if (i >= 4u) { set(70u + i, " "); set(80u + i, " "); continue; }
                const int k1 = f4000 ? f.knock_mVms[i] : -1, k2 = f4000b ? f.knock_mVms[4u + i] : -1;
                char a1[16], a2[16];
                if (k1 >= 0) snprintf(a1, sizeof a1, "%d,%03d", k1 / 1000, k1 % 1000); else snprintf(a1, sizeof a1, "--");
                if (k2 >= 0) snprintf(a2, sizeof a2, "%d,%03d", k2 / 1000, k2 % 1000); else snprintf(a2, sizeof a2, "--");
                snprintf(b, sizeof b, "Klopfen Zyl. %u / %u  %s / %s V*ms", i + 1, i + 5, a1, a2);
                set(70u + i, b);
                const int m1 = (v & (1u << TUNING_TS_MIS(i))) ? f.misfire[i] : -1, m2 = (v & (1u << TUNING_TS_MIS(4u + i))) ? f.misfire[4u + i] : -1;
                if (m1 >= 0) snprintf(a1, sizeof a1, "%d", m1); else snprintf(a1, sizeof a1, "--");
                if (m2 >= 0) snprintf(a2, sizeof a2, "%d", m2); else snprintf(a2, sizeof a2, "--");
                snprintf(b, sizeof b, "Aussetzer Zyl. %u / %u  %s / %s", i + 1, i + 5, a1, a2);
                set(80u + i, b);
            }
        } else
        for (unsigned i = 0; i < 6; ++i) {
            if (f.cyl_absent & (1u << i)) { set(70u + i, " "); set(80u + i, " "); continue; }   /* engine has no such cylinder */
            int kv = f.knock_mVms[i];
            if (f4000 && kv >= 0) {
                char mm[40]; mm[0] = 0;
                if (f.mm[MM_KN1 + i].seen) snprintf(mm, sizeof mm, "   [%d,%03d..%d,%03d]",
                    f.mm[MM_KN1 + i].lo / 1000, f.mm[MM_KN1 + i].lo % 1000, f.mm[MM_KN1 + i].hi / 1000, f.mm[MM_KN1 + i].hi % 1000);
                snprintf(b, sizeof b, "Klopfen Zyl. %u  %d,%03d V*ms%s", i + 1, kv / 1000, kv % 1000, mm);
            } else snprintf(b, sizeof b, "Klopfen Zyl. %u  --", i + 1);
            set(70u + i, b);
            int mis = f.misfire[i];
            if ((v & (1 << (TS_MIS1 + i))) && mis >= 0) snprintf(b, sizeof b, "Aussetzer Zyl. %u  %d", i + 1, mis);
            else snprintf(b, sizeof b, "Aussetzer Zyl. %u  --", i + 1);
            set(80u + i, b);
        }
        /* page-2 alert: any knock integral above a conservative attention level, or any misfire counted */
        { int warn = 0, mis = 0; unsigned i;
          for (i = 0; i < 8; ++i) { if (f.cyl_absent & (1u << i)) continue;
                                    if (f4000 && f.knock_mVms[i] > 1000) warn = 1;
                                    if ((v & (1u << TUNING_TS_MIS(i))) && f.misfire[i] > 0) mis = 1; }
          int any_mis = 0;
          for (i = 0; i < 8; ++i) if (v & (1u << TUNING_TS_MIS(i))) any_mis = 1;
          if (warn || mis) snprintf(b, sizeof b, ">> Achtung: %s%s%s <<", warn ? "KLOPFEN" : "", warn && mis ? " + " : "", mis ? "AUSSETZER" : "");
          else if (!f4000 && !any_mis) strcpy(b, "Klopfen / Aussetzer: keine Werte");   /* the DDE gives neither */
          else snprintf(b, sizeof b, "%s", "Klopfen / Aussetzer: unauff\344llig");
          set(69u, b); }
        }

    }

    bool startPoller() {
        if (active_) return true;
        PollCtx *c = new PollCtx;
        memset(c, 0, sizeof *c);
        gw_resolve(kGatewayFile, c->host);   /* file's IP if valid, else "auto" -> hsfz_core HSFZ discovery */
        c->port = kGatewayPort; c->frame = &frame_; c->cancel = &cancel_; c->reset = &resetReq_;
        cancel_ = 1;
        if (pthread_create(&tid_, 0, tuning_thread, c) != 0) { delete c; return false; }
        active_ = true;
        return true;
    }
    void stopPoller() {
        ++generation_;
        cancel_ = 0;
        if (active_) { pthread_join(tid_, 0); active_ = false; }
    }

    /* ---- DID probe (debug page): one-shot, read-only, mirrors HealthOwl's scan ---- */
    void joinDbg() { if (dactive_) { pthread_join(dtid_, 0); dactive_ = false; } }
    void stopDbg() { ++dgen_; dcancel_ = 0; joinDbg(); if (dpipe_ >= 0) { close(dpipe_); dpipe_ = -1; } }
    void postProbe() {
        bmw::Parcel d; d.writeUInt32(kProbe); d.writeUInt32(dgen_);
        post(bmw::Message(kDataUpdateMessage, d), 150u);
    }
    /* "Probe" button (raAction 26): pause the live poller to free the gateway+42861 lease, fire each DID
       once, show the raw reply / NRC per channel, then resume live polling. No writes. */
    bool doProbe(const bmw::Parcel &) {
        if (dactive_ || dpipe_ >= 0) return true;        /* one probe at a time */
        stopPoller();
        ++dgen_;
        int channel[2];
        if (pipe(channel) < 0) { set(95u, "Abfrage konnte nicht gestartet werden."); return true; }
        if (fcntl(channel[0], F_SETFL, O_NONBLOCK) < 0) {
            close(channel[0]); close(channel[1]); set(95u, "Abfrage konnte nicht gestartet werden."); return true;
        }
        DbgCtx *c = new DbgCtx; memset(c, 0, sizeof *c);
        gw_resolve(kGatewayFile, c->host);
        c->port = kGatewayPort; c->writefd = channel[1]; dcancel_ = 1; c->cancel = &dcancel_;
        if (pthread_create(&dtid_, 0, tuning_dbg_thread, c) != 0) {
            delete c; close(channel[0]); close(channel[1]); set(95u, "Abfrage konnte nicht gestartet werden."); return true;
        }
        dactive_ = true; dpipe_ = channel[0]; dused_ = 0;
        set(95u, "Alle DIDs werden abgefragt ... (nur lesen)");
        postProbe();
        return true;
    }

public:
    TuningOwl(bmw::IDispatcher &d, bmw::BasicString<char> name, unsigned maj, unsigned min,
               bmw::RHMIInterfaceVersion vv, const bmw::Bundle &cfg, const bmw::Bundle &res)
        : PluginApp(d, name, maj, min, vv, cfg, res),
          tid_(0), active_(false), cancel_(1), resetReq_(0), generation_(0), cursor_(0u), diesel_(-1),
          visMask_(0u), cdsCoolC_(0), cdsOilC_(0), cdsGot_(0), cdsSub_(false),
          dtid_(0), dactive_(false), dpipe_(-1), dgen_(0), dcancel_(1), dused_(0), dpage_(0) {
        memset(&frame_, 0, sizeof frame_);   /* visMask_=1: Tuning page visible at launch */
        memset(nameImg_, 0, sizeof nameImg_);
        memset(colTxt_, 0x7f, sizeof colTxt_);   /* force the first send */
        gauge_slots_reset(slot_, TR_DEFAULTS, (unsigned)TR_ROWS);
    }
    virtual ~TuningOwl() { stopDbg(); stopPoller(); cdsUnsubscribe(); }
    virtual bool onFinalize() { stopDbg(); stopPoller(); cdsUnsubscribe(); return true; }

    virtual bool onInit() {
        hsfz_bridge_prewarm();          /* the cable-free link is opened once at iDrive start; apps only attach */
        stopPoller(); stopDbg();
        typedef bmw::Delegate<bool, const bmw::Parcel &> Action;
        Action a; a.m_obj = this;
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::onResetButton>; addHandler(23u, a);
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::doProbe>;       addHandler(26u, a);
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::doProbePrev>;   addHandler(28u, a);
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::doProbeNext>;   addHandler(29u, a);
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::cfgNext>;       addHandler(60u, a);
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::cfgPrev>;       addHandler(61u, a);
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::cfgChange>;     addHandler(62u, a);
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::cfgUp>;         addHandler(63u, a);
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::cfgDown>;       addHandler(64u, a);
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::cfgReset>;      addHandler(65u, a);
        /* visibility (event 11) on the Tuning page + the Knock sub-page -> pause polling when off-screen */
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::onVisMain>; addHandler(100u, 11u, a); addHandler(100u, 1u, a);   /* 11 = shown, 1 = entered */
        a.m_exec = &Action::execImpl<TuningOwl, &TuningOwl::onVisMore>; addHandler(101u, 11u, a); addHandler(101u, 1u, a);   /* 11 = shown, 1 = entered */
        memset(&frame_, 0, sizeof frame_);
        resetReq_ = 0;
        visMask_ = 0u;          /* reading starts when the page is entered or shown */
        gauge_prefs_load(kPrefsFile, slot_, TR_DEFAULTS, (unsigned)TR_ROWS, (unsigned)TR_CAT);
        memset(nameImg_, 0, sizeof nameImg_);
        memset(colTxt_, 0x7f, sizeof colTxt_);   /* force the first send */
        cursor_ = 0u;
        diesel_ = -1;
        updateModel(40u, bmw::ImageID(58000u)); updateModel(41u, bmw::ImageID(58001u));
        showNames();
        showCfg("Zeile w\344hlen, dann Wert \344ndern oder Zeile verschieben.");
        set(95u, "\273Abfragen\253 liest jeden Kanal einmal (nur lesen).");
        cdsSubscribe();     /* cable-free coolant/oil fallback (engine.temperature push) */
        render();           /* reading starts when the page is entered or shown, not at iDrive start */
        return true;
    }

    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel &data) {
        if (key == kProbe) {
            unsigned gen;
            if (!data.readUInt32(gen)) return false;
            if (gen != dgen_) return true;
            if (dpipe_ >= 0) {
                ssize_t n = read(dpipe_, dresult_ + dused_, sizeof dresult_ - 1 - dused_);
                if (n > 0) dused_ += static_cast<size_t>(n);
                else if (n == 0 || (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)) {
                    while (dused_ && (dresult_[dused_-1] == '\n' || dresult_[dused_-1] == '\r')) --dused_;
                    dresult_[dused_] = 0;
                    if (dused_) { static char scratch[DRESULT_CAP]; rp_wrap(dresult_, &dused_, scratch, sizeof scratch); dpage_ = 0; showProbePage(); }
                    else set(95u, "Kein Ergebnis von der Abfrage.");
                    close(dpipe_); dpipe_ = -1; joinDbg();
                    if (!active_) { startPoller(); postPoll(); }   /* resume live polling after the probe */
                    return true;
                }
            }
            if (dpipe_ >= 0 || dactive_) postProbe();
            return true;
        }
        if (key != kPoll) return PluginApp::invokeDataUpdate(key, data);
        unsigned gen;
        if (!data.readUInt32(gen)) return false;
        if (gen != generation_) return true;
        render();
        if (active_) postPoll();
        return true;
    }
};

extern "C" {
__attribute__((visibility("default")))
PluginAppInfo pluginAppInfo = {1, "TuningOwl", "OwlDrive", 1,
                              create_app<TuningOwl>, destroy_app};
}
