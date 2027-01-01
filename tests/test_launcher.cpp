// Every setting of the engine has a control in the launcher and developer switches have none (handbook chapter 11),
// the ini files of players keep working and the command line reaches the parser of the engine. The first tests read the
// sources beside the test program: a new switch in app/options.cpp without a control or a place in kCommandLineOnly
// turns the run red. The window itself is checked in tests/test_app.cpp.
#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>
#endif

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/background.h"
#include "core/utf8.h"
#include "debug/menu_entries.h"
#include "evermore_launcher.h"
#include "game/input.h"
#include "gfx/hud_position.h"
#include "options.h"
#include "platform/os.h"
#include "platform/settings_file.h"
#include "program_run.h"
#include "re/launcher/command.h"
#include "re/launcher/standard.h"
#include "re/launcher/system.h"
#include "re/menu.h"
#include "re/user_dir.h"

using namespace evermore;
using namespace re::launcher;
using evermore::test::check;
namespace ui = re::launcher::ui;

namespace {

struct Exempt {
    const char* name;
    const char* reason;
};

// Start switches for developers and unattended runs: no control in the launcher, they work on the command line and
// reach the game through the launcher as `-set -<switch>=<value>`.
constexpr const char* kCommandLineOnly[] = {
    "-check",
    "-version",
    "-help",
    "-room",
    "-start",
    "-goto",
    "-load",
    "-keys",
    "-speed",  // entry
    "-godmode",
    "-shot",
    "-shot-at",
    "-shots",
    "-quit",
    "-background",
    "-autopilot",
    "-autopilot-shift",
    "-showcase",
    "-showcase-record",
    "-showcase-nomusic",
    "-showcase-window",
    "-showcase-speed",
    "-showcase-sound",
    "-showcase-hold",
};

// Where the engine reads its ini files (section and expression for the key, as in the source).
constexpr Exempt kIniCovered[] = {
    {"display re::settings::kWindowKey", "Picture, Window mode (-mode); the engine stores the last one itself"},
    {"display \"mode\"", "the name of earlier releases for the window mode"},
    {"display re::settings::kWidthKey", "Picture, Window size"},
    {"display re::settings::kHeightKey", "Picture, Window size"},
    {"game \"language\"", "Game, Game language (-lang)"},
    {"keys p.key", "Controls, the twelve buttons of the pad"},
    {"keys re::settings::kMenuKeyKey", "Controls, Menu key"},
    {"keys \"menu\"", "the name of earlier releases for the menu key"},
    {"display \"performance_display\"", "Picture, Performance display"},
    {"display \"performance_corner\"", "Picture, Corner of the display"},
    {"launcher \"rom\"", "Your ROM"},
};

constexpr const char* kPadKeys[] = {"up", "down", "left", "right", "a", "b", "x", "y", "l", "r", "start", "select"};

std::filesystem::path repo() {
    return std::filesystem::path(__FILE__).parent_path().parent_path();
}

std::string content(const std::filesystem::path& file) {
    const std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// All switches the parser compares: a == L"-name".
std::vector<std::string> switches_in(const std::string& code) {
    const std::regex pattern("a == L\"(-[a-z-]+)\"");
    std::set<std::string> names;
    for (std::sregex_iterator it(code.begin(), code.end(), pattern), end; it != end; ++it) names.insert((*it)[1].str());
    return {names.begin(), names.end()};
}

std::set<std::string> keys_read() {
    // read_setting(<file>, "section", <key>) and settings.get("section", <key>); the file expression may hold brackets.
    const std::regex pattern(
        "(?:read_setting\\((?:[^,()]|\\([^()]*\\))+, |settings\\.get\\(|ini\\.get\\()\"([a-z_]+)\", "
        "((?:[^,()]|\\((?:[^()])*\\))+)\\)");
    std::set<std::string> reads;
    for (const char* dir : {"app", "engine"})
        for (const auto& entry : std::filesystem::recursive_directory_iterator(repo() / dir)) {
            if (entry.path().extension() != ".cpp") continue;
            const std::string code = content(entry.path());
            for (std::sregex_iterator it(code.begin(), code.end(), pattern), end; it != end; ++it)
                reads.insert((*it)[1].str() + " " + (*it)[2].str());
        }
    return reads;
}

std::string listed(const std::vector<std::string>& names) {
    std::string out;
    for (const std::string& name : names) out += " " + name;
    return out;
}

// Switches with both a control and a place in kCommandLineOnly, or with neither.
std::vector<std::string> misplaced(const Model& model, const std::vector<std::string>& found) {
    std::vector<std::string> out;
    for (const std::string& name : found) {
        const bool control = model.uncovered_switches({name}).empty();
        const bool command_line =
            std::find(std::begin(kCommandLineOnly), std::end(kCommandLineOnly), name) != std::end(kCommandLineOnly);
        if (control == command_line) out.push_back(name);
    }
    return out;
}

// The launcher without a window, in a folder of its own. Attended: it reads and writes the ini files there, as a
// player's does, without the environment switching it to the background (no env prefix).
struct Rig {
    ui::BoxView view{launcher::theme()};
    launcher::View named{launcher::theme()};
    launcher::Launcher launcher;
    std::filesystem::path dir;

    static Info attended() {
        Info i = evermore::launcher::info();
        i.env_prefix.clear();
        return i;
    }

    // Without folder: one of its own that no other test has. With `set` pairs the launcher is started as with
    // `-set PAIR ... -dump dump.txt`, which also switches it to the background: it reads no ini file then.
    explicit Rig(const std::string& own_ini = {}, const std::string& engine_ini = {}, std::filesystem::path folder = {},
                 const std::vector<std::string>& set = {})
        : launcher(attended(), named), dir(std::move(folder)) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        if (dir.empty())
            dir = std::filesystem::path(evermore::test::exe_dir()) / "launcher-model" / std::to_string(stamp);
        std::filesystem::create_directories(dir);
        if (!own_ini.empty()) std::ofstream(dir / "launcher.ini", std::ios::binary) << own_ini;
        if (!engine_ini.empty()) std::ofstream(dir / "evermore.ini", std::ios::binary) << engine_ini;
        named.attach(launcher);
        std::vector<std::string> args;
        if (!set.empty()) args = {"-dump", (dir / "dump.txt").u8string()};
        for (const std::string& pair : set) args.insert(args.end(), {"-set", pair});
        launcher.start(narrow(dir.wstring()), args);
    }
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;
    Rig(Rig&&) = delete;
    Rig& operator=(Rig&&) = delete;
    ~Rig() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    std::string value(const char* id) const { return launcher.model.value(id); }

    // What the launcher hands to the engine, read by the engine's parser. On Windows one command line that the system
    // splits again, elsewhere the arguments one by one.
    Options engine() const {
        std::vector<std::wstring> args;
#ifdef _WIN32
        const std::wstring line = L"evermore.exe " + widen(join_command_line(launcher.model.arguments()));
        int argc = 0;
        wchar_t** argv = CommandLineToArgvW(line.c_str(), &argc);
        for (int i = 1; argv && i < argc; ++i) args.emplace_back(argv[i]);
        // NOLINTNEXTLINE(bugprone-multi-level-implicit-pointer-conversion): LocalFree takes void*.
        LocalFree(argv);
#else
        for (const std::string& arg : launcher.model.arguments()) args.push_back(widen(arg));
#endif
        return parse_options(args);
    }

    // The command line -dump writes: the controls and behind them what -set handed over.
    Options dumped() {
        check(launcher.run_switches() == 0, "the launcher takes its switches");
        std::string line = content(dir / "dump.txt");
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
        std::vector<std::wstring> args;
        for (const std::string& arg : split_command_line(line)) args.push_back(widen(arg));
        return parse_options(args);
    }
};

}  // namespace

