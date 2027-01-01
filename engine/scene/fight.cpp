#include "scene/fight.h"

#include <array>
#include <optional>
#include "core/format.h"

#include "core/bytes.h"
#include "core/item_tables.h"
#include "scene/actors.h"
#include "scene/built_message.h"
#include "scene/numbers.h"
#include "scene/party.h"
#include "script/memory.h"
#include "script/text_box.h"
#include "script/vm.h"
#include "sprite/actor_word.h"

namespace evermore {
namespace {

constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;
// The original finds the other party member with Block ^ $01BE.
constexpr std::uint16_t kPartyToggle = kBoy ^ kDog;
static_assert(kPartyToggle == 0x01BE);
constexpr std::size_t kMaxActors = 256;  // Guard against a broken chain in the image.

// WRAM (Bank $7E).
constexpr std::size_t kChain = 0x3DDF, kControlled = 0x0F44;
constexpr std::size_t kAttackKind = 0x0E9C, kShotPower = 0x0E9E, kLastDamage = 0x0EA2;
constexpr std::size_t kWeapon = 0x0ABA, kButtPower = 0x146A, kHitFlags = 0x2262;
constexpr std::size_t kNoSting = 0x2261;  // Bit 7: Thrusts miss ($8FB788).
// Weapon practice (per weapon for the boy, and for the dog) and the charge limit raised by a level.
constexpr std::size_t kBoyChargeCap = 0x0A52, kDogChargeCap = 0x0A9C;
constexpr std::size_t kAmmo = 0x2345, kAmmoKind = 0x2349;  // One byte per type. Selected type * 2.
constexpr std::uint16_t kRamRecords = 0x2000;  // The value blocks below this address are in WRAM (boy and dog).
constexpr std::uint16_t kBoyRecord = 0x0A26, kDogRecord = 0x0A70;

constexpr std::uint16_t kStateAction = 0x0040, kStateReactionClear = 0xDFFE;  // +$10
constexpr std::uint16_t kSpeedStruck = 0x0010;                                // +$16
constexpr std::uint16_t kFlags14Charged = 0x0200, kFlags14Hurt = 0x0400;      // +$14
constexpr std::uint16_t kFlagsLoop = 0x0300;                                  // +$12
constexpr std::uint16_t kHitScript = 0x0100, kDeathScript = 0x0200;           // +$68
constexpr std::uint16_t kStoryDefeat = 0x17B2;  // +$66: The boy's death script in the ambush on map 92
// Reward: Experience (32 bits) and level per record, next level and HP in the figure block, money per currency ($2348).
using script::kBoyExperience, script::kBoyLevel, script::kDogExperience, script::kDogLevel;
constexpr std::size_t kNextLevel = 0x94, kHidden = 0x2261;
constexpr std::uint16_t kMoneyMessage = 500;  // At or above this amount, the original reports the money in a window.
constexpr std::uint16_t kWaitFrames = 20;     // +$38 after a roll
constexpr std::array<std::size_t, 4> kStatusSlots = {0x46, 0x4C, 0x52, 0x58};  // Boy and dog

// Figure block fields and their meanings in combat.
constexpr std::size_t at(ActorWord w) {
    return static_cast<std::size_t>(w);
}
constexpr ActorWord kLastAttacker = ActorWord::Timer;   // +$36
constexpr ActorWord kAttackerWait = ActorWord::Timer2;  // +$38
constexpr ActorWord kPending = ActorWord::Field76;      // +$76: Pending damage

}  // namespace

std::uint16_t Fight::r16(std::size_t a) const {
    return peek_u16(wram_, a);
}

void Fight::w16(std::size_t a, std::uint16_t v) {
    write_u16(wram_, a, v);
}

std::uint16_t Fight::draw(bool carry) {
    bool c = carry;
    return script::random_step(wram_, c);  // $80859B
}

combat::FighterStats Fight::stats(std::uint16_t record) const {
    if (record < kRamRecords) return combat::parse_fighter_stats(Bytes(wram_).subspan(record, combat::kStatsSize));
    if (!tables_) return {};
    return tables_->monster_stats(record).value_or(combat::FighterStats{});
}

std::uint16_t Fight::power(std::uint16_t address, const ActorBlock& block) const {
    combat::AttackSource source;
    source.attack = stats(block.get(ActorWord::Stats)).attack;
    source.charge = block.get(ActorWord::Charge);
    source.is_boy = address == kBoy;
    source.weapon = r16(kWeapon);
    source.butt_power = r16(kButtPower);
    return combat::attack_power(source);
}

Death Fight::die(std::uint16_t address, ActorBlock& block) {
    Death death;
    if (block.get(ActorWord::Talk) & kDeathScript) {
        block.set(ActorWord::Talk, wrap16(block.get(ActorWord::Talk) & ~kDeathScript));
        death.script = block.get(ActorWord::NpcScript);  // Before loot replaces +$66.
    }
    if (address >= kBoy) {
        if (!death.script) fall(address, block, death);  // $9084DB: Return immediately if there is a script.
        return death;
    }
    const combat::FighterStats monster = stats(block.get(ActorWord::Stats));
    const std::uint16_t message_ring = reward(monster, death);
    if (!combat::roll_loot(monster, message_ring, *this)) {
        death.action = monster.death;
        return death;
    }
    block.set(ActorWord::Talk, r16(actors::kNpcScriptA));  // $908580: The corpse can still be interacted with.
    block.set(ActorWord::NpcScript, r16(actors::kNpcScriptB));
    death.action = monster.death_with_loot;
    return death;
}

// $9084E4-$90855C.
void Fight::fall(std::uint16_t address, ActorBlock& block, Death& death) {
    if (block.get(ActorWord::Revive) != 0) {
        unsupported_ = "Wiederbelebung ($9084F0)";  // Comes from alchemy, which is not yet implemented.
        return;
    }
    // $91BA16: Restore the figure's palette row ($90CDFF: +$75 to +$0C and +$74) and clear the four status slots
    // ($FFFF = free).
    const auto row = static_cast<std::uint8_t>(block.get(ActorWord::Palette) >> 8);
    block.set(ActorWord::Attributes, wrap16((block.get(ActorWord::Attributes) & 0xFF00) | row));
    block.set(ActorWord::Palette, wrap16(row * 0x0101));
    for (const std::size_t slot : kStatusSlots)
        if (block.word(slot) != 0xFFFF) unsupported_ = "Zustände beim Tod ($91BA16)";
    death.down = true;
    if (address != kDog) w16(kGameOverRequest, address);  // $908559
}

// $8F827A and $8F8669. Returns $0B31 before the money routine (roll_loot).
std::uint16_t Fight::reward(const combat::FighterStats& monster, Death& death) {
    const combat::ExperienceRecipients who = combat::experience_recipients(r16(kHidden), r16(kDog + at(ActorWord::Hp)));
    if (who.boy) death.boy_level = gain(combat::PartyMember::Boy, monster.experience);
    if (who.dog) death.dog_level = gain(combat::PartyMember::Dog, monster.experience);
    const std::size_t money = script::kMoney + wram_[script::kCurrency];
    write_u32(wram_, money, combat::add_money(peek_u32(wram_, money), monster.money));
    const std::uint16_t message_ring = r16(script::kMessageTail);
    // $8F868D: BMI suppresses the message again from $8000 plus 500 onward.
    if (tables_ && !cmp_negative(monster.money, kMoneyMessage))
        money_message(wram_, *tables_, monster.money, wram_[script::kCurrency]);
    return message_ring;
}

// true: a new level.
bool Fight::gain(combat::PartyMember who, std::uint32_t reward) {
    const bool boy = who == combat::PartyMember::Boy;
    const std::size_t total = boy ? kBoyExperience : kDogExperience, figure = boy ? kBoy : kDog;
    const combat::Experience now{peek_u32(wram_, total), r16(boy ? kBoyLevel : kDogLevel),
                                 peek_u32(wram_, figure + kNextLevel)};
    const combat::ExperienceGain gained = combat::gain_experience(who, now, reward);
    write_u32(wram_, total, gained.total);
    if (!gained.level_up || !tables_) return false;
    level_up(wram_, *tables_, who);
    return true;
}

std::uint16_t Fight::attack(ActorBlock& block) {
    const combat::AttackChoice choice =
        combat::choose_attack(stats(block.get(ActorWord::Stats)), block.get(ActorWord::Charge));
    if (choice.charged) block.set(ActorWord::Flags14, block.get(ActorWord::Flags14) | kFlags14Charged);
    if (choice.action == 0) return 0;
    // $908323: Ammunition decreases when the attack starts.
    const std::size_t slot = kAmmo + ((r16(kAmmoKind) & 0xFE) >> 1);
    const combat::LoadedAttack loaded = combat::load_ammo(choice.action, wram_[slot]);
    wram_[slot] = loaded.ammo;
    const std::uint16_t action = loaded.action;
    if (rom_.word(kActionTable + action + 2u) & kActionFourWay)  // $90834F: Only four facing directions.
        block.set(ActorWord::Facing, rom_.word(kFourWayFacing + block.get(ActorWord::Facing)));
    block.set(ActorWord::State, block.get(ActorWord::State) | kStateAction);  // $90811B
    return action;
}

Blow Fight::aim(std::uint16_t address, const ActorBlock& block, const AnimStrike& box) const {
    Blow blow;
    blow.attacker = address;
    blow.area.x = wrap16(block.get(ActorWord::X) + box.dx);
    blow.area.y = wrap16(block.get(ActorWord::Y) + box.dy);
    blow.area.width = box.width;
    blow.area.height = box.height;
    blow.area.level = block.get(ActorWord::Level);
    blow.area.z = block.get(ActorWord::Height);
    blow.kind = stats(block.get(ActorWord::Stats)).strike;  // $8FB59C
    return blow;
}

void Fight::strike(const Blow& blow, ActorBlock& block) {
    w16(kAttackKind, blow.kind);
    resolve(blow, block);
}

bool Fight::resolve(const Blow& blow, ActorBlock& attacker) {
    if (!tables_) return false;
    std::size_t n = 0;
    for (std::uint16_t e = r16(kChain); e != 0; e = r16(e + at(ActorWord::Next))) {
        if (++n > kMaxActors) {
            unsupported_ = "Figurenkette ohne Ende ($8FB5C6)";
            return false;
        }
        if (target_of(blow, attacker, e) && apply(blow, attacker, e)) return true;
    }
    return false;
}

bool Fight::target_of(const Blow& blow, const ActorBlock& attacker, std::uint16_t e) const {
    const auto word = [&](ActorWord f) { return r16(e + at(f)); };
    combat::StrikeTarget t;
    t.state = word(ActorWord::State);
    t.hp = word(ActorWord::Hp);
    t.speed = word(ActorWord::Speed);
    t.flags14 = word(ActorWord::Flags14);
    t.attacker_waits = word(kLastAttacker) == blow.attacker;
    t.x = word(ActorWord::X);
    t.y = word(ActorWord::Y);
    t.dx = word(ActorWord::Field42);
    t.dy = word(ActorWord::Field44);
    t.z = word(ActorWord::Height);
    t.level = word(ActorWord::Level);
    t.radius = stats(word(ActorWord::Stats)).radius;
    return combat::strikes({attacker.get(ActorWord::State), blow.attacker < kBoy}, blow.area, t);
}

// Attack-type handlers. true ends the search for targets.
bool Fight::apply(const Blow& blow, ActorBlock& attacker, std::uint16_t target) {
    const std::optional<combat::AttackKind> kind = combat::attack_kind(blow.kind);
    if (!kind) {
        unsupported_ = evermore::format("Angriffsart ${:02X} ($8FB65F)", blow.kind);
        return false;
    }
    // $8FB98D: A projectile skips both the roll and the miss for an immune target.
    if (kind->projectile && combat::immune_to_projectiles(stats(r16(target + at(ActorWord::Stats))))) return false;
    if (kind->sting && (r16(kNoSting) & 0x0080)) return false;
    if (!roll(blow, attacker, target)) return false;
    const std::uint16_t strength = kind->projectile ? blow.power : power(blow.attacker, attacker);
    if (kind->projectile) w16(kShotPower, strength);
    wound(blow, attacker, target, strength, kind->sting);
    const combat::PracticeHit hit{blow.attacker == kBoy, blow.attacker == kDog, r16(kWeapon), r16(kLastDamage),
                                  r16(target + at(ActorWord::Hp))};
    if (kind->practice && combat::trains_weapon(hit)) practise(hit.boy);
    return kind->spent_on_hit;
}

// $8F9714, $8F9787. A new level raises the charge limit ($0A52, $0A9C) and is announced at the bottom of the screen.
void Fight::practise(bool boy) {
    // The original leaves the index unchecked. A corrupt index ($0ABA from a save) would reach unrelated values.
    if (boy && (r16(kWeapon) > kBazooka || (r16(kWeapon) & 1) != 0)) return;
    const std::size_t at = boy ? script::kBoyPractice + r16(kWeapon) : script::kDogPractice;
    const std::uint16_t before = r16(at), after = combat::practise(before, boy);
    w16(at, after);
    if (!combat::practice_level_up(before, after)) return;
    w16(boy ? kBoyChargeCap : kDogChargeCap, wrap16((after & 0xFF00) << 2));
    if (!tables_) return;
    const auto level = static_cast<std::uint16_t>(after >> 8);
    if (boy)
        weapon_level_message(wram_, *tables_, r16(kWeapon), level);
    else
        dog_attack_message(wram_, *tables_, level);
}

// $8FB99B: Hit roll. A miss also locks out the attacker against this target for 20 frames.
bool Fight::roll(const Blow& blow, ActorBlock& attacker, std::uint16_t target) {
    attacker.set(ActorWord::Speed, attacker.get(ActorWord::Speed) | kSpeedStruck);
    attacker.set(ActorWord::Flags14, wrap16(attacker.get(ActorWord::Flags14) & ~kFlags14Charged));
    w16(target + at(kLastAttacker), blow.attacker);
    w16(target + at(kAttackerWait), kWaitFrames);
    const std::uint16_t record = attacker.get(ActorWord::Stats);
    combat::HitContext context;
    context.target_is_partner = (target ^ kPartyToggle) == r16(kControlled);
    context.attacker_in_party = record == kBoyRecord || record == kDogRecord;
    context.monster_penalty = (r16(kHitFlags) & 0x0020) != 0;
    const std::uint16_t threshold = tables_->hit_threshold(stats(r16(target + at(ActorWord::Stats))).evade,
                                                           combat::hit_chance(stats(record), context));
    if (combat::roll_hit(threshold, *this)) return true;
    const std::size_t flags = target + at(ActorWord::Flags);
    w16(flags, r16(flags) | combat::kHitMissed);
    return false;
}

// $8FC002, $8FC068, $8FC114: Roll damage and record it on the target.
void Fight::wound(const Blow& blow, const ActorBlock& attacker, std::uint16_t target, std::uint16_t strength,
                  bool sting) {
    const std::uint16_t defense = stats(r16(target + at(ActorWord::Stats))).defense;
    const std::uint16_t damage = combat::roll_damage(strength, defense, *this);
    const std::size_t flags = target + at(ActorWord::Flags);
    const std::uint16_t state = r16(target + at(ActorWord::State)), flags14 = r16(target + at(ActorWord::Flags14));
    combat::DamageEntry entry =
        sting ? combat::enter_sting(damage, state, flags14) : combat::enter_damage(damage, state, flags14, r16(flags));
    if (forces_max_damage(blow.attacker, target, entry)) entry.amount = combat::kMaxDamage;
    enter(target, entry);
    notice(blow.attacker, attacker.get(ActorWord::Stats), target);
}

bool Fight::forces_max_damage(std::uint16_t attacker, std::uint16_t target, const combat::DamageEntry& entry) const {
    return damage_cheat_ == DamageCheat::On && (attacker == kBoy || attacker == kDog) && target < kBoy &&
           (entry.flags & combat::kHitPending) != 0;
}

void Fight::enter(std::uint16_t target, const combat::DamageEntry& entry) {
    const std::size_t flags = target + at(ActorWord::Flags), pending = target + at(kPending);
    w16(kLastDamage, entry.amount);
    w16(flags, r16(flags) | entry.flags);
    w16(pending, wrap16(r16(pending) + entry.amount));
}

std::uint16_t Fight::enchant(std::uint16_t target, std::uint16_t strength, std::uint16_t caster) {
    const std::uint16_t resistance = stats(r16(target + at(ActorWord::Stats))).resistance;
    std::uint16_t damage = wrap16(strength - resistance);
    if (target < kBoy) {  // 64ths, with the signed multiplier of the console
        const auto part = static_cast<std::int8_t>(0x40 - resistance);
        damage = wrap16((static_cast<std::int16_t>(wrap16(4 * strength)) * part) >> 8);
    }
    if (cmp_negative(damage, 1)) damage = 1;
    if (!cmp_negative(damage, combat::kMaxDamage)) damage = combat::kMaxDamage;
    auto entry = combat::enter_damage(damage, r16(target + at(ActorWord::State)), r16(target + at(ActorWord::Flags14)),
                                      r16(target + at(ActorWord::Flags)));
    if (forces_max_damage(caster, target, entry)) {
        damage = combat::kMaxDamage;
        entry.amount = damage;
    }
    enter(target, entry);
    return damage;
}

void Fight::hurt(std::uint16_t target, const ScriptDamage& damage) {
    std::uint16_t amount = damage.amount;
    if (damage.defended) amount = combat::roll_damage(amount, stats(r16(target + at(ActorWord::Stats))).defense, *this);
    const std::size_t flags = target + at(ActorWord::Flags), pending = target + at(kPending);
    w16(pending, wrap16(r16(pending) + amount));
    w16(flags, r16(flags) | combat::kHitPending | (damage.number ? combat::kHitNumber : 0) |
                   (damage.reacts ? combat::kHitReaction : 0));
}

// $8FC114: A hit target identifies the attacker. Monsters of the same kind also target that attacker.
void Fight::notice(std::uint16_t attacker, std::uint16_t attacker_record, std::uint16_t target) {
    w16(target + at(ActorWord::Target), attacker);
    w16(target + at(ActorWord::Partner), attacker);
    const bool monster = target < kBoy;
    w16(kBoy + at(ActorWord::Target), monster ? target : attacker);
    w16(kDog + at(ActorWord::Target), monster ? target : attacker);
    if (!monster) return;
    const std::uint16_t record = r16(target + at(ActorWord::Stats));
    std::size_t n = 0;
    for (std::uint16_t e = r16(kChain); e != 0 && ++n <= kMaxActors; e = r16(e + at(ActorWord::Next)))
        if (r16(e + at(ActorWord::Stats)) == record && record != attacker_record)
            w16(e + at(ActorWord::Target), attacker);
}

Suffered Fight::suffer(std::uint16_t address, ActorBlock& block, bool immortal) {
    Suffered out;
    combat::Wound w;
    w.hp = block.get(ActorWord::Hp);
    w.damage = block.get(kPending);
    w.flags = block.get(ActorWord::Flags);
    w.speed = block.get(ActorWord::Speed);
    w.state = block.get(ActorWord::State);
    if (w.hp != 0 && (w.flags & combat::kHitDelay) && (block.get(ActorWord::Talk) & kHitScript))
        out.script = block.get(ActorWord::NpcScript);  // $8FC1B0
    combat::WoundResult r = combat::suffer(w);
    // Losing the raptor ambush advances the story (to the village), so God-Mode lets the party fall there.
    if (immortal && address >= kBoy && w.hp != 0 && r.hp == 0 && r16(kBoy + at(ActorWord::NpcScript)) != kStoryDefeat) {
        r.hp = 1;
        out.spared = true;
    }
    block.set(ActorWord::Hp, r.hp);
    block.set(kPending, r.damage);
    block.set(ActorWord::Flags, r.flags);
    if (r.number) show_number(wram_, w.damage, kDamageColor, address);
    if (r.applied && address >= kBoy) {
        block.set(ActorWord::LastDamage, w.damage);
        out.hud = block.get(ActorWord::HudSlot) != 0;
    }
    if (!r.react) return out;
    // $8FC225: Face the attacker, with controls disabled and the action taken from the value block.
    if (const std::uint16_t from = block.get(kLastAttacker))
        block.set(ActorWord::Facing, r16(from + at(ActorWord::Facing)) ^ 0x0008);
    block.set(ActorWord::State, (block.get(ActorWord::State) & kStateReactionClear) | kStateAction);
    block.set(ActorWord::Flags, wrap16(block.get(ActorWord::Flags) & ~kFlagsLoop));
    if (address >= kBoy) block.set(ActorWord::Flags14, block.get(ActorWord::Flags14) | kFlags14Hurt);
    block.set(ActorWord::Behaviour, 0);
    out.action = stats(block.get(ActorWord::Stats)).reaction;
    return out;
}

std::uint16_t Fight::evade(std::uint16_t address, ActorBlock& block) {
    block.set(ActorWord::Flags, wrap16(block.get(ActorWord::Flags) & ~combat::kHitMissed));
    const combat::Evasion dodge =
        combat::evasion(block.get(ActorWord::Speed), block.get(ActorWord::Hp), stats(block.get(ActorWord::Stats)));
    if (dodge.miss_sign) show_number(wram_, kMissNumber, kDamageColor, address);
    if (dodge.action == 0) return 0;
    block.set(ActorWord::Behaviour, 0);
    block.set(ActorWord::State, block.get(ActorWord::State) | kStateAction);  // $90811B
    return dodge.action;
}

}  // namespace evermore
