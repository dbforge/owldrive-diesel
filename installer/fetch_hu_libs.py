#!/usr/bin/env python3
"""fetch_hu_libs.py - copy the head unit's private libraries to work/hu_libs for tools/build_docker.sh.

The plugins link against BMW's libAppFramework.A.so and libCoreFramework.A.so, the full-screen renderer against
libscreen.so.1. They cannot be shipped here, so this reads them from your own head unit over the same one-login SSH
connection as car_install.py. Read-only: nothing on the head unit is changed.

  python3 installer/fetch_hu_libs.py [--head 169.254.199.99] [--password ...] [--bind auto]
"""
import argparse
import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import car_install as ci   # noqa: E402

OUT = os.path.join(HERE, "..", "work", "hu_libs")
# libscreen.so.1 lives on the HMI node (hu-omap), where fsrender runs; tried in this order
SCREEN = ("on -f hu-omap cat /lib/libscreen.so.1", "on -f hu-omap cat /usr/lib/libscreen.so.1",
          "cat /net/hu-omap/lib/libscreen.so.1", "cat /net/hu-omap/usr/lib/libscreen.so.1",
          "cat /net/hu-omap/fs/sda0/lib/libscreen.so.1", "cat /lib/libscreen.so.1", "cat /usr/lib/libscreen.so.1")


def save(name, data):
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(data)
    print("  %-22s %8d bytes  sha256 %s" % (name, len(data), hashlib.sha256(data).hexdigest()[:16]))


def main():
    ap = argparse.ArgumentParser(description="Copy the head unit's framework libraries for the build (read-only).")
    ap.add_argument("--head", default=ci.DEF["head"])
    ap.add_argument("--password", default=ci.DEF["password"])
    ap.add_argument("--bind", default="auto")
    ap.add_argument("--plugins", default=ci.DEF["plugins"])
    ap.add_argument("--fw-dir", default=ci.DEF["fw_dir"])
    args, _ = ap.parse_known_args()   # owl_deploy.sh all passes the installer's options here too
    os.makedirs(OUT, exist_ok=True)

    print("Connecting (one login)...")
    car = ci.connect(args)
    try:
        pair = []
        for name in ci.FW_NAMES:
            data = b""
            for d in (args.fw_dir, args.fw_dir.replace("/opt/hmi/ID5/lib", "/repository/istep/opt/hmi/ID5/lib")):
                rc, data, _ = car.run("cat %s/%s" % (d, name), timeout=60)
                if rc == 0 and data[:4] == b"\x7fELF":
                    break
                data = b""
            if not data:
                ci.die("could not read %s from %s" % (name, args.fw_dir))
            save(name, data)
            pair.append(hashlib.sha256(data).hexdigest())
        known = sorted(k for k, v in ci.load_profiles().items() if v == tuple(pair))
        print("  framework version: %s" % (", ".join(known) if known else "NOT in the list of known NBT Evo firmware"))

        for cmd in SCREEN:
            rc, data, _ = car.run(cmd + " 2>/dev/null", timeout=60)
            if rc == 0 and data[:4] == b"\x7fELF":
                save("libscreen.so.1", data)
                break
        else:
            print("  libscreen.so.1 not found: fsrender is linked against a stub (fine: the car loads its own at run time)")
    finally:
        car.close()
    print("Done. Nothing on the head unit was changed. Now: bash tools/owl_deploy.sh build")


if __name__ == "__main__":
    main()
