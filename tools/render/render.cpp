// ----------------------------------------------------------------------------
//
//  render.cpp - headless command-line renderer for the aeolus-core engine.
//
//  Uses the embedded resources (BinaryData) exactly like the original plugin.
//  Renders one or more MIDI notes to 16-bit PCM WAV files and reports
//  per-file peak/RMS levels so the output can be verified.
//
//  Usage:
//    aeolus-render [--out <dir>] [--notes <n1,n2,...>] [--on <sec>]
//                  [--tail <sec>] [--stops <all|name,...>]
//                  [--ir <0..N-1>] [--wet <0..1>]
//
//  Copyright (C) 2026 aeolus-core contributors
//  Licensed under GPL-3.0
//
// ----------------------------------------------------------------------------

#include "aeolus/engine.h"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace juce;
AEOLUS_USING_NAMESPACE

namespace
{

struct Options
{
    std::string outDir = "out";
    std::vector<int> notes = { 60 };
    double onSeconds = 3.0;
    double tailSeconds = 4.0;
    std::string stopsFilter = "all";
    std::string configPath;      // empty -> the embedded default_organ.json
    bool listStops = false;
    int ir = 0;
    float wet = 0.25f;
    int blockSize = 512;

    // The master limiter is a feed-forward gain follower with no lookahead, so
    // the first tens of milliseconds of an attack pass through at unity gain
    // and can exceed full scale at volume 1.0 (see docs/HANDOFF.md). Lower this
    // for a render that never clips.
    float volume = 1.0f;

    // Offline (non-realtime) convolution runs the partitioned-FFT blocks
    // synchronously on the calling thread. In realtime mode they are handed to
    // the convolver's worker thread, which only keeps up when the caller
    // renders no faster than realtime -- an offline renderer does not, so the
    // worker falls behind and postconvolve() reuses stale output blocks
    // (audible as choppy/glitchy reverb). Offline is therefore the default;
    // --realtime exists to reproduce the old behaviour.
    bool nonRealtime = true;
};

bool parseNotes (std::string s, Options& opts)
{
    size_t pos = 0;

    while (pos < s.size()) {
        size_t comma = s.find (',', pos);
        const std::string tok = s.substr (pos, comma == std::string::npos ? std::string::npos : comma - pos);
        if (tok.empty())
            return false;

        const int note = std::atoi (tok.c_str());
        if (note < 0 || note > 127)
            return false;

        opts.notes.push_back (note);

        if (comma == std::string::npos)
            break;

        pos = comma + 1;
    }

    return ! opts.notes.empty();
}

class WavWriter
{
public:
    WavWriter() = default;

    bool open (const std::string& path, int numChannels, int sampleRate)
    {
        _channels = numChannels;
        _sampleRate = sampleRate;
        _file = std::fopen (path.c_str(), "wb");

        if (_file == nullptr)
            return false;

        // Placeholder header that we will patch up on close.
        unsigned char hdr[44] = { 0 };
        std::memcpy (hdr, "RIFF", 4);
        std::memcpy (hdr + 8, "WAVE", 4);
        std::memcpy (hdr + 12, "fmt ", 4);
        hdr[16] = 16;                       // fmt chunk size
        hdr[20] = 1; hdr[21] = 0;           // PCM
        hdr[22] = (unsigned char) numChannels;
        hdr[24] = (unsigned char) (sampleRate & 0xFF);
        hdr[25] = (unsigned char) ((sampleRate >> 8) & 0xFF);
        hdr[26] = (unsigned char) ((sampleRate >> 16) & 0xFF);
        hdr[27] = (unsigned char) ((sampleRate >> 24) & 0xFF);
        const int byteRate = numChannels * 2 * sampleRate;
        hdr[28] = (unsigned char) (byteRate & 0xFF);
        hdr[29] = (unsigned char) ((byteRate >> 8) & 0xFF);
        hdr[30] = (unsigned char) ((byteRate >> 16) & 0xFF);
        hdr[31] = (unsigned char) ((byteRate >> 24) & 0xFF);
        hdr[32] = (unsigned char) (numChannels * 2); // block align
        hdr[34] = 16;                       // bits per sample
        std::memcpy (hdr + 36, "data", 4);

        std::fwrite (hdr, 1, 44, _file);
        _dataBytes = 0;
        return true;
    }

    void write (const float* left, const float* right, int numFrames)
    {
        for (int i = 0; i < numFrames; ++i) {
            int16_t l = to16 (left[i]);
            int16_t r = to16 (right[i]);
            std::fwrite (&l, sizeof (int16_t), 1, _file);
            std::fwrite (&r, sizeof (int16_t), 1, _file);

            const double dl = left[i];
            const double dr = right[i];
            if (dl > _peakL) _peakL = dl;
            if (dr > _peakR) _peakR = dr;
            _sumSquares += dl * dl + dr * dr;
            _frames += 1;
        }
        _dataBytes += (size_t) numFrames * 2 * sizeof (int16_t);
    }

