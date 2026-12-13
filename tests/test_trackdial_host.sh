#!/bin/bash
A="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$A/tests/out"; mkdir -p "$OUT"
LOG="$A/tests/out/_trackdial_host.txt"
{
  echo "=== compile (gcc) ==="
  gcc -O2 -std=gnu11 -Wall -I "$A/src" \
    "$A/src/trackdial_render.c" "$A/src/trackdial_tables.c" "$A/src/trackdial_test_main.c" \
    -o "$OUT/trackdial-test"
  echo "gcc rc=$?"
  if [ -x "$OUT/trackdial-test" ]; then echo "=== run ==="; "$OUT/trackdial-test"; echo "test rc=$?"; fi
  echo "=== compile gauge_prefs test (gcc) ==="
  gcc -O2 -std=gnu11 -Wall -I "$A/src" \
    "$A/src/gauge_prefs.c" "$A/src/gauge_prefs_test_main.c" \
    -o "$OUT/gauge-prefs-test"
  echo "gcc rc=$?"
  if [ -x "$OUT/gauge-prefs-test" ]; then echo "=== run gauge_prefs ==="; "$OUT/gauge-prefs-test"; echo "test rc=$?"; fi
  echo "=== compile track_tape test (gcc) ==="
  gcc -O2 -std=gnu11 -Wall -I "$A/src" \
    "$A/src/track_tape.c" "$A/src/track_tape_test_main.c" \
    -o "$OUT/track-tape-test"
  echo "gcc rc=$?"
  if [ -x "$OUT/track-tape-test" ]; then echo "=== run track_tape ==="; "$OUT/track-tape-test"; echo "test rc=$?"; else echo "test rc=1"; fi
} > "$LOG" 2>&1
echo "WROTE $LOG"
