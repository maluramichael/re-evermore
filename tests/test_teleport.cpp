// The teleporter of the F10 menu (card EVE-6367, game/teleport.h): jumps with real key messages from the title and
// from a map, the equipment choices, no tab without cheats, no slot file after a jump, and every map loaded once.
#include "os_compat.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/background.h"
#include "core/bytes.h"
#include "core/format.h"
#include "core/log_line.h"
#include "debug/menu_entries.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"
#include "game/menu_ui.h"
#include "game/teleport.h"
#include "game_support.h"
#include "gfx/ppu_render.h"
#include "menu/ring_lists.h"
#include "picture_file.h"
#include "platform/display.h"
#include "platform/win32_util.h"
#include "platform/window.h"
#include "re/file.h"
#include "re/menu_standard.h"
#include "save/sram.h"
#include "scene/field_ring.h"
#include "scene/fight.h"
#include "scene/party.h"
#include "script/memory.h"
#include "support.h"
#include "world/room.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;

namespace {

constexpr int kJungleMap = 38;
constexpr int kFightMap = 79;
constexpr int kEnemyMap = 89;  // the teleport spot has enemies in view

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
    const auto rows = r.menu->internal().settings().rows().size();
    for (std::size_t i = 0; i < rows && r.selected() != "teleport_map"; ++i) r.tap(VK_DOWN);
    if (r.selected() != "teleport_map") return check(false, "the map row is available");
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

constexpr std::uint16_t kEnemy = actors::kNpcFirst, kEnemyRecord = 0xD4D2;

std::size_t actor_word(std::uint16_t address, ActorWord word) {
    return address + static_cast<std::size_t>(word);
}

std::uint16_t actor_record(Bytes memory, std::uint16_t actor) {
    return actor == kEnemy ? kEnemyRecord : peek_u16(memory, actor_word(actor, ActorWord::Stats));
}

combat::FighterStats party_stats(Bytes memory, std::uint16_t actor) {
    return combat::parse_fighter_stats(memory.subspan(actor_record(memory, actor)));
}

class DamageProbe {
public:
    explicit DamageProbe(Bytes rom) : sprites_(rom), tables_(rom) {}
    const combat::CombatRom& tables() const { return tables_; }
    int hit(Bytes before, Blow blow, std::uint16_t charge, DamageCheat cheat = DamageCheat::Off) const;

private:
    SpriteRom sprites_;
    combat::CombatRom tables_;
};

int DamageProbe::hit(Bytes before, Blow blow, std::uint16_t charge, DamageCheat cheat) const {
    // Isolate the same enemy, starting position and random state for each hit.
    std::vector<std::uint8_t> memory(before.begin(), before.end());
    const std::uint16_t target = blow.attacker == kEnemy ? script::kBoyEntity : kEnemy;
    write_u16(memory, actors::kChain, target);
    auto block = memory.begin() + target;
    std::fill_n(block, ActorBlock::kSize, std::uint8_t{0});
    write_u16(memory, actor_word(target, ActorWord::Stats), actor_record(before, target));
    write_u16(memory, actor_word(target, ActorWord::State), 4);
    write_u16(memory, actor_word(target, ActorWord::Hp), 1000);
    std::fill_n(memory.begin() + script::kRng, 8, std::uint8_t{0});
    ActorBlock attacker;
    attacker.set(ActorWord::Stats, actor_record(before, blow.attacker));
    attacker.set(ActorWord::Charge, charge);
    blow.area = {0, 16, 96, 96, 0x40};
    Fight fight(memory, sprites_, &tables_, cheat);
    fight.resolve(blow, attacker);
    if ((peek_u16(memory, actor_word(target, ActorWord::Flags)) & combat::kHitPending) == 0) return -1;
    return peek_u16(memory, actor_word(target, ActorWord::Field76));
}

void check_bazooka_ammo(std::vector<std::uint8_t> memory, const DamageProbe& probe, int defense) {
    constexpr std::array<std::uint8_t, 3> kAmmo = {0, 2, 4};
    for (const std::uint8_t ammo : kAmmo) {
        memory[0x2349] = ammo;
        refresh_party_values(memory, probe.tables(), combat::PartyMember::Boy);
        const auto stats = party_stats(memory, script::kBoyEntity);
        const Blow shot{script::kBoyEntity, {}, 2, stats.attack};
        const int damage = probe.hit(memory, shot, 0);
        check(damage >= 0 && damage < combat::kMaxDamage &&
                  probe.hit(memory, shot, 0, DamageCheat::On) == combat::kMaxDamage,
              evermore::format("ammo {}: attack {} defense {} damage {} before the switch", ammo, stats.attack, defense,
                               damage));
    }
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

    r.tap(VK_F10);
    for (int i = 0; i < 8 && r.menu->current_tab() != 1; ++i) r.tap(VK_TAB);
    for (int i = 0; i < 6 && r.selected() != "cheats"; ++i) r.tap(VK_DOWN);
    if (r.selected() != "cheats") return check(false, "Cheats master switch found");
    r.tap(VK_RETURN);
    check(r.map() == kJungleMap && r.field() && owned(*r.field()) == 0x3FFE,
          "turning off the switches leaves the carried inventory and map intact");
}

EVERMORE_TEST_DATA(game_teleport_weapon_damage_uses_the_equipped_weapon) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    const auto base = new_game_stage(*data);
    if (!base) return check(false, "new game built");
    const Room* room = data->room(kJungleMap);
    if (!room) return check(false, "jungle room loaded");
    const DamageProbe probe(data->rom());
    const auto& tables = probe.tables();
    const auto enemy = tables.monster_stats(kEnemyRecord);
    if (!enemy) return check(false, "enemy stats loaded");

