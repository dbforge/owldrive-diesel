/* TrackOwl / Motorinstrumente (menu page) -- "quiet list" (user-approved mock-up 2026-12-14; replaces the
 * instrument tapes of 2026-12-13, which looked like an aircraft panel on the car). bmw::PluginApp reusing the proven
 * TrackDeck worker (trackdeck_data.c). Engine speed as one wide bar with its red zone across the top, under it two
 * columns of three values: name, value and a thin bar (white; blue when cold, red when too hot, tt_state). Row k shows
 * catalogue value slot_[k] (TD_CAT = 17), chosen on the "Anzeigen waehlen" page and kept in rows.prefs.
 * Page + pictures = tools/trackowl_list_gen.py. READ-ONLY. */
#include "plugin_factory.h"
#include "hsfz_core.h"
#include "diagnostic_gateway.h"
#include "trackdeck_data.h"
#include "trackdial_render.h"
#include "trackdial_tables.h"       /* TD_CAT, TD_TILES, TD_NAMES, TD_DEFAULTS, TD_THEMES, TD_STEPS, TD_BAR_FIRST */
#include "gauge_prefs.h"            /* slot selection + persistence, host-tested */
#include "track_tape.h"             /* tape layout math, host-tested */
#include "cds_ext.h"                /* car data service: oil temperature on the diesel (no OBD oil temperature) */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

namespace {
const unsigned kPoll = 0x54444C47u;          /* "TDLG" */
const unsigned kDataUpdateMessage = 0x40000003u;
const unsigned kGatewayPort = 6801u;
const unsigned kUiPeriodMs = 250u;
const unsigned kShiftRpm = 4500u;            /* shift-light set point for the worker (diesel; 6500 for the B58) */
const char kGatewayFile[] = "/var/opt/hmi/data/ID5/Plugins/TrackOwl/gateway-ip.txt";
const char kPrefsFile[]   = "/var/opt/hmi/data/ID5/Plugins/TrackOwl/rows.prefs";     /* list page, new defaults: not the tapes.prefs of the tapes */
/* ---- page layout: must match tools/trackowl_list_gen.py ---- */
const unsigned kRows = 6u;
const unsigned kImgRpm = 64000u, kImgRow = 64100u;          /* rpm bar 64000 + rpm / 100 (0..60); row bar 64100 + 64 * colour + step */
/* engine-speed range (tools/trackowl_list_gen.py): diesel in general 0..5000 (red 4500) on 64000 + rpm / 100, scale 64090;
 * the B57 with four turbos (M550d, DDE 0F 1F E8, turns to 5500) 0..6000 (red 5500) on 64400+, scale 64092;
 * petrol engines 0..7000 (red 6500) on 64300+, scale 64091 */
const unsigned kRpmMax = 5000u, kImgScale = 64090u;
const unsigned kRpmMaxP = 7000u, kImgRpmP = 64300u, kImgScaleP = 64091u;
const unsigned kRpmMaxQ = 6000u, kImgRpmQ = 64400u, kImgScaleQ = 64092u;
const unsigned kGraceFrames = 12u;           /* keep the last values ~3 s through a short link drop */
/* defaults (2026-12-22): Ladedruck, Oeldruck, Oeltemperatur, Raildruck, Kuehlmittel, Getriebeoel (left column 0/2/4,
 * right 1/3/5). Lambda and Tempo stay selectable. On the B57 oil pressure is 22 42B9, the gearbox oil EGS 22 DA12. */
const unsigned char kRowDefaults[TD_TILES] = {0, 3, 16, 8, 4, 5, 0, 0};
/* names as written in the car (Latin-1 for the head unit), catalogue order = TD_NAMES */
const char *const kName[TD_CAT] = {"Ladedruck", "Drehzahl", "Tempo", "\326ldruck", "K\374hlmittel", "Getriebe\366l", "Ansaugluft",
    "Lambda", "Raildruck", "Motorlast", "Drosselklappe", "Z\374ndwinkel", "Beschleunigung", "GK kurz", "GK lang",
    "Max. Ladedruck", "\326ltemperatur"};

struct PollCtx {
    char host[16];
    unsigned port;
    track_frame *frame;
    volatile sig_atomic_t *cancel;
    volatile sig_atomic_t *reset;
    unsigned shift;
};
extern "C" void *trackdial_thread(void *arg) {
    PollCtx *c = static_cast<PollCtx *>(arg);
    trackdeck_poll_run(c->host, c->port, c->frame, c->cancel, c->shift, c->reset);
    delete c;
    return 0;
}
}  // namespace

