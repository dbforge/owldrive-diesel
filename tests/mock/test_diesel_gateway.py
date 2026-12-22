#!/usr/bin/env python3
"""Mock HSFZ gateway with a diesel engine unit (Bosch DDE, B57) to host-test the diesel path of Sport Owl and
Track Owl (NO CAR). The unit reports diesel fuel on OBD 01 51, answers standard OBD only and refuses every MG1
identifier (service 22), like a DDE that does not know them. Scenarios:
  sport      several PIDs per request answered          -> values decode, grouped reads in use, no MG1 requests
  sport-ref  several PIDs per request refused           -> same values with single requests
  sport-87   neither 01 70 nor 01 0B                    -> boost from 01 87
  sport-0B   neither 01 70 nor 01 87                    -> boost from 01 0B
  track      Track Owl rotation                         -> oil temp from 01 5C, no timing / fuel-trim / MG1 requests
  xdrive     xDrive Owl                                 -> engine torque from 01 62 x 01 63, gear from the gearbox only
  exhaust    Exhaust Owl "open"                         -> refused, the MG1 flap command never reaches the unit
  *-b57      the real B57 DDE of the G31 M550d (car 2026-12-13): identified by F150, no 01 51 / 5C / 62 / 63 / 34 / 23,
             torque and lambda only as its own identifiers 22 48A5 / 4AF4 (drive logs + dyno curve), rail as 01 6D
             (sport-b57, track-b57, tuning-b57, xdrive-b57)

Usage: python3 test_diesel_gateway.py <sport-test> <trackdeck-test> <xdrive-live-test> <exhaust-test> <tuning-test>
Frame = >IH(len,ctrl) + body ; request body = [0xF4, ecu, uds...] ; reply body = [ecu, 0xF4, uds-reply...].
"""
import re, socket, struct, subprocess, sys, threading

SPORT, TRACK, XDRIVE, EXHAUST, TUNING = sys.argv[1:6]

OBD = {
    0x51: bytes([0x04]),                                   # fuel type: diesel
    0x0C: (16000).to_bytes(2, "big"),                      # 4000 rpm
    0x0D: bytes([80]),                                     # 80 km/h
    0x33: bytes([100]),                                    # ambient 1000 hPa
    0x62: bytes([225]),                                    # actual torque 100 % of the reference
    0x63: (760).to_bytes(2, "big"),                        # reference torque 760 Nm
    0x5C: bytes([130]),                                    # oil 90 C
    0x70: bytes([0x03]) + (8320).to_bytes(2, "big") + (8000).to_bytes(2, "big") + bytes(5),   # cmd 260 / act 250 kPa
    0x87: bytes([0x01]) + (8000).to_bytes(2, "big") + bytes(2),                                # 250 kPa
    0x0B: bytes([250]),                                    # 250 kPa
    0x05: bytes([130]),                                    # coolant 90 C
    0x0F: bytes([70]),                                     # intake air 30 C
    0x34: (49152).to_bytes(2, "big") + bytes(2),           # lambda 1.5
    0x23: (18000).to_bytes(2, "big"),                      # rail 1800 bar
    0x04: bytes([128]),                                    # load 50.1 %
    0x11: bytes([51]),                                     # throttle 20.0 %
    0x10: (12345).to_bytes(2, "big"),                      # air 123.45 g/s
    0x6D: bytes([0x02, 0, 0]) + (20000).to_bytes(2, "big") + bytes(6),   # rail actual A 2000 bar (10 kPa steps)
}
F150 = bytes([0x0F, 0x30, 0x01])                           # an identification the apps do not list
B57_F150 = bytes([0x0F, 0x1F, 0xE8])                       # identification of that DDE
DDE2_F150 = bytes([0x0F, 0x22, 0x22])                      # another diesel unit, not listed (2026-12-23 scenarios)
B57_MISSING = (0x51, 0x5C, 0x62, 0x63, 0x0B, 0x87, 0x23, 0x34)   # refused by it (7F 01 12)
B57_DID = {0x48A5: (28836).to_bytes(2, "big"),  # engine torque 800 Nm (raw * 7500 / 65535 - 2500)
           0x4AF4: (1090).to_bytes(2, "big"),             # lambda 1.090 (0.001)
           0x42B9: (1650).to_bytes(2, "big"),             # oil pressure 1.65 bar (mbar)
           0x42C8: (27306).to_bytes(2, "big")}            # boost target 2500 hPa abs (raw * 45777 / 500000)
