// Das interne Menü im Fenster (#3769, game/menu_ui): Tasten, Reiter, Einstellungen wirken und das Spiel bekommt nur,
// was ihm gehört.
#include "os_compat.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>

#include "check.h"
#include "core/background.h"
#include "core/utf8.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/menu_ui.h"
#include "game_support.h"
#include "picture_file.h"
#include "platform/display.h"
#include "platform/settings_file.h"
#include "platform/win32_util.h"
#include "platform/window.h"
#include "re/menu_standard.h"
#include "support.h"
#include "world/room.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::FakeKeys;

namespace {

struct RigStart {
    std::function<void(MenuStart&)> adjust;
    KeyMap bindings = KeyMap::defaults();
};

struct Rig {
    FakeKeys keys;
    std::unique_ptr<GameData> data;
    std::unique_ptr<Game> game;
    std::unique_ptr<Window> window;
    std::unique_ptr<MenuUi> menu;

    explicit Rig(const std::string& rom_dir, const std::string& renderer = "auto",
                 const std::filesystem::path& exe_dir = std::filesystem::temp_directory_path(),
                 const RigStart& config = {}) {
        data = evermore::test::game_data(rom_dir);
        if (!data) return;
        GameSetup setup;
        setup.start = "room 49";
        setup.logic_hz = 50;
        setup.replay_budget_ms = 0;
        setup.keys = config.bindings;
        game = std::make_unique<Game>(
            *data, std::make_unique<FieldStage>(*data->room(kPrologueMap), FieldStage::Start{}), setup);
        WindowOptions o;
        o.visible = false;
        o.test_modes = true;
        o.client_w = 1280;
        o.client_h = 720;
        o.renderer = renderer;
        window = std::make_unique<Window>(o);
        MenuStart start;
        start.widescreen = true;
        start.allow_in_background = true;
        start.developer = true;  // mit ihm sind die Reiter am breitesten
        start.exe_dir = exe_dir;
        start.menu_key = config.bindings.menu();
        if (config.adjust) config.adjust(start);
        menu = std::make_unique<MenuUi>(*game, *window, start);
        window->present(game->picture(menu->wide_spec()));  // the window chooses its renderer
    }

    void tick() const {
        menu->update(keys.query());
        game->set_spell_target_width(menu->spell_target_width());
        game->update(menu->filter(keys.query()), 0);
    }
    // Das Bild, das das Fenster zeigt: Spielbild im Fenster, mit der Überlagerung (Belegbild; die PNG-Ausgabe kennt
    // kein Alpha).
    void save_composite(const std::filesystem::path& file) const {
        const Image pic = game->picture(menu->wide_spec());
        const Image* ov = menu->overlay();
        if (!ov) return;
        constexpr bool kInteger = false, kCrop = false;
        const float scale = display_scale(ov->width, ov->height, pic.width, pic.height, kInteger, kCrop);
        const Rect at = display_rect(ov->width, ov->height, pic.width, pic.height, scale);
        save_png(compose(pic, ov->width, ov->height, at, BorderMode::Blur, ov), file.wstring());
    }
    // So viele Logikbilder spielen, dass die Karte steht.
    void run(int frames) const {
        for (int i = 0; i < frames; ++i) game->update(menu->filter(keys.query()), 1);
    }
    // Ein Durchlauf mit gedrückter Taste, dann losgelassen.
    void tap(int vk) {
        keys.down[static_cast<std::size_t>(vk)] = true;
        tick();
        keys.down[static_cast<std::size_t>(vk)] = false;
        tick();
    }
};

// Keine Zeile reicht rechts weiter als der Rahmen des Menüfensters (die erste gezeichnete Zeile).
bool inside_frame(const Image& ov) {
    const std::uint32_t dim = ov.at(0, 0);
    int frame = -1;
    for (int y = 0; y < ov.height; ++y) {
        int right = ov.width - 1;
        while (right >= 0 && ov.at(right, y) == dim) --right;
        if (frame < 0) frame = right;
        if (right > frame && frame >= 0) return false;
    }
    return frame >= 0;
}

void open_controls(Rig& r, int menu_key) {
    r.tap(menu_key);
    for (int i = 0; i < 4; ++i) r.tap(VK_TAB);
}

void save_controls(const Rig& r, const char* name) {
    const Image* overlay = r.menu->overlay();
    if (!overlay) return check(false, "Controls overlay is open");
    const Rect rect{0, 0, overlay->width, overlay->height};
    const Image background(overlay->width, overlay->height, 0xFF202020);
    const Image image = compose(background, rect.w, rect.h, rect, BorderMode::Black, overlay);
    check(save_png(image, (std::filesystem::path(evermore::test::out_dir()) / name).wstring()), name);
}

void move_control_bindings(Rig& r) {
    open_controls(r, VK_F10);
    for (int i = 0; i < 5; ++i) r.tap(VK_DOWN);  // B button
    const auto& menu = r.menu->internal().settings();
    save_controls(r, "controls-before.png");

    const bool background = background_mode();
    set_background_mode(false);
    r.tap(VK_RETURN);
    r.tap('D');
    check(menu.keys("a").empty(), "A loses its only key, even though it was its default");
    check(menu.keys("x") == std::vector<int>{'W'}, "D leaves every other button and W remains on X");
    check(menu.keys("b") == std::vector<int>({'S', 'D'}), "D joins the existing key on B");
    save_controls(r, "controls-after.png");

    r.tap(VK_RETURN);
    r.tap(VK_F10);
    check(menu.keys("b") == std::vector<int>({'S', 'D'}), "a pad binding cannot take the menu key");
    check(menu.value("menu_key") == VK_F10, "F10 remains the menu key");
    r.tap(VK_RETURN);
    r.tap('D');
    check(menu.keys("b") == std::vector<int>{'S'}, "pressing D again on B removes it");
    for (int i = 5; i < 12; ++i) r.tap(VK_DOWN);  // Menu key
    r.tap(VK_RETURN);
    r.tap('S');
    set_background_mode(background);
    check(r.game->menu_key() == 'S', "S opens the menu from now on");
    check(menu.keys("b").empty(), "S leaves the B button");
    r.tap(VK_ESCAPE);
    check(!r.game->debug_state().menu, "Esc closes the menu");
    check(r.game->keys().keys(Pad::A).empty(), "the game sees A as unbound");
    check(r.game->keys().keys(Pad::B).empty(), "the game sees B as unbound");
}

}  // namespace