class TrackOwl : public bmw::PluginApp {
    pthread_t tid_;
    bool active_;
    volatile sig_atomic_t cancel_;
    volatile sig_atomic_t resetReq_;
    track_frame frame_;
    unsigned generation_;
    unsigned char slot_[TD_TILES];   /* row k shows catalogue value slot_[k] (the first kRows entries are used) */
    unsigned visMask_;               /* visible-state mask (bits: 100 main / 105 config); poll iff != 0 */
    int cdsOilC_; bool cdsOil_, cdsSub_;   /* oil temperature from "engine.temperature" (car data service) */
    track_frame last_;               /* last connected frame, shown through short link drops */
    unsigned lost_;
    unsigned scaleImg_;                      /* engine-speed scale picture last sent (64090 at start, from the XML) */

    bool onCdsTemp(const bmw::BasicString<unsigned short> &v) {
        char j[160]; int c = 0, o = cdsOilC_;
        cdsext::u16_to_ascii(cdsext::u16data(v), j, sizeof j);
        if (cdsext::parse_engine_temperature(j, &c, &o) & 2u) { cdsOilC_ = o; cdsOil_ = true; }
        return true;
    }
    void cdsSubscribe() {            /* one subscribe per property: the watchdog-safe path (see cds_ext.h) */
        if (cdsSub_) return;
        bmw::BasicString<char> nm("engine.temperature");
        cdsext::CdsDelegate cb; cb.m_obj = this;
        cb.m_exec = &cdsext::CdsDelegate::execImpl<TrackOwl, &TrackOwl::onCdsTemp>;
        cdsext::cdsAddPropertyChangedEventHandler(this, nm, 0u, cb);
        cdsSub_ = true;
    }
    void cdsUnsubscribe() {
        if (!cdsSub_) return;
        bmw::BasicString<char> nm("engine.temperature");
        cdsext::cdsRemovePropertyChangedEventHandler(this, nm);
        cdsSub_ = false;
    }

    /* what the page shows now: only differences are sent to the HMI */
    struct Row { unsigned bar; char value[24]; };
    Row rpm_, row_[6];
    void invalidate() {
        memset(&rpm_, 0xff, sizeof rpm_); memset(row_, 0xff, sizeof row_);
        rpm_.value[0] = 1; rpm_.value[1] = 0;
        for (unsigned i = 0; i < kRows; ++i) { row_[i].value[0] = 1; row_[i].value[1] = 0; }
    }
    bool onVis(const bmw::Parcel &e, unsigned bit) {
        bool vis; if (!e.readBool(vis)) return true;
        unsigned nm = vis ? (visMask_ | bit) : (visMask_ & ~bit);
        if (nm == visMask_) return true;
        visMask_ = nm;
        if (visMask_) {
            if (!active_) { invalidate(); startPoller(); render(); postPoll(); }
        } else stopPoller();
        return true;
    }
    bool onVisMain(const bmw::Parcel &e) { return onVis(e, 1u); }
    bool onVisCfg (const bmw::Parcel &e) { return onVis(e, 2u); }

    void setConfigLabel(unsigned k) {
        char s[48]; snprintf(s, sizeof s, "%u: %s", k + 1u, kName[slot_[k] < (unsigned)TD_CAT ? slot_[k] : 0u]);
        updateModel(120u + k, bmw::BasicString<char>(s));
    }
    void setName(unsigned k) { updateModel(200u + 10u * k, bmw::BasicString<char>(kName[slot_[k] < (unsigned)TD_CAT ? slot_[k] : 0u])); }
    template <unsigned K> bool cycleSlot(const bmw::Parcel &) {
        if (K < kRows) {
            /* diesel: skip what only a petrol engine gives (spark advance 11, fuel trims 13 / 14; catalogue = kName) */
            unsigned n = 0;
            do gauge_slot_cycle(slot_, K, (unsigned)TD_TILES, (unsigned)TD_CAT);
            while (hsfz_engine_diesel() && ++n < (unsigned)TD_CAT && (slot_[K] == 11u || slot_[K] == 13u || slot_[K] == 14u));
            setName(K); setConfigLabel(K);
            gauge_prefs_save(kPrefsFile, slot_, (unsigned)TD_TILES);
            invalidate(); render();
        }
        return true;
    }
    bool resetSlots(const bmw::Parcel &) {
        gauge_slots_reset(slot_, kRowDefaults, (unsigned)TD_TILES);
        for (unsigned i = 0; i < kRows; ++i) { setName(i); setConfigLabel(i); }
        gauge_prefs_save(kPrefsFile, slot_, (unsigned)TD_TILES);
        invalidate(); render();
        return true;
    }

