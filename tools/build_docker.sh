#!/bin/bash
# ARM/QNX 6.5 build of the plugins with the open qnx65-armv7-toolchain Docker image (GCC 4.9, no QNX SDP licence):
#   https://github.com/luka-dev/qnx65-armv7-toolchain   ->   ./host-scripts/qnx-run.sh build 4.9
# Same compiler options as tools/build.sh. Headers: ID6 Apps (source/native/src/common + source/native/sdk).
# Framework libraries: work/hu_libs/libAppFramework.A.so + libCoreFramework.A.so copied from the head unit; without
# them the build links against soname-only stubs (the head unit provides the real libraries at run time).
# The same holds for libscreen.so.1 of the full-screen renderer `fsrender` (work/hu_libs/libscreen.so.1).
#
#   usage:  ID6=/path/to/ID6_apps_prerelease bash tools/build_docker.sh [App ...|fsrender]   (default: every app below)
#   output: build/docker/lib<App>.so, build/docker/fsrender
set -u
APPS_ALL="SportOwl SportOwlFS TrackOwl TrackOwlFS XDriveOwl XDriveOwlFS ExhaustOwl LaunchOwl HealthOwl HealthOwlFS TuningOwl TuningOwlFS EngineOwlFS fsrender"
T=arm-unknown-nto-qnx6.5.0eabi

if [ ! -f /.dockerenv ]; then                                    # on the host: run this script inside the image
  A="$(cd "$(dirname "$0")/.." && pwd)"
  : "${ID6:?set ID6 to a clone of https://github.com/inotbarnacle/ID6_apps_prerelease}"
  mkdir -p "$A/build/docker" "$A/work/hu_libs"
  exec docker run --rm --platform linux/amd64 -v "$A":/owl -v "$ID6":/id6:ro \
    "${QNX_IMAGE:-qnx65-armv7-toolchain:4.9}" bash /owl/tools/build_docker.sh "$@"
fi

CF="-O2 -fPIC -fvisibility=hidden -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp"
CXXF="-fno-exceptions -fvisibility-inlines-hidden -std=gnu++98"
SRC=/owl/src; FW=/owl/work/hu_libs; OUT=/owl/build/docker; TMP=/tmp/owl
mkdir -p "$OUT" "$TMP/stub"
LIBGCC=$($T-gcc -march=armv7-a -mfloat-abi=softfp -print-libgcc-file-name)   # static: __aeabi_idiv stays inside the .so

fwlib() {
  if [ -f "$FW/$1" ]; then echo "$FW/$1"; return; fi
  [ -f "$TMP/stub/$1" ] || { echo "void owl_stub(void){}" > "$TMP/stub/s.c"
                             $T-gcc -shared -nostdlib -Wl,-soname,"$1" "$TMP/stub/s.c" -o "$TMP/stub/$1"; }
  echo "$TMP/stub/$1"
}

# The V2 full-screen renderer: a standalone executable that owns a QNX Screen window (sources in src/fullscreen).
# An executable must resolve every symbol at link time, so the libscreen.so.1 stub exports the screen_* functions
# the renderer calls (empty bodies; the head unit's real library is used at run time).
build_fsrender() {
  local fs="$SRC/fullscreen" o="$TMP/fsrender" lib f objs=""; mkdir -p "$o"
  for f in fs_render_main fs_screens fs_draw fs_font_data fs_img_xdrive fs_layer_manager; do
    $T-gcc -D_QNX_SOURCE -O2 -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -std=gnu99 -I"$fs" -I"$SRC" \
      -c "$fs/$f.c" -o "$o/$f.o" 2>"$o/cc.log" || { cat "$o/cc.log"; echo "[fsrender] CC $f FAILED"; return 1; }
    objs="$objs $o/$f.o"
  done
  if [ -f "$FW/libscreen.so.1" ]; then lib="$FW/libscreen.so.1"
  else
    lib="$TMP/stub/libscreen.so.1"
    $T-nm -u $objs | awk '$2 ~ /^screen_/ {print "void " $2 "(void){}"}' | sort -u > "$o/screen_stub.c"
    $T-gcc -shared -nostdlib -Wl,-soname,libscreen.so.1 "$o/screen_stub.c" -o "$lib" || return 1
  fi
  $T-gcc -march=armv7-a -mfloat-abi=softfp $objs "$lib" -lsocket -Wl,--allow-shlib-undefined "$LIBGCC" \
    -o "$OUT/fsrender" 2>"$o/cc.log" || { cat "$o/cc.log"; echo "[fsrender] BUILD FAILED"; return 1; }
  printf "[%-12s] OK %7s B  needed=%s\n" fsrender "$(stat -c %s "$OUT/fsrender")" \
    "$($T-readelf -d "$OUT/fsrender" | awk '/NEEDED/{print $NF}' | tr -d '[]' | tr '\n' ' ')"
}

