// Gerüst des internen Menüs (re/menu.h aus anvil, HANDBUCH.md Abschnitt 37, dessen Fälle liegen in anvil):
// evermores Einträge, die Taste, die es öffnet, F10 lädt nicht mehr.
#include "os_compat.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "check.h"
#include "debug/debug_keys.h"
#include "debug/menu_entries.h"
#include "game/input.h"
#include "options.h"
#include "platform/display.h"
#include "platform/settings_file.h"
#include "re/menu.h"
#include "re/menu_standard.h"

using namespace evermore;
using namespace evermore::test;
namespace m = re::menu;

EVERMORE_TEST(menu_entries_of_evermore_round_trip_through_evermore_ini) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "re-evermore-test-menu-entries.ini";
    std::filesystem::remove(file);
    write_setting(file.wstring(), "display", "window", "fullscreen");
    write_setting(file.wstring(), "keys", "menu_key", "F11");
    write_setting(file.wstring(), "keys", "b", "K");
    m::Hooks h;
    h.key_code = [](std::string_view n) { return game::key_code(n); };
    h.key_name = [](int vk) { return vk == VK_F11 ? std::string("F11") : std::string("F10"); };
    m::Menu menu(debug::menu_entries(), h);
    const m::Store store = debug::ini_store(file.wstring());
    menu.load(store);
    check(menu.value("window") == 2 && menu.value("menu_key") == VK_F11, "Anzeigemodus und Menütaste aus evermore.ini");
    check(display_mode_name(DisplayMode::Exclusive) == std::wstring(L"exclusive"), "Name wie ihn die Engine schreibt");
    check(display_mode_setting(DisplayMode::Exclusive) == std::string("fullscreen"), "the word of the ini");
    menu.set("window", 1);
    menu.save(store);
    const std::string buf = read_setting(file.wstring(), "display", "window");
    const std::string pad = read_setting(file.wstring(), "keys", "b");
    check(buf == "borderless" && pad == "K", "geschrieben, die Belegung der Pad-Tasten bleibt");
    check(menu.tabs() == std::vector<std::string>{"Game", "Picture", "Sound", "Controls"},
          "tabs: Game, Picture, Sound, Controls");
    std::filesystem::remove(file);
}

EVERMORE_TEST(menu_entries_follow_the_family_standard) {
    const std::vector<m::Entry> entries = debug::menu_entries();
    for (const std::string& problem : m::standard_problems(entries.data(), entries.size())) check(false, problem);
}

// The files of players: what the game does not know survives a change of one value, byte for byte.
EVERMORE_TEST(menu_settings_write_changes_only_its_line) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "re-evermore-test-keep.ini";
    const std::string before = "; mine\r\n[display]\r\nmode=window\r\nunknown = 7\r\n\r\n[keys]\r\nb=K,Space\r\n";
    std::ofstream(file, std::ios::binary | std::ios::trunc) << before;
    std::vector<std::string> errors;
    check(game::load_key_map(file.wstring(), errors).keys(Pad::B).size() == 2 && errors.empty(), "b=K,Space");
    check(write_setting(file, "display", "mode", "borderless"), "written");
    std::ifstream in(file, std::ios::binary);
    const std::string after((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string expected = before;
    expected.replace(expected.find("window"), 6, "borderless");
    check(after == expected, "only the mode changed: " + after);
    in.close();
    std::filesystem::remove(file);
}

// The twelve pad keys: rows of several keys on the tab Controls, in [keys] of evermore.ini.
EVERMORE_TEST(menu_pad_keys_keep_their_lists_and_leave_unknown_keys) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "re-evermore-test-padkeys.ini";
    std::filesystem::remove(file);
    write_setting(file.wstring(), "keys", "b", "K,Space");
    write_setting(file.wstring(), "keys", "mine", "1");
    const m::Store store = debug::ini_store(file.wstring());
    m::Menu menu(debug::menu_entries(), {});
    menu.load(store);
    check(menu.keys("b") == std::vector<int>({'K', VK_SPACE}), "b=K,Space");
    check(menu.keys("up") == std::vector<int>({VK_UP}), "a button the file does not name has its default");
    menu.set_keys("a", {'J'});
    menu.save(store);
    check(read_setting(file.wstring(), "keys", "b") == "K,Space", "both keys stay when another button changes");
    menu.set_keys("b", {'K', VK_SPACE, 'M'});
    menu.save(store);
    std::vector<std::string> errors;
    check(game::load_key_map(file.wstring(), errors).keys(Pad::B) == std::vector<int>({'K', VK_SPACE, 'M'}), "added");
    menu.set_keys("b", {'M'});
    menu.save(store);
    const game::KeyMap map = game::load_key_map(file.wstring(), errors);
    check(map.keys(Pad::B) == std::vector<int>({'M'}) && map.keys(Pad::A) == std::vector<int>({'J'}), "cleared");
    check(errors.empty() && read_setting(file.wstring(), "keys", "mine") == "1", "the unknown key survives");
    std::filesystem::remove(file);
}

