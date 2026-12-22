#ifndef HSFZ_CORE_H
#define HSFZ_CORE_H
#include <signal.h>   /* sig_atomic_t */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Shared in-process HSFZ/UDS transport core for the NBT Evo apps — extracted verbatim from the proven
 * headlight_hsfz.c (byte-identical logic, host-tested + ABI-verified in 4 shipped apps). Every app layers
 * its own decode on top. Integer-only, constant divisors ⇒ soft-FP-free, no runtime-division libcalls.
 * READ/one-shot UDS only; no writes here. Build freestanding (-nostdlibinc) against build/arm/shim like
 * the other units. Symbols are hidden (plugin only exports pluginAppInfo). */

void     hsfz_set_cancel(volatile sig_atomic_t *flag);  /* caller cancel flag; NULL => run forever */
int      hsfz_run_ok(void);                              /* 1 while not cancelled (use to gate poll loops) */
int      hsfz_link_dead(uint64_t now, uint64_t last_ok, unsigned dead_ms);   /* 1 = reconnect (see hsfz_core.c) */
uint64_t hsfz_mono_ms(void);                             /* CLOCK_MONOTONIC ms (32-bit /const, no 64-bit libcall) */

/* Non-blocking TCP + HSFZ; returns fd or <0. If host is the literal string "auto", first run HSFZ
 * gateway auto-discovery (only on the standard vehicle port 6801) and, failing that, fall back to
 * hsfz_fallback_gw() (169.254.110.80, the gateway observed at the car) — mirroring BMW's own
 * E-Sys/ISTA identification. A dotted-quad host connects directly (no discovery). This removes the
 * hardcoded-IP fragility: link-local gateway addresses vary per car, so "auto" lets each app find the
 * gateway itself. The connect waits up to ~5s for the link-local TCP to establish (it can take >1s). */
int hsfz_connect(const char *host, unsigned port);
/* Same, but the cable port first: for requests the cable-free link does not carry (writes to units other than the engine). */
int hsfz_connect_cable(const char *host, unsigned port);

/* Cable-free fallback (the project notes). When direct HSFZ cannot connect on the vehicle port, hsfz_connect()
 * falls back to the `diagbridge` worker: a separate process that tunnels UDS through the head unit's own
 * diagnostic route and serves it as HSFZ on loopback, launched on demand from beside the plugin. The fd it
 * returns is used exactly like an HSFZ fd. hsfz_on_tunnel(fd) tells the two apart (for status text).
 * hsfz_bridge_cfg() is for host tests and special cases: enabled=0 disables the fallback, port!=0 overrides
 * the loopback port, path!=NULL pins the launcher path. Apps do not need to call it. */
int  hsfz_on_tunnel(int fd);
/* Open the cable-free link in the background once per iDrive start (call from every app's onInit; it sends nothing). */
void hsfz_bridge_prewarm(void);
void hsfz_bridge_cfg(int enabled, unsigned port, const char *path);

/* The discovery fallback gateway address (dotted-quad). Exposed so host tests pin the value. */
const char *hsfz_fallback_gw(void);

/* Wait for an in-progress non-blocking connect() on fd to finish, or until `deadline` (hsfz_mono_ms
 * clock, ms). Returns 1 iff the socket actually connected. It probes SO_ERROR + getpeername() each
 * cycle and returns success as soon as the peer is reachable, even if POLLOUT was never reported or
 * the deadline already lapsed — so a connection that is genuinely up is never discarded on the clock
 * (the 2026-11-27 at-car failure; also a known QNX quirk). Exposed for host tests. */
int hsfz_wait_connected(int fd, uint64_t deadline);

/* HSFZ vehicle-identification gateway discovery: UDP broadcast {0,0,0,0,0,0x11} to 169.254.255.255:6811,
 * accept the single reply tagged "DIAGADR10" (the diagnostic gateway; head units answer DIAGADR62/63).
 * Fills host[16] with the gateway's dotted-quad and returns 1, or 0 if none / ambiguous / cancelled.
 * READ-ONLY (identification query only — exactly what E-Sys/ISTA and the inotbarnacle apps send). */
int hsfz_discover(char host[16]);

/* Testable predicate (no I/O): 1 iff a UDP identification reply of `count` bytes from `sender_be`
 * (sender IPv4 in NETWORK byte order) is a single diagnostic-gateway announcement. Exposed for host tests. */
int hsfz_gw_match(const unsigned char *reply, int count, uint32_t sender_be);

/* One UDS exchange: send `uds`, match the reply whose UDS body (after [ecu,0xF4]) begins with `prefix`,
 * copy that body into `reply`, return its length. Handles the gateway keep-alive (ctrl 0x12) and 0x78
 * "response pending". Returns -2 on a negative response (NRC in *negative), -1 on error/timeout. */