    bool close (double& peakL, double& peakR, double& rms)
    {
        if (_file == nullptr)
            return false;

        const unsigned int riffSize = (unsigned int) (36 + _dataBytes);
        std::fseek (_file, 4, SEEK_SET);
        unsigned char b[4];
        b[0] = (unsigned char) (riffSize & 0xFF);
        b[1] = (unsigned char) ((riffSize >> 8) & 0xFF);
        b[2] = (unsigned char) ((riffSize >> 16) & 0xFF);
        b[3] = (unsigned char) ((riffSize >> 24) & 0xFF);
        std::fwrite (b, 1, 4, _file);

        const unsigned int dataSize = (unsigned int) _dataBytes;
        b[0] = (unsigned char) (dataSize & 0xFF);
        b[1] = (unsigned char) ((dataSize >> 8) & 0xFF);
        b[2] = (unsigned char) ((dataSize >> 16) & 0xFF);
        b[3] = (unsigned char) ((dataSize >> 24) & 0xFF);
        std::fseek (_file, 40, SEEK_SET);
        std::fwrite (b, 1, 4, _file);

        std::fclose (_file);
        _file = nullptr;

        peakL = _peakL;
        peakR = _peakR;
        rms = _frames == 0 ? 0.0 : std::sqrt (_sumSquares / (2.0 * (double) _frames));
        return true;
    }

private:
    static int16_t to16 (float v)
    {
        float c = v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v);
        return (int16_t) (c * 32767.0f);
    }

    FILE* _file = nullptr;
    int _channels = 2;
    int _sampleRate = 44100;
    size_t _dataBytes = 0;

    double _peakL = 0.0;
    double _peakR = 0.0;
    double _sumSquares = 0.0;
    size_t _frames = 0;
};

// Stop names carry the footage on a second line ("Open Diapason\n8"), which is
// unusable as a command-line token. Collapse any run of whitespace to a single
// space and lower-case it so --stops "open diapason 8" matches.
std::string normaliseStopName (const std::string& name)
{
    std::string out;
    bool inSpace = false;

    for (char c : name) {
        if (std::isspace (static_cast<unsigned char> (c))) {
            inSpace = true;
            continue;
        }

        if (inSpace && ! out.empty())
            out += ' ';

        inSpace = false;
        out += (char) std::tolower (static_cast<unsigned char> (c));
    }

    return out;
}

void enableAllStops (Engine& engine, const std::string& filter)
{
    for (int d = 0; d < engine.getDivisionCount(); ++d) {
        auto* division = engine.getDivisionByIndex (d);

        for (int i = 0; i < division->getStopsCount(); ++i) {
            Stop& stop = division->getStopByIndex (i);

            bool shouldEnable = (filter == "all");

            if (! shouldEnable) {
                // Comma-separated stop-name filter, matched on the normalised name.
                const std::string stopName = normaliseStopName (stop.getName().toStdString());

                size_t pos = 0;
                while (pos < filter.size()) {
                    size_t comma = filter.find (',', pos);
                    std::string name = filter.substr (pos, comma == std::string::npos ? std::string::npos : comma - pos);

                    if (normaliseStopName (name) == stopName) {
                        shouldEnable = true;
                        break;
                    }

                    if (comma == std::string::npos)
                        break;

                    pos = comma + 1;
                }
            }

            division->enableStop (i, shouldEnable);
        }
    }
}

void renderNote (Engine& engine, const Options& opts, int note)
{
    const int sampleRate = 44100;
    const int onFrames = (int) (opts.onSeconds * sampleRate);
    const int tailFrames = (int) (opts.tailSeconds * sampleRate);
    const int totalFrames = onFrames + tailFrames;
    const int blockSize = opts.blockSize;

    std::vector<float> outL (blockSize, 0.0f);
    std::vector<float> outR (blockSize, 0.0f);

    const std::string path = opts.outDir + "/note_" + std::to_string (note) + ".wav";

    WavWriter writer;
    if (! writer.open (path, 2, sampleRate)) {
        std::fprintf (stderr, "Failed to open output file: %s\n", path.c_str());
        return;
    }

    // A short pre-roll accelerates the volume ramp (from 0 to the set volume).
    const int preRollFrames = std::min (sampleRate, 512);

    int remaining = preRollFrames;
    while (remaining > 0) {
        const int n = std::min (blockSize, remaining);
        std::memset (outL.data(), 0, (size_t) n * sizeof (float));
        std::memset (outR.data(), 0, (size_t) n * sizeof (float));
        engine.process (outL.data(), outR.data(), n, opts.nonRealtime);
        remaining -= n;
    }

    // Silence the pre-roll (it may contain the initial convolution transient).
    engine.allNotesOff();
    engine.noteOn (note, 1);   // MIDI channel 1 (channel 0 would skip the keys state)

    int played = 0;

    while (played < onFrames) {
        const int n = std::min (blockSize, onFrames - played);
        engine.process (outL.data(), outR.data(), n, opts.nonRealtime);
        writer.write (outL.data(), outR.data(), n);
        played += n;
    }

    engine.noteOff (note, 1);

    remaining = tailFrames;
    while (remaining > 0) {
        const int n = std::min (blockSize, remaining);
        engine.process (outL.data(), outR.data(), n, opts.nonRealtime);
        writer.write (outL.data(), outR.data(), n);
        remaining -= n;
    }

    double peakL, peakR, rms;
    writer.close (peakL, peakR, rms);

    std::printf ("note %-3d -> %-24s peak L %7.4f R %7.4f  rms %7.4f\n",
                 note, path.c_str(), peakL, peakR, rms);
}

} // namespace