// The rows the launcher reads go to launcher.ini beside evermore.ini, in the launcher's words.
EVERMORE_TEST(menu_rows_of_the_launcher_go_to_launcher_ini) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "re-evermore-test-launcher-rows";
    std::filesystem::create_directories(dir);
    const std::filesystem::path own = dir / "launcher.ini", engine = dir / "evermore.ini";
    std::filesystem::remove(own);
    std::filesystem::remove(engine);
    m::Menu menu(debug::menu_entries(), {});
    for (const char* id : {"skip_intro", "integer_scale", "widescreen"}) menu.set(id, 0);
    menu.set("borders", 1);
    menu.set("hz", 1);
    menu.set("hud_position", 5);
    menu.set("ui_size", 3);
    menu.save(debug::ini_store(engine.wstring()));
    const std::pair<const char*, const char*> want[] = {
        {"skip_intro", "0"}, {"integer_scale", "0"}, {"widescreen", "0"}, {"borders", "black"},
        {"hz", "1"},         {"hud", "50"},          {"ui_scale", "3"}};
    for (const auto& [key, value] : want)
        check(read_setting(own.wstring(), "launcher", key) == value,
              std::string(key) + ": " + read_setting(own.wstring(), "launcher", key));
    check(read_setting(engine.wstring(), "launcher", "hz").empty(), "not in evermore.ini");
    std::filesystem::remove_all(dir);
}

EVERMORE_TEST(menu_key_opens_and_f10_no_longer_loads) {
    debug::DebugInput input;
    debug::DebugState state;
    int down_key = 0;
    const debug::KeyDown down = [&](int vk) { return vk == down_key; };
    const auto press = [&](int vk) {
        down_key = vk;
        const debug::DebugActions a = input.update(down, state);
        down_key = 0;
        input.update(down, state);
        return a;
    };
    check(!press(VK_F10).load && state.menu, "F10 öffnet das Menü und lädt nicht");
    press(VK_F10);
    check(!state.menu, "F10 schließt es wieder");
    check(press(VK_F9).load, "F9 lädt");
    input.set_menu_key(VK_F11);
    press(VK_F10);
    check(!state.menu, "mit eigener Menütaste öffnet F10 nichts mehr");
    press(VK_F11);
    check(state.menu, "die eigene Menütaste öffnet");
    press(VK_ESCAPE);
    check(!state.menu, "Esc schließt weiter");
    press(VK_ESCAPE);
    check(state.menu, "Esc öffnet weiter");
}

EVERMORE_TEST(menu_key_comes_from_the_ini) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "re-evermore-test-menukey.ini";
    std::filesystem::remove(file);
    std::vector<std::string> errors;
    check(game::load_key_map(file.wstring(), errors).menu() == VK_F10, "ohne ini: F10");
    write_setting(file.wstring(), "keys", "menu", "F11");
    check(game::load_key_map(file.wstring(), errors).menu() == VK_F11 && errors.empty(), "[keys] menu=F11");
    write_setting(file.wstring(), "keys", "menu", "Quatsch");
    check(game::load_key_map(file.wstring(), errors).menu() == VK_F10 && errors.size() == 1,
          "unbekannter Name: F10 und eine Meldung");
    std::filesystem::remove(file);
}

EVERMORE_TEST(menu_volume_rows_round_trip_through_evermore_ini) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "re-evermore-test-volumes.ini";
    std::filesystem::remove(file);
    write_setting(file.wstring(), "sound", "music_volume", "35");
    const m::Store store = debug::ini_store(file.wstring());
    m::Menu menu(debug::menu_entries(), {});
    menu.load(store);
    check(menu.value("music_volume") == 35 && menu.value("sfx_volume") == 100 && menu.value("master_volume") == 100,
          "the file, else full volume");
    menu.set("music_volume", 70);
    menu.set("sfx_volume", 0);
    menu.save(store);
    m::Menu again(debug::menu_entries(), {});
    again.load(store);
    check(again.value("music_volume") == 70 && again.value("sfx_volume") == 0, "both rows read back");
    check(read_setting(file.wstring(), "sound", "master_volume").empty(), "an untouched row is not written");
    std::filesystem::remove(file);
}
