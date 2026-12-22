/* hsfz_core.c — shared in-process HSFZ/UDS transport for the NBT Evo apps.
 * Extracted verbatim from the proven headlight_hsfz.c (ready/transfer/connect/exchange), with the
 * generic read_did/read_obd wrappers (from trackdeck_data.c/signal_scout.c) and the emit() text helper.
 * The only change vs the per-app copies is the hsfz_ prefix + a public setter for the cancel flag.
 * Integer-only; constant divisors only (no soft-FP, no __aeabi_idiv). */
#ifdef __QNX__
#define _QNX_SOURCE          /* spawn() + struct inheritance for the cable-free bridge launcher */
#else
#define _POSIX_C_SOURCE 200112L
#endif
#include "hsfz_core.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <signal.h>
#include <dirent.h>
#include <spawn.h>
#include <pthread.h>
#include <sys/stat.h>

static volatile sig_atomic_t *s_run;          /* cancel flag; NULL => always run */

void hsfz_set_cancel(volatile sig_atomic_t *flag) {
    s_run = flag;
    signal(SIGPIPE, SIG_IGN);   /* a dropped gateway must give send() EPIPE, not kill the process */
}
int  hsfz_run_ok(void) { return s_run ? *s_run : 1; }

uint64_t hsfz_mono_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);  /* 32-bit /const: no 64-bit libcall */
}

/* The head unit's vsnprintf stops at the first non-ASCII byte of a format (car 2026-12-13 / 12-22: the Fehlerspeicher
 * summary "Gepr\374ft: ..." came out as "Gepr" and the counts landed in the next line). So Latin-1 bytes of the
 * format are swapped for \001 before formatting and put back afterwards, in order (arguments never hold \001). */
void hsfz_emit(char *out, unsigned cap, unsigned *pos, const char *fmt, ...) {
    char f2[256], hi[64];
    unsigned nh = 0, i, start;
    const char *use = fmt;
    if (!out || *pos + 1 >= cap) return;
    if (strlen(fmt) < sizeof f2) {
        for (i = 0; fmt[i]; ++i) {
            unsigned char c = (unsigned char)fmt[i];
            if (c >= 0x80u && nh < sizeof hi) { hi[nh++] = (char)c; f2[i] = '\001'; } else f2[i] = fmt[i];
        }
        f2[i] = 0;
        if (nh) use = f2;
    }
    start = *pos;
    va_list ap; va_start(ap, fmt);
    int k = vsnprintf(out + *pos, cap - *pos, use, ap);
    va_end(ap);
    if (k > 0) { *pos += (unsigned)k; if (*pos >= cap) *pos = cap - 1; }
    if (nh) { unsigned j = 0; for (i = start; i < *pos && j < nh; ++i) if (out[i] == '\001') out[i] = hi[j++]; }
}

/* ---- HSFZ core (verbatim from headlight_hsfz.c; run_ok()+100 ms poll cap) ---- */
static int ready(int fd, short events, uint64_t deadline) {
    struct pollfd p; p.fd = fd; p.events = events; p.revents = 0;
    while (hsfz_run_ok()) {
        uint64_t now = hsfz_mono_ms(); if (now >= deadline) return 0;
        uint64_t wait = deadline - now; if (wait > 100) wait = 100;
        int rc = poll(&p, 1, (int)wait);
        if (rc < 0 && errno == EINTR) continue;
        if (rc > 0 && (p.revents & events)) return 1;
    }
    return 0;
}
static int transfer(int fd, unsigned char *buf, size_t n, int sending, uint64_t deadline) {
    while (n && hsfz_run_ok()) {
        ssize_t k;
        if (!ready(fd, sending ? POLLOUT : POLLIN, deadline)) return 0;
        k = sending ? send(fd, buf, n, 0) : recv(fd, buf, n, 0);
        if (k < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (k <= 0) return 0;
        buf += k; n -= (size_t)k;
    }
    return n == 0;
}
/* Discovery fallback gateway: the link-local address the diagnostic gateway actually answers on for
 * this car (169.254.110.80 — ARP-resolved, stable across sessions). The former 169.254.21.3 was dead
 * (ARP never completed; see RETIRED CLAIMS). Connect waits up to HSFZ_CONNECT_MS for the TCP to
 * establish, because the HU<->gateway link-local connect can take >1s. */
#define HSFZ_FALLBACK_GW "169.254.110.80"
#define HSFZ_CONNECT_MS  5000

const char *hsfz_fallback_gw(void) { return HSFZ_FALLBACK_GW; }

int hsfz_wait_connected(int fd, uint64_t deadline) {
    for (;;) {
        int error = 0; socklen_t elen = sizeof error;
        struct sockaddr_in peer; socklen_t plen = sizeof peer;
        struct pollfd p; uint64_t now, wait; int rc;
        if (!hsfz_run_ok()) return 0;
        /* Probe the real socket state BEFORE giving up on the clock: a socket that is actually
         * connected is kept even if the deadline lapsed or POLLOUT never fired (the at-car bug). */
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &elen) == 0) {
            if (error == 0 && getpeername(fd, (struct sockaddr *)&peer, &plen) == 0) return 1;  /* up */
            if (error != 0) return 0;                            /* connect failed (refused/timeout/...) */
        }
        now = hsfz_mono_ms();
        if (now >= deadline) return 0;                           /* window closed, still not connected */
        wait = deadline - now; if (wait > 100) wait = 100;       /* 100ms cap => stays cancel-responsive */
        p.fd = fd; p.events = POLLOUT; p.revents = 0;
        rc = poll(&p, 1, (int)wait);
        if (rc < 0 && errno == EINTR) continue;
    }
}

