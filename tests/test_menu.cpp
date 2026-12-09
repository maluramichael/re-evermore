// Gerüst des internen Menüs (common/include/re/menu.h, HANDBUCH.md Abschnitt 37, dessen Fälle liegen im Playbook):
// evermores Einträge, die Taste, die es öffnet, F10 lädt nicht mehr.
#include <windows.h>

#include <filesystem>
#include <string>
#include <vector>

#include "check.h"
#include "debug/debug_keys.h"
#include "debug/menu_entries.h"
#include "game/input.h"
#include "options.h"
#include "platform/display.h"
#include "re/menu.h"

using namespace evermore;
using namespace evermore::test;
namespace m = re::menu;

EVERMORE_TEST(menu_entries_of_evermore_round_trip_through_evermore_ini) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "re-evermore-test-menu-entries.ini";
    std::filesystem::remove(file);
    WritePrivateProfileStringW(L"display", L"mode", L"exclusive", file.c_str());
    WritePrivateProfileStringW(L"keys", L"menu", L"F11", file.c_str());
    WritePrivateProfileStringW(L"keys", L"b", L"K", file.c_str());
    m::Hooks h;
    h.key_code = [](std::string_view n) { return game::key_code(n); };
    h.key_name = [](int vk) { return vk == VK_F11 ? std::string("F11") : std::string("F10"); };
    m::Menu menu(debug::menu_entries(), h);
    const m::Store store = debug::ini_store(file.wstring());
    menu.load(store);
    check(menu.value("display_mode") == 2 && menu.value("menu_key") == VK_F11,
          "Anzeigemodus und Menütaste aus evermore.ini");
    check(display_mode_name(DisplayMode::Exclusive) == std::wstring(L"exclusive"), "Name wie ihn die Engine schreibt");
    menu.set("display_mode", 1);
    menu.save(store);
    wchar_t buf[32] = {};
    GetPrivateProfileStringW(L"display", L"mode", L"", buf, 32, file.c_str());
    wchar_t pad[32] = {};
    GetPrivateProfileStringW(L"keys", L"b", L"", pad, 32, file.c_str());
    check(std::wstring(buf) == L"borderless" && std::wstring(pad) == L"K",
          "geschrieben, die Belegung der Pad-Tasten bleibt");
    check(menu.tabs() == std::vector<std::string>{"game", "graphics", "controls", "language"},
          "Reiter: Spiel, Grafik, Steuerung, Sprache");
    std::filesystem::remove(file);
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
    WritePrivateProfileStringW(L"keys", L"menu", L"F11", file.c_str());
    check(game::load_key_map(file.wstring(), errors).menu() == VK_F11 && errors.empty(), "[keys] menu=F11");
    WritePrivateProfileStringW(L"keys", L"menu", L"Quatsch", file.c_str());
    check(game::load_key_map(file.wstring(), errors).menu() == VK_F10 && errors.size() == 1,
          "unbekannter Name: F10 und eine Meldung");
    std::filesystem::remove(file);
}
