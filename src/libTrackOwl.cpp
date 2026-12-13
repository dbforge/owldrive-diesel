/* TrackOwl (menu page) -- "instrument tapes" (2026-12-13, user-approved concept D; the tile version is
 * libTrackOwl.cpp.tiles_v1). bmw::PluginApp reusing the proven TrackDeck worker (trackdeck_data.c). One engine
 * speed tape + kTapes (7) value tapes; layout math = track_tape.c (host-tested), page + pictures =
 * tools/trackowl_tape_gen.py. Tape i shows catalogue value slot_[i] (TD_CAT = 17), chosen on the Configure page
 * and kept in tapes.prefs (8 numbers; the 8th is unused). Numbers are moved with setProperty 20/21 and hidden
 * with property 3: proven in the emulator (51524/95312), NOT yet on the user's framework. READ-ONLY. */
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
const char kPrefsFile[]   = "/var/opt/hmi/data/ID5/Plugins/TrackOwl/tapes.prefs";    /* new page, new defaults: not the old gauges.prefs */
/* ---- page layout: must match tools/trackowl_tape_gen.py ---- */
const unsigned kTapes = 7u;
const int kRpmCx = 620, kRpmNumY = 24, kTapeX0 = 40, kTapeCy = 258;
const unsigned kImgVT = 64100u, kImgHT = 64200u, kImgVF = 64300u, kImgHF = 64400u;
/* Accent colours of this page. Red, Orange and Blue are not offered: red / blue are the 'too high' and 'cold'
 * colours and orange is too close to red (user 2026-12-13). Amber is the default. Value = colour row of the frame pictures in trackowl_tape_gen.py. */