static int connect_ipv4_ms(const char *host, unsigned port, unsigned connect_ms) {
    struct sockaddr_in a; int fd, no_delay = 1;
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &a.sin_addr) != 1) return -1;
    fd = socket(AF_INET, SOCK_STREAM, 0); if (fd < 0) return -1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof no_delay);
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) { close(fd); return -1; }
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0 && errno != EINPROGRESS) { close(fd); return -1; }
    if (hsfz_wait_connected(fd, hsfz_mono_ms() + connect_ms)) return fd;
    close(fd); return -1;
}
static unsigned s_connect_ms = HSFZ_CONNECT_MS;   /* shortened only for the periodic HSFZ re-probe while on the tunnel */
static int connect_ipv4(const char *host, unsigned port) { return connect_ipv4_ms(host, port, s_connect_ms); }

/* ---- HSFZ gateway auto-discovery (read-only vehicle-identification; from inotbarnacle diag_link.c) ---- */
/* Pure predicate (no I/O) so the hard filtering is host-testable. sender_be = IPv4 in NETWORK byte order. */
int hsfz_gw_match(const unsigned char *reply, int count, uint32_t sender_be) {
    static const char tag[] = "DIAGADR10";          /* sizeof = 10 (incl NUL); head units answer ...62/...63 */
    uint32_t ip = ntohl(sender_be);
    int i;
    if (count < 6) return 0;
    if ((ip & 0xffff0000u) != 0xa9fe0000u) return 0;       /* must be link-local 169.254/16 */
    if ((ip & 0x0000ff00u) == 0u) return 0;                /* 3rd octet != 0 */
    if ((ip & 0x0000ff00u) == 0x0000ff00u) return 0;       /* 3rd octet != 255 */
    if (reply[4] != 0 || reply[5] != 0x11) return 0;       /* HSFZ identification response */
    for (i = 6; i + (int)sizeof tag <= count; ++i) {
        if (memcmp(reply + i, tag, sizeof tag - 1)) continue;
        if (reply[i + sizeof tag - 1] >= '0' && reply[i + sizeof tag - 1] <= '9') continue;  /* exactly ...10 */
        return 1;
    }
    return 0;
}

int hsfz_discover(char host[16]) {
    const unsigned char query[6] = {0, 0, 0, 0, 0, 0x11};
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    int enable = 1, matches = 0;
    struct sockaddr_in dest;
    struct in_addr found;
    if (fd < 0) return 0;
    found.s_addr = 0;
    memset(&dest, 0, sizeof dest);
    dest.sin_family = AF_INET;
    dest.sin_addr.s_addr = htonl(0xa9feffffu);             /* 169.254.255.255 link-local broadcast */
    dest.sin_port = htons(6811);
    if (setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &enable, sizeof enable) == 0 &&
        fcntl(fd, F_SETFL, O_NONBLOCK) == 0 &&
        sendto(fd, query, sizeof query, 0, (struct sockaddr *)&dest, sizeof dest) == (ssize_t)sizeof query) {
        uint64_t until = hsfz_mono_ms() + 600;
        while (ready(fd, POLLIN, until)) {
            unsigned char reply[1024];
            struct sockaddr_in sender;
            socklen_t size = sizeof sender;
            ssize_t count = recvfrom(fd, reply, sizeof reply, 0, (struct sockaddr *)&sender, &size);
            if (count < 6 || size < sizeof sender || sender.sin_family != AF_INET) continue;
            if (!hsfz_gw_match(reply, (int)count, sender.sin_addr.s_addr)) continue;
            if (matches && found.s_addr != sender.sin_addr.s_addr) { close(fd); return 0; }  /* ambiguous => none */
            found = sender.sin_addr; matches = 1;
        }
    }
    close(fd);
    return matches && inet_ntop(AF_INET, &found, host, 16) != 0;
}

/* Direct HSFZ: "auto" => discover on the standard vehicle port 6801, else the well-known default;
 * a dotted-quad connects directly. Keeps the proven direct path for pinned IPs. */
static int hsfz_connect_direct(const char *host, unsigned port) {
    if (strcmp(host, "auto") != 0) return connect_ipv4(host, port);
    if (port == 6801) {
        char cand[16];
        if (hsfz_discover(cand)) { int fd = connect_ipv4(cand, port); if (fd >= 0) return fd; }
    }
    return connect_ipv4(HSFZ_FALLBACK_GW, port);
}

/* ---- cable-free fallback: the diagbridge worker (the project notes) ----------------------------------------
 * With nothing in OBD the gateway's Ethernet is off and HSFZ cannot connect. `diagbridge` (a separate
 * process, one for all apps) tunnels UDS through the head unit's own diagnostic route and serves it as
 * HSFZ on 127.0.0.1:HSFZ_BRIDGE_PORT, so the fd returned here works with hsfz_exchange() unchanged.
 * If nobody is serving yet we launch the bridge that ships beside the plugin and wait for it briefly. */
#define HSFZ_BRIDGE_PORT     42880
#define HSFZ_BRIDGE_NAME     "diagbridge"
#define HSFZ_PLUGINS_ROOT    "/var/opt/hmi/data/ID5/Plugins"
#define HSFZ_BRIDGE_WAIT_MS  8000     /* DSI open: up to 3 s for the client + 3 s for the target */
#define HSFZ_BRIDGE_RESPAWN_MS 20000  /* never launch more often than this (a bridge with no tunnel exits) */
#define HSFZ_TUNNEL_STICKY_MS 120000  /* once on the tunnel, try it first for this long before re-probing HSFZ */
#define HSFZ_REPROBE_CONNECT_MS 1500  /* that re-probe uses a short connect window so a cable-free drive never stalls 5 s */
#define HSFZ_TUNNEL_MIN_TIMEOUT_MS 8000  /* the bridge always answers (reply or NRC) within its cap: 6 s for fault-memory reads, 5 s else */

