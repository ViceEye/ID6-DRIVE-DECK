// SPDX-License-Identifier: GPL-3.0-or-later
// UI files in a directory without subfolders (QNX /dev/shmem): with `--ui /dev/shmem/f36t_` (a prefix ending in '_'),
// ".../fonts/x.otf" is read from "/dev/shmem/f36t_fonts__x.otf". Any other --ui is an ordinary folder.
#pragma once
#include <RmlUi/Core/FileInterface.h>
#include <cstdio>
#include <string>

namespace deck {

inline std::string& FlatPrefix() {
    static std::string p;
    return p;
}

inline std::string ResolveUiPath(const std::string& path) {
    const std::string& p = FlatPrefix();
    if (p.empty())
        return path;
    const size_t at = path.find(p);
    if (at == std::string::npos)
        return path;
    std::string out = p;
    for (char c : path.substr(at + p.size())) {
        if (c == '/')
            out += out == p ? "" : "__";
        else
            out += c;
    }
    return out;
}

class FlatFileInterface : public Rml::FileInterface {
public:
    Rml::FileHandle Open(const Rml::String& path) override {
        return (Rml::FileHandle)fopen(ResolveUiPath(path).c_str(), "rb");
    }
    void Close(Rml::FileHandle f) override { fclose((FILE*)f); }
    size_t Read(void* buffer, size_t size, Rml::FileHandle f) override { return fread(buffer, 1, size, (FILE*)f); }
    bool Seek(Rml::FileHandle f, long offset, int origin) override { return fseek((FILE*)f, offset, origin) == 0; }
    size_t Tell(Rml::FileHandle f) override { return (size_t)ftell((FILE*)f); }
};

} // namespace deck
