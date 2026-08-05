# libaeolus

Motor de órgano de tubos **headless y sin JUCE**, en C++17, con una **API C**
estable como frontera pública.

Es un puerto del DSP de [aeolus_plugin](https://github.com/Archie3d/aeolus_plugin)
(Arthur Benilov, GPL-3.0). El código DSP se mantiene idéntico al original salvo
seis diferencias documentadas; todo lo que en el original venía de JUCE lo aporta
un shim propio (`lib/juce_slim`).

Este repo es el primero de tres:

| repo | qué es |
|---|---|
| **libaeolus** (este) | el motor y la API C |
| [aeolus-wasm](../aeolus-wasm) | compila esta librería a WebAssembly y la envuelve como componente de audio para el navegador |
| [aeolus-web](../aeolus-web) | la aplicación web que embebe ese componente |

## Qué entrega

- `aeolus::core` — el motor (C++, estático).
- `aeolus::capi` — la API C, `include/aeolus_c_api.h`. **Es lo único que
  deberían usar los consumidores**: maneja un handle opaco, no expone C++ ni el
  shim, y es la frontera sobre la que está construido el binding WASM.
- Los ~85 registros y las 10 respuestas de impulso van **embebidos** en la
  librería (generados desde `data/` por `tools/binres`), así que no hay
  ficheros de datos que distribuir aparte.

## Construir y probar

```bash
cmake -S . -B build -G Ninja
ninja -C build

./build/aeolus-capi-test          # smoke test de la API C, en C puro
./build/aeolus-render --help      # renderizador de línea de comandos
scripts/test-all.sh               # todo: build + API C + golden + determinismo
```

Toolchain de referencia: g++ 9.4, CMake 3.16, Ninja (WSL2 Ubuntu 20.04).

## Consumirlo desde otro proyecto CMake

```cmake
add_subdirectory(external/libaeolus)   # las herramientas se desactivan solas
target_link_libraries(mi-target PRIVATE aeolus::capi)
```

Al detectar que no es el proyecto raíz, `AEOLUS_BUILD_TOOLS` queda en `OFF` y
solo se construyen las dos librerías.

**Compilando cruzado** (Emscripten y similares): `binres` tiene que ejecutarse
en la máquina de compilación, así que hay que construirlo nativo primero y
pasarlo por `-DAEOLUS_BINRES=/ruta/a/binres`. `aeolus-wasm/scripts/build.sh` es
un ejemplo completo.

## La API C en dos minutos

```c
#include "aeolus_c_api.h"

AeolusContext* ctx = aeolus_create(44100, 512);   /* genera todas las ondas: ~3 s */

aeolus_enable_stop(ctx, /*division*/ 2, /*stop*/ 1, 1);
aeolus_set_volume(ctx, 0.5f);
aeolus_set_reverb_ir(ctx, 9);
aeolus_set_reverb_wet(ctx, 0.3f);

aeolus_note_on(ctx, 60, 1);                       /* canal MIDI 1..16, nunca 0 */

float left[512], right[512];
aeolus_process(ctx, left, right, 512);

aeolus_destroy(ctx);
```

Trampas que ya costaron tiempo y están documentadas en `docs/HANDOFF.md`:

- **El canal MIDI 0 no vale.** Dispara las voces y las suelta acto seguido.
- **Los registros arrancan desactivados** y el **volumen por defecto es 0**, así
  que un motor recién creado suena a silencio hasta que se configura.
- **La convolución es síncrona por defecto** y debe seguir siéndolo salvo que
  quien llama sea un host realtime de verdad. Ver §7.1 del handoff: entregar los
  bloques al hilo worker desde un renderizador offline produce reverb entrecortada.
- `aeolus_get_stop_count()` devuelve 85 (incluye los rangos de mixtura),
  mientras que las divisiones exponen 54 registros con nombre. Ambos números
  son correctos, cuentan cosas distintas.

## Tests

- `scripts/golden-test.sh` — renderiza notas fijas con la RNG fijada
  (`AEOLUS_RANDOM_SEED`) y compara SHA-256 contra `tests/golden.sha256`.
  `--bless` regenera las referencias.
- `scripts/convolver-determinism.sh` — demuestra la condición de carrera del
  hilo worker del convolver: mismas entradas, hashes distintos en cada pasada.
- `scripts/clipping-report.py` — dónde satura un render (el limitador no tiene
  lookahead, así que el ataque se cuela por encima de escala completa).

## Licencia

GPL-3.0. El núcleo extraído y cualquier build derivada deben seguir siendo
GPL-3.0.