static int      s_bridge_fd = -1;        /* the fd currently talking to the bridge, or -1 */
static int      s_bridge_on = 1;
static unsigned s_bridge_port = HSFZ_BRIDGE_PORT;
static char     s_bridge_path[192];      /* explicit launcher path (tests); empty => locate beside the plugin */
static int      s_prefer_tunnel;
static uint64_t s_hsfz_retry_at, s_spawn_ok_at;

void hsfz_bridge_cfg(int enabled, unsigned port, const char *path) {
    s_bridge_on = enabled;
    if (port) s_bridge_port = port;
    s_bridge_path[0] = 0;
    if (path && strlen(path) < sizeof s_bridge_path) strcpy(s_bridge_path, path);
}
int hsfz_on_tunnel(int fd) { return fd >= 0 && fd == s_bridge_fd; }

static int bridge_exists(const char *path) { struct stat st; return stat(path, &st) == 0 && S_ISREG(st.st_mode); }

/* Fills out with the bridge executable's path; 1 if found. Order: explicit (tests), then the first plugin
 * folder that has it (every app ships the same binary, so whichever is installed will do). Deliberately no
 * dladdr(): only libc calls that are plain POSIX or already imported by field-proven plugins are used here. */
static int bridge_locate(char *out, unsigned cap) {
    if (s_bridge_path[0]) { snprintf(out, cap, "%s", s_bridge_path); return bridge_exists(out); }
    {
        DIR *d = opendir(HSFZ_PLUGINS_ROOT);
        struct dirent *e;
        int found = 0;
        if (!d) return 0;
        while (!found && (e = readdir(d)) != 0) {
            if (e->d_name[0] == '.') continue;
            if (strlen(e->d_name) + sizeof HSFZ_PLUGINS_ROOT + sizeof HSFZ_BRIDGE_NAME + 2 > cap) continue;
            snprintf(out, cap, "%s/%s/%s", HSFZ_PLUGINS_ROOT, e->d_name, HSFZ_BRIDGE_NAME);
            found = bridge_exists(out);
        }
        closedir(d);
        return found;
    }
}

/* Launch the bridge detached, with only /dev/null on stdin/stdout/stderr. Returns its pid, or 0. */
#if !defined(__QNX__) || defined(HSFZ_BRIDGE_INHERIT_ENV)   /* tests only: pass the fake-DSI mode through */
extern char **environ;
#endif
static int bridge_spawn(void) {
    char path[192], port_text[12];
    /* /opt/sys/lib holds the DSI library the bridge opens for the tunnel. */
    char library_path[] = "LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/opt/car/lib";
    char *environment[] = {library_path, 0};
    char *args[6];
    char idle_text[] = "3600";              /* stay for an hour without clients: the next app only attaches */
    if (!bridge_locate(path, sizeof path)) return 0;
    chmod(path, 0755);                    /* files staged over ssh `cat` arrive without the exec bit */
    snprintf(port_text, sizeof port_text, "%u", s_bridge_port);
    args[0] = path; args[1] = (char *)"--port"; args[2] = port_text; args[3] = (char *)"--idle"; args[4] = idle_text; args[5] = 0;
#ifdef __QNX__
    {
        int null = open("/dev/null", O_RDWR), child;
        struct inheritance flags;
        int descriptors[3];
        if (null < 0) return 0;
        descriptors[0] = descriptors[1] = descriptors[2] = null;
        memset(&flags, 0, sizeof flags);
        flags.flags = SPAWN_SETSIGDEF | SPAWN_SETSIGMASK | SPAWN_NOZOMBIE;   /* never leaves a zombie in the HMI */
        sigfillset(&flags.sigdefault);
        sigemptyset(&flags.sigmask);
#ifdef HSFZ_BRIDGE_INHERIT_ENV
        (void)environment;
        child = spawn(path, 3, descriptors, &flags, args, environ);
#else
        child = spawn(path, 3, descriptors, &flags, args, environment);
#endif
        close(null);
        return child > 0 ? child : 0;
    }
#else
    {
        posix_spawn_file_actions_t actions;
        pid_t child = -1;
        int error = posix_spawn_file_actions_init(&actions);
        if (error) return 0;
        error = posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
        if (!error) error = posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
        if (!error) error = posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
        signal(SIGCHLD, SIG_IGN);         /* host tests only: auto-reap */
        (void)environment;                /* host tests: inherit the environment (fake DSI mode) */
        if (!error) error = posix_spawn(&child, path, &actions, 0, args, environ);
        posix_spawn_file_actions_destroy(&actions);
        return !error && child > 0 ? (int)child : 0;
    }
#endif
}

static int bridge_dial(void) {
    struct sockaddr_in a; int fd, no_delay = 1;
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((uint16_t)s_bridge_port);
    a.sin_addr.s_addr = htonl(0x7f000001u);
    fd = socket(AF_INET, SOCK_STREAM, 0); if (fd < 0) return -1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof no_delay);
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) { close(fd); return -1; }
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0 && errno != EINPROGRESS) { close(fd); return -1; }
    if (hsfz_wait_connected(fd, hsfz_mono_ms() + 400)) return fd;
    close(fd); return -1;
}