EVERMORE_TEST_DATA(menu_ui_ctrl_f11_switches_the_performance_display) {
    Rig r(rom_dir);
    if (!r.data) return check(false, "Europa-ROM geladen");
    re::perf::Display& perf = r.window->performance();
    const re::perf::Level first = perf.level();
    r.tap(VK_F11);
    check(perf.level() == first, "F11 alone does nothing");
    r.keys.down[VK_CONTROL] = true;
    for (int i = 1; i <= 3; ++i) {
        r.tap(VK_F11);
        check(static_cast<int>(perf.level()) == (static_cast<int>(first) + i) % 3, "Ctrl+F11: next level in the game");
    }
    // Proof pictures: what the window shows at each level, in the game.
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "performance";
    std::filesystem::create_directories(out_dir);
    r.run(120);
    for (const char* name : re::perf::kLevelNames) {
        perf.set_level(re::perf::level_from(name));
        for (int i = 0; i < 90; ++i) {
            r.window->present(r.game->picture(r.menu->wide_spec()), r.menu->overlay());
            r.run(1);
        }
        Image shown;
        check(
            r.window->read_back(shown) && save_png(shown, (out_dir / (std::string("game-") + name + ".png")).wstring()),
            "picture of the level " + std::string(name));
    }
    perf.set_level(first);
    r.keys.down[VK_F11] = true;
    check(!r.menu->filter(r.keys.query())(VK_F11), "the game does not get the F11 of Ctrl+F11");
    r.keys.down[VK_F11] = false;
    r.tick();
    r.keys.down[VK_CONTROL] = false;
    r.tap(VK_F10);
    r.keys.down[VK_CONTROL] = true;
    r.tap(VK_F11);
    r.keys.down[VK_CONTROL] = false;
    const re::menu::Menu& m = r.menu->internal().settings();
    check(m.value("performance_display") == static_cast<int>(perf.level()) && perf.level() != first,
          "Ctrl+F11 with the menu open: the row follows");
    perf.set_level(re::perf::Level::Detailed);
    r.window->present(r.game->picture(r.menu->wide_spec()), r.menu->overlay());
    Image shown;
    check(r.window->read_back(shown) && save_png(shown, (out_dir / "menu-detailed.png").wstring()),
          "picture with the menu open");
}

