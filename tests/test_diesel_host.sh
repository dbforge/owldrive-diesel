#!/bin/bash
# Host regression for the diesel path (B57, Bosch DDE) of Sport, Track, xDrive and Exhaust Owl: compile the data layers,
# run the mock gateway with a diesel engine unit that answers standard OBD only. No car.
A="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$A/tests/out"; mkdir -p "$OUT"
LOG="$A/tests/out/_diesel_host.txt"
{
  echo "=== compile host tests (gcc + pthread) ==="
  gcc -O2 -std=gnu11 -Wall -pthread -I "$A/src" \
    "$A/src/hsfz_core.c" "$A/src/sport_data.c" "$A/src/sport_test_main.c" -o "$OUT/sport-test-diesel"
  r1=$?
  gcc -O2 -std=gnu11 -Wall -pthread -I "$A/src" \
    "$A/src/hsfz_core.c" "$A/src/trackdeck_data.c" "$A/src/trackdeck_test_main.c" -o "$OUT/trackdeck-test-diesel"
  r2=$?
  gcc -O2 -std=gnu11 -Wall -pthread -I "$A/src" \
    "$A/src/hsfz_core.c" "$A/src/xdrive_live.c" "$A/src/xdrive_live_test_main.c" -o "$OUT/xdrive-live-test-diesel"
  r3=$?
  gcc -O2 -std=gnu11 -Wall -I "$A/src" \
    "$A/src/hsfz_core.c" "$A/src/exhaust_flap.c" "$A/src/exhaust_test_main.c" -o "$OUT/exhaust-test-diesel"
  r4=$?
  gcc -O2 -std=gnu11 -Wall -pthread -I "$A/src" \
    "$A/src/hsfz_core.c" "$A/src/tuning_data.c" "$A/src/tuning_test_main.c" -o "$OUT/tuning-test-diesel"
  echo "gcc rc=$((r1 | r2 | r3 | r4 | $?))"
  if [ -x "$OUT/sport-test-diesel" ] && [ -x "$OUT/trackdeck-test-diesel" ] && [ -x "$OUT/xdrive-live-test-diesel" ] \
     && [ -x "$OUT/exhaust-test-diesel" ] && [ -x "$OUT/tuning-test-diesel" ]; then
    echo "=== run mock gateway + pollers ==="
    python3 "$A/tests/mock/test_diesel_gateway.py" "$OUT/sport-test-diesel" "$OUT/trackdeck-test-diesel" \
      "$OUT/xdrive-live-test-diesel" "$OUT/exhaust-test-diesel" "$OUT/tuning-test-diesel"
    echo "test rc=$?"
  fi
} > "$LOG" 2>&1
echo WROTE
