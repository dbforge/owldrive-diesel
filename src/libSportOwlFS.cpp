/* Sport Owl FS - V2 full-screen version of SportOwl (the project notes; approved design 2026-12-02).
 * Same READ-ONLY data layer as the pilot (sport_data.c). While the page is visible the plugin starts the shared
 * renderer `fsrender` (fs_session.h) and sends it one fs_state per UI tick; the renderer draws the whole panel.
 * The RHMI page underneath is a plain text fallback that stays usable if the window never appears.
 * Models: 50/51/52 fallback text lines.  Actions: 23 reset peaks, 6023 = focus on the Reset key. */
#include "plugin_factory.h"
#include "gw_resolve.h"
#include "sport_data.h"
#include "fs_session.h"
#include "hsfz_core.h"     /* hsfz_dme_verified */
#include "units_de.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

namespace {
const unsigned kPoll = 0x53504632u;          /* "SPF2" */
const unsigned kDataUpdateMessage = 0x40000003u;
const unsigned kGatewayPort = 6801u;
const unsigned kUiPeriodMs = 60u;
const char kRoot[] = "/var/opt/hmi/data/ID5/Plugins/SportOwlFS";
const char kGatewayFile[] = "/var/opt/hmi/data/ID5/Plugins/SportOwlFS/gateway-ip.txt";

struct PollCtx { char host[16]; unsigned port; sport_frame *frame; volatile sig_atomic_t *cancel, *reset; };
extern "C" void *sportfs_thread(void *arg) {
    PollCtx *c = static_cast<PollCtx *>(arg);
    sport_poll_run(c->host, c->port, c->frame, c->cancel, c->reset);
    delete c;
    return 0;
}
}  // namespace

class SportOwlFS : public bmw::PluginApp {
    pthread_t tid_;
    bool active_, visible_;
    int gLong_, gLat_;
    unsigned char scale_[3];             /* bar size steps: boost, torque, power (grow with the car, scales2.prefs) */
    volatile sig_atomic_t cancel_, resetReq_;
    sport_frame frame_;
    unsigned generation_, seq_;
    FsSession session_;
    char txt_[3][96];

    void text(unsigned k, const char *v) {
        if (strncmp(v, txt_[k], sizeof txt_[k]) != 0) {
            updateModel(50u + k, bmw::BasicString<char>(v));
            strncpy(txt_[k], v, sizeof txt_[k] - 1); txt_[k][sizeof txt_[k] - 1] = 0;
        }
    }
    sport_frame snapshot() {
        sport_frame f; unsigned s0, s1; int tries = 0;
        do { s0 = frame_.seq; f = frame_; s1 = frame_.seq; ++tries; } while ((s0 & 1u || s0 != s1) && tries < 6);
        return f;
    }
    void postPoll() {
        bmw::Parcel d; d.writeUInt32(kPoll); d.writeUInt32(generation_);
        post(bmw::Message(kDataUpdateMessage, d), kUiPeriodMs);
    }

    void render() {
        sport_frame f = snapshot();
        fs_state st; memset(&st, 0, sizeof st);
        int v = 0;
        if (f.connected) {
            if (f.valid & (1u << SP_BOOST)) v |= 1;
            if (f.valid & (1u << SP_OILT)) v |= 2;
            if (f.valid & (1u << SP_TORQUE)) v |= 4;
            if ((f.valid & (1u << SP_TORQUE)) && (f.valid & (1u << SP_RPM))) v |= 8;
            if (f.valid & (1u << SP_SPEED)) v |= 16;
            if (f.valid & (1u << SP_LAT)) v |= 32;
        }
        st.magic = FS_MAGIC; st.app = FS_APP_SPORT; st.focus = 0; st.seq = ++seq_;
        st.flags = (f.connected ? FS_FLAG_LIVE : 0) | (hsfz_dme_verified() == 0 ? FS_FLAG_UNVERIFIED : 0) | (hsfz_dme_verified() == 2 ? FS_FLAG_FAMILY : 0);
        const int cbar = de_mbar_from_cpsi(f.boost_cpsi) / 10, cbarPk = de_mbar_from_cpsi(f.boost_peak_cpsi) / 10;   /* bar x100 */
        const int ps = de_ps_from_hp(f.hp), psPk = de_ps_from_hp(f.hp_peak);
        st.n[0] = cbar; st.n[1] = f.oilt_C; st.n[2] = f.torque_Nm; st.n[3] = ps;
        gLong_ += (f.long_mg - gLong_) * 2 / 5; gLat_ += (f.lat_mg - gLat_) * 2 / 5;    /* ease toward the new value each 60 ms frame */
        st.n[4] = gLong_; st.n[5] = gLat_;
        st.n[6] = cbarPk; st.n[7] = f.oilt_peak_C; st.n[8] = f.torque_peak_Nm; st.n[9] = psPk;
        st.n[10] = f.g_peak_mg; st.n[11] = v;
        { static const int kBoost[3] = {25, 30, 40}, kTq[5] = {700, 800, 1000, 1200, 1400}, kPs[5] = {600, 800, 1000, 1200, 1400};   /* bar x10, Nm, PS */
          bool grew = false;                         /* a value above the bar: next size, and remember it for this car */
          if (f.connected) {
              while (scale_[0] < 2 && cbar > kBoost[scale_[0]] * 10) { ++scale_[0]; grew = true; }
              while (scale_[1] < 4 && f.torque_Nm > kTq[scale_[1]]) { ++scale_[1]; grew = true; }
              while (scale_[2] < 4 && ps > kPs[scale_[2]]) { ++scale_[2]; grew = true; }
          }
          if (grew) saveScales();
          st.n[12] = kBoost[scale_[0]]; st.n[13] = kTq[scale_[1]]; st.n[14] = kPs[scale_[2]]; }
        session_.send(kRoot, st);                    /* full-screen page; false = renderer not available */

        /* plain fallback page (always kept current) */
        char b[96];
        if (!f.connected) { text(0u, "Gateway: verbinde ..."); text(1u, ""); text(2u, ""); return; }
        { char v[16]; de_fixed(v, sizeof v, cbar, 2);
          snprintf(b, sizeof b, "Ladedruck %s bar    %s %d %sC", v, "\326l", f.oilt_C, "\260"); text(0u, b); }
        snprintf(b, sizeof b, "Drehmoment %d Nm    Leistung %d PS", f.torque_Nm, ps); text(1u, b);
        { char v[16], pk[16]; de_fixed(v, sizeof v, f.long_mg / 10, 2); de_fixed(pk, sizeof pk, f.g_peak_mg / 10, 2);
          snprintf(b, sizeof b, "%s %s g    Max %s g", "L\344ngs", v, pk); text(2u, b); }
    }