app_sources() {
  case "$1" in
    SportOwl|SportOwlFS)   CS="hsfz_core.c sport_data.c";;
    TrackOwl)              CS="hsfz_core.c trackdeck_data.c trackdial_render.c trackdial_tables.c gauge_prefs.c track_tape.c";;
    TrackOwlFS)            CS="hsfz_core.c trackdeck_data.c trackdial_render.c trackdial_tables.c gauge_prefs.c";;
    XDriveOwl|XDriveOwlFS) CS="hsfz_core.c xdrive_g30.c xdrive_live.c";;
    ExhaustOwl)            CS="hsfz_core.c exhaust_flap.c";;
    LaunchOwl)             CS="hsfz_core.c launch_data.c launch_timer.c";;
    HealthOwl|HealthOwlFS) CS="hsfz_core.c health_data.c";;
    TuningOwl|TuningOwlFS) CS="hsfz_core.c tuning_data.c gauge_prefs.c";;
    EngineOwlFS)           CS="hsfz_core.c engine_data.c engine_dial_render.c engine_dial_tables.c gauge_prefs.c";;
    *) echo "unknown app: $1" >&2; return 1;;
  esac
}

rc=0
for app in ${@:-$APPS_ALL}; do
  if [ "$app" = fsrender ]; then build_fsrender || rc=1; continue; fi
  app_sources "$app" || { rc=1; continue; }
  o="$TMP/$app"; mkdir -p "$o"; objs=""
  for c in $CS; do   # launch_timer.h uses size_t without including stddef.h (qcc 4.4.2 brought it in)
    $T-gcc $CF -std=gnu99 -include stddef.h -I$SRC -c "$SRC/$c" -o "$o/${c%.c}.o" 2>"$o/cc.log" \
      || { cat "$o/cc.log"; echo "[$app] CC $c FAILED"; rc=1; continue 2; }
    objs="$objs $o/${c%.c}.o"
  done
  $T-g++ $CF $CXXF -I$SRC -I$SRC/fullscreen -I/id6/source/native/src/common -I/id6/source/native/sdk \
    -c "$SRC/lib$app.cpp" -o "$o/lib$app.o" || { echo "[$app] CXX FAILED"; rc=1; continue; }
  $T-g++ $CF -shared -Wl,--exclude-libs,ALL -Wl,--allow-shlib-undefined -Wl,-soname,lib$app.so -o "$OUT/lib$app.so" \
    "$o/lib$app.o" $objs "$(fwlib libAppFramework.A.so)" "$(fwlib libCoreFramework.A.so)" \
    -lm -lsocket -Wl,--no-as-needed -lc "$LIBGCC" || { echo "[$app] LINK FAILED"; rc=1; continue; }
  ae=$($T-readelf -W -D -s "$OUT/lib$app.so" | awk '$8=="UND" && $9 ~ /__aeabi/' | wc -l)
  printf "[%-12s] OK %7s B  undefined __aeabi=%s\n" "$app" "$(stat -c %s "$OUT/lib$app.so")" "$ae"
done
[ -f "$FW/libAppFramework.A.so" ] || echo "note: linked against soname-only framework stubs (no work/hu_libs)"
exit $rc
