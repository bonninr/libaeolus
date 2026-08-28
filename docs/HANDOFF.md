# aeolus-core — Project Handoff

> **Structural note (August 2026).** This document was written when everything
> lived in a single repository. The project is now split across six:
>
> | repo | what it took |
> |---|---|
> | **libaeolus** (this one) | the engine, the JUCE shim, `data/`, the C API, `binres`, `render`, `capitest` and the golden tests |
> | **aeolus-wasm** | the Emscripten build, the worklet prelude, the processor and the `AeolusEngine` component |
> | **aeolus-web** | `index.html`, `app.js`, `style.css` and the on-screen keyboards |
> | **pipestart** | the RtAudio/RtMidi daemon that plays at boot |
> | **aeolus-esp32** | the ESP32-S3 benchmark harness |
> | **aeolus-android** | the JNI bridge, the MIDI layer and the phone interface |
>
> What follows stands as technical history: **the root causes, the traps and
> the measurements are still true**. What no longer holds are the paths and
> script names (§2, §3, §9), which moved to the repositories above. Each
> repository has an up-to-date README of its own.
>
> Translation of the ones used most:
> `scripts/build-wasm.sh` → `aeolus-wasm/scripts/build.sh`;
> `scripts/assemble-web.sh` → `aeolus-web/scripts/build.sh`;
> `scripts/wasm-smoke.js` → `aeolus-wasm/scripts/smoke.cjs`;
> `web/src/*` → split between `aeolus-wasm/src/` and `aeolus-web/src/`.

A headless, **JUCE-free** C++ port of the aeolus_plugin (Arthur Benilov, GPL-3.0)
DSP engine. Goal: a portable `libaeolus` core + CLI/WASM voices that render
identical audio to the original VST.

**Status: MILESTONES 1–2 DONE.** The core compiles natively and to WebAssembly.
`aeolus-render` writes 16-bit PCM WAVs; `web/` is a browser organ driven by Web
MIDI through an AudioWorklet. The choppy-reverb bug is fixed (§7).

---

## 1. Objectives / roadmap

1. [x] Headless, JUCE-free `lib/` core extracted from `Source/aeolus/*`.
       Compiles with g++ 9.4 (WSL2 Ubuntu 20.04), CMake 3.16, Ninja.
2. [x] CLI renderer `tools/render/render.cpp` → WAV files for verification.
3. [x] Plain C API (`lib/aeolus_c_api.{h,cpp}`) + pure-C smoke test — the
       interface the WASM build and hosts use.
4. [x] WASM build (Emscripten) around the C API — `scripts/build-wasm.sh`.
5. [x] Web front end: Web MIDI → AudioWorklet → WASM engine, with stop control
       and a playable on-screen keyboard per division.
6. [x] Golden-render regression test (`scripts/golden-test.sh`).
7. [ ] Verify audio fidelity vs. the original plugin (build the JUCE plugin and
       diff WAVs — still not done, see §10.3).

Original sources live at
`C:\Users\bonni\AppData\Local\Temp\opencode\aeolus_plugin` (commit `1d18ce8`).

## 2. Project layout

