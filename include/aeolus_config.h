/*
 *  aeolus_config.h - build-time configuration for libaeolus.
 *
 *  One place for every knob that varies by target, instead of scattering them
 *  across the sources. It is the same library everywhere: no forks, no
 *  per-platform branches, just different values here.
 *
 *  Every option can be set from outside (-DAEOLUS_...); what follows are only
 *  the defaults. Platform detection picks a sensible profile, and overriding a
 *  single option on top of it still works.
 *
 *  Profiles:
 *
 *    desktop   Native x86-64 / arm64. Nothing trimmed. The only profile that
 *              reproduces the original plugin bit for bit, and the one
 *              scripts/golden-test.sh validates.
 *    wasm      Emscripten. No threads (convolution stays synchronous) and no
 *              MTS-ESP, which needs dlopen.
 *    embedded  ESP32 and friends. Additionally trims the voice pool and the
 *              per-voice delay, which is where the memory goes.
 *
 *  Copyright (C) 2026 aeolus-core contributors
 *  Licensed under GPL-3.0
 */

#ifndef AEOLUS_CONFIG_H
#define AEOLUS_CONFIG_H

/* -------------------------------------------------------------------------
 *  Platform detection
 *
 *  This only picks the default profile. Force one with -DAEOLUS_PROFILE_*.
 * ------------------------------------------------------------------------- */

#if !defined(AEOLUS_PROFILE_DESKTOP) && \
    !defined(AEOLUS_PROFILE_WASM)    && \
    !defined(AEOLUS_PROFILE_EMBEDDED)

  #if defined(__EMSCRIPTEN__)
    #define AEOLUS_PROFILE_WASM 1
  #elif defined(ESP_PLATFORM) || defined(__XTENSA__) || \
        defined(ARDUINO) || defined(__ZEPHYR__)
    #define AEOLUS_PROFILE_EMBEDDED 1
  #else
    #define AEOLUS_PROFILE_DESKTOP 1
  #endif

#endif

/* Human-readable profile name, for logs and for the benchmark harness. */
#if defined(AEOLUS_PROFILE_WASM)
  #define AEOLUS_PROFILE_NAME "wasm"
#elif defined(AEOLUS_PROFILE_EMBEDDED)
  #define AEOLUS_PROFILE_NAME "embedded"
#else
  #define AEOLUS_PROFILE_NAME "desktop"
#endif

/* -------------------------------------------------------------------------
 *  Threads
 *
 *  With AEOLUS_NO_THREADS=1, Worker runs its jobs inline instead of on a side
 *  thread. That forces convolution to be synchronous, which is the right
 *  choice anyway unless the caller is a genuinely realtime host: handing
 *  blocks to the worker from an offline renderer produces choppy reverb (see
 *  docs/HANDOFF.md, section 7.1).
 * ------------------------------------------------------------------------- */

#ifndef AEOLUS_NO_THREADS
  #if defined(AEOLUS_PROFILE_DESKTOP)
    #define AEOLUS_NO_THREADS 0
  #else
    #define AEOLUS_NO_THREADS 1
  #endif
#endif

/* -------------------------------------------------------------------------
 *  MTS-ESP (external microtonal tuning)
 *
 *  libMTSClient loads the master via dlopen. Outside a desktop that either
 *  does not exist or makes no sense, so a stub gets compiled instead and the
 *  engine falls back to 12-TET. The API is identical either way, so
 *  engine.cpp never notices.
 * ------------------------------------------------------------------------- */

#ifndef AEOLUS_NO_MTS
  #if defined(AEOLUS_PROFILE_DESKTOP)
    #define AEOLUS_NO_MTS 0
  #else
    #define AEOLUS_NO_MTS 1
  #endif
#endif

