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
#include "re/key_names.h"
#include "re/menu_standard.h"
#include "re/settings_keys.h"
#include "re/user_dir.h"
#include "scene/formula.h"
#include "scene/pad.h"
#include "scene/party_cheats.h"

namespace evermore::game {
namespace {

// A value of the alchemy rows: the name of the formula as the ring shows it.
std::string formula_label(const menu::RingRom& rom, int choice) {
    if (choice == 0) return "Empty";
    const auto formula = static_cast<std::uint8_t>(2 * (choice - 1));
    std::string name(rom.name(rom.entry(rom.formula_entry(formula))));
    if (!formula_use(formula)) name += " (not built yet)";
    return name;
}

re::menu::Hooks menu_hooks(const GameData& data, Window& window, std::function<void(const char*)> act,
                           std::function<void(const char*)> changed) {
    re::menu::Hooks h;
    h.act = std::move(act);
    h.changed = [changed = std::move(changed)](const char* id, int) { changed(id); };
    h.label = [&data](std::string_view id) {
        const int choice = debug::formula_choice_of(id);
        return choice < 0 ? debug::menu_label(id) : formula_label(data.ring_tables(), choice);
    };
    h.hint = [&window](std::string_view id) -> std::string {
        if (id == re::settings::kWindowSizeId)
            return window.window_size_unavailable() ? "Size does not fit this display."
                                                    : "Client pixels. Windowed mode only.";
        return debug::menu_hint(id);
    };
    h.key_name = [](int vk) { return key_name(vk); };
    h.key_code = [](std::string_view name) { return key_code(name); };
    h.apply_window_size = [&window](re::WindowSize size) { return window.set_window_size(size); };
    h.window_size_unavailable = [&window] { return window.window_size_unavailable(); };
    return h;
}

// The values this start runs with, as the ini files would hold them. Loaded rather than set: a save then writes only
// what the player changes, never a switch of the command line.
re::menu::Store start_store(const MenuStart& start, const Game& game, const Window& window,
                            const std::vector<const char*>& languages) {
    std::map<std::string, std::string> values{
        {re::settings::kWindowKey, re::settings::kWindowValues[static_cast<int>(window.mode())]},
        {re::settings::kWidthKey, std::to_string(window.window_size().width)},
        {re::settings::kHeightKey, std::to_string(window.window_size().height)},
        {re::settings::kBordersKey, re::settings::kBordersValues[start.black_borders ? 1 : 0]},
        {re::settings::kIntegerScaleKey, std::to_string(start.integer_scale)},
        {re::settings::kZoomKey, re::settings::kZoomValues[window.zoom()]},
        {re::settings::kSkipIntroKey, std::to_string(start.skip_intro)},
        {re::settings::kMenuKeyKey, key_name(start.menu_key)},
        {"widescreen", std::to_string(start.widescreen)},
        {"hud", kHudPositionLabels[start.hud_inset / kHudPositionStep]},
        {"ui_scale", std::to_string(start.ui_scale)},
        {"hz", start.logic_hz == 50 ? "hz_50" : "hz_60"},
        {"master_volume", std::to_string(start.volumes.master)},
        {"music_volume", std::to_string(start.volumes.music)},
        {"sfx_volume", std::to_string(start.volumes.sfx)},
    };
    for (std::size_t i = 0; i < start.languages.size(); ++i)
        if (&start.languages[i] == text_language()) values["language"] = languages[i + 1];
    for (const PadButton& b : kPadButtons) values[b.key] = re::key_list_text(game.keys().keys(b.pad));
    re::menu::Store s;
    s.read = [values](const char*, const char* key) -> std::optional<std::string> {
        const auto it = values.find(key);
        if (it == values.end()) return std::nullopt;
        return it->second;
    };
    return s;
}

constexpr bool kLocked = false;  // argument of Menu::set_enabled: row locked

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
      menu_(debug::menu_entries(language_names_),
            menu_hooks(
                game.data(), window, [this](const char* id) { act(id); }, [this](const char* id) { apply(id); })),
      start_(start),
      wide_(start.widescreen),
      hud_inset_(start.hud_inset),
      ui_scale_(start.ui_scale) {
    re::menu::Menu& m = menu_.settings();
    m.load(start_store(start_, game_, window_, language_names_));  // first: load resets every row
    m.set_allowed(!background_mode() || start.allow_in_background);
    m.set_developer(start.developer);
    m.set("cheats", start.developer);
    m.set_enabled(re::settings::kWindowSizeId, window_.window_size_allowed());
    m.set_enabled("renderer", kLocked);  // display only: gray, skipped, not changeable
    m.set("god_mode", game_.flow().god_mode());
    m.set("max_damage", game_.flow().max_damage());
    m.set("walk_through_walls", game_.flow().walk_through_walls());
    start_performance();
    game_.set_external_menu(true);
}

// evermore.ini [display] performance_display and performance_corner (menu, launcher). Test runs never show it.
void MenuUi::start_performance() {
    const re::IniFile ini = background_mode() ? re::IniFile{} : load_settings(start_.exe_dir / L"evermore.ini");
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
    const bool party_ready = game_.can_use_party_cheat();
    for (const auto& action : debug::kPartyCheatRows) m.set_enabled(action.id, party_ready);
    for (const char* place : debug::kRingPlaceRows) m.set_enabled(place, party_ready);
    show_ring_places();
}

void MenuUi::show_ring_places() {
    const auto wram = game_.flow().field_wram();
    if (wram.empty()) return;
    for (std::size_t i = 0; i < debug::kRingPlaceRows.size(); ++i)
        menu_.settings().set(debug::kRingPlaceRows[i], formula_choice(wram, i));
}

// Left or right on a row of the tab Alchemy. A formula another place holds is passed over.
bool MenuUi::apply_ring_place(std::string_view id) {
    const auto& rows = debug::kRingPlaceRows;
    const auto* const row = std::find(rows.begin(), rows.end(), id);
    const auto wram = game_.flow().field_wram();
    if (row == rows.end() || wram.empty()) return false;
    const auto place = static_cast<std::size_t>(row - rows.begin());
    const int wanted = menu_.settings().value(*row);
    const bool onward = wanted == (formula_choice(wram, place) + 1) % kFormulaChoices;
    game_.set_alchemy_place(place, free_formula_choice(wram, place, wanted, onward ? 1 : -1));
    show_ring_places();
    return true;
}

// The menu was opened or closed in the game (F10, Esc): read the settings anew or close.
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
        for (const PadButton& b : kPadButtons) game_.set_pad_keys(b.pad, menu_.settings().keys(b.key));
    }
}