    void loadScales() {
        scale_[0] = 0; scale_[1] = 0; scale_[2] = 0;
        FILE *fp = fopen("/var/opt/hmi/data/ID5/Plugins/SportOwlFS/scales2.prefs", "r");
        if (!fp) return;
        int a = fgetc(fp), b = fgetc(fp), c = fgetc(fp); fclose(fp);
        if (a >= '0' && a <= '2') scale_[0] = (unsigned char)(a - '0');
        if (b >= '0' && b <= '4') scale_[1] = (unsigned char)(b - '0');
        if (c >= '0' && c <= '4') scale_[2] = (unsigned char)(c - '0');
    }
    void saveScales() {
        FILE *fp = fopen("/var/opt/hmi/data/ID5/Plugins/SportOwlFS/scales2.prefs", "w");
        if (!fp) return;
        fputc('0' + scale_[0], fp); fputc('0' + scale_[1], fp); fputc('0' + scale_[2], fp); fputc('\n', fp); fclose(fp);
    }
    bool startPoller() {
        if (active_) return true;
        PollCtx *c = new PollCtx; memset(c, 0, sizeof *c);
        gw_resolve(kGatewayFile, c->host);
        c->port = kGatewayPort; c->frame = &frame_; c->cancel = &cancel_; c->reset = &resetReq_;
        cancel_ = 1;
        if (pthread_create(&tid_, 0, sportfs_thread, c) != 0) { delete c; return false; }
        active_ = true;
        return true;
    }
    void stopPoller() {
        ++generation_;
        cancel_ = 0;
        if (active_) { pthread_join(tid_, 0); active_ = false; }
    }

    bool onReset(const bmw::Parcel &) { ++resetReq_; return true; }
    bool onKeyFocus(const bmw::Parcel &) { return true; }                 /* one key: focus index is always 0 */
    bool onVis(const bmw::Parcel &e) {
        bool vis; if (!e.readBool(vis)) return true;
        if (vis == visible_) return true;
        visible_ = vis;
        if (vis) { if (!active_) { startPoller(); render(); postPoll(); } }
        else { stopPoller(); session_.hide(); }
        return true;
    }

public:
    SportOwlFS(bmw::IDispatcher &d, bmw::BasicString<char> name, unsigned maj, unsigned min,
                bmw::RHMIInterfaceVersion vv, const bmw::Bundle &cfg, const bmw::Bundle &res)
        : PluginApp(d, name, maj, min, vv, cfg, res),
          tid_(0), active_(false), visible_(false), cancel_(1), resetReq_(0), generation_(0), seq_(0) {
        memset(&frame_, 0, sizeof frame_); memset(txt_, 0, sizeof txt_); gLong_ = 0; gLat_ = 0;
    }
    virtual ~SportOwlFS() { stopPoller(); session_.hide(); }
    virtual bool onFinalize() { stopPoller(); session_.hide(); return true; }

    virtual bool onInit() {
        hsfz_bridge_prewarm();          /* the cable-free link is opened once at iDrive start; apps only attach */
        stopPoller();
        typedef bmw::Delegate<bool, const bmw::Parcel &> Action;
        Action a; a.m_obj = this;
        a.m_exec = &Action::execImpl<SportOwlFS, &SportOwlFS::onReset>;    addHandler(23u, a);
        a.m_exec = &Action::execImpl<SportOwlFS, &SportOwlFS::onKeyFocus>; addHandler(6023u, a);
        a.m_exec = &Action::execImpl<SportOwlFS, &SportOwlFS::onVis>;      addHandler(100u, 1u, a);   /* event 1 = page really entered (focus); event 11 is only the menu preview (car 2026-12-04) */
        memset(&frame_, 0, sizeof frame_); memset(txt_, 0, sizeof txt_);
        resetReq_ = 0; visible_ = false; loadScales();
        text(0u, "Sport Owl FS: zum Starten \366ffnen.");
        return true;                                  /* nothing runs until the page is visible */
    }

    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel &data) {
        if (key != kPoll) return PluginApp::invokeDataUpdate(key, data);
        unsigned gen;
        if (!data.readUInt32(gen)) return false;
        if (gen != generation_) return true;
        session_.tick();
        render();
        if (active_) postPoll();
        return true;
    }
};

extern "C" {
__attribute__((visibility("default")))
PluginAppInfo pluginAppInfo = {1, "SportOwlFS", "OwlDrive", 1,
                              create_app<SportOwlFS>, destroy_app};
}