/* -------------------------------------------------------------------------
 *  std::filesystem
 *
 *  The shim uses <filesystem> for path handling and for the directory scan
 *  behind Model::loadExternalPipes, which looks for user pipe models next to
 *  the organ config. On a desktop that folder rarely exists; on a
 *  microcontroller it never does.
 *
 *  Compiling it out is not just about size. On ESP-IDF, any use of
 *  <filesystem> pulls libstdc++'s directory support, which drags libnosys's
 *  opendir/readdir/mkdir/getcwd into the link - and those clash with ESP-IDF's
 *  own VFS definitions of the same symbols, so the image will not link at all.
 *
 *  With this set, path handling falls back to stat and string searches, and
 *  the directory iterator becomes an empty range: the external-pipe scan finds
 *  nothing, which is what happens on those targets anyway.
 * ------------------------------------------------------------------------- */

#ifndef AEOLUS_NO_STD_FILESYSTEM
  #if defined(AEOLUS_PROFILE_EMBEDDED)
    #define AEOLUS_NO_STD_FILESYSTEM 1
  #else
    #define AEOLUS_NO_STD_FILESYSTEM 0
  #endif
#endif

/* -------------------------------------------------------------------------
 *  Voice pool
 *
 *  The engine's biggest memory consumer, and it does not depend on how many
 *  stops are loaded: every Voice allocates its buffers on construction. At the
 *  original value (512) the pool costs around 158 MB just to exist.
 * ------------------------------------------------------------------------- */

#ifndef AEOLUS_MAX_VOICES
  #if defined(AEOLUS_PROFILE_EMBEDDED)
    #define AEOLUS_MAX_VOICES 24
  #elif defined(AEOLUS_PROFILE_WASM)
    #define AEOLUS_MAX_VOICES 256
  #else
    #define AEOLUS_MAX_VOICES 512
  #endif
#endif

/* -------------------------------------------------------------------------
 *  Per-voice delay
 *
 *  Delays the pipe's harmonic content so the attack chiff builds up first. The
 *  actual delay is half a period of the fundamental: about 1400 samples for
 *  the deepest pipe imaginable. The original allocates a full second (176 KB
 *  per voice), thirty times more than it ever uses.
 *
 *  Lowering this does not change the sound as long as it covers the deepest
 *  pipe in the stop set: Voice::trigger clamps the delay to the buffer size.
 * ------------------------------------------------------------------------- */

#ifndef AEOLUS_VOICE_DELAY_SAMPLES
  #if defined(AEOLUS_PROFILE_EMBEDDED)
    #define AEOLUS_VOICE_DELAY_SAMPLES 2756   /* down to ~8 Hz */
  #else
    #define AEOLUS_VOICE_DELAY_SAMPLES 44100  /* the original */
  #endif
#endif

/* -----------------------------------------------------------------------------
 *  AEOLUS_NO_CONVOLUTION - drop the convolution reverb entirely.
 *
 *  The convolver is a partitioned-FFT engine: roughly 1100 lines with its FFT,
 *  a per-IR history buffer, and a cost that is a SPIKE inside the audio
 *  callback rather than an average. A device can miss its deadline and drop
 *  out continuously while its overall CPU load still reads as idle. The
 *  impulse responses are also the bulk of the embedded data - 6.6 of 9.4 MB
 *  before they are stubbed out.
 *
 *  With this set, Engine keeps only SimpleReverb (eight combs and four
 *  allpasses per channel, a fixed handful of operations per sample), the
 *  reverb type is forced to Algorithmic, and asking for Convolution is a
 *  no-op that reports what it actually did rather than pretending.
 *
 *  Off by default everywhere, including the embedded profile: choosing it is
 *  a decision about sound, not a portability detail, so it stays explicit.
 * ------------------------------------------------------------------------- */

#ifndef AEOLUS_NO_CONVOLUTION
  #define AEOLUS_NO_CONVOLUTION 0
#endif

/*  Which reverb an engine starts with. Follows the knob above: with no
 *  convolver compiled in there is only one answer, and defaulting to the
 *  absent one would leave a fresh engine reporting a reverb it cannot run. */
#ifndef AEOLUS_DEFAULT_REVERB_TYPE
  #if AEOLUS_NO_CONVOLUTION
    #define AEOLUS_DEFAULT_REVERB_TYPE ReverbType::Algorithmic
  #else
    #define AEOLUS_DEFAULT_REVERB_TYPE ReverbType::Convolution
  #endif
#endif

#endif /* AEOLUS_CONFIG_H */