/* ---- open the link once at iDrive start (user 2026-12-06: an app must show data within a couple of seconds) ----
 * Every app calls hsfz_bridge_prewarm() from onInit. All apps live in one process, so the first one that binds a small
 * local port does the work and the others return at once. After 12 s (the head unit's own diagnostic service needs to
 * be up) it starts the bridge unless one is serving, and tries twice more at 20 s intervals. No requests are sent. */
static void *prewarm_main(void *arg) {
    struct sockaddr_in a; int lock, tries;
    (void)arg;
    lock = socket(AF_INET, SOCK_DGRAM, 0);
    if (lock < 0) return 0;
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(42881); a.sin_addr.s_addr = htonl(0x7f000001u);
    if (bind(lock, (struct sockaddr *)&a, sizeof a) < 0) { close(lock); return 0; }     /* another app does it */
    poll(0, 0, 12000);
    for (tries = 0; tries < 3; ++tries) {
        int fd = bridge_dial(), child, w;
        if (fd >= 0) { close(fd); break; }
        child = s_bridge_on ? bridge_spawn() : 0;
        for (w = 0; child > 0 && w < 60 && fd < 0; ++w) {
            poll(0, 0, 150);
            fd = bridge_dial();
            if (fd < 0 && kill(child, 0) != 0) break;       /* it left (no internal link yet): try again later */
        }
        if (fd >= 0) { close(fd); break; }
        poll(0, 0, 20000);
    }
    return 0;                                               /* the lock stays held for the life of the process */
}
void hsfz_bridge_prewarm(void) {
    pthread_t t; pthread_attr_t at;
    if (pthread_attr_init(&at) != 0) return;
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_create(&t, &at, prewarm_main, 0);
    pthread_attr_destroy(&at);
}

/* Connect to a serving bridge; if none is serving, start one (rate-limited) and wait for its tunnel. */
static int bridge_connect(void) {
    int fd = bridge_dial();
    if (fd < 0 && hsfz_run_ok()) {
        uint64_t now = hsfz_mono_ms();
        if (now >= s_spawn_ok_at) {
            s_spawn_ok_at = now + HSFZ_BRIDGE_RESPAWN_MS;
            int child = bridge_spawn();
            if (child > 0) {
                uint64_t until = now + HSFZ_BRIDGE_WAIT_MS;
                while (fd < 0 && hsfz_run_ok() && hsfz_mono_ms() < until) {
                    poll(0, 0, 150);
                    fd = bridge_dial();
                    /* it exits at once when there is no tunnel (or another bridge holds the port): stop waiting */
                    if (fd < 0 && kill(child, 0) != 0) { fd = bridge_dial(); break; }
                }
            }
        }
    }
    if (fd >= 0) s_bridge_fd = fd;
    return fd;
}

/* Dispatcher. Direct HSFZ first (full speed, every ECU, when a cable or pin-8 hold-up is present); when
 * that fails on the vehicle port, the cable-free tunnel. After a tunnel success it is tried first for
 * HSFZ_TUNNEL_STICKY_MS so a cable-free drive does not pay the HSFZ connect timeout on every reconnect. */
static int s_cable_first;      /* set by hsfz_connect_cable for one connect */
int hsfz_connect(const char *host, unsigned port) {
    int fd, tunnel_ok, tunnel_first;
#ifndef __QNX__
    {   /* host tests only: let an unmodified app test binary be pointed at a host-built bridge */
        const char *ep = getenv("HSFZ_BRIDGE_PATH"), *eq = getenv("HSFZ_BRIDGE_PORT");
        if (ep && !s_bridge_path[0] && strlen(ep) < sizeof s_bridge_path) strcpy(s_bridge_path, ep);
        if (eq && atoi(eq) > 0) s_bridge_port = (unsigned)atoi(eq);
    }
#endif
    tunnel_ok = s_bridge_on && port == 6801 && strcmp(host, "127.0.0.1") != 0;
    (void)tunnel_first; (void)s_prefer_tunnel; (void)s_hsfz_retry_at;
    /* Cable-free first (user 2026-12-06: the purpose is reading without a cable). The cable port is tried only when
     * the internal link is not there, or first when the caller asked for the cable (hsfz_connect_cable). */
    if (tunnel_ok && !s_cable_first) {
        fd = bridge_connect();
        if (fd >= 0) return fd;
        if (!hsfz_run_ok()) return -1;
    }
    fd = hsfz_connect_direct(host, port);
    if (fd >= 0) { if (fd == s_bridge_fd) s_bridge_fd = -1; return fd; }
    if (tunnel_ok && s_cable_first && hsfz_run_ok()) { fd = bridge_connect(); if (fd >= 0) return fd; }
    return -1;
}
int hsfz_connect_cable(const char *host, unsigned port) {
    int fd; s_cable_first = 1; fd = hsfz_connect(host, port); s_cable_first = 0; return fd;
}
static uint64_t s_rx_ms;      /* when a reply frame for us last arrived, positive or negative */
/* 1 = drop the connection and reconnect. A link that still delivers replies (our bridge answers every request,
 * with NRC 25 / 21 when the car is silent) is alive: reconnecting would only blank the page. The old rule
 * (no successful read for dead_ms) stays as the recovery for an outage of 20 s. Car 2026-12-10. */
