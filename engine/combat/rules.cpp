#include "combat/rules.h"

#include "core/bytes.h"
#include "re/optional.h"

namespace evermore {
namespace combat {
namespace {

constexpr std::uint16_t kWeaponBazooka = 0x1A;  // $0ABA
constexpr std::uint16_t kMaxDamage = 999;
constexpr std::uint16_t kMaxLevel = 99;
constexpr std::uint16_t kMoneyMessage = 500;      // $8F868D: ab so viel Geld kommt eine Meldung
constexpr std::uint16_t kMessageRingLast = 0x18;  // $8CC8EB: letzter Platz des Meldungsrings

// $80AD61: oberes Wort von n * Zufallswort, also eine Zahl in 0 bis n - 1.
std::uint16_t scaled(std::uint16_t n, std::uint16_t value) {
    return static_cast<std::uint16_t>((static_cast<std::uint32_t>(n) * value) >> 16);
}

// $8FC00B-$8FC010: Stärke minus Verteidigung / 4, noch ohne die Untergrenze.
std::uint16_t unclamped_base(std::uint16_t power, std::uint16_t defense) {
    return wrap16(power - (defense >> 2));
}

// $8FB5FB: Betrag wie der Code (v oder ~(v - 1)).
std::uint16_t magnitude(std::uint16_t v) {
    return negative16(v) ? wrap16(-static_cast<int>(v)) : v;
}

// Mitte des Kastens gegen die Lage der Figur: getroffen, wenn 2 * (Abstand - Radius) < Ausdehnung (N-Flag).
bool within(std::uint16_t position, std::uint16_t center, std::uint16_t radius, std::uint16_t extent) {
    const std::uint16_t gap = wrap16(magnitude(wrap16(position - center)) - radius);
    return cmp_negative(wrap16(gap << 1), extent);
}

}  // namespace

AttackChoice choose_attack(const FighterStats& attacker, std::uint16_t charge) {
    // $9082E0-$908317: Vergleiche ohne Vorzeichen (BCC).
    if (charge < 0x400) return {attacker.attacks[0], false};
    if (charge < 0x800) return {attacker.attacks[1], false};
    if (charge < 0xC00) return {attacker.attacks[2], true};
    return {attacker.attacks[3], true};
}

bool costs_ammo(std::uint16_t action) {
    return action >= 0x480A && action < 0x483A;
}

LoadedAttack load_ammo(std::uint16_t action, std::uint8_t ammo) {
    if (!costs_ammo(action)) return {action, ammo};
    if (ammo == 0) return {kButtStrike, 0};
    return {action, static_cast<std::uint8_t>(ammo - 1)};
}

re::optional<AttackKind> attack_kind(std::uint16_t kind) {
    switch (kind) {
        case 0x00:
            return AttackKind{false, false, false};  // Hieb eines Monsters
        case 0x02:
            return AttackKind{true, true, true};  // Geschoss
        case 0x04:
            return AttackKind{true, false, true};  // durchschlagendes Geschoss
        case 0x08:                                 // Hieb des Jungen
        case 0x0A:                                 // Hieb des Hundes
            return AttackKind{false, false, true};
        case 0x0E:  // Stich eines Fliegers
            return AttackKind{false, false, false, true};
        default:
            return re::nullopt;
    }
}

std::uint16_t practise(std::uint16_t value, bool boy) {
    if (!cmp_negative(value, 0x0300)) return value;
    return wrap16(value + (boy && value < 0x0200 ? 4 : 2));
}

bool practice_level_up(std::uint16_t before, std::uint16_t after) {
    return ((before ^ after) & 0xFF00) != 0;
}

bool trains_weapon(const PracticeHit& hit) {
    const bool lethal = hit.damage != 0 && !cmp_negative(hit.damage, hit.target_hp);
    return lethal && (hit.boy ? hit.weapon != kWeaponBazooka : hit.dog);
}

Evasion evasion(std::uint16_t speed, std::uint16_t hp, const FighterStats& target) {
    if ((speed & 0x0001) != 0 || hp == 0) return {};
    return {target.evasion, target.evasion == 0};
}

bool strikes(const StrikeSide& attacker, const StrikeArea& area, const StrikeTarget& t) {
    // $8FB5AD-$8FB5C2: Seite = Bit 2 des Angreifers, umgedreht; Monster treffen nichts, was ein Skript hält.
    const std::uint16_t side = (attacker.state ^ 0x0004) & 0x0004;
    const std::uint16_t excluded = attacker.monster ? 0x5026 : 0x5006;
    if (((t.state ^ side) & excluded) != 0 || t.hp == 0 || (t.speed & 0x0020) != 0) return false;
    if (t.attacker_waits || (t.flags14 & 0x070D) != 0) return false;
    if (!within(wrap16(t.y + 16 + t.dy), area.y, t.radius, area.height)) return false;
    if (!within(wrap16(t.x + t.dx), area.x, t.radius, area.width)) return false;
    // $8FB5A5, $8FB625: Höhe des Ziels plus ($280 - Höhe des Angriffs), ohne Vorzeichen unter $460.
    if (wrap16(t.z + wrap16(0x280 - area.z)) >= 0x460) return false;
    return (area.level & 0x40) != 0 || (t.level & 0x40) != 0 || t.level == area.level;
}

WoundResult suffer(const Wound& w) {
    if (w.hp == 0) return {0, 0, static_cast<std::uint16_t>(w.flags & 0xFB87)};
    WoundResult r{w.hp, w.damage, w.flags};
    if ((w.flags & kHitDelay) != 0) {  // $8FC1A0: im ersten Durchlauf fällt nur der Verzug
        r.flags = static_cast<std::uint16_t>(w.flags & ~kHitDelay);
        return r;
    }
    r.flags = w.flags & 0xFB87;
    const bool reacting = (w.speed & 0x0001) != 0;
    if (reacting && w.damage == 0) return r;
    const std::uint16_t left = wrap16(w.hp - w.damage);
    r.hp = negative16(left) ? std::uint16_t{0} : left;
    r.damage = 0;
    r.applied = true;
    r.number = (w.flags & kHitNumber) != 0;
    // $8FC206-$8FC222: wer fällt, reagiert immer; sonst nur ohne laufende Reaktion und mit Bit 5.
    const bool busy = reacting && (w.state & 0x0040) != 0;
    r.react = r.hp == 0 || (!busy && (w.flags & kHitReaction) != 0);
    return r;
}

std::uint16_t hit_chance(const FighterStats& attacker, const HitContext& context) {
    const bool partner = context.target_is_partner && (attacker.flags & 0x0002) != 0;
    std::uint16_t chance = wrap16(partner ? attacker.hit - 29 : attacker.hit + 1);
    if (!context.attacker_in_party && context.monster_penalty) chance = wrap16(chance - 10);
    if (negative16(chance)) chance = 0;
    if (!cmp_negative(chance, 100)) chance = 100;
    return chance & 0xFFFC;
}

bool roll_hit(std::uint16_t threshold, RandomSource& random) {
    if (threshold == 0) return false;
    return (random.draw(false) & 0x7FFF) < threshold;
}

bool immune_to_projectiles(const FighterStats& target) {
    return (target.flags & 0x0010) != 0;
}

std::uint16_t attack_power(const AttackSource& source) {
    const bool butt = source.is_boy && source.weapon == kWeaponBazooka;
    const std::uint16_t power = butt ? source.butt_power : source.attack;
    if (cmp_negative(source.charge, 0x200)) return power >> 2;
    if (cmp_negative(source.charge, 0x400)) return power >> 1;
    if (cmp_negative(source.charge, 0x800)) return power;
    if (cmp_negative(source.charge, 0xC00)) return wrap16(power << 1);
    return wrap16(power << 2);
}

std::uint16_t damage_base(std::uint16_t power, std::uint16_t defense) {
    const std::uint16_t base = unclamped_base(power, defense);
    return cmp_negative(base, 1) ? std::uint16_t{1} : base;
}

std::uint16_t roll_damage(std::uint16_t power, std::uint16_t defense, RandomSource& random) {
    // Der Übertrag stammt aus CMP #1 ($8FC013) vor der Untergrenze: er fehlt nur, wenn Stärke und Verteidigung / 4
    // gleich sind.
    const bool carry = unclamped_base(power, defense) != 0;
    const std::uint16_t base = damage_base(power, defense);
    const std::uint16_t r = scaled(wrap16(base + 1), random.draw(carry));
    // $8FC026-$8FC02D: (r + Basis) * 2 + Basis, dann / 4. Das ADC nach dem ASL nimmt dessen Übertrag mit.
    const std::uint16_t sum = wrap16(r + base);
    return wrap16(wrap16(sum << 1) + base + (negative16(sum) ? 1 : 0)) >> 2;
}

DamageEntry enter_damage(std::uint16_t damage, std::uint16_t state, std::uint16_t flags14, std::uint16_t flags) {
    if ((state & 0x4000) != 0 || (flags14 & 0x010D) != 0) return {};
    if ((flags14 & 0x0002) != 0) return {0, 0x0080};  // geblockt
    if ((flags & 0x2000) != 0) damage >>= 1;          // halbiert
    if (damage > kMaxDamage) damage = kMaxDamage;
    return {damage, 0x0438};
}

DamageEntry enter_sting(std::uint16_t damage, std::uint16_t state, std::uint16_t flags14) {
    if ((state & 0x4000) != 0 || (flags14 & 0x0109) != 0) return {};
    return {damage, 0x0418};
}

bool roll_loot(const FighterStats& monster, std::uint16_t message_ring, RandomSource& random) {
    // Der Übertrag stammt aus der Geldroutine davor. Kurzer Weg: der von CMP #500 ($8F868D, Sprung mit BMI). Mit
    // Meldung: $8CC8E4 lässt ihn nur gesetzt, wenn der Ringzeiger auf dem letzten Platz stand.
    const bool quiet = cmp_negative(monster.money, kMoneyMessage);
    const bool carry = quiet ? monster.money >= kMoneyMessage : message_ring == kMessageRingLast;
    return (random.draw(carry) & 0x7F) < monster.loot_chance;
}

std::uint32_t add_money(std::uint32_t money, std::uint16_t reward) {
    return money + reward;
}

ExperienceRecipients experience_recipients(std::uint16_t flags2261, std::uint16_t dog_hp) {
    return {(flags2261 & 0x0002) == 0, dog_hp != 0 && (flags2261 & 0x0001) == 0};
}

ExperienceGain gain_experience(PartyMember who, const Experience& now, std::uint32_t reward) {
    if (!cmp_negative(now.level, kMaxLevel)) return {now.total, false};
    const std::uint32_t total = now.total + reward;
    const std::uint16_t high = static_cast<std::uint16_t>(total >> 16);
    const std::uint16_t next_high = static_cast<std::uint16_t>(now.next_level >> 16);
    if (cmp_negative(high, next_high)) return {total, false};
    if (high != next_high) return {total, true};
    const std::uint16_t low = static_cast<std::uint16_t>(total);
    const std::uint16_t next_low = static_cast<std::uint16_t>(now.next_level);
    // Junge und Hund vergleichen das untere Wort verschieden: $8F82B4 ohne Vorzeichen (BCC), $8F82F6 mit (BMI).
    const bool below = who == PartyMember::Boy ? low < next_low : cmp_negative(low, next_low);
    return {total, !below};
}

}  // namespace combat
}  // namespace evermore
