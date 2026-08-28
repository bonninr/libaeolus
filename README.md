# libaeolus

A **headless, JUCE-free** pipe organ engine in C++17, with a stable **C API**
as its public boundary.

It is a port of the DSP from [aeolus_plugin](https://github.com/Archie3d/aeolus_plugin)
(Arthur Benilov, GPL-3.0). The DSP code is kept identical to the original apart
from six documented differences; everything the original took from JUCE is
supplied here by a small shim of our own (`lib/juce_slim`).

This repository is the first of three:

| repo | what it is |
|---|---|
| **libaeolus** (this one) | the engine and the C API |
| [aeolus-wasm](https://github.com/bonninr/aeolus-wasm) | compiles this library to WebAssembly and wraps it as a browser audio component |
| [aeolus-web](https://github.com/bonninr/aeolus-web) | the web application that embeds that component |

## What it ships

- `aeolus::core` — the engine (C++, static).
- `aeolus::capi` — the C API, `include/aeolus_c_api.h`. **This is the only
  thing consumers should use**: it hands out an opaque handle, exposes neither
  C++ nor the shim, and is the boundary the WASM binding is built on.
- The ~85 stops and 10 impulse responses are **embedded** in the library
  (generated from `data/` by `tools/binres`), so there are no data files to
  ship alongside it.

## Building and testing

```bash
cmake -S . -B build -G Ninja
ninja -C build

./build/aeolus-capi-test          # smoke test of the C API, in plain C
./build/aeolus-render --help      # command line renderer
scripts/test-all.sh               # everything: build + C API + golden + determinism
```

Reference toolchain: g++ 9.4, CMake 3.16, Ninja (WSL2 Ubuntu 20.04).

## Consuming it from another CMake project

```cmake
add_subdirectory(external/libaeolus)   # the tools switch themselves off
target_link_libraries(my-target PRIVATE aeolus::capi)
```

On noticing it is not the top level project, `AEOLUS_BUILD_TOOLS` goes to `OFF`
and only the two libraries are built.

**Cross compiling** (Emscripten and friends): `binres` has to run on the build
machine, so build it natively first and pass it through
`-DAEOLUS_BINRES=/path/to/binres`. `aeolus-wasm/scripts/build.sh` is a worked
example.

## The C API in two minutes

```c
#include "aeolus_c_api.h"

AeolusContext* ctx = aeolus_create(44100, 512);   /* generates every wave: ~3 s */

aeolus_enable_stop(ctx, /*division*/ 2, /*stop*/ 1, 1);
aeolus_set_volume(ctx, 0.5f);
aeolus_set_reverb_ir(ctx, 9);
aeolus_set_reverb_wet(ctx, 0.3f);

aeolus_note_on(ctx, 60, 1);                       /* MIDI channel 1..16, never 0 */

float left[512], right[512];
aeolus_process(ctx, left, right, 512);

aeolus_destroy(ctx);
```

Traps that have already cost time, and are written up in `docs/HANDOFF.md`:

- **MIDI channel 0 is not valid.** It triggers the voices and releases them
  immediately afterwards.
- **Stops start disabled** and the **default volume is 0**, so a freshly
  created engine sounds like silence until it is configured.
- **Convolution is synchronous by default** and should stay that way unless the
  caller really is a realtime host. See §7.1 of the handoff: handing blocks to
  the worker thread from an offline renderer produces broken-up reverb.
- `aeolus_get_stop_count()` returns 85 (mixture ranks included), while the
  divisions expose 54 named stops. Both numbers are right; they count different
  things.

## Tests

- `scripts/golden-test.sh` — renders fixed notes with the RNG pinned
  (`AEOLUS_RANDOM_SEED`) and compares SHA-256 against `tests/golden.sha256`.
  `--bless` regenerates the references.
- `scripts/convolver-determinism.sh` — demonstrates the race in the convolver's
  worker thread: same inputs, different hashes on every pass.
- `scripts/clipping-report.py` — where a render saturates (the limiter has no
  lookahead, so the attack gets through above full scale).

## Licence

GPL-3.0. The extracted core and any derived build must remain GPL-3.0.
