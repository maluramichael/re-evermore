#pragma once
// Data of the combat rules: the stat blocks of the fighters (74 bytes, pointer in figure +$60) and the table of the
// hit thresholds. Formats after secret-of-evermore-re docs/combat.md ("Werteblock", "Trefferwurf").
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/bytes.h"

namespace evermore::combat {

inline constexpr std::size_t kStatsSize = 0x4A;

// The fields of a stat block that the combat rules read.
struct FighterStats {
    std::uint16_t flags = 0;       // +$07: $0002 hit penalty against the partner, $0010 immune to projectiles
    std::uint16_t attack = 0;      // +$19
    std::uint16_t defense = 0;     // +$1B
    std::uint16_t evade = 0;       // +$1F evasion
    std::uint16_t hit = 0;         // +$21 accuracy
    std::uint32_t experience = 0;  // +$23: what a defeated monster gives
    std::uint16_t money = 0;       // +$27
    std::uint8_t loot_chance = 0;  // +$29, in 128ths
    std::uint16_t radius = 0;      // +$0D
    std::uint16_t strike = 0;      // +$30: attack kind of the blows (index into $8FB65F)
    // +$38 to +$3E: entry of the action table ($C4) for the attack per charge step.
    std::array<std::uint16_t, 4> attacks{};
    std::uint16_t reaction = 0;                    // +$40: hit reaction
    std::uint16_t evasion = 0;                     // +$48: dodging on a miss, 0 = no animation
    std::uint16_t death = 0, death_with_loot = 0;  // +$42, +$44: death animation
    std::uint16_t resistance = 0;                  // +$1D: against alchemy
};

// Record of a projectile in bank $90, named by the animation command $4C (docs/combat.md, "Geschosse").
struct ProjectileSpec {
    std::uint16_t action = 0;   // +$00: entry of the action table for its animation
    std::uint16_t palette = 0;  // +$02: own palette, 0 = that of the owner
    std::uint16_t launch = 0;   // +$08: kind of creation (index into $90D98A)
    std::uint16_t flight = 0;   // +$0C: tick (index into $90D98A)
    std::uint16_t speed = 0;    // +$0E, pixels * 16 per frame
    std::uint16_t life = 0;     // +$10, frames
    std::uint16_t rise = 0;     // +$12: goes to place +$24
    std::uint16_t attack = 0;   // +$14: attack kind (index into $8FB65F)
    std::uint16_t power = 0;    // +$16: strength, 0 = after the charge of the owner
};

// One layout for both origins: monster blocks are in the ROM, those of boy ($0A26) and dog ($0A70) in WRAM
// (bank $8E mirrors the lower memory there). Throws std::runtime_error if block is shorter than kStatsSize.
FighterStats parse_fighter_stats(Bytes block);

// Data view of the combat rules on the checked ROM (docs/conventions.md, "Data at run time"). The constructor is
// the extraction boundary and throws if the banks are missing; after that the view reads without exceptions.
class CombatRom {
public:
    explicit CombatRom(Bytes rom);
    // Is rom enough for the banks of the view? Scenes with test data ask here instead of catching the exception.
    static bool covers(Bytes rom);
    // Projectile record $90:record.
    ProjectileSpec projectile(std::uint16_t record) const;
    // $8FB9BC-$8FBA24: row by the evasion of the target, column by the hit number of the attacker (0 to 100,
    // hit_chance). Like the original, reads on behind the table too when the evasion is above 102.
    std::uint16_t hit_threshold(std::uint16_t evade, std::uint16_t chance) const;
    // Stat block $8E:record of a monster. Empty below $8000: there is no ROM there but WRAM (boy, dog;
    // for those parse_fighter_stats on the memory of the scene).
    std::optional<FighterStats> monster_stats(std::uint16_t record) const;
    // Word at the SNES address snes (level and weapon tables of the party, combat/party_values), 0 outside the ROM.
    std::uint16_t word(std::uint32_t snes) const;

private:
    Bytes rom_;
};

}  // namespace evermore::combat
