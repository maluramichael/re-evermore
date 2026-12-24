// Plattformfreie Helfer aus platform/win32_util.h: ganze Datei lesen, Pfad trimmen, Argument quoten.
#include <fstream>

#include "platform/win32_util.h"
#include "re/filesystem.h"
#include "re/string_view.h"

namespace evermore {

std::wstring exe_file(const wchar_t* name) {
#ifdef _WIN32
    constexpr wchar_t kSeparator = L'\\';
#else
    constexpr wchar_t kSeparator = L'/';
#endif
    return exe_dir() + kSeparator + name;
}

bool read_file_bytes(const re::fs::path& path, std::vector<std::uint8_t>& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const std::streamoff size = f.tellg();
    if (size < 0) return false;
    out.resize(static_cast<std::size_t>(size));
    f.seekg(0);
    return out.empty() || static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), size));
}

std::wstring trimmed(std::wstring s) {
    while (!s.empty() && (s.back() == L' ' || s.back() == L'"')) s.pop_back();
    while (!s.empty() && (s.front() == L' ' || s.front() == L'"')) s.erase(0, 1);
    return s;
}

std::wstring quote_argument(re::wstring_view value) {
    std::wstring out = L"\"";
    std::size_t backslashes = 0;
    for (const wchar_t c : value) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        out.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
        out += c;
        backslashes = 0;
    }
    out.append(backslashes * 2, L'\\');
    return out + L"\"";
}

}  // namespace evermore