int hsfz_link_dead(uint64_t now, uint64_t last_ok, unsigned dead_ms) {
    if (now - last_ok <= dead_ms) return 0;
    if (now - last_ok > 20000u) return 1;
    return now - s_rx_ms > dead_ms;
}
int hsfz_exchange(int fd, unsigned ecu, const unsigned char *uds, unsigned uds_size,
                  const unsigned char *prefix, unsigned prefix_size,
                  unsigned char *reply, unsigned reply_size, unsigned timeout_ms, unsigned *negative) {
    unsigned char request[48] = {0,0,0,0,0,1,0xf4,0};
    unsigned char header[6], body[4096];
    uint64_t deadline;
    if (fd == s_bridge_fd && timeout_ms < HSFZ_TUNNEL_MIN_TIMEOUT_MS) timeout_ms = HSFZ_TUNNEL_MIN_TIMEOUT_MS;
    deadline = hsfz_mono_ms() + timeout_ms;
    if (uds_size > sizeof request - 8) return -1;
    request[3] = (unsigned char)(uds_size + 2); request[7] = (unsigned char)ecu;
    memcpy(request + 8, uds, uds_size); *negative = 0;
    if (!transfer(fd, request, 8 + uds_size, 1, deadline)) return -1;
    while (hsfz_run_ok()) {
        uint32_t len; unsigned ctrl;
        if (!transfer(fd, header, 6, 0, deadline)) return -1;
        len = ((uint32_t)header[0]<<24)|((uint32_t)header[1]<<16)|((uint32_t)header[2]<<8)|header[3];
        ctrl = ((unsigned)header[4]<<8)|header[5];
        if (len > sizeof body || !transfer(fd, body, len, 0, deadline)) return -1;
        if (ctrl == 0x12) { unsigned char alive[8] = {0,0,0,2,0,0x13,0,0xf4};
            if (!transfer(fd, alive, 8, 1, deadline)) return -1;
            continue; }
        if (ctrl != 1 || len < 3 || body[0] != ecu || body[1] != 0xf4) continue;
        s_rx_ms = hsfz_mono_ms();
        if (len == 5 && body[2] == 0x7f && body[3] == uds[0]) {
            if (body[4] == 0x78) continue;
            *negative = body[4]; return -2; }
        if (len - 2 < prefix_size || memcmp(body + 2, prefix, prefix_size)) continue;
        if (len - 2 > reply_size) return -1;
        memcpy(reply, body + 2, len - 2); return (int)(len - 2);
    }
    return -1;
}

/* ---- several values in one request (2026-12-07, package 12) ---- */
unsigned hsfz_read_group(int fd, unsigned ecu, int obd, const hsfz_item *it, unsigned n, unsigned char *out, unsigned *refused) {
    unsigned char req[16], pre[3], reply[96];
    unsigned nrc = 0, i, pos, mask = 0, rl = 1, idl = obd ? 1u : 2u; int r;
    *refused = 0;
    if (!n || n > (obd ? 6u : 7u)) return 0;
    req[0] = obd ? 0x01 : 0x22;
    for (i = 0; i < n; ++i) { if (!obd) req[rl++] = (unsigned char)(it[i].id >> 8); req[rl++] = (unsigned char)it[i].id; }
    pre[0] = (unsigned char)(req[0] + 0x40); pre[1] = req[1]; pre[2] = req[2];
    r = hsfz_exchange(fd, ecu, req, rl, pre, 1 + idl, reply, sizeof reply, 600, &nrc);
    if (r == -2) { if (nrc != 0x21) *refused = 1; return 0; }
    if (r < 0) return 0;
    pos = 1;
    while (pos + idl <= (unsigned)r) {
        const unsigned id = obd ? reply[pos] : (((unsigned)reply[pos] << 8) | reply[pos + 1]);
        for (i = 0; i < n; ++i) if (it[i].id == id && !(mask & (1u << i))) break;
        if (i == n || it[i].len > 4 || pos + idl + it[i].len > (unsigned)r) break;      /* not asked for, or cut short */
        memcpy(out + 4 * i, reply + pos + idl, it[i].len);
        mask |= 1u << i; pos += idl + it[i].len;
    }
    if (pos != (unsigned)r) *refused = 1;            /* the reply does not have the expected shape: do not build on it */
    return mask;
}

/* ---- silent requests (2026-12-07) ----
 * The cable-free link carries one request at a time for all apps and waits up to 5 s for an answer. A request the
 * unit never answers would cost that on every round. After two failures in a row (a failure that took over a second
 * counts as two) the same request is skipped for 30 s; the first answer clears it. */
enum { MUTE_N = 32, MUTE_MS = 30000, MUTE_KNOWN_MS = 1500, GOOD_N = 64 };
/* requests that answered at least once since iDrive started: these exist on this car, so a failure is a hiccup
 * and they are skipped only briefly (car 2026-12-08: torque gone for long stretches, xDrive values blank after a switch) */
static unsigned s_good[GOOD_N]; static unsigned s_good_n;
static int good_has(unsigned key) { unsigned i; for (i = 0; i < s_good_n; ++i) if (s_good[i] == key) return 1; return 0; }
static void good_add(unsigned key) { if (!good_has(key) && s_good_n < (unsigned)GOOD_N) s_good[s_good_n++] = key; }
static struct { unsigned key; unsigned char fails; uint64_t until; } s_mute[MUTE_N];
static int mute_slot(unsigned key, int make) {
    int i, free_i = -1;
    for (i = 0; i < MUTE_N; ++i) { if (s_mute[i].key == key) return i; if (free_i < 0 && !s_mute[i].key) free_i = i; }
    if (make && free_i >= 0) { s_mute[free_i].key = key; s_mute[free_i].fails = 0; s_mute[free_i].until = 0; return free_i; }
    return -1;
}
static int mute_skip(unsigned key) { int i = mute_slot(key, 0); return i >= 0 && s_mute[i].until > hsfz_mono_ms(); }
static void mute_note(unsigned key, int answered, uint64_t started) {
    int i;
    if (answered) good_add(key);
    i = mute_slot(key, !answered);
    if (i < 0) return;
    if (answered) { s_mute[i].key = 0; s_mute[i].fails = 0; s_mute[i].until = 0; return; }
    s_mute[i].fails = (unsigned char)(s_mute[i].fails + (hsfz_mono_ms() - started > 1000u ? 2 : 1));
    if (s_mute[i].fails >= 2) { s_mute[i].fails = 0; s_mute[i].until = hsfz_mono_ms() + (good_has(key) ? MUTE_KNOWN_MS : MUTE_MS); }
}