EVERMORE_TEST(launcher_covers_every_switch) {
    const std::string code = content(repo() / "app" / "options.cpp");
    const std::vector<std::string> found = switches_in(code);
    check(found.size() >= 20, "switches found in app/options.cpp: " + std::to_string(found.size()));
    const Rig rig;
    const Model& model = rig.launcher.model;
    check(misplaced(model, found).empty(),
          "a control or a place in kCommandLineOnly, not both and not neither:" + listed(misplaced(model, found)));
    for (const char* name : kCommandLineOnly)
        check(std::find(found.begin(), found.end(), name) != found.end(),
              std::string("a switch of the engine: ") + name);
    for (const Control& control : model.controls()) {
        if (!control.has_arg) continue;
        const std::string name = control.arg.form == Form::Flag ? control.arg.on.at(0) : control.arg.name;
        check(std::find(found.begin(), found.end(), name) != found.end(), "the engine does not know " + name);
    }
    const std::string usage = usage_text();
    for (const std::string& name : found) check(usage.find(name) != std::string::npos, "-help names " + name);
    // Counter check: an invented switch in the parser is noticed.
    const std::string with_new = code + "\n} else if (a == L\"-brandnew\") {\n";
    check(misplaced(model, switches_in(with_new)) == std::vector<std::string>{"-brandnew"}, "-brandnew is reported");
}

