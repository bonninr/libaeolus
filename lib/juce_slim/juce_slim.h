// ----------------------------------------------------------------------------
//
//  juce_slim.h - minimal JUCE-compatible shim for the aeolus-core port.
//
//  Provides just the subset of the JUCE API that the aeolus DSP code uses,
//  re-implemented with C++17 standard library only. No JUCE dependency.
//
//  Copyright (C) 2026 aeolus-core contributors
//  Licensed under GPL-3.0 (see LICENSE)
//
// ----------------------------------------------------------------------------

#pragma once

// The shim itself is configured per target (directory scanning, for one), so
// it pulls the config in directly rather than relying on globals.h, which
// includes this header first.
#include "aeolus_config.h"

#include <string>
#include <vector>
#include <map>
#include <set>
#include <array>
#include <memory>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <random>
#include <iostream>
#include <sstream>
#include <functional>
#include <mutex>
#include <condition_variable>

#if ! AEOLUS_NO_STD_FILESYSTEM
  #include <filesystem>
#endif

namespace juce
{

//==============================================================================
// Basic macros

#ifndef jassert
#   ifdef NDEBUG
#       define jassert(cond) ((void) 0)
#   else
#       define jassert(cond) \
            do { if (! (cond)) { \
                std::fprintf(stderr, "jassert failed: %s in %s at line %d\n", #cond, __FILE__, __LINE__); \
                std::abort(); } } while (0)
#   endif
#endif
#define jassertfalse jassert(false)

template <typename T> inline T jmax (T a, T b) noexcept { return a > b ? a : b; }
template <typename T> inline T jmin (T a, T b) noexcept { return a < b ? a : b; }
template <typename T> inline T jlimit (T lo, T hi, T v) noexcept { return v < lo ? lo : (v > hi ? hi : v); }
template <typename T> inline T jmap (T value, T low1, T high1, T low2, T high2) noexcept
{
    return low2 + ((high2 - low2) * (value - low1) / (high1 - low1));
}
/// Maps a value in [0, 1] onto [low, high] (JUCE-compatible).
template <typename T> inline T jmap (T value, T low, T high) noexcept
{
    return low + value * (high - low);
}
template <typename T, typename U> inline bool isPositiveAndBelow (T value, U upper) noexcept
{
    return value >= 0 && value < static_cast<T> (upper);
}
template <typename... T> inline void ignoreUnused (T&&...) noexcept {}

#define JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Class) \
    Class (const Class&) = delete; \
    Class& operator= (const Class&) = delete;

#ifdef AEOLUS_ENABLE_DBG
#   define DBG(...) do { std::cerr << __VA_ARGS__ << std::endl; } while (0)
#else
#   define DBG(...) ((void) 0)
#endif

//==============================================================================
// Singleton machinery

template <typename T>
struct SingletonHolder
{
    static T* get() noexcept { return _instance(); }

    static T* getOrCreate()
    {
        if (_instance() == nullptr)
            _instance() = new T();

        return _instance();
    }

    static void clear (T* self) noexcept
    {
        if (_instance() == self)
            _instance() = nullptr;
    }

private:
    static T*& _instance()
    {
        static T* instance = nullptr;
        return instance;
    }
};

#define JUCE_DECLARE_SINGLETON(Class, forceLeakCheck) \
    friend class juce::SingletonHolder<Class>; \
    static Class* getInstance(); \
    void clearSingletonInstance() { juce::SingletonHolder<Class>::clear (this); }

#define JUCE_IMPLEMENT_SINGLETON(Class) \
    Class* Class::getInstance() { return juce::SingletonHolder<Class>::getOrCreate(); }

//==============================================================================

using int64 = long long;

class AudioProcessor;   // forward decl - only used as a pointer in the core

/// Minimal stand-in for juce::AudioParameterFloat (used as a pointer by
/// Division::_paramGain; only value/get/assignment semantics are needed).
class AudioParameterFloat
{
public:
    AudioParameterFloat() = default;
    explicit AudioParameterFloat (float v) : _value (v) {}

    float get() const noexcept { return _value; }
    float getValue() const noexcept { return _value; }
    float value() const noexcept { return _value; }

    float operator=(float v) noexcept
    {
        _value = v;
        return _value;
    }

    void setValue (float v) noexcept { _value = v; }

    operator float() const noexcept { return _value; }

private:
    float _value = 1.0f;
};

class DeletedAtShutdown
{
public:
    virtual ~DeletedAtShutdown() = default;
};

//==============================================================================
// String

class String
{
public:
    String() = default;
    String (const char* s) : _s (s ? s : "") {}
    String (const std::string& s) : _s (s) {}
    String (char c) : _s (1, c) {}
    String (int v) : _s (std::to_string (v)) {}
    String (unsigned v) : _s (std::to_string (v)) {}
    String (long v) : _s (std::to_string (v)) {}
    String (long long v) : _s (std::to_string (v)) {}
    String (unsigned long long v) : _s (std::to_string (v)) {}
    // Spelled out rather than taking size_t: on 32-bit targets (Xtensa, ARM32)
    // size_t is unsigned int, which would redeclare the constructor above.
    // These three cover size_t on every target we build for.
    String (unsigned long v) : _s (std::to_string (v)) {}
    String (float v) : _s (std::to_string (v)) {}
    String (double v) : _s (std::to_string (v)) {}

    static String fromUTF8 (const char* s, int len = -1)
    {
        if (s == nullptr) return String();
        const std::string str (len < 0 ? s : std::string (s, (size_t) len));
        return String (str);
    }

    const char* toRawUTF8() const noexcept { return _s.c_str(); }
    std::string toStdString() const { return _s; }
    int length() const noexcept { return (int) _s.size(); }
    bool isEmpty() const noexcept { return _s.empty(); }

    String toLowerCase() const
    {
        std::string r ( _s );
        std::transform (r.begin(), r.end(), r.begin(), [](unsigned char c) { return (char) std::tolower (c); });
        return String (r);
    }

    String toUpperCase() const
    {
        std::string r ( _s );
        std::transform (r.begin(), r.end(), r.begin(), [](unsigned char c) { return (char) std::toupper (c); });
        return String (r);
    }

    String dropLastCharacters (int n) const
    {
        if (n <= 0) return *this;
        if ((size_t) n >= _s.size()) return String();
        return String (_s.substr (0, _s.size() - (size_t) n));
    }

    String upToFirstOccurrenceOf (const String& needle, bool include = false) const
    {
        const auto pos = _s.find (needle._s);
        if (pos == std::string::npos) return *this;
        return String (_s.substr (0, include ? pos + needle._s.size() : pos));
    }

    String fromFirstOccurrenceOf (const String& needle, bool include = false) const
    {
        const auto pos = _s.find (needle._s);
        if (pos == std::string::npos) return *this;
        return String (_s.substr (include ? pos : pos + needle._s.size()));
    }

    bool contains (const String& needle) const noexcept { return _s.find (needle._s) != std::string::npos; }
    bool contains (char c) const noexcept { return _s.find (c) != std::string::npos; }
    bool startsWith (const String& prefix) const noexcept { return _s.rfind (prefix._s, 0) == 0; }
    bool endsWith (const String& suffix) const noexcept
    {
        if (suffix._s.size() > _s.size()) return false;
        return _s.compare (_s.size() - suffix._s.size(), suffix._s.size(), suffix._s) == 0;
    }

    int toInt() const noexcept { return std::atoi (_s.c_str()); }
    float toFloat() const noexcept { return std::strtof (_s.c_str(), nullptr); }
    double getDoubleValue() const noexcept { return std::strtod (_s.c_str(), nullptr); }

    friend bool operator== (const String& a, const String& b) noexcept { return a._s == b._s; }
    friend bool operator== (const String& a, const char* b) noexcept { return a._s == b; }
    friend bool operator== (const char* a, const String& b) noexcept { return a == b._s; }
    friend bool operator!= (const String& a, const String& b) noexcept { return a._s != b._s; }
    friend bool operator!= (const String& a, const char* b) noexcept { return a._s != b; }
    friend bool operator< (const String& a, const String& b) noexcept { return a._s < b._s; }

    friend String operator+ (const String& a, const String& b) { return String (a._s + b._s); }
    friend String operator+ (const char* a, const String& b) { return String (std::string (a) + b._s); }
    friend String operator+ (const String& a, const char* b) { return String (a._s + b); }

    String& operator+= (const String& other) { _s += other._s; return *this; }

private:
    std::string _s;
};

inline std::ostream& operator<< (std::ostream& os, const String& s) { return os << s.toStdString(); }

//==============================================================================
// StringArray

class StringArray
{
public:
    void add (const String& s) { _items.push_back (s); }
    void addIfNotAlreadyThere (const String& s)
    {
        if (std::find (_items.begin(), _items.end(), s) == _items.end())
            _items.push_back (s);
    }
    bool contains (const String& s) const noexcept
    {
        return std::find (_items.begin(), _items.end(), s) != _items.end();
    }
    int size() const noexcept { return (int) _items.size(); }
    String operator[] (int i) const { return _items[(size_t) i]; }
    String& operator[] (int i) { return _items[(size_t) i]; }

    typename std::vector<String>::const_iterator begin() const noexcept { return _items.begin(); }
    typename std::vector<String>::const_iterator end() const noexcept { return _items.end(); }

private:
    std::vector<String> _items;
};

//==============================================================================
// Array / OwnedArray / HashMap / ListenerList

template <typename T>
class Array
{
public:
    void add (const T& v) { _data.push_back (v); }
    void addIfNotAlreadyThere (const T& v)
    {
        if (std::find (_data.begin(), _data.end(), v) == _data.end())
            _data.push_back (v);
    }
    bool contains (const T& v) const { return std::find (_data.begin(), _data.end(), v) != _data.end(); }
    size_t size() const noexcept { return _data.size(); }
    T& getReference (int i) { return _data[(size_t) i]; }
    const T& getReference (int i) const { return _data[(size_t) i]; }
    T& getUnchecked (int i) { return _data[(size_t) i]; }
    const T& getUnchecked (int i) const { return _data[(size_t) i]; }
    T getFirst() const { return _data.front(); }
    T getLast() const { return _data.back(); }
    void removeAllInstancesOf (const T& v)
    {
        _data.erase (std::remove (_data.begin(), _data.end(), v), _data.end());
    }
    typename std::vector<T>::iterator begin() noexcept { return _data.begin(); }
    typename std::vector<T>::iterator end() noexcept { return _data.end(); }
    typename std::vector<T>::const_iterator begin() const noexcept { return _data.begin(); }
    typename std::vector<T>::const_iterator end() const noexcept { return _data.end(); }

private:
    std::vector<T> _data;
};

template <typename T>
class OwnedArray
{
public:
    ~OwnedArray() { clear(); }

    void add (T* item) { _data.push_back (item); }
    void addIfNotAlreadyThere (T* item)
    {
        if (std::find (_data.begin(), _data.end(), item) == _data.end())
            _data.push_back (item);
    }
    void clear()
    {
        for (auto* p : _data) delete p;
        _data.clear();
    }
    int size() const noexcept { return (int) _data.size(); }
    T* operator[] (int i) noexcept { return _data[(size_t) i]; }
    const T* operator[] (int i) const noexcept { return _data[(size_t) i]; }
    T* getUnchecked (int i) noexcept { return _data[(size_t) i]; }
    const T* getUnchecked (int i) const noexcept { return _data[(size_t) i]; }
    typename std::vector<T*>::iterator begin() noexcept { return _data.begin(); }
    typename std::vector<T*>::iterator end() noexcept { return _data.end(); }
    typename std::vector<T*>::const_iterator begin() const noexcept { return _data.begin(); }
    typename std::vector<T*>::const_iterator end() const noexcept { return _data.end(); }

private:
    std::vector<T*> _data;
};

template <typename K, typename V>
class HashMap
{
public:
    void set (const K& key, V value) { _map[key] = value; }
    bool contains (const K& key) const { return _map.find (key) != _map.end(); }
    V& operator[] (const K& key) { return _map[key]; }

private:
    std::map<K, V> _map;
};

template <typename T>
class ListenerList
{
public:
    void add (T* listener)
    {
        if (listener != nullptr && std::find (_listeners.begin(), _listeners.end(), listener) == _listeners.end())
            _listeners.push_back (listener);
    }
    void remove (T* listener)
    {
        _listeners.erase (std::remove (_listeners.begin(), _listeners.end(), listener), _listeners.end());
    }
    template <typename Fn>
    void call (Fn&& fn)
    {
        for (auto* listener : _listeners)
            fn (*listener);
    }

private:
    std::vector<T*> _listeners;
};

//==============================================================================
// MathConstants / Range

template <typename T>
struct MathConstants
{
    static constexpr T pi = static_cast<T> (3.14159265358979323846);
    static constexpr T twoPi = static_cast<T> (6.28318530717958647692);
    static constexpr T euler = static_cast<T> (2.71828182845904523536);
};

template <typename T>
class Range
{
public:
    Range() = default;
    Range (T start, T end) noexcept : _start (start), _end (end) {}

    T getStart() const noexcept { return _start; }
    T getEnd() const noexcept { return _end; }
    T getLength() const noexcept { return _end - _start; }
    bool isEmpty() const noexcept { return _end <= _start; }
    bool contains (T v) const noexcept { return v >= _start && v < _end; }

    Range getUnionWith (const Range& other) const noexcept
    {
        return Range (std::min (_start, other._start), std::max (_end, other._end));
    }

private:
    T _start = 0;
    T _end = 0;
};

//==============================================================================
// Result

class Result
{
public:
    static Result ok() { return Result(); }
    static Result fail (const String& msg)
    {
        Result r;
        r._failed = true;
        r._msg = msg;
        return r;
    }

    bool wasOk() const noexcept { return ! _failed; }
    bool failed() const noexcept { return _failed; }
    String getErrorMessage() const noexcept { return _msg; }
    operator bool() const noexcept { return ! _failed; }

private:
    bool _failed = false;
    String _msg;
};

//==============================================================================
// Random

class Random
{
public:
    // JUCE seeds the default-constructed Random from the clock, so pipe detune
    // and harmonic randomisation differ on every run. Setting AEOLUS_RANDOM_SEED
    // pins the seed instead, which is what the golden-render test relies on.
    Random() : _gen (defaultSeed()) {}
    explicit Random (int seed) : _gen (seed) {}

    float nextFloat() noexcept
    {
        return std::uniform_real_distribution<float> (0.0f, 1.0f) (_gen);
    }

    int nextInt (int max) noexcept
    {
        return (int) std::uniform_int_distribution<int> (0, max > 0 ? max - 1 : 0) (_gen);
    }

private:
    static unsigned defaultSeed()
    {
        if (const char* s = std::getenv ("AEOLUS_RANDOM_SEED"))
            return (unsigned) std::strtoul (s, nullptr, 10);

        return std::random_device{}();
    }

    std::mt19937 _gen;
};

//==============================================================================
// var / DynamicObject / JSON
//
// A minimal re-implementation of juce::var with JSON support.
// Container payloads are shared (reference-counted), scalar payloads are
// copied, matching the semantics the aeolus code relies on.

class var;
class DynamicObject;

template <typename T>
class Array;

class DynamicObject
{
public:
    DynamicObject() = default;

    void setProperty (const String& name, const var& value);
    void setProperty (const String& name, var&& value);

    bool hasProperty (const String& name) const;

    const var& getProperty (const String& name) const;
    const var& getProperty (const String& name, const var& defaultValue) const;

private:
    std::map<String, var> _props;
    static var _void;

    friend class var;
};

class var
{
public:
    enum class Type { Void, Bool, Int, Double, String, Array, Object };

    var() noexcept : _type (Type::Void) {}
    var (const var&) = default;
    var& operator= (const var&) = default;
    var (var&&) noexcept = default;
    var& operator= (var&&) noexcept = default;

    var (bool v) noexcept : _type (Type::Bool), _b (v) {}
    var (int v) noexcept : _type (Type::Int), _i (v) {}
    var (long v) noexcept : _type (Type::Int), _i (v) {}
    var (unsigned v) noexcept : _type (Type::Int), _i (v) {}
    var (int64 v) noexcept : _type (Type::Int), _i (v) {}
    var (double v) noexcept : _type (Type::Double), _d (v) {}
    var (float v) noexcept : _type (Type::Double), _d (v) {}
    var (const char* s) : _type (Type::String), _str (std::make_shared<String> (s)) {}
    var (const String& s) : _type (Type::String), _str (std::make_shared<String> (s)) {}
    var (const Array<var>& a) : _type (Type::Array), _arr (std::make_shared<Array<var>> (a)) {}
    var (Array<var>&& a) : _type (Type::Array), _arr (std::make_shared<Array<var>> (std::move (a))) {}
    var (DynamicObject* obj) : _type (Type::Object), _obj (std::shared_ptr<DynamicObject> (obj)) {}

    Type getType() const noexcept { return _type; }

    bool isVoid() const noexcept { return _type == Type::Void; }
    bool isObject() const noexcept { return _type == Type::Object; }
    bool isArray() const noexcept { return _type == Type::Array; }
    bool isBool() const noexcept { return _type == Type::Bool; }
    bool isInt() const noexcept { return _type == Type::Int; }
    bool isInt64() const noexcept { return _type == Type::Int; }
    bool isDouble() const noexcept { return _type == Type::Double; }
    bool isString() const noexcept { return _type == Type::String; }

    operator int() const noexcept { return static_cast<int> (getInt64()); }
    operator int64() const noexcept { return getInt64(); }
    operator float() const noexcept { return (float) getDouble(); }
    operator double() const noexcept { return getDouble(); }
    operator bool() const noexcept { return getBool(); }
    operator String() const { return toString(); }

    String toString() const
    {
        switch (_type) {
            case Type::Void:    return String();
            case Type::Bool:    return _b ? String ("true") : String ("false");
            case Type::Int:     return String (static_cast<long long> (_i));
            case Type::Double:  return String (static_cast<double> (_d));
            case Type::String:  return _str ? *_str : String();
            default:            return String();
        }
    }

    DynamicObject* getDynamicObject() noexcept { return _type == Type::Object ? _obj.get() : nullptr; }
    const DynamicObject* getDynamicObject() const noexcept { return _type == Type::Object ? _obj.get() : nullptr; }
    Array<var>* getArray() noexcept { return _type == Type::Array ? _arr.get() : nullptr; }
    const Array<var>* getArray() const noexcept { return _type == Type::Array ? _arr.get() : nullptr; }

    // Delegating property access (JUCE-compatible: forwards to the wrapped
    // DynamicObject when this var holds an object).
    const var& getProperty (const String& name) const
    {
        if (auto* obj = getDynamicObject())
            return obj->getProperty (name);
        return DynamicObject::_void;
    }

    const var& getProperty (const String& name, const var& defaultValue) const
    {
        if (auto* obj = getDynamicObject())
            return obj->getProperty (name, defaultValue);
        return defaultValue;
    }

private:
    int64 getInt64() const noexcept
    {
        switch (_type) {
            case Type::Void:    return 0;
            case Type::Bool:    return _b ? 1 : 0;
            case Type::Int:     return _i;
            case Type::Double:  return (int64) _d;
            case Type::String:  return _str ? (int64) std::strtoll (_str->toRawUTF8(), nullptr, 10) : 0;
            default:            return 0;
        }
    }

    double getDouble() const noexcept
    {
        switch (_type) {
            case Type::Void:    return 0.0;
            case Type::Bool:    return _b ? 1.0 : 0.0;
            case Type::Int:     return (double) _i;
            case Type::Double:  return _d;
            case Type::String:  return _str ? std::strtod (_str->toRawUTF8(), nullptr) : 0.0;
            default:            return 0.0;
        }
    }

    bool getBool() const noexcept
    {
        switch (_type) {
            case Type::Void:    return false;
            case Type::Bool:    return _b;
            case Type::Int:     return _i != 0;
            case Type::Double:  return _d != 0.0;
            case Type::String:  return _str && ! _str->isEmpty();
            default:            return false;
        }
    }

    Type _type = Type::Void;
    bool _b = false;
    int64 _i = 0;
    double _d = 0.0;
    std::shared_ptr<String> _str;
    std::shared_ptr<Array<var>> _arr;
    std::shared_ptr<DynamicObject> _obj;

    friend struct JSON;
};

struct JSON
{
    static var parse (class InputStream& stream);
};

//==============================================================================
// File / streams

class File
{
public:
    enum SpecialLocationType
    {
        userDocumentsDirectory,
        tempDirectory,
        currentExecutableFile
    };

    File() = default;
    File (const String& path) : _path (path.toStdString()) {}

    static File getCurrentWorkingDirectory();
    static File getSpecialLocation (SpecialLocationType type);

    File getChildFile (const String& child) const;
    File getParentDirectory() const;
    String getFileName() const;
    String getFileNameWithoutExtension() const;
    String getFileExtension() const;
    String getFullPathName() const;

    bool exists() const;
    bool existsAsFile() const;
    bool isDirectory() const;

    const std::string& getPath() const noexcept { return _path; }

private:
    std::string _path;
};

class DirectoryEntry
{
public:
    const File& getFile() const noexcept { return _file; }

private:
    friend class RangedDirectoryIterator;
    explicit DirectoryEntry (const File& f) : _file (f) {}
    File _file;
};

class RangedDirectoryIterator
{
public:
    RangedDirectoryIterator() = default; // end iterator
    RangedDirectoryIterator (const File& directory, bool recurse);

    DirectoryEntry operator*() const;
    RangedDirectoryIterator& operator++();

    bool operator!= (const RangedDirectoryIterator& other) const noexcept;

    RangedDirectoryIterator begin() { return *this; }
    RangedDirectoryIterator end() { return RangedDirectoryIterator(); }

private:
#if ! AEOLUS_NO_STD_FILESYSTEM
    std::filesystem::recursive_directory_iterator _it;
#endif
    bool _recurse = false;
};

class InputStream
{
public:
    virtual ~InputStream() = default;

    virtual int read (void* dst, int numBytes) = 0;
    virtual bool isExhausted() const = 0;
    virtual int64 getPosition() const = 0;
    virtual int64 getTotalLength() const = 0;

    bool skipNextBytes (int64 numBytes)
    {
        char tmp[256];
        while (numBytes > 0) {
            const int n = read (tmp, (int) std::min<int64> (numBytes, sizeof (tmp)));
            if (n <= 0) return false;
            numBytes -= n;
        }
        return true;
    }

    int readInt()       // little-endian (JUCE default)
    {
        unsigned char b[4];
        if (read (b, 4) != 4) return 0;
        return (int) (b[0] | (b[1] << 8) | (b[2] << 16) | ((unsigned) b[3] << 24));
    }

    float readFloat()   // little-endian (JUCE default)
    {
        unsigned char b[4];
        if (read (b, 4) != 4) return 0.0f;
        unsigned int v = b[0] | (b[1] << 8) | (b[2] << 16) | ((unsigned) b[3] << 24);
        float f;
        std::memcpy (&f, &v, 4);
        return f;
    }
};

class OutputStream
{
public:
    virtual ~OutputStream() = default;
    virtual bool write (const void* src, int numBytes) = 0;

    void writeInt (int v)       // little-endian (JUCE default)
    {
        unsigned char b[4] = { (unsigned char) (v & 0xFF), (unsigned char) ((v >> 8) & 0xFF),
                               (unsigned char) ((v >> 16) & 0xFF), (unsigned char) ((v >> 24) & 0xFF) };
        write (b, 4);
    }

    void writeFloat (float f)   // little-endian (JUCE default)
    {
        unsigned int v;
        std::memcpy (&v, &f, 4);
        writeInt ((int) v);
    }
};

class MemoryInputStream : public InputStream
{
public:
    MemoryInputStream (const void* data, size_t size, bool) : _data (static_cast<const char*> (data)), _size (size) {}

    int read (void* dst, int numBytes) override
    {
        if (_pos >= _size) return 0;
        const size_t n = std::min<size_t> ((size_t) numBytes, _size - _pos);
        std::memcpy (dst, _data + _pos, n);
        _pos += n;
        return (int) n;
    }

    bool isExhausted() const override { return _pos >= _size; }
    int64 getPosition() const override { return (int64) _pos; }
    int64 getTotalLength() const override { return (int64) _size; }

private:
    const char* _data;
    size_t _size;
    size_t _pos = 0;
};

class FileInputStream : public InputStream
{
public:
    explicit FileInputStream (const File& file);

    ~FileInputStream() override;

    int read (void* dst, int numBytes) override;
    bool isExhausted() const override;
    int64 getPosition() const override;
    int64 getTotalLength() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

class MemoryOutputStream : public OutputStream
{
public:
    MemoryOutputStream() = default;

    bool write (const void* src, int numBytes) override
    {
        const char* p = static_cast<const char*> (src);
        _data.insert (_data.end(), p, p + numBytes);
        return true;
    }

    const void* getData() const noexcept { return _data.data(); }
    size_t getDataSize() const noexcept { return _data.size(); }

private:
    std::vector<char> _data;
};

class FileOutputStream : public OutputStream
{
public:
    explicit FileOutputStream (const File& file);
    ~FileOutputStream() override;
    bool write (const void* src, int numBytes) override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

//==============================================================================
// AudioBuffer

template <typename SampleType>
class AudioBuffer
{
public:
    AudioBuffer() = default;
    AudioBuffer (int channels, int samples) { setSize (channels, samples); }

    /// Wraps external channel data (copied into this buffer).
    AudioBuffer (SampleType* const* channelData, int numChannels, int numSamples)
    {
        setSize (numChannels, numSamples);

        for (int ch = 0; ch < numChannels; ++ch) {
            const SampleType* src = channelData[ch];
            float* dst = getWritePointer (ch);
            for (int i = 0; i < numSamples; ++i)
                dst[i] = (float) src[i];
        }
    }

    ~AudioBuffer() = default;
    AudioBuffer (const AudioBuffer&) = default;
    AudioBuffer& operator= (const AudioBuffer&) = default;
    AudioBuffer (AudioBuffer&& other) noexcept
        : _data (std::move (other._data)), _channels (other._channels), _samples (other._samples)
    {
        other._channels = 0;
        other._samples = 0;
    }
    AudioBuffer& operator= (AudioBuffer&& other) noexcept
    {
        if (this != &other) {
            _data = std::move (other._data);
            _channels = other._channels;
            _samples = other._samples;
            other._channels = 0;
            other._samples = 0;
        }
        return *this;
    }

    void setSize (int channels, int samples)
    {
        _channels = channels;
        _samples = samples;
        _data.assign ((size_t) channels * (size_t) samples, 0.0f);
    }

    int getNumChannels() const noexcept { return _channels; }
    int getNumSamples() const noexcept { return _samples; }

    void clear() noexcept { std::fill (_data.begin(), _data.end(), 0.0f); }
    void clear (int channel, int start, int size)
    {
        std::fill (getWritePointer (channel, start), getWritePointer (channel, start) + size, 0.0f);
    }

    const float* getReadPointer (int channel, int startSample = 0) const noexcept
    {
        return _data.data() + (size_t) channel * (size_t) _samples + startSample;
    }

    float* getWritePointer (int channel, int startSample = 0) noexcept
    {
        return _data.data() + (size_t) channel * (size_t) _samples + startSample;
    }

    void addFrom (int destChannel, int destStart, const AudioBuffer& src,
                  int srcChannel, int srcStart, int numSamples)
    {
        const float* s = src.getReadPointer (srcChannel, srcStart);
        float* d = getWritePointer (destChannel, destStart);
        for (int i = 0; i < numSamples; ++i)
            d[i] += s[i];
    }

    void applyGain (float g)
    {
        for (auto& v : _data)
            v *= g;
    }

    float getMagnitude (int channel, int startSample, int numSamples) const
    {
        if (numSamples <= 0) return 0.0f;
        const float* p = getReadPointer (channel, startSample);
        float m = 0.0f;
        for (int i = 0; i < numSamples; ++i) {
            const float a = std::fabs (p[i]);
            if (a > m) m = a;
        }
        return m;
    }

    float getRMSLevel (int channel, int startSample, int numSamples) const
    {
        if (numSamples <= 0) return 0.0f;
        const float* p = getReadPointer (channel, startSample);
        double sum = 0.0;
        for (int i = 0; i < numSamples; ++i)
            sum += (double) p[i] * (double) p[i];
        return (float) std::sqrt (sum / numSamples);
    }

private:
    std::vector<float> _data;
    int _channels = 0;
    int _samples = 0;
};

//==============================================================================
// MIDI

class MidiMessage
{
public:
    MidiMessage() = default;
    MidiMessage (int statusByte, int data1, int data2)
    {
        _bytes[0] = (unsigned char) statusByte;
        _bytes[1] = (unsigned char) data1;
        _bytes[2] = (unsigned char) data2;
        _numBytes = 3;
    }
    MidiMessage (const unsigned char* bytes, int numBytes)
    {
        _numBytes = std::min (numBytes, 3);
        for (int i = 0; i < _numBytes; ++i)
            _bytes[i] = bytes[i];
    }

    int getChannel() const noexcept { return (_bytes[0] & 0x0F) + 1; }
    int getNoteNumber() const noexcept { return _bytes[1]; }
    int getVelocity() const noexcept { return _bytes[2]; }
    bool isNoteOn() const noexcept { return (_bytes[0] & 0xF0) == 0x90 && _bytes[2] > 0; }
    bool isNoteOff() const noexcept { return (_bytes[0] & 0xF0) == 0x80 || ((_bytes[0] & 0xF0) == 0x90 && _bytes[2] == 0); }
    bool isNoteOnOrOff() const noexcept { return isNoteOn() || isNoteOff(); }
    bool isController() const noexcept { return (_bytes[0] & 0xF0) == 0xB0; }
    bool isProgramChange() const noexcept { return (_bytes[0] & 0xF0) == 0xC0; }
    int getControllerNumber() const noexcept { return _bytes[1]; }
    int getControllerValue() const noexcept { return _bytes[2]; }
    int getProgramChangeNumber() const noexcept { return _bytes[1]; }

private:
    unsigned char _bytes[3] = { 0, 0, 0 };
    int _numBytes = 0;
};

class MidiKeyboardState;

// In JUCE this is how note events reach a host: MidiKeyboardState broadcasts
// them and the processor turns them into engine calls. Engine::processMIDIMessage
// routes every note on/off through the keyboard state, so without listeners a
// MIDI note is recorded and then goes nowhere.
class MidiKeyboardStateListener
{
public:
    virtual ~MidiKeyboardStateListener() = default;

    virtual void handleNoteOn (MidiKeyboardState* source, int midiChannel, int midiNoteNumber, float velocity) = 0;
    virtual void handleNoteOff (MidiKeyboardState* source, int midiChannel, int midiNoteNumber, float velocity) = 0;
};

class MidiKeyboardState
{
public:
    void addListener (MidiKeyboardStateListener* listener)
    {
        if (listener != nullptr
            && std::find (_listeners.begin(), _listeners.end(), listener) == _listeners.end())
            _listeners.push_back (listener);
    }

    void removeListener (MidiKeyboardStateListener* listener)
    {
        _listeners.erase (std::remove (_listeners.begin(), _listeners.end(), listener), _listeners.end());
    }

    void processNextMidiEvent (const MidiMessage& msg)
    {
        const int note = msg.getNoteNumber();

        if (msg.isNoteOn()) {
            if (note >= 0 && note < 128)
                _notes[note] = true;

            noteOn (msg.getChannel(), note, msg.getVelocity() / 127.0f);
        } else if (msg.isNoteOff()) {
            if (note >= 0 && note < 128)
                _notes[note] = false;

            noteOff (msg.getChannel(), note, msg.getVelocity() / 127.0f);
        }
    }

    void noteOn (int midiChannel, int midiNoteNumber, float velocity)
    {
        if (midiNoteNumber >= 0 && midiNoteNumber < 128)
            _notes[midiNoteNumber] = true;

        for (auto* listener : _listeners)
            listener->handleNoteOn (this, midiChannel, midiNoteNumber, velocity);
    }

    void noteOff (int midiChannel, int midiNoteNumber, float velocity)
    {
        if (midiNoteNumber >= 0 && midiNoteNumber < 128)
            _notes[midiNoteNumber] = false;

        for (auto* listener : _listeners)
            listener->handleNoteOff (this, midiChannel, midiNoteNumber, velocity);
    }

    void allNotesOff (int) { _notes.fill (false); }
    bool isNoteOn (int note) const noexcept
    {
        return note >= 0 && note < 128 && _notes[note];
    }

private:
    std::array<bool, 128> _notes{};
    std::vector<MidiKeyboardStateListener*> _listeners;
};

//==============================================================================
// Threading shims (headless: jobs run synchronously)

class ThreadPoolJob
{
public:
    enum class JobStatus { jobHasFinished, jobNeedsRunningAgain };

    explicit ThreadPoolJob (const String& jobName) : _jobName (jobName) {}
    virtual ~ThreadPoolJob() = default;

    virtual JobStatus runJob() = 0;

    String getJobName() const noexcept { return _jobName; }

private:
    String _jobName;
};

class ThreadPool
{
public:
    void addJob (std::function<void()> job)
    {
        // Headless shim: run the job synchronously on the calling thread.
        if (job)
            job();
    }

    void addJob (ThreadPoolJob* job)
    {
        if (job != nullptr)
            job->runJob();
    }
};

class WaitableEvent
{
public:
    void signal() noexcept
    {
        {
            std::lock_guard<std::mutex> lock (_mutex);
            _flag = true;
        }
        _cv.notify_all();
    }

    void wait()
    {
        std::unique_lock<std::mutex> lock (_mutex);
        _cv.wait (lock, [this] { return _flag; });
        _flag = false;
    }

private:
    std::mutex _mutex;
    std::condition_variable _cv;
    bool _flag = false;
};

//==============================================================================
// Low-level WAV parsing (used by EngineGlobal::loadIRs)

/// Reads a WAV file from disk into an interleaved multi-channel float buffer.
bool readWavFileIntoBuffer (const File& file, AudioBuffer<float>& buffer,
                            int startOffset, float gain);

/// Reads a WAV file stored in an in-memory buffer.
bool readWavFileIntoBuffer (const char* data, size_t size, AudioBuffer<float>& buffer,
                            int startOffset, float gain);

//==============================================================================
// Timer / ApplicationProperties / MessageManager (headless no-ops)

class Timer
{
public:
    Timer() = default;
    virtual ~Timer() = default;

    void startTimer (int) noexcept {}
    void startTimerHz (int) noexcept {}
    void stopTimer() noexcept {}

    virtual void timerCallback() = 0;
};

class PropertiesFile
{
public:
    enum StorageFormat { storeAsBinary, storeAsXML };

    struct Options
    {
        const char* applicationName = nullptr;
        const char* filenameSuffix = nullptr;
        const char* osxLibrarySubFolder = nullptr;
        StorageFormat storageFormat = storeAsBinary;
    };

    double getDoubleValue (const char*, double defaultVal) const noexcept { return defaultVal; }
    int getIntValue (const char*, int defaultVal) const noexcept { return defaultVal; }
    bool getBoolValue (const char*, bool defaultVal) const noexcept { return defaultVal; }
    void setValue (const char*, double) noexcept {}
    void setValue (const char*, int) noexcept {}
    void setValue (const char*, bool) noexcept {}
    void setValue (const char*, float) noexcept {}
};

class ApplicationProperties
{
public:
    void setStorageParameters (const PropertiesFile::Options&) {}
    PropertiesFile* getUserSettings() { return nullptr; }
    void saveIfNeeded() {}
};

class MessageManager
{
public:
    static MessageManager* getInstance()
    {
        static MessageManager instance;
        return &instance;
    }

    bool isThisTheMessageThread() const noexcept { return false; }
};

} // namespace juce

//==============================================================================
// BinaryData - the JUCE-generated embedded-resources namespace.
// In the original plugin this is produced by juce_add_binary_data and
// pulled in via JuceHeader.h; here it is generated by tools/binres.

#include "BinaryData.h"

//==============================================================================
// ProjectInfo - minimal stand-in for the JUCE-generated project info.

namespace ProjectInfo
{
    constexpr const char* projectName = "aeolus-core";
}