EVERMORE_TEST_DATA(menu_ui_tabs_and_settings_work_from_the_keyboard) {
    Rig r(rom_dir);
    if (!r.data) return check(false, "Europa-ROM geladen");
    check(r.menu->overlay() == nullptr, "zu: keine Überlagerung");
    r.run(120);
    r.tap(VK_F10);
    check(r.game->debug_state().menu && r.menu->overlay() != nullptr, "F10 öffnet das Menü mit Überlagerung");
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "menu";
    std::filesystem::create_directories(out_dir);
    r.save_composite(out_dir / "ui-saves.png");
    check(inside_frame(*r.menu->overlay()), "kein Reiter ragt aus dem Fenster (#3982)");
    r.tap(VK_TAB);  // Spiel
    r.save_composite(out_dir / "ui-game.png");
    r.tap(VK_TAB);  // Grafik
    r.save_composite(out_dir / "ui-graphics.png");
    for (int i = 0; i < 4; ++i) r.tap(VK_DOWN);
    check(r.menu->wide_spec().width > kSnesWidth, "Breitbild an (Vorgabe aus dem Start)");
    r.tap(VK_RETURN);
    check(r.menu->wide_spec().width == 0, "Enter auf Widescreen schaltet es aus");
    r.tap(VK_RETURN);
    r.tap(VK_DOWN);
    r.tap(VK_RIGHT);
    check(r.menu->wide_spec().width > kSnesWidth && r.menu->wide_spec().hud_inset == 10,
          "Right moves the HUD inward by 10% while widescreen is active");
    r.tap(VK_DOWN);
    r.tap(VK_RIGHT);
    check(r.menu->wide_spec().ui_scale == 2, "Rechts auf Interface size: 2");
    check(r.game->debug_state().slot == 1, "Pfeile auf einem Reiter der Einstellungen wählen keinen Platz");
    r.tap(VK_TAB);  // Ton
    r.save_composite(out_dir / "ui-sound.png");
    check(inside_frame(*r.menu->overlay()), "the tab Sound stays inside the panel");
    r.tap(VK_TAB);  // Steuerung
    r.save_composite(out_dir / "ui-controls.png");
    check(inside_frame(*r.menu->overlay()), "the twelve buttons stay inside the panel");
    r.tap(VK_RETURN);  // a row of several keys: the hint says what the next press does
    r.save_composite(out_dir / "ui-controls-pad-capture.png");
    r.tap(VK_ESCAPE);
    r.tap(VK_UP);  // from the first row around to the last: the menu key
    r.tap(VK_RETURN);
    r.save_composite(out_dir / "ui-controls-capture.png");
    r.tap('K');
    check(r.game->menu_key() == 'K', "Menütaste neu belegt: K");
    r.tap(VK_ESCAPE);
    check(!r.game->debug_state().menu && r.menu->overlay() == nullptr, "Esc schließt, die Überlagerung ist weg");
}

EVERMORE_TEST_DATA(menu_ui_moves_pad_keys_and_keeps_unbound_buttons) {
    const auto dir = std::filesystem::temp_directory_path() / "re-evermore-test-bindings";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto ini = (dir / "evermore.ini").wstring();
    write_setting(ini, "keys", "x", "D,W");
    std::vector<std::string> errors;
    const KeyMap old = load_key_map(ini, errors);
    check(errors.empty(), "the legacy duplicate loads without errors");
    check(old.keys(Pad::A) == std::vector<int>{'D'}, "A starts with its default D");
    check(old.keys(Pad::X) == std::vector<int>({'D', 'W'}), "X starts with the same D plus W");

    {
        Rig r(rom_dir, "auto", dir, {{}, old});
        if (!r.data) return check(false, "Europe ROM loaded");
        move_control_bindings(r);
    }
    const KeyMap saved = load_key_map(ini, errors);
    check(errors.empty(), "the changed bindings reload without errors");
    check(saved.menu() == 'S', "the menu key is saved");
    check(saved.keys(Pad::A).empty(), "A is still unbound after reloading");
    check(saved.keys(Pad::B).empty(), "B is still unbound after reloading");
    check(saved.keys(Pad::X) == std::vector<int>{'W'}, "X still has W after reloading");
    Rig restarted(rom_dir, "auto", dir, {{}, saved});
    if (!restarted.data) return check(false, "Europe ROM loaded again");
    open_controls(restarted, 'S');
    const auto& menu = restarted.menu->internal().settings();
    check(menu.keys("a").empty(), "Controls shows A as unbound after restart");
    check(menu.keys("b").empty(), "Controls shows B as unbound after restart");
    std::filesystem::remove_all(dir);
}