EVERMORE_TEST(launcher_follows_the_standard_pages) {
    const Rig rig;
    const std::vector<std::string> problems = standard_problems(rig.launcher.model);
    check(problems.empty(), "pages:" + listed(problems));
}

EVERMORE_TEST(launcher_covers_every_ini_key) {
    std::set<std::string> known;
    for (const Exempt& e : kIniCovered) known.insert(e.name);
    const std::set<std::string> reads = keys_read();
    std::string found;
    for (const std::string& r : reads) found += " [" + r + "]";
    check(reads == known, "the engine reads exactly the known ini keys:" + found);
    const Rig rig;
    std::vector<std::pair<std::string, std::string>> keys{{"keys", "menu_key"}};
    for (const char* key : kPadKeys) keys.emplace_back("keys", key);
    check(rig.launcher.model.uncovered_keys("game", keys).empty(), "every key of evermore.ini [keys] has a control");
}

EVERMORE_TEST(launcher_keeps_ini_files_of_players) {
    // As the launcher before wrote it, with lines of developer switches it no longer has.
    const std::string own =
        "[launcher]\r\nrom=C:\\spiele\\rom.sfc\r\nroom=5\r\nskip_intro=0\r\nhz=1\r\nlanguage=german\r\nmode=2\r\n"
        "borders=1\r\ninteger=0\r\nmenu_key=F9\r\nwidescreen=0\r\nhud=1\r\nui_scale=3\r\nrenderer=1\r\nstart=\r\n"
        "goto=300\r\nkeys_file=\r\nspeed=3\r\nload=2\r\nsram=C:\\spiele\\stand.srm\r\n;mine\r\n";
    Rig rig(own);
    check(rig.value("-rom").empty() && rig.value("game_dir") == "C:\\spiele\\rom.sfc",
          "the ROM: " + rig.value("game_dir"));
    const Options o = rig.engine();
    check(o.error.empty(), "no message of the engine: " + narrow(o.error));
    check(o.skip_intro == false && o.logic_hz == 50 && o.lang == "german" && o.mode == DisplayMode::Borderless &&
              o.border == BorderMode::Black && !o.integer_scale && o.wide == false && o.hud_inset == kHudCenter &&
              o.ui_scale == 3 && o.renderer == "gdi" && o.sram == L"C:\\spiele\\stand.srm",
          "every old setting arrives at the engine");
    check(parse_options({L"-hud", L"edges"}).hud_inset == 0 && parse_options({L"-hud", L"center"}).hud_inset == 100 &&
              parse_options({L"-hud", L"50"}).hud_inset == 50 && !parse_options({L"-hud", L"15"}).error.empty() &&
              !parse_options({L"-hud", L"110"}).error.empty(),
          "-hud keeps the old switches and accepts 10% steps");
    const Rig edges("[launcher]\r\nhud=0\r\n");
    check(edges.engine().hud_inset == kHudEdges, "legacy edges in the launcher");
    const bool background = background_mode();
    set_background_mode(false);
    check(start_options({}, rig.dir).hud_inset == kHudCenter, "legacy center at standalone start");
    check(start_options({}, edges.dir).hud_inset == kHudEdges, "legacy edges at standalone start");
    set_background_mode(background);
    check(o.menu_key == "F9", "the menu key of the earlier launcher: " + o.menu_key);
    // Nothing changed, yet the renamed setting moves to its name of today.
    std::string after = own;
    after.erase(after.find("integer=0\r\n"), 11);
    after += "integer_scale=0\r\n";
    check(rig.launcher.save() && content(rig.dir / "launcher.ini") == after,
          "only the renamed line moved: " + content(rig.dir / "launcher.ini"));
    rig.launcher.set("-wide", "1");
    check(rig.launcher.save(), "save");
    after.replace(after.find("widescreen=0"), 12, "widescreen=1");
    check(content(rig.dir / "launcher.ini") == after, "only the changed line: " + content(rig.dir / "launcher.ini"));
}

