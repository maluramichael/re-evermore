// A jump with the teleporter gives the party what belongs to the act of the map (game/map_act.h): form of the dog and
// currency, with each equipment choice, and a save, a fight reward and a normal map change afterwards.
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "core/format.h"
#include "game/flow.h"
#include "game/intro_stage.h"
#include "game/map_act.h"
#include "game/teleport.h"
#include "game_support.h"
#include "save/sram.h"
#include "scene/fight.h"
#include "scene/party.h"
#include "script/memory.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;

namespace {

constexpr std::size_t kDogFormNew = 0x2443;
constexpr int kDogRow = 7;
constexpr int kSettle = 60;  // frames until the start script and the first character passes have run

// One map per act whose start script writes neither the dog nor the currency (act 4: not the currency), so the values
// can only come from the jump.
struct Act {
    int map;
    int dog, currency;
};
constexpr std::array<Act, 4> kActs = {{{101, 2, 0}, {12, 6, 3}, {14, 8, 6}, {71, 12, 9}}};

int dog(const FieldStage& s) {
    return peek_u16(s.wram(), script::kDogForm);
}
int currency(const FieldStage& s) {
    return s.wram()[script::kCurrency];
}
int purse(Bytes wram, int offset) {
    return static_cast<int>(peek_u24(wram, script::kMoney + static_cast<std::size_t>(offset)));
}

std::unique_ptr<FieldStage> jump(const GameData& data, const FieldStage& from, int map, Kit kit = Kit::Carried) {
    const Room* room = data.room(map);
    auto stage = room ? teleport_stage(data, from, *room, kit) : nullptr;
    if (!stage) return nullptr;
    stage->set_god_mode(true);
    for (int i = 0; i < kSettle; ++i) stage->step(0);
    return stage;
}

std::vector<std::uint16_t> dog_colors(const FieldStage& s) {
    const auto* first = s.ppu().cgram.data() + ObjPaletteSnes::row_first_color(kDogRow);
    return {first, first + 15};
}

// Picture, attack and colors of the dog: the words of its form in the ROM (table $8F9433, as equip_dog copies them).
// Dark maps give him other colors on purpose ($23CF).
bool has_form(const FieldStage& s, Bytes rom, int form) {
    constexpr std::size_t kTable = 0x0F9433, kBank = 0x0F0000;
    const std::size_t record = kBank + read_u16(rom, kTable + static_cast<std::size_t>(form));
    struct Field {
        std::size_t at, offset;
    };
    constexpr std::array<Field, 4> kFields = {{{0x0A83, 0x08}, {0x0AA2, 0x0A}, {0x0AA4, 0x0C}, {0x144F, 0x26}}};
    const bool recolored = peek_u16(s.wram(), 0x23CF) != 0;
    if (!recolored && peek_u16(s.wram(), 0x0A79) != read_u16(rom, record + 0x06)) return false;
    return std::all_of(kFields.begin(), kFields.end(),
                       [&](const Field& f) { return peek_u16(s.wram(), f.at) == read_u16(rom, record + f.offset); });
}

void check_reward(const FieldStage& stage, const GameData& data, const Act& act) {
    constexpr std::uint16_t kEnemyRecord = 0xD4D2;
    std::vector<std::uint8_t> memory(stage.wram().begin(), stage.wram().end());
    const auto before = memory;
    const SpriteRom sprites(data.rom());
    const combat::CombatRom tables(data.rom());
    const auto monster = tables.monster_stats(kEnemyRecord);
    if (!monster || monster->money == 0) return check(false, "an enemy with money");
    ActorBlock block;
    block.set(ActorWord::Stats, kEnemyRecord);
    Fight(memory, sprites, &tables).die(actors::kNpcFirst, block);
    for (const Act& other : kActs)
        check(purse(memory, other.currency) - purse(before, other.currency) ==
                  (other.currency == act.currency ? static_cast<int>(monster->money) : 0),
              format("map {}: a fight reward, purse {}", act.map, other.currency));
}

void check_save(const FieldStage& stage, const GameData& data, const Act& act) {
    SaveSlot slot;
    capture_slot(slot, stage.wram(), {});
    Flow loaded(data, std::make_unique<IntroStage>(data, stage.frame(), stage.song(), stage.ppu(), nullptr, slot));
    loaded.skip_film();
    if (loaded.scene().kind() != SceneKind::Field)
        return check(false, format("map {}: the save loads to the field", act.map));
    for (int i = 0; i < kSettle; ++i) loaded.step(0);
    const auto& field = static_cast<const FieldStage&>(loaded.scene());
    check(field.info().map == act.map && dog(field) == act.dog && currency(field) == act.currency &&
              has_form(field, data.rom(), act.dog),
          format("map {}: loaded with dog {} and currency {}", act.map, dog(field), currency(field)));
}

}  // namespace

