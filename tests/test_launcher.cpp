// Every start switch and every ini key of the engine has a control in the launcher (handbook chapter 11), the ini files
// of players keep working and the command line reaches the parser of the engine. The first tests read the sources
// beside the test program: a new switch in app/options.cpp without a control turns the run red. The window itself is
// checked in tests/test_app.cpp.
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
#include "core/utf8.h"
#include "debug/menu_entries.h"
#include "evermore_launcher.h"
#include "game/input.h"
#include "options.h"
#include "platform/os.h"
#include "platform/settings_file.h"
#include "program_run.h"
#include "re/launcher/command.h"
#include "re/menu.h"

using namespace evermore;
using namespace re::launcher;
using evermore::test::check;
namespace ui = re::launcher::ui;

namespace {

struct Exempt {
    const char* name;
    const char* reason;
};

// Switches without a control, each with the reason.
constexpr Exempt kSwitchExempt[] = {
    {"-check", "only checks the ROM and ends; the launcher checks it with the same code and shows the result"},
    {"-version", "writes the version to the log; the launcher shows it on the title picture"},
    {"-help", "lists the switches in the log; in the launcher every switch has a control"},
    {"-autopilot-shift", "a test run over many start offsets (tools/autopilot_sweep.py), nothing for players"},
};

// Where the engine reads its ini files (section and expression for the key, as in the source).
constexpr Exempt kIniCovered[] = {
    {"display \"mode\"", "Picture, Display mode (-mode); the engine stores the last one itself"},
    {"game \"language\"", "Game, Game language (-lang)"},
    {"keys std::string(p.name)", "Controls, the twelve buttons of the pad"},
    {"keys \"menu\"", "Controls, Internal menu"},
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

// Switches without a control and without an exception.
std::vector<std::string> uncovered(const Model& model, std::vector<std::string> found) {
    for (const Exempt& e : kSwitchExempt) found.erase(std::remove(found.begin(), found.end(), e.name), found.end());
    return model.uncovered_switches(found);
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

    // Without folder: one of its own that no other test has.
    explicit Rig(const std::string& own_ini = {}, const std::string& engine_ini = {}, std::filesystem::path folder = {})
        : launcher(attended(), named), dir(std::move(folder)) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        if (dir.empty())
            dir = std::filesystem::path(evermore::test::exe_dir()) / "launcher-model" / std::to_string(stamp);
        std::filesystem::create_directories(dir);
        if (!own_ini.empty()) std::ofstream(dir / "launcher.ini", std::ios::binary) << own_ini;
        if (!engine_ini.empty()) std::ofstream(dir / "evermore.ini", std::ios::binary) << engine_ini;
        named.attach(launcher);
        launcher.start(narrow(dir.wstring()), {});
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
};

}  // namespace

EVERMORE_TEST(launcher_covers_every_switch) {
    const std::string code = content(repo() / "app" / "options.cpp");
    const std::vector<std::string> found = switches_in(code);
    check(found.size() >= 20, "switches found in app/options.cpp: " + std::to_string(found.size()));
    const Rig rig;
    const Model& model = rig.launcher.model;
    check(uncovered(model, found).empty(), "no control for" + listed(uncovered(model, found)));
    for (const Control& control : model.controls()) {
        if (!control.has_arg) continue;
        const std::string name = control.arg.form == Form::Flag ? control.arg.on.at(0) : control.arg.name;
        check(std::find(found.begin(), found.end(), name) != found.end(), "the engine does not know " + name);
    }
    const std::string usage = usage_text();
    for (const std::string& name : found) check(usage.find(name) != std::string::npos, "-help names " + name);
    // Counter check: an invented switch in the parser is noticed.
    const std::string with_new = code + "\n} else if (a == L\"-brandnew\") {\n";
    check(uncovered(model, switches_in(with_new)) == std::vector<std::string>{"-brandnew"}, "-brandnew is reported");
}

EVERMORE_TEST(launcher_covers_every_ini_key) {
    std::set<std::string> known;
    for (const Exempt& e : kIniCovered) known.insert(e.name);
    const std::set<std::string> reads = keys_read();
    std::string found;
    for (const std::string& r : reads) found += " [" + r + "]";
    check(reads == known, "the engine reads exactly the known ini keys:" + found);
    const Rig rig;
    std::vector<std::pair<std::string, std::string>> keys{{"keys", "menu"}};
    for (const char* key : kPadKeys) keys.emplace_back("keys", key);
    check(rig.launcher.model.uncovered_keys("game", keys).empty(), "every key of evermore.ini [keys] has a control");
}

EVERMORE_TEST(launcher_keeps_ini_files_of_players) {
    // As the launcher before wrote it. It also remembered the developer switches room to load: they stay in the file,
    // but no longer start the game somewhere else.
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
              o.border == BorderMode::Black && !o.integer_scale && o.wide == false && o.hud_edges == false &&
              o.ui_scale == 3 && o.renderer == "gdi" && o.sram == L"C:\\spiele\\stand.srm",
          "every old setting arrives at the engine");
    check(o.speed == Options{}.speed && o.load.empty() && !o.room && o.goto_frame < 0, "no old developer switch does");
    check(o.menu_key == "F9", "the menu key of the earlier launcher: " + o.menu_key);
    check(rig.launcher.save() && content(rig.dir / "launcher.ini") == own, "nothing changed, nothing written");
    rig.launcher.set("-wide", "1");
    check(rig.launcher.save(), "save");
    std::string after = own;
    after.replace(after.find("widescreen=0"), 12, "widescreen=1");
    check(content(rig.dir / "launcher.ini") == after, "only the changed line: " + content(rig.dir / "launcher.ini"));
}

