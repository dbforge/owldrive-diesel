/* HealthOwl — NBT Evo HMI plugin (bmw::PluginApp). READ-ONLY multi-module fault scanner. A "Scan"
 * button runs health_scan_run() on a worker thread (in-process HSFZ, UDS 19 02) and shows the report.
 * No writes, no clear (clearing codes is a gated write — not in this app). Reuses the HeadlightAim
 * thread/pipe/poll structure. */
#include "plugin_factory.h"
#include "hsfz_core.h"
#include "diagnostic_gateway.h"
#include "health_data.h"
#include "gw_lease.h"            /* 42861 gateway lease: coexist with the inotbarnacle apps */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

namespace {
const unsigned kPoll = 0x484C5448u;          /* "HLTH" */
const unsigned kDataUpdateMessage = 0x40000003u;
const unsigned kGatewayPort = 6801u;
/* Measured in BMW's real HMI (IDEmu render of HmiMain3D, 2026-11-30, the project notes 9d/9e): a Richtext label
 * draws ~49 px per line and WRAPS at its width (~21 px per character => ~56 characters in the 1200 px report
 * label). The 386 px report label therefore shows 7 lines: 1 page header + 6 report lines. The earlier value
 * of 14 put half of every page below the label (the "long DTC list is cut off" seen at the car). */
enum { LINES_PER_PAGE = 7, WRAP_COLS = 40 };  /* literals -> no __aeabi_idiv; 7 rows of 640 px (layout 2026-12-14) */
const char kGatewayFile[] = "/var/opt/hmi/data/ID5/Plugins/HealthOwl/gateway-ip.txt";

struct ScanCtx {
    char host[16];
    unsigned port;
    int writefd;
    volatile sig_atomic_t *cancel;
 int full; };

extern "C" void *health_thread(void *arg) {
    ScanCtx *c = static_cast<ScanCtx *>(arg);
    char buf[6144]; buf[0] = 0;   /* full-vehicle scan (23 ECUs) can be long if many faults are stored */
    int lock = gw_reserve();                 /* one diagnostic client at a time (coexist with other apps) */
    if (lock < 0) {
        strncpy(buf, "Diagnose belegt. Bitte erneut versuchen.", sizeof buf - 1);
    } else {
        health_scan_mode(c->full);
        health_scan_run(c->host, c->port, buf, sizeof buf, c->cancel);
        close(lock);                         /* release the gateway lease */
    }
    unsigned n = 0; while (n < sizeof buf && buf[n]) ++n;
    if (n) { ssize_t w = write(c->writefd, buf, n); (void)w; }
    close(c->writefd);
    delete c;
    return 0;
}
}  // namespace

class HealthOwl : public bmw::PluginApp {
    pthread_t tid_;
    bool active_;
    int pipe_;
    unsigned generation_;
    volatile sig_atomic_t cancel_;
    enum { RESULT_CAP = 6144 };
    char result_[RESULT_CAP];
    size_t used_;
    int page_;                               /* current report page (paginated scroll via Prev/Next) */

    /* Page (layout 2026-12-14): model 50 = summary line (the report's first line) or a status text, rows 51..57 =
     * unit name / report line, 61..67 = the unit's state ("2 Fehler"), 58 = "1 / 3". Only changes are sent. */
    char shown_[16][64];
    void put(unsigned model, const char *v) {
        unsigned k = model - 50u;
        if (k < 16u && strncmp(shown_[k], v, sizeof shown_[k] - 1) == 0) return;
        updateModel(model, bmw::BasicString<char>(v));
        if (k < 16u) { strncpy(shown_[k], v, sizeof shown_[k] - 1); shown_[k][sizeof shown_[k] - 1] = 0; }
    }
    void clearRows() { for (unsigned r = 0; r < (unsigned)LINES_PER_PAGE; ++r) { put(51u + r, ""); put(61u + r, ""); } put(58u, ""); }
    void status(const char *v) { put(50u, v); clearRows(); }