    std::array<int, 13> carried{};
    std::uint16_t starting_attack = 0;
    for (const Kit kit : {Kit::Carried, Kit::NewGame, Kit::Everything}) {
        auto stage = teleport_stage(*data, *base, *room, kit);
        if (!stage) return check(false, "teleport succeeded");
        for (int i = 0; i < 100; ++i) stage->step(0);
        std::vector<std::uint8_t> memory(stage->wram().begin(), stage->wram().end());
        const auto initial = party_stats(memory, script::kBoyEntity);
        if (kit == Kit::Carried) starting_attack = initial.attack;
        check(initial.attack == starting_attack,
              evermore::format("kit {} leaves the starting attack at {}", static_cast<int>(kit), initial.attack));
        for (std::size_t i = 0; i < carried.size(); ++i) {
            const auto weapon = static_cast<std::uint16_t>(2 * (i + 1));
            // Select the same weapon even in the kits where the ring would not yet offer it.
            write_u16(memory, menu::kEquippedWeapon, weapon);
            refresh_party_values(memory, tables, combat::PartyMember::Boy);
            const auto stats = party_stats(memory, script::kBoyEntity);
            const Blow blow{script::kBoyEntity, {}, 8, 0};
            const int damage = probe.hit(memory, blow, 0xC00);
            if (kit == Kit::Carried) carried[i] = damage;
            check(damage >= 0 && damage == carried[i],
                  evermore::format("kit {} weapon {:02X}: attack {} defense {} damage {}", static_cast<int>(kit),
                                   weapon, stats.attack, enemy->defense, damage));
            check(probe.hit(memory, blow, 0xC00, DamageCheat::On) == combat::kMaxDamage,
                  "the boy's hit with 999 damage enabled");
        }
        const Blow dog{script::kDogEntity, {}, 0x0A, 0};
        const Blow monster{kEnemy, {}, 0, 0};
        check(
            probe.hit(memory, dog, 0x800) >= 0 && probe.hit(memory, dog, 0x800, DamageCheat::On) == combat::kMaxDamage,
            "the dog also gets 999 damage");
        check_bazooka_ammo(memory, probe, enemy->defense);
        const int incoming = probe.hit(memory, monster, 0x800);
        check(incoming >= 0 && probe.hit(memory, monster, 0x800, DamageCheat::On) == incoming,
              "enemy damage is unchanged");
        write_u16(memory, script::kDogLevel, 99);
        refresh_party_values(memory, tables, combat::PartyMember::Dog);
        const auto trained = party_stats(memory, script::kDogEntity);
        const int natural_cap = probe.hit(memory, dog, 0xC00);
        check(natural_cap == combat::kMaxDamage,
              evermore::format("fully charged level 99 dog with the switch off: attack {} defense {} damage {}",
                               trained.attack, enemy->defense, natural_cap));
    }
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
    check(up().empty(), "removing the last key leaves the button unbound");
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
    std::string written, after;
    check(re::read_file(file.u8string(), &written), "slot file written");
    const int saves = r.data->saves();
    check(r.game->teleport(kJungleMap, Kit::Everything), "jumped with cheat equipment");
    r.run(100);
    check(r.data->saves() == saves, "the jump did not save to the game card");
    r.tap(VK_F5);
    check(re::read_file(file.u8string(), &after) && written == after, "the slot file of before the jump is kept");
    check(r.game->message() == "SLOT 1 CANNOT SAVE THIS RUN", r.game->message());
    r.tap(VK_F9);
    check(r.map() != kJungleMap, "F9 returns to the previous successful save");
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

namespace {

std::vector<std::uint8_t> cheat_memory(const Rig& r) {
    const auto wram = r.field()->wram();
    return {wram.begin(), wram.end()};
}

bool use_cheat(const Rig& r, std::string_view id) {
    const auto rows = r.menu->internal().settings().rows().size();
    for (std::size_t i = 0; i < rows && r.selected() != id; ++i) r.tap(VK_DOWN);
    if (r.selected() != id) return false;
    r.tap(VK_RETURN);
    return r.open() && r.game->message_visible();
}

void check_small_cheats(const Rig& r) {
    constexpr std::size_t kCallBeads = menu::kItemCounts + 7, kJaguarFlags = 0x2262;
    auto expected = cheat_memory(r);
    const auto expect = [&](std::string_view id) {
        check(use_cheat(r, id) && cheat_memory(r) == expected, std::string(id) + " changed only its own values");
    };
    expected[kCallBeads] = 99;
    expect("give_beads");
    for (unsigned i = 0; i < 4; ++i) write_u24(expected, script::kMoney + i * 3, 99999);
    expect("give_money");
    expected[kJaguarFlags] |= 0x02;
    expect("give_jaguar_ring");
}

void check_act_cheats(const Rig& r) {
    constexpr std::array<std::uint16_t, 4> kWeapons = {0x12, 0x14, 0x16, 0x10};
    constexpr std::array<std::uint16_t, 4> kOwned = {0x111, 0x333, 0x1777, 0x1FFF};
    constexpr std::array<std::uint16_t, 4> kArmor = {6, 12, 18, 24};
    constexpr std::array<std::uint16_t, 4> kCollar = {0x4A, 0x4C, 0x50, 0x50};
    const auto& tables = r.data->ring_tables();
    for (std::size_t i = 0; i < kWeapons.size(); ++i) {
        const std::string act = std::to_string(i + 1);
        check(use_cheat(r, "gear_act" + act), "Act " + act + " action available");
        const auto inv = menu::read_ring_inventory(tables, r.field()->wram());
        const auto armor = kArmor[i];
        const std::array<std::uint16_t, 4> pieces = {armor, script::u16(armor + 0x18), script::u16(armor + 0x30),
                                                     kCollar[i]};
        check(inv.equipped_weapon == kWeapons[i] && inv.weapons == kOwned[i], "Act " + act + " weapons");
        for (std::size_t slot = 0; slot < pieces.size(); ++slot) {
            const auto param = pieces[slot];
            check(inv.worn[slot] == tables.gear_record(param) && inv.gear[param / 2u - 1u] == 1,
                  "Act " + act + " armor slot " + std::to_string(slot));
        }
    }
}

void check_level_cheat(const Rig& r) {
    auto expected = cheat_memory(r);
    const combat::CombatRom tables(r.data->rom());
    constexpr std::array<std::uint16_t, 2> kLevel = {script::kBoyLevel, script::kDogLevel};
    constexpr std::array<std::uint16_t, 2> kFigures = {script::kBoyEntity, script::kDogEntity};
    constexpr std::array<std::uint16_t, 2> kExperience = {script::kBoyExperience, script::kDogExperience};
    for (std::size_t i = 0; i < kFigures.size(); ++i) {
        const auto who = i == 0 ? combat::PartyMember::Boy : combat::PartyMember::Dog;
        for (int step = 0; step < 10; ++step) {
            write_u32(expected, kExperience[i], peek_u24(expected, kFigures[i] + 0x94));
            level_up(expected, tables, who, LevelNotice::Quiet);
        }
    }
    check(use_cheat(r, "raise_levels") && cheat_memory(r) == expected, "ten normal levels, XP and full HP");
    for (int i = 0; i < 10; ++i) r.tap(VK_RETURN);
    const auto wram = r.field()->wram();
    for (const auto at : kLevel) check(peek_u16(wram, at) == 99, "levels stop at 99");
}

void check_cheat_saves(const Rig& r, const Snapshot& before) {
    const auto expected = cheat_memory(r);
    SaveSlot slot;
    capture_slot(slot, expected, {});
    Sram card;
    card.put_slot(0, slot);
    const FieldStage& stage = *r.field();
    Flow loaded(*r.data,
                std::make_unique<IntroStage>(*r.data, stage.frame(), stage.song(), stage.ppu(), nullptr, card.slot(0)));
    loaded.skip_film();
    if (loaded.scene().kind() != SceneKind::Field) return check(false, "cheat save loads to the field");
    const auto restored = static_cast<const FieldStage&>(loaded.scene()).wram();
    const Bytes wram = expected;
    for (const auto at : {script::kBoyExperience, script::kDogExperience})
        check(peek_u32(wram, at) == peek_u32(restored, at), "experience after loading SRAM");
    for (const auto at : {script::kBoyLevel, script::kDogLevel})
        check(peek_u16(wram, at) == peek_u16(restored, at), "level after loading SRAM");
    for (const auto figure : {script::kBoyEntity, script::kDogEntity})
        check(peek_u24(wram, figure + 0x94) == peek_u24(restored, figure + 0x94), "next level after loading SRAM");
    const auto& tables = r.data->ring_tables();
    const auto inv = menu::read_ring_inventory(tables, restored);
    const auto wanted = menu::read_ring_inventory(tables, wram);
    check(inv.weapons == wanted.weapons && inv.equipped_weapon == wanted.equipped_weapon && inv.worn == wanted.worn,
          "weapons and worn armor after loading SRAM");
    check(inv.items == wanted.items && inv.formulas == wanted.formulas && inv.ingredients == wanted.ingredients &&
              inv.ammo == wanted.ammo && inv.gear == wanted.gear,
          "inventory after loading SRAM");
    check(restored[0x2262] == wram[0x2262], "Jaguar Ring after loading SRAM");
    for (unsigned i = 0; i < 4; ++i)
        check(peek_u24(wram, script::kMoney + 3 * i) == peek_u24(restored, script::kMoney + 3 * i),
              "currency after loading SRAM");

    r.tap(VK_F10);
    r.tap(VK_F5);
    r.game->load(before);
    r.tap(VK_F9);
    check(cheat_memory(r) == expected, "F10 save restores the full cheat state");
}

// Y opens the ring, Down turns to the formulas, B takes the one there is, B again casts it at the chosen target.
void cast_the_only_formula(const Rig& r, const std::filesystem::path& out) {
    const auto tap_pad = [&r](int vk, int frames) {
        r.press(vk);
        r.run(3);
        r.release(vk);
        r.run(frames);
    };
    r.run(5);
    r.press('A');
    r.run(10);
    r.release('A');
    r.run(30);
    if (!r.field()->script_map()->in_ring()) return check(false, "ring is open");
    for (int i = 0; i < 5 && r.field()->script_map()->ring()->menu().kind() != menu::RingKind::Alchemy; ++i)
        tap_pad(VK_DOWN, 40);
    save_png(r.game->picture(), (out / "ui-alchemy-ring-flash.png").wstring());
    const auto cost = r.data->ring_tables().formula_cost(0x1E);
    const auto stock = [&r, &cost] { return int{r.field()->wram()[menu::kIngredients + cost.ingredient[1]]}; };
    tap_pad('S', 5);
    const std::uint16_t target = r.field()->script_map()->pointed_at();
    const auto hp = [&r, target] { return target ? int{peek_u16(r.field()->wram(), target + 0x2A)} : 0; };
    const int health = hp(), before = stock();
    tap_pad('S', 20);
    save_png(r.game->picture(), (out / "ui-alchemy-cast.png").wstring());
    r.run(400);
    check(target != 0 && stock() < before, evermore::format("ingredients {} to {}", before, stock()));
    check(hp() < health, evermore::format("target {} to {} HP", health, hp()));
}

bool to_alchemy(const Rig& r) {
    for (int i = 0; i < 10; ++i) {
        const re::menu::Menu& m = r.menu->internal().settings();
        if (r.menu->current_tab() != 0 && std::string_view(m.rows().front()->tab) == debug::kTabAlchemy) return true;
        r.tap(VK_TAB);
    }
    return false;
}

std::vector<int> ring_places(const Rig& r) {
    const auto wram = r.field()->wram();
    return {wram.begin() + menu::kFormulaSlots, wram.begin() + menu::kFormulaSlots + menu::kFormulaSlotCount};
}

// Down to the row, then the key: the value of a place goes on or back.
void change_place(const Rig& r, std::size_t place, int key) {
    const std::string_view id = debug::kRingPlaceRows[place];
    for (int i = 0; i < 9 && r.selected() != id; ++i) r.tap(VK_DOWN);
    r.tap(key);
}

void check_cheats_locked(const Rig& r) {
    r.tap(VK_F10);
    check(r.to_teleporter(), "Cheats tab is visible");
    const auto& menu = r.menu->internal().settings();
    for (const auto* row : menu.rows()) {
        const std::string_view id = row->id;
        if (row->kind == re::menu::Kind::Action && id != "teleport_go")
            check(!menu.enabled(*row), std::string(id) + " is disabled outside normal play");
    }
    r.tap(VK_F10);
}

int run_distance(const Rig& r, const Snapshot& start) {
    r.game->load(start);
    const auto x = [&r] { return peek_u16(r.field()->wram(), actor_word(script::kBoyEntity, ActorWord::X)); };
    const int before = x();
    r.run(1);
    r.press(VK_RIGHT);
    r.press('D');  // A runs with the Jaguar Ring.
    r.run(15);
    r.release('D');
    r.release(VK_RIGHT);
    return x() - before;
}

void check_game_over_cheats(const Rig& r) {
    check(r.game->teleport(kFightMap, Kit::NewGame), "jump to the fight");
    r.run(300);
    if (!r.field() || !r.field()->script_map()->game_over()) return check(false, "game over reached");
    check_cheats_locked(r);
    check(r.field()->script_map()->game_over() != nullptr, "F10 leaves game over in progress");
}

}  // namespace

EVERMORE_TEST_DATA(menu_ui_party_cheats_apply_without_leaving_the_map) {
    const Rig r(rom_dir, Cheats::On, From::Title);
    if (!r.data) return check(false, "Europe ROM loaded");
    check_cheats_locked(r);
    check(r.game->teleport(kJungleMap, Kit::NewGame), "jump to field");
    check(!r.game->can_use_party_cheat(), "transition blocks immediate actions");
    r.run(100);
    if (!r.game->can_use_party_cheat()) return check(false, "normal field enables immediate actions");

    const auto before = r.game->snapshot();
    const int frame = r.field()->frame();
    r.tap(VK_F10);
    if (!r.to_teleporter()) return check(false, "Cheats tab available");
    check_small_cheats(r);
    check_act_cheats(r);
    check_level_cheat(r);
    auto expected = cheat_memory(r);
    give_everything(r.data->ring_tables(), expected);
    check(use_cheat(r, "give_everything") && cheat_memory(r) == expected, "Everything matches the teleport kit");
    check(r.game->message() == "Everything granted", "menu action confirms the change");
    const auto places = ring_places(r);
    check(places[0] == 0x1E && std::count(places.begin(), places.end(), 0x0C) == 1, "Flash first, Cure in the ring");
    for (const int held : places)
        check(std::count(places.begin(), places.end(), held) == 1, "no formula twice after Everything");
    check(r.map() == kJungleMap && r.field()->frame() == frame, "same map and frame after every action");
    r.save_picture(out_dir(rom_dir) / "ui-party-cheats.png");
    check_cheat_saves(r, before);
    const auto with_jaguar = r.game->snapshot();
    const int walk = run_distance(r, before);
    const int run = run_distance(r, with_jaguar);
    check(walk > 0 && run > walk, evermore::format("A runs on the same map: walk {}, run {} pixels", walk, run));
    r.game->load(with_jaguar);

    r.run(2);
    r.press('A');  // Y opens the ring.
    r.run(10);
    r.release('A');
    if (!r.field()->script_map()->in_ring()) return check(false, "ring is open");
    check_cheats_locked(r);
    check(r.field()->script_map()->in_ring(), "opening and closing F10 leaves the ring open");
    check_game_over_cheats(r);
}

EVERMORE_TEST_DATA(menu_ui_party_cheats_choose_the_alchemy_ring) {
    const Rig r(rom_dir, Cheats::On, From::Title);
    if (!r.data) return check(false, "Europe ROM loaded");
    check(r.game->teleport(kJungleMap, Kit::NewGame), "jump to field");
    r.run(100);
    if (!r.game->can_use_party_cheat()) return check(false, "normal field");
    const auto before = r.game->snapshot();
    r.tap(VK_F10);
    if (!to_alchemy(r)) return check(false, "Alchemy tab available");
    const auto& m = r.menu->internal().settings();
    check(m.rows().size() == 9 && m.value("ring_place_0") == 0, "nine places, empty in a new game");

    // Flash is formula 15, so choice 16: one step back from empty, then back to it.
    for (int i = 0; i < 20; ++i) change_place(r, 0, VK_LEFT);
    check(m.value("ring_place_0") == 16 && ring_places(r)[0] == 0x1E, "Flash in the first place");
    const auto wram = r.field()->wram();
    const menu::RamFlag known = r.data->ring_tables().formula_known(0x1E);
    check((peek_u16(wram, known.address) & known.mask) != 0, "Flash is known");
    const menu::FormulaCost cost = r.data->ring_tables().formula_cost(0x1E);
    for (const std::uint8_t ingredient : cost.ingredient)
        check(wram[menu::kIngredients + ingredient] == 99, "99 of each ingredient");

    // The second place goes past Flash, in both directions.
    for (int i = 0; i < 16; ++i) change_place(r, 1, VK_RIGHT);
    check(m.value("ring_place_1") == 17, "Flash is passed over on the way up");
    change_place(r, 1, VK_LEFT);
    check(m.value("ring_place_1") == 15, "and on the way down");
    for (int i = 0; i < 40; ++i) change_place(r, 2, VK_RIGHT);
    const auto places = ring_places(r);
    for (const int held : places)
        check(held == 0xFF || std::count(places.begin(), places.end(), held) == 1, "no formula twice");
    r.save_picture(out_dir(rom_dir) / "ui-alchemy-ring.png");

    check(menu::read_ring_inventory(r.data->ring_tables(), r.field()->wram()).formulas[0] == 0x1E, "ring reads it");
    check_cheat_saves(r, before);
    check(ring_places(r) == places, "the same nine places");

    // Only Flash in the ring, then opened and cast with the pad.
    r.game->set_god_mode(true);
    check(r.game->teleport(kEnemyMap, Kit::NewGame), "jump to enemies");
    r.run(100);
    r.tap(VK_F10);
    if (!to_alchemy(r)) return check(false, "Alchemy tab again");
    for (int i = 0; i < 20; ++i) change_place(r, 0, VK_LEFT);
    r.tap(VK_F10);
    cast_the_only_formula(r, out_dir(rom_dir));
}
