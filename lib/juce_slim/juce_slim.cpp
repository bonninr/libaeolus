// ----------------------------------------------------------------------------
//
//  juce_slim.cpp - implementations for the minimal JUCE shim.
//
//  Copyright (C) 2026 aeolus-core contributors
//  Licensed under GPL-3.0
//
// ----------------------------------------------------------------------------

#include "juce_slim/juce_slim.h"

#include <fstream>
#include <vector>

#if AEOLUS_NO_STD_FILESYSTEM
  // Path handling without <filesystem>: see aeolus_config.h.
  #include <climits>
  #include <sys/stat.h>
  #include <unistd.h>

  #ifndef PATH_MAX
    #define PATH_MAX 256
  #endif
#else
  #include <filesystem>
  namespace fs = std::filesystem;
#endif

namespace juce
{

//==============================================================================
// DynamicObject

var DynamicObject::_void;

void DynamicObject::setProperty (const String& name, const var& value)
{
    _props[name] = value;
}

void DynamicObject::setProperty (const String& name, var&& value)
{
    _props[name] = std::move (value);
}

bool DynamicObject::hasProperty (const String& name) const
{
    return _props.find (name) != _props.end();
}

const var& DynamicObject::getProperty (const String& name) const
{
    auto it = _props.find (name);
    if (it == _props.end())
        return _void;
    return it->second;
}

const var& DynamicObject::getProperty (const String& name, const var& defaultValue) const
{
    auto it = _props.find (name);
    if (it == _props.end())
        return defaultValue;
    return it->second;
}

//==============================================================================
// JSON parser (recursive descent)

namespace detail
{

struct JsonParser
{
    const char* p = nullptr;
    const char* end = nullptr;

    bool skipWs()
    {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
            ++p;
        return p < end;
    }

    bool eat (char c)
    {
        if (p < end && *p == c) {
            ++p;
            return true;
        }
        return false;
    }

    var parseValue()
    {
        if (! skipWs())
            return var();

        switch (*p) {
            case '{': return parseObject();
            case '[': return parseArray();
            case '"': return parseString();
            case 't': return parseLiteral ("true", var (true));
            case 'f': return parseLiteral ("false", var (false));
            case 'n': return parseLiteral ("null", var());
            default:  return parseNumber();
        }
    }

    var parseObject()
    {
        auto* obj = new DynamicObject();
        ++p; // consume '{'

        if (! skipWs() || *p == '}')
            return var (obj); // empty object

        for (;;) {
            if (! skipWs() || *p != '"')
                break;

            const var key = parseString();
            if (! skipWs() || ! eat (':'))
                break;

            const var value = parseValue();
            obj->setProperty (key.toString(), value);

            if (! skipWs())
                break;

            if (*p == ',') {
                ++p;
                continue;
            }

            if (*p == '}') {
                ++p;
                break;
            }

            break;
        }

        return var (obj);
    }

    var parseArray()
    {
        Array<var> arr;
        ++p; // consume '['

        if (! skipWs() || *p == ']')
            return var (std::move (arr));

        for (;;) {
            arr.add (parseValue());

            if (! skipWs())
                break;

            if (*p == ',') {
                ++p;
                continue;
            }

            if (*p == ']') {
                ++p;
                break;
            }

            break;
        }

        return var (std::move (arr));
    }

    var parseString()
    {
        std::string out;
        ++p; // consume '"'

        while (p < end) {
            const char c = *p++;

            if (c == '"')
                break;

            if (c == '\\') {
                if (p >= end)
                    break;

                const char e = *p++;

                switch (e) {
                    case '"':  out += '"';  break;
                    case '\\': out += '\\'; break;
                    case '/':  out += '/';  break;
                    case 'b':  out += '\b'; break;
                    case 'f':  out += '\f'; break;
                    case 'n':  out += '\n'; break;
                    case 'r':  out += '\r'; break;
                    case 't':  out += '\t'; break;
                    case 'u': {
                        if (end - p < 4) break;
                        unsigned int code = 0;
                        for (int i = 0; i < 4; ++i) {
                            code <<= 4;
                            const char h = *p++;
                            code |= hexDigit (h);
                        }
                        appendUtf8 (out, code);
                        break;
                    }
                    default: break;
                }
            } else {
                out += c;
            }
        }

        return var (String (out));
    }

