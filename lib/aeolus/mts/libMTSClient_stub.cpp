/*
 *  libMTSClient_stub.cpp - no-op MTS-ESP client.
 *
 *  Compiled instead of libMTSClient.cpp when AEOLUS_NO_MTS is set. The real
 *  client reaches the tuning master through dlopen, which does not exist on
 *  WASM and makes no sense on a microcontroller.
 *
 *  It implements the same symbols engine.cpp calls, reporting "no master
 *  connected" so the engine falls back to 12-TET on its own. That keeps
 *  engine.cpp free of platform #ifdefs.
 *
 *  Copyright (C) 2026 aeolus-core contributors
 *  Licensed under GPL-3.0
 */

#include "aeolus/mts/libMTSClient.h"

#include <cmath>

/* The real client hands out an opaque handle. Callers only ever compare it
   against null and pass it back, so a single static instance is enough. */
struct MTSClient
{
    int unused;
};

static MTSClient g_stubClient{ 0 };

extern "C" {

MTSClient* MTS_RegisterClient()
{
    return &g_stubClient;
}

void MTS_DeregisterClient(MTSClient*)
{
}

bool MTS_HasMaster(MTSClient*)
{
    return false;
}

bool MTS_ShouldFilterNote(MTSClient*, char, char)
{
    return false;
}

double MTS_NoteToFrequency(MTSClient*, char midinote, char)
{
    /* Equal temperament, A4 = 440 Hz. The engine only calls this when a master
       is connected, so in practice this is unreachable - but returning a sane
       value beats returning garbage if that ever changes. */
    return 440.0 * std::pow(2.0, (double(midinote) - 69.0) / 12.0);
}

double MTS_RetuningInSemitones(MTSClient*, char, char)
{
    return 0.0;
}

double MTS_RetuningAsRatio(MTSClient*, char, char)
{
    return 1.0;
}

char MTS_FrequencyToNote(MTSClient*, double freq, char)
{
    if (freq <= 0.0)
        return 0;

    const double note = 69.0 + 12.0 * std::log2(freq / 440.0);
    return char(note < 0.0 ? 0 : (note > 127.0 ? 127 : note + 0.5));
}

char MTS_FrequencyToNoteAndChannel(MTSClient* client, double freq, char* midichannel)
{
    if (midichannel != nullptr)
        *midichannel = 0;

    return MTS_FrequencyToNote(client, freq, 0);
}

const char* MTS_GetScaleName(MTSClient*)
{
    return "12-TET";
}

void MTS_ParseMIDIDataU(MTSClient*, const unsigned char*, int)
{
}

void MTS_ParseMIDIData(MTSClient*, const char*, int)
{
}

} /* extern "C" */
