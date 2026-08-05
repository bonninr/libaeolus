#!/bin/bash
#
# Ejecuta todas las comprobaciones de libaeolus.
#
#   scripts/test-all.sh

set -e

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

echo "=== construyendo ==="
cmake -S . -B build -G Ninja > /dev/null
ninja -C build

echo
echo "=== smoke test de la API C (C puro) ==="
./build/aeolus-capi-test

echo
echo "=== test de render golden ==="
scripts/golden-test.sh

echo
echo "=== determinismo del convolver (la fila realtime debe variar) ==="
scripts/convolver-determinism.sh

echo
echo "todas las comprobaciones pasaron"
