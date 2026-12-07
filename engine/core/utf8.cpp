#include "core/utf8.h"

#include <windows.h>

namespace evermore {

// die Länge geht ausdrücklich mit, eine Null braucht es nicht.
// NOLINTBEGIN(bugprone-suspicious-stringview-data-usage)
std::wstring widen(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int len = static_cast<int>(utf8.size());
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), len, nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), len, w.data(), n);
    return w;
}

std::string narrow(std::wstring_view utf16) {
    if (utf16.empty()) return {};
    const int len = static_cast<int>(utf16.size());
    const int n = WideCharToMultiByte(CP_UTF8, 0, utf16.data(), len, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, utf16.data(), len, s.data(), n, nullptr, nullptr);
    return s;
}
// NOLINTEND(bugprone-suspicious-stringview-data-usage)

}  // namespace evermore
