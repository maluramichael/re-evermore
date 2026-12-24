#pragma once
// Werte von Junge und Hund nach Stufe und Ausrüstung ($8F8388, $8F855D): maximale HP, Angriff, Verteidigung,
// magische Verteidigung, Treffsicherheit und Ausweichen aus den Stufentabellen in Bank $8C, dazu Zuschläge, Waffe,
// Munition und Rüstung. Reine Funktion: die Szene liest den Zustand, ruft sie und schreibt die Sätze ($0A26, $0A70).
#include <array>
#include <cstdint>
#include "re/optional.h"

#include "combat/data.h"
#include "combat/rules.h"

namespace evermore {
namespace combat {

struct PartyGear {
    std::uint16_t level = 0;  // $0A50 bzw. $0A9A
    // $2261-$2263 als Wörter: einzelne Bits wählen je Wert eine zweite Tabelle, $2261 Bit 5 verstärkt die Rüstung.
    std::uint16_t flags2261 = 0, flags2262 = 0, flags2263 = 0;
    // Zuschläge im Figurenblock (+$A0 bis +$A8).
    std::uint16_t attack_bonus = 0, defense_bonus = 0, evade_bonus = 0, hit_bonus = 0, magic_defense_bonus = 0;
    std::uint16_t weapon = 0;              // Junge: $0ABA, 0 = keine
    std::uint8_t ammo_kind = 0;            // Junge: $2349, gewählte Sorte * 2
    std::array<std::uint16_t, 3> armor{};  // Datenzeiger in Bank $C4: Junge $0AC0-$0AC4, Hund $0ABE; 0 = leer
    std::uint16_t dog_collar = 0;          // Hund: $2363
};

struct PartyValues {
    std::uint16_t max_hp = 0, attack = 0, defense = 0, magic_defense = 0, hit = 0, evade = 0;
    re::optional<std::uint16_t> butt_power;  // $146A: Kolbenschlag, nur mit der Bazooka
};

PartyValues party_values(PartyMember who, const PartyGear& gear, const CombatRom& rom);

}  // namespace combat
}  // namespace evermore