```
C:\Users\bonni\aeolus-core\
 ├─ CMakeLists.txt            # binres + aeolus + aeolus-c + render/capitest OR aeolus-wasm
 ├─ LICENSE                   # GPL-3.0 (the core and any build stay GPL-3.0)
 ├─ data\                     # Runtime resources (copied from plugin Resources/)
 │    ├─ configs\default_organ.json
 │    ├─ stops\*.ae0          (~60 binary pipe models)
 │    ├─ stops\custom\*_ae0.json  (~25 JSON pipe models)
 │    └─ irs\*.wav            # 10 impulse responses
 ├─ lib\
 │    ├─ juce_slim\juce_slim.h   # THE JUCE shim (all implemented inline)
 │    ├─ juce_slim\juce_slim.cpp # JSON parser, File/streams, WAV reader, dirs
 │    ├─ aeolus\                 # DSP sources copied from the plugin (see §6)
 │    ├─ aeolus_c_api.h          # opaque-handle C API (the WASM boundary)
 │    └─ aeolus_c_api.cpp        # wraps Engine + EngineGlobal; target `aeolus-c`
 ├─ tools\
 │    ├─ binres\binres.cpp    # generates BinaryData.h/.cpp from data\
 │    ├─ render\render.cpp    # CLI renderer (built as `aeolus-render`)
 │    ├─ capitest\capitest.c  # pure-C smoke test (built as `aeolus-capi-test`)
 │    └─ wasm\wasm_main.cpp   # link seed for the Emscripten target
 ├─ web\
 │    ├─ src\index.html, app.js, style.css      # main-thread UI + Web MIDI
 │    ├─ src\aeolus-processor.js                # the AudioWorklet processor
 │    ├─ src\worklet-prelude.js                 # worklet global-scope polyfills
 │    └─ dist\                                  # assembled app (gitignored)
 ├─ scripts\
 │    ├─ build-wasm.sh              # native binres → emcmake → smoke test → dist
 │    ├─ assemble-web.sh            # web/dist from web/src, no relink
 │    ├─ test-all.sh                # every check in the project
 │    ├─ wasm-smoke.js              # drives the WASM module under node
 │    ├─ golden-test.sh             # render + sha256 regression test
 │    ├─ convolver-determinism.sh   # demonstrates the worker-thread race (§7)
 │    └─ clipping-report.py         # where a render exceeds full scale
 ├─ tests\golden.sha256       # reference hashes for golden-test.sh
 ├─ out\                      # rendered WAVs (gitignored)
 └─ build\ , build-wasm\      # CMake/Ninja build dirs (gitignored)
```

## 3. Build & run

### Native (WSL2)

```bash
cd /mnt/c/Users/bonni/aeolus-core
cmake -S . -B build -G Ninja
ninja -C build
./build/aeolus-render --help
./build/aeolus-render --out out --notes 60,72,96 --on 2 --tail 3
./build/aeolus-capi-test          # pure-C smoke test
scripts/golden-test.sh            # regression test
```

Installed in WSL Ubuntu 20.04 as **root** (default user is `bonnin`, uid 1000;
`sudo` requires a password, so use `wsl -u root -e bash -lc "..."` for apt):
`g++ 9.4.0`, `cmake 3.16.3`, `ninja 1.10.0`, `gdb`.

`aeolus-render` options: `--out <dir>`, `--notes <n1,n2,...>`, `--on <secs>`,
`--tail <secs>`, `--stops all|name,...`, `--ir <n>`, `--wet <f>`,
`--volume <0..1>`, `--block <n>`, `--config <organ_config.json>`,
`--list-stops`, `--realtime`. It prints per-file peak/RMS to stdout.

Stop names carry the footage on a second line (`"Open Diapason\n8"`), so
`--stops` matches on a normalised form — lower-case, whitespace collapsed:
`--stops 'open diapason 8,principal 4'`. `--list-stops` prints them.

`AEOLUS_RANDOM_SEED=<n>` pins the RNG that drives pipe detune and harmonic
randomisation. Without it every run differs; the golden test depends on it.

### WASM + web app

```bash
scripts/build-wasm.sh
python3 -m http.server 8000 --directory web/dist
# then open http://localhost:8000/
```

The Emscripten SDK is expected at `~/emsdk` (override with `EMSDK`). **Note the
version pin**: this WSL image has Python 3.8, but current emsdk requires 3.10+,
so `~/emsdk` is checked out at the last revision supporting 3.8, with
Emscripten **3.1.51** installed. If you upgrade WSL's Python, drop the pin.

