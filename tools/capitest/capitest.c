/*
 *  capi_test.c - pure-C smoke test for the aeolus C API.
 *
 *  Proves the engine is reachable from plain C (no C++, no JUCE) - the
 *  same surface the WASM build and external hosts will use.
 *
 *  Copyright (C) 2026 aeolus-core contributors
 *  Licensed under GPL-3.0
 */

#include "aeolus_c_api.h"

#include <math.h>
#include <stdio.h>

int main (void)
{
    printf ("%s\n", aeolus_version());

    AeolusContext* ctx = aeolus_create (44100, 256);

    if (ctx == 0)
        return 1;

    const int irCount = aeolus_get_reverb_ir_count();
    printf ("divisions: %d | stops: %d | reverb IRs: %d\n",
            aeolus_get_division_count (ctx),
            aeolus_get_stop_count (ctx),
            irCount);

    for (int d = 0; d < aeolus_get_division_count (ctx); ++d) {
        printf ("  division %d '%s': %d stops, compass %d..%d, midi mask 0x%04X\n",
                d,
                aeolus_get_division_name (ctx, d),
                aeolus_get_stops_in_division (ctx, d),
                aeolus_get_division_note_min (ctx, d),
                aeolus_get_division_note_max (ctx, d),
                aeolus_get_division_midi_mask (ctx, d));
    }

    aeolus_enable_all_stops (ctx, 1);
    aeolus_set_reverb_wet (ctx, 0.25f);

    float left[256], right[256];
    aeolus_note_on (ctx, 60, 1);

    float peak = 0.0f;
    float sumSquares = 0.0f;
    int frames = 0;

    const int blocks = 44100 / 256;

    for (int b = 0; b < blocks; ++b) {
        aeolus_process (ctx, left, right, 256);

        for (int i = 0; i < 256; ++i) {
            const float l = left[i];
            const float r = right[i];

            if (l > peak) peak = l;
            if (r > peak) peak = r;

            sumSquares += l * l + r * r;
            frames += 1;
        }
    }

    aeolus_note_off (ctx, 60, 1);

    printf ("1s block: peak %.4f | rms %.4f\n",
            peak,
            sumSquares > 0.0f ? sqrtf (sumSquares / (2.0f * (float) frames)) : 0.0f);

    /* The raw-MIDI entry point takes a different route into the engine (via the
       keyboard state and its listener), so exercise it separately. */
    aeolus_all_notes_off (ctx);
    aeolus_process_midi (ctx, 0x90, 64, 100);   /* note on, channel 1 */

    float midiPeak = 0.0f;

    for (int b = 0; b < 8; ++b) {
        aeolus_process (ctx, left, right, 256);

        for (int i = 0; i < 256; ++i) {
            if (left[i] > midiPeak) midiPeak = left[i];
            if (right[i] > midiPeak) midiPeak = right[i];
        }
    }

    printf ("raw MIDI note on: %d voices, peak %.4f\n",
            aeolus_get_voice_count (ctx), midiPeak);

    aeolus_process_midi (ctx, 0x80, 64, 0);
    aeolus_destroy (ctx);

    if (peak <= 0.0f) {
        fprintf (stderr, "FAIL: aeolus_note_on produced silence\n");
        return 1;
    }

    if (midiPeak <= 0.0f) {
        fprintf (stderr, "FAIL: aeolus_process_midi produced silence\n");
        return 1;
    }

    return 0;
}