int hsfz_read_did(int fd, unsigned ecu, unsigned did, unsigned char *out, unsigned cap) {
    unsigned char req[3] = {0x22,(unsigned char)(did>>8),(unsigned char)did};
    unsigned char pre[3] = {0x62,req[1],req[2]};
    unsigned char reply[160]; unsigned nrc;   /* holds large omnibus blocks, e.g. DME 0x402D = 100-byte payload */
    const unsigned key = 0x22000000u | ((ecu & 0xFFu) << 16) | (did & 0xFFFFu);
    uint64_t t0 = hsfz_mono_ms(); int n;
    if (mute_skip(key)) return -1;
    n = hsfz_exchange(fd, ecu, req, 3, pre, 3, reply, sizeof reply, 500, &nrc);
    if (hsfz_run_ok()) mute_note(key, n >= 3, t0);          /* a cancelled request says nothing about the unit */
    if (n < 3) return -1;
    { unsigned dl = (unsigned)n - 3; if (dl > cap) dl = cap; memcpy(out, reply + 3, dl); return (int)dl; }
}
int hsfz_read_obd(int fd, unsigned ecu, unsigned pid, unsigned char *out, unsigned cap) {
    unsigned char req[2] = {0x01,(unsigned char)pid};
    unsigned char pre[2] = {0x41,(unsigned char)pid};
    unsigned char reply[32]; unsigned nrc;
    const unsigned key = 0x01000000u | ((ecu & 0xFFu) << 16) | (pid & 0xFFu);
    uint64_t t0 = hsfz_mono_ms(); int n;
    if (mute_skip(key)) return -1;
    n = hsfz_exchange(fd, ecu, req, 2, pre, 2, reply, sizeof reply, 400, &nrc);
    if (hsfz_run_ok()) mute_note(key, n >= 2, t0);
    if (n < 2) return -1;
    { unsigned dl = (unsigned)n - 2; if (dl > cap) dl = cap; memcpy(out, reply + 2, dl); return (int)dl; }
}

/* ---- engine-unit identification (see hsfz_core.h) ---- */
static volatile unsigned s_dme_index;
static const unsigned kKnownDme[] = { 0x0F26B4u };   /* DME8FF_R: MG1CS201, B58 Gen2 (the development car). Add proven units here. */
/* MG1 unit types whose program knows every request the apps send (checked in BMW's software files, not on a car),
 * with the identification read from their data files and the engine's cylinder count. */
static const struct { unsigned index; unsigned char cyl; } kFamilyDme[] = {
    {0x0F2426u, 4}, {0x0F2427u, 4}, {0x0F2428u, 6}, {0x0F242Au, 6}, {0x0F25A0u, 3}, {0x0F25A2u, 4}, {0x0F26B4u, 6}, {0x0F2930u, 6},
    {0x0F2460u, 8}, {0x0F242Cu, 8} };   /* V8: DME-88T0 (S63 / N63TU3) and DME-880 (N63); two units, 0x12 and 0x13 */
/* Diesel engine units proven on a car. Some do not support OBD 01 51 (fuel type) at all, so their identification
 * decides. They answer some MG1 identifiers with other values (B57: 22 4205 -> 80 78, which read as 1.6 bar of
 * boost with the engine off), so a diesel must never fall through to the MG1 path. */
static const unsigned kDieselDme[] = {
    0x0F1FE8u,   /* Bosch DDE of the B57 in a G31 M550d (2018): 01 51 refused (7F 01 12), car-checked 2026-12-13 */
};
static volatile int s_diesel = -1;   /* 1 diesel (or standard OBD only), 0 MG1 path, -1 not decided yet */
static volatile int s_obd_only;      /* 1 = unknown engine unit: not an MG1 of the lists, 01 51 refused (2026-12-23) */
/* Order (2026-12-23, safe default): a proven diesel unit; an MG1 unit of the lists (petrol, as in the original);
 * OBD 01 51 fuel type (diesel -> standard OBD, anything else -> MG1 path, as before); and a unit that answers its
 * identification but refuses 01 51 is NOT sent the MG1 identifiers any more (a diesel reads them as other values):
 * it gets the standard OBD path. A timeout leaves the question open for the next connection. */
void hsfz_note_dme(int fd) {
    static const unsigned char rq[2] = {0x01, 0x51}, pre[2] = {0x41, 0x51};
    unsigned char b[8], r[16]; unsigned i, nrc = 0; int n;
    if (!s_dme_index && hsfz_read_did(fd, 0x12, 0xF150, b, sizeof b) >= 3) s_dme_index = ((unsigned)b[0] << 16) | ((unsigned)b[1] << 8) | b[2];
    for (i = 0; s_diesel != 1 && i < sizeof kDieselDme / sizeof kDieselDme[0]; ++i)
        if (kDieselDme[i] == s_dme_index) s_diesel = 1;
    if (s_diesel < 0 && s_dme_index) {
        for (i = 0; i < sizeof kKnownDme / sizeof kKnownDme[0]; ++i) if (kKnownDme[i] == s_dme_index) s_diesel = 0;
        for (i = 0; i < sizeof kFamilyDme / sizeof kFamilyDme[0]; ++i) if (kFamilyDme[i].index == s_dme_index) s_diesel = 0;
    }
    if (s_diesel < 0) {
        n = hsfz_exchange(fd, 0x12, rq, 2, pre, 2, r, sizeof r, 400, &nrc);
        if (n >= 3) s_diesel = r[2] == 0x04 || r[2] == 0x13 || r[2] == 0x17;   /* diesel, hybrid diesel, bifuel diesel */
        else if (n == -2 && s_dme_index) { s_diesel = 1; s_obd_only = 1; }      /* refused (7F 01 xx) by an unknown unit */
    }
}
int hsfz_engine_obd_only(void) { return s_obd_only; }