// The launcher's settings that the menu can change too. Outside background mode only for the two taps that write: the
// window is hidden already, and launcher.ini lies in a folder of its own.
EVERMORE_TEST_DATA(menu_ui_game_tab_writes_skip_intro_and_logic_rate_for_the_next_start) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "re-evermore-test-next-start";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::wstring ini = (dir / "launcher.ini").wstring();
    write_setting(ini, "launcher", "mine", "kept");
    Rig r(rom_dir, "auto", dir);
    if (!r.data) return check(false, "Europa-ROM geladen");
    r.tap(VK_F10);
    r.tap(VK_TAB);   // Game
    r.tap(VK_DOWN);  // past "Restart game" and "Exit game"
    r.tap(VK_DOWN);
    const bool background = background_mode();
    set_background_mode(false);
    r.tap(VK_RIGHT);  // Skip the intro
    r.tap(VK_DOWN);
    r.tap(VK_RIGHT);  // Logic rate
    set_background_mode(background);
    const std::string skip = read_setting(ini, "launcher", "skip_intro");
    const std::string rate = read_setting(ini, "launcher", "hz");
    check(skip == "0", "skip_intro as the launcher reads it: " + skip);
    check(rate == "1", "hz as the launcher reads it (1: 50 Hz): " + rate);
    check(read_setting(ini, "launcher", "mine") == "kept", "an unknown key stays");
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "menu";
    std::filesystem::create_directories(out_dir);
    r.save_composite(out_dir / "ui-game-next-start.png");
    check(inside_frame(*r.menu->overlay()), "the longest value stays inside the panel");
    std::filesystem::remove_all(dir);
}

// A change applies at once and is stored. A volume given for this start only (-musicvolume) is not stored with it.
EVERMORE_TEST_DATA(menu_ui_sound_tab_applies_and_stores_the_volume) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "re-evermore-test-sound";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::optional<Volumes> heard;
    Rig r(rom_dir, "auto", dir, {[&heard](MenuStart& start) {
              start.volumes.music = 40;
              start.apply_volumes = [&heard](const Volumes& v) { heard = v; };
          }});
    if (!r.data) return check(false, "Europa-ROM geladen");
    r.tap(VK_F10);
    for (int i = 0; i < 3; ++i) r.tap(VK_TAB);  // Game, Graphics, Sound
    check(!heard, "nothing changed yet");
    const bool background = background_mode();
    set_background_mode(false);
    r.tap(VK_LEFT);  // Master, one step down
    set_background_mode(background);
    check(heard && heard->master == 95 && heard->music == 40, "applied at once");
    const std::wstring ini = (dir / "evermore.ini").wstring();
    check(read_setting(ini, "sound", "master_volume") == "95", "stored");
    check(read_setting(ini, "sound", "music_volume").empty(), "the volume of this start stays unwritten");
    std::filesystem::remove_all(dir);
}

EVERMORE_TEST_DATA(menu_ui_stays_open_when_the_display_mode_changes) {
    Rig r(rom_dir);
    if (!r.data) return check(false, "Europa-ROM geladen");
    r.tap(VK_F10);
    r.tap(VK_TAB);  // Spiel
    r.tap(VK_TAB);  // Grafik, erste Zeile: Anzeigemodus
    r.tap(VK_RIGHT);
    check(r.window->mode() == DisplayMode::Borderless, "Rechts: randloses Fenster");
    check(r.game->debug_state().menu, "das Menü bleibt offen");
    const Image* ov = r.menu->overlay();
    const Size c = r.window->client_size();
    check(ov != nullptr && ov->width == c.w && ov->height == c.h, "Überlagerung passt zur neuen Fenstergröße");
    r.tap(VK_LEFT);
    check(r.window->mode() == DisplayMode::Window && r.game->debug_state().menu, "Links: wieder Fenster, Menü offen");
}

