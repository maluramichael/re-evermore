#include "evermore_launcher.h"

#include <algorithm>

#include "core/utf8.h"
#include "debug/debug_keys.h"
#include "game/input.h"
#include "re/file.h"
#include "re/key_names.h"
#include "re/launcher/performance.h"
#include "re/launcher/standard.h"
#include "rom/rom_check.h"
#include "text/language.h"

extern const unsigned char evermore_title[], evermore_lettering[], evermore_spine[], evermore_icon[];
extern const unsigned int evermore_title_size, evermore_lettering_size, evermore_spine_size, evermore_icon_size;

namespace evermore::launcher {

using namespace re::launcher;
namespace ui = re::launcher::ui;

namespace {

// The keys of evermore.ini [keys], in the order of the controls page.
constexpr struct {
    Pad pad;
    const char *key, *label, *group;
} kPads[] = {{Pad::Up, "up", "Up", "Move"},
             {Pad::Down, "down", "Down", "Move"},
             {Pad::Left, "left", "Left", "Move"},
             {Pad::Right, "right", "Right", "Move"},
             {Pad::A, "a", "A button", "Buttons"},
             {Pad::B, "b", "B button", "Buttons"},
             {Pad::X, "x", "X button", "Buttons"},
             {Pad::Y, "y", "Y button", "Buttons"},
             {Pad::L, "l", "L button", "Buttons"},
             {Pad::R, "r", "R button", "Buttons"},
             {Pad::Start, "start", "Start", "Buttons"},
             {Pad::Select, "select", "Select", "Buttons"}};

// Every name game::key_code knows.
std::vector<std::string> engine_keys() {
    std::vector<std::string> names;
    for (int vk = 1; vk < 256; ++vk) {
        if (*re::key_name(vk)) names.push_back(game::key_name(vk));
    }
    return names;
}

std::string rom_languages(const std::string& file) {
    std::vector<std::uint8_t> bytes;
    const std::wstring path = widen(file);
    load_rom(path, bytes);
    std::string line = "English";
    for (const TextLanguage& l : find_text_languages(bytes, std::filesystem::path(path).parent_path())) {
        const std::string name = l.name;
        line += name == "german" ? ", Deutsch" : name == "french" ? ", Français" : ", Español";
    }
    return line;
}

// Where a stored setting stands: its page, its switch (also its id), its label and its key in launcher.ini.
struct Stored {
    const char *page, *name, *label, *key;
};

// A choice or field that is stored in launcher.ini and passed to the engine.
Control& setting(Model& model, Kind kind, const Stored& at) {
    return model.add(at.page, kind, at.name, at.label).stored("own", "launcher", at.key).as_switch(at.name);
}

// An on/off switch of the engine, stored in launcher.ini.
Control& flag(Model& model, const Stored& at, const char* value) {
    Control& c = model.add(at.page, Kind::Check, at.name, at.label);
    c.stored("own", "launcher", at.key);
    return c.with_default(value).as_flag({at.name, "on"}, {at.name, "off"});
}

void add_game_page(Model& model) {
    add_standard_page(model, "game");
    flag(model, {"game", "-skipintro", "Skip the intro", "skip_intro"}, "1").with_help("Logos, opening and prologue.");
    setting(model, Kind::Choice, {"game", "-lang", "Game language", "language"})
        .with_choices({{"english", "English"}, {"german", "Deutsch"}, {"french", "Français"}, {"spanish", "Español"}})
        .with_default("english")
        .with_help("German, French and Spanish need that release's ROM in the folder of yours.");
    setting(model, Kind::Choice, {"game", "-hz", "Logic rate", "hz"})
        .with_choices({{"0", "60 Hz", "60"}, {"1", "50 Hz (like the European original)", "50"}})
        .with_default("0");
    flag(model, {"game", "-cheats", "Cheats", "cheats"}, "0")
        .with_help("F10 then has the tabs Cheats (teleport into any map) and Developer.");
    Control& sram = setting(model, Kind::Path, {"game", "-sram", "Save file (.srm)", "sram"});
    sram.path_kind = PathKind::OpenFile;
    sram.filter = "Save file|*.srm";
}

void add_picture_page(Model& model) {
    add_standard_page(model, "picture");
    Control& mode = setting(model, Kind::Choice, {"picture", "-mode", "Display mode", "mode"})
                        .with_choices({{"0", "As last used"},
                                       {"1", "Window", "window"},
                                       {"2", "Borderless fullscreen", "borderless"},
                                       {"3", "Exclusive fullscreen", "exclusive"}})
                        .with_default("0");
    mode.arg.none = "0";
    setting(model, Kind::Choice, {"picture", "-renderer", "Renderer", "renderer"})
        .with_choices({{"0", "Automatic (Direct3D 9)", "auto"}, {"1", "Software (GDI)", "gdi"}})
        .with_default("0");
    setting(model, Kind::Choice, {"picture", "-borders", "Borders around the picture", "borders"})
        .with_choices({{"0", "Blurred picture", "blur"}, {"1", "Black", "black"}})
        .with_default("0");
    flag(model, {"picture", "-integer", "Whole-number scaling", "integer"}, "1");
    flag(model, {"picture", "-wide", "Widescreen", "widescreen"}, "1").with_help("Shows more of the map at the sides.");
    setting(model, Kind::Choice, {"picture", "-hud", "HUD position", "hud"})
        .with_choices({{"0", "At the window edges", "edges"}, {"1", "In the middle", "center"}})
        .with_default("0")
        .in_group("HUD");
    setting(model, Kind::Choice, {"picture", "-uiscale", "HUD size", "ui_scale"})
        .with_choices({{"1", "1x"}, {"2", "2x"}, {"3", "3x"}, {"4", "4x"}})
        .with_default("1")
        .with_help("At the window edges only.")
        .in_group("HUD");
    // evermore.ini [display], the keys the menu of the game writes.
    add_performance_display(model, "picture", "game", "display");
}

// evermore.ini [sound], the keys the menu of the game writes.
void add_sound_page(Model& model) {
    add_standard_page(model, "sound");
    const auto add = [&model](re::settings::Volume channel, const char* label, const char* option) {
        add_volume(model, "game", "sound", channel).as_switch(option).label = label;
    };
    add(re::settings::Volume::Master, "Master", "-mastervolume");
    add(re::settings::Volume::Music, "Music", "-musicvolume");
    add(re::settings::Volume::Sfx, "Effects", "-sfxvolume");
}

void add_controls_page(Model& model) {
    add_standard_page(model, "controls");
    const game::KeyMap defaults = game::KeyMap::defaults();
    const std::vector<std::string> names = engine_keys();
    for (const auto& pad : kPads) {
        Control& c = model.add("controls", Kind::Keys, pad.key, pad.label);
        c.stored("game", "keys", pad.key).in_group(pad.group);
        c.key_names = names;
        std::string keys;
        for (const int vk : defaults.keys(pad.pad)) keys += (keys.empty() ? "" : ",") + game::key_name(vk);
        c.with_default(keys);
    }
    // One setting with the internal menu of the game, which writes the same key.
    Control& menu = model.add("controls", Kind::Keys, "-menukey", "Internal menu");
    menu.stored("game", "keys", "menu").as_switch("-menukey").with_default(game::key_name(debug::kDefaultMenuKey));
    menu.key_names = names;
    menu.max_keys = 1;
    menu.in_group("Shortcuts");
    model.add("controls", Kind::Message, "shortcuts", "Fixed")
        .in_group("Shortcuts")
        .with_default(
            "Esc: skip a film, otherwise the menu with nine save slots. F5 save, F9 load, Tab fast "
            "forward, F1 overlay, Ctrl+F11 performance display.");
}

}  // namespace

Info info() {
    return {"re-evermore", "Secret of Evermore", EVERMORE_VERSION, "EVERMORE", {"evermore", "re-evermore"}};
}

ui::Theme theme() {
    ui::Theme t;
    t.dark = ui::rgb(0x0D1F15);  // the greens and the gold of the icon
    t.light = ui::rgb(0xF7EFD6);
    t.main = ui::rgb(0xE0BB5A);
    t.on_main = ui::rgb(0x0D1F15);
    t.hot = ui::rgb(0xFFE08A);
    t.table = ui::rgb(0x1E4230);
    t.play = ui::rgb(0xE0BB5A);
    t.on_play = ui::rgb(0x0D1F15);
    ui::decode_png(evermore_title, evermore_title_size, &t.title);
    ui::decode_png(evermore_lettering, evermore_lettering_size, &t.lettering);
    ui::decode_png(evermore_spine, evermore_spine_size, &t.spine);
    ui::decode_png(evermore_icon, evermore_icon_size, &t.icon);
    t.name = "Secret of Evermore";
    t.folder_hint = "A .sfc or .smc file of the Europe release.";
    return t;
}

void leave_save_file_for_autopilot(std::vector<std::string>& args) {
    const auto at = [&args](const char* name) { return std::find(args.begin(), args.end(), name); };
    if (at("-autopilot") == args.end() && at("-showcase") == args.end() && at("-showcase-record") == args.end()) return;
    const auto sram = at("-sram");
    if (args.end() - sram >= 2) args.erase(sram, sram + 2);
}

std::string View::key_name(const ui::KeyInput& input) const {
    // The Windows key code is what the engine stores names for; without one (controller) the name has to do.
    return input.code ? game::key_name(input.code) : input.name;
}

void Launcher::declare() {
    texts.language = "en";  // the labels of this game have no other language, a mix of two reads badly
    IniSpec own{"own", "launcher.ini"};
    IniSpec engine{"game", "evermore.ini"};
    own.ansi = engine.ansi = true;  // the engine reads both with the functions of Windows
    own.beside_only = engine.beside_only = true;
    add_ini(own);  // first: the one -ini names
    add_ini(engine);

    model.add("", Kind::Path, "game_dir", "Your ROM").stored("own", "launcher", "rom").as_switch("-rom");
    Control& rom = *model.find("game_dir");
    rom.path_kind = PathKind::OpenFile;
    rom.filter = "SNES ROM|*.sfc;*.smc";
    add_game_page(model);
    add_picture_page(model);
    add_sound_page(model);
    add_controls_page(model);
}

std::vector<std::string> Launcher::folder_candidates() {
    std::vector<std::string> out{setup_entry("re-evermore", "RomPath")};
    for (const std::string& name : list_dir(dir(), false)) {  // a ROM beside the program
        const std::string end = lower(name.size() > 4 ? name.substr(name.size() - 4) : name);
        if (end == ".sfc" || end == ".smc") out.push_back(join_path(dir(), name));
    }
    return out;
}

FolderState Launcher::check_folder(const std::string& file) {
    if (file.empty()) return {false, Severity::Error, "No ROM chosen yet."};
    const RomCheck c = check_rom_file(widen(file));
    if (c.status != RomStatus::Supported) return {false, Severity::Error, describe(c)};
    return {true, Severity::Ok, describe(c) + " Languages found: " + rom_languages(file) + "."};
}

std::optional<std::string> Launcher::read_value(const Control& control, const IniFile& ini, const IniRef& ref) {
    std::optional<std::string> value = ini.get(ref.section, ref.key);
    // Earlier launchers kept the menu key in launcher.ini; evermore.ini, written by the game, wins.
    if (control.id == "-menukey" && !value && !background()) {
        IniFile before(true);
        if (before.load(join_path(dir(), "launcher.ini"))) value = before.get("launcher", "menu_key");
    }
    return value && value->empty() ? std::nullopt : value;
}

namespace {

// anvil writes UTF-16 only into a new file, so an ini in the code page is turned into UTF-16 here. A file that cannot
// be read is left alone.
void make_unicode(const std::string& file) {
    std::string bytes;
    if (!re::read_file(file, &bytes) && re::file_exists(file)) return;
    if (bytes.compare(0, 2, "\xFF\xFE") == 0) return;
    const bool utf8 = bytes.compare(0, 3, "\xEF\xBB\xBF") == 0;
    const std::wstring wide = L'\xFEFF' + widen(utf8 ? bytes.substr(3) : re::from_ansi(bytes));
    re::write_file(file, std::string(reinterpret_cast<const char*>(wide.data()), wide.size() * sizeof(wchar_t)));
}

}  // namespace

bool Launcher::save() {
    // A path of the player may hold letters the code page lacks: launcher.ini has to take them before anvil writes.
    std::string ansi;
    for (const Control& c : model.controls())
        if (ini_allowed(0) && !c.ini.empty() && c.ini[0].ini == "own" && !to_ansi(c.value, &ansi)) {
            const std::string file = switches().ini.empty() ? join_path(dir(), "launcher.ini") : switches().ini;
            make_unicode(file);
            break;
        }
    return re::launcher::Launcher::save();
}

bool Launcher::write_value(const Control& control, IniFile& ini, const std::string& ini_id) {
    // A ROM path the file cannot take after all is passed to the engine all the same, it is only not remembered.
    return re::launcher::Launcher::write_value(control, ini, ini_id) || control.id == "game_dir";
}

RunResult Launcher::run_engine(const Run& run) {
    Run r = run;
    leave_save_file_for_autopilot(r.args);
    // An unattended launcher run: the engine ends by itself.
    if (background()) r.args.insert(r.args.end(), {"-quit", "1"});
    return re::launcher::Launcher::run_engine(r);
}

}  // namespace evermore::launcher