EVERMORE_TEST(launcher_shares_the_menu_key_and_the_buttons_with_the_game) {
    // The internal menu of the game writes [keys] menu in evermore.ini: it wins over what a launcher stored earlier.
    const std::string engine_ini = "[display]\r\nmode=window\r\n[keys]\r\nmenu=F11\r\na=K\r\n";
    Rig rig("[launcher]\r\nmenu_key=F10\r\n", engine_ini);
    check(rig.engine().menu_key == "F11", "the key chosen in the game: " + rig.engine().menu_key);
    check(rig.value("a") == "K" && rig.value("up") == "Up" && rig.value("select") == "Backspace",
          "buttons: the file, else the defaults of the engine");
    check(rig.launcher.save() && content(rig.dir / "evermore.ini") == engine_ini, "nothing changed, nothing written");
    rig.launcher.set("b", "J,Space");
    rig.launcher.set("-menukey", "F4");
    check(rig.launcher.save(), "save");
    check(content(rig.dir / "evermore.ini") == "[display]\r\nmode=window\r\n[keys]\r\nmenu=F4\r\na=K\r\nb=J,Space\r\n",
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

EVERMORE_TEST(launcher_passes_developer_switches_and_stores_none_of_the_once_ones) {
    Rig rig;
    const std::pair<const char*, const char*> values[] = {{"-room", "3"},
                                                          {"-start", "a\\\"b"},
                                                          {"-goto", "18500"},
                                                          {"-keys", "C:\\k\\\\"},
                                                          {"-speed", "3"},
                                                          {"-load", "9"},
                                                          {"-sram", "C:\\Meine Spiele\\stand.srm"},
                                                          {"-shot", "\\\\server\\freigabe\\"},
                                                          {"-shot-at", "3450"},
                                                          {"-quit", "2.5"},
                                                          {"-background", "1"},
                                                          {"-godmode", "1"}};
    rig.launcher.set("game_dir", "C:\\Spiele mit Leerzeichen\\");
    for (const auto& [id, value] : values) check(rig.launcher.set(id, value), std::string("set ") + id);
    const Options o = rig.engine();
    check(o.error.empty(), "no message of the engine: " + narrow(o.error));
    check(o.rom == L"C:\\Spiele mit Leerzeichen\\" && o.room == 3 && o.start == "a\\\"b" && o.goto_frame == 18500 &&
              o.keys_file == L"C:\\k\\\\" && o.speed == 8 && o.load == L"9" && o.sram == L"C:\\Meine Spiele\\stand.srm",
          "where it starts arrived, escaped values unchanged");
    check(o.shot == L"\\\\server\\freigabe\\" && o.shot_at == 3450 && o.quit_after == 2.5 && o.background && o.god_mode,
          "pictures and unattended runs arrived");
    check(rig.launcher.save(), "save");
    const std::string ini = content(rig.dir / "launcher.ini");
    for (const char* once : {"room", "start=", "goto", "keys_file", "speed", "load", "shot", "quit=", "background",
                             "godmode", "autopilot", "showcase", "freigabe"})
        check(ini.find(once) == std::string::npos, std::string("for one start only: ") + once + " in " + ini);
    const std::wstring file = (rig.dir / "launcher.ini").wstring();
    const re::IniFile stored = load_settings(file);
    check(stored.get("launcher", "sram") == "C:\\Meine Spiele\\stand.srm", "the save file is remembered: " + ini);
}

EVERMORE_TEST(launcher_autopilot_leaves_entry_points_behind) {
    Rig rig;
    rig.launcher.set("-room", "3");
    rig.launcher.set("-goto", "5");
    rig.launcher.set("-load", "1");
    rig.launcher.set("-shot-at", "7");
    for (const char* id : {"-showcase", "-showcase-sound", "-showcase-hold"}) rig.launcher.set(id, "1");
    rig.launcher.set("-showcase-window", "-1280,0,640,560");
    rig.launcher.set("-showcase-speed", "4");
    rig.launcher.set("game_dir", "x.sfc");
    const Options w = rig.engine();
    check(w.error.empty() && w.showcase && w.showcase_window == Rect{-1280, 0, 640, 560} && w.showcase_speed == 4 &&
              w.showcase_sound && w.showcase_hold && !w.room && w.goto_frame < 0 && w.load.empty(),
          "watching the autopilot, remembered entry points stay behind: " + narrow(w.error));
    rig.launcher.set("-showcase-record", "C:\\Meine Spiele\\lauf.mp4");
    rig.launcher.set("-showcase-nomusic", "1");
    const Options v = rig.engine();
    check(v.error.empty() && v.showcase_nomusic, "a video without music: " + narrow(v.error));
    check(v.error.empty() && v.showcase_record == L"C:\\Meine Spiele\\lauf.mp4" && !v.showcase, "a video instead");
    rig.launcher.set("-showcase-record", "");
    rig.launcher.set("-showcase", "0");
    rig.launcher.set("-showcase-nomusic", "0");
    rig.launcher.set("-autopilot", "C:\\Meine Spiele\\route");
    const Options a = rig.engine();
    check(a.error.empty() && a.autopilot == L"C:\\Meine Spiele\\route" && !a.showcase && !a.room,
          "the autopilot without a window: " + narrow(a.error));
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
    check(bind("a", VK_PRIOR) == "Pageup", "Page up: " + rig.value("a"));
    check(bind("b", VK_OEM_PLUS) == "Plus", "plus: " + rig.value("b"));
    check(bind("-menukey", VK_F4) == "F4", "F4: " + rig.value("-menukey"));
    check(rig.engine().menu_key == "F4", "the engine takes it");
}

EVERMORE_TEST(launcher_refuses_a_missing_or_wrong_rom) {
    Rig rig;
    rig.launcher.set("game_dir", "Z:\\missing.sfc");
    check(!rig.launcher.folder_state().ok && !rig.launcher.play_problem().empty(), "a missing file blocks Play");
    std::ofstream(rig.dir / "junk.sfc", std::ios::binary) << std::string(1024, 'x');
    rig.launcher.set("game_dir", narrow((rig.dir / "junk.sfc").wstring()));
    check(!rig.launcher.folder_state().ok, "an unknown file blocks Play: " + rig.launcher.folder_state().text);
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