EVERMORE_TEST_DATA(menu_ui_saves_tab_keeps_the_slot_keys) {
    Rig r(rom_dir);
    if (!r.data) return check(false, "Europa-ROM geladen");
    r.tap(VK_ESCAPE);
    check(r.game->debug_state().menu, "Esc öffnet das Menü");
    r.tap(VK_DOWN);
    check(r.game->debug_state().slot == 2, "auf dem Reiter Spielstände wählen die Pfeile den Platz");
    r.tap(VK_RIGHT);
    check(r.menu->current_tab() == 0, "Rechts wechselt den Reiter nicht, nur Tab");
    r.tap(VK_TAB);
    r.tap(VK_DOWN);
    check(r.game->debug_state().slot == 2, "auf dem Reiter Spiel wählen die Pfeile keinen Platz mehr");
}

EVERMORE_TEST_DATA(menu_ui_game_tab_restarts_and_exits) {
    Rig r(rom_dir);
    if (!r.data) return check(false, "Europa-ROM geladen");
    r.run(30);
    const std::size_t ticks = r.game->flow().ticks();
    r.tap(VK_ESCAPE);
    r.tap(VK_TAB);  // Spiel: erste Zeile "Restart game"
    r.tap(VK_RETURN);
    check(!r.game->debug_state().menu, "Neustart schließt das Menü");
    check(r.game->flow().ticks() < ticks, "Neustart: der Lauf beginnt von vorn");
    r.tap(VK_ESCAPE);
    check(r.game->debug_state().menu, "Esc öffnet das Menü wieder");
    for (int i = 0; i < 6 && r.menu->current_tab() != 1; ++i) r.tap(VK_TAB);  // das Menü öffnet beim letzten Reiter
    check(r.menu->current_tab() == 1, "Tab: Reiter Spiel");
    r.tap(VK_DOWN);
    r.tap(VK_RETURN);  // "Exit game"
    r.window->pump();
    check(r.window->closed(), "Exit game schließt das Fenster");
}

namespace {

// Zeile "renderer" auf dem offenen Reiter Grafik: Anzeigetext, sonst leer.
std::string renderer_row(const MenuUi& ui) {
    const re::menu::Menu& m = ui.internal().settings();
    for (const re::menu::Entry* e : m.rows())
        if (std::string(e->id) == "renderer") return m.shown(*e);
    return {};
}

// Die gewählte Zeile des Reiters Grafik.
std::string selected_row(const MenuUi& ui) {
    const re::menu::Menu& m = ui.internal().settings();
    return m.rows()[static_cast<std::size_t>(m.row())]->id;
}

bool select_row(Rig& r, std::string_view tab, std::string_view row) {
    const re::menu::Menu& m = r.menu->internal().settings();
    for (int i = 0; i < r.menu->internal().tab_count(); ++i) {
        const auto rows = m.rows();
        if (r.menu->current_tab() != 0 && !rows.empty() && std::string_view(rows.front()->tab) == tab) {
            for (std::size_t n = 0; n < rows.size(); ++n) {
                if (selected_row(*r.menu) == row) return true;
                r.tap(VK_DOWN);
            }
            return false;
        }
        r.tap(VK_TAB);
    }
    return false;
}

void enable_wide_spell_targeting(Rig& r) {
    const re::menu::Menu& m = r.menu->internal().settings();
    if (!select_row(r, re::menu::kTabCheats, "wide_spell_targets"))
        return check(false, "widescreen spell targeting is in Cheats");
    check(m.value("wide_spell_targets") == 0 && r.game->flow().spell_target_width() == 0,
          "widescreen spell targeting defaults off");
    r.tap(VK_RETURN);
    const int wide_width = r.menu->wide_spec().width;
    check(wide_width > kSnesWidth && r.game->flow().spell_target_width() == wide_width,
          "Cheats enables targeting in the wider view");
    if (!select_row(r, re::menu::kTabPicture, "widescreen")) return check(false, "Widescreen row found");
    r.tap(VK_RETURN);
    check(r.game->flow().spell_target_width() == 0, "4:3 keeps ordinary targeting");
    r.tap(VK_RETURN);
    check(r.game->flow().spell_target_width() == wide_width, "returning to widescreen restores the active cheat");
}

void check_renderer_row(const std::string& rom_dir, const std::string& option, const char* expect_if_known) {
    Rig r(rom_dir, option);
    if (!r.data) return check(false, "Europa-ROM geladen");
    r.tap(VK_F10);
    r.tap(VK_TAB);  // Spiel
    r.tap(VK_TAB);  // Grafik
    // Gezeigt wird, was das Fenster wirklich benutzt, auch wenn Direct3D 9 fehlt und es auf GDI zurückfiel.
    const std::string used = r.window->renderer();
    check(renderer_row(*r.menu) == used,
          "Option " + option + ": das Menü zeigt \"" + used + "\", gezeigt: \"" + renderer_row(*r.menu) + "\"");
    if (expect_if_known) check(used == expect_if_known, "Option " + option + " benutzt " + expect_if_known);
    // Hoch und runter durch alle Zeilen: die Anzeigezeile wird nie gewählt, ihr Wert bleibt.
    for (int i = 0; i < 20; ++i) {
        r.tap(i < 10 ? VK_DOWN : VK_UP);
        check(selected_row(*r.menu) != "renderer", "Pfeile überspringen die Anzeigezeile");
    }
    for (int i = 0; i < 4; ++i) r.tap(VK_RETURN), r.tap(VK_LEFT), r.tap(VK_RIGHT);
    check(renderer_row(*r.menu) == used, "Links, Rechts und Enter ändern den Renderer nicht");
    check(r.window->renderer() == used, "das Fenster behält seinen Renderer");
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "menu";
    std::filesystem::create_directories(out_dir);
    r.save_composite(out_dir / ("ui-graphics-renderer-" + option + ".png"));
}

int save_zoom_frame(const Rig& r, const std::filesystem::path& out_dir, const std::string& name) {
    const Image picture = r.game->picture(r.menu->wide_spec());
    r.window->present(picture);
    const Size client = r.window->client_size();
    const Rect rect = r.window->image_rect();
    std::printf("     %s: client %dx%d, picture %dx%d at %d,%d, source %dx%d\n", name.c_str(), client.w, client.h,
                rect.w, rect.h, rect.x, rect.y, picture.width, picture.height);
    Image frame;
    check(r.window->read_back(frame) && save_png(frame, (out_dir / (name + ".png")).wstring()), name);
    return picture.width;
}

}  // namespace