    track_frame snapshot() {
        track_frame f; unsigned s0, s1; int tries = 0;
        do { s0 = frame_.seq; f = frame_; s1 = frame_.seq; ++tries; }
        while ((s0 & 1u || s0 != s1) && tries < 6);
        return f;
    }
    void postPoll() {
        bmw::Parcel d; d.writeUInt32(kPoll); d.writeUInt32(generation_);
        post(bmw::Message(kDataUpdateMessage, d), kUiPeriodMs);
    }
    void showPic(unsigned &was, unsigned model, unsigned image) {
        if (was != image) { updateModel(model, bmw::ImageID(image)); was = image; }
    }
    void showText(char *was, unsigned cap, unsigned model, const char *txt) {
        if (strcmp(was, txt)) { updateModel(model, bmw::BasicString<char>(txt)); strncpy(was, txt, cap - 1); was[cap - 1] = 0; }
    }
    /* bar step 0..32 of catalogue value cat; boost on 0..4 bar (the B57 Stage 2 makes 3,5 bar), the rest td_step() */
    static unsigned barStep(unsigned cat, long raw) {
        if (cat == 0u) { long n = raw < 0 ? 0 : raw > 4000 ? 4000 : raw; return (unsigned)((n * 32 + 2000) / 4000); }
        return td_step(raw, cat);
    }

    void render() {
        track_frame f = snapshot();
        if (f.connected) { last_ = f; lost_ = 0; }
        else if (last_.connected && lost_ < kGraceFrames) { ++lost_; f = last_; }
        /* diesel (car 2026-12-13): the DDE gives no oil temperature; the car's data service does (whole degC) */
        if (!(f.valid & (1u << TD_OILT)) && cdsOil_) { f.oilt_dC = cdsOilC_ * 10; f.valid |= 1u << TD_OILT; }
        char txt[24], num[16];
        /* ---- engine speed across the top ---- */
        { long raw; int ok = trackdial_raw(&f, 1u, &raw);
          const bool petrol = hsfz_engine_known() && !hsfz_engine_diesel(), quad = hsfz_dde_proven() != 0;
          const unsigned top = petrol ? kRpmMaxP : quad ? kRpmMaxQ : kRpmMax;
          const unsigned base = petrol ? kImgRpmP : quad ? kImgRpmQ : kImgRpm, sc = petrol ? kImgScaleP : quad ? kImgScaleQ : kImgScale;
          unsigned r = ok ? (raw < 0 ? 0u : raw > (long)top ? top : (unsigned)raw) : 0u;
          if (ok) { tt_fmt(num, sizeof num, raw, 1, 0); snprintf(txt, sizeof txt, "%s 1/min", num); } else strcpy(txt, "-- 1/min");
          if (sc != scaleImg_) { updateModel(73u, bmw::ImageID(sc)); scaleImg_ = sc; }
          showPic(rpm_.bar, 72u, base + (r + 50u) / 100u);
          showText(rpm_.value, sizeof rpm_.value, 71u, txt); }
        /* ---- the six rows ---- */
        for (unsigned k = 0; k < kRows; ++k) {
            const unsigned cat = slot_[k] < (unsigned)TD_CAT ? slot_[k] : 0u, m = 200u + 10u * k;
            long raw; int ok = trackdial_raw(&f, cat, &raw);
            const char *unit = TT_DEF[cat].unit;
            if (ok) { tt_fmt(num, sizeof num, raw, TT_DEF[cat].div, TT_DEF[cat].dec);
                      if (unit[0]) snprintf(txt, sizeof txt, "%s %s", num, unit); else snprintf(txt, sizeof txt, "%s", num); }
            else strcpy(txt, "--");
            const int st = ok ? tt_state(cat, raw) : TT_NONE;
            const unsigned col = st == TT_COLD ? 1u : st == TT_HOT ? 2u : 0u;
            showText(row_[k].value, sizeof row_[k].value, m + 1u, txt);
            showPic(row_[k].bar, m + 2u, kImgRow + 64u * col + (ok ? barStep(cat, raw) : 0u));
        }
    }