int hsfz_engine_diesel(void) { return s_diesel == 1; }
int hsfz_engine_known(void) { return s_diesel >= 0; }

/* Charge pressure from standard OBD. The first source that answers is kept for the rest of the run. */
static unsigned s_charge_pid;
int hsfz_read_charge_hpa(int fd, unsigned ecu) {
    static const unsigned char pids[] = { 0x70, 0x87, 0x0B };
    unsigned char b[12]; unsigned i; int n, hpa;
    for (i = 0; i < sizeof pids; ++i) {
        if (s_charge_pid && pids[i] != s_charge_pid) continue;
        n = hsfz_read_obd(fd, ecu, pids[i], b, sizeof b);
        hpa = -1;
        if (pids[i] == 0x70 && n >= 5 && (b[0] & 2u)) hpa = (int)(((unsigned)b[3] << 8 | b[4]) * 5u / 16u);   /* actual A, 1/32 kPa */
        if (pids[i] == 0x87 && n >= 3 && (b[0] & 1u)) hpa = (int)(((unsigned)b[1] << 8 | b[2]) * 5u / 16u);   /* sensor A, 1/32 kPa */
        if (pids[i] == 0x0B && n >= 1)                hpa = (int)b[0] * 10;                                   /* kPa */
        if (hpa >= 0) { s_charge_pid = pids[i]; return hpa; }
    }
    return -1;
}
/* Manufacturer values of the B57 DDE (F150 0F 1F E8 only: identifiers differ between DDE software versions).
 * Found in read-only drive logs on the user's G31 M550d (941 identifiers on 2026-12-13, 40 torque candidates at
 * about 5 per second on 2026-12-14) against OBD rpm, speed, load, boost, rail, the torque worked out from the car's
 * acceleration and the dyno curve of the car's tune (Stage 2: 905 Nm at 2000-3300 rpm, 822 at 4000, 731 at 4500):
 *   22 48A5 u16 raw * 7500 / 65535 - 2500 Nm  engine torque (since 2026-12-14; lead and scaling from the N57 DDE in
 *                        github.com/FreZZZeR/nbtevo-diag): 940 Nm at 3500 rpm, 889-896 at 3950, 801 at 4400 with the
 *                        pedal at 75-91 %, i.e. about 500 PS - the car's real peak with overboost (user: ~950 Nm /
 *                        500 PS; the dyno curve has no overboost). About -45 Nm on overrun (drag; shown as 0).
 *                        (22 4FBC (raw - 32768) / 16, used 12-13 to 12-14: max 801 Nm / 425 PS, too low.)
 *                        (22 4716 u16 0.25 Nm, used before: a third too low at part load and flat at high rpm,
 *                        1.16 x the dyno at 4500 rpm -> almost 600 PS on the car; not the delivered torque.)
 *   22 4AF4 u16 0.001    lambda: full load 1.09, cruise about 2, idle 2.9, overrun 16.000 (the sensor's upper end).
 *   22 42B9 u16 mbar     oil pressure (gauge): warm 1.5 bar idle / 1.7 bar at 2500 rpm, cold ~2.5 bar, 0 with the
 *                        engine off; matches a BimmerLink log of the same car (2026-12-22: actual 1.44-1.75 bar, target
 *                        1.52 / 1.68 bar). Found in the cold-start log of 2026-12-22.
 *   22 42C8 u16          boost target, raw * 45777 / 500000 = hPa absolute: equal to the actual boost on the plateau of
 *                        a full-load pull (test drive 2026-12-22: 4153 / 4153 hPa at 2840 rpm), leads it on tip-in.
 * One request for all (the unit takes several identifiers at once); singles if that is refused. */
static int s_dde_group_off;
/* Other diesel units (2026-12-23): the values above are used there too once they look right with the engine running
 * (three of three checks: torque -300..1500 Nm, lambda 0.9..30, oil pressure 0.3..8 bar, boost target 700..5000 hPa;
 * three failed checks switch them off for the session). See hsfz_dde_check. */
