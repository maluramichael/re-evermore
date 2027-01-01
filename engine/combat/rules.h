#pragma once
// Kampfregeln: Trefferwurf, Stärke, Schaden, Beute, Erfahrung und Geld als reine Funktionen auf Werten mit der
// Bedeutung des Spiels. Kein Speicherabbild, keine Figurenliste, keine SNES-Ausgabe: die Szene liest den Zustand,
// ruft die Regel und schreibt das Ergebnis zurück. Herleitung mit Adressen: secret-of-evermore-re docs/combat.md,
// geprüft an dessen Läufen (tests/test_combat.cpp).
//
// Zahlen sind 16 Bit wie im Original; Vergleiche, die dort über das N-Flag laufen, bleiben so (core/bytes.h).
#include <cstdint>
#include <optional>

#include "combat/data.h"

namespace evermore::combat {

inline constexpr std::uint16_t kMaxLevel = 99;

inline constexpr std::uint16_t kMaxDamage = 999;

// Der Zufall $80859B gehört der Szene (script::random_step auf ihrem Speicher). Die Regel gibt den Übertrag mit, den
// das Original an der jeweiligen Stelle hat, und bekommt das neue $0133. Tests setzen so die Wörter des Orakels.
class RandomSource {
public:
    virtual std::uint16_t draw(bool carry) = 0;

protected:
    ~RandomSource() = default;
};

// --- Angriff ($9082D8) -------------------------------------------------------------------------------------------

struct AttackChoice {
    std::uint16_t action = 0;  // Eintrag der Aktionstabelle, 0 = kein Angriff
    bool charged = false;      // ab Ladung $800: Figur +$14 Bit 9
};

// Aktion je Ladestufe: unter $400, unter $800, unter $C00, darüber.
AttackChoice choose_attack(const FighterStats& attacker, std::uint16_t charge);

// Schüsse ($480A bis $4839) kosten beim Start des Angriffs ein Stück Munition ($908340); ohne Munition wird daraus
// der Kolbenschlag.
bool costs_ammo(std::uint16_t action);
inline constexpr std::uint16_t kButtStrike = 0x452E;

struct LoadedAttack {
    std::uint16_t action = 0;
    std::uint8_t ammo = 0;  // Vorrat der gewählten Sorte danach
};
LoadedAttack load_ammo(std::uint16_t action, std::uint8_t ammo);

// --- Angriffsarten (Sprungtabelle $8FB65F) -----------------------------------------------------------------------

struct AttackKind {
    bool projectile = false;    // Stärke vom Geschoss; ein immunes Ziel bekommt keinen Wurf
    bool spent_on_hit = false;  // der erste Treffer verbraucht den Angriff (sonst schlägt er durch)
    bool practice = false;      // ein tödlicher Treffer kann die Waffe üben
    bool sting = false;         // Stich ($8FB788): Eintrag ohne Reaktion (enter_sting), nicht bei $2261 Bit 7
};

// Leer: eine Art ohne Nachbau.
std::optional<AttackKind> attack_kind(std::uint16_t kind);

struct PracticeHit {
    bool boy = false, dog = false;  // wer getroffen hat
    std::uint16_t weapon = 0;       // $0ABA
    std::uint16_t damage = 0;       // $0EA2
    std::uint16_t target_hp = 0;    // vor dem Abzug
};

// $8F9714, $8F9787: Waffenübung gibt ein tödlicher Treffer des Hundes oder des Jungen, mit der Bazooka nicht.
bool trains_weapon(const PracticeHit& hit);

// Neuer Übungsstand der Waffe (Junge: $0ADD + Waffe, Hund: $0B07): bis $300 um 2, beim Jungen unter $200 um 4. Mit
// jedem neuen oberen Byte beginnt eine Stufe (practice_level_up).
std::uint16_t practise(std::uint16_t value, bool boy);
bool practice_level_up(std::uint16_t before, std::uint16_t after);

// --- Fehlschlag beim Ziel ($8FC150) ------------------------------------------------------------------------------

struct Evasion {
    std::uint16_t action = 0;  // Ausweichen: Eintrag der Aktionstabelle, 0 = keines
    bool miss_sign = false;    // statt dessen die Anzeige "daneben"
};

// Nur ohne laufende Reaktion (+$16 Bit 0) und mit HP.
Evasion evasion(std::uint16_t speed, std::uint16_t hp, const FighterStats& target);

// --- Wen ein Hieb oder Geschoss trifft ($8FB5C6) -----------------------------------------------------------------

// Der Angreifer: sein Zustand (+$10) bestimmt die Seite; Monster ist, wer weder Junge noch Hund ist.
struct StrikeSide {
    std::uint16_t state = 0;
    bool monster = false;
};

// Trefferkasten: Mitte, Breite und Höhe in Kartenpixeln, Ebene und die Höhe des Angriffs über dem Boden.
struct StrikeArea {
    std::uint16_t x = 0, y = 0;
    std::uint16_t width = 0, height = 0;
    std::uint16_t level = 0;  // Bit 6: jede Ebene
    std::uint16_t z = 0;
};

struct StrikeTarget {
    std::uint16_t state = 0;       // +$10
    std::uint16_t hp = 0;          // +$2A
    std::uint16_t speed = 0;       // +$16
    std::uint16_t flags14 = 0;     // +$14
    bool attacker_waits = false;   // +$36 nennt diesen Angreifer: er wirft erst nach 20 Bildern wieder
    std::uint16_t x = 0, y = 0;    // +$1A, +$1C
    std::uint16_t dx = 0, dy = 0;  // +$42, +$44: Versatz der Körpermitte
    std::uint16_t z = 0;           // +$1E
    std::uint16_t level = 0;       // +$18
    std::uint16_t radius = 0;      // Werteblock +$0D
};

bool strikes(const StrikeSide& attacker, const StrikeArea& area, const StrikeTarget& target);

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
// Dasselbe für den Stich der Flieger ($8FC0D8): ohne Reaktion, Blocken, Halbieren und Deckel.
DamageEntry enter_sting(std::uint16_t damage, std::uint16_t state, std::uint16_t flags14);

// --- Wirkung beim Ziel ($8FC185) ---------------------------------------------------------------------------------

// Figur +$12 (Trefferflags).
inline constexpr std::uint16_t kHitPending = 0x0008, kHitNumber = 0x0010, kHitReaction = 0x0020, kHitMissed = 0x0040;
inline constexpr std::uint16_t kHitDelay = 0x0400;  // ein Durchlauf Verzug

struct Wound {
    std::uint16_t hp = 0;      // +$2A
    std::uint16_t damage = 0;  // +$76
    std::uint16_t flags = 0;   // +$12
    std::uint16_t speed = 0;   // +$16, Bit 0: Reaktion läuft
    std::uint16_t state = 0;   // +$10, Bit 6: ohne Steuerung
};

struct WoundResult {
    std::uint16_t hp = 0, damage = 0, flags = 0;
    bool applied = false;  // der Schaden ging jetzt ab (+$AA, HUD)
    bool number = false;   // mit der Zahl über dem Ziel
    bool react = false;    // Reaktion starten: Blick zum Angreifer, Aktion Werteblock +$40
};

// Ein Durchlauf der Figurenschleife für eine Figur mit anstehendem Schaden (+$12 Bit 3).
WoundResult suffer(const Wound& wound);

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
