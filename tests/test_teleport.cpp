// The teleporter of the F10 menu (card EVE-6367, game/teleport.h): jumps with real key messages from the title and
// from a map, the equipment choices, no tab without cheats, no slot file after a jump, and every map loaded once.
#include "os_compat.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/background.h"
#include "core/bytes.h"
#include "core/format.h"
#include "core/log_line.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/menu_stages.h"
#include "game/menu_ui.h"
#include "game/teleport.h"
#include "game_support.h"
#include "gfx/ppu_render.h"
#include "picture_file.h"
#include "platform/display.h"
#include "platform/win32_util.h"
#include "platform/window.h"
#include "re/file.h"
#include "re/menu_standard.h"
#include "support.h"
#include "world/room.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;

namespace {

constexpr int kJungleMap = 38;

enum class Cheats : std::uint8_t { Off, On };
enum class From : std::uint8_t { Title, Map };

constexpr bool kDown = true, kUp = false, kFractional = false, kUnfiltered = false;

// A game in a hidden window that gets its keys as window messages, F10 as a system key as from the keyboard.
struct Rig {
    std::unique_ptr<GameData> data;
    std::unique_ptr<Game> game;
    std::unique_ptr<Window> window;
    std::unique_ptr<MenuUi> menu;
    debug::KeyDown keys;

    Rig(const std::string& rom_dir, Cheats cheats, From from, const std::filesystem::path& slots = {}) {
        data = evermore::test::game_data(rom_dir);
        if (!data) return;
        GameSetup setup;
        setup.start = from == From::Map ? "room 49" : "boot";
        setup.logic_hz = 50;
        setup.replay_budget_ms = 0;
        setup.devstate_dir = slots;
        std::unique_ptr<Scene> first;
        if (from == From::Map)
            first = std::make_unique<FieldStage>(*data->room(kPrologueMap), FieldStage::Start{});
        else
            first = std::make_unique<BootStage>(*data);
        game = std::make_unique<Game>(*data, std::move(first), setup);
        WindowOptions o;
        o.visible = false;
        o.client_w = 1280;
        o.client_h = 720;
        window = std::make_unique<Window>(o);
        keys = [this](int vk) { return window->key_down(vk); };
        MenuStart start;
        start.allow_in_background = true;
        start.developer = cheats == Cheats::On;
        start.exe_dir = std::filesystem::temp_directory_path();
        menu = std::make_unique<MenuUi>(*game, *window, start);
        window->present(game->picture());
    }

    void tick(int due = 0) const {
        window->pump();
        menu->update(keys);
        game->update(menu->filter(keys), due);
    }
    void run(int frames) const {
        for (int i = 0; i < frames; ++i) tick(1);
    }
    void press(int vk) const {
        window->post_key(vk, kDown);
        tick();
    }
    void release(int vk) const {
        window->post_key(vk, kUp);
        tick();
    }
    void tap(int vk) const {
        press(vk);
        release(vk);
    }
    bool open() const { return game->debug_state().menu; }
    std::string selected() const {
        const re::menu::Menu& m = menu->internal().settings();
        return m.rows()[static_cast<std::size_t>(m.row())]->id;
    }
    std::vector<std::string> tabs() const { return menu->internal().settings().tabs(); }
    // Tab until the tab Cheats is chosen.
    bool to_teleporter() const {
        for (int i = 0; i < 8; ++i) {
            const re::menu::Menu& m = menu->internal().settings();
            if (menu->current_tab() != 0 && std::string_view(m.rows().front()->tab) == re::menu::kTabCheats)
                return true;
            tap(VK_TAB);
        }
        return false;
    }
    int map() const { return game->flow().scene().info().map; }
    const FieldStage* field() const {
        const Scene& s = game->flow().scene();
        return s.kind() == SceneKind::Field ? static_cast<const FieldStage*>(&s) : nullptr;
    }
    void save_picture(const std::filesystem::path& file) const {
        const Image pic = game->picture();
        const Image* ov = menu->overlay();
        if (!ov) return;
        const float scale = display_scale(ov->width, ov->height, pic.width, pic.height, kFractional, kUnfiltered);
        const Rect at = display_rect(ov->width, ov->height, pic.width, pic.height, scale);
        save_png(compose(pic, ov->width, ov->height, at, BorderMode::Blur, ov), file.wstring());
    }
};

// Opens with F10, types the map, picks the equipment (0 to 2) and presses Enter on Teleport. Enter stays down.
void jump(Rig& r, int map, int kit, const std::filesystem::path& picture = {}) {
    r.tap(VK_F10);
    check(r.open(), "F10 opens the menu");
    check(r.to_teleporter(), "there is a tab Cheats");
    // The menu reopens on the row it was closed on.
    for (int i = 0; i < 3 && r.selected() != "teleport_map"; ++i) r.tap(VK_DOWN);
    for (const char c : std::to_string(map)) r.tap(c);
    r.tap(VK_RETURN);  // takes the number over
    r.tap(VK_DOWN);
    for (int i = 0; i < 3 && r.menu->internal().settings().value("teleport_kit") != kit; ++i) r.tap(VK_RIGHT);
    check(r.menu->internal().settings().value("teleport_map") == map, "the typed map");
    if (!picture.empty()) r.save_picture(picture);
    r.tap(VK_DOWN);
    r.press(VK_RETURN);
}

std::filesystem::path out_dir(const std::string& rom_dir) {
    const auto dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "menu";
    std::filesystem::create_directories(dir);
    return dir;
}

int owned(const FieldStage& field) {
    return peek_u16(field.wram(), 0x22DA);  // weapons owned
}

}  // namespace

