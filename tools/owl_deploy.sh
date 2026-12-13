#!/bin/bash
# Build OwlDrive yourself and install it on the head unit over SSH (ENET cable, SSH enabled on the head unit).
#
#   bash tools/owl_deploy.sh setup        # once: Python environment for the SSH installer (paramiko)
#   bash tools/owl_deploy.sh fetch-libs   # read BMW's framework libraries from the head unit (read-only)
#   bash tools/owl_deploy.sh build        # compile every app for the head unit (Docker, qnx65-armv7-toolchain:4.9)
#   bash tools/owl_deploy.sh package      # put each app folder together under build/package
#   bash tools/owl_deploy.sh check        # connect, run the safety checks, show what would change; writes nothing
#   bash tools/owl_deploy.sh install      # install the diesel set below, then restart iDrive
#   bash tools/owl_deploy.sh all          # fetch-libs + build + package + install
#
# Options after check / install / all are passed to installer/car_install.py, e.g. --apps SportOwl,TrackOwl
# --head 169.254.199.99 --park-others --dry-run. Uninstall: python installer/car_install.py --remove SportOwl.
# Motordiagnose (TuningOwl) is built too but installed only on request (install --apps TuningOwl), for its one-time
# engine unit probe page.
set -eu
A="$(cd "$(dirname "$0")/.." && pwd)"
VENV="$A/installer/.venv"; PY="$VENV/bin/python"
PKG="$A/build/package"
ID6="${ID6:-$A/work/ID6_apps_prerelease}"
IMAGE="${QNX_IMAGE:-qnx65-armv7-toolchain:4.9}"
# Diesel (B47 / B57), menu pages only. Left out: the full-screen versions, Engine Owl (reads MG1 identifiers only) and
# Exhaust Owl (refuses on a diesel); their sources stay in the repository.
DIESEL_APPS="SportOwl TrackOwl XDriveOwl HealthOwl LaunchOwl"
BUILD_APPS="$DIESEL_APPS TuningOwl"

need_venv() { [ -x "$PY" ] || { echo "Run first: bash tools/owl_deploy.sh setup" >&2; exit 1; }; }
has_apps() { for a in "$@"; do [ "$a" = --apps ] || [ "${a#--apps=}" != "$a" ] && return 0; done; return 1; }

setup() {
  python3 -m venv "$VENV"
  "$PY" -m pip -q install "paramiko==2.8.1" "cryptography==41.0.2" six   # the versions that worked on the car
  echo "setup done"
}

fetch_libs() { need_venv; "$PY" "$A/installer/fetch_hu_libs.py" "$@"; }

build() {
  docker image inspect "$IMAGE" >/dev/null 2>&1 || {
    echo "Docker image $IMAGE missing. Build it once:" >&2
    echo "  git clone https://github.com/luka-dev/qnx65-armv7-toolchain && cd qnx65-armv7-toolchain && ./host-scripts/qnx-run.sh build 4.9" >&2
    exit 1; }
  [ -d "$ID6/source/native" ] || git clone --depth 1 https://github.com/inotbarnacle/ID6_apps_prerelease "$ID6"
  ID6="$ID6" bash "$A/tools/build_docker.sh" $BUILD_APPS
}

package() {
  local allow_stub=0 fw="$A/work/hu_libs/libAppFramework.A.so" n=0 app so dst
  [ "${1:-}" = --allow-stub ] && allow_stub=1
  if [ ! -f "$fw" ] && [ $allow_stub = 0 ]; then
    echo "No framework libraries in work/hu_libs: run fetch-libs and build first (or package --allow-stub)." >&2; exit 1; fi
  rm -rf "$PKG"; mkdir -p "$PKG"
  for app in $BUILD_APPS; do
    so="$A/build/docker/lib$app.so"
    [ -f "$so" ] || { echo "  skip $app (not built)"; continue; }
    if [ -f "$fw" ] && [ "$so" -ot "$fw" ]; then
      echo "lib$app.so is older than work/hu_libs: run build again after fetch-libs." >&2; exit 1; fi
    dst="$PKG/$app"; mkdir -p "$dst"
    cp "$A/installer/apps/$app/diagbridge" "$A/installer/apps/$app/gateway-ip.txt" "$dst/"   # bridge: unchanged source
    cp "$A/apps/$app/"* "$dst/"                                                               # layout, manifest, images
    cp "$so" "$dst/"
    n=$((n + 1))
  done
  echo "packaged $n apps in build/package"
}

install_apps() {
  need_venv
  [ -d "$PKG" ] || { echo "Run package first." >&2; exit 1; }
  if has_apps "$@"; then "$PY" "$A/installer/car_install.py" --source "$PKG" "$@"
  else "$PY" "$A/installer/car_install.py" --source "$PKG" --apps "$(echo $DIESEL_APPS | tr ' ' ,)" "$@"; fi
}

cmd="${1:-}"; [ $# -gt 0 ] && shift
case "$cmd" in
  setup)      setup ;;
  fetch-libs) fetch_libs "$@" ;;
  build)      build ;;
  package)    package "$@" ;;
  check)      install_apps --dry-run "$@" ;;
  install)    install_apps "$@" ;;
  all)        fetch_libs "$@"; build; package; install_apps "$@" ;;
  *) sed -n '2,17p' "$0"; exit 1 ;;
esac
