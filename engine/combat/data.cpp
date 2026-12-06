#include "combat/data.h"

namespace evermore::combat {
namespace {

constexpr std::uint32_t kStatsBank = 0x8E0000;    // $8E:0000, Werteblöcke
constexpr std::uint32_t kHitCellBank = 0x8F0000;  // $8F:0000, die Zeilenzeiger zeigen in diese Bank
constexpr std::uint32_t kHitRowTable = 0x8FBA44;  // $8F:BA44, ein Zeilenzeiger je vier Punkte Ausweichen

// Die Zeilen- und Zellenzugriffe reichen mit jedem 16-Bit-Index höchstens bis ans Ende von Bank $90.
constexpr std::size_t kHitBanksSize = 0x20000;

}  // namespace

FighterStats parse_fighter_stats(Bytes block) {
    require_bytes(block, 0, kStatsSize);
    FighterStats s;
    s.flags = peek_u16(block, 0x07);
    s.attack = peek_u16(block, 0x19);
    s.defense = peek_u16(block, 0x1B);
    s.evade = peek_u16(block, 0x1F);
    s.hit = peek_u16(block, 0x21);
    s.experience = peek_u32(block, 0x23);
    s.money = peek_u16(block, 0x27);
    s.loot_chance = block[0x29];
    return s;
}

CombatRom::CombatRom(Bytes rom) : rom_(rom) {
    require_bytes(rom_, hirom_to_file(kHitCellBank), kHitBanksSize);
}

std::uint16_t CombatRom::hit_threshold(std::uint16_t evade, std::uint16_t chance) const {
    const std::uint16_t row_at = wrap16((wrap16(evade + 1) >> 1) & 0xFFFE);
    const std::uint16_t row = peek_u16(rom_, hirom_to_file(kHitRowTable) + row_at);
    const std::uint16_t cell = wrap16(row + ((chance & 0xFFFC) >> 1));
    return peek_u16(rom_, hirom_to_file(kHitCellBank) + cell);
}

std::optional<FighterStats> CombatRom::monster_stats(std::uint16_t record) const {
    if (record < 0x8000) return std::nullopt;
    return parse_fighter_stats(rom_.subspan(hirom_to_file(kStatsBank) + record, kStatsSize));
}

}  // namespace evermore::combat