EVERMORE_TEST_DATA(menu_ui_teleporter_needs_cheats) {
    const Rig r(rom_dir, Cheats::Off, From::Map);
    if (!r.data) return check(false, "Europe ROM loaded");
    r.tap(VK_F10);
    check(r.open(), "F10 opens the menu");
    for (const std::string& t : r.tabs())
        check(t != re::menu::kTabCheats && t != "developer", "no cheat tab without cheats");
}

EVERMORE_TEST_DATA(menu_ui_teleporter_jumps_from_the_title) {
    Rig r(rom_dir, Cheats::On, From::Title);
    if (!r.data) return check(false, "Europe ROM loaded");
    r.run(30);
    jump(r, kJungleMap, 0, out_dir(rom_dir) / "ui-teleporter.png");
    check(!r.open(), "the jump closes the menu");
    r.run(120);  // Enter is still down; the screen goes off, then the map is there
    check(r.field() != nullptr && r.map() == kJungleMap, evermore::format("on map {}, now {}", kJungleMap, r.map()));
    check(!r.open() && r.map() == kJungleMap, "the held key does nothing");
    r.release(VK_RETURN);
    r.run(200);
    const FieldStage* f = r.field();
    if (!f) return check(false, "still on the map");
    check(f->report().halt.empty(), "map runs: " + f->report().halt);
    save_png(r.game->picture(), (out_dir(rom_dir) / "teleported.png").wstring());
}

EVERMORE_TEST_DATA(menu_ui_teleporter_jumps_from_a_map_with_each_equipment) {
    Rig r(rom_dir, Cheats::On, From::Map);
    if (!r.data) return check(false, "Europe ROM loaded");
    r.run(10);
    // From the map view of room 49 there is nothing to carry: a new game.
    jump(r, kJungleMap, 1);
    r.release(VK_RETURN);
    r.run(100);
    if (!r.field() || !r.field()->script_map()) return check(false, "playing on the map");
    const int new_game_owned = owned(*r.field());
    jump(r, 92, 2);  // Everything
    r.release(VK_RETURN);
    r.run(100);
    check(r.map() == 92, evermore::format("on map 92, now {}", r.map()));
    if (!r.field()) return check(false, "playing on map 92");
    // $22DA/$22DB: one bit per weapon owned. A new game gets the first only, Everything all thirteen.
    check(new_game_owned == 0x0002 && owned(*r.field()) == 0x3FFE,
          evermore::format("weapons of a new game {:04X}, of Everything {:04X}", new_game_owned, owned(*r.field())));
    jump(r, kJungleMap, 0);  // As carried
    r.release(VK_RETURN);
    r.run(100);
    check(r.map() == kJungleMap && r.field() && owned(*r.field()) == 0x3FFE, "as carried: the weapons come along");
}

// Arrows and Enter drive the menu, but a row that waits for a key must take them too. The game gets the new keys
// when the menu closes.
EVERMORE_TEST_DATA(menu_ui_pad_keys_apply_when_the_menu_closes) {
    const Rig r(rom_dir, Cheats::Off, From::Map);
    if (!r.data) return check(false, "Europe ROM loaded");
    const auto up = [&r] { return r.game->keys().keys(Pad::Up); };
    r.tap(VK_F10);
    while (r.menu->current_tab() != 4) r.tap(VK_TAB);
    r.tap(VK_RETURN);
    r.tap('J');
    check(up() == std::vector<int>({VK_UP}), "not before the menu closes");
    r.tap(VK_RETURN);
    r.tap(VK_UP);
    r.tap(VK_F10);
    r.tick();
    check(up() == std::vector<int>({'J'}), "J added, the arrow removed");
    r.tap(VK_F10);
    r.tap(VK_RETURN);
    r.tap('J');
    r.tap(VK_F10);
    r.tick();
    check(up() == std::vector<int>({VK_UP}), "a button is never left without a key: the default comes back");
    r.tap(VK_F10);
    r.tap(VK_RETURN);
    r.tap(VK_ESCAPE);
    check(r.open(), "Esc cancels the waiting row and leaves the menu open");
}

