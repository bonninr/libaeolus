#!/bin/bash
#
# Golden-render regression test.
#
#   scripts/golden-test.sh          # check against tests/golden.sha256
#   scripts/golden-test.sh --bless  # regenerate the reference hashes
#
# Renders a fixed set of notes with a pinned RNG seed and compares SHA-256
# hashes of the resulting WAVs. AEOLUS_RANDOM_SEED is what makes this possible:
# without it every run re-randomises pipe detune and harmonics.
#
# Any difference means the DSP path changed. That is not automatically a
# regression, but it should always be a deliberate, explained change.

set -e

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

RENDER="build/aeolus-render"
GOLDEN="tests/golden.sha256"
WORK="out/golden"

if [ ! -x "$RENDER" ]; then
  echo "aeolus-render not built; run: cmake -S . -B build -G Ninja && ninja -C build" >&2
  exit 1
fi

export AEOLUS_RANDOM_SEED=20260804

rm -rf "$WORK"
mkdir -p "$WORK" tests

# Three cases covering the paths that have actually broken before: a plain dry
# render, a wet render (partitioned convolution), and a single quiet stop.
"$RENDER" --out "$WORK/dry"  --notes 36,60,96 --on 1 --tail 2 --wet 0.0            > /dev/null
"$RENDER" --out "$WORK/wet"  --notes 60       --on 1 --tail 4 --ir 8 --wet 1.0     > /dev/null
"$RENDER" --out "$WORK/soft" --notes 48,72    --on 1 --tail 2 --ir 3 --wet 0.35    > /dev/null

ACTUAL="$WORK/actual.sha256"
( cd "$WORK" && find . -name '*.wav' | sort | xargs sha256sum ) > "$ACTUAL"

if [ "$1" = "--bless" ]; then
  cp "$ACTUAL" "$GOLDEN"
  echo "Wrote $GOLDEN:"
  cat "$GOLDEN"
  exit 0
fi

if [ ! -f "$GOLDEN" ]; then
  echo "No $GOLDEN yet - create it with: scripts/golden-test.sh --bless" >&2
  exit 1
fi

if diff -u "$GOLDEN" "$ACTUAL"; then
  echo "golden-test: PASS ($(wc -l < "$GOLDEN") renders match)"
else
  echo "golden-test: FAIL - rendered audio differs from $GOLDEN" >&2
  exit 1
fi