EVERMORE_TEST(launcher_shares_the_menu_key_and_the_buttons_with_the_game) {
    // The internal menu of the game writes [keys] menu_key in evermore.ini: it wins over what a launcher stored
    // earlier.
    const std::string engine_ini = "[display]\r\nwindow=windowed\r\n[keys]\r\nmenu_key=F11\r\na=K\r\n";
    Rig rig("[launcher]\r\nmenu_key=F10\r\n", engine_ini);
    check(rig.engine().menu_key == "F11", "the key chosen in the game: " + rig.engine().menu_key);
    check(rig.value("a") == "K" && rig.value("up") == "Up" && rig.value("select") == "Backspace",
          "buttons: the file, else the defaults of the engine");
    check(rig.launcher.save() && content(rig.dir / "evermore.ini") == engine_ini, "nothing changed, nothing written");
    rig.launcher.set("b", "J,Space");
    rig.launcher.set("menu_key", "F4");
    check(rig.launcher.save(), "save");
    check(content(rig.dir / "evermore.ini") ==
              "[display]\r\nwindow=windowed\r\n[keys]\r\nmenu_key=F4\r\na=K\r\nb=J,Space\r\n",
          "written where the engine reads it: " + content(rig.dir / "evermore.ini"));
}

EVERMORE_TEST(launcher_starts_with_the_key_chosen_in_the_menu_of_the_game) {
    // Change and save through the store of the menu (MenuUi::apply), then build the launcher's engine command line.
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "re-evermore-test-menu-to-launcher.ini";
    std::filesystem::remove(file);
    re::menu::Hooks hooks;
    hooks.key_name = [](int vk) { return game::key_name(vk); };
    hooks.key_code = [](std::string_view name) { return game::key_code(name); };
    re::menu::Menu menu(debug::menu_entries(), hooks);
    menu.set("menu_key", VK_F11);
    menu.save(debug::ini_store(file.wstring()));
    Rig rig("[launcher]\r\nmenu_key=F9\r\n", content(file));
    check(rig.engine().menu_key == "F11", "the key chosen in the game: " + rig.engine().menu_key);
    std::filesystem::remove(file);
}

// The ini files as the last release wrote them (launcher.ini by the launcher and the menu of the game, evermore.ini by
// the game): every control of the launcher and the engine get what the player had chosen.
EVERMORE_TEST(launcher_reads_the_names_of_the_last_release) {
    const std::string own =
        "[launcher]\r\nrom=C:\\spiele\\rom.sfc\r\nmode=2\r\nborders=1\r\ninteger=0\r\nrenderer=1\r\n"
        "skip_intro=0\r\ncheats=1\r\n";
    const std::string engine = "[display]\r\nmode=exclusive\r\n[keys]\r\nmenu=F9\r\n";
    Rig rig(own, engine);
    const std::vector<std::pair<const char*, const char*>> shown{
        {"window", "borderless"}, {"borders", "black"}, {"integer_scale", "0"}, {"renderer", "gdi"},
        {"skip_intro", "0"},      {"cheats", "1"},      {"menu_key", "F9"}};
    for (const auto& [id, value] : shown) check(rig.value(id) == value, std::string(id) + ": " + rig.value(id));
    const Options o = rig.engine();
    check(o.error.empty() && o.mode == DisplayMode::Borderless && o.border == BorderMode::Black && !o.integer_scale &&
              o.renderer == "gdi" && o.skip_intro == false && o.cheats && o.menu_key == "F9",
          "the engine gets the same: " + narrow(o.error));
    check(setting_problems(rig.launcher.model).empty(), "names:" + listed(setting_problems(rig.launcher.model)));
    check(standard_problems(rig.launcher.model).empty(), "pages");

    // The game started without the launcher reads evermore.ini itself.
    const std::filesystem::path ini = rig.dir / "evermore.ini";
    check(saved_display_mode(ini) == DisplayMode::Exclusive, "the display mode under its old name");
    std::vector<std::string> errors;
    check(game::load_key_map(ini.wstring(), errors).menu() == VK_F9 && errors.empty(), "the menu key, old name");

    // The next save moves them to the names of today.
    check(rig.launcher.save(), "save");
    check(content(ini) == "[display]\r\nwindow=borderless\r\n[keys]\r\nmenu_key=F9\r\n", "moved: " + content(ini));
    check(saved_display_mode(ini) == DisplayMode::Borderless, "and read back");
    check(game::load_key_map(ini.wstring(), errors).menu() == VK_F9, "the menu key, new name");
    const Rig again(content(rig.dir / "launcher.ini"), content(ini));
    for (const auto& [id, value] : shown)
        check(again.value(id) == value, std::string("again ") + id + ": " + again.value(id));
}

