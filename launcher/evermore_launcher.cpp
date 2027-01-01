#include "evermore_launcher.h"

#include <algorithm>

#include "core/utf8.h"
#include "debug/debug_keys.h"
#include "game/input.h"
#include "gfx/hud_position.h"
#include "platform/data_paths.h"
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

// An on/off switch of the engine.
Control& flag(Control& c, const char* name) {
    return c.as_flag({name, "on"}, {name, "off"});
}

// A setting only this game has, stored in launcher.ini.
Control& flag(Model& model, const Stored& at, const char* value) {
    Control& c = model.add(at.page, Kind::Check, at.name, at.label);
    c.stored("own", "launcher", at.key);
    return flag(c.with_default(value), at.name);
}

void add_game_page(Model& model) {
    add_standard_page(model, "game");
    flag(add_skip_intro(model, "own", "launcher"), "-skipintro").with_help("Logos, opening and prologue.");
    setting(model, Kind::Choice, {"game", "-lang", "Game language", "language"})
        .with_choices({{"english", "English"}, {"german", "Deutsch"}, {"french", "Français"}, {"spanish", "Español"}})
        .with_default("english")
        .with_help("German, French and Spanish need that release's ROM in the folder of yours.");
    setting(model, Kind::Choice, {"game", "-hz", "Logic rate", "hz"})
        .with_choices({{"0", "60 Hz", "60"}, {"1", "50 Hz (like the European original)", "50"}})
        .with_default("0");
    flag(add_cheats(model, "own", "launcher"), "-cheats")
        .with_help("F10 then has the tabs Cheats (teleport into any map) and Developer.");
    Control& sram = setting(model, Kind::Path, {"game", "-sram", "Save file (.srm)", "sram"});
    sram.path_kind = PathKind::OpenFile;
    sram.filter = "Save file|*.srm";
}

void add_picture_page(Model& model) {
    constexpr bool kHasExclusive = true, kSharpByDefault = true;
    add_standard_page(model, "picture");
    // evermore.ini [display] window, the key the game writes when it ends.
    Control& window = add_window_mode(model, "game", "display", kHasExclusive, re::settings::kWindowValues[0])
                          .formerly("display", "mode", {{"window", "windowed"}, {"exclusive", "fullscreen"}})
                          .as_switch("-mode");
    for (Choice& choice : window.choices)  // the words of the command line
        choice.arg = choice.value == "windowed" ? "window" : choice.value == "fullscreen" ? "exclusive" : "";
    add_window_size(model, "game", "display");
    add_renderer(model, "own", "launcher", {"auto", "gdi"}).as_switch("-renderer");
    add_borders(model, "own", "launcher").as_switch("-borders");
    flag(add_integer_scale(model, "own", "launcher", kSharpByDefault).formerly("launcher", "integer"), "-integer");
    add_zoom(model, "own", "launcher")
        .as_switch("-zoom")
        .with_help("With widescreen off, a fixed zoom also sizes the window to the original picture.");
    flag(model, {"picture", "-wide", "Widescreen", "widescreen"}, "1").with_help("Shows more of the map at the sides.");
    std::vector<Choice> hud_positions;
    for (int percent = kHudEdges; percent <= kHudCenter; percent += kHudPositionStep) {
        hud_positions.push_back(
            {hud_position_setting(percent), kHudPositionLabels[percent / kHudPositionStep], std::to_string(percent)});
    }
    setting(model, Kind::Choice, {"picture", "-hud", "HUD position", "hud"})
        .with_choices(std::move(hud_positions))
        .with_default("0")
        .with_help("0% at the edges, 100% in the original view.")
        .in_group("HUD");
    setting(model, Kind::Choice, {"picture", "-uiscale", "HUD size", "ui_scale"})
        .with_choices({{"1", "1x"}, {"2", "2x"}, {"3", "3x"}, {"4", "4x"}})
        .with_default("1")
        .with_help("In widescreen. Limited by the room available for both bars.")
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
    for (const PadButton& pad : kPadButtons) {
        Control& c = model.add("controls", Kind::Keys, pad.key, pad.label);
        c.stored("game", "keys", pad.key).in_group(pad.group);
        c.key_names = names;
        std::string keys;
        for (const int vk : defaults.keys(pad.pad)) keys += (keys.empty() ? "" : ",") + game::key_name(vk);
        c.with_default(keys);
    }
    flag(model, {"controls", "-gamepad", "Game pad", "gamepad"}, "1")
        .in_group("Controller")
        .with_help("Move with the D-pad or left stick. The four face buttons follow the SNES layout.");
    // One setting with the internal menu of the game, which writes the same key.
    Control& menu = add_menu_key(model, "game", "keys", game::key_name(debug::kDefaultMenuKey))
                        .formerly("keys", "menu")
                        .as_switch("-menukey");
    menu.key_names = names;
    menu.in_group("Shortcuts");
    model.add("controls", Kind::Message, "shortcuts", "Fixed")
        .in_group("Shortcuts")
        .with_default(
            "Esc: skip a film, otherwise the menu with nine save slots. F5 save, F9 load, Tab fast "
            "forward, F1 overlay, Ctrl+F11 performance display.");
}

// The mode an earlier launcher had stored, as the word of the command line. "0" was "as last used", a chosen mode was
// passed on every start and so beat evermore.ini.
std::optional<std::string> chosen_mode(const IniFile& launcher_ini) {
    const std::string number = launcher_ini.get("launcher", "mode").value_or("0");
    if (number == "1") return "window";
    if (number == "2") return "borderless";
    if (number == "3") return "exclusive";
    return std::nullopt;
}

// Earlier releases stored the number of these two choices.
std::string word_for_number(const std::string& id, const std::string& value) {
    if (value != "0" && value != "1") return value;
    const bool first = value == "0";
    if (id == re::settings::kBordersKey) return re::settings::kBordersValues[first ? 0 : 1];
    if (id == re::settings::kRendererKey) return first ? "auto" : "gdi";
    return value;
}

}  // namespace

Info info() {
    Info i{kAppId, "Secret of Evermore", EVERMORE_VERSION, "EVERMORE", {"evermore", "re-evermore"}};
    i.log_file = game_log_file(re::executable_dir());
    return i;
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
    own.beside_only = engine.beside_only = false;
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
    // Under their old names two settings of evermore.ini could also stand in launcher.ini.
    const bool old_mode = ref.key == "mode", old_menu_key = ref.key == "menu" && !value;
    if ((old_mode || old_menu_key) && !background()) {
        IniFile before(true);
        if (before.load(join_path(dir(), "launcher.ini"))) {
            if (old_mode)
                value = chosen_mode(before).value_or(value.value_or(""));
            else
                value = before.get("launcher", "menu_key");  // earlier launchers; the game's own file wins
        }
    }
    if (value) value = word_for_number(control.id, *value);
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
