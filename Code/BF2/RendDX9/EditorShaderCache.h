// The editor's renderer only [CHOSEN, not recovered]: keeps compiled .fx files in bf2editor/ShaderCache, so an editor
// start compiles only the shaders that changed.
// One file per shader path, defines and flags. It is used only while the source and every file it includes still hold
// the text they were compiled from. Deleting the folder is always safe.
#ifndef RENDDX9_EDITORSHADERCACHE_H
#define RENDDX9_EDITORSHADERCACHE_H

#include "../../RendDX9Abi/D3dxEffect.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace editor_shader_cache {

// D3DXCreateEffect. The defines are the flat name, value, ... array Effect.cpp builds, ended by a null name.
typedef long (__stdcall* CreateEffectFn)(void* device, const void* data, unsigned int size, const void* defines, void* include,
                                         unsigned long flags, void* pool, void** effect, void** errors);

typedef unsigned long long Hash;

inline Hash hashOf(const void* data, size_t size, Hash hash = 14695981039346656037ull)      // FNV-1a
{
    const unsigned char* const bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i)
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    return hash;
}

// ID3DXInclude, as D3DX calls it and as the ShaderManager implements it.
struct Include
{
    virtual long __stdcall Open(int type, const char* name, const void* parent, const void** data, unsigned int* size) = 0;
    virtual long __stdcall Close(const void* data) = 0;
};

struct IncludedFile
{
    std::string name;
    Hash        hash;
};

// Passes every call on and notes once what each included file held.
struct RecordingInclude : Include
{
    Include*                  files;
    std::vector<IncludedFile> opened;

    explicit RecordingInclude(Include* include) : files(include) {}

    long __stdcall Open(int type, const char* name, const void* parent, const void** data, unsigned int* size) override
    {
        const long hr = files->Open(type, name, parent, data, size);
        for (size_t i = 0; hr >= 0 && i < opened.size(); ++i)
            if (opened[i].name == name)
                return hr;
        if (hr >= 0)
        {
            IncludedFile file = { name, hashOf(*data, *size) };
            opened.push_back(file);
        }
        return hr;
    }
    long __stdcall Close(const void* data) override { return files->Close(data); }
};

struct Entry
{
    Hash                      source;
    std::vector<IncludedFile> includes;
    std::string               compiled;
};

const char kFormat[] = "BF2EditorShader1";

inline void append(std::string& out, const void* data, size_t size) { out.append(static_cast<const char*>(data), size); }

inline void appendText(std::string& out, const std::string& text)
{
    const unsigned int size = static_cast<unsigned int>(text.size());
    append(out, &size, sizeof(size));
    out += text;
}

inline bool take(const std::string& in, size_t& at, void* data, size_t size)
{
    if (in.size() - at < size)
        return false;
    std::memcpy(data, in.data() + at, size);
    at += size;
    return true;
}

inline bool takeText(const std::string& in, size_t& at, std::string& text)
{
    unsigned int size = 0;
    if (!take(in, at, &size, sizeof(size)) || in.size() - at < size)
        return false;
    text.assign(in, at, size);
    at += size;
    return true;
}

// The format's name, the entry, and a hash of all before it.
inline bool readEntry(const std::string& path, Entry& entry)
{
    std::FILE* const file = std::fopen(path.c_str(), "rb");
    if (!file)
        return false;
    std::string text;
    char block[65536];
    for (size_t got; (got = std::fread(block, 1, sizeof(block), file)) != 0;)
        text.append(block, got);
    std::fclose(file);

    Hash written = 0;
    if (text.size() < sizeof(kFormat) + sizeof(written))
        return false;
    const size_t end = text.size() - sizeof(written);
    std::memcpy(&written, text.data() + end, sizeof(written));
    text.resize(end);
    if (written != hashOf(text.data(), text.size()) || std::memcmp(text.data(), kFormat, sizeof(kFormat)) != 0)
        return false;

    size_t at = sizeof(kFormat);
    unsigned int count = 0;
    if (!take(text, at, &entry.source, sizeof(entry.source)) || !take(text, at, &count, sizeof(count)))
        return false;
    for (unsigned int i = 0; i < count; ++i)
    {
        IncludedFile include;
        if (!takeText(text, at, include.name) || !take(text, at, &include.hash, sizeof(include.hash)))
            return false;
        entry.includes.push_back(include);
    }
    return takeText(text, at, entry.compiled) && at == text.size();
}