EVERMORE_TEST(report_f10_settings_survive_a_standalone_or_launcher_restart) {
    const Rig rig("[launcher]\r\nwide_spell_targets=1\r\n");
    const auto engine_ini = rig.dir / "evermore.ini";
    const auto launcher_ini = rig.dir / "launcher.ini";
    write_setting(engine_ini, "game", "language", "french");
    const std::vector<const char*> languages{"english", "german"};
    re::menu::Hooks hooks;
    hooks.key_name = game::key_name;
    re::menu::Menu menu(debug::menu_entries(languages), hooks);
    for (const char* id : {"skip_intro", "integer_scale", "widescreen"}) menu.set(id, 0);
    for (const char* id : {"window", "borders", "hz", "game_language"}) menu.set(id, 1);
    menu.set("zoom", 2);
    menu.set("hud_position", 5);
    menu.set("ui_size", 3);
    for (const char* id : {"master_volume", "music_volume", "sfx_volume"}) menu.set(id, 40);
    menu.set("performance_display", 2);
    menu.set("performance_corner", 3);
    menu.set("menu_key", VK_F11);
    for (const char* id : kPadKeys) menu.set_keys(id, {'K'});
    menu.save(debug::ini_store(engine_ini.wstring()));

    const auto same_settings = [](const Options& actual, const Options& expected, const std::string& start) {
        check(actual.error.empty(), start + ": valid options");
        check(actual.mode == expected.mode, start + ": window mode");
        check(actual.border == expected.border, start + ": picture borders");
        check(actual.integer_scale == expected.integer_scale, start + ": integer scaling");
        check(actual.zoom == expected.zoom, start + ": zoom");
        check(actual.logic_hz == expected.logic_hz, start + ": logic rate");
        check(actual.skip_intro == expected.skip_intro, start + ": skip intro");
        check(actual.wide == expected.wide, start + ": widescreen");
        check(actual.hud_inset == expected.hud_inset, start + ": HUD position");
        check(actual.ui_scale == expected.ui_scale, start + ": HUD size");
        check(actual.lang == expected.lang, start + ": language");
    };
    const Options saved =
        parse_options({L"-mode",    L"borderless", L"-borders", L"black", L"-integer", L"off",   L"-hz",
                       L"50",       L"-skipintro", L"off",      L"-wide", L"off",      L"-hud",  L"50",
                       L"-uiscale", L"3",          L"-zoom",    L"2x",    L"-lang",    L"german"});
    const std::vector<std::wstring> cli{
        L"-mode", L"window", L"-borders", L"blur",  L"-integer", L"on", L"-hz",   L"60",      L"-skipintro", L"on",
        L"-wide", L"on",     L"-hud",     L"edges", L"-uiscale", L"1",  L"-lang", L"english", L"-zoom",      L"auto"};
    check(!parse_options({L"-zoom", L"5x"}).error.empty(), "unknown zoom is rejected");
    const bool background = background_mode();
    set_background_mode(false);
    same_settings(start_options({}, rig.dir), saved, "standalone restart");
    same_settings(start_options(cli, rig.dir), parse_options(cli), "explicit defaults");
    same_settings(start_options({L"-background"}, rig.dir), Options{}, "background switch");
    same_settings(start_options({L"-rom", L"x.sfc", L"-shot", L"x.bmp", L"-shot-at", L"12"}, rig.dir), Options{},
                  "capture");
    set_background_mode(true);
    same_settings(start_options({}, rig.dir), Options{}, "background environment");
    set_background_mode(background);

    const Rig again(content(launcher_ini), content(engine_ini));
    const Options launched = again.engine();
    const auto args = again.launcher.model.arguments();
    check(std::find(args.begin(), args.end(), "-widespells") == args.end(), "launcher ignores old spell targeting");
    same_settings(launched, saved, "launcher restart");
    check(launched.menu_key == "F11", "launcher: menu key");
    check(launched.volumes.master == 40 && launched.volumes.music == 40 && launched.volumes.sfx == 40,
          "launcher: all volume sliders");
    check(again.value("performance_display") == "detailed", "launcher: performance level");
    check(again.value("performance_corner") == "bottom_right", "launcher: performance corner");
    std::vector<std::string> errors;
    const auto keys = game::load_key_map(engine_ini.wstring(), errors);
    check(errors.empty() && keys.menu() == VK_F11, "standalone: menu key");
    for (const PadButton& button : kPadButtons) {
        check(keys.keys(button.pad) == std::vector<int>{'K'}, std::string("standalone: ") + button.key);
        check(again.value(button.key) == "K", std::string("launcher: ") + button.key);
    }
}

