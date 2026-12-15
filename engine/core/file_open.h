#pragma once
// FILE* aus einem Pfad als wstring (Windows: UTF-16, sonst UTF-32 und als UTF-8 geöffnet). nullptr, wenn es nicht
// aufgeht. Liegt in core, weil log, gfx und audio es brauchen.
#include <cstdio>
#include <string>

#include "core/utf8.h"

namespace evermore {

inline std::FILE* open_file(const std::wstring& path, const wchar_t* mode) {
    std::FILE* f = nullptr;
#ifdef _WIN32
    if (_wfopen_s(&f, path.c_str(), mode) != 0) f = nullptr;
#else
    f = std::fopen(narrow(path).c_str(), narrow(mode).c_str());
#endif
    return f;
}

}  // namespace evermore