int main (int argc, char** argv)
{
    Options opts;

    for (int i = 1; i < argc; ++i) {
        const std::string arg (argv[i]);

        if (arg == "--out" && i + 1 < argc) {
            opts.outDir = argv[++i];
        } else if (arg == "--notes" && i + 1 < argc) {
            opts.notes.clear();
            if (! parseNotes (argv[++i], opts)) {
                std::fprintf (stderr, "Invalid --notes value\n");
                return 1;
            }
        } else if (arg == "--on" && i + 1 < argc) {
            opts.onSeconds = std::atof (argv[++i]);
        } else if (arg == "--tail" && i + 1 < argc) {
            opts.tailSeconds = std::atof (argv[++i]);
        } else if (arg == "--stops" && i + 1 < argc) {
            opts.stopsFilter = argv[++i];
        } else if (arg == "--ir" && i + 1 < argc) {
            opts.ir = std::atoi (argv[++i]);
        } else if (arg == "--wet" && i + 1 < argc) {
            opts.wet = (float) std::atof (argv[++i]);
        } else if (arg == "--block" && i + 1 < argc) {
            opts.blockSize = std::atoi (argv[++i]);
        } else if (arg == "--config" && i + 1 < argc) {
            opts.configPath = argv[++i];
        } else if (arg == "--volume" && i + 1 < argc) {
            opts.volume = (float) std::atof (argv[++i]);
        } else if (arg == "--list-stops") {
            opts.listStops = true;
        } else if (arg == "--realtime") {
            opts.nonRealtime = false;
        } else if (arg == "--help" || arg == "-h") {
            std::printf ("Usage: aeolus-render [--out <dir>] [--notes <n1,n2,...>]"
                         " [--on <sec>] [--tail <sec>] [--stops <all|name,...>]"
                         " [--ir <0..N-1>] [--wet <0..1>] [--block <n>]"
                         " [--volume <0..1>] [--config <organ_config.json>]"
                         " [--list-stops] [--realtime]\n"
                         "  --config     load a custom organ config instead of the embedded one\n"
                         "  --list-stops print the stop names accepted by --stops, then exit\n"
                         "  --realtime   hand convolution blocks to the worker thread"
                         " (glitches when rendering faster than realtime)\n");
            return 0;
        } else {
            std::fprintf (stderr, "Unknown argument: %s\n", arg.c_str());
            return 1;
        }
    }

    // The config lookup has to be redirected before anything touches the
    // EngineGlobal singleton, which is what reads it.
    if (! opts.configPath.empty()) {
        const File configFile (String (opts.configPath));

        if (! configFile.existsAsFile()) {
            std::fprintf (stderr, "Config file not found: %s\n", opts.configPath.c_str());
            return 1;
        }

        setCustomOrganConfigFile (configFile);
        std::printf ("Using organ config: %s\n", opts.configPath.c_str());
    }

    // Create the engine (this also loads all stops and IRs from the
    // embedded resources via the EngineGlobal singleton).
    EngineGlobal* g = EngineGlobal::getInstance();
    ignoreUnused (g);

    std::printf ("Stops loaded: %d\n", g->getStopsCount());

    Engine engine;
    engine.prepareToPlay (44100.0f, 512);
    engine.enableLimiter (true);
    engine.setVolume (opts.volume);    // the engine default is 0 -> silence
    engine.setReverbIR (opts.ir);
    engine.setReverbWet (opts.wet);

    std::printf ("Stops loaded: %d | IR: %d | wet: %.2f\n",
                 g->getStopsCount(), engine.getReverbIR(), opts.wet);

    if (opts.listStops) {
        for (int d = 0; d < engine.getDivisionCount(); ++d) {
            auto* division = engine.getDivisionByIndex (d);
            std::printf ("%s:\n", division->getName().toStdString().c_str());

            for (int i = 0; i < division->getStopsCount(); ++i)
                std::printf ("  %s\n",
                             normaliseStopName (division->getStopByIndex (i).getName().toStdString()).c_str());
        }

        return 0;
    }

    enableAllStops (engine, opts.stopsFilter);

    #if defined(_WIN32)
    std::string mk ("if not exist \"");
    mk += opts.outDir;
    mk += "\" mkdir \"";
    mk += opts.outDir;
    mk += "\"";
    std::system (mk.c_str());
    #else
    {
        std::string mk = "mkdir -p '" + opts.outDir + "'";
        std::system (mk.c_str());
    }
    #endif

    for (int note : opts.notes)
        renderNote (engine, opts, note);

    return 0;
}