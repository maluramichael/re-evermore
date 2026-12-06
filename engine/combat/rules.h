#pragma once
// Kampfregeln: Trefferwurf, Stärke, Schaden, Beute, Erfahrung und Geld als reine Funktionen auf Werten mit der
// Bedeutung des Spiels. Kein Speicherabbild, keine Figurenliste, keine SNES-Ausgabe: die Szene liest den Zustand,
// ruft die Regel und schreibt das Ergebnis zurück. Herleitung mit Adressen: secret-of-evermore-re docs/combat.md,
// geprüft an dessen Läufen (tests/test_combat.cpp).
//
// Zahlen sind 16 Bit wie im Original; Vergleiche, die dort über das N-Flag laufen, bleiben so (core/bytes.h).
#include <cstdint>

#include "combat/data.h"

namespace evermore::combat {

// Der Zufall $80859B gehört der Szene (script::random_step auf ihrem Speicher). Die Regel gibt den Übertrag mit, den
// das Original an der jeweiligen Stelle hat, und bekommt das neue $0133. Tests setzen so die Wörter des Orakels.
class RandomSource {
public:
    virtual std::uint16_t draw(bool carry) = 0;

protected:
    ~RandomSource() = default;
};

// --- Trefferwurf ($8FB99B) ---------------------------------------------------------------------------------------

struct HitContext {
    bool target_is_partner = false;  // Ziel ^ $01BE == $0F44: die nicht gesteuerte Figur der Gruppe
    bool attacker_in_party = false;  // Werteblock $0A26 (Junge) oder $0A70 (Hund)
    bool monster_penalty = false;    // $2262 Bit 5
};

// Trefferzahl des Angreifers, 0 bis 100 in Viererschritten; Spalte für CombatRom::hit_threshold.
std::uint16_t hit_chance(const FighterStats& attacker, const HitContext& context);

// Schwelle 0 ist daneben, ohne Zufallszug.
bool roll_hit(std::uint16_t threshold, RandomSource& random);

// $8FB98D: Geschosse prüfen das vor dem Trefferwurf; ein immunes Ziel bekommt keinen Wurf.
bool immune_to_projectiles(const FighterStats& target);

// --- Stärke ($8FBFC0) --------------------------------------------------------------------------------------------

struct AttackSource {
    std::uint16_t attack = 0;      // Werteblock +$19
    std::uint16_t charge = 0;      // Figur +$2E
    bool is_boy = false;           // Figurenblock $4E89
    std::uint16_t weapon = 0;      // $0ABA
    std::uint16_t butt_power = 0;  // $146A: Kolbenschlag, gilt statt attack mit der Bazooka
};

// Stärke eines Hiebs oder Gegnerschusses nach der Ladung. Das Geschoss der Bazooka nimmt sie nicht, sondern den
// Angriffswert des Jungen ungeteilt ($90DD7B).
std::uint16_t attack_power(const AttackSource& source);

// --- Schaden ($8FC002, $8FC068) ----------------------------------------------------------------------------------

std::uint16_t damage_base(std::uint16_t power, std::uint16_t defense);

// Der gewürfelte Schaden, noch ohne den Deckel von enter_damage.
std::uint16_t roll_damage(std::uint16_t power, std::uint16_t defense, RandomSource& random);

struct DamageEntry {
    std::uint16_t amount = 0;  // kommt auf Figur +$76 und nach $0EA2
    std::uint16_t flags = 0;   // Bits, die in Figur +$12 gesetzt werden
};

// Was ein Treffer beim Ziel einträgt. state, flags14, flags: Figur +$10, +$14, +$12.
DamageEntry enter_damage(std::uint16_t damage, std::uint16_t state, std::uint16_t flags14, std::uint16_t flags);

// --- Beute, Geld, Erfahrung ($90855F) ----------------------------------------------------------------------------

// $90856C: true heißt, das Monster stirbt mit Beute. message_ring: $0B31 vor der Geldroutine; er zählt nur bei
// Monstern, die 500 Geld oder mehr geben.
bool roll_loot(const FighterStats& monster, std::uint16_t message_ring, RandomSource& random);

// $8F8669: das Geld der gewählten Währung (32 Bit).
std::uint32_t add_money(std::uint32_t money, std::uint16_t reward);

struct ExperienceRecipients {
    bool boy = false;
    bool dog = false;
};

// $8F827A, $8F82BA: $2261 Bit 1 sperrt den Jungen, Bit 0 den Hund; der Hund braucht zudem HP.
ExperienceRecipients experience_recipients(std::uint16_t flags2261, std::uint16_t dog_hp);

enum class PartyMember : std::uint8_t { Boy, Dog };

struct Experience {
    std::uint32_t total = 0;       // $0A49 bzw. $0A93
    std::uint16_t level = 0;       // $0A50 bzw. $0A9A
    std::uint32_t next_level = 0;  // Figur +$94
};

struct ExperienceGain {
    std::uint32_t total = 0;
    bool level_up = false;  // den Aufstieg selbst ($8F8310, $8F84E5) macht der Aufrufer
};

// Ab Stufe 99 kommt nichts mehr dazu.
ExperienceGain gain_experience(PartyMember who, const Experience& now, std::uint32_t reward);

}  // namespace evermore::combat
