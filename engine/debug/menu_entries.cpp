#include "debug/menu_entries.h"

#include "platform/os.h"

#include "core/utf8.h"
#include "debug/debug_keys.h"
#include "gfx/hud_position.h"
#include "platform/settings_file.h"
#include "re/key_names.h"
#include "re/menu_standard.h"
#include "re/perf.h"
#include "re/settings_keys.h"
#include "scene/pad.h"
#include "world/room.h"

namespace evermore::debug {
namespace {

// Order of the launcher's choice "hz" (launcher.ini).
constexpr const char* kRates[] = {"hz_60", "hz_50"};
constexpr const char* kSpeedNames[] = {"x1", "x2", "x4", "x8", "x16"};
// Order of game::Kit.
constexpr const char* kKits[] = {"kit_carried", "kit_new", "kit_everything"};
// Values of the alchemy rows, in the order of set_alchemy_place.
constexpr const char* kFormulaValues[] = {
    "formula_0",  "formula_1",  "formula_2",  "formula_3",  "formula_4",  "formula_5",  "formula_6",  "formula_7",
    "formula_8",  "formula_9",  "formula_10", "formula_11", "formula_12", "formula_13", "formula_14", "formula_15",
    "formula_16", "formula_17", "formula_18", "formula_19", "formula_20", "formula_21", "formula_22", "formula_23",
    "formula_24", "formula_25", "formula_26", "formula_27", "formula_28", "formula_29", "formula_30", "formula_31",
    "formula_32", "formula_33", "formula_34", "formula_35"};
static_assert(std::size(kFormulaValues) == kFormulaChoices);
// Order as in renderer_choice.
constexpr const char* kRenderers[] = {"direct3d9", "gdi", "sdl2", "no_renderer"};

// The words of launcher.ini for the choices whose names here are labels too.
constexpr std::pair<std::string_view, const char*> kLauncherWords[] = {{"hz_60", "0"}, {"hz_50", "1"}};
constexpr const char* kLauncherIni = "launcher.ini";
constexpr const char* kLauncherSection = "launcher";

// A row the launcher offers as well: saved where it reads it.
re::menu::Entry shared_with_launcher(re::menu::Entry e, const char* key) {
    e.section = kLauncherSection;
    e.key = key;
    e.file = kLauncherIni;
    return e;
}

struct Label {
    const char* id;
    const char* text;
};

// Labels, English (Europe): the start of the language interface, another language brings its own table.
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
    {"alchemy", "Alchemy"},
    {"ring_place_0", "Ring place 1"},
    {"ring_place_1", "Ring place 2"},
    {"ring_place_2", "Ring place 3"},
    {"ring_place_3", "Ring place 4"},
    {"ring_place_4", "Ring place 5"},
    {"ring_place_5", "Ring place 6"},
    {"ring_place_6", "Ring place 7"},
    {"ring_place_7", "Ring place 8"},
    {"ring_place_8", "Ring place 9"},
    {"cheats", "Cheats"},
    {"max_damage", "999 damage"},
    {"walk_through_walls", "Walk through walls"},
    {"teleport_map", "Map"},
    {"teleport_kit", "Gear after teleport"},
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
    {"zoom", "Zoom"},
    {"auto", "Automatic"},
    {"widescreen", "Widescreen"},
    {"wide_spell_targets", "Widescreen spell targeting"},
    {"hud_position", "HUD position"},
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
    {"key_list_hint", "Press a key to add it, or one of the list to remove it. Esc cancels."},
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

void add_cheat_entries(std::vector<re::menu::Entry>& entries) {
    using re::menu::Kind;
    using re::menu::kTabCheats;
    entries.insert(
        entries.end(),
        {
            {"teleport_map", kTabCheats, Kind::Number, nullptr, nullptr, 0, 0, kRoomCount - 1, 1, nullptr, true},
            {"teleport_kit", kTabCheats, Kind::Choice, nullptr, nullptr, 0, 0, 2, 1, kKits, true},
            {"teleport_go", kTabCheats, Kind::Action, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
            {"max_damage", kTabCheats, Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
            {"walk_through_walls", kTabCheats, Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
            {"wide_spell_targets", kTabCheats, Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
        });
    for (const PartyCheatRow& row : kPartyCheatRows)
        entries.push_back({row.id, kTabCheats, Kind::Action, nullptr, nullptr, 0, 0, 1, 1, nullptr, true});
    for (const char* place : kRingPlaceRows)
        entries.push_back(
            {place, kTabAlchemy, Kind::Choice, nullptr, nullptr, 0, 0, kFormulaChoices - 1, 1, kFormulaValues, true});
}

}  // namespace

int formula_choice_of(std::string_view id) {
    for (int i = 0; i < kFormulaChoices; ++i)
        if (id == kFormulaValues[i]) return i;
    return -1;
}

const std::vector<const char*>& default_languages() {
    static const std::vector<const char*> english = {"english"};
    return english;
}

std::vector<re::menu::Entry> menu_entries(const std::vector<const char*>& languages) {
    using re::menu::Entry;
    using re::menu::Kind;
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
    entries.push_back(shared_with_launcher(re::menu::skip_intro_entry(nullptr), re::settings::kSkipIntroKey));
    add({
        shared_with_launcher({"hz", kTabGame, Kind::Choice, nullptr, nullptr, 0, 0, 1, 1, kRates}, "hz"),
        {"game_language", kTabGame, Kind::Choice, kLauncherSection, "language", 0, 0,
         static_cast<int>(languages.size()) - 1, 1, languages.data(), false, kLauncherIni},
        {"cheats", kTabGame, Kind::Toggle},
    });
    // The index of the window row is the DisplayMode. Not re::menu::window_entries: clang-tidy on Windows reports an
    // uninitialised value inside it.
    add({
        {re::settings::kWindowKey, kTabPicture, Kind::Choice, "display", re::settings::kWindowKey, 0, 0, 2, 1,
         re::settings::kWindowValues},
        re::menu::window_size_entry("display"),
        shared_with_launcher({re::settings::kIntegerScaleKey, kTabPicture, Kind::Toggle, nullptr, nullptr, 1},
                             re::settings::kIntegerScaleKey),
        shared_with_launcher({re::settings::kBordersKey, kTabPicture, Kind::Choice, nullptr, nullptr, 0, 0, 1, 1,
                              re::settings::kBordersValues},
                             re::settings::kBordersKey),
        shared_with_launcher(re::menu::zoom_entry(nullptr), re::settings::kZoomKey),
        shared_with_launcher({"widescreen", kTabPicture, Kind::Toggle, nullptr, nullptr, 1}, "widescreen"),
        shared_with_launcher({"hud_position", kTabPicture, Kind::Choice, nullptr, nullptr, kHudEdges, kHudEdges,
                              kHudCenter / kHudPositionStep, 1, kHudPositionLabels},
                             "hud"),
        shared_with_launcher({"ui_size", kTabPicture, Kind::Number, nullptr, nullptr, 1, 1, 4, 1}, "ui_scale"),
    });
    add(re::perf::menu_entries(kTabPicture, "display"));
    // Display only: MenuUi locks the row and sets it from Window::renderer().
    entries.push_back({"renderer", kTabPicture, Kind::Choice, nullptr, nullptr, 3, 0, 3, 1, kRenderers});
    add(re::menu::volume_entries("sound", {"master", "music", "sfx"}));
    for (const PadButton& b : kPadButtons)
        entries.push_back({b.key, kTabControls, Kind::KeyList, "keys", b.key, re::key_from_name(b.default_key)});
    entries.push_back(re::menu::menu_key_entry("keys"));
    add_cheat_entries(entries);
    add({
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
    for (const PartyCheatRow& row : kPartyCheatRows)
        if (id == row.id) return row.label;
    for (const PadButton& b : kPadButtons)
        if (id == b.key) return b.label;
    return std::string(id);
}

std::string menu_hint(std::string_view id) {
    if (id == "skip_intro" || id == "hz") return "Applies the next time you start the game.";
    if (id == "wide_spell_targets") return "Spells can target active enemies visible in the wider view.";
    if (id == "hud_position") return "0% at the edges, 100% in the original view.";
    if (id == "cheats") return "Shows Cheats and Developer. Off ends their active switches.";
    if (id.substr(0, 10) == "ring_place") return "Works on a playable map. Gives the ingredients, 99 each.";
    if (id == "teleport_kit" || id == "teleport_go") return "Changed equipment stays. Load an older save to undo it.";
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
    s.write_file = [ini](const char* file, const char* section, const char* key, const std::string& value) {
        std::string word = value;
        if (std::string_view(key) == "hud") word = hud_position_setting(parse_hud_position(value).value_or(kHudEdges));
        for (const auto& [name, stored] : kLauncherWords)
            if (value == name) word = stored;
        write_setting(std::filesystem::path(ini).parent_path() / file, section, key, word);
    };
    return s;
}

}  // namespace evermore::debug