EVERMORE_TEST_DATA(menu_ui_zoom_resizes_the_original_picture_and_reveals_more_map) {
    Rig r(rom_dir, "gdi");
    if (!r.data) return check(false, "Europe ROM loaded");
    if (!r.game->teleport(103, Kit::Carried)) return check(false, "jumped to a playable map");
    r.run(100);
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "zoom";
    std::filesystem::create_directories(out_dir);
    const auto capture = [&](const std::string& name) { return save_zoom_frame(r, out_dir, name); };

    const Size initial = r.window->client_size();
    const int auto_width = capture("wide-automatic");
    r.tap(VK_F10);
    if (!select_row(r, re::menu::kTabPicture, "zoom")) return check(false, "Zoom row found");
    for (const int zoom : {1, 2}) {
        r.tap(VK_RIGHT);
        const int shown_width = capture("wide-" + std::to_string(zoom) + "x");
        const int wanted_width = r.menu->wide_spec().width;
        const Size client = r.window->client_size();
        const Rect rect = r.window->image_rect();
        check(r.window->zoom() == zoom && client.w == initial.w && client.h == initial.h,
              "fixed zoom applies without resizing a widescreen window");
        check(wanted_width == initial.w / zoom && shown_width > auto_width && shown_width <= wanted_width &&
                  rect.w == shown_width * zoom && rect.h == kSnesHeight * zoom,
              "map room limits the wide picture, and the renderer keeps the chosen factor");
    }
    r.tap(VK_LEFT);
    r.tap(VK_ESCAPE);
    const Image before_walk = r.game->picture(r.menu->wide_spec());
    r.keys.down[VK_DOWN] = true;
    r.run(30);
    r.keys.down[VK_DOWN] = false;
    check(r.game->picture(r.menu->wide_spec()).pixels != before_walk.pixels, "1x picture updates while walking");
    capture("wide-1x-after-walking");
    r.tap(VK_F10);
    if (!select_row(r, re::menu::kTabPicture, "zoom")) return check(false, "Zoom row found again");
    r.tap(VK_LEFT);
    r.tap(VK_DOWN);
    r.tap(VK_RETURN);
    check(r.menu->wide_spec().width == 0, "widescreen is off");
    capture("original-automatic");
    r.tap(VK_UP);
    for (const int zoom : {1, 2, 3}) {
        r.tap(VK_RIGHT);
        const std::string name = "original-" + std::to_string(zoom) + "x";
        check(capture(name) == kSnesWidth, "original field of view");
        const Size client = r.window->client_size();
        const Rect rect = r.window->image_rect();
        check(client.w == kSnesWidth * zoom && client.h == kSnesHeight * zoom && rect.w == client.w &&
                  rect.h == client.h && rect.x == 0 && rect.y == 0,
              name + " closely fits the frame");
    }
}