int hsfz_exchange(int fd, unsigned ecu, const unsigned char *uds, unsigned uds_size,
                  const unsigned char *prefix, unsigned prefix_size,
                  unsigned char *reply, unsigned reply_size, unsigned timeout_ms, unsigned *negative);

int hsfz_read_did(int fd, unsigned ecu, unsigned did, unsigned char *out, unsigned cap);  /* 22 hi lo -> payload, or -1 */
/* Engine-unit identification (22 F150 to 0x12, 3 bytes). hsfz_note_dme() reads it once on a fresh connection;
 * hsfz_dme_index() = the value (0 = not read / no answer); hsfz_dme_verified() = 1 known, 0 answered but not in the
 * list the apps were developed against, -1 unknown. */
void hsfz_note_dme(int fd);
unsigned hsfz_dme_index(void);
int hsfz_dme_verified(void);
/* 1 = proven on a car, 2 = unit type checked in BMW's files only, 0 = unknown, -1 = not read yet (same function as above). */
int hsfz_dme_cylinders(void);      /* 3 / 4 / 6 / 8 from the identification, 0 = unknown */
int hsfz_read_obd(int fd, unsigned ecu, unsigned pid, unsigned char *out, unsigned cap);  /* 01 pid  -> payload, or -1 */
/* 1 = the engine unit reports diesel fuel (OBD 01 51, read by hsfz_note_dme), 0 = petrol or not answered. The diesel
 * units (Bosch DDE, B47 / B57) do not know the MG1 identifiers, so the apps read them through standard OBD instead. */
int hsfz_engine_diesel(void);
int hsfz_engine_known(void);     /* 1 once hsfz_engine_diesel() has decided (identification or 01 51 answered) */
/* Charge pressure, absolute hPa, from standard OBD: 01 70 boost sensor A, else 01 87 intake manifold sensor A
 * (both 1/32 kPa), else 01 0B (1 kPa, ends at 255 kPa). -1 = none of them answered. */
int hsfz_read_charge_hpa(int fd, unsigned ecu);
/* B57 DDE manufacturer values (only on the DDE identified as 0F 1F E8; 0 elsewhere). Bit 0: *torque_Nm (engine torque,
 * Nm), bit 1: *lambda_x1000 (lambda x 1000, 16000 = overrun / no combustion). Read-only (service 22). */
unsigned hsfz_dde_read(int fd, int *torque_Nm, int *lambda_x1000, int *oilp_mbar, int *boost_tgt_hpa);   /* bits 1 torque, 2 lambda, 4 oil pressure, 8 boost target (hPa abs) */
int hsfz_egs_gear(int fd);         /* B57 car: gear 1..8, 0 = standing / N / P, -1 = none (EGS 22 DA2E) */
int hsfz_egs_atf_dC(int fd);       /* B57 car: gearbox oil temperature (EGS 22 DA12), deci-degC, -1000 = none */
int hsfz_dde_known(void);   /* 1 = the B57 DDE 0F 1F E8, or another diesel unit whose values checked plausible */
int hsfz_dde_proven(void);  /* 1 = the B57 DDE 0F 1F E8 itself (car-checked) */
int hsfz_dde_state(void);   /* 2 proven, 1 checked plausible, 0 not decided yet, -1 values implausible (OBD only) */
/* Plausibility check of the B57 values on another diesel unit: call once per poll round on a diesel (cheap: acts
 * about every 16th call, only with the engine running). hsfz_dde_plausible is the test itself (host-tested). */
void hsfz_dde_check(int fd);
int hsfz_dde_plausible(int torque_Nm, int lambda_x1000, int oilp_mbar, int boost_tgt_hpa);
int hsfz_engine_obd_only(void);    /* 1 = unknown engine unit (no MG1 of the lists, 01 51 refused): standard OBD only */

/* Several values in ONE request: service 22 with up to 7 identifiers, or (obd != 0) service 01 with up to 6 PIDs.
 * The first item must be one the unit knows (its identifier is the reply prefix). The reply is walked value by value;
 * out gets 4 bytes per item (item i at out + 4*i, len bytes used). Returns the bit mask of the items that came back
 * (0 = nothing). *refused is set to 1 when the unit gave a definite refusal (a negative answer other than 'busy'):
 * the caller then stays with single requests. Unknown on the development car until the probe page says otherwise,
 * so every caller keeps its single-request path and starts with it. */
typedef struct { unsigned short id; unsigned char len; } hsfz_item;
unsigned hsfz_read_group(int fd, unsigned ecu, int obd, const hsfz_item *it, unsigned n, unsigned char *out, unsigned *refused);

/* bounded printf-append into out[cap] at *pos (NUL-safe; no-op once full) */
void hsfz_emit(char *out, unsigned cap, unsigned *pos, const char *fmt, ...);

#ifdef __cplusplus
}
#endif
#endif
