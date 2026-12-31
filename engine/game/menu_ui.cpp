#include "game/menu_ui.h"

#include "platform/os.h"

#include <functional>
#include <map>
#include <string>

#include "core/background.h"
#include "core/utf8.h"
#include "debug/menu_entries.h"
#include "game/input.h"
#include "gfx/room_ppu.h"
#include "platform/settings_file.h"
#include "re/menu_standard.h"
#include "re/settings_keys.h"

namespace evermore::game {
namespace {

// Schlüssel in launcher.ini [launcher], gleich denen des Launchers (launcher/settings.h, kSwitchControls); was das Menü
// ändert, sieht der Launcher beim nächsten Start (HANDBUCH.md Abschnitt 10: eine Einstellung, zwei Bedienelemente).
void write_launcher(const std::filesystem::path& exe_dir, const char* key, const std::string& value) {
    if (background_mode()) return;
    write_setting(exe_dir / L"launcher.ini", "launcher", key, value);
}

void write_launcher(const std::filesystem::path& exe_dir, const char* key, int value) {
    write_launcher(exe_dir, key, std::to_string(value));
}

re::menu::Hooks menu_hooks(std::function<void(const char*)> act) {
    re::menu::Hooks h;
    h.act = std::move(act);
    h.label = [](std::string_view id) { return debug::menu_label(id); };
    h.hint = [](std::string_view id) { return debug::menu_hint(id); };
    h.key_name = [](int vk) { return key_name(vk); };
    h.key_code = [](std::string_view name) { return key_code(name); };
    return h;
}

// Gives the menu the volumes of this start as loaded values: saving another row then leaves evermore.ini [sound] as it
// is, also after -musicvolume.
re::menu::Store volume_store(const Volumes& v) {
    re::menu::Store s;
    s.read = [v](const char*, const char* key) -> std::optional<std::string> {
        const std::string name = key;
        if (name == "master_volume") return std::to_string(v.master);
        if (name == "music_volume") return std::to_string(v.music);
        if (name == "sfx_volume") return std::to_string(v.sfx);
        return std::nullopt;
    };
    return s;
}

constexpr bool kLocked = false;  // Argument von Menu::set_enabled: Zeile gesperrt

constexpr const char* kIds[] = {
    "window",        "borders",           "integer_scale",      "widescreen", "hud_position",
    "ui_size",       "menu_key",          "god_mode",           "speed",      "info",
    "game_language", re::perf::kLevelKey, re::perf::kCornerKey, "skip_intro", "hz",
    "master_volume", "music_volume",      "sfx_volume"};

std::vector<const char*> language_names(evermore::span<const TextLanguage> languages) {
    std::vector<const char*> names = debug::default_languages();
    for (const TextLanguage& l : languages) names.push_back(l.name);
    return names;
}

}  // namespace

MenuUi::MenuUi(Game& game, Window& window, const MenuStart& start)
    : game_(game),
      window_(window),
      language_names_(language_names(start.languages)),
      menu_(debug::menu_entries(language_names_), menu_hooks([this](const char* id) { act(id); })),
      start_(start),
      wide_(start.widescreen),
      hud_edges_(start.hud_edges),
      ui_scale_(start.ui_scale) {
    re::menu::Menu& m = menu_.settings();
    m.load(volume_store(start.volumes));  // first: load resets every row
    m.set_allowed(!background_mode() || start.allow_in_background);
    m.set_developer(start.developer);
    m.set_enabled("renderer", kLocked);  // nur Anzeige: grau, übersprungen, nicht änderbar
    m.set("skip_intro", start.skip_intro);
    m.set("hz", start.logic_hz == 50 ? 1 : 0);
    m.set("integer_scale", start.integer_scale);
    m.set("borders", start.black_borders ? 1 : 0);
    m.set("widescreen", wide_);
    m.set("hud_position", hud_edges_ ? 0 : 1);
    m.set("ui_size", ui_scale_);
    m.set("menu_key", start.menu_key);
    m.set("god_mode", start.god_mode);
    for (std::size_t i = 0; i < start.languages.size(); ++i)
        if (&start.languages[i] == text_language()) m.set("game_language", static_cast<int>(i) + 1);
    start_performance();
    game_.set_external_menu(true);
}

// evermore.ini [display] performance_display and performance_corner (menu, launcher). Test runs never show it.
void MenuUi::start_performance() {
    const re::IniFile ini = load_settings(start_.exe_dir / L"evermore.ini");
    re::perf::Display& perf = window_.performance();
    perf.set_allowed(!background_mode() || start_.allow_in_background);
    perf.set_target_fps(start_.logic_hz);
    perf.set_level(re::perf::level_from(ini.get("display", "performance_display").value_or("")));
    perf.set_corner(re::perf::corner_from(ini.get("display", "performance_corner").value_or("")));
    menu_.settings().set(re::perf::kLevelKey, static_cast<int>(perf.level()));
    menu_.settings().set(re::perf::kCornerKey, static_cast<int>(perf.corner()));
}

// Ctrl+F11, in the menu and in the game: the next level, stored at once.
void MenuUi::performance_key(const debug::KeyDown& keys) {
    re::perf::Display& perf = window_.performance();
    if (!pressed(keys, re::perf::kKey) || !perf.key(re::perf::kKey, keys(VK_CONTROL))) return;
    const int level = static_cast<int>(perf.level());
    menu_.settings().set(re::perf::kLevelKey, level);
    last_[re::perf::kLevelKey] = level;
    if (!background_mode())
        write_setting(start_.exe_dir / L"evermore.ini", "display", "performance_display", re::perf::kLevelNames[level]);
}

bool MenuUi::pressed(const debug::KeyDown& keys, int vk) {
    const bool now = keys(vk);
    bool& before = prev_[static_cast<std::size_t>(vk & 0xFF)];
    const bool edge = now && !before;
    before = now;
    return edge;
}

// The window can go over to GDI while it runs: read it every time, never from the option.
void MenuUi::show_renderer() {
    menu_.settings().set("renderer", debug::renderer_choice(window_.renderer()));
}

void MenuUi::refresh() {
    show_renderer();
    re::menu::Menu& m = menu_.settings();
    m.set("window", static_cast<int>(window_.mode()));
    for (std::size_t i = 0; i < debug::kSpeeds.size(); ++i)
        if (debug::kSpeeds[i] == game_.debug_state().speed) m.set("speed", static_cast<int>(i));
    m.set("info", game_.debug_state().overlay);
    for (const char* id : kIds) last_[id] = m.value(id);
}

// Das Menü wurde im Spiel (F10, Esc) auf- oder zugemacht: Einstellungen neu einlesen bzw. schließen.
void MenuUi::follow_game_menu(bool open) {
    was_open_ = open;
    if (open) {
        menu_.settings().open();
        // In background mode the menu stays shut, so the game does not stand still behind nothing.
        if (!menu_.settings().is_open()) {
            was_open_ = false;
            return game_.close_menu();
        }
        refresh();
    } else {
        menu_.settings().close();
    }
}

// Eine Taste wird für eine Belegung erwartet: Esc bricht ab, die erste andere Taste gilt.
void MenuUi::capture_key(const debug::KeyDown& keys, bool esc) {
    re::menu::Menu& m = menu_.settings();
    if (esc) return m.nav(re::menu::Nav::Back);
    for (int vk = 1; vk < 255; ++vk)
        if (vk != VK_ESCAPE && vk != VK_TAB && pressed(keys, vk) && m.capture(vk)) {
            swallow_vk_ = vk;
            break;
        }
    changed();
}

// Digits and Backspace on a number row (the map of the teleporter); Enter takes the number over.
void MenuUi::type_number(const debug::KeyDown& keys) {
    re::menu::Menu& m = menu_.settings();
    const bool back = pressed(keys, VK_BACK);
    for (int d = 0; d < 10; ++d) {
        const bool top = pressed(keys, '0' + d), pad = pressed(keys, VK_NUMPAD0 + d);
        if ((top || pad) && !menu_.on_saves()) m.type(static_cast<char>('0' + d));
    }
    if (back) m.backspace();
}

void MenuUi::update(const debug::KeyDown& keys) {
    performance_key(keys);
    const bool open = game_.debug_state().menu;
    const re::menu::Menu& m = menu_.settings();
    // Alle Tasten jedes Mal lesen, damit eine beim Öffnen gehaltene Taste nichts auslöst.
    const bool tab = pressed(keys, VK_TAB), left = pressed(keys, VK_LEFT), right = pressed(keys, VK_RIGHT),
               up = pressed(keys, VK_UP), down = pressed(keys, VK_DOWN), enter = pressed(keys, VK_RETURN),
               esc = pressed(keys, VK_ESCAPE);
    if (open != was_open_) return follow_game_menu(open);
    if (!open) return;
    show_renderer();
    using re::menu::Nav;
    if (swallow_vk_ != 0 && !keys(swallow_vk_)) swallow_vk_ = 0;
    if (m.capturing()) return capture_key(keys, esc);
    type_number(keys);
    const bool shift = keys(VK_SHIFT);
    if (tab) return menu_.step_tab(shift ? -1 : +1);
    if (menu_.on_saves()) return;  // zwischen den Reitern nur mit Tab
    if (up) menu_.nav(Nav::Up);
    if (down) menu_.nav(Nav::Down);
    if (left) menu_.nav(Nav::Left);
    if (right) menu_.nav(Nav::Right);
    if (enter) menu_.nav(Nav::Activate);
    changed();
}

void MenuUi::changed() {
    for (const char* id : kIds)
        if (menu_.settings().value(id) != last_[id]) {
            last_[id] = menu_.settings().value(id);
            apply(id);
        }
}

// Zeilen ohne Wert: neu anfangen, Spiel beenden.
void MenuUi::act(const char* id) {
    const std::string key = id;
    if (key == "restart") game_.restart_game();
    if (key == "exit_game") window_.close();
    if (key == "teleport_go") {
        const re::menu::Menu& m = menu_.settings();
        game_.teleport(m.value("teleport_map"), static_cast<Kit>(m.value("teleport_kit")));
    }
}

void MenuUi::apply(const char* id) {
    re::menu::Menu& m = menu_.settings();
    const int v = m.value(id);
    const std::string key = id;
    if (key == "window") {
        window_.set_mode(static_cast<DisplayMode>(v));
        m.set(id, static_cast<int>(window_.mode()));  // exklusives Vollbild geht nicht überall: dann bleibt es randlos
        last_[id] = m.value(id);
    } else if (key == "borders") {
        window_.set_border(v == 1 ? BorderMode::Black : BorderMode::Blur);
        write_launcher(start_.exe_dir, re::settings::kBordersKey, re::settings::kBordersValues[v]);
    } else if (key == "integer_scale") {
        window_.set_integer_scale(v != 0);
        write_launcher(start_.exe_dir, re::settings::kIntegerScaleKey, v);
    } else if (key == "widescreen") {
        wide_ = v != 0;
        write_launcher(start_.exe_dir, "widescreen", v);
    } else if (key == "skip_intro" || key == "hz") {
        write_launcher(start_.exe_dir, std::string(key).c_str(), v);
    } else if (key == "hud_position") {
        hud_edges_ = v == 0;
        write_launcher(start_.exe_dir, "hud", v);
    } else if (key == "ui_size") {
        ui_scale_ = v;
        write_launcher(start_.exe_dir, "ui_scale", v);
    } else if (key == "game_language") {
        text_language() = v > 0 ? &start_.languages[static_cast<std::size_t>(v) - 1] : nullptr;
        write_launcher(start_.exe_dir, "language", language_names_[static_cast<std::size_t>(v)]);
    } else if (key == "master_volume" || key == "music_volume" || key == "sfx_volume") {
        if (start_.apply_volumes)
            start_.apply_volumes({m.value("master_volume"), m.value("music_volume"), m.value("sfx_volume")});
    } else if (key == "menu_key") {
        game_.set_menu_key(v);
    } else if (key == "god_mode") {
        game_.set_god_mode(v != 0);
    } else if (key == "speed") {
        game_.set_speed(debug::kSpeeds[static_cast<std::size_t>(std::clamp(v, 0, 4))]);
    } else if (key == "info") {
        game_.set_overlay(v != 0);
    } else if (key == re::perf::kLevelKey) {
        window_.performance().set_level(static_cast<re::perf::Level>(v));
    } else if (key == re::perf::kCornerKey) {
        window_.performance().set_corner(static_cast<re::perf::Corner>(v));
    }
    // Zeilen mit Schlüssel in evermore.ini (Anzeigemodus, Menütaste, Leistungsanzeige) gehen dorthin.
    if (!background_mode()) m.save(debug::ini_store((start_.exe_dir / L"evermore.ini").wstring()));
}

debug::KeyDown MenuUi::filter(const debug::KeyDown& keys) const {
    const bool menu = game_.debug_state().menu;
    const bool capturing = menu && menu_ui_capturing();
    const bool settings = menu && !menu_.on_saves();
    const int swallow = menu ? swallow_vk_ : 0;
    return [keys, capturing, settings, swallow](int vk) {
        if (capturing || vk == swallow) return false;
        if (vk == re::perf::kKey && keys(VK_CONTROL)) return false;  // Ctrl+F11 is the performance display's
        if (settings && (vk == VK_UP || vk == VK_DOWN || vk == VK_RETURN || vk == 'S' || vk == VK_DELETE ||
                         (vk >= '1' && vk <= '9') || vk == VK_F5))
            return false;
        return keys(vk);
    };
}

WideSpec MenuUi::wide_spec() const {
    return {wide_ ? window_.wide_width() : 0, hud_edges_ ? WideHud::Edges : WideHud::Center, ui_scale_};
}

// Alles, was ins Menübild eingeht, als Text: nur wenn er sich ändert, wird neu gezeichnet (ein 4K-Bild kostet
// mehrere Millisekunden und das Menü steht meist still).
std::string MenuUi::paint_state(Size client, int unit) const {
    const debug::SlotMenuView view = game_.menu_view();
    std::string s = std::to_string(client.w) + "x" + std::to_string(client.h) + "/" + std::to_string(unit) + "/" +
                    std::to_string(menu_.tab()) + "/" + std::to_string(menu_.settings().row()) +
                    (menu_.settings().capturing() ? "/capture/" : "/") + std::to_string(view.selected) + "/" +
                    view.message + "/" + std::to_string(reinterpret_cast<std::uintptr_t>(view.preview));
    for (const re::menu::Entry* e : menu_.settings().rows()) s += "|" + menu_.settings().shown(*e);
    s += "|" + menu_.settings().typing() + "|" + view.message;
    for (const debug::SlotRow& r : view.rows) s += "|" + r.label;
    for (const std::string& d : view.details) s += "|" + d;
    return s;
}

// The whole map of the teleporter's row, drawn once per choice, on that tab only.
const Image* MenuUi::map_preview() {
    const re::menu::Menu& m = menu_.settings();
    const std::vector<const re::menu::Entry*> rows = m.rows();
    if (menu_.on_saves() || rows.empty() || std::string_view(rows.front()->tab) != re::menu::kTabCheats) return nullptr;
    if (const int map = m.value("teleport_map"); map != preview_map_) {
        preview_map_ = map;
        const Room* room = game_.data().room(map);
        preview_ = room ? draw_room_ppu(*room) : Image{};
    }
    return preview_.width > 0 ? &preview_ : nullptr;
}

const Image* MenuUi::overlay() {
    if (!menu_.open()) {
        overlay_state_.clear();
        return nullptr;
    }
    const Size c = window_.client_size();
    const int unit = ui::menu_unit(c.h, ui_scale_);
    if (std::string state = paint_state(c, unit); state != overlay_state_) {
        menu_.show_picture(map_preview());
        overlay_ = menu_.paint(c.w, c.h, unit, game_.menu_view());
        overlay_state_ = std::move(state);
    }
    return &overlay_;
}

}  // namespace evermore::game
