#include "debug/menu_entries.h"

#include "platform/os.h"

#include "core/utf8.h"
#include "debug/debug_keys.h"
#include "platform/settings_file.h"
#include "re/menu_standard.h"
#include "re/perf.h"
#include "re/settings_keys.h"
#include "world/room.h"

namespace evermore::debug {
namespace {

// Order of the launcher's choice "hz" (launcher.ini).
constexpr const char* kRates[] = {"hz_60", "hz_50"};
constexpr const char* kHudPlaces[] = {"edges", "center"};
constexpr const char* kSpeedNames[] = {"x1", "x2", "x4", "x8", "x16"};
// Order of game::Kit.
constexpr const char* kKits[] = {"kit_carried", "kit_new", "kit_everything"};
// Reihenfolge wie in renderer_choice.
constexpr const char* kRenderers[] = {"direct3d9", "gdi", "sdl2", "no_renderer"};

struct Label {
    const char* id;
    const char* text;
};

// Beschriftungen, Englisch (Europe): der Anfang der Sprachschnittstelle, eine andere Sprache bringt ihre eigene
// Tabelle.
constexpr Label kLabels[] = {
    {"saves", "Saves"},
    {"restart", "Restart game"},
    {"exit_game", "Exit game"},
    {"skip_intro", "Skip the intro"},
    {"hz", "Logic rate"},
    {"hz_60", "60 Hz"},
    {"hz_50", "50 Hz (like the European original)"},
    {"master_volume", "Master"},
    {"music_volume", "Music"},
    {"sfx_volume", "Effects"},
    {"developer", "Developer"},
    {"teleport_map", "Map"},
    {"teleport_kit", "Equipment"},
    {"teleport_go", "Teleport"},
    {"kit_carried", "As carried"},
    {"kit_new", "As in a new game"},
    {"kit_everything", "Everything"},
    {"on", "On"},
    {"off", "Off"},
    {"window", "Display mode"},
    {"windowed", "Window"},
    {"borderless", "Borderless"},
    {"fullscreen", "Exclusive"},
    {"borders", "Picture borders"},
    {"blur", "Blurred"},
    {"black", "Black"},
    {"integer_scale", "Whole-number scaling"},
    {"widescreen", "Widescreen"},
    {"hud_position", "HUD position"},
    {"edges", "At the edges"},
    {"center", "In the middle"},
    {"ui_size", "Interface size"},
    {"performance_display", "Performance display"},
    {"performance_corner", "Display corner"},
    {"small", "Small"},
    {"detailed", "Detailed"},
    {"top_left", "Top left"},
    {"top_right", "Top right"},
    {"bottom_left", "Bottom left"},
    {"bottom_right", "Bottom right"},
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
    {"renderer", "Renderer"},
    {"direct3d9", "Direct3D 9"},
    {"gdi", "GDI"},
    {"sdl2", "SDL2"},
    {"no_renderer", "None yet"},
};

}  // namespace

const std::vector<const char*>& default_languages() {
    static const std::vector<const char*> english = {"english"};
    return english;
}

std::vector<re::menu::Entry> menu_entries(const std::vector<const char*>& languages) {
    using re::menu::Entry;
    using re::menu::Kind;
    using re::menu::kTabCheats;
    using re::menu::kTabControls;
    using re::menu::kTabGame;
    using re::menu::kTabPicture;
    // Tab by tab in the family order (re/menu_standard.h). Ids are the keys of launcher.ini.
    std::vector<Entry> entries = {
        {"restart", kTabGame, Kind::Action},
        {"exit_game", kTabGame, Kind::Action},
    };
    const auto add = [&entries](const std::vector<Entry>& more) {
        entries.insert(entries.end(), more.begin(), more.end());
    };
    // No section: the engine reads it as a switch at the next start only.
    entries.push_back(re::menu::skip_intro_entry(nullptr));
    add({
        {"hz", kTabGame, Kind::Choice, nullptr, nullptr, 0, 0, 1, 1, kRates},
        {"game_language", kTabGame, Kind::Choice, "game", "language", 0, 0, static_cast<int>(languages.size()) - 1, 1,
         languages.data()},
    });
    // The index of the window row is the DisplayMode. Borders and scaling go to launcher.ini (game/menu_ui), so they
    // have no section. Not re::menu::window_entries: clang-tidy on Windows reports an uninitialised value inside it.
    add({
        {re::settings::kWindowKey, kTabPicture, Kind::Choice, "display", re::settings::kWindowKey, 0, 0, 2, 1,
         re::settings::kWindowValues},
        {re::settings::kIntegerScaleKey, kTabPicture, Kind::Toggle, nullptr, nullptr, 1},
        {re::settings::kBordersKey, kTabPicture, Kind::Choice, nullptr, nullptr, 0, 0, 1, 1,
         re::settings::kBordersValues},
    });
    add({
        {"widescreen", kTabPicture, Kind::Toggle, nullptr, nullptr, 1},
        {"hud_position", kTabPicture, Kind::Choice, nullptr, nullptr, 0, 0, 1, 1, kHudPlaces},
        {"ui_size", kTabPicture, Kind::Number, nullptr, nullptr, 1, 1, 4, 1},
    });
    add(re::perf::menu_entries(kTabPicture, "display"));
    // Nur Anzeige: MenuUi sperrt die Zeile und setzt sie aus Window::renderer().
    entries.push_back({"renderer", kTabPicture, Kind::Choice, nullptr, nullptr, 3, 0, 3, 1, kRenderers});
    add(re::menu::volume_entries("sound", {"master", "music", "sfx"}));
    entries.push_back(re::menu::menu_key_entry("keys"));
    add({
        {"teleport_map", kTabCheats, Kind::Number, nullptr, nullptr, 0, 0, kRoomCount - 1, 1, nullptr, true},
        {"teleport_kit", kTabCheats, Kind::Choice, nullptr, nullptr, 0, 0, 2, 1, kKits, true},
        {"teleport_go", kTabCheats, Kind::Action, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
        {"god_mode", "developer", Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
        {"speed", "developer", Kind::Choice, nullptr, nullptr, 0, 0, 4, 1, kSpeedNames, true},
        {"info", "developer", Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
    });
    return entries;
}

int renderer_choice(const std::string& name) {
    if (name == "Direct3D 9") return 0;
    if (name == "GDI") return 1;
    if (name == "SDL2") return 2;
    return 3;
}

std::string menu_label(std::string_view id) {
    for (const Label& l : kLabels)
        if (id == l.id) return l.text;
    return std::string(id);
}

std::string menu_hint(std::string_view id) {
    if (id == "skip_intro" || id == "hz") return "Applies from the next start with the launcher.";
    return {};
}

re::menu::Store ini_store(const std::wstring& ini) {
    re::menu::Store s;
    s.read = [ini](const char* section, const char* key) -> std::optional<std::string> {
        std::string v = read_setting(ini, section, key);
        if (v.empty()) return std::nullopt;
        return v;
    };
    s.write = [ini](const char* section, const char* key, const std::string& value) {
        write_setting(ini, section, key, value);
    };
    return s;
}

}  // namespace evermore::debug
