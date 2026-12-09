#include "debug/menu_entries.h"

#include <windows.h>

#include "core/utf8.h"
#include "debug/debug_keys.h"

namespace evermore::debug {
namespace {

// Namen wie in der ini unter [display] mode (app/options.h, display_mode_name).
constexpr const char* kModes[] = {"window", "borderless", "exclusive"};

}  // namespace

std::vector<re::menu::Entry> menu_entries() {
    using re::menu::Entry;
    using re::menu::Kind;
    return {
        {"slots", "saves", Kind::Action},
        {"display_mode", "graphics", Kind::Choice, "display", "mode", 0, 0, 2, 1, kModes},
        {"menu_key", "controls", Kind::Key, "keys", "menu", kDefaultMenuKey},
    };
}

re::menu::Store ini_store(const std::wstring& ini) {
    re::menu::Store s;
    s.read = [ini](const char* section, const char* key) -> std::optional<std::string> {
        wchar_t buf[128] = {};
        if (!GetPrivateProfileStringW(widen(section).c_str(), widen(key).c_str(), L"", buf, 128, ini.c_str()))
            return std::nullopt;
        return narrow(buf);
    };
    s.write = [ini](const char* section, const char* key, const std::string& value) {
        WritePrivateProfileStringW(widen(section).c_str(), widen(key).c_str(), widen(value).c_str(), ini.c_str());
    };
    return s;
}

}  // namespace evermore::debug
