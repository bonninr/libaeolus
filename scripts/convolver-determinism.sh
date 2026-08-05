#!/bin/bash
#
# Demonstrates why offline renders must not use the convolver's worker thread.
#
#   scripts/convolver-determinism.sh
#
# Renders the same note three times per mode and hashes the results.
# AEOLUS_RANDOM_SEED pins pipe detune and harmonic randomisation, so identical
# inputs must give identical bytes - anything left over is a race.
#
# Expected: the dry and offline rows are constant, while the realtime row
# differs on every run. In realtime mode each partitioned-FFT block is queued to
# the worker thread and read back on the next quantum; a renderer running faster
# than realtime outruns it, so postconvolve() reuses whatever stale block is
# there. That is what the choppy reverb was.

set -e

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

if [ ! -x build/aeolus-render ]; then
  echo "aeolus-render not built; run: cmake -S . -B build -G Ninja && ninja -C build" >&2
  exit 1
fi

export AEOLUS_RANDOM_SEED=1234
BASE="--notes 60 --on 1 --tail 3"

run3 () {
  local label="$1"; shift
  echo "--- $label ---"
  for i in 1 2 3; do
    ./build/aeolus-render --out "out/_determinism" $BASE "$@" > /dev/null
    md5sum out/_determinism/note_60.wav
  done
}

run3 "dry (wet 0, convolver bypassed)"  --wet 0.0
run3 "reverb, offline (synchronous)"    --ir 8 --wet 1.0
run3 "reverb, realtime (worker thread)" --ir 8 --wet 1.0 --realtime

rm -rf out/_determinism