// Written beside and moved into place, so another editor never reads half a file.
inline bool writeEntry(const std::string& path, const Entry& entry)
{
    std::string text;
    append(text, kFormat, sizeof(kFormat));
    append(text, &entry.source, sizeof(entry.source));
    const unsigned int count = static_cast<unsigned int>(entry.includes.size());
    append(text, &count, sizeof(count));
    for (size_t i = 0; i < entry.includes.size(); ++i)
    {
        appendText(text, entry.includes[i].name);
        append(text, &entry.includes[i].hash, sizeof(entry.includes[i].hash));
    }
    appendText(text, entry.compiled);
    const Hash written = hashOf(text.data(), text.size());
    append(text, &written, sizeof(written));

    ::CreateDirectoryA("bf2editor", 0);
    ::CreateDirectoryA("bf2editor/ShaderCache", 0);
    const std::string beside = path + "." + std::to_string(::GetCurrentProcessId()) + ".tmp";
    std::FILE* const file = std::fopen(beside.c_str(), "wb");
    if (!file)
        return false;
    const bool whole = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    const bool closed = std::fclose(file) == 0;
    if (whole && closed && ::MoveFileExA(beside.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
        return true;
    ::DeleteFileA(beside.c_str());
    return false;
}

inline bool includesUnchanged(const Entry& entry, Include* files)
{
    for (size_t i = 0; i < entry.includes.size(); ++i)
    {
        const void* data = 0;
        unsigned int size = 0;
        if (files->Open(0, entry.includes[i].name.c_str(), 0, &data, &size) < 0)
            return false;
        const bool same = hashOf(data, size) == entry.includes[i].hash;
        files->Close(data);
        if (!same)
            return false;
    }
    return true;
}

// The effect compiled to a D3DX buffer's bytes, as D3DXCreateEffect takes them in place of source.
inline bool compile(const void* source, unsigned int size, const char* const* defines, Include* include, unsigned long flags,
                    std::string& compiled)
{
    typedef long (__stdcall* CreateCompilerFn)(const char*, unsigned int, const void*, void*, unsigned long, void**, void**);
    typedef long (__stdcall* CompileEffectFn)(void*, unsigned long, void**, void**);
    typedef void* (__stdcall* BufferPointerFn)(void*);
    typedef unsigned long (__stdcall* BufferSizeFn)(void*);
    using ::renddx9abi::d3dxSlot;
    using ::renddx9abi::D3dxReleaseFn;

    // D3DXFX_LARGEADDRESSAWARE is for the made effect only: the compiler refuses it.
    flags &= ~0x20000ul;

    // The version the editor's renderer is linked to. With any other one nothing is cached.
    const HMODULE d3dx = ::GetModuleHandleA("d3dx9_43.dll");
    const CreateCompilerFn createCompiler =
        d3dx ? reinterpret_cast<CreateCompilerFn>(::GetProcAddress(d3dx, "D3DXCreateEffectCompiler")) : 0;
    if (!createCompiler)
        return false;

    void* compiler = 0;
    void* buffer = 0;
    void* errors = 0;
    if (createCompiler(static_cast<const char*>(source), size, defines, include, flags, &compiler, &errors) >= 0 && compiler)
    {
        if (errors)
            d3dxSlot<D3dxReleaseFn>(errors, 0x08)(errors);
        errors = 0;
        if (d3dxSlot<CompileEffectFn>(compiler, 0xEC)(compiler, flags, &buffer, &errors) >= 0 && buffer)
            compiled.assign(static_cast<const char*>(d3dxSlot<BufferPointerFn>(buffer, 0x0C)(buffer)),
                            d3dxSlot<BufferSizeFn>(buffer, 0x10)(buffer));
    }
    if (errors)
        d3dxSlot<D3dxReleaseFn>(errors, 0x08)(errors);
    if (buffer)
        d3dxSlot<D3dxReleaseFn>(buffer, 0x08)(buffer);
    if (compiler)
        d3dxSlot<D3dxReleaseFn>(compiler, 0x08)(compiler);
    return !compiled.empty();
}

// D3DXCreateEffect through the cache. Null when the shader could not be compiled or made this way: the caller then
// makes it from source as the game does, which also gives the compiler's messages. `outcome` says for the log how it was made.
inline void* createEffect(CreateEffectFn create, void* device, const char* path, const void* source, unsigned int size,
                          const char* const* defines, void* include, unsigned long flags, const char*& outcome)
{
    if (!device || !include)
        return 0;
    Include* const files = static_cast<Include*>(include);

    Hash key = hashOf(path, std::strlen(path) + 1);
    for (const char* const* define = defines; *define; ++define)
        key = hashOf(*define, std::strlen(*define) + 1, key);
    key = hashOf(&flags, sizeof(flags), key);
    char name[64];
    std::snprintf(name, sizeof(name), "bf2editor/ShaderCache/%016llx.fxc", key);

    const Hash sourceHash = hashOf(source, size);
    void* effect = 0;
    Entry entry;
    if (readEntry(name, entry) && entry.source == sourceHash && includesUnchanged(entry, files)
        && create(device, entry.compiled.data(), static_cast<unsigned int>(entry.compiled.size()), 0, 0, flags, 0, &effect,
                  0) >= 0 && effect)
    {
        outcome = "FROM THE SHADER CACHE";
        return effect;
    }

    RecordingInclude recording(files);
    Entry made;
    made.source = sourceHash;
    if (!compile(source, size, defines, &recording, flags, made.compiled))
        return 0;
    effect = 0;
    if (create(device, made.compiled.data(), static_cast<unsigned int>(made.compiled.size()), 0, 0, flags, 0, &effect, 0) < 0
        || !effect)
        return 0;
    made.includes = recording.opened;
    outcome = writeEntry(name, made) ? "COMPILED into the shader cache" : "COMPILED, NOT SAVED in the shader cache";
    return effect;
}

} // namespace editor_shader_cache

#endif // RENDDX9_EDITORSHADERCACHE_H
