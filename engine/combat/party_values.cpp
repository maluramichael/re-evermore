#include "combat/party_values.h"

#include <algorithm>

#include "core/bytes.h"

namespace evermore::combat {
namespace {

// Stufentabelle und die zweite, die ein Bit in $2261-$2263 wählt.
struct LevelTable {
    std::uint32_t base, other;
};

struct Tables {
    LevelTable max_hp, attack, defense, magic_defense, hit, evade;
};

constexpr Tables kBoyTables = {{0x8C9532, 0x8C953C}, {0x8C96EE, 0x8C96F8}, {0x8C9610, 0x8C961A},
                               {0x8C97CC, 0x8C97DA}, {0x8C9298, 0x8C92A2}, {0x8C91BA, 0x8C91C4}};
constexpr Tables kDogTables = {{0x8C98AA, 0x8C98B4}, {0x8C9A66, 0x8C9A70}, {0x8C9988, 0x8C9992},
                               {0x8C9B44, 0x8C9B4E}, {0x8C9454, 0x8C945E}, {0x8C9376, 0x8C9380}};

constexpr std::uint16_t kMaxHitPoints = 999, kMaxChance = 99;
// Bits, die die zweite Tabelle wählen: in $2261 (maximale HP), $2262 (Verteidigung, Treffsicherheit) und $2263
// (Angriff, Ausweichen, magische Verteidigung).
constexpr std::uint16_t kOtherMaxHp = 0x0040, kOtherDefense = 0x0080, kOtherHit = 0x0001;
constexpr std::uint16_t kOtherAttack = 0x0001, kOtherEvade = 0x0002, kOtherMagic = 0x0004;
constexpr std::uint16_t kBazooka = 0x1A, kButtBonus = 0x12, kArmorBoost = 0x0020;
constexpr std::uint16_t kStrongCollar = 0x000C, kCollarAttack = 0x0050, kCollarDefense = 0x00FA;
// Waffendaten: Zeiger je Waffe ($C4:3EB4) und je Munitionssorte ($C4:3ECE) in Bank $C4, Art je Waffe ($C5:0042).
constexpr std::uint32_t kWeaponIndex = 0xC43EB4, kAmmoIndex = 0xC43ECE, kWeaponData = 0xC40000;
constexpr std::uint32_t kWeaponKinds = 0xC50042;

// $8F8455-$8F84A1: die Waffe des Jungen. Mit der Bazooka zählt die Munition, der Angriff geht in den Kolbenschlag.
void add_weapon(const PartyGear& gear, const CombatRom& rom, PartyValues& v) {
    if (gear.weapon == 0) return;
    if (gear.weapon == kBazooka) {
        v.butt_power = wrap16(v.attack + kButtBonus);
        v.attack = rom.word(kWeaponData + rom.word(kAmmoIndex + gear.ammo_kind));
        return;
    }
    const std::uint16_t power = rom.word(kWeaponData + rom.word(kWeaponIndex + gear.weapon));
    v.attack = wrap16(v.attack + power);
    // Waffenart 0 zählt noch ein Viertel dazu.
    if (rom.word(kWeaponKinds + gear.weapon) == 0) v.attack = wrap16(v.attack + (power >> 2));
}

std::uint16_t armor_bonus(const PartyGear& gear, const CombatRom& rom) {
    std::uint16_t sum = 0;
    for (const std::uint16_t piece : gear.armor)
        if (piece != 0) sum = wrap16(sum + rom.word(kWeaponData + piece));
    return (gear.flags2261 & kArmorBoost) ? wrap16(sum + (sum >> 4)) : sum;
}

std::uint16_t capped(std::uint16_t value, std::uint16_t limit) {
    return cmp_negative(value, wrap16(limit)) ? value : limit;
}

}  // namespace

PartyValues party_values(PartyMember who, const PartyGear& gear, const CombatRom& rom) {
    const Tables& t = who == PartyMember::Boy ? kBoyTables : kDogTables;
    const auto row = [&](const LevelTable& table, bool other) {
        return rom.word((other ? table.other : table.base) + 2u * gear.level);
    };
    PartyValues v;
    v.max_hp = capped(row(t.max_hp, (gear.flags2261 & kOtherMaxHp) != 0), kMaxHitPoints);
    v.attack = wrap16(row(t.attack, (gear.flags2263 & kOtherAttack) != 0) + gear.attack_bonus);
    v.defense = wrap16(row(t.defense, (gear.flags2262 & kOtherDefense) != 0) + gear.defense_bonus);
    v.magic_defense = wrap16(row(t.magic_defense, (gear.flags2263 & kOtherMagic) != 0) + gear.magic_defense_bonus);
    v.hit = capped(wrap16(row(t.hit, (gear.flags2262 & kOtherHit) != 0) + gear.hit_bonus), kMaxChance);
    v.evade = capped(wrap16(row(t.evade, (gear.flags2263 & kOtherEvade) != 0) + gear.evade_bonus), kMaxChance);
    if (who == PartyMember::Boy) add_weapon(gear, rom, v);
    v.defense = wrap16(v.defense + armor_bonus(gear, rom));
    if (who == PartyMember::Dog && gear.dog_collar == kStrongCollar) {
        v.attack = wrap16(v.attack + kCollarAttack);
        v.defense = wrap16(v.defense + kCollarDefense);
    }
    return v;
}

}  // namespace evermore::combat
