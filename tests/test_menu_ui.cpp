// Das interne Menü im Fenster (#3769, game/menu_ui): Tasten, Reiter, Einstellungen wirken und das Spiel bekommt nur,
// was ihm gehört.
#include <windows.h>

#include <filesystem>
#include <memory>

#include "check.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/menu_ui.h"
#include "game_support.h"
#include "gfx/png.h"
#include "platform/display.h"
#include "platform/window.h"
#include "support.h"
#include "world/room.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::FakeKeys;

namespace {

struct Rig {
    FakeKeys keys;
    std::unique_ptr<GameData> data;
    std::unique_ptr<Game> game;
    std::unique_ptr<Window> window;
    std::unique_ptr<MenuUi> menu;

    explicit Rig(const std::string& rom_dir) {
        data = evermore::test::game_data(rom_dir);
        if (!data) return;
        GameSetup setup;
        setup.start = "room 49";
        setup.logic_hz = 50;
        setup.replay_budget_ms = 0;
        game = std::make_unique<Game>(
            *data, std::make_unique<FieldStage>(*data->room(kPrologueMap), FieldStage::Start{}), setup);
        WindowOptions o;
        o.visible = false;
        o.client_w = 1280;
        o.client_h = 720;
        window = std::make_unique<Window>(o);
        menu = std::make_unique<MenuUi>(
            *game, *window,
            MenuStart{
                .widescreen = true, .allow_in_background = true, .exe_dir = std::filesystem::temp_directory_path()});
    }

    void tick() const {
        menu->update(keys.query());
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

}  // namespace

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
    r.tap(VK_TAB);  // Grafik
    r.save_composite(out_dir / "ui-graphics.png");
    for (int i = 0; i < 3; ++i) r.tap(VK_DOWN);
    check(r.menu->wide_spec().width > kSnesWidth, "Breitbild an (Vorgabe aus dem Start)");
    r.tap(VK_RETURN);
    check(r.menu->wide_spec().width == 0, "Enter auf Widescreen schaltet es aus");
    r.tap(VK_DOWN);
    r.tap(VK_RIGHT);
    check(r.menu->wide_spec().hud == WideHud::Center, "Rechts auf HUD position: in der Mitte");
    r.tap(VK_DOWN);
    r.tap(VK_RIGHT);
    check(r.menu->wide_spec().ui_scale == 2, "Rechts auf Interface size: 2");
    check(r.game->debug_state().slot == 1, "Pfeile auf einem Reiter der Einstellungen wählen keinen Platz");
    r.tap(VK_TAB);  // Steuerung
    r.tap(VK_RETURN);
    r.save_composite(out_dir / "ui-controls-capture.png");
    r.tap('K');
    check(r.game->menu_key() == 'K', "Menütaste neu belegt: K");
    r.tap(VK_ESCAPE);
    check(!r.game->debug_state().menu && r.menu->overlay() == nullptr, "Esc schließt, die Überlagerung ist weg");
}

EVERMORE_TEST_DATA(menu_ui_saves_tab_keeps_the_slot_keys) {
    Rig r(rom_dir);
    if (!r.data) return check(false, "Europa-ROM geladen");
    r.tap(VK_ESCAPE);
    check(r.game->debug_state().menu, "Esc öffnet das Menü");
    r.tap(VK_DOWN);
    check(r.game->debug_state().slot == 2, "auf dem Reiter Spielstände wählen die Pfeile den Platz");
    r.tap(VK_RIGHT);
    r.tap(VK_DOWN);
    check(r.game->debug_state().slot == 2, "auf dem Reiter Grafik nicht mehr");
}