EVERMORE_TEST_DATA(menu_ui_stays_shut_in_background_mode) {
    Rig r(rom_dir, Cheats::On, From::Map);
    if (!r.data) return check(false, "Europe ROM loaded");
    const bool was = background_mode();
    set_background_mode(true);
    MenuStart start;
    start.developer = true;
    start.exe_dir = std::filesystem::temp_directory_path();
    r.menu = std::make_unique<MenuUi>(*r.game, *r.window, start);
    r.tap(VK_F10);
    check(!r.open() && r.menu->overlay() == nullptr, "no menu and no pause without the test variable");
    set_background_mode(was);
}

// Map 79 is a fight that a new game's boy loses; the jump out of the game over brings him back.
EVERMORE_TEST_DATA(game_teleport_out_of_a_game_over) {
    const Rig r(rom_dir, Cheats::On, From::Title);
    if (!r.data) return check(false, "Europe ROM loaded");
    check(r.game->teleport(79, Kit::NewGame), "jumped to the fight");
    r.run(300);
    if (!r.field() || !r.field()->script_map()) return check(false, "playing on map 79");
    check(r.field()->script_map()->game_over() != nullptr, "the boy is down");
    check(r.game->teleport(kJungleMap, Kit::Carried), "jumped away");
    r.run(300);
    if (!r.field() || !r.field()->script_map()) return check(false, "playing on the jungle map");
    check(r.map() == kJungleMap && r.field()->script_map()->game_over() == nullptr &&
              peek_u16(r.field()->wram(), 0x4E89 + 0x2A) > 0,
          "alive on map 38");
}

EVERMORE_TEST_DATA(menu_ui_teleporter_closing_key_held_does_nothing) {
    const Rig r(rom_dir, Cheats::On, From::Map);
    if (!r.data) return check(false, "Europe ROM loaded");
    for (const int vk : {VK_F10, VK_ESCAPE}) {
        r.tap(VK_F10);
        r.press(vk);
        check(!r.open(), "closed");
        r.run(30);
        check(!r.open(), "the held key does not open it again");
        r.release(vk);
    }
}

EVERMORE_TEST_DATA(game_teleport_keeps_the_slot_files) {
    const auto dir = std::filesystem::temp_directory_path() / "evermore-teleport-slots";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const Rig r(rom_dir, Cheats::On, From::Title, dir);
    if (!r.data) return check(false, "Europe ROM loaded");
    r.run(30);
    r.tap(VK_F5);
    const auto file = devstate_file(dir, 1);
    const auto written = re::file_size(file.u8string());
    check(r.game->teleport(kJungleMap, Kit::Carried), "jumped");
    r.run(100);
    r.tap(VK_F5);
    check(written > 0 && re::file_size(file.u8string()) == written, "the slot file of before the jump is kept");
    check(r.game->message() == "SAVED SLOT 1 (NO FILE)", r.game->message());
    r.tap(VK_F9);
    check(r.map() == kJungleMap, "the slot in memory is the jumped run");
    std::filesystem::remove_all(dir);
}

namespace {

// Part of the picture that is not black, in percent.
int lit(const PpuState& ppu) {
    const Image img = render(ppu);
    int n = 0;
    for (const std::uint32_t c : img.pixels) n += (c & 0xFFFFFF) != 0;
    return n * 100 / (img.width * img.height);
}

// Plays a map for a while without keys and saves its brightest picture; the most that was ever lit (scenes end in
// black), in percent. A script command the engine lacks is logged: normal play stops there too.
int look_at(FieldStage& stage, int map, const std::filesystem::path& pictures) {
    constexpr int kFrames = 2400;  // long enough for a start script with its texts
    stage.set_god_mode(true);      // some maps are fights that a new game's boy loses within seconds
    int shown = 0;
    for (int i = 1; i <= kFrames && stage.exit() == SceneExit::None; ++i) {
        stage.step(0);
        if (i % 200 != 0) continue;
        const int now = lit(stage.ppu());
        if (now >= shown) save_png(render(stage.ppu()), (pictures / evermore::format("map-{}.png", map)).wstring());
        shown = std::max(shown, now);
    }
    const SceneReport report = stage.report();
    std::string halt = report.halt;
    for (const std::string& gap : report.gaps) halt += " | " + gap;
    log_line(evermore::format("map {}: on {}, lit {} percent; {}", map, stage.info().map, shown, halt));
    return shown;
}

}  // namespace

// Every map once, unseen: loaded by the teleporter and played. A picture that stays black means there is nothing to
// test. The pictures go to menu/maps/ of the output folder, to look through them.
EVERMORE_TEST_DATA(game_teleport_loads_every_map) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    const auto base = new_game_stage(*data);
    if (!base) return check(false, "new game built");
    std::string bad;
    const auto pictures = out_dir(rom_dir) / "maps";
    std::filesystem::create_directories(pictures);
    for (int map = 0; map < kRoomCount; ++map) {
        const Room* room = data->room(map);
        if (room && look_at(*teleport_stage(*data, *base, *room, Kit::NewGame), map, pictures) >= 2) continue;
        log_line(evermore::format("map {}: {}", map, room ? "black" : "not readable"));
        bad += " " + std::to_string(map);
    }
    check(bad.empty(), "maps that do not load:" + bad);
}
