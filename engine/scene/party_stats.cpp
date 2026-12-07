// Werte von Junge und Hund nach Stufe, Anhängern ($2261-$2263), Zuschlägen und Ausrüstung ($8F8388, $8F855D). Sie
// stehen in den Wertesätzen ($0A26, $0A70) und werden bei jedem Wechsel von Waffe oder Ausrüstung neu gerechnet.
#include <algorithm>
#include <array>

#include "core/bytes.h"
#include "scene/party.h"

namespace evermore {
namespace {

// Eine Stufentabelle in Bank $8C (Wort je Stufe), die Tabelle mit Anhänger, dessen Bit und der Zuschlag im WRAM.
struct StatRule {
    std::uint32_t plain, boosted;
    std::size_t charm;
    std::uint16_t bit;
    std::size_t bonus;  // 0 = ohne
    std::size_t out;
    std::uint16_t limit;
};
constexpr std::uint16_t kHpLimit = 999, kPercentLimit = 99, kNoLimit = 0xFFFF;
constexpr std::array<StatRule, 6> kBoyRules = {{{0x8C9532, 0x8C953C, 0x2261, 0x40, 0, 0x0A35, kHpLimit},
                                                {0x8C96EE, 0x8C96F8, 0x2263, 0x01, 0x4F29, 0x0A3F, kNoLimit},
                                                {0x8C9610, 0x8C961A, 0x2262, 0x80, 0x4F2B, 0x0A41, kNoLimit},
                                                {0x8C97CC, 0x8C97DA, 0x2263, 0x04, 0x4F31, 0x0A43, kNoLimit},
                                                {0x8C9298, 0x8C92A2, 0x2262, 0x01, 0x4F2F, 0x0A47, kPercentLimit},
                                                {0x8C91BA, 0x8C91C4, 0x2263, 0x02, 0x4F2D, 0x0A45, kPercentLimit}}};
constexpr std::array<StatRule, 6> kDogRules = {{{0x8C98AA, 0x8C98B4, 0x2261, 0x40, 0, 0x0A7F, kHpLimit},
                                                {0x8C9A66, 0x8C9A70, 0x2263, 0x01, 0x4FD7, 0x0A89, kNoLimit},
                                                {0x8C9988, 0x8C9992, 0x2262, 0x80, 0x4FD9, 0x0A8B, kNoLimit},
                                                {0x8C9B44, 0x8C9B4E, 0x2263, 0x04, 0x4FDF, 0x0A8D, kNoLimit},
                                                {0x8C9454, 0x8C945E, 0x2262, 0x01, 0x4FDD, 0x0A91, kPercentLimit},
                                                {0x8C9376, 0x8C9380, 0x2263, 0x02, 0x4FDB, 0x0A8F, kPercentLimit}}};
constexpr std::size_t kBoyLevel = 0x0A50, kDogLevel = 0x0A9A, kBoyHp = 0x4EB3, kDogHp = 0x4F61;
constexpr std::size_t kWeapon = 0x0ABA, kAmmo = 0x2349, kButtStrength = 0x146A, kCollar = 0x0ABE, kCollarKind = 0x2363;
constexpr std::array<std::size_t, 3> kBoyGear = {0x0AC0, 0x0AC2, 0x0AC4};
constexpr std::size_t kArmorCharm = 0x2261;
constexpr std::uint16_t kArmorCharmBit = 0x20;
constexpr std::uint16_t kBazookaWeapon = 0x1A, kButtBonus = 0x12, kSpikedCollar = 0x0C;
constexpr std::uint32_t kStatBank = 0xC40000, kWeaponRecords = 0xC43EB4, kAmmoRecords = 0xC43ECE;
constexpr std::uint32_t kWeaponClass = 0xC50042;

void apply(std::span<std::uint8_t> wram, const SpriteRom& rom, const std::array<StatRule, 6>& rules, std::size_t level,
           std::size_t hp) {
    const auto index = static_cast<std::uint32_t>(2u * peek_u16(wram, level)) & 0xFFFFu;
    for (const StatRule& r : rules) {
        const std::uint32_t table = (peek_u16(wram, r.charm) & r.bit) ? r.boosted : r.plain;
        std::uint16_t value = rom.word(table + index);
        if (r.bonus != 0) value = wrap16(value + peek_u16(wram, r.bonus));
        write_u16(wram, r.out, std::min(value, r.limit));
    }
    // Die Lebenspunkte der Figur bleiben unter dem neuen Höchstwert.
    const std::uint16_t max = peek_u16(wram, rules[0].out);
    if (cmp_negative(max, peek_u16(wram, hp))) write_u16(wram, hp, max);
}

std::uint16_t gear_bonus(std::span<const std::uint8_t> wram, std::uint16_t sum) {
    return (peek_u16(wram, kArmorCharm) & kArmorCharmBit) ? wrap16(sum + (sum >> 4)) : sum;
}

void add(std::span<std::uint8_t> wram, std::size_t at, std::uint16_t value) {
    write_u16(wram, at, wrap16(peek_u16(wram, at) + value));
}

}  // namespace

void recompute_boy_stats(std::span<std::uint8_t> wram, const SpriteRom& rom) {
    apply(wram, rom, kBoyRules, kBoyLevel, kBoyHp);
    constexpr std::size_t kAttack = 0x0A3F, kDefense = 0x0A41;
    if (const std::uint16_t weapon = peek_u16(wram, kWeapon); weapon == kBazookaWeapon) {
        // Der Kolbenschlag behält den Angriff der Figur, das Geschoss nimmt den der Munition ($C43ECE).
        write_u16(wram, kButtStrength, wrap16(peek_u16(wram, kAttack) + kButtBonus));
        const std::uint16_t record = rom.word(kAmmoRecords + wram[kAmmo]);
        write_u16(wram, kAttack, rom.word(kStatBank + record));
    } else if (weapon != 0) {
        const std::uint16_t attack = rom.word(kStatBank + rom.word(kWeaponRecords + weapon));
        add(wram, kAttack, attack);
        if (rom.word(kWeaponClass + weapon) == 0) add(wram, kAttack, static_cast<std::uint16_t>(attack >> 2));
    }
    std::uint16_t gear = 0;
    for (const std::size_t at : kBoyGear)
        if (const std::uint16_t record = peek_u16(wram, at); record != 0)
            gear = wrap16(gear + rom.word(kStatBank + record));
    add(wram, kDefense, gear_bonus(wram, gear));
}

void recompute_dog_stats(std::span<std::uint8_t> wram, const SpriteRom& rom) {
    apply(wram, rom, kDogRules, kDogLevel, kDogHp);
    constexpr std::size_t kAttack = 0x0A89, kDefense = 0x0A8B;
    if (const std::uint16_t record = peek_u16(wram, kCollar); record != 0)
        add(wram, kDefense, gear_bonus(wram, rom.word(kStatBank + record)));
    if (peek_u16(wram, kCollarKind) == kSpikedCollar) {
        add(wram, kAttack, 0x50);
        add(wram, kDefense, 0xFA);
    }
}

}  // namespace evermore