OTHER = {                                                  # (unit, identifier) -> payload, units other than the engine
    (0x29, 0xDBE1): bytes([1]),                            # DSC: xDrive mode
    (0x19, 0xDB32): (800).to_bytes(2, "big"),              # transfer case: 200 Nm to the front axle
    (0x18, 0xDA2A): (2000).to_bytes(2, "big") * 2,         # gearbox: input 2000 rpm, output 2000 rpm -> 6th gear
    (0x18, 0xDA12): (128).to_bytes(2, "big"),              # gearbox oil 80 degC (raw - 48)
    (0x18, 0xDA2E): bytes([0x06, 0x04]),                   # gear: 4th (03..09 = 1st..7th)
}


def frame(ctrl, body):
    return struct.pack(">IH", len(body), ctrl) + body


def exact(c, n):
    o = b""
    while len(o) < n:
        d = c.recv(n - len(o))
        if not d:
            raise EOFError
        o += d
    return o


def run_once(binary, mode, secs=3):
    obd = dict(OBD)
    if mode in ("sport-87", "sport-0B"):
        del obd[0x70]
    if mode == "sport-87":
        del obd[0x0B]
    if mode == "sport-0B":
        del obd[0x87]
    f150 = F150
    b57 = mode.endswith("-b57")
    dde2 = mode.endswith("-dde2") or mode.endswith("-dde2x")   # unlisted unit refusing 01 51; -dde2: B57 values answer
    if dde2:
        f150 = DDE2_F150
        for pid in B57_MISSING:
            obd.pop(pid, None)
    if b57:                                      # the real G31 M550d DDE (car read 2026-12-13): no 01 51, no oil
        f150 = B57_F150                          # temperature or torque over OBD, boost only through 01 70
        for pid in B57_MISSING:
            obd.pop(pid, None)
    srv = socket.socket(); srv.bind(("127.0.0.1", 0)); srv.listen(1); srv.settimeout(20)
    port = srv.getsockname()[1]
    count = {"group": 0, "mg1": 0, "petrol_pids": 0, "writes": 0, "dde": 0, "refused_obd": 0, "egs_b57": 0, "dde_probe": 0}

    def gw():
        try:
            conn, _ = srv.accept(); conn.settimeout(15)
            conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            with conn:
                while True:
                    h = conn.recv(1)
                    if not h:
                        break
                    length, _ = struct.unpack(">IH", h + exact(conn, 5))
                    req = exact(conn, length)
                    ecu, uds = req[1], req[2:]
                    rep = None
                    if uds[0] == 0x01 and len(uds) > 2:                 # several PIDs in one request
                        count["group"] += 1
                        if mode == "sport-ref":
                            rep = bytes([0x7F, 0x01, 0x12])
                        else:
                            rep = bytes([0x41]) + b"".join(bytes([p]) + obd[p] for p in uds[1:] if p in obd)
                    elif uds[0] == 0x01 and len(uds) == 2:
                        if uds[1] in (0x0E, 0x06, 0x07):
                            count["petrol_pids"] += 1
                        if b57 and uds[1] in B57_MISSING:
                            count["refused_obd"] += 1
                        if uds[1] in obd:
                            rep = bytes([0x41, uds[1]]) + obd[uds[1]]
                    elif uds[0] == 0x22 and len(uds) == 3 and uds[1:3] == b"\xF1\x50":
                        rep = bytes([0x62, 0xF1, 0x50]) + f150
                    elif uds[0] == 0x2F:
                        count["writes"] += 1
                    elif uds[0] == 0x22 and ecu == 0x12 and not b57 and len(uds) >= 3 and len(uds) % 2 == 1 and all(
                            (uds[i] << 8 | uds[i + 1]) in B57_DID for i in range(1, len(uds), 2)):
                        count["dde_probe"] += 1          # B57 values asked of another diesel unit (plausibility check)
                        if mode.endswith("-dde2"):
                            rep = bytes([0x62]) + b"".join(uds[i:i + 2] + B57_DID[uds[i] << 8 | uds[i + 1]]
                                                          for i in range(1, len(uds), 2))
                    elif uds[0] == 0x22 and ecu == 0x12 and b57 and len(uds) >= 3 and len(uds) % 2 == 1 and all(
                            (uds[i] << 8 | uds[i + 1]) in B57_DID for i in range(1, len(uds), 2)):
                        count["dde"] += 1                # its own values, one or several per request
                        rep = bytes([0x62]) + b"".join(uds[i:i + 2] + B57_DID[uds[i] << 8 | uds[i + 1]]
                                                      for i in range(1, len(uds), 2))
                    elif uds[0] == 0x22 and ecu == 0x12:
                        count["mg1"] += 1
                        if b57 and uds[1:3] == b"\x42\x05":
                            rep = bytes([0x62, 0x42, 0x05, 0x80, 0x78])   # what that DDE really answers
                    elif uds[0] == 0x22 and len(uds) == 3 and (ecu, (uds[1] << 8) | uds[2]) in OTHER:
                        if ecu == 0x18 and uds[1:3] in (b"\xDA\x12", b"\xDA\x2E"):
                            count["egs_b57"] += 1          # gearbox values found on the B57 car only
                        rep = bytes([0x62, uds[1], uds[2]]) + OTHER[(ecu, (uds[1] << 8) | uds[2])]
                    if rep is None:
                        rep = bytes([0x7F, uds[0], 0x31])
                    conn.sendall(frame(2, req))
                    conn.sendall(frame(1, bytes([ecu, 0xF4]) + rep))
        except Exception:
            pass

    threading.Thread(target=gw, daemon=True).start()
    r = subprocess.run([binary, "--host", "127.0.0.1", "--port", str(port), "--secs", str(secs), "--mode", "open"],
                       capture_output=True, text=True, encoding="latin-1", timeout=secs + 16)   # head-unit texts are Latin-1
    line = (r.stdout or "").strip().splitlines()[0] if (r.stdout or "").strip() else ""
    srv.close()
    print(mode, "frame:", line, "| requests:", count)
    if r.stderr.strip():
        print("stderr:", r.stderr.strip())
    kv = {k: int(v) for k, v in re.findall(r"(\w+)=(-?\d+)", line)}
    kv.update({"_" + k: v for k, v in count.items()})
    return kv


