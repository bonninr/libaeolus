/*
 *  aeolus_c_api.cpp - implementation of the plain C API.
 *
 *  Wraps the Engine class and the EngineGlobal singleton behind an opaque
 *  handle. The context callbacks into JUCE shim types internally, but the
 *  exposed surface is clean `extern "C"` - the WASM build will link this
 *  instead of a C++ engine consumer.
 *
 *  Copyright (C) 2026 aeolus-core contributors
 *  Licensed under GPL-3.0
 */

#include "aeolus_c_api.h"

#include "aeolus/engine.h"
#include "aeolus/globals.h"

#include <cstring>
#include <string>
#include <vector>

using namespace juce;
AEOLUS_USING_NAMESPACE

namespace
{

const char* const versionString = "aeolus-core 0.1";

// Engine::processMIDIMessage hands note events to its MidiKeyboardState and
// expects the host to be listening - that is how the plugin's PluginProcessor
// turns them into engine calls. This does the same thing for C hosts.
struct AeolusImpl : public juce::MidiKeyboardStateListener
{
    Engine engine;
    std::string nameCache[3];

    // Passed to Engine::process as isNonRealtime. Synchronous by default: it is
    // correct everywhere, whereas the worker-thread path is only safe when the
    // caller is genuinely realtime (see aeolus_set_synchronous_convolution).
    bool synchronousConvolution = true;

    std::vector<float> scratchL;
    std::vector<float> scratchR;

    AeolusImpl()
    {
        engine.getMidiKeyboardState().addListener (this);
    }

    ~AeolusImpl() override
    {
        engine.getMidiKeyboardState().removeListener (this);
    }

    void handleNoteOn (juce::MidiKeyboardState*, int midiChannel, int midiNoteNumber, float) override
    {
        engine.noteOn (midiNoteNumber, midiChannel);
    }

    void handleNoteOff (juce::MidiKeyboardState*, int midiChannel, int midiNoteNumber, float) override
    {
        engine.noteOff (midiNoteNumber, midiChannel);
    }
};

const char* holdName (AeolusImpl* ctx, int slot, const String& name)
{
    ctx->nameCache[slot] = name.toStdString();
    return ctx->nameCache[slot].c_str();
}

} // namespace

namespace AeolusDetail
{
inline AeolusImpl* implOf (AeolusContext* ctx)
{
    return reinterpret_cast<AeolusImpl*> (ctx);
}
} // namespace AeolusDetail