    /* One report line into row r: "# Motor (DDE): 2 Fehler" -> "Motor (DDE)" left, "2 Fehler" right; other lines
     * (codes, notes) whole on the left, indented lines keep their spaces. */
    void showRow(unsigned r, const char *line, size_t len) {
        char left[64], right[32]; size_t n = len < sizeof left - 1 ? len : sizeof left - 1;
        memcpy(left, line, n); left[n] = 0; right[0] = 0;
        if (left[0] == '#' && left[1] == ' ') {
            memmove(left, left + 2, strlen(left + 2) + 1);
            char *c = strstr(left, ": ");
            if (c) { strncpy(right, c + 2, sizeof right - 1); right[sizeof right - 1] = 0; *c = 0; }
        }
        put(51u + r, left); put(61u + r, right);
    }

    /* Show LINES_PER_PAGE report lines (after the summary line) starting at page_. The report (23 ECUs) can be far
     * longer than the page, and labels do not scroll, so Prev/Next page through it. page_ is clamped. */
    void showPage() {
        if (!used_) { status("Schnelltest: die wichtigsten Steuerger\344te. Volltest: alle."); return; }
        size_t p = 0; while (p < used_ && result_[p] != '\n') ++p;
        { char sum[64]; size_t n = p < sizeof sum - 1 ? p : sizeof sum - 1; memcpy(sum, result_, n); sum[n] = 0; put(50u, sum); }
        if (p < used_) ++p;
        const size_t body = p;
        int total = 0, i;
        for (i = (int)body; i < (int)used_; ++i) if (result_[i] == '\n') ++total;
        if (body < used_) ++total;
        int pages = (total + (LINES_PER_PAGE - 1)) / LINES_PER_PAGE;   /* literal divisor */
        if (pages < 1) pages = 1;
        if (page_ >= pages) page_ = pages - 1;
        if (page_ < 0) page_ = 0;
        int line = 0; p = body;
        while (p < used_ && line < page_ * LINES_PER_PAGE) { if (result_[p] == '\n') ++line; ++p; }
        for (unsigned r = 0; r < (unsigned)LINES_PER_PAGE; ++r) {
            if (p >= used_) { put(51u + r, ""); put(61u + r, ""); continue; }
            size_t e = p; while (e < used_ && result_[e] != '\n') ++e;
            showRow(r, result_ + p, e - p);
            p = e < used_ ? e + 1 : e;
        }
        char pg[16]; if (pages > 1) snprintf(pg, sizeof pg, "%d / %d", page_ + 1, pages); else pg[0] = 0;
        put(58u, pg);
    }
    /* Hard-wrap the finished report to WRAP_COLS so every stored line is exactly one line on screen and the
     * fixed LINES_PER_PAGE paging stays true (the HMI would otherwise wrap long lines itself and push the
     * rest of the page out of the label). In place via a scratch copy; truncates if the buffer is full. */
    void wrapReport() {
        static char tmp[RESULT_CAP];
        size_t i, o = 0; int col = 0; long sp = -1;        /* sp: position in tmp of the last space of this line */
        bool first = true;                                 /* the summary line has its own wide field: not wrapped */
        for (i = 0; i < used_ && o < sizeof tmp - 2; ++i) {
            char ch = result_[i];
            if (ch == '\n') { tmp[o++] = ch; col = 0; sp = -1; first = false; continue; }
            if (!first && col >= WRAP_COLS) {                        /* break at a word boundary (fault descriptions), else hard */
                if (sp >= 0 && ch != ' ') { tmp[sp] = '\n'; col = (int)(o - (size_t)sp - 1); sp = -1; }
                else { tmp[o++] = '\n'; col = 0; sp = -1; if (o >= sizeof tmp - 2) break; if (ch == ' ') continue; }
            }
            if (ch == ' ' && col > 8) sp = (long)o;
            tmp[o++] = ch; ++col;
        }
        memcpy(result_, tmp, o); used_ = o; result_[used_] = 0;
    }
    bool doPrev(const bmw::Parcel &) { if (page_ > 0) --page_; showPage(); return true; }
    bool doNext(const bmw::Parcel &) { ++page_; showPage(); return true; }   /* showPage clamps the top */

    void joinWorker() { if (active_) { pthread_join(tid_, 0); active_ = false; } }
    void stopWorker() {
        ++generation_;
        cancel_ = 0;
        joinWorker();
        if (pipe_ >= 0) { close(pipe_); pipe_ = -1; }
    }
    void postPoll() {
        bmw::Parcel d; d.writeUInt32(kPoll); d.writeUInt32(generation_);
        post(bmw::Message(kDataUpdateMessage, d), 150u);
    }