// A key is awaited for a binding: Esc aborts, the first other key counts. The key that ends the wait stays
// hidden from the game until it is released.
void MenuUi::capture_key(const debug::KeyDown& keys) {
    re::menu::Menu& m = menu_.settings();
    if (pressed(keys, VK_ESCAPE)) {
        swallow_vk_ = VK_ESCAPE;
        return m.nav(re::menu::Nav::Back);
    }
    for (int vk = 1; vk < 255; ++vk)
        if (vk != VK_ESCAPE && vk != VK_TAB && pressed(keys, vk) && m.capture(vk)) {
            swallow_vk_ = vk;
            break;
        }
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
    if (window_.take_window_size_reset()) {
        menu_.settings().set_window_size({});
        save_settings();
    }
    performance_key(keys);
    const bool open = game_.debug_state().menu;
    const re::menu::Menu& m = menu_.settings();
    if (swallow_vk_ != 0 && !keys(swallow_vk_)) swallow_vk_ = 0;
    // Before the menu's own keys are read: a waiting row must see the press of an arrow or of Enter too.
    if (open && was_open_ && m.capturing()) {
        show_renderer();
        return capture_key(keys);
    }
    // Read all keys every time, so that one held when opening triggers nothing.
    const bool tab = pressed(keys, VK_TAB), left = pressed(keys, VK_LEFT), right = pressed(keys, VK_RIGHT),
               up = pressed(keys, VK_UP), down = pressed(keys, VK_DOWN), enter = pressed(keys, VK_RETURN);
    pressed(keys, VK_ESCAPE);  // the game closes the menu on Esc, here only the edge counts for a waiting row
    if (open != was_open_) return follow_game_menu(open);
    if (!open) return;
    show_renderer();
    using re::menu::Nav;
    type_number(keys);
    const bool shift = keys(VK_SHIFT);
    if (tab) return menu_.step_tab(shift ? -1 : +1);
    if (menu_.on_saves()) return;  // between tabs only with Tab
    if (up) menu_.nav(Nav::Up);
    if (down) menu_.nav(Nav::Down);
    if (left) menu_.nav(Nav::Left);
    if (right) menu_.nav(Nav::Right);
    if (enter) menu_.nav(Nav::Activate);
}

