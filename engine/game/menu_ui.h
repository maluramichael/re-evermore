#pragma once
// Das interne Menü im Fenster (#3769): Tasten, Einstellungen anwenden und speichern, Überlagerung. Der Zustand des
// Menüs (offen, Platz) gehört dem Spiel (debug::DebugState); hier liegen nur Reiter und Einstellungen
// (ui/internal_menu, re::menu in common). Eingaben, die das Menü der Plätze nicht meint, bekommt das Spiel gefiltert.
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

// Anfangswerte der Einstellungen im Menü (die der Start gewählt hat).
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
    // Das Menü öffnet nie im Hintergrundmodus (HANDBUCH.md Abschnitte 18 und 30); nur Tests heben das auf.
    bool allow_in_background = false;
    int menu_key = debug::kDefaultMenuKey;
    std::filesystem::path exe_dir;  // evermore.ini und launcher.ini
    // Gefundene Sprachfassungen (gehören der Sitzung); die gewählte steht in text_language().
    evermore::span<const TextLanguage> languages;
};

class MenuUi {
public:
    MenuUi(Game& game, Window& window, const MenuStart& start);

    // Vor Game::update: Tasten des Menüs auswerten (Reiter, Einstellungen), nur beim Drücken.
    void update(const debug::KeyDown& keys);
    // Tasten für das Spiel: auf einem Reiter der Einstellungen sind Pfeile, Enter und Ziffern Sache des Menüs.
    debug::KeyDown filter(const debug::KeyDown& keys) const;
    // Breitbild-Wunsch des Fensters aus den Einstellungen.
    WideSpec wide_spec() const;
    int spell_target_width() const { return wide_spell_targets_ ? wide_spec().width : 0; }
    // Überlagerung für Window::present, nullptr solange das Menü zu ist.
    const Image* overlay();
    // Reiter, der gerade offen ist (0: Spielstände).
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
    void apply_controls(std::string_view id, int value);
    void save_settings() const;
    bool apply_cheat(std::string_view id, bool on);
    const Image* map_preview();
    bool menu_ui_capturing() const { return menu_.open() && menu_.settings().capturing(); }

    Game& game_;
    Window& window_;
    std::vector<const char*> language_names_;  // vor menu_: das Menü zeigt darauf
    ui::InternalMenu menu_;
    MenuStart start_;
    bool wide_ = false, wide_spell_targets_ = false;
    int hud_inset_ = kHudEdges;
    int ui_scale_ = 1;
    Image overlay_;
    Image preview_;  // the map chosen on the tab Cheats
    int preview_map_ = -1;
    std::string overlay_state_;  // wovon overlay_ gezeichnet ist; gleich: nicht neu zeichnen
    std::string paint_state(Size client, int unit) const;
    std::array<bool, 256> prev_{};
    bool was_open_ = false;
    int swallow_vk_ = 0;  // eben belegte Taste: für das Spiel unten, bis sie losgelassen ist
};

}  // namespace evermore::game