EVERMORE_TEST_DATA(game_teleport_gives_dog_and_currency_of_the_act) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    const auto base = new_game_stage(*data);
    if (!base) return check(false, "new game built");
    for (const Act& from : kActs) {
        const auto source = jump(*data, *base, from.map);
        if (!source) return check(false, "source map started");
        for (const Act& to : kActs)
            for (const Kit kit : {Kit::Carried, Kit::NewGame, Kit::Everything}) {
                const auto stage = jump(*data, kit == Kit::NewGame ? *base : *source, to.map, kit);
                if (!stage) return check(false, "jump started");
                check(stage->info().map == to.map && dog(*stage) == to.dog && currency(*stage) == to.currency &&
                          peek_u16(stage->wram(), kDogFormNew) == 0 && has_form(*stage, data->rom(), to.dog),
                      format("map {} to {}, kit {}: dog {}, currency {}", from.map, to.map, static_cast<int>(kit),
                             dog(*stage), currency(*stage)));
            }
    }
    std::vector<std::vector<std::uint16_t>> colors;
    for (const Act& act : kActs) {
        const auto from_last = jump(*data, *jump(*data, *base, kActs.back().map), act.map);
        const auto from_first = jump(*data, *jump(*data, *base, kActs.front().map), act.map);
        check(dog_colors(*from_last) == dog_colors(*from_first), format("map {}: same dog colors", act.map));
        check(std::find(colors.begin(), colors.end(), dog_colors(*from_last)) == colors.end(),
              format("map {}: dog colors of its own act", act.map));
        colors.push_back(dog_colors(*from_last));
        check_reward(*from_last, *data, act);
        check_save(*from_last, *data, act);
    }
}

// The dog and the currency on a map do not depend on where the jump started, and they agree with what the start script
// of the map writes itself. On map 70 the lab of the prologue has the dog of Podunk ($9CE22D).
EVERMORE_TEST_DATA(game_teleport_act_agrees_with_every_start_script) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    const auto base = new_game_stage(*data);
    const auto first = base ? jump(*data, *base, kActs.front().map) : nullptr;
    const auto last = base ? jump(*data, *base, kActs.back().map) : nullptr;
    if (!first || !last) return check(false, "both sources started");
    for (int map = 0; map < kRoomCount; ++map) {
        const auto act = act_state(map);
        const auto a = jump(*data, *first, map), b = jump(*data, *last, map);
        if (!a || !b) return check(false, format("map {} started", map));
        if (!act) {
            check(dog(*a) == dog(*first) && dog(*b) == dog(*last) && currency(*b) == currency(*last),
                  format("map {} has no act: dog and currency stay", map));
            continue;
        }
        const auto here = act_state(a->info().map).value_or(*act);  // some start scripts go on to another map
        const int want = a->info().map == kIntroEndMap ? 10 : here.dog;
        check(dog(*a) == dog(*b) && currency(*a) == currency(*b) && dog(*a) == want && currency(*a) == here.currency,
              format("map {} (now {}): dog {} and {}, currency {} and {}", map, a->info().map, dog(*a), dog(*b),
                     currency(*a), currency(*b)));
    }
}

// Map 53 holds caves of two acts; the camera stays in the one that $234E names.
EVERMORE_TEST_DATA(game_teleport_shows_the_first_cave_of_map_53) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    constexpr int kCaves = 53;
    const auto base = new_game_stage(*data);
    const auto source = base ? jump(*data, *base, kActs[1].map) : nullptr;
    if (!source) return check(false, "source map started");
    source->set_pass_seam([](script::Vm& vm) { vm.mem[0x234E] = 5; });  // as after a visit to the cave of Antiqua
    source->step(0);
    const auto stage = jump(*data, *source, kCaves);
    if (!stage) return check(false, "jump started");
    const int x = peek_u16(stage->wram(), script::kBoyEntity + 0x1Au) - peek_u16(stage->wram(), script::kScrollX);
    const int y = peek_u16(stage->wram(), script::kBoyEntity + 0x1Cu) - peek_u16(stage->wram(), script::kScrollY);
    check(x > 0 && x < 256 && y > 0 && y < 224, format("the boy is in the picture, at {}, {}", x, y));
}

EVERMORE_TEST_DATA(game_normal_map_change_keeps_dog_and_currency) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    constexpr int kBlimpsHut = 1, kSwamp = 101;
    static constexpr std::uint32_t kPackedChangeMap =
        (0x98u - 0x93u) << 15 | 0x0B40;  // CHANGE_MAP to the swamp, $988B40
    const auto base = new_game_stage(*data);
    const auto stage = base ? jump(*data, *base, kBlimpsHut) : nullptr;
    if (!stage) return check(false, "jump started");
    bool started = false;
    stage->set_pass_seam([&started](script::Vm& vm) {
        if (started) return;
        started = true;
        vm.w16(kDogFormNew, 12);
        vm.mem[script::kCurrency] = 9;
        vm.spawn(kPackedChangeMap);
    });
    for (int i = 0; i < 120; ++i) stage->step(0);
    check(stage->info().map == kSwamp && dog(*stage) == 12 && currency(*stage) == 9,
          format("map {}: dog {}, currency {} as before", stage->info().map, dog(*stage), currency(*stage)));
}