EVERMORE_TEST(launcher_window_size_is_shared_with_the_game) {
    Rig rig;
    check(rig.launcher.model.set(re::settings::kWindowSizeId, "1280x720"), "launcher selects the streaming preset");
    check(rig.launcher.save(), "launcher stores the game settings");
    const auto engine_ini = rig.dir / "evermore.ini";
    re::menu::Menu menu(debug::menu_entries(debug::default_languages()), {});
    menu.load(debug::ini_store(engine_ini.wstring()));
    check(menu.window_size() == re::WindowSize{1280, 720}, "F10 reads the launcher preset");
    menu.set_window_size({1440, 900});
    menu.save(debug::ini_store(engine_ini.wstring()));
    const Rig restarted({}, content(engine_ini));
    check(restarted.value(re::settings::kWindowSizeId) == "1440x900", "launcher reads the game's size pair");
    const bool background = background_mode();
    set_background_mode(false);
    check(start_options({}, rig.dir).window_size == re::WindowSize{1440, 900}, "standalone start reads the same pair");
    check(start_options({L"-background"}, rig.dir).window_size.automatic(), "background start ignores the pair");
    write_setting(engine_ini, "display", re::settings::kHeightKey, "900junk");
    check(start_options({}, rig.dir).window_size.automatic(), "a malformed dimension falls back to Automatic");
    set_background_mode(background);
}

// The sliders are stored in evermore.ini, where the menu of the game writes them, and reach the engine as switches.
EVERMORE_TEST(launcher_volume_sliders_reach_the_engine_and_evermore_ini) {
    Rig rig({}, "[sound]\r\nmusic_volume=40\r\n");
    check(rig.value("music_volume") == "40" && rig.value("sfx_volume") == "100",
          "the file, else full volume: " + rig.value("music_volume"));
    rig.launcher.set("master_volume", "50");
    rig.launcher.set("sfx_volume", "0");
    const Options o = rig.engine();
    check(o.error.empty() && o.volumes.master == 50 && o.volumes.music == 40 && o.volumes.sfx == 0,
          "-mastervolume, -musicvolume, -sfxvolume: " + narrow(o.error));
    const game::Volumes heard = o.volumes.over({});
    check(heard.music_percent() == 20 && heard.effects_percent() == 0, "the master scales both");
    check(rig.launcher.save(), "save");
    check(content(rig.dir / "evermore.ini") == "[sound]\r\nmusic_volume=40\r\nmaster_volume=50\r\nsfx_volume=0\r\n",
          "written: " + content(rig.dir / "evermore.ini"));
    check(!parse_options({L"-musicvolume", L"101"}).error.empty(), "101 is refused");
    check(!parse_options({L"-sfxvolume", L"-5"}).error.empty(), "-5 is refused");
}

// Earlier launchers had these controls and stored them: the lines stay in the file and start nothing.
EVERMORE_TEST(launcher_drops_the_developer_switches_of_older_versions) {
    const std::string own =
        "[launcher]\r\nroom=5\r\nstart=72\r\ngoto=300\r\nkeys_file=C:\\k.txt\r\nload=2\r\nspeed=3\r\n";
    Rig rig(own);
    const Options o = rig.engine();
    check(o.error.empty() && !o.room && o.start.empty() && o.goto_frame < 0 && o.keys_file.empty() && o.load.empty() &&
              o.speed == Options{}.speed,
          "no old line starts anything: " + narrow(o.error));
    check(rig.launcher.save() && content(rig.dir / "launcher.ini") == own, "nothing changed, nothing written");
}

EVERMORE_TEST(launcher_passes_a_switch_without_a_control) {
    Rig rig({}, {}, {},
            {"-room=3", "-start=a\\\"b", "-goto=18500", "-keys=@C:\\k\\\\", "-speed=8", "-load=9",
             "-shot=\\\\server\\freigabe\\", "-shot-at=3450", "-quit=2.5", "-background", "-godmode=on"});
    rig.launcher.set("game_dir", "C:\\Spiele mit Leerzeichen\\");
    rig.launcher.set("-sram", "C:\\Meine Spiele\\stand.srm");
    const Options o = rig.dumped();
    check(o.error.empty(), "no message of the engine: " + narrow(o.error));
    check(o.rom == L"C:\\Spiele mit Leerzeichen\\" && o.room == 3 && o.start == "a\\\"b" && o.goto_frame == 18500 &&
              o.keys_file == L"C:\\k\\\\" && o.speed == 8 && o.load == L"9" && o.sram == L"C:\\Meine Spiele\\stand.srm",
          "where it starts arrived, escaped values unchanged");
    check(o.shot == L"\\\\server\\freigabe\\" && o.shot_at == 3450 && o.quit_after == 2.5 && o.background && o.god_mode,
          "pictures and unattended runs arrived");
}