    bool startPoller() {
        if (active_) return true;
        const DiagnosticGateway gw(kGatewayFile);
        PollCtx *c = new PollCtx;
        memset(c, 0, sizeof *c);
        strncpy(c->host, gw.host(), sizeof c->host - 1);
        c->port = kGatewayPort; c->frame = &frame_; c->cancel = &cancel_; c->reset = &resetReq_; c->shift = kShiftRpm;
        cancel_ = 1;
        if (pthread_create(&tid_, 0, trackdial_thread, c) != 0) { delete c; return false; }
        active_ = true;
        return true;
    }
    void stopPoller() {
        ++generation_;
        cancel_ = 0;
        if (active_) { pthread_join(tid_, 0); active_ = false; }
    }

public:
    TrackOwl(bmw::IDispatcher &d, bmw::BasicString<char> name, unsigned maj, unsigned min,
              bmw::RHMIInterfaceVersion v, const bmw::Bundle &cfg, const bmw::Bundle &res)
        : PluginApp(d, name, maj, min, v, cfg, res),
          tid_(0), active_(false), cancel_(1), resetReq_(0), generation_(0), visMask_(0u),
          cdsOilC_(0), cdsOil_(false), cdsSub_(false), lost_(0), scaleImg_(64090u) {
        memset(&frame_, 0, sizeof frame_); memset(&last_, 0, sizeof last_);
        gauge_slots_reset(slot_, kRowDefaults, (unsigned)TD_TILES);
        invalidate();
    }
    virtual ~TrackOwl() { stopPoller(); cdsUnsubscribe(); }
    virtual bool onFinalize() { stopPoller(); cdsUnsubscribe(); return true; }

    virtual bool onInit() {
        hsfz_bridge_prewarm();          /* the cable-free link is opened once at iDrive start; apps only attach */
        stopPoller();
        memset(&frame_, 0, sizeof frame_); memset(&last_, 0, sizeof last_); lost_ = 0; scaleImg_ = 64090u;
        gauge_prefs_load(kPrefsFile, slot_, kRowDefaults, (unsigned)TD_TILES, (unsigned)TD_CAT);
        invalidate();
        updateModel(70u, bmw::BasicString<char>("Drehzahl"));
        for (unsigned i = 0; i < kRows; ++i) { setName(i); setConfigLabel(i); }
        cdsSubscribe();
        typedef bmw::Delegate<bool, const bmw::Parcel &> Action;
        typedef bool (*H)(void *, const bmw::Parcel &);
        static const H cycleH[6] = {
            &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<0> >, &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<1> >,
            &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<2> >, &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<3> >,
            &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<4> >, &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<5> > };
        Action a; a.m_obj = this;
        for (unsigned k = 0; k < kRows; ++k) { a.m_exec = cycleH[k]; addHandler(90u + k, a); }   /* 90..95: never the numbers of data models */
        a.m_exec = &Action::execImpl<TrackOwl, &TrackOwl::resetSlots>; addHandler(48u, a);
        a.m_exec = &Action::execImpl<TrackOwl, &TrackOwl::onVisMain>; addHandler(100u, 11u, a); addHandler(100u, 1u, a);   /* 11 = shown, 1 = entered */
        a.m_exec = &Action::execImpl<TrackOwl, &TrackOwl::onVisCfg>;  addHandler(105u, 11u, a); addHandler(105u, 1u, a);
        visMask_ = 0u;          /* reading starts when the page is entered or shown */
        render();
        postPoll();
        return true;
    }

    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel &data) {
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
PluginAppInfo pluginAppInfo = {1, "TrackOwl", "OwlDrive", 1,
                              create_app<TrackOwl>, destroy_app};
}