const unsigned kThemes = 6u;
const char *const kThemeName[6] = {"Bernstein", "Gr\374n", "Cyan", "Magenta", "Lila", "Wei\337"};   /* Latin-1 for the head unit */
const unsigned char kThemeFrame[6] = {4, 2, 3, 8, 9, 1};
const unsigned char kTapeDefaults[TD_TILES] = {2, 0, 16, 4, 5, 3, 7, 0};   /* SPEED BOOST OIL-TEMP COOLANT TRANS OIL-P AFR; the 8th number is the frame colour (0 = Amber) */
inline int tapeX(unsigned i) { return kTapeX0 + (int)((i * 1010u + 3u) / 6u); }   /* 150 wide, 18.33 apart */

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
    unsigned char slot_[TD_TILES];   /* tape i shows catalogue value slot_[i] (the first kTapes entries are used) */
    unsigned color_;
    unsigned visMask_;               /* visible-state mask (bits: 100 main / 104 color / 105 config); poll iff != 0 */
    int cdsOilC_; bool cdsOil_, cdsSub_;   /* oil temperature from "engine.temperature" (car data service) */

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
    struct Num { int vis, pos; char text[12]; };
    struct Tape { unsigned ticks, frame; char value[16]; Num num[TT_HNUM]; };
    Tape rpm_, tape_[7];
    void invalidate() {
        memset(&rpm_, 0xff, sizeof rpm_); memset(tape_, 0xff, sizeof tape_);
        rpm_.value[0] = 1; rpm_.value[1] = 0;
        for (unsigned i = 0; i < kTapes; ++i) { tape_[i].value[0] = 1; tape_[i].value[1] = 0; }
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
    bool onVisCfg2(const bmw::Parcel &e) { return onVis(e, 4u); }

    void setColorLabel() {
        char s[48]; snprintf(s, sizeof s, "Rahmenfarbe: %s", kThemeName[color_ < kThemes ? color_ : 0u]);
        updateModel(110u, bmw::BasicString<char>(s));
    }
    void setConfigLabel(unsigned k) {
        char s[48]; snprintf(s, sizeof s, "%u: %s", k + 1u, TD_NAMES[slot_[k]]);
        updateModel(120u + k, bmw::BasicString<char>(s));
    }
    void setName(unsigned k) { updateModel(200u + 10u * k + 6u, bmw::BasicString<char>(TT_DEF[slot_[k]].name)); }

    template <unsigned Cc> bool changeColor(const bmw::Parcel &) {
        if (Cc < kThemes) {
            color_ = Cc; slot_[kTapes] = (unsigned char)Cc;      /* remembered in the 8th number of tapes.prefs */
            gauge_prefs_save(kPrefsFile, slot_, (unsigned)TD_TILES);
            setColorLabel(); invalidate(); render();
        }
        return true;
    }
    template <unsigned K> bool cycleSlot(const bmw::Parcel &) {
        if (K < kTapes) {
            gauge_slot_cycle(slot_, K, (unsigned)TD_TILES, (unsigned)TD_CAT);
            setName(K); setConfigLabel(K);
            gauge_prefs_save(kPrefsFile, slot_, (unsigned)TD_TILES);
            invalidate(); render();
        }
        return true;
    }
    bool resetSlots(const bmw::Parcel &) {
        gauge_slots_reset(slot_, kTapeDefaults, (unsigned)TD_TILES);
        slot_[kTapes] = (unsigned char)color_;                    /* Reset is about the gauges, not the colour */
        for (unsigned i = 0; i < kTapes; ++i) { setName(i); setConfigLabel(i); }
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

    /* one moving number text: component id, its text model, the axis property (20 = x, 21 = y) */
    void showNum(Num &was, unsigned comp, unsigned model, unsigned axis, const tt_num &n, int pos) {
        int vis = n.visible ? 1 : 0;
        if (vis && strcmp(was.text, n.text)) {
            updateModel(model, bmw::BasicString<char>(n.text));
            strncpy(was.text, n.text, sizeof was.text - 1); was.text[sizeof was.text - 1] = 0;
        }
        if (vis && was.pos != pos) { bmw::Parcel p; p.writeUInt32((unsigned)pos); setProperty(comp, axis, p); was.pos = pos; }
        if (was.vis != vis) { bmw::Parcel v(vis != 0); setProperty(comp, 3u, v); was.vis = vis; }
    }
    void showPic(unsigned &was, unsigned model, unsigned image) {
        if (was != image) { updateModel(model, bmw::ImageID(image)); was = image; }
    }
    void showText(char *was, unsigned cap, unsigned model, const char *txt) {
        if (strcmp(was, txt)) { updateModel(model, bmw::BasicString<char>(txt)); strncpy(was, txt, cap - 1); was[cap - 1] = 0; }
    }

    void render() {
        track_frame f = snapshot();
        /* diesel (car 2026-12-13): the DDE gives no oil temperature; the car's data service does (whole degC) */
        if (!(f.valid & (1u << TD_OILT)) && cdsOil_) { f.oilt_dC = cdsOilC_ * 10; f.valid |= 1u << TD_OILT; }
        const unsigned normal = kThemeFrame[color_ < kThemes ? color_ : 0u];
        /* ---- engine speed across the top ---- */
        { long raw; unsigned phase = 0; tt_num num[TT_HNUM]; char txt[16];
          int ok = trackdial_raw(&f, 1u, &raw);
          if (ok) { tt_rpm(raw, &phase, num); tt_fmt(txt, sizeof txt, raw, 1, 0); }
          else { for (unsigned n = 0; n < (unsigned)TT_HNUM; ++n) num[n].visible = 0; snprintf(txt, sizeof txt, "--"); }
          unsigned col = !ok ? 7u : tt_state(1u, raw) == TT_HOT ? 6u : normal;
          showPic(rpm_.ticks, 60u, kImgHT + phase);
          showPic(rpm_.frame, 67u, kImgHF + col);
          showText(rpm_.value, sizeof rpm_.value, 68u, txt);
          for (unsigned n = 0; n < (unsigned)TT_HNUM; ++n) {
              int w = (int)strlen(num[n].text) * 19;                       /* centre the number on its mark */
              showNum(rpm_.num[n], 310u + n, 61u + n, 20u, num[n], kRpmCx + num[n].rel - w / 2);
          } }
        /* ---- the seven tapes ---- */
        for (unsigned i = 0; i < kTapes; ++i) {
            const unsigned cat = slot_[i], c = 400u + 10u * i, m = 200u + 10u * i;
            long raw; unsigned phase = 0; tt_num num[TT_VNUM]; char txt[16];
            int ok = trackdial_raw(&f, cat, &raw);
            if (ok) { tt_vertical(cat, raw, &phase, num); tt_fmt(txt, sizeof txt, raw, TT_DEF[cat].div, TT_DEF[cat].dec); }
            else { for (unsigned n = 0; n < (unsigned)TT_VNUM; ++n) num[n].visible = 0; snprintf(txt, sizeof txt, "--"); }
            int st = ok ? tt_state(cat, raw) : TT_NONE;
            unsigned col = st == TT_NONE ? 7u : st == TT_COLD ? 5u : st == TT_HOT ? 6u : normal;
            showPic(tape_[i].ticks, m, kImgVT + phase);
            showPic(tape_[i].frame, m + 4u, kImgVF + col * 8u + tt_unit_index(cat));
            showText(tape_[i].value, sizeof tape_[i].value, m + 5u, txt);
            for (unsigned n = 0; n < (unsigned)TT_VNUM; ++n)
                showNum(tape_[i].num[n], c + 1u + n, m + 1u + n, 21u, num[n], kTapeCy + num[n].rel - 24);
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
          tid_(0), active_(false), cancel_(1), resetReq_(0), generation_(0), color_(0), visMask_(0u),
          cdsOilC_(0), cdsOil_(false), cdsSub_(false) {
        memset(&frame_, 0, sizeof frame_);
        gauge_slots_reset(slot_, kTapeDefaults, (unsigned)TD_TILES);
        invalidate();
    }
    virtual ~TrackOwl() { stopPoller(); cdsUnsubscribe(); }
    virtual bool onFinalize() { stopPoller(); cdsUnsubscribe(); return true; }

    virtual bool onInit() {
        hsfz_bridge_prewarm();          /* the cable-free link is opened once at iDrive start; apps only attach */
        stopPoller();
        memset(&frame_, 0, sizeof frame_);
        gauge_prefs_load(kPrefsFile, slot_, kTapeDefaults, (unsigned)TD_TILES, (unsigned)TD_CAT);
        color_ = slot_[kTapes] < kThemes ? slot_[kTapes] : 0u;
        invalidate();
        for (unsigned i = 0; i < kTapes; ++i) { setName(i); setConfigLabel(i); }
        cdsSubscribe();
        typedef bmw::Delegate<bool, const bmw::Parcel &> Action;
        typedef bool (*H)(void *, const bmw::Parcel &);
        static const H colorH[6] = {
            &Action::execImpl<TrackOwl, &TrackOwl::changeColor<0> >, &Action::execImpl<TrackOwl, &TrackOwl::changeColor<1> >,
            &Action::execImpl<TrackOwl, &TrackOwl::changeColor<2> >, &Action::execImpl<TrackOwl, &TrackOwl::changeColor<3> >,
            &Action::execImpl<TrackOwl, &TrackOwl::changeColor<4> >, &Action::execImpl<TrackOwl, &TrackOwl::changeColor<5> > };
        static const H cycleH[7] = {
            &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<0> >, &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<1> >,
            &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<2> >, &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<3> >,
            &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<4> >, &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<5> >,
            &Action::execImpl<TrackOwl, &TrackOwl::cycleSlot<6> > };
        Action a; a.m_obj = this;
        for (unsigned c = 0; c < kThemes; ++c) { a.m_exec = colorH[c]; addHandler(40u + c, a); }
        for (unsigned k = 0; k < kTapes; ++k) { a.m_exec = cycleH[k]; addHandler(90u + k, a); }   /* 90..96: never the numbers of data models */
        a.m_exec = &Action::execImpl<TrackOwl, &TrackOwl::resetSlots>; addHandler(48u, a);
        a.m_exec = &Action::execImpl<TrackOwl, &TrackOwl::onVisMain>; addHandler(100u, 11u, a); addHandler(100u, 1u, a);   /* 11 = shown, 1 = entered */
        a.m_exec = &Action::execImpl<TrackOwl, &TrackOwl::onVisCfg>;  addHandler(104u, 11u, a); addHandler(104u, 1u, a);
        a.m_exec = &Action::execImpl<TrackOwl, &TrackOwl::onVisCfg2>; addHandler(105u, 11u, a); addHandler(105u, 1u, a);
        visMask_ = 0u;          /* reading starts when the page is entered or shown */
        setColorLabel();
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