// The autopilot plays from power-on: the remembered save file stays behind, or the engine refuses the start.
EVERMORE_TEST(launcher_autopilot_leaves_entry_points_behind) {
    const std::vector<std::vector<std::string>> pilots{
        {"-autopilot", "route"}, {"-showcase"}, {"-showcase-record", "run.mp4"}, {}};
    for (const std::vector<std::string>& pilot : pilots) {
        std::vector<std::string> args{"-rom", "x.sfc", "-sram", "stand.srm"};
        args.insert(args.end(), pilot.begin(), pilot.end());
        launcher::leave_save_file_for_autopilot(args);
        std::vector<std::wstring> wide;
        wide.reserve(args.size());
        for (const std::string& arg : args) wide.push_back(widen(arg));
        const Options o = parse_options(wide);
        check(o.error.empty() && o.sram.empty() == !pilot.empty(),
              (pilot.empty() ? std::string("a normal start keeps it") : pilot.front()) + ": " + narrow(o.error));
    }
}

EVERMORE_TEST(launcher_gamepad) {
    Rig rig;
    rig.named.resize(1120, 780, 1);
    rig.named.set_motion(false);
    rig.named.show("controls", "up");
    const auto file = std::filesystem::path(evermore::test::out_dir()) / "launcher-gamepad.png";
    check(rig.named.screenshot(file.u8string()), "Controls page");
    check(rig.value("-gamepad") == "1" && rig.engine().gamepad, "game pad on by default");
    rig.launcher.set("-gamepad", "0");
    check(!rig.engine().gamepad && rig.launcher.save(), "launcher sends and saves -gamepad off");
    const bool background = background_mode();
    set_background_mode(false);
    check(!start_options({}, rig.dir).gamepad, "standalone start reads gamepad=0");
    check(start_options({L"-gamepad", L"on"}, rig.dir).gamepad, "command line overrides launcher.ini");
    set_background_mode(background);
    check(!parse_options({L"-gamepad", L"maybe"}).error.empty(), "invalid game pad setting");
}

EVERMORE_TEST(launcher_box_takes_keys_as_the_game_spells_them) {
    Rig rig;
    const auto bind = [&](const char* id, int code) {
        rig.launcher.set(id, "");
        rig.named.show("controls", id);
        ui::KeyInput enter;
        enter.key = ui::Key::Enter;
        rig.named.key(enter);
        ui::KeyInput input;
        input.code = code;
        input.name = "ignored";
        rig.named.key(input);
        return rig.value(id);
    };
    check(bind("a", VK_PRIOR) == "PageUp", "Page up: " + rig.value("a"));
    check(bind("b", VK_OEM_PLUS) == "=", "plus: " + rig.value("b"));
    check(bind("menu_key", VK_F4) == "F4", "F4: " + rig.value("menu_key"));
    check(rig.engine().menu_key == "F4", "the engine takes it");
}

EVERMORE_TEST(launcher_box_moves_a_key_and_saves_each_changed_button) {
    Rig rig({}, "[keys]\r\nx=D,W\r\ny=\r\n");
    check(rig.value("a") == "D" && rig.value("x") == "D,W" && !rig.launcher.model.key_conflicts().empty(),
          "the launcher loads and reports an old duplicate");
    rig.named.resize(1120, 780, 1);
    rig.named.set_motion(false);
    rig.named.show("controls", "b");
    const auto proof = [&](const char* name) {
        const auto file = std::filesystem::path(evermore::test::out_dir()) / name;
        check(rig.named.screenshot(file.u8string()), name);
    };
    const auto capture = [&](int code) {
        ui::KeyInput enter;
        enter.key = ui::Key::Enter;
        rig.named.key(enter);
        ui::KeyInput input;
        input.code = code;
        rig.named.key(input);
    };
    proof("launcher-controls-before.png");
    capture('D');
    check(rig.value("a") == "none" && rig.value("b") == "D" && rig.value("x") == "W",
          "B takes D from every owner and X keeps W");
    proof("launcher-controls-after.png");
    capture(VK_F10);
    check(rig.value("b") == "D" && rig.value("menu_key") == "F10", "the launcher refuses the menu shortcut");
    check(rig.launcher.save(), "save the changed rows");
    const auto ini = rig.dir / "evermore.ini";
    std::vector<std::string> errors;
    const auto saved = game::load_key_map(ini.wstring(), errors);
    check(errors.empty() && saved.keys(Pad::A).empty() && saved.keys(Pad::B) == std::vector<int>{'D'} &&
              saved.keys(Pad::X) == std::vector<int>{'W'} &&
              saved.keys(Pad::Y) == game::KeyMap::defaults().keys(Pad::Y),
          "the game sees D only on B and still uses the default for an old blank entry");
    const Rig restarted({}, content(ini));
    check(restarted.value("a") == "none" && restarted.value("b") == "D" && restarted.value("x") == "W" &&
              restarted.launcher.model.key_conflicts().empty(),
          "the launcher reloads the same bindings without a conflict");
}