// Rows without a value: start anew, quit the game.
void MenuUi::act(const char* id) {
    const std::string key = id;
    if (key == "restart") game_.restart_game();
    if (key == "exit_game") window_.close();
    if (key == "teleport_go") {
        const re::menu::Menu& m = menu_.settings();
        game_.teleport(m.value("teleport_map"), static_cast<Kit>(m.value("teleport_kit")));
    }
    for (const auto& action : debug::kPartyCheatRows)
        if (key == action.id) {
            game_.use_party_cheat(action.cheat, action.confirmation);
            return show_ring_places();
        }
}

bool MenuUi::apply_cheat(std::string_view id, bool on) {
    re::menu::Menu& m = menu_.settings();
    if (id == "cheats") {
        if (!on) {
            game_.disable_cheats();
            m.set("god_mode", 0);
            m.set("max_damage", 0);
            m.set("walk_through_walls", 0);
            m.set("wide_spell_targets", 0);
            wide_spell_targets_ = false;
            refresh();
        }
        m.set_developer(on);
    } else if (id == "max_damage") {
        game_.set_max_damage(on);
    } else if (id == "walk_through_walls") {
        game_.set_walk_through_walls(on);
    } else if (id == "wide_spell_targets") {
        wide_spell_targets_ = on;
    } else if (id == "god_mode") {
        game_.set_god_mode(on);
    } else {
        return false;
    }
    return true;
}

void MenuUi::apply(const char* id) {
    re::menu::Menu& m = menu_.settings();
    const int v = m.value(id);
    if (apply_cheat(id, v != 0) || apply_ring_place(id)) return;
    const std::string key = id;
    if (key == "window") {
        window_.set_mode(static_cast<DisplayMode>(v));
        m.set(id, static_cast<int>(window_.mode()));  // not every machine can do exclusive fullscreen: stays borderless
    } else if (key == "borders") {
        window_.set_border(v == 1 ? BorderMode::Black : BorderMode::Blur);
    } else if (key == "integer_scale") {
        window_.set_integer_scale(v != 0);
    } else if (key == re::settings::kZoomKey || key == "widescreen") {
        wide_ = m.value("widescreen") != 0;
        window_.set_picture_zoom(m.value(re::settings::kZoomKey), wide_);
        m.set_window_size(window_.window_size());
    } else if (key == "hud_position") {
        hud_inset_ = v * kHudPositionStep;
    } else if (key == "ui_size") {
        ui_scale_ = v;
    } else if (key == "game_language") {
        text_language() = v > 0 ? &start_.languages[static_cast<std::size_t>(v) - 1] : nullptr;
    } else if (key == "master_volume" || key == "music_volume" || key == "sfx_volume") {
        if (start_.apply_volumes)
            start_.apply_volumes({m.value("master_volume"), m.value("music_volume"), m.value("sfx_volume")});
    } else if (key == "menu_key") {
        game_.set_menu_key(v);
    } else if (key == "speed") {
        game_.set_speed(debug::kSpeeds[static_cast<std::size_t>(std::clamp(v, 0, 4))]);
    } else if (key == "info") {
        game_.set_overlay(v != 0);
    } else if (key == re::perf::kLevelKey) {
        window_.performance().set_level(static_cast<re::perf::Level>(v));
    } else if (key == re::perf::kCornerKey) {
        window_.performance().set_corner(static_cast<re::perf::Corner>(v));
    }
    save_settings();
}

void MenuUi::save_settings() const {
    // Rows with a section go to evermore.ini, those the launcher offers too to launcher.ini.
    if (!background_mode()) menu_.settings().save(debug::ini_store((start_.exe_dir / L"evermore.ini").wstring()));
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
    return {wide_ ? window_.wide_width() : 0, hud_inset_, ui_scale_};
}

// Everything that goes into the menu picture, as text: it is only redrawn when that changes (a 4K picture costs
// several milliseconds and the menu mostly stands still).
std::string MenuUi::paint_state(Size client, int unit) const {
    const debug::SlotMenuView view = game_.menu_view();
    std::string s = std::to_string(client.w) + "x" + std::to_string(client.h) + "/" + std::to_string(unit) + "/" +
                    std::to_string(menu_.tab()) + "/" + std::to_string(menu_.settings().row()) +
                    (menu_.settings().capturing() ? "/capture/" : "/") + std::to_string(view.selected) + "/" +
                    view.message + "/" + std::to_string(reinterpret_cast<std::uintptr_t>(view.preview));
    for (const re::menu::Entry* e : menu_.settings().rows()) s += "|" + menu_.settings().shown(*e);
    s += "|" + menu_.settings().typing() + "|" + menu_.hint() + "|" + view.message;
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