EVERMORE_TEST_DATA(menu_ui_cheats_switches_end_in_the_running_game) {
    Rig r(rom_dir, "auto", std::filesystem::temp_directory_path(), {[](MenuStart& start) { start.developer = false; }});
    if (!r.data) return check(false, "Europe ROM loaded");
    if (!r.game->teleport(38, Kit::Carried)) return check(false, "jumped to a playable map");
    r.run(100);
    const Scene& scene = r.game->flow().scene();
    if (scene.kind() != SceneKind::Field) return check(false, "on the field");
    const auto& field = static_cast<const FieldStage&>(scene);
    if (!field.actors()) return check(false, "field actors are running");
    r.tap(VK_F10);
    if (!select_row(r, re::menu::kTabGame, "cheats")) return check(false, "Cheats master switch found");
    const re::menu::Menu& m = r.menu->internal().settings();
    const auto initial_tabs = m.tabs();
    check(std::find(initial_tabs.begin(), initial_tabs.end(), re::menu::kTabCheats) == initial_tabs.end(),
          "Cheats tab starts hidden");
    r.tap(VK_RETURN);
    if (!select_row(r, re::menu::kTabCheats, "max_damage")) return check(false, "999 damage row found");
    check(m.value("max_damage") == 0 && !r.game->flow().max_damage(), "999 damage defaults off");
    r.tap(VK_RETURN);
    check(field.actors()->damage_cheat() == DamageCheat::On, "999 damage applies immediately");
    r.tap(VK_RETURN);
    check(field.actors()->damage_cheat() == DamageCheat::Off, "ordinary damage returns immediately");
    r.tap(VK_RETURN);
    r.tap(VK_DOWN);
    check(selected_row(*r.menu) == "walk_through_walls", "Walk through walls is directly below 999 damage");
    check(m.value("walk_through_walls") == 0 && !r.game->flow().walk_through_walls(), "noclip defaults off");
    const bool evidence = !evermore::environment_variable(L"EVERMORE_E2E_OUT").empty();
    const auto out = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e");
    if (evidence) {
        std::filesystem::create_directories(out);
        r.save_composite(out / "cheats-walk-through-walls-off.png");
    }
    r.tap(VK_RETURN);
    check(r.game->flow().walk_through_walls(), "the F10 switch enables noclip");
    if (evidence) r.save_composite(out / "cheats-walk-through-walls-on.png");
    enable_wide_spell_targeting(r);
    if (!select_row(r, "developer", "god_mode")) return check(false, "God mode row found");
    r.tap(VK_RETURN);
    check(field.actors()->god_mode, "God mode is on");
    if (!select_row(r, re::menu::kTabGame, "cheats")) return check(false, "Cheats master switch found");
    r.tap(VK_RETURN);
    const auto tabs = m.tabs();
    check(std::find(tabs.begin(), tabs.end(), re::menu::kTabCheats) == tabs.end(), "Cheats tab is hidden");
    check(!field.actors()->god_mode && field.actors()->damage_cheat() == DamageCheat::Off,
          "Cheats off ends both combat switches");
    check(r.game->flow().spell_target_width() == 0, "Cheats off restores ordinary targeting");
    check(!r.game->flow().walk_through_walls() && m.value("walk_through_walls") == 0, "Cheats off ends noclip");
    r.tap(VK_RETURN);
    if (!select_row(r, re::menu::kTabCheats, "max_damage")) return check(false, "Cheats tab is back");
    check(m.value("max_damage") == 0 && m.value("god_mode") == 0 && m.value("wide_spell_targets") == 0 &&
              r.game->flow().spell_target_width() == 0,
          "reopening Cheats leaves the switches off");
}

EVERMORE_TEST_DATA(menu_ui_graphics_tab_names_the_gdi_renderer) {
#ifdef _WIN32
    check_renderer_row(rom_dir, "gdi", "GDI");
#else
    check_renderer_row(rom_dir, "gdi", "SDL2");  // the SDL window has one renderer, whatever the option says
#endif
}

EVERMORE_TEST_DATA(menu_ui_graphics_tab_names_the_renderer_that_d3d9_ended_up_with) {
    check_renderer_row(rom_dir, "d3d9", nullptr);
}