EVERMORE_TEST(launcher_refuses_a_missing_or_wrong_rom) {
    Rig rig;
    rig.launcher.set("game_dir", "Z:\\missing.sfc");
    check(!rig.launcher.folder_state().ok && !rig.launcher.play_problem().empty(), "a missing file blocks Play");
    std::ofstream(rig.dir / "junk.sfc", std::ios::binary) << std::string(1024, 'x');
    rig.launcher.set("game_dir", narrow((rig.dir / "junk.sfc").wstring()));
    check(!rig.launcher.folder_state().ok, "an unknown file blocks Play: " + rig.launcher.folder_state().text);
}

EVERMORE_TEST(report_start_failure) {
    const auto user = evermore::test::fresh_folder("report-start-user");
    const auto stale_log = user / "re-evermore" / "evermore.log";
    std::filesystem::create_directories(stale_log.parent_path());
    std::ofstream(stale_log) << "Earlier start from a read-only folder";
    const std::string appdata = env_value("APPDATA");
    set_env("APPDATA", user.u8string());
    const Info game = launcher::info();
    const std::filesystem::path folder = evermore::test::exe_dir();
    const auto missing_rom = (user / "missing.sfc").u8string();
    const auto run = evermore::test::run_game(folder, {"-rom", missing_rom, "-check"});
    const std::string shown = re::data_file(game.id, folder.u8string(), game.log_file);
    set_env("APPDATA", appdata);
    check(run.exit_code == 3 && run.log.find("missing.sfc") != std::string::npos, "the game logs the failed start");
    check(!game.log_file.empty() && std::filesystem::u8path(shown) == folder / "evermore.log",
          "the launcher names the log of this start: " + shown);
    std::error_code ec;
    std::filesystem::remove_all(user, ec);
}

EVERMORE_TEST(launcher_theme_is_readable) {
    const std::vector<std::string> problems = ui::theme_problems(launcher::theme());
    check(problems.empty(), "colours:" + listed(problems));
    check(!launcher::theme().title.empty() && !launcher::theme().icon.empty(), "title picture and icon are in the exe");
}

// A program folder and a ROM with umlauts and Cyrillic letters: what the launcher stores, the game reads back.
EVERMORE_TEST(report_folder_names_launcher) {
    const auto folder = evermore::test::fresh_folder(u8"report-launcher Größe Игры 2");
    const auto roms = folder / std::filesystem::u8path(u8"ROMs Мой ü");  // not beside the program
    std::filesystem::create_directories(roms);
    const auto rom = roms / std::filesystem::u8path(u8"Мой ром.sfc");
    evermore::test::write_made_up_rom(rom);
    evermore::test::install_game(folder);

    Rig rig({}, {}, folder);
    const std::filesystem::path save = roms / std::filesystem::u8path(u8"Сейв.srm");
    rig.launcher.set("game_dir", rom.u8string());
    rig.launcher.set("-sram", save.u8string());
    rig.launcher.set("b", "J,Space");
    check(rig.launcher.save(), "save");
    check(std::filesystem::exists(folder / "evermore.ini"), "evermore.ini beside the program");

    const std::wstring ini = (folder / "launcher.ini").wstring();
    check(widen(read_setting(ini, "launcher", "rom")) == rom.wstring(),
          "the ROM as the game reads it: " + read_setting(ini, "launcher", "rom"));
    check(widen(read_setting(ini, "launcher", "sram")) == save.wstring(), "the save file");

    const evermore::test::GameRun run = evermore::test::run_game(folder, {});
    check(run.exit_code == evermore::test::kUnknownRomExit && run.log.find(rom.u8string()) != std::string::npos,
          "the game takes that ROM: " + std::to_string(run.exit_code) + " " + run.error + "\n" + run.log);

    const Rig again({}, {}, folder);
    check(again.value("game_dir") == rom.u8string() && again.value("-sram") == save.u8string(),
          "the launcher reads it back: " + again.value("game_dir"));
}
