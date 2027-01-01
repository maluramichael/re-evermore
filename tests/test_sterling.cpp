#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "game/field_stage.h"
#include "game/teleport.h"
#include "game_support.h"
#include "scene/fight.h"
#include "scene/pad.h"
#include "script/memory.h"

namespace evermore::test {
namespace {

constexpr int kTower = 55, kTowerSong = 52, kBattleSong = 17;
constexpr std::uint16_t kDoorSound = 0x12, kDropSound = 0x4D;
constexpr std::uint16_t kSterling = actors::kNpcFirst, kSterlingRecord = 0xCCBA;
constexpr std::uint16_t kEnteredTower = 0x49D, kSterlingDefeated = 0x429;
enum class Entry : std::uint8_t { FirstVisit, Return };

std::size_t actor_word(std::uint16_t actor, ActorWord word) {
    return actor + static_cast<std::size_t>(word);
}

bool flag(Bytes memory, std::uint16_t bit) {
    return (memory[script::kVarsA + (bit >> 3u)] & (1u << (bit & 7u))) != 0;
}

std::unique_ptr<game::FieldStage> enter_tower(const game::FieldStage& base, std::uint16_t x, std::uint16_t y,
                                              Entry entry = Entry::Return) {
    std::vector<std::uint8_t> memory(base.wram().begin(), base.wram().end());
    memory[0x235F] = 0x18;  // Lance, equipped by the map loader.
    write_u16(memory, script::kBoyLevel, 24);
    if (entry == Entry::Return) memory[script::kVarsA + (kEnteredTower >> 3u)] |= 1u << (kEnteredTower & 7u);
    return base.teleported(kTower, x, y, std::move(memory));
}

bool requests_song(const game::FieldStage& stage, int id) {
    const auto commands = stage.sounds();
    return std::any_of(commands.begin(), commands.end(), [id](const SoundCommand& c) { return c.start_song == id; });
}

int count_sound(const game::FieldStage& stage, std::uint16_t id) {
    const auto commands = stage.sounds();
    return static_cast<int>(std::count_if(commands.begin(), commands.end(), [id](const SoundCommand& c) {
        return c.cmd == kSoundSfx && (c.p0 | (c.p1 << 8)) == id;
    }));
}

void check_entry_and_door(const game::FieldStage& base) {
    // At the approach to the B-trigger $9AAA23; first entry deliberately relocates the party to the base.
    auto first = enter_tower(base, 168, 1608, Entry::FirstVisit);
    auto door = enter_tower(base, 168, 1608);
    if (!first || !door) return check(false, "tower entry and door scenes loaded");
    for (int i = 0; i < 115; ++i) {
        first->step(0);
        door->step(0);
    }
    check(requests_song(*first, kTowerSong), "first entry requests the tower music ($9AABEE)");
    check(count_sound(*door, kDoorSound) == 0, "door is silent before B");
    door->step(static_cast<std::uint16_t>(Pad::B));
    for (int i = 0; i < 40; ++i) door->step(0);
    check(count_sound(*door, kDoorSound) == 1, "door interaction requests its sound once ($93B11D)");
}

int strike_sterling(script::Vm& vm, const SpriteRom& sprites, const combat::CombatRom& tables, DamageCheat cheat) {
    const auto boss = [&](ActorWord word) { return peek_u16(vm.mem, actor_word(kSterling, word)); };
    if (boss(ActorWord::Hp) == 0 || boss(ActorWord::Stats) != kSterlingRecord) return 0;
    ActorBlock boy;
    std::copy_n(vm.mem.begin() + script::kBoyEntity, ActorBlock::kSize, boy.bytes.begin());
    boy.set(ActorWord::Charge, 0xC00);
    const auto stats = combat::parse_fighter_stats(Bytes(vm.mem).subspan(boy.get(ActorWord::Stats)));
    // Aim a charged strike at the moving boss. The combat code still decides immunity, hit, damage and reaction.
    const combat::StrikeArea area{boss(ActorWord::X),     script::u16(boss(ActorWord::Y) + 16), 96, 96, 0x40,
                                  boss(ActorWord::Height)};
    Fight(vm.mem, sprites, &tables, cheat).strike({script::kBoyEntity, area, stats.strike, 0}, boy);
    return (boss(ActorWord::Flags) & combat::kHitPending) ? boss(ActorWord::Field76) : 0;
}

void check_fight(const game::FieldStage& base, Bytes rom, DamageCheat cheat) {
    auto roof = enter_tower(base, 664, 264);
    if (!roof) return check(false, "rooftop scene loaded");
    roof->set_god_mode(true);
    int strongest_hit = 0;
    const SpriteRom sprites(rom);
    const combat::CombatRom tables(rom);
    roof->set_pass_seam([&](script::Vm& vm) {
        if (roof->song() == kBattleSong)
            strongest_hit = std::max(strongest_hit, strike_sterling(vm, sprites, tables, cheat));
    });
    for (int i = 0; i < 1200 && !flag(roof->wram(), kSterlingDefeated); ++i) roof->step(0);
    check(requests_song(*roof, kBattleSong), "the rooftop encounter requests the battle music ($9AA06B)");
    check(roof->report().halt.empty(), "Sterling's fight script runs through defeat");
    check(flag(roof->wram(), kSterlingDefeated), "Sterling's defeat is recorded");
    if (cheat == DamageCheat::On)
        check(strongest_hit == combat::kMaxDamage, "Sterling takes a 999-damage hit");
    else
        check(strongest_hit > 0 && strongest_hit < combat::kMaxDamage, "Sterling takes normally calculated damage");
}

bool grabbing(const script::Vm& vm) {
    // The grab subscript at $9A9D6A is reached from the fight loop, after the actor binding at $9A9CD8.
    constexpr std::uint32_t kGrabStart = 0x9A9D6A, kGrabEnd = 0x9AA034;
    for (unsigned i = 0; i < 20; ++i) {
        const auto slot = vm.r16(script::kList + 2 * i);
        if (!slot) return false;
        const auto pc = read_u24(vm.mem, slot);
        if (pc >= kGrabStart && pc < kGrabEnd) return true;
    }
    return false;
}

void check_drop(const game::FieldStage& base) {
    auto roof = enter_tower(base, 664, 264);
    if (!roof) return check(false, "grab scene loaded");
    roof->set_god_mode(true);
    int sounds_before_grab = 0;
    bool grabbed = false;
    roof->set_pass_seam([&](script::Vm& vm) {
        if (roof->song() != kBattleSong || grabbed) return;
        sounds_before_grab = count_sound(*roof, kDropSound);
        grabbed = grabbing(vm);
        if (grabbed) return;
        // Keep the boy just within reach until the original script decides to grab him.
        vm.w16(script::kBoyEntity + script::kEntityX, script::u16(vm.r16(kSterling + script::kEntityX) + 2));
        vm.w16(script::kBoyEntity + script::kEntityY, script::u16(vm.r16(kSterling + script::kEntityY) + 2));
    });
    for (int i = 0; i < 360; ++i) roof->step(0);
    check(grabbed && roof->report().halt.empty(), "Sterling completes the grab without a script gap");
    check(count_sound(*roof, kDropSound) == sounds_before_grab + 2,
          "the grab and drop each request the impact cue ($9A9CC7)");
    check(peek_u16(roof->wram(), actor_word(script::kBoyEntity, ActorWord::Hp)) == 1,
          "the dropped boy takes the landing damage");
}

}  // namespace

EVERMORE_TEST_DATA(report_sterling_fight_and_audio) {
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    const auto base = game::new_game_stage(*data);
    if (!base) return check(false, "new game built");
    check_entry_and_door(*base);
    check_fight(*base, data->rom(), DamageCheat::Off);
    check_fight(*base, data->rom(), DamageCheat::On);
    check_drop(*base);
}

}  // namespace evermore::test
