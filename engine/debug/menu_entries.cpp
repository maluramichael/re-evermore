#include "debug/menu_entries.h"

#include "platform/os.h"

#include "core/utf8.h"
#include "debug/debug_keys.h"
#include "platform/ini.h"
#include "re/optional.h"
#include "re/string_view.h"

namespace evermore {
namespace debug {
namespace {

// Namen wie in der ini unter [display] mode (app/options.h, display_mode_name).
constexpr const char* kModes[] = {"window", "borderless", "exclusive"};
constexpr const char* kBorders[] = {"blur", "black"};
constexpr const char* kHudPlaces[] = {"edges", "center"};
constexpr const char* kSpeedNames[] = {"x1", "x2", "x4", "x8", "x16"};

struct Label {
    const char* id;
    const char* text;
};

// Beschriftungen, Englisch (Europe): der Anfang der Sprachschnittstelle, eine andere Sprache bringt ihre eigene
// Tabelle.
constexpr Label kLabels[] = {
    {"saves", "Saves"},
    {"game", "Game"},
    {"restart", "Restart game"},
    {"exit_game", "Exit game"},
    {"graphics", "Graphics"},
    {"controls", "Controls"},
    {"language", "Language"},
    {"developer", "Developer"},
    {"on", "On"},
    {"off", "Off"},
    {"display_mode", "Display mode"},
    {"window", "Window"},
    {"borderless", "Borderless"},
    {"exclusive", "Exclusive"},
    {"borders", "Picture borders"},
    {"blur", "Blurred"},
    {"black", "Black"},
    {"integer_scale", "Whole-number scaling"},
    {"widescreen", "Widescreen"},
    {"hud_position", "HUD position"},
    {"edges", "At the edges"},
    {"center", "In the middle"},
    {"ui_size", "Interface size"},
    {"menu_key", "Menu key"},
    {"game_language", "Game language"},
    {"english", "English (Europe)"},
    {"german", "Deutsch"},
    {"french", "Français"},
    {"spanish", "Español"},
    {"god_mode", "God mode"},
    {"speed", "Game speed"},
    {"x1", "1x"},
    {"x2", "2x"},
    {"x4", "4x"},
    {"x8", "8x"},
    {"x16", "16x"},
    {"info", "Info overlay"},
};

}  // namespace

const std::vector<const char*>& default_languages() {
    static const std::vector<const char*> english = {"english"};
    return english;
}

std::vector<re::menu::Entry> menu_entries(const std::vector<const char*>& languages) {
    using re::menu::Entry;
    using re::menu::Kind;
    return {
        {"restart", "game", Kind::Action},
        {"exit_game", "game", Kind::Action},
        {"display_mode", "graphics", Kind::Choice, "display", "mode", 0, 0, 2, 1, kModes},
        {"borders", "graphics", Kind::Choice, nullptr, nullptr, 0, 0, 1, 1, kBorders},
        {"integer_scale", "graphics", Kind::Toggle, nullptr, nullptr, 1},
        {"widescreen", "graphics", Kind::Toggle, nullptr, nullptr, 1},
        {"hud_position", "graphics", Kind::Choice, nullptr, nullptr, 0, 0, 1, 1, kHudPlaces},
        {"ui_size", "graphics", Kind::Number, nullptr, nullptr, 1, 1, 4, 1},
        {"menu_key", "controls", Kind::Key, "keys", "menu", kDefaultMenuKey},
        {"game_language", "language", Kind::Choice, "game", "language", 0, 0, static_cast<int>(languages.size()) - 1, 1,
         languages.data()},
        {"god_mode", "developer", Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
        {"speed", "developer", Kind::Choice, nullptr, nullptr, 0, 0, 4, 1, kSpeedNames, true},
        {"info", "developer", Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
    };
}

std::string menu_label(re::string_view id) {
    for (const Label& l : kLabels)
        if (id == l.id) return l.text;
    return std::string(id);
}

re::menu::Store ini_store(const std::wstring& ini) {
    re::menu::Store s;
    s.read = [ini](const char* section, const char* key) -> re::optional<std::string> {
        const std::wstring v = ini_read(ini, widen(section).c_str(), widen(key).c_str());
        if (v.empty()) return re::nullopt;
        return narrow(v);
    };
    s.write = [ini](const char* section, const char* key, const std::string& value) {
        ini_write(ini, widen(section).c_str(), widen(key).c_str(), widen(value));
    };
    return s;
}

}  // namespace debug
}  // namespace evermore
