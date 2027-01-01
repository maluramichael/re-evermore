#pragma once
// The internal menu in the window (#3769): keys, apply and save settings, overlay. The state of the menu (open,
// slot) belongs to the game (debug::DebugState); here are only tabs and settings (ui/internal_menu, re::menu in
// common). Inputs the slot menu does not mean, the game gets filtered.
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "core/span.h"

#include "debug/debug_keys.h"
#include "game/game.h"
#include "game/volumes.h"
#include "gfx/wide_layout.h"
#include "platform/window.h"
#include "text/language.h"
#include "ui/internal_menu.h"

namespace evermore::game {

// Initial values of the menu settings (those chosen at start).
struct MenuStart {
    bool widescreen = false;
    int hud_inset = kHudEdges;
    int ui_scale = 1;
    int logic_hz = 60;  // frames per second the performance display measures against
    bool skip_intro = true;
    Volumes volumes;
    std::function<void(const Volumes&)> apply_volumes;  // a changed row of the tab Sound, at once
    bool integer_scale = true, black_borders = false;
    bool developer = false;  // cheats: tabs Cheats and Developer
    // The menu never opens in background mode (HANDBUCH.md sections 18 and 30); only tests lift that.
    bool allow_in_background = false;
    int menu_key = debug::kDefaultMenuKey;
    std::filesystem::path exe_dir;  // evermore.ini and launcher.ini
    // Found language versions (they belong to the session); the chosen one is in text_language().
    evermore::span<const TextLanguage> languages;
};

class MenuUi {
public:
    MenuUi(Game& game, Window& window, const MenuStart& start);

    // Before Game::update: evaluate the keys of the menu (tabs, settings), only on press.
    void update(const debug::KeyDown& keys);
    // Keys for the game: on a settings tab arrows, Enter and digits belong to the menu.
    debug::KeyDown filter(const debug::KeyDown& keys) const;
    // The window's widescreen wish from the settings.
    WideSpec wide_spec() const;
    int spell_target_width() const { return wide_spell_targets_ ? wide_spec().width : 0; }
    // Overlay for Window::present, nullptr while the menu is closed.
    const Image* overlay();
    // Tab that is currently open (0: saves).
    int current_tab() const { return menu_.tab(); }
    const ui::InternalMenu& internal() const { return menu_; }

private:
    bool pressed(const debug::KeyDown& keys, int vk);
    void refresh();
    void start_performance();
    void performance_key(const debug::KeyDown& keys);
    void show_renderer();
    void follow_game_menu(bool open);
    void capture_key(const debug::KeyDown& keys);
    void type_number(const debug::KeyDown& keys);
    void act(const char* id);
    void apply(const char* id);
    void save_settings() const;
    bool apply_cheat(std::string_view id, bool on);
    bool apply_ring_place(std::string_view id);
    void show_ring_places();
    const Image* map_preview();
    bool menu_ui_capturing() const { return menu_.open() && menu_.settings().capturing(); }

    Game& game_;
    Window& window_;
    std::vector<const char*> language_names_;  // before menu_: the menu points to it
    ui::InternalMenu menu_;
    MenuStart start_;
    bool wide_ = false, wide_spell_targets_ = false;
    int hud_inset_ = kHudEdges;
    int ui_scale_ = 1;
    Image overlay_;
    Image preview_;  // the map chosen on the tab Cheats
    int preview_map_ = -1;
    std::string overlay_state_;  // what overlay_ is drawn from; equal: do not redraw
    std::string paint_state(Size client, int unit) const;
    std::array<bool, 256> prev_{};
    bool was_open_ = false;
    int swallow_vk_ = 0;  // key just bound: down for the game until released
};

}  // namespace evermore::game
