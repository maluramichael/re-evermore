// Platform free helpers of platform/win32_util.h: program folder, trim a path, quote an argument.
#include "platform/win32_util.h"
#include "re/file.h"

namespace evermore {

std::filesystem::path program_folder() {
    return std::filesystem::u8path(re::executable_dir());
}

std::wstring exe_file(const wchar_t* name) {
    return widen(re::join_path(re::executable_dir(), narrow(name)));
}

std::wstring trimmed(std::wstring s) {
    while (!s.empty() && (s.back() == L' ' || s.back() == L'"')) s.pop_back();
    while (!s.empty() && (s.front() == L' ' || s.front() == L'"')) s.erase(0, 1);
    return s;
}

std::wstring quote_argument(std::wstring_view value) {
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
