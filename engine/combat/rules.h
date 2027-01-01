#pragma once
// Combat rules: hit roll, strength, damage, loot, experience and money as pure functions on values with the
// meaning of the game. No memory image, no figure list, no SNES output: the scene reads the state,
// calls the rule and writes the result back. Derivation with addresses: secret-of-evermore-re docs/combat.md,
// checked on its runs (tests/test_combat.cpp).
//
// Numbers are 16 bits as in the original; comparisons that run over the N flag there stay so (core/bytes.h).
#include <cstdint>
#include <optional>

#include "combat/data.h"

namespace evermore::combat {

inline constexpr std::uint16_t kMaxLevel = 99;

inline constexpr std::uint16_t kMaxDamage = 999;

// The random $80859B belongs to the scene (script::random_step on its memory). The rule passes in the carry that
// the original has at the spot, and gets the new $0133. Tests set the words of the oracle that way.
class RandomSource {
public:
    virtual std::uint16_t draw(bool carry) = 0;

protected:
    ~RandomSource() = default;
};

// --- Attack ($9082D8) --------------------------------------------------------------------------------------------

struct AttackChoice {
    std::uint16_t action = 0;  // entry of the action table, 0 = no attack
    bool charged = false;      // from charge $800: figure +$14 bit 9
};

// Action per charge step: below $400, below $800, below $C00, above.
AttackChoice choose_attack(const FighterStats& attacker, std::uint16_t charge);

// Shots ($480A to $4839) cost a piece of ammunition at the start of the attack ($908340); without ammunition it
// becomes the butt stroke.
bool costs_ammo(std::uint16_t action);
inline constexpr std::uint16_t kButtStrike = 0x452E;

struct LoadedAttack {
    std::uint16_t action = 0;
    std::uint8_t ammo = 0;  // stock of the chosen sort afterwards
};
LoadedAttack load_ammo(std::uint16_t action, std::uint8_t ammo);

// --- Attack kinds (jump table $8FB65F) -------------------------------------------------------------------------

struct AttackKind {
    bool projectile = false;    // strength from the projectile; an immune target gets no roll
    bool spent_on_hit = false;  // the first hit uses up the attack (else it pierces)
    bool practice = false;      // a deadly hit can train the weapon
    bool sting = false;         // sting ($8FB788): entry without reaction (enter_sting), not with $2261 bit 7
};

// Empty: a kind without rebuild.
std::optional<AttackKind> attack_kind(std::uint16_t kind);

struct PracticeHit {
    bool boy = false, dog = false;  // who hit
    std::uint16_t weapon = 0;       // $0ABA
    std::uint16_t damage = 0;       // $0EA2
    std::uint16_t target_hp = 0;    // before the deduction
};

// $8F9714, $8F9787: weapon practice comes from a deadly hit of the dog or the boy, not with the bazooka.
bool trains_weapon(const PracticeHit& hit);

// New practice state of the weapon (boy: $0ADD + weapon, dog: $0B07): up to $300 by 2, for the boy below $200 by 4.
// Each new upper byte starts a level (practice_level_up).
std::uint16_t practise(std::uint16_t value, bool boy);
bool practice_level_up(std::uint16_t before, std::uint16_t after);

// --- Miss at the target ($8FC150) ------------------------------------------------------------------------------

struct Evasion {
    std::uint16_t action = 0;  // dodging: entry of the action table, 0 = none
    bool miss_sign = false;    // instead the sign "daneben"
};

// Only without a running reaction (+$16 bit 0) and with HP.
Evasion evasion(std::uint16_t speed, std::uint16_t hp, const FighterStats& target);

// --- Whom a blow or projectile hits ($8FB5C6) -----------------------------------------------------------------

// The attacker: its state (+$10) decides the side; a monster is whoever is neither boy nor dog.
struct StrikeSide {
    std::uint16_t state = 0;
    bool monster = false;
};

// Hit box: centre, width and height in map pixels, level and the height of the attack above the ground.
struct StrikeArea {
    std::uint16_t x = 0, y = 0;
    std::uint16_t width = 0, height = 0;
    std::uint16_t level = 0;  // bit 6: every level
    std::uint16_t z = 0;
};

struct StrikeTarget {
    std::uint16_t state = 0;       // +$10
    std::uint16_t hp = 0;          // +$2A
    std::uint16_t speed = 0;       // +$16
    std::uint16_t flags14 = 0;     // +$14
    bool attacker_waits = false;   // +$36 names this attacker: it rolls again only after 20 frames
    std::uint16_t x = 0, y = 0;    // +$1A, +$1C
    std::uint16_t dx = 0, dy = 0;  // +$42, +$44: offset of the body centre
    std::uint16_t z = 0;           // +$1E
    std::uint16_t level = 0;       // +$18
    std::uint16_t radius = 0;      // stat block +$0D
};

bool strikes(const StrikeSide& attacker, const StrikeArea& area, const StrikeTarget& target);

// --- Hit roll ($8FB99B) ---------------------------------------------------------------------------------------

struct HitContext {
    bool target_is_partner = false;  // target ^ $01BE == $0F44: the party figure not controlled
    bool attacker_in_party = false;  // stat block $0A26 (boy) or $0A70 (dog)
    bool monster_penalty = false;    // $2262 bit 5
};

// Hit number of the attacker, 0 to 100 in steps of four; column for CombatRom::hit_threshold.
std::uint16_t hit_chance(const FighterStats& attacker, const HitContext& context);

// Threshold 0 is a miss, without a random draw.
bool roll_hit(std::uint16_t threshold, RandomSource& random);

// $8FB98D: projectiles check this before the hit roll; an immune target gets no roll.
bool immune_to_projectiles(const FighterStats& target);

// --- Strength ($8FBFC0) ---------------------------------------------------------------------------------------

struct AttackSource {
    std::uint16_t attack = 0;      // stat block +$19
    std::uint16_t charge = 0;      // figure +$2E
    bool is_boy = false;           // figure block $4E89
    std::uint16_t weapon = 0;      // $0ABA
    std::uint16_t butt_power = 0;  // $146A: butt stroke, applies instead of attack with the bazooka
};

// Strength of a blow or enemy shot by the charge. The projectile of the bazooka does not take it, but the
// attack value of the boy undivided ($90DD7B).
std::uint16_t attack_power(const AttackSource& source);

// --- Damage ($8FC002, $8FC068) ---------------------------------------------------------------------------------

std::uint16_t damage_base(std::uint16_t power, std::uint16_t defense);

// The rolled damage, still without the cap of enter_damage.
std::uint16_t roll_damage(std::uint16_t power, std::uint16_t defense, RandomSource& random);

struct DamageEntry {
    std::uint16_t amount = 0;  // goes onto figure +$76 and into $0EA2
    std::uint16_t flags = 0;   // bits that are set in figure +$12
};

// What a hit enters at the target. state, flags14, flags: figure +$10, +$14, +$12.
DamageEntry enter_damage(std::uint16_t damage, std::uint16_t state, std::uint16_t flags14, std::uint16_t flags);
// The same for the sting of the flyers ($8FC0D8): without reaction, blocking, halving and cap.
DamageEntry enter_sting(std::uint16_t damage, std::uint16_t state, std::uint16_t flags14);

// --- Effect at the target ($8FC185) ---------------------------------------------------------------------------

// Figure +$12 (hit flags).
inline constexpr std::uint16_t kHitPending = 0x0008, kHitNumber = 0x0010, kHitReaction = 0x0020, kHitMissed = 0x0040;
inline constexpr std::uint16_t kHitDelay = 0x0400;  // one pass of delay

struct Wound {
    std::uint16_t hp = 0;      // +$2A
    std::uint16_t damage = 0;  // +$76
    std::uint16_t flags = 0;   // +$12
    std::uint16_t speed = 0;   // +$16, bit 0: reaction running
    std::uint16_t state = 0;   // +$10, bit 6: without control
};

struct WoundResult {
    std::uint16_t hp = 0, damage = 0, flags = 0;
    bool applied = false;  // the damage has come off now (+$AA, HUD)
    bool number = false;   // with the number above the target
    bool react = false;    // start reaction: look at the attacker, action stat block +$40
};

// One pass of the figure loop for a figure with pending damage (+$12 bit 3).
WoundResult suffer(const Wound& wound);

// --- Loot, money, experience ($90855F) ------------------------------------------------------------------------

// $90856C: true means the monster dies with loot. message_ring: $0B31 before the money routine; it counts only for
// monsters that give 500 money or more.
bool roll_loot(const FighterStats& monster, std::uint16_t message_ring, RandomSource& random);

// $8F8669: the money of the chosen currency (32 bits).
std::uint32_t add_money(std::uint32_t money, std::uint16_t reward);

struct ExperienceRecipients {
    bool boy = false;
    bool dog = false;
};

// $8F827A, $8F82BA: $2261 bit 1 locks the boy, bit 0 the dog; the dog also needs HP.
ExperienceRecipients experience_recipients(std::uint16_t flags2261, std::uint16_t dog_hp);

enum class PartyMember : std::uint8_t { Boy, Dog };

struct Experience {
    std::uint32_t total = 0;       // $0A49 or $0A93
    std::uint16_t level = 0;       // $0A50 or $0A9A
    std::uint32_t next_level = 0;  // figure +$94
};

struct ExperienceGain {
    std::uint32_t total = 0;
    bool level_up = false;  // the level-up itself ($8F8310, $8F84E5) is done by the caller
};

// From level 99 on nothing is added.
ExperienceGain gain_experience(PartyMember who, const Experience& now, std::uint32_t reward);

}  // namespace evermore::combat
