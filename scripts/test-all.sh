#!/bin/bash
#
# Runs every check in libaeolus.
#
#   scripts/test-all.sh

set -e

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

echo "=== building ==="
cmake -S . -B build -G Ninja > /dev/null
ninja -C build

echo
echo "=== C API smoke test (pure C) ==="
./build/aeolus-capi-test

echo
echo "=== golden render test ==="
scripts/golden-test.sh

echo
echo "=== convolver determinism (the realtime row must vary) ==="
scripts/convolver-determinism.sh

echo
echo "all checks passed"
