#pragma once
// Daten der Kampfregeln: die Werteblöcke der Kämpfer (74 Byte, Zeiger in Figur +$60) und die Tabelle der
// Trefferschwellen. Formate nach secret-of-evermore-re docs/combat.md ("Werteblock", "Trefferwurf").
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/bytes.h"

namespace evermore::combat {

inline constexpr std::size_t kStatsSize = 0x4A;

// Die Felder eines Werteblocks, die die Kampfregeln lesen.
struct FighterStats {
    std::uint16_t flags = 0;       // +$07: $0002 Trefferabzug gegen den Partner, $0010 immun gegen Geschosse
    std::uint16_t attack = 0;      // +$19
    std::uint16_t defense = 0;     // +$1B
    std::uint16_t evade = 0;       // +$1F Ausweichen
    std::uint16_t hit = 0;         // +$21 Treffsicherheit
    std::uint32_t experience = 0;  // +$23: was ein besiegtes Monster gibt
    std::uint16_t money = 0;       // +$27
    std::uint8_t loot_chance = 0;  // +$29, in 128steln
    std::uint16_t radius = 0;      // +$0D
    std::uint16_t strike = 0;      // +$30: Angriffsart der Hiebe (Index in $8FB65F)
    // +$38 bis +$3E: Eintrag der Aktionstabelle ($C4) für den Angriff je Ladestufe.
    std::array<std::uint16_t, 4> attacks{};
    std::uint16_t reaction = 0;                    // +$40: Treffer-Reaktion
    std::uint16_t evasion = 0;                     // +$48: Ausweichen bei einem Fehlschlag, 0 = keine Animation
    std::uint16_t death = 0, death_with_loot = 0;  // +$42, +$44: Todesanimation
    std::uint16_t resistance = 0;                  // +$1D: against alchemy
};

// Satz eines Geschosses in Bank $90, den der Animationsbefehl $4C nennt (docs/combat.md, "Geschosse").
struct ProjectileSpec {
    std::uint16_t action = 0;   // +$00: Eintrag der Aktionstabelle für seine Animation
    std::uint16_t palette = 0;  // +$02: eigene Palette, 0 = die des Besitzers
    std::uint16_t launch = 0;   // +$08: Art des Anlegens (Index in $90D98A)
    std::uint16_t flight = 0;   // +$0C: Takt (Index in $90D98A)
    std::uint16_t speed = 0;    // +$0E, Pixel * 16 je Bild
    std::uint16_t life = 0;     // +$10, Bilder
    std::uint16_t rise = 0;     // +$12: kommt nach Platz +$24
    std::uint16_t attack = 0;   // +$14: Angriffsart (Index in $8FB65F)
    std::uint16_t power = 0;    // +$16: Stärke, 0 = nach der Ladung des Besitzers
};

// Ein Layout für beide Herkünfte: Monsterblöcke stehen in der ROM, die von Junge ($0A26) und Hund ($0A70) im WRAM
// (Bank $8E spiegelt dort den unteren Speicher). Wirft std::runtime_error, wenn block kürzer als kStatsSize ist.
FighterStats parse_fighter_stats(Bytes block);

// Datensicht der Kampfregeln auf die geprüfte ROM (docs/conventions.md, "Data at run time"). Der Konstruktor ist
// die Extraktionsgrenze und wirft, wenn die Bänke fehlen; danach liest die Sicht ohne Ausnahmen.
class CombatRom {
public:
    explicit CombatRom(Bytes rom);
    // Reicht rom für die Bänke der Sicht? Szenen mit Testdaten fragen hier, statt die Ausnahme zu fangen.
    static bool covers(Bytes rom);
    // Geschoss-Satz $90:record.
    ProjectileSpec projectile(std::uint16_t record) const;
    // $8FB9BC-$8FBA24: Zeile nach dem Ausweichen des Ziels, Spalte nach der Trefferzahl des Angreifers (0 bis 100,
    // hit_chance). Liest wie das Original auch hinter der Tabelle weiter, wenn das Ausweichen über 102 liegt.
    std::uint16_t hit_threshold(std::uint16_t evade, std::uint16_t chance) const;
    // Werteblock $8E:record eines Monsters. Leer unter $8000: dort liegt kein ROM, sondern das WRAM (Junge, Hund;
    // dafür parse_fighter_stats auf dem Speicher der Szene).
    std::optional<FighterStats> monster_stats(std::uint16_t record) const;
    // Wort an der SNES-Adresse snes (Stufen- und Waffentabellen der Gruppe, combat/party_values), außerhalb der ROM 0.
    std::uint16_t word(std::uint32_t snes) const;

private:
    Bytes rom_;
};

}  // namespace evermore::combat
