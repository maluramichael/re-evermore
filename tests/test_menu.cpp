// Gerüst des internen Menüs (staging/include/re/menu.h, HANDBUCH.md Abschnitt 37) und die Taste, die es öffnet:
// Navigation, Werte aus und in die ini, Entwicklerreiter, Zeichnen über Rückrufe, F10 lädt nicht mehr.
#include <windows.h>

#include <filesystem>
#include <map>
#include <string>
#include <utility>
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

namespace {

constexpr const char* kModes[] = {"window", "borderless", "exclusive"};

std::vector<m::Entry> entries() {
    return {
        {"mode", "graphics", m::Kind::Choice, "display", "mode", 0, 0, 2, 1, kModes},
        {"integer", "graphics", m::Kind::Toggle, "display", "integer", 1},
        {"volume", "sound", m::Kind::Number, "sound", "volume", 5, 0, 10, 5},
        {"menu_key", "controls", m::Kind::Key, "keys", "menu", VK_F10},
        {"god_mode", "developer", m::Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
    };
}

m::Hooks hooks() {
    m::Hooks h;
    h.key_name = [](int vk) { return vk == VK_F10 ? std::string("F10") : vk == VK_F11 ? "F11" : std::to_string(vk); };
    h.key_code = [](std::string_view n) { return n == "F10" ? VK_F10 : n == "F11" ? VK_F11 : -1; };
    return h;
}

// Ini im Speicher; Schlüssel, die das Menü nicht kennt, bleiben stehen.
struct MemoryIni {
    std::map<std::string, std::string> v;
    m::Store store() {
        m::Store s;
        s.read = [this](const char* sec, const char* key) -> std::optional<std::string> {
            const auto it = v.find(std::string(sec) + "/" + key);
            return it == v.end() ? std::nullopt : std::optional<std::string>(it->second);
        };
        s.write = [this](const char* sec, const char* key, const std::string& val) {
            v[std::string(sec) + "/" + key] = val;
        };
        return s;
    }
};

}  // namespace

EVERMORE_TEST(menu_navigates_tabs_rows_and_values) {
    m::Menu menu(entries(), hooks());
    menu.open();
    check(menu.is_open() && menu.tabs() == std::vector<std::string>{"graphics", "sound", "controls"},
          "Reiter in der Reihenfolge der Einträge, der Entwicklerreiter fehlt");
    menu.nav(m::Nav::Right);  // mode: window -> borderless
    menu.nav(m::Nav::Left);
    menu.nav(m::Nav::Left);  // ringsum auf exclusive
    check(menu.value("mode") == 2, "Auswahl läuft ringsum");
    menu.nav(m::Nav::Down);
    menu.nav(m::Nav::Activate);
    check(menu.value("integer") == 0, "Aktivieren schaltet den Haken um");
    menu.nav(m::Nav::NextTab);
    for (int i = 0; i < 4; ++i) menu.nav(m::Nav::Right);
    check(menu.value("volume") == 10, "Zahl bleibt an der Grenze (5 + 4 * 5 begrenzt auf 10)");
    menu.nav(m::Nav::NextTab);
    menu.nav(m::Nav::Activate);
    check(menu.capturing() && menu.shown(*menu.rows()[0]) == "...",
          "Aktivieren auf einer Tastenzeile fängt die nächste Taste");
    check(menu.capture(VK_F11) && menu.value("menu_key") == VK_F11 && !menu.capturing(), "Taste übernommen");
    menu.nav(m::Nav::Back);
    check(!menu.is_open(), "Zurück schließt");
    menu.set_developer(true);
    check(menu.tabs().back() == "developer", "Entwicklerreiter nur nach set_developer");
}

EVERMORE_TEST(menu_ini_round_trip_keeps_unknown_keys) {
    MemoryIni ini;
    ini.v["display/mode"] = "exclusive";
    ini.v["display/integer"] = "7";  // außerhalb des Bereichs: Vorgabe
    ini.v["keys/menu"] = "F11";
    ini.v["display/unknown"] = "bleibt";
    m::Menu menu(entries(), hooks());
    menu.load(ini.store());
    check(menu.value("mode") == 2 && menu.value("integer") == 1 && menu.value("volume") == 5 &&
              menu.value("menu_key") == VK_F11,
          "Werte gelesen, ungültige und fehlende gelten als Vorgabe");
    menu.set("volume", 3);
    menu.save(ini.store());
    check(ini.v["sound/volume"] == "3" && ini.v["display/mode"] == "exclusive" && ini.v["keys/menu"] == "F11" &&
              ini.v["display/unknown"] == "bleibt" && !ini.v.contains("/") && ini.v.size() == 5,
          "geschrieben wie gelesen, unbekannter Schlüssel und Zeilen ohne Ini-Schlüssel unberührt");
}

EVERMORE_TEST(menu_never_opens_when_not_allowed) {
    m::Menu menu(entries(), hooks());
    menu.set_allowed(false);
    menu.open();
    menu.toggle();
    check(!menu.is_open(), "Hintergrundmodus und Autopilot: das Menü öffnet nie");
}

EVERMORE_TEST(menu_draws_through_callbacks_in_virtual_pixels) {
    m::Menu menu(entries(), hooks());
    std::vector<std::string> texts;
    int fills = 0;
    m::Canvas c;
    c.fill = [&](int, int, int, int, std::uint32_t) { ++fills; };
    c.text = [&](int, int, const std::string& t, std::uint32_t) { texts.push_back(t); };
    c.text_width = [](const std::string& t) { return static_cast<int>(t.size()) * 8; };
    menu.draw(c, 320, 240);
    check(fills == 0 && texts.empty(), "geschlossen: nichts gezeichnet");
    menu.open();
    menu.draw(c, 320, 240, 2);
    check(
        fills == 1 && texts.size() == 3 + 2 * 2 && texts[0] == "graphics" && texts[3] == "mode" && texts[4] == "window",
        "Fenster, Reiter, Zeilen mit Beschriftung und Wert");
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
    check(menu.tabs() == std::vector<std::string>{"saves", "graphics", "controls"},
          "Reiter: Spielstände, Grafik, Steuerung");
    std::filesystem::remove(file);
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