def sport_ok(kv):
    return (kv.get("connected") == 1 and kv.get("rpm") == 4000 and kv.get("torque_Nm") == 760
            and kv.get("hp") == 426 and kv.get("oilt_C") == 90 and kv.get("boost_cpsi") == 2175
            and kv.get("boost_peak") == 2175 and kv.get("torque_peak") == 760 and kv.get("speed_kph") == 80)


def main():
    a = run_once(SPORT, "sport")
    b = run_once(SPORT, "sport-ref")
    c = run_once(SPORT, "sport-87")
    d = run_once(SPORT, "sport-0B")
    k = run_once(SPORT, "sport-b57")
    t = run_once(TRACK, "track", secs=6)
    tb = run_once(TRACK, "track-b57", secs=6)
    u = run_once(TUNING, "tuning-b57", secs=4)
    x = run_once(XDRIVE, "xdrive")
    xb = run_once(XDRIVE, "xdrive-b57")
    e = run_once(EXHAUST, "exhaust")
    s2 = run_once(SPORT, "sport-dde2", secs=6)
    s2x = run_once(SPORT, "sport-dde2x", secs=6)
    u2 = run_once(TUNING, "tuning-dde2", secs=6)
    sport_bits = 0b0111111                                  # everything except the lateral g (MG1 only)
    track_bits = sum(1 << i for i in (0, 1, 2, 4, 6, 8, 9, 10, 11, 12, 15))   # boost afr cool iat rail rpm speed load tps maf oilt
    checks = [
        ("unlisted unit refusing 01 51: never the MG1 identifiers (standard OBD only)",
            all(r["_mg1"] == 0 for r in (s2, s2x, u2)) and s2x.get("rpm") == 4000 and s2x.get("connected") == 1),
        ("unlisted diesel unit: B57 values checked plausible, then used (torque, gear)",
            s2.get("torque_Nm") == 800 and s2.get("gear") == 4 and s2["_dde_probe"] >= 4),   # 3 checks, then the reads
        ("unlisted diesel unit: values refused -> checks stop, no extras",
            s2x["_dde_probe"] <= 15 and s2x["_dde"] == 0 and s2x["_egs_b57"] == 0 and not (s2x.get("valid", 0) >> 7) & 1),
        ("unlisted diesel unit in Motordiagnose: oil pressure and boost target after the check",
            u2.get("oilp_act_cbar") == 165 and u2.get("boost_tgt_hpa") == 2499),
        ("other engines: no B57-only reads (DDE 48A5/4AF4/42B9/42C8 count as MG1 above; EGS DA12/DA2E)",
            all(r["_egs_b57"] == 0 and r["_dde"] == 0 for r in (a, b, c, d, t, x))),
        ("sport: values decode", sport_ok(a)),
        ("sport: valid bits (no lateral g)", a.get("valid") == sport_bits),
        ("sport: several PIDs per request in use", a.get("grouped") == 1 and a["_group"] >= 5),
        ("sport: no MG1 identifiers asked", a["_mg1"] == 0),
        ("sport refused: values decode with single requests", sport_ok(b) and b.get("grouped") == 0 and b["_group"] == 1),
        ("sport without 01 70: boost from 01 87", sport_ok(c)),
        ("sport with 01 0B only: boost from 01 0B", sport_ok(d)),
        ("sport B57 (no 01 51): diesel by identification, rpm + boost", k.get("connected") == 1
            and k.get("rpm") == 4000 and k.get("boost_cpsi") == 2175 and k.get("speed_kph") == 80),
        ("sport B57: no MG1 identifiers asked", k["_mg1"] == 0),
        ("sport B57: torque from 22 48A5, power from it", k.get("torque_Nm") == 800 and k.get("hp") == 449
            and (k.get("valid", 0) >> 2) & 1 == 1 and k["_dde"] > 0),
        ("track B57: lambda from 22 4AF4, rail from 01 6D", tb.get("connected") == 1 and tb.get("afr_x100") == 1602
            and tb.get("rail_cbar") == 200000 and tb.get("rpm") == 4000 and tb.get("boost_cpsi") == 2175
            and tb.get("cool_dC") == 900 and tb.get("iat_dC") == 300 and (tb.get("valid", 0) & 0b1010111) == 0b1010111),
        ("track B57: refused PIDs and MG1 identifiers not asked", tb["_refused_obd"] == 0 and tb["_mg1"] == 0),
        ("tuning B57: values from OBD and the DDE", u.get("connected") == 1 and u.get("rpm") == 4000
            and u.get("boost_act_hpa") == 2500 and u.get("iat_dC") == 300 and u.get("cool_act_dC") == 900
            and u.get("baro_hpa") == 1000 and u.get("torque_act_dNm") == 8000 and u.get("hp_act") == 449
            and u.get("afr_act_x100") == 1602 and u.get("rail_act_dbar") == 20000),
        ("tuning B57: fresh slots (OBD block, boost, torque, lambda, rail), none of MG1", all(
            (u.get("valid", 0) >> b) & 1 for b in (24, 3, 10, 7, 5)) and not any(
            (u.get("valid", 0) >> b) & 1 for b in (0, 1, 20))),
        ("tuning B57: no MG1 identifiers asked; oil pressure 1.65 bar from 22 42B9", u["_mg1"] == 0
            and u.get("oilp_act_cbar") == 165),
        ("tuning B57: boost target from 22 42C8", u.get("boost_tgt_hpa") == 2499 and (u.get("valid", 0) >> 2) & 1 == 1),
        ("sport B57: gear 4 from EGS 22 DA2E", k.get("gear") == 4 and (k.get("valid", 0) >> 7) & 1 == 1),
        ("track B57: oil pressure 22 42B9, gearbox oil EGS 22 DA12", tb.get("oilp_cbar") == 165
            and tb.get("trans_dC") == 800),
        ("track: values decode", t.get("connected") == 1 and t.get("boost_cpsi") == 2175 and t.get("oilt_dC") == 900
            and t.get("rail_cbar") == 180000 and t.get("cool_dC") == 900 and t.get("iat_dC") == 300
            and t.get("rpm") == 4000 and t.get("afr_x100") == 2205),
        ("track: valid bits", (t.get("valid", 0) & track_bits) == track_bits),
        ("track: no timing / fuel-trim requests", t["_petrol_pids"] == 0),
        ("track: no MG1 identifiers asked", t["_mg1"] == 0),
        ("xdrive: engine torque from OBD", x.get("eng") == 760 and (x.get("valid", 0) >> 5) & 1 == 1),
        ("xdrive: gear from the gearbox", x.get("gear") == 6 and x.get("front_nm") == 200),
        ("xdrive: no MG1 identifiers asked", x["_mg1"] == 0),
        ("xdrive B57: engine torque from 22 48A5", xb.get("eng") == 800 and (xb.get("valid", 0) >> 5) & 1 == 1
            and xb["_mg1"] == 0 and xb["_refused_obd"] == 0),
        ("exhaust: refused, nothing sent", e.get("rc") == -1 and e["_writes"] == 0),
    ]
    fails = [n for n, ok in checks if not ok]
    print()
    for n, ok in checks:
        print(("  OK   " if ok else "  FAIL ") + n)
    print("\n" + ("ALL CHECKS PASSED" if not fails else f"{len(fails)} CHECK(S) FAILED"))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