    var parseNumber()
    {
        const char* start = p;

        if (p < end && (*p == '-' || *p == '+'))
            ++p;

        while (p < end && std::isdigit ((unsigned char) *p))
            ++p;

        bool isFloating = false;

        if (p < end && *p == '.') {
            isFloating = true;
            ++p;
            while (p < end && std::isdigit ((unsigned char) *p))
                ++p;
        }

        if (p < end && (*p == 'e' || *p == 'E')) {
            isFloating = true;
            ++p;
            if (p < end && (*p == '+' || *p == '-'))
                ++p;
            while (p < end && std::isdigit ((unsigned char) *p))
                ++p;
        }

        const std::string token (start, (size_t) (p - start));

        if (isFloating)
            return var (std::strtod (token.c_str(), nullptr));
        else
            return var ((int64) std::strtoll (token.c_str(), nullptr, 10));
    }

    var parseLiteral (const char* lit, var value)
    {
        const size_t len = std::strlen (lit);

        if ((size_t) (end - p) >= len && std::strncmp (p, lit, len) == 0) {
            p += len;
            return value;
        }

        return var();
    }

    static unsigned hexDigit (char c)
    {
        if (c >= '0' && c <= '9') return (unsigned) (c - '0');
        if (c >= 'a' && c <= 'f') return (unsigned) (c - 'a' + 10);
        if (c >= 'A' && c <= 'F') return (unsigned) (c - 'A' + 10);
        return 0;
    }