static int s_dde_state;              /* 1 plausible, -1 not, 0 not decided */
static unsigned s_dde_good, s_dde_bad, s_dde_calls;
int hsfz_dde_proven(void) { return s_dme_index == 0x0F1FE8u; }
int hsfz_dde_known(void) { return hsfz_dde_proven() || s_dde_state == 1; }
int hsfz_dde_state(void) { return hsfz_dde_proven() ? 2 : s_dde_state; }
int hsfz_dde_plausible(int torque_Nm, int lambda_x1000, int oilp_mbar, int boost_tgt_hpa) {
    return torque_Nm >= -300 && torque_Nm <= 1500 && lambda_x1000 >= 900 && lambda_x1000 <= 30000
        && oilp_mbar >= 300 && oilp_mbar <= 8000 && boost_tgt_hpa >= 700 && boost_tgt_hpa <= 5000;
}
void hsfz_dde_check(int fd) {
    static const hsfz_item it[4] = { {0x48A5, 2}, {0x4AF4, 2}, {0x42B9, 2}, {0x42C8, 2} };
    unsigned char v[16], b[8]; unsigned m = 0, refused = 0, k, raw;
    if (!hsfz_engine_diesel() || !s_dme_index || hsfz_dde_known() || s_dde_state < 0) return;
    if ((s_dde_calls++ & 15u) != 0u) return;                       /* about every 16th round: costs nothing in between */
    if (hsfz_read_obd(fd, 0x12, 0x0C, b, 2) < 2 || ((((unsigned)b[0] << 8) | b[1]) >> 2) < 500u) return;   /* engine running */
    m = hsfz_read_group(fd, 0x12, 0, it, 4, v, &refused);
    if (refused) { m = 0; for (k = 0; k < 4u; ++k)
        if (hsfz_read_did(fd, 0x12, it[k].id, b, sizeof b) >= 2) { memcpy(v + 4 * k, b, 2); m |= 1u << k; } }
    if (m == 15u) {
        raw = ((unsigned)v[0] << 8) | v[1];
        if (hsfz_dde_plausible((int)(raw * 7500u / 65535u) - 2500, (int)(((unsigned)v[4] << 8) | v[5]),
                               (int)(((unsigned)v[8] << 8) | v[9]), (int)((((unsigned)v[12] << 8) | v[13]) * 45777u / 500000u))) ++s_dde_good;
        else ++s_dde_bad;
    } else if (refused || m) ++s_dde_bad;                           /* no answer at all: a timeout, ask again later */
    if (s_dde_good >= 3u) s_dde_state = 1;
    else if (s_dde_bad >= 3u) s_dde_state = -1;
}
unsigned hsfz_dde_read(int fd, int *torque_Nm, int *lambda_x1000, int *oilp_mbar, int *boost_tgt_hpa) {
    static const hsfz_item it[4] = { {0x48A5, 2}, {0x4AF4, 2}, {0x42B9, 2}, {0x42C8, 2} };
    unsigned char v[16], b[8]; unsigned m = 0, refused = 0, k;
    if (!hsfz_dde_known()) return 0;
    if (!s_dde_group_off) {
        m = hsfz_read_group(fd, 0x12, 0, it, 4, v, &refused);
        if (refused) { s_dde_group_off = 1; m = 0; }
    }
    if (s_dde_group_off) for (k = 0; k < 4u; ++k)
        if (hsfz_read_did(fd, 0x12, it[k].id, b, sizeof b) >= 2) { memcpy(v + 4 * k, b, 2); m |= 1u << k; }
    if (m & 1u) { int t = (int)((((unsigned)v[0] << 8) | v[1]) * 7500u / 65535u) - 2500; *torque_Nm = t < 0 ? 0 : t; }
    if (m & 2u) *lambda_x1000 = (int)(((unsigned)v[4] << 8) | v[5]);
    if ((m & 4u) && oilp_mbar) *oilp_mbar = (int)(((unsigned)v[8] << 8) | v[9]);
    if ((m & 8u) && boost_tgt_hpa) *boost_tgt_hpa = (int)((((unsigned)v[12] << 8) | v[13]) * 45777u / 500000u);
    return m;
}

/* Gearbox oil temperature of the 8HP in the M550d: EGS 0x18, 22 DA12 u16, raw - 48 degC (cold start 2026-12-22: 9 degC
 * with the coolant at 9 degC, then a steady rise to 60 degC in 30 minutes; lead from FreZZZeR/nbtevo-diag). Deci-degC,
 * or -1000 when not answered. Only on the B57 car (other gearboxes answer D9D0, see trackdeck_data.c). */
/* Gear of the 8HP in the M550d: EGS 0x18, 22 DA2E byte 0 (test drive 2026-12-22, from km/h per 1000 rpm in all
 * gears): 03..09 = 1st..7th, 0x10 = 8th, 00 = standing / N / P. Returns 1..8, 0 = none engaged or standing,
 * -1 = not answered. Only on the B57 car. */
int hsfz_egs_gear(int fd) {
    unsigned char b[8];
    if (!hsfz_dde_known() || hsfz_read_did(fd, 0x18, 0xDA2E, b, sizeof b) < 1) return -1;
    if (b[0] >= 3u && b[0] <= 9u) return (int)b[0] - 2;
    if (b[0] == 0x10u) return 8;
    return b[0] == 0u ? 0 : -1;                    /* any other value: not this gearbox's coding, show nothing */
}

int hsfz_egs_atf_dC(int fd) {
    unsigned char b[8];
    if (!hsfz_dde_known() || hsfz_read_did(fd, 0x18, 0xDA12, b, sizeof b) < 2) return -1000;
    { int t = (int)(((unsigned)b[0] << 8) | b[1]) - 48;
      return (t >= -40 && t <= 160) ? t * 10 : -1000; }   /* outside: not this gearbox's coding */
}
unsigned hsfz_dme_index(void) { return s_dme_index; }
int hsfz_dme_verified(void) {
    unsigned i;
    if (!s_dme_index) return -1;
    for (i = 0; i < sizeof kKnownDme / sizeof kKnownDme[0]; ++i) if (kKnownDme[i] == s_dme_index) return 1;
    for (i = 0; i < sizeof kFamilyDme / sizeof kFamilyDme[0]; ++i) if (kFamilyDme[i].index == s_dme_index) return 2;
    return 0;
}
int hsfz_dme_cylinders(void) {
    unsigned i;
    for (i = 0; i < sizeof kFamilyDme / sizeof kFamilyDme[0]; ++i) if (kFamilyDme[i].index == s_dme_index) return kFamilyDme[i].cyl;
    return 0;
}
