#include "options.h"

#include <cwchar>

namespace evermore {

Options parse_options(const std::vector<std::wstring>& args) {
    Options o;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        const bool has_value = i + 1 < args.size();
        if (a == L"-background") {
            o.background = true;
        } else if (a == L"-quit" && has_value) {
            wchar_t* end = nullptr;
            o.quit_after = std::wcstod(args[++i].c_str(), &end);
            if (!end || *end || o.quit_after < 0) o.error = L"-quit expects seconds";
            o.background = true;  // unbeaufsichtigt: nie in den Vordergrund (HANDBUCH.md Abschnitt 18)
        } else if (a == L"-rom" && has_value) {
            o.rom = args[++i];
        } else if (a == L"-check") {
            o.check_only = true;
        } else if (a == L"-room" && has_value) {
            wchar_t* end = nullptr;
            const long v = std::wcstol(args[++i].c_str(), &end, 10);
            if (!end || *end || v < 0 || v > 126) o.error = L"-room expects 0 to 126";
            o.room = static_cast<int>(v);
        } else if (a == L"-shot" && has_value) {
            o.shot = args[++i];
            o.background = true;  // unbeaufsichtigt (HANDBUCH.md Abschnitt 21)
        } else if (a == L"-version") {
            o.version = true;
        } else {
            o.error = L"unknown option: " + a;
        }
    }
    if (o.check_only && o.rom.empty()) o.error = L"-check needs -rom <file>";
    if (!o.shot.empty() && o.rom.empty()) o.error = L"-shot needs -rom <file>";
    return o;
}

}  // namespace evermore