    static void appendUtf8 (std::string& out, unsigned int code)
    {
        if (code <= 0x7F) {
            out += (char) code;
        } else if (code <= 0x7FF) {
            out += (char) (0xC0 | (code >> 6));
            out += (char) (0x80 | (code & 0x3F));
        } else {
            out += (char) (0xE0 | (code >> 12));
            out += (char) (0x80 | ((code >> 6) & 0x3F));
            out += (char) (0x80 | (code & 0x3F));
        }
    }
};

} // namespace detail

var JSON::parse (InputStream& stream)
{
    std::string text;

    char buffer[4096];

    while (! stream.isExhausted()) {
        const int n = stream.read (buffer, (int) sizeof (buffer));
        if (n <= 0)
            break;
        text.append (buffer, (size_t) n);
    }

    detail::JsonParser parser;
    parser.p = text.c_str();
    parser.end = text.c_str() + text.size();

    return parser.parseValue();
}

//==============================================================================
// File

#if AEOLUS_NO_STD_FILESYSTEM

// POSIX and plain string handling instead of std::filesystem. See
// aeolus_config.h: on ESP-IDF, touching <filesystem> pulls libstdc++'s
// directory support, which drags libnosys's opendir/readdir/mkdir/getcwd into
// the link - and those clash with ESP-IDF's own VFS definitions of the same
// symbols. Nothing here needs more than stat and a search for the last slash.

namespace {

constexpr char kSeparator = '/';

std::string::size_type lastSeparator (const std::string& p)
{
    return p.find_last_of ("/\\");
}

bool statMode (const std::string& path, mode_t& mode)
{
    struct stat st {};

    if (path.empty() || ::stat (path.c_str(), &st) != 0)
        return false;

    mode = st.st_mode;
    return true;
}

} // namespace

File File::getCurrentWorkingDirectory()
{
    char buffer[PATH_MAX];

    if (::getcwd (buffer, sizeof (buffer)) != nullptr)
        return File (std::string (buffer));

    return File (std::string ("/"));
}

File File::getChildFile (const String& child) const
{
    const std::string c = child.toStdString();

    if (_path.empty())
        return File (c);

    if (! c.empty() && (c.front() == '/' || c.front() == '\\'))
        return File (c);   // already absolute

    std::string joined = _path;
    if (joined.back() != '/' && joined.back() != '\\')
        joined += kSeparator;

    return File (joined + c);
}

File File::getParentDirectory() const
{
    const auto slash = lastSeparator (_path);

    if (slash == std::string::npos)
        return File (std::string());

    return File (_path.substr (0, slash == 0 ? 1 : slash));
}

String File::getFileName() const
{
    const auto slash = lastSeparator (_path);
    return String (slash == std::string::npos ? _path : _path.substr (slash + 1));
}

String File::getFileNameWithoutExtension() const
{
    const std::string name = getFileName().toStdString();
    const auto dot = name.find_last_of ('.');

    // A leading dot is part of the name, not an extension.
    return String (dot == std::string::npos || dot == 0 ? name : name.substr (0, dot));
}

String File::getFileExtension() const
{
    const std::string name = getFileName().toStdString();
    const auto dot = name.find_last_of ('.');

    return String (dot == std::string::npos || dot == 0 ? std::string() : name.substr (dot));
}

String File::getFullPathName() const
{
    return String (_path);
}

bool File::exists() const
{
    mode_t mode {};
    return statMode (_path, mode);
}

bool File::existsAsFile() const
{
    mode_t mode {};
    return statMode (_path, mode) && S_ISREG (mode);
}

bool File::isDirectory() const
{
    mode_t mode {};
    return statMode (_path, mode) && S_ISDIR (mode);
}

#else

File File::getCurrentWorkingDirectory()
{
    return File (fs::current_path().string());
}

File File::getChildFile (const String& child) const
{
    return File ((fs::path (_path) / child.toStdString()).string());
}

File File::getParentDirectory() const
{
    return File (fs::path (_path).parent_path().string());
}

String File::getFileName() const
{
    return String (fs::path (_path).filename().string());
}

String File::getFileNameWithoutExtension() const
{
    return String (fs::path (_path).stem().string());
}

String File::getFileExtension() const
{
    return String (fs::path (_path).extension().string());
}

String File::getFullPathName() const
{
    return String (_path);
}

bool File::exists() const
{
    return ! _path.empty() && fs::exists (fs::path (_path));
}

bool File::existsAsFile() const
{
    return ! _path.empty() && fs::is_regular_file (fs::path (_path));
}

bool File::isDirectory() const
{
    return ! _path.empty() && fs::is_directory (fs::path (_path));
}

#endif

//==============================================================================
// FileInputStream / FileOutputStream

struct FileInputStream::Impl
{
    FILE* f = nullptr;
    int64 length = 0;
};

FileInputStream::FileInputStream (const File& file)
    : d (std::make_unique<Impl>())
{
    d->f = std::fopen (file.getPath().c_str(), "rb");

    if (d->f != nullptr) {
        std::fseek (d->f, 0, SEEK_END);
        d->length = std::ftell (d->f);
        std::fseek (d->f, 0, SEEK_SET);
    }
}

FileInputStream::~FileInputStream()
{
    if (d->f != nullptr)
        std::fclose (d->f);
}

int FileInputStream::read (void* dst, int numBytes)
{
    if (d->f == nullptr)
        return 0;

    const size_t n = std::fread (dst, 1, (size_t) numBytes, d->f);
    return (int) n;
}

bool FileInputStream::isExhausted() const
{
    if (d->f == nullptr)
        return true;

    return getPosition() >= d->length;
}

int64 FileInputStream::getPosition() const
{
    if (d->f == nullptr)
        return 0;

    return std::ftell (d->f);
}

int64 FileInputStream::getTotalLength() const
{
    return d->length;
}

struct FileOutputStream::Impl
{
    FILE* f = nullptr;
};

FileOutputStream::FileOutputStream (const File& file)
    : d (std::make_unique<Impl>())
{
    d->f = std::fopen (file.getPath().c_str(), "wb");
}

FileOutputStream::~FileOutputStream()
{
    if (d->f != nullptr)
        std::fclose (d->f);
}

bool FileOutputStream::write (const void* src, int numBytes)
{
    if (d->f == nullptr)
        return false;

    return std::fwrite (src, 1, (size_t) numBytes, d->f) == (size_t) numBytes;
}

//==============================================================================
// WAV reader for impulse responses

namespace
{

struct WavData
{
    bool ok = false;
    int channels = 0;
    int sampleRate = 0;
    std::vector<float> samples; // interleaved
};

WavData parseWavBytes (const char* data, size_t size)
{
    WavData result;

    if (data == nullptr || size < 12)
        return result;

    if (std::memcmp (data, "RIFF", 4) != 0 || std::memcmp (data + 8, "WAVE", 4) != 0)
        return result;

    size_t pos = 12;
    int audioFormat = 0;
    int bitsPerSample = 0;
    bool haveData = false;
    std::vector<char> raw;

    while (pos + 8 <= size) {
        const std::string id (data + pos, 4);
        const unsigned char* hdr = reinterpret_cast<const unsigned char*> (data + pos + 4);
        const int chunkSize = (int) (hdr[0] | (hdr[1] << 8) | (hdr[2] << 16) | ((unsigned) hdr[3] << 24));
        pos += 8;

        if (id == "fmt " && chunkSize >= 16 && pos + 16 <= size) {
            const unsigned char* fmt = reinterpret_cast<const unsigned char*> (data + pos);
            audioFormat  = fmt[0] | (fmt[1] << 8);
            result.channels = fmt[2] | (fmt[3] << 8);
            result.sampleRate = (int) (fmt[4] | (fmt[5] << 8) | (fmt[6] << 16) | ((unsigned) fmt[7] << 24));
            bitsPerSample = fmt[14] | (fmt[15] << 8);
        } else if (id == "data" && pos + chunkSize <= size) {
            raw.assign (data + pos, data + pos + chunkSize);
            haveData = true;
        }

        pos += (size_t) chunkSize;

        if (chunkSize % 2 != 0)
            ++pos;
    }

    if (! haveData || result.channels <= 0 || bitsPerSample <= 0)
        return result;

    const size_t numFrames = (size_t) raw.size() * 8 / (size_t) (result.channels * bitsPerSample);

    result.samples.reserve (numFrames * (size_t) result.channels);

    if (audioFormat == 1) { // PCM
        if (bitsPerSample == 16) {
            const int16_t* p = reinterpret_cast<const int16_t*> (raw.data());
            for (size_t i = 0; i < numFrames * (size_t) result.channels; ++i)
                result.samples.push_back ((float) p[i] / 32768.0f);
        } else if (bitsPerSample == 24) {
            for (size_t i = 0; i < numFrames * (size_t) result.channels; ++i) {
                const unsigned char* b = reinterpret_cast<const unsigned char*> (raw.data()) + i * 3;
                const int32_t v = (int32_t) (b[0] | (b[1] << 8) | (b[2] << 16));
                result.samples.push_back ((float) v / 8388608.0f);
            }
        } else if (bitsPerSample == 32) {
            const int32_t* p = reinterpret_cast<const int32_t*> (raw.data());
            for (size_t i = 0; i < numFrames * (size_t) result.channels; ++i)
                result.samples.push_back ((float) p[i] / 2147483648.0f);
        } else if (bitsPerSample == 8) {
            for (size_t i = 0; i < numFrames * (size_t) result.channels; ++i) {
                const float v = ((float) ((unsigned char) raw[i]) - 128.0f) / 128.0f;
                result.samples.push_back (v);
            }
        } else {
            return result;
        }
    } else if (audioFormat == 3) { // IEEE float
        const float* p = reinterpret_cast<const float*> (raw.data());
        for (size_t i = 0; i < numFrames * (size_t) result.channels; ++i)
            result.samples.push_back (p[i]);
    } else {
        return result;
    }

    result.ok = true;
    return result;
}

WavData parseWavFile (const std::string& path)
{
    std::ifstream file (path, std::ios::binary);

    if (! file.is_open())
        return WavData();

    file.seekg (0, std::ios::end);
    const auto length = file.tellg();
    file.seekg (0, std::ios::beg);

    if (length <= 0)
        return WavData();

    std::vector<char> buffer ((size_t) length);
    file.read (buffer.data(), length);

    return parseWavBytes (buffer.data(), buffer.size());
}

} // namespace

//==============================================================================
// Headless resource accessor used by EngineGlobal::loadIRs

namespace
{

bool wavDataToBuffer (const WavData& wav, AudioBuffer<float>& buffer,
                      int startOffset, float gain)
{
    if (! wav.ok || wav.channels <= 0)
        return false;

    const int numChannels = wav.channels;
    const int64 numFrames = (int64) (wav.samples.size() / (size_t) numChannels);
    const int64 offset = (int64) startOffset;

    if (numFrames <= offset)
        return false;

    const int outFrames = (int) (numFrames - offset);

    buffer.setSize (numChannels, outFrames);

    for (int ch = 0; ch < numChannels; ++ch) {
        float* out = buffer.getWritePointer (ch);

        for (int i = 0; i < outFrames; ++i)
            out[i] = wav.samples[(size_t) ((offset + i) * numChannels + ch)] * gain;
    }

    return true;
}

} // namespace

bool readWavFileIntoBuffer (const File& file, AudioBuffer<float>& buffer,
                            int startOffset, float gain)
{
    return wavDataToBuffer (parseWavFile (file.getPath()), buffer, startOffset, gain);
}

bool readWavFileIntoBuffer (const char* data, size_t size, AudioBuffer<float>& buffer,
                            int startOffset, float gain)
{
    return wavDataToBuffer (parseWavBytes (data, size), buffer, startOffset, gain);
}

//==============================================================================
// Directory iteration

File File::getSpecialLocation (SpecialLocationType)
{
    // Headless: point at $HOME/Documents (typically does not exist, which
    // makes Model::loadExternalPipes a no-op unless the user provides files).
    const char* home = std::getenv ("HOME");

    if (home != nullptr)
        return File (std::string (home) + "/Documents");

    return File (std::string());
}

#if AEOLUS_NO_STD_FILESYSTEM

// An empty range. See aeolus_config.h: instantiating the real iterator drags
// libnosys's opendir/readdir into the link, which collides with ESP-IDF's VFS.

RangedDirectoryIterator::RangedDirectoryIterator (const File&, bool recurse)
    : _recurse (recurse)
{
}

DirectoryEntry RangedDirectoryIterator::operator*() const
{
    return DirectoryEntry (File (std::string()));
}

RangedDirectoryIterator& RangedDirectoryIterator::operator++()
{
    return *this;
}

bool RangedDirectoryIterator::operator!= (const RangedDirectoryIterator&) const noexcept
{
    return false;   // begin() == end(), so range-for never enters the body
}

#else

RangedDirectoryIterator::RangedDirectoryIterator (const File& directory, bool recurse)
    : _recurse (recurse)
{
    std::error_code ec;

    if (! directory.exists() || ! directory.isDirectory())
        return;

    _it = fs::recursive_directory_iterator (fs::path (directory.getPath()),
                                            fs::directory_options::skip_permission_denied, ec);
}

DirectoryEntry RangedDirectoryIterator::operator*() const
{
    return DirectoryEntry (File (fs::path (*_it).string()));
}

RangedDirectoryIterator& RangedDirectoryIterator::operator++()
{
    if (! _recurse && _it->is_directory())
        _it.disable_recursion_pending();

    std::error_code ec;
    _it.increment (ec);
    return *this;
}

bool RangedDirectoryIterator::operator!= (const RangedDirectoryIterator& other) const noexcept
{
    return _it != other._it;
}

#endif

} // namespace juce