    bool doScan(const bmw::Parcel &) { return startScan(0); }      /* Primary scan */
    bool doFull(const bmw::Parcel &) { return startScan(1); }      /* Full scan */
    bool startScan(int full) {
        if (active_ || pipe_ >= 0) return true;              /* one scan at a time */
        ++generation_;
        int channel[2];
        if (pipe(channel) < 0) { status("Test konnte nicht gestartet werden."); return true; }
        if (fcntl(channel[0], F_SETFL, O_NONBLOCK) < 0) {
            close(channel[0]); close(channel[1]); status("Test konnte nicht gestartet werden."); return true;
        }
        const DiagnosticGateway gw(kGatewayFile);
        ScanCtx *c = new ScanCtx; memset(c, 0, sizeof *c);
        c->full = full;
        strncpy(c->host, gw.host(), sizeof c->host - 1);
        c->port = kGatewayPort; c->writefd = channel[1]; cancel_ = 1; c->cancel = &cancel_;
        if (pthread_create(&tid_, 0, health_thread, c) != 0) {
            delete c; close(channel[0]); close(channel[1]); status("Test konnte nicht gestartet werden."); return true;
        }
        active_ = true; pipe_ = channel[0]; used_ = 0;
        status("Test l\344uft ...");
        postPoll();
        return true;
    }

public:
    HealthOwl(bmw::IDispatcher &d, bmw::BasicString<char> name, unsigned maj, unsigned min,
               bmw::RHMIInterfaceVersion v, const bmw::Bundle &cfg, const bmw::Bundle &res)
        : PluginApp(d, name, maj, min, v, cfg, res),
          tid_(0), active_(false), pipe_(-1), generation_(0), cancel_(1), used_(0), page_(0) { memset(shown_, 1, sizeof shown_); for (unsigned k = 0; k < 16u; ++k) shown_[k][1] = 0; }
    virtual ~HealthOwl() { stopWorker(); }
    virtual bool onFinalize() { stopWorker(); return true; }

    virtual bool onInit() {
        hsfz_bridge_prewarm();          /* the cable-free link is opened once at iDrive start; apps only attach */
        stopWorker();
        health_dtc_dir("/var/opt/hmi/data/ID5/Plugins/HealthOwl");
        typedef bmw::Delegate<bool, const bmw::Parcel &> Action;
        Action a; a.m_obj = this;
        a.m_exec = &Action::execImpl<HealthOwl, &HealthOwl::doScan>; addHandler(21u, a);
        { Action f; f.m_obj = this; f.m_exec = &Action::execImpl<HealthOwl, &HealthOwl::doFull>; addHandler(24u, f); }
        { Action p; p.m_obj = this; p.m_exec = &Action::execImpl<HealthOwl, &HealthOwl::doPrev>; addHandler(22u, p); }
        { Action nx; nx.m_obj = this; nx.m_exec = &Action::execImpl<HealthOwl, &HealthOwl::doNext>; addHandler(23u, nx); }
        put(59u, "Liest nur, l\366scht nichts.");
        status("Schnelltest: die wichtigsten Steuerger\344te. Volltest: alle.");
        return true;
    }

    virtual bool invokeDataUpdate(unsigned key, const bmw::Parcel &data) {
        if (key != kPoll) return PluginApp::invokeDataUpdate(key, data);
        unsigned gen;
        if (!data.readUInt32(gen)) return false;
        if (gen != generation_) return true;
        if (pipe_ >= 0) {
            ssize_t n = read(pipe_, result_ + used_, sizeof result_ - 1 - used_);
            if (n > 0) used_ += static_cast<size_t>(n);
            else if (n == 0 || (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)) {
                while (used_ && (result_[used_-1] == '\n' || result_[used_-1] == '\r')) --used_;
                result_[used_] = 0;
                wrapReport();
                page_ = 0;
                if (used_) showPage(); else status("Kein Ergebnis vom Test.");
                close(pipe_); pipe_ = -1; joinWorker();
                return true;
            }
        }
        if (pipe_ >= 0 || active_) postPoll();
        return true;
    }
};

extern "C" {
__attribute__((visibility("default")))
PluginAppInfo pluginAppInfo = {1, "HealthOwl", "OwlDrive", 1,
                              create_app<HealthOwl>, destroy_app};
}
