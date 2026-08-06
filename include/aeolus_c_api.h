/*
 *  aeolus_c_api.h - plain C API for the aeolus-core engine.
 *
 *  A minimal, opaque-handle interface so hosts and WASM bindings can drive
 *  the headless organ engine without linking C++/JUCE. All functions return
 *  void/int error codes and take an opaque `AeolusContext*` handle.
 *
 *  Notes:
 *    - MIDI channels are 1..16. Channel 0 is reserved by the engine and
 *      triggers + immediately releases voices - never use it.
 *    - String return values are owned by the context and remain valid until
 *      the next call that returns a string.
 *
 *  Copyright (C) 2026 aeolus-core contributors
 *  Licensed under GPL-3.0
 */

#ifndef AEOLUS_C_API_H
#define AEOLUS_C_API_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AeolusContext AeolusContext;

AeolusContext* aeolus_create (int sampleRate, int blockSize);
void aeolus_destroy (AeolusContext* ctx);
const char* aeolus_version (void);

/* --- resource / stop management --------------------------------------- */

/* Total organ-pipe stops across all divisions. */
int aeolus_get_stop_count (AeolusContext* ctx);

/* Number of divisions (keyboards / pedal). */
int aeolus_get_division_count (AeolusContext* ctx);
const char* aeolus_get_division_name (AeolusContext* ctx, int division);

int aeolus_get_stops_in_division (AeolusContext* ctx, int division);
const char* aeolus_get_stop_name (AeolusContext* ctx, int division, int stop);

int aeolus_enable_stop (AeolusContext* ctx, int division, int stop, int enable);
int aeolus_is_stop_enabled (AeolusContext* ctx, int division, int stop);

/* Stop family, as declared by the pipe model. Consoles usually distinguish
   these visually - reeds labelled in red, for instance. */
typedef enum AeolusStopType
{
    AEOLUS_STOP_UNKNOWN   = 0,
    AEOLUS_STOP_PRINCIPAL = 1,
    AEOLUS_STOP_FLUTE     = 2,
    AEOLUS_STOP_REED      = 3,
    AEOLUS_STOP_STRING    = 4
} AeolusStopType;

int aeolus_get_stop_type (AeolusContext* ctx, int division, int stop);
int aeolus_enable_all_stops (AeolusContext* ctx, int enable);

/* Bitmask of the MIDI channels a division listens on (bit 0 = channel 1). */
int aeolus_get_division_midi_mask (AeolusContext* ctx, int division);
void aeolus_set_division_midi_mask (AeolusContext* ctx, int division, int mask);

int aeolus_division_has_tremulant (AeolusContext* ctx, int division);
void aeolus_set_division_tremulant (AeolusContext* ctx, int division, int enabled);

/* Playable compass of a division: the union of every stop's key range,
   regardless of which stops are currently drawn. Returns -1 if there are none.
   (Division::getAvailableRange only covers enabled stops, so it collapses to
   nothing with an empty registration - no good for drawing a keyboard.) */
int aeolus_get_division_note_min (AeolusContext* ctx, int division);
int aeolus_get_division_note_max (AeolusContext* ctx, int division);

/* --- MIDI input -------------------------------------------------------- */

void aeolus_note_on (AeolusContext* ctx, int note, int midiChannel);
void aeolus_note_off (AeolusContext* ctx, int note, int midiChannel);
void aeolus_all_notes_off (AeolusContext* ctx);

/* Feed a raw MIDI message (status byte incl. channel nibble + two data bytes).
   Handles note on/off, controllers and program changes exactly as the plugin
   does, so a Web MIDI front end can forward events verbatim. */
void aeolus_process_midi (AeolusContext* ctx, int status, int data1, int data2);

/* Number of voices currently sounding - useful as a load indicator. */
int aeolus_get_voice_count (AeolusContext* ctx);

/* --- mixing / FX ------------------------------------------------------ */

void aeolus_set_volume (AeolusContext* ctx, float volume);
void aeolus_enable_limiter (AeolusContext* ctx, int enabled);
/* Reverb algorithm.

   Convolution uses measured impulse responses and sounds like the room they
   were recorded in, but it transforms the whole response on every block. That
   cost is a spike inside the audio callback, not an average, so a device can
   miss its deadline - producing continuous dropouts - while its overall CPU
   load still reads as idle. Phones and MCUs generally need the algorithmic
   reverb, which costs a fixed handful of operations per sample. */
typedef enum AeolusReverbType
{
    AEOLUS_REVERB_CONVOLUTION = 0,
    AEOLUS_REVERB_ALGORITHMIC = 1
} AeolusReverbType;

void aeolus_set_reverb_type (AeolusContext* ctx, int type);
int aeolus_get_reverb_type (AeolusContext* ctx);

/* Character of the algorithmic reverb. Each value is 0..1: room_size sets the
   tail length, damping how fast the highs die away, width the stereo spread.
   Ignored while convolution is selected, but remembered. */
void aeolus_set_reverb_params (AeolusContext* ctx, float room_size, float damping, float width);

/* Reverb tail in seconds, for whichever algorithm is selected. */
float aeolus_get_reverb_length (AeolusContext* ctx);

void aeolus_set_reverb_ir (AeolusContext* ctx, int num);
int aeolus_get_reverb_ir (AeolusContext* ctx);
int aeolus_get_reverb_ir_count (void);
const char* aeolus_get_reverb_ir_name (AeolusContext* ctx, int num);
void aeolus_set_reverb_wet (AeolusContext* ctx, float wet);

/* --- audio ------------------------------------------------------------ */

/* Convolution scheduling. When synchronous (the default), the partitioned-FFT
   reverb blocks are computed on the calling thread. When asynchronous they are
   queued to the convolver's worker thread, which is only safe if the caller
   really runs in realtime: a caller that renders faster than realtime (an
   offline renderer) outruns the worker and gets stale blocks back, which sound
   like a choppy, stuttering reverb. Single-threaded builds (WASM without
   pthreads) must stay synchronous. */
void aeolus_set_synchronous_convolution (AeolusContext* ctx, int synchronous);
int aeolus_get_synchronous_convolution (AeolusContext* ctx);

/* Fill a stereo frame; both pointers must point to at least numFrames floats. */
void aeolus_process (AeolusContext* ctx, float* outLeft, float* outRight, int numFrames);

/* Same, into a single interleaved L,R,L,R... buffer of 2*numFrames floats.
   Convenient for the WASM boundary, where one heap view is cheaper than two. */
void aeolus_process_interleaved (AeolusContext* ctx, float* out, int numFrames);

#ifdef __cplusplus
}
#endif

#endif /* AEOLUS_C_API_H */