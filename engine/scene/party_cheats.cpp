#include "scene/party_cheats.h"

#include <algorithm>
#include <array>

#include "core/bytes.h"
#include "menu/ring_lists.h"
#include "scene/party.h"
#include "scene/script_map.h"
#include "script/memory.h"

namespace evermore {
namespace {

constexpr std::uint8_t kPlenty = 99;
constexpr std::uint8_t kEmptyPlace = 0xFF, kEmptyBit = 0x80;
// Flash, Cure, Heal, Acid Rain, Fireball, Hard Ball, Drain, Defend, Speed (byte offset: 2 x formula number).
constexpr std::array<std::uint8_t, menu::kFormulaSlotCount> kDefaultRing{0x1E, 0x0C, 0x24, 0x00, 0x1A,
                                                                         0x22, 0x12, 0x0E, 0x3E};

void give_money(span<std::uint8_t> wram, std::uint32_t amount) {
    for (std::size_t currency = 0; currency < 4; ++currency) write_u24(wram, script::kMoney + 3 * currency, amount);
}

void give_weapon(const menu::RingRom& rom, span<std::uint8_t> wram, std::uint16_t weapon) {
    const menu::RamFlag flag = rom.weapon_owned(weapon);
    if (flag.address + 1u < wram.size())
        write_u16(wram, flag.address, static_cast<std::uint16_t>(read_u16(wram, flag.address) | flag.mask));
}

struct ActGear {
    std::array<std::uint16_t, 3> weapons{};
    std::uint16_t equipped = 0;
    std::array<std::uint16_t, 4> armor{};
    std::size_t ammo_types = 0;
};

// Best weapon of each melee class, equipped melee weapon, and strongest piece for each armor slot.
// The equipment parameters come from the PAL ring tables at $C43EB4 and $C43ED4.
constexpr std::array<ActGear, 4> kActGear{{
    {{{0x02, 0x0A, 0x12}}, 0x12, {{0x06, 0x1E, 0x36, 0x4A}}},
    {{{0x04, 0x0C, 0x14}}, 0x14, {{0x0C, 0x24, 0x3C, 0x4C}}},
    {{{0x06, 0x0E, 0x16}}, 0x16, {{0x12, 0x2A, 0x42, 0x50}}, 1},
    {{{0x08, 0x10, 0x18}}, 0x10, {{0x18, 0x30, 0x48, 0x50}}, 3},
}};

void give_act_gear(const menu::RingRom& rom, script::Vm& vm, ActorEngine& actors, const ActGear& gear) {
    for (const std::uint16_t weapon : gear.weapons) give_weapon(rom, vm.mem, weapon);
    if (gear.ammo_types != 0) give_weapon(rom, vm.mem, kBazooka);
    for (std::size_t i = 0; i < gear.ammo_types; ++i)
        vm.mem[menu::kAmmoCounts + i] = std::max(vm.mem[menu::kAmmoCounts + i], std::uint8_t{10});
    for (std::size_t i = 0; i < gear.armor.size(); ++i) {
        const auto piece = gear.armor[i];
        auto& count = vm.mem[menu::kGearCounts + piece / 2u - 1u];
        count = std::max(count, std::uint8_t{1});
        vm.w16(menu::kGearAddress[i], rom.gear_record(piece));
    }
    equip_party_weapon(vm, actors, gear.equipped);
    if (const auto* combat = actors.figure_pass().combat_rom())
        refresh_party_values(vm.mem, *combat, combat::PartyMember::Dog);
}

}  // namespace

// Every weapon, alchemy formula, ingredient, item, piece of gear, ammunition and plenty of money.
void give_everything(const menu::RingRom& rom, evermore::span<std::uint8_t> wram) {
    // Addresses as the ring menu reads them (menu/ring_lists.cpp, docs/ring-menu.md of secret-of-evermore-re).
    using namespace menu;  // the inventory addresses
    constexpr std::size_t kWeaponCount = 13, kEnd = 0x2348;
    constexpr std::uint32_t kMoneyEach = 999999;
    if (wram.size() < script::kWramSize) return;
    for (std::uint16_t x = 2; x <= 2 * kWeaponCount; x += 2) give_weapon(rom, wram, x);
    std::fill_n(wram.begin() + kAlchemyFlags, 5, std::uint8_t{0xFF});
    std::copy(kDefaultRing.begin(), kDefaultRing.end(), wram.begin() + menu::kFormulaSlots);
    std::fill(wram.begin() + kIngredients, wram.begin() + kItemCounts, kPlenty);
    std::fill(wram.begin() + kItemCounts, wram.begin() + kGearCounts, kPlenty);
    std::fill(wram.begin() + kGearCounts, wram.begin() + kAmmoCounts, std::uint8_t{1});
    std::fill(wram.begin() + kAmmoCounts, wram.begin() + kEnd, kPlenty);
    give_money(wram, kMoneyEach);
}

int formula_choice(evermore::span<const std::uint8_t> wram, std::size_t place) {
    const std::uint8_t held = wram[menu::kFormulaSlots + place];
    return (held & kEmptyBit) != 0 ? 0 : held / 2 + 1;
}

int free_formula_choice(evermore::span<const std::uint8_t> wram, std::size_t place, int wanted, int direction) {
    const auto taken = [&](int choice) {
        for (std::size_t other = 0; other < menu::kFormulaSlotCount; ++other)
            if (other != place && formula_choice(wram, other) == choice) return choice != 0;
        return false;
    };
    // At most eight choices are taken, so this ends.
    while (taken(wanted)) wanted = (wanted + direction + kFormulaChoices) % kFormulaChoices;
    return wanted;
}

void set_alchemy_place(const menu::RingRom& rom, evermore::span<std::uint8_t> wram, std::size_t place, int choice) {
    if (wram.size() < script::kWramSize || place >= menu::kFormulaSlotCount) return;
    if (choice <= 0 || choice >= kFormulaChoices) {
        wram[menu::kFormulaSlots + place] = kEmptyPlace;
        return;
    }
    const auto formula = static_cast<std::uint16_t>(2 * (choice - 1));
    wram[menu::kFormulaSlots + place] = static_cast<std::uint8_t>(formula);
    const menu::RamFlag known = rom.formula_known(formula);
    if (known.address + 1u < wram.size())
        write_u16(wram, known.address, static_cast<std::uint16_t>(read_u16(wram, known.address) | known.mask));
    for (const std::uint8_t ingredient : rom.formula_cost(formula).ingredient)
        wram[menu::kIngredients + ingredient] = kPlenty;
}

void ScriptMap::set_alchemy_place(const menu::RingRom& rom, std::size_t place, int choice) {
    evermore::set_alchemy_place(rom, vm_.mem, place, choice);
}

bool ScriptMap::can_use_party_cheat() const {
    return player_ && vm_.r16(script::kPlayer) != 0 && vm_.r16(script::kList) == 0 &&
           vm_.r16(script::kBoyEntity + actors::w(ActorWord::Hp)) != 0 && field_for_copy() && !in_ring() && !flight_ &&
           !leaving_ && !choosing_ && !text_.main.open && !text_.second.open;
}

void ScriptMap::use_party_cheat(const menu::RingRom& rom, PartyCheat cheat) {
    switch (cheat) {
        case PartyCheat::Everything:
            give_everything(rom, vm_.mem);
            return;
        case PartyCheat::CallBeads:
            vm_.mem[menu::kItemCounts + 7] = 99;  // $8EA873 item 7
            return;
        case PartyCheat::Money:
            give_money(vm_.mem, 99999);
            return;
        case PartyCheat::JaguarRing:
            vm_.mem[0x2262] |= 0x02;  // Jaguar Ring charm, read for running at $8FCD1D
            return;
        case PartyCheat::Levels:
            if (const auto* combat = actors_.figure_pass().combat_rom()) raise_party_levels(vm_.mem, *combat, 10);
            break;
        case PartyCheat::Act1:
        case PartyCheat::Act2:
        case PartyCheat::Act3:
        case PartyCheat::Act4:
            give_act_gear(rom, vm_, actors_,
                          kActGear[static_cast<std::size_t>(cheat) - static_cast<std::size_t>(PartyCheat::Act1)]);
            break;
    }
    redraw_hp(script::kBoyEntity);
    redraw_hp(script::kDogEntity);
}

}  // namespace evermore