extern "C" {

AeolusContext* aeolus_create (int sampleRate, int blockSize)
{
    // Load context / embedded resources first.
    EngineGlobal::getInstance();

    auto* ctx = reinterpret_cast<AeolusContext*> (new AeolusImpl());
    auto* impl = AeolusDetail::implOf (ctx);
    impl->engine.prepareToPlay ((float) sampleRate, jmax (16, blockSize));
    impl->engine.enableLimiter (true);
    impl->engine.setVolume (1.0f);   // the default volume is 0 -> silence
    return ctx;
}

void aeolus_destroy (AeolusContext* ctx)
{
    delete AeolusDetail::implOf (ctx);
}

const char* aeolus_version (void) { return versionString; }

int aeolus_get_stop_count (AeolusContext* ctx)
{
    if (ctx == nullptr)
        return 0;

    return EngineGlobal::getInstance()->getStopsCount();
}

int aeolus_get_division_count (AeolusContext* ctx)
{
    if (ctx == nullptr)
        return 0;

    return AeolusDetail::implOf (ctx)->engine.getDivisionCount();
}

const char* aeolus_get_division_name (AeolusContext* ctx, int division)
{
    if (ctx == nullptr)
        return "";

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return "";

    return holdName (impl, 0, impl->engine.getDivisionByIndex (division)->getName());
}

int aeolus_get_stops_in_division (AeolusContext* ctx, int division)
{
    if (ctx == nullptr)
        return 0;

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return 0;

    return impl->engine.getDivisionByIndex (division)->getStopsCount();
}

const char* aeolus_get_stop_name (AeolusContext* ctx, int division, int stop)
{
    if (ctx == nullptr)
        return "";

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return "";

    auto* div = impl->engine.getDivisionByIndex (division);

    if (stop < 0 || stop >= div->getStopsCount())
        return "";

    return holdName (impl, 1, div->getStopByIndex (stop).getName());
}

int aeolus_enable_stop (AeolusContext* ctx, int division, int stop, int enable)
{
    if (ctx == nullptr)
        return 0;

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return 0;

    auto* div = impl->engine.getDivisionByIndex (division);

    if (stop < 0 || stop >= div->getStopsCount())
        return 0;

    div->enableStop (stop, enable != 0);
    return 1;
}

int aeolus_is_stop_enabled (AeolusContext* ctx, int division, int stop)
{
    if (ctx == nullptr)
        return 0;

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return 0;

    auto* div = impl->engine.getDivisionByIndex (division);

    if (stop < 0 || stop >= div->getStopsCount())
        return 0;

    return div->isStopEnabled (stop) ? 1 : 0;
}

int aeolus_get_stop_type (AeolusContext* ctx, int division, int stop)
{
    if (ctx == nullptr)
        return AEOLUS_STOP_UNKNOWN;

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return AEOLUS_STOP_UNKNOWN;

    auto* div = impl->engine.getDivisionByIndex (division);

    if (stop < 0 || stop >= div->getStopsCount())
        return AEOLUS_STOP_UNKNOWN;

    switch (div->getStopByIndex (stop).getType()) {
        case Stop::Type::Principal: return AEOLUS_STOP_PRINCIPAL;
        case Stop::Type::Flute:     return AEOLUS_STOP_FLUTE;
        case Stop::Type::Reed:      return AEOLUS_STOP_REED;
        case Stop::Type::String:    return AEOLUS_STOP_STRING;
        default:                    return AEOLUS_STOP_UNKNOWN;
    }
}

int aeolus_get_division_midi_mask (AeolusContext* ctx, int division)
{
    if (ctx == nullptr)
        return 0;

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return 0;

    return impl->engine.getDivisionByIndex (division)->getMIDIChannelsMask();
}

void aeolus_set_division_midi_mask (AeolusContext* ctx, int division, int mask)
{
    if (ctx == nullptr)
        return;

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return;

    impl->engine.getDivisionByIndex (division)->setMIDIChannelsMask (mask);
}

int aeolus_division_has_tremulant (AeolusContext* ctx, int division)
{
    if (ctx == nullptr)
        return 0;

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return 0;

    return impl->engine.getDivisionByIndex (division)->hasTremulant() ? 1 : 0;
}

void aeolus_set_division_tremulant (AeolusContext* ctx, int division, int enabled)
{
    if (ctx == nullptr)
        return;

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return;

    impl->engine.getDivisionByIndex (division)->setTremulantEnabled (enabled != 0);
}

int aeolus_enable_all_stops (AeolusContext* ctx, int enable)
{
    if (ctx == nullptr)
        return 0;

    auto* impl = AeolusDetail::implOf (ctx);

    for (int d = 0; d < impl->engine.getDivisionCount(); ++d) {
        auto* div = impl->engine.getDivisionByIndex (d);

        for (int i = 0; i < div->getStopsCount(); ++i)
            div->enableStop (i, enable != 0);
    }

    return 1;
}

void aeolus_note_on (AeolusContext* ctx, int note, int midiChannel)
{
    if (ctx != nullptr)
        AeolusDetail::implOf (ctx)->engine.noteOn (note, midiChannel);
}

void aeolus_note_off (AeolusContext* ctx, int note, int midiChannel)
{
    if (ctx != nullptr)
        AeolusDetail::implOf (ctx)->engine.noteOff (note, midiChannel);
}

void aeolus_all_notes_off (AeolusContext* ctx)
{
    if (ctx != nullptr)
        AeolusDetail::implOf (ctx)->engine.allNotesOff();
}

namespace
{

// Union of every stop's key range in a division, drawn or not.
bool divisionCompass (AeolusContext* ctx, int division, int& minNote, int& maxNote)
{
    minNote = -1;
    maxNote = -1;

    if (ctx == nullptr)
        return false;

    auto* impl = AeolusDetail::implOf (ctx);

    if (division < 0 || division >= impl->engine.getDivisionCount())
        return false;

    auto* div = impl->engine.getDivisionByIndex (division);

    for (int i = 0; i < div->getStopsCount(); ++i) {
        const auto range = div->getStopByIndex (i).getKeyRange();

        if (minNote < 0 || minNote > range.getStart())
            minNote = range.getStart();

        if (maxNote < 0 || maxNote < range.getEnd() - 1)
            maxNote = range.getEnd() - 1;
    }

    return minNote >= 0;
}

} // namespace

int aeolus_get_division_note_min (AeolusContext* ctx, int division)
{
    int lo, hi;
    divisionCompass (ctx, division, lo, hi);
    return lo;
}

int aeolus_get_division_note_max (AeolusContext* ctx, int division)
{
    int lo, hi;
    divisionCompass (ctx, division, lo, hi);
    return hi;
}

void aeolus_process_midi (AeolusContext* ctx, int status, int data1, int data2)
{
    if (ctx == nullptr)
        return;

    AeolusDetail::implOf (ctx)->engine.processMIDIMessage (MidiMessage (status, data1, data2));
}

int aeolus_get_voice_count (AeolusContext* ctx)
{
    return ctx == nullptr ? 0 : AeolusDetail::implOf (ctx)->engine.getVoiceCount();
}

void aeolus_set_volume (AeolusContext* ctx, float volume)
{
    if (ctx != nullptr)
        AeolusDetail::implOf (ctx)->engine.setVolume (volume);
}

void aeolus_enable_limiter (AeolusContext* ctx, int enabled)
{
    if (ctx != nullptr)
        AeolusDetail::implOf (ctx)->engine.enableLimiter (enabled != 0);
}

void aeolus_set_reverb_type (AeolusContext* ctx, int type)
{
    if (ctx == nullptr)
        return;

    const auto selected = type == AEOLUS_REVERB_ALGORITHMIC
                            ? Engine::ReverbType::Algorithmic
                            : Engine::ReverbType::Convolution;

    AeolusDetail::implOf (ctx)->engine.setReverbType (selected);
}

int aeolus_get_reverb_type (AeolusContext* ctx)
{
    if (ctx == nullptr)
        return AEOLUS_REVERB_CONVOLUTION;

    return (int) AeolusDetail::implOf (ctx)->engine.getReverbType();
}

void aeolus_set_reverb_params (AeolusContext* ctx, float room_size, float damping, float width)
{
    if (ctx == nullptr)
        return;

    dsp::SimpleReverb::Params params;
    params.roomSize = room_size;
    params.damping = damping;
    params.width = width;

    AeolusDetail::implOf (ctx)->engine.setReverbParams (params);
}

float aeolus_get_reverb_length (AeolusContext* ctx)
{
    return ctx == nullptr ? 0.0f : AeolusDetail::implOf (ctx)->engine.getReverbLengthInSeconds();
}

void aeolus_set_reverb_ir (AeolusContext* ctx, int num)
{
    if (ctx != nullptr)
        AeolusDetail::implOf (ctx)->engine.setReverbIR (num);
}

int aeolus_get_reverb_ir (AeolusContext* ctx)
{
    return ctx == nullptr ? -1 : AeolusDetail::implOf (ctx)->engine.getReverbIR();
}

int aeolus_get_reverb_ir_count (void)
{
    // The IR table is what setReverbIR() indexes into, so ask it directly
    // rather than counting embedded .wav resources.
    return (int) EngineGlobal::getInstance()->getIRs().size();
}

const char* aeolus_get_reverb_ir_name (AeolusContext* ctx, int num)
{
    if (ctx == nullptr)
        return "";

    const auto& irs = EngineGlobal::getInstance()->getIRs();

    if (num < 0 || num >= (int) irs.size())
        return "";

    return holdName (AeolusDetail::implOf (ctx), 2, irs[(size_t) num].name);
}

void aeolus_set_reverb_wet (AeolusContext* ctx, float wet)
{
    if (ctx != nullptr)
        AeolusDetail::implOf (ctx)->engine.setReverbWet (wet);
}

void aeolus_set_synchronous_convolution (AeolusContext* ctx, int synchronous)
{
    if (ctx != nullptr)
        AeolusDetail::implOf (ctx)->synchronousConvolution = (synchronous != 0);
}

int aeolus_get_synchronous_convolution (AeolusContext* ctx)
{
    return ctx == nullptr ? 0 : (AeolusDetail::implOf (ctx)->synchronousConvolution ? 1 : 0);
}

void aeolus_process (AeolusContext* ctx, float* outLeft, float* outRight, int numFrames)
{
    if (ctx == nullptr || outLeft == nullptr || outRight == nullptr || numFrames <= 0)
        return;

    auto* impl = AeolusDetail::implOf (ctx);
    impl->engine.process (outLeft, outRight, numFrames, impl->synchronousConvolution);
}

void aeolus_process_interleaved (AeolusContext* ctx, float* out, int numFrames)
{
    if (ctx == nullptr || out == nullptr || numFrames <= 0)
        return;

    auto* impl = AeolusDetail::implOf (ctx);

    if ((int) impl->scratchL.size() < numFrames) {
        impl->scratchL.resize ((size_t) numFrames);
        impl->scratchR.resize ((size_t) numFrames);
    }

    float* l = impl->scratchL.data();
    float* r = impl->scratchR.data();

    impl->engine.process (l, r, numFrames, impl->synchronousConvolution);

    for (int i = 0; i < numFrames; ++i) {
        out[2 * i]     = l[i];
        out[2 * i + 1] = r[i];
    }
}

} // extern "C"