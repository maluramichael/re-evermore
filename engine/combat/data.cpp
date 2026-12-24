#include "combat/data.h"
#include "re/optional.h"

namespace evermore {
namespace combat {
namespace {

constexpr std::uint32_t kStatsBank = 0x8E0000;       // $8E:0000, Werteblöcke
constexpr std::uint32_t kProjectileBank = 0x900000;  // $90:0000, Sätze der Geschosse
constexpr std::uint32_t kHitCellBank = 0x8F0000;     // $8F:0000, die Zeilenzeiger zeigen in diese Bank
constexpr std::uint32_t kHitRowTable = 0x8FBA44;     // $8F:BA44, ein Zeilenzeiger je vier Punkte Ausweichen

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
    s.radius = peek_u16(block, 0x0D);
    s.strike = peek_u16(block, 0x30);
    for (std::size_t i = 0; i < s.attacks.size(); ++i) s.attacks[i] = peek_u16(block, 0x38 + 2 * i);
    s.reaction = peek_u16(block, 0x40);
    s.death = peek_u16(block, 0x42);
    s.death_with_loot = peek_u16(block, 0x44);
    s.evasion = peek_u16(block, 0x48);
    return s;
}

CombatRom::CombatRom(Bytes rom) : rom_(rom) {
    require_bytes(rom_, hirom_to_file(kHitCellBank), kHitBanksSize);
}

bool CombatRom::covers(Bytes rom) {
    return rom.size() >= hirom_to_file(kHitCellBank) + kHitBanksSize;
}

ProjectileSpec CombatRom::projectile(std::uint16_t record) const {
    // Bank $90 liegt in den geprüften Bänken $8F/$90; nur ein Satz ganz am Bankende liefe darüber hinaus.
    const std::size_t at = hirom_to_file(kProjectileBank) + record;
    const auto word = [&](unsigned off) {
        return at + off + 1 < rom_.size() ? peek_u16(rom_, at + off) : std::uint16_t{0};
    };
    return {word(0x00), word(0x02), word(0x08), word(0x0C), word(0x0E), word(0x10), word(0x12), word(0x14), word(0x16)};
}

std::uint16_t CombatRom::hit_threshold(std::uint16_t evade, std::uint16_t chance) const {
    const std::uint16_t row_at = wrap16((wrap16(evade + 1) >> 1) & 0xFFFE);
    const std::uint16_t row = peek_u16(rom_, hirom_to_file(kHitRowTable) + row_at);
    const std::uint16_t cell = wrap16(row + ((chance & 0xFFFC) >> 1));
    return peek_u16(rom_, hirom_to_file(kHitCellBank) + cell);
}

std::uint16_t CombatRom::word(std::uint32_t snes) const {
    const std::size_t at = hirom_to_file(snes);
    return at + 1 < rom_.size() ? peek_u16(rom_, at) : std::uint16_t{0};
}

re::optional<FighterStats> CombatRom::monster_stats(std::uint16_t record) const {
    if (record < 0x8000) return re::nullopt;
    return parse_fighter_stats(rom_.subspan(hirom_to_file(kStatsBank) + record, kStatsSize));
}

}  // namespace combat
}  // namespace evermore