`build-wasm.sh` does four things: builds `binres` with the host compiler (it has
to run on the build machine — Emscripten can't execute it), configures the
Emscripten build with `-DAEOLUS_BINRES=` pointing at it, smoke-tests the module
under node, then assembles `web/dist/`.

## 4. How the headless core works

- `EngineGlobal` (singleton via the shim's `JUCE_DECLARE/IMPLEMENT_SINGLETON`)
  loads all 85 stops from the **embedded** `BinaryData` (10 IR WAVs parsed by
  `juce::readWavFileIntoBuffer`), then `Model` iterates `BinaryData`
  resources by `originalFilenames` suffix (`.ae0` and `_ae0.json`). This is
  identical to the plugin's `juce_add_binary_data` flow, just generated by
  `tools/binres` instead of CMake-globbed.
- `Engine::prepareToPlay(44100,512)` → `EngineGlobal::updateStops(SAMPLE_RATE_F)`
  → `Rankwave::prepareToPlay` → `dsp::genwave()` for every pipe (85 stops × 61
  notes ≈ 2–3 s). `ThreadPool` in the shim runs jobs **inline** (deterministic).
- Rendering: `Engine::process(outL*, outR*, n, isNonRealtime)` (the non-multibus
  path incl. the convolver). Notes: `noteOn(note, 1)` / `noteOff(note, 1)` —
  **MIDI channel must be ≥ 1** (channel 0 silently skips the keys state, §8).
  `setVolume(1.0f)`, `enableLimiter(true)`, `setReverbWet(0.25f)`, pre-roll
  ~512 empty frames to settle the volume ramp (default `AudioParameter` = 0).
- Config comes from embedded `configs/default_organ.json` (the renderer enables
  **all** stops; the config has them all disabled by default). Override the
  lookup with `aeolus::setCustomOrganConfigFile()` before the first `Engine`.

## 5. The JUCE shim (`lib/juce_slim`)

`juce_slim.h` is the only place that mimics JUCE. Implemented (fully inline):

- Macros: `jassert`, `jmax/jmin/jlimit`, `jmap` (5-arg + 3-arg maps [0,1]→[low,high]),
  `isPositiveAndBelow`, `ignoreUnused`, `DBG` (off unless `AEOLUS_ENABLE_DBG`).
- Strings: `juce::String`, `StringArray` (+ `begin/end` for range-for).
- Containers: `Array<T>`, `OwnedArray<T>` (owns+deletes), `HashMap<K,V>`,
  `ListenerList<T>` (`add/remove/call`), `Range<T>`.
- `Random` (mt19937), `Result`, `MathConstants<T>::pi/twoPi`.
- `var`/`DynamicObject`/`JSON::parse(InputStream&)` — full recursive-descent
  JSON parser in `juce_slim.cpp` (handles `\uXXXX`, floats/ints, objects with
  `"mask"`+`"values"` used by the `.ae0.json` models). `var` supports string/
  array/object (shared_ptr payloads), `getProperty`, conversion operators.
- `File` (+ `getSpecialLocation`, `exists/isDirectory/getFileName/...`),
  `InputStream`/`OutputStream`, `MemoryInput/OutputStream`, `FileInputStream`,
  `FileOutputStream`, `DirectoryEntry` + `RangedDirectoryIterator`
  (over `std::filesystem`, non-recursion via `disable_recursion_pending()`).
- `AudioBuffer<SampleType>` — **a class template**, copyable/movable,
  `setSize/getNum/getReadPointer/getWritePointer/addFrom/applyGain/
  getMagnitude/getRMSLevel`, plus the
  `AudioBuffer(SampleType* const* data, int ch, int n)` ctor. All data is
  `float` regardless of `SampleType`.
- `MidiMessage` (status bytes, `isNoteOn/Off/OnOrOff/controller/program_change`,
  `getChannel/ControllerNumber/Value/NoteNumber`), `MidiKeyboardState` **and
  `MidiKeyboardStateListener`** — see §7.2, this listener half is load-bearing.
- `AudioParameterFloat` mini (`.get()/.value()/.setValue()/operator=`).
- Threading: `ThreadPoolJob` (JobStatus enum, `runJob`), `ThreadPool::addJob`
  (**runs lambdas inline — synchronous**), `WaitableEvent` (condvar).
- Headless no-ops: `Timer`, `PropertiesFile` (+ `storeAsXML`, `Options` struct
  — `ApplicationProperties::setStorageParameters`), `MessageManager`.
- `BinaryData` namespace — declarations only; definitions in generated
  `build/generated/BinaryData.cpp` (via `#include "BinaryData.h"` at the bottom
  of `juce_slim.h`, matching how the real JuceHeader pulls it in).
- Global `namespace ProjectInfo { constexpr const char* projectName = "aeolus-core"; }`.

`juce_slim.cpp` implements: `File::getCurrentWorkingDirectory`,
`File::getSpecialLocation` (returns `$HOME/Documents`; the external-pipes scan
then early-exits since the folder won't exist), File stream fops, the WAV
parser (16/24/32-bit PCM + float, RIFF), `readWavFileIntoBuffer` (both File- and
buffer-based overloads), and `DirectoryIterator`.

**One deliberate extension beyond JUCE**: `juce::Random`'s default constructor
honours `AEOLUS_RANDOM_SEED`. Real JUCE seeds from the clock; keeping that
behaviour by default means the env var only matters when you set it, and it is
what makes `scripts/golden-test.sh` possible.

## 6. Modifications to the original DSP sources (minimal, 6)

1. `lib/aeolus/globals.h:22` — `#include <JuceHeader.h>` → `#include "juce_slim/juce_slim.h"`.
2. `lib/aeolus/engine.cpp` `loadIRs()` — removed JUCE `AudioFormatManager/
   AudioFormatReader`; replaced with `juce::readWavFileIntoBuffer(...)`
   (result identical: reads the same embedded WAVs).
3. `lib/aeolus/division.cpp:503` — `_paramGain` can be `nullptr` in headless;
   now guards: `paramGain.setValue(_paramGain != nullptr ? _paramGain->get() : 1.0f);`.
4. `lib/aeolus/globals.cpp:26` — `String` → `juce::String` (this file is not
   inside the aeolus namespace).
5. `lib/aeolus/globals.cpp` — added `setCustomOrganConfigFile()`, an override
   consulted first by `getCustomOrganConfigFile()`. Backs `--config`.
6. `lib/aeolus/worker.cpp` — `AEOLUS_NO_THREADS` guard. When set (the WASM
   build) `Worker::start()` spawns no thread and `addJob()` runs the job inline.

Everything else is byte-identical to `Source/aeolus` at commit `1d18ce8`.
Clang additionally rejects a narrowing conversion in `engine.cpp`'s IR table
that GCC only warns about; the Emscripten build passes `-Wno-c++11-narrowing`
rather than patch the source.

## 7. Bugs found and fixed this round

### 7.1 Choppy reverb — the convolver's worker thread (FIXED)

**Symptom**: renders with reverb sounded choppy/stuttering.

**Cause**: `dsp::EquallyPartitionedConvolver` splits each block's FFT into
`preconvolve()` (queued to `Worker`, a side thread) and `postconvolve()` (read
back on a later `tick()`). If the worker has not finished, `postconvolve()`
returns early and `outputBuffer` still holds the *previous* block's output —
so the reverb repeats stale audio. That is safe in a real host, which calls
`process()` no faster than realtime, but an offline renderer runs many times
faster and outruns the worker constantly.

`Engine::process(..., isNonRealtime)` already selects between the two modes;
nothing was passing `true`.

**Fix**: `aeolus-render` now renders offline by default (`--realtime` restores
the old behaviour for comparison), and the C API defaults to synchronous
convolution (`aeolus_set_synchronous_convolution`, on by default).

**Proof** — `scripts/convolver-determinism.sh` renders the same note three
times per mode with the RNG pinned:

| mode | run-to-run hashes |
|---|---|
| dry (convolver bypassed) | identical |
| reverb, offline (synchronous) | identical |
| reverb, realtime (worker thread) | **different every run** |

Identical input producing different output is the race, directly. Peak
sample-to-sample discontinuity in the tail also dropped from 0.54 to 0.21
(the latter being the note attack, where a jump belongs).

**Do not** enable the worker path for offline work. In a genuinely realtime
host it is fine and saves audio-thread CPU.

### 7.2 Raw MIDI notes went nowhere (FIXED)

`Engine::processMIDIMessage()` routes note on/off into its `MidiKeyboardState`
and stops there — in JUCE, `MidiKeyboardState` broadcasts to listeners, and the
plugin's `PluginProcessor` (which registers itself as one) turns the callback
into `engine.noteOn/noteOff`. The shim's `MidiKeyboardState` had no listener
support, so the whole second half was missing: MIDI note messages were recorded
and silently dropped.

Fixed by adding `MidiKeyboardStateListener` to the shim and having `AeolusImpl`
(the C API context) register as one, mirroring `PluginProcessor`. Covered by
`aeolus-capi-test`, which now exercises `aeolus_process_midi` separately from
`aeolus_note_on`.

### 7.3 Limiter overshoot — not a bug (EXPLAINED)

The previous handoff flagged rendered peaks of ~1.31 against the limiter's 0.8
threshold. This is upstream behaviour, not a port defect: `dsp::Limiter` is a
feed-forward gain follower with **no lookahead**, threshold 0.8, attack
coefficient `1000/sampleRate`, sustain 0.5 s. The gain can only start moving
*after* a sample exceeds the threshold, so the leading edge of an attack passes
through at unity.

Measured (`scripts/clipping-report.py`, all 85 stops, note 60): 0.15% of frames
clip, in a **single burst at the note onset** (t≈0.013–0.080 s). Steady state
sits at the threshold as intended. Lowering `--volume` reduces the overshoot
but not proportionally — the limiter normalises the sustained part to the
threshold either way, so only the transient scales. Use `--volume 0.5` or lower
for renders that must not clip; the WAV writer clamps to int16 regardless.

## 8. Gotchas already burned — do not forget

- **MIDI channel 0**: `Division::noteOn` updates `_keysState` (used by
  `triggerVoicesOfEnabledStops`) only when `midiChannel != 0`. Channel 0
  triggers voices immediately but they get released again → **always use a
  MIDI channel 1..16** from a host. (`midi::channelToMask(0)` = all channels.)
- **Stops default disabled** in `default_organ.json`; a host/renderer must
  enable them (`division->enableStop(i, true)`).
- **Default volume AudioParameter = 0** → silence unless `setVolume(1.0f)`.
- **Singletons**: `JUCE_DECLARE_SINGLETON` must declare
  `friend class juce::SingletonHolder<Class>;` and `clearSingletonInstance()`
  is non-`static`. The holder constructs via `new T()` inside its own member
  (NOT `std::make_unique` — friendship isn't transitive).
- **`AudioBuffer` must be a template + copyable** (JUCE `AudioBuffer<float>`);
  used copy-assigned by `Convolver::Impl::setIR`.
- **GCC 9 quirks**: `std::filesystem` needs `-lstdc++fs`;
  `recursive_directory_iterator::increment()` requires an `error_code` arg. On
  `UNIX` link `${CMAKE_DL_LIBS}` (libMTSClient uses `dlopen`).
- **CMake glob**: `file(GLOB ... CONFIGURE_DEPENDS)` — re-run configure when
  you add source files.
- **`getStopsCount()` = 85** (includes mixture ranks) while the four divisions
  expose 54 named stops. Both numbers are correct; they count different things.
- **C API string returns** are valid until the next call that returns a string
  from the same slot (division names, stop names and IR names use separate
  slots).
- `Model::loadExternalPipes` scans the folder of `getCustomOrganConfigFile()`.
  Headless returns `$HOME/Documents/...` which doesn't exist → early exit. If a
  user has `organ_config.json` in cwd (or `$HOME/Documents/Aeolus`), the engine
  will also load those pipes — same as the original.

## 9. WASM and the web app

### 9.1 What the browser build needs that a native build does not

`AudioWorkletGlobalScope` is far barer than a window or a worker. Every one of
these was a hard failure before it was handled:

| missing | consequence | handled by |
|---|---|---|
| environment detection | Emscripten classifies the worklet as `shell` and aborts | `-sENVIRONMENT=web,worker,node,shell` |
| `fetch`, `atob` | cannot load the `.wasm`, cannot decode a `SINGLE_FILE` base64 copy | main thread fetches the binary, hands the bytes over, worklet uses `Module.instantiateWasm` |
| `performance` | `emscripten_get_now()` throws → **heap growth dies** | `web/src/worklet-prelude.js` |
| `crypto` | `std::random_device` → `getentropy()` aborts | `web/src/worklet-prelude.js` |
| module loading | worklets cannot `import` or `fetch` scripts | prelude + Emscripten JS + processor are **concatenated** into one classic script |
| threads | no pthreads | `AEOLUS_NO_THREADS=1`; convolution stays synchronous |

`-sFILESYSTEM=0` also cannot be used: `EngineGlobal` startup walks
`$HOME/Documents` via `std::filesystem` looking for external pipe models. It
finds nothing under MEMFS and early-exits, but the calls must not abort.

`INITIAL_MEMORY` is 288 MB because generating every pipe waveform settles around
270 MB. Growth stays enabled as a safety net, and the processor re-reads
`HEAPF32` every quantum since growth detaches the old view.

### 9.2 Architecture

```
main thread (app.js)                      audio thread (aeolus-processor.js)
  fetch aeolus.wasm ──── postMessage bytes ──▶ instantiateWasm
  Web MIDI onmidimessage ─ postMessage ──────▶ aeolus_process_midi
  stop buttons, sliders ── postMessage ──────▶ aeolus_enable_stop, ...
                        ◀── postMessage ────── ready / spec, voice count, errors
                                                aeolus_process_interleaved → output
```

The engine lives entirely on the audio thread; the UI only sends messages. The
worklet applies each message at the top of the next render quantum, so nothing
in the audio path blocks. `aeolus_create()` (2–3 s of waveform generation) runs
in the processor constructor, before the node produces anything.

### 9.3 Measured

- WASM module: 8.4 MB `.wasm` + 110 KB JS.
- `aeolus_create` (all pipe waveforms): ~4 s in the browser, ~3 s under node.
- Throughput with **all 85 stops** and reverb: ~2.6× realtime under node — the
  worst case; ordinary registrations are far cheaper.
- Latency in Chrome on this machine: `baseLatency` 10 ms, `outputLatency`
  40 ms at 48 kHz. Requesting `latencyHint: 0`, `0.001` or `0.005` gives the
  same 10 ms, so `'interactive'` is already at the device's floor — the 40 ms
  is the audio device, not something the page controls.
- Verified in-browser: silence → 0.176 RMS while sounding → silence after
  release; a York Minster reverb tail decays over ~3 s with **zero dropouts**.

### 9.4 UI

Four divisions, each with its stops as drawstop buttons (lit = drawn), a MIDI
channel picker, a division radio picking the target for the computer keyboard,
per-division tremulant where the division has one, and **its own on-screen
keyboard**. Plus reverb IR + wet, volume, limiter toggle, panic, and a live
voice count. Screenshot: `docs/web-app.png`.

**The keyboards** span each division's real compass, read from
`aeolus_get_division_note_min/max` — C2–C7 for the manuals, C2–G4 for the
pedal. Press to sound, drag across the keys to glissando, multi-touch works
(each pointer tracks its own note). Keys light while held, including notes
arriving from hardware MIDI, which the main thread mirrors onto whichever
divisions listen to that channel.

**Distinct MIDI channels are what makes them independent.** Every division
ships with an omni mask, so a single note-on sounds the whole organ (that is
why the C-API smoke test reports 132 voices for one note). The page therefore
assigns Manual III → ch 1, II → ch 2, I → ch 3, Pedal → ch 4 as soon as it has
the spec, and each keyboard sends on its division's channel. The per-division
picker can put any division back on omni.

Note that `Division::getAvailableRange()` only covers *enabled* stops, so it
collapses to nothing with an empty registration — no good for drawing a
keyboard. `aeolus_get_division_note_min/max` unions every stop's key range
regardless, which is why those exist rather than exposing the engine call.

### 9.5 Iterating on the UI

`scripts/assemble-web.sh` rebuilds `web/dist` from `web/src` plus the existing
WASM module — no Emscripten relink. Use it for UI work; use `build-wasm.sh`
when the engine or C API changed.

It stamps a build id into `app.js`, which is appended as `?v=` to both the
worklet script and the `.wasm`. **Do not remove that.** Without it a browser
will happily pair a cached `aeolus-processor.js` with a fresh `app.js`, and the
mismatch shows up as *missing engine features rather than an error* — the
symptom that cost time here was keyboards reporting "no playable compass"
because the cached worklet's spec had no `noteMin`/`noteMax`.

## 10. Known open issues / next steps

1. **Fidelity vs. the original plugin is still unverified.** The DSP is
   byte-identical except the diffs in §6, so differences should only come from
   limiter/scale state — but nobody has diffed actual WAVs. Build the plugin
   with JUCE and compare renders of the same notes. Pin `AEOLUS_RANDOM_SEED` on
   our side; the plugin will still randomise, so compare spectra/RMS rather
   than expecting bit-equality.
2. **The `SIMD` code paths are dead.** `lib/aeolus/simd.cpp` has SSE
   implementations behind `#ifdef SIMD`, which neither this build nor upstream
   defines. Emscripten could use them via `-msimd128 -msse2`, likely a solid
   speedup for the browser. Check the alignment assumptions (`_mm_load_ps`
   needs 16-byte alignment) before enabling, and re-bless the golden hashes.
3. **The web app has no preset/registration memory** and no sequencer UI, though
   the engine has a `Sequencer` and responds to program changes.
4. **`aeolus_get_stop_count` takes a context it does not use** (it reads the
   global). Harmless, but the signature is misleading.
5. **No CI.** `scripts/golden-test.sh`, `./build/aeolus-capi-test` and
   `scripts/wasm-smoke.js` are the test suite; nothing runs them automatically.
6. **Git**: the repo is initialised with everything staged, but **there is no
   initial commit yet** — make one.

## 11. Reference: resource name rules (binres)

`tools/binres/binres.cpp` walks `data/`, and for each file creates a JUCE
variable name from the **basename**: every non-alphanumeric char → `_`;
leading digit prefixed with `_`. Examples:
`stops/york_minster.wav` → `york_minster_wav`,
`irs/1st_baptist_nashville_balcony.wav` → `_1st_baptist_nashville_balcony_wav`,
`stops/III_bassoon_ae0.json` → `III_bassoon_ae0_json`.
The generated `.cpp` exposes each `extern const char* name;` + `nameSize`, the
arrays `namedResourceList`/`originalFilenames`, `namedResourceListSize`, and
`getNamedResource(name, int&)`. Order = sorted by relative path.

The binary `.ae0` format (verified against the parser) is unchanged and byte-exact:
sig `"AEOLUS"` at 0, byte 7 = version (2), `n_harm` byte 26 = 64,
`note_min` 28, `note_max` 29, `fn` 30, `fd` 31, then 32+56+8+8 bytes of
strings followed by 8 `N_func` LUTs and 4 `HN_func` tables, all
little-endian via the shim's `InputStream` default.

## 12. Reference: reverb IRs

`setReverbIR(n)` indexes `EngineGlobal::getIRs()`, which is built in
`loadIRs()` — **engine order, not alphabetical** (an earlier handoff listed
these alphabetically, which was wrong):

| n | IR |
|---|---|
| 0 | York Guildhall Council Chamber |
| 1 | St Laurentius, Molenbeek |
| 2 | St Andrew's Church |
| 3 | St George's Episcopal Church |
| 4 | Lady Chapel, St Albans Cathedral |
| 5 | 1st Baptist Church, Nashville |
| 6 | Elveden Hall, Suffolk |
| 7 | R1 Nuclear Reactor Hall |
| 8 | Sports Centre, University of York |
| 9 | York Minster |

`aeolus_get_reverb_ir_name()` returns these; the web UI populates its dropdown
from it.

## 13. Environment facts

- Host: Windows, PowerShell 5.1. Shell for builds = WSL (Ubuntu 20.04).
- Emscripten 3.1.51 at `~/emsdk`, pinned to an emsdk revision that still
  supports Python 3.8 (see §3).
- Original clone at
  `C:\Users\bonni\AppData\Local\Temp\opencode\aeolus_plugin` (ref source of truth).
