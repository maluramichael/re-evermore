#include "scene/fight.h"

#include <format>

#include "core/bytes.h"
#include "script/memory.h"
#include "script/vm.h"
#include "sprite/actor_word.h"

namespace evermore {
namespace {

constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;
constexpr std::size_t kMaxActors = 256;  // Schutz gegen eine kaputte Kette im Abbild

// WRAM (Bank $7E).
constexpr std::size_t kChain = 0x3DDF, kControlled = 0x0F44;
constexpr std::size_t kAttackKind = 0x0E9C, kShotPower = 0x0E9E, kLastDamage = 0x0EA2;
constexpr std::size_t kWeapon = 0x0ABA, kButtPower = 0x146A, kHitFlags = 0x2262;
constexpr std::size_t kAmmo = 0x2345, kAmmoKind = 0x2349;  // ein Byte je Sorte; gewählte Sorte * 2
constexpr std::uint16_t kRamRecords = 0x2000;              // Werteblöcke darunter liegen im WRAM (Junge, Hund)
constexpr std::uint16_t kBoyRecord = 0x0A26, kDogRecord = 0x0A70;
constexpr std::uint16_t kWeaponBazooka = 0x1A;

// ROM
constexpr std::uint32_t kActionFlags = 0xC40002;  // Kennwort je Eintrag der Aktionstabelle ($C4)
constexpr std::uint32_t kFourWay = 0x90815B;      // $90834F: Blickrichtung auf vier Richtungen
constexpr std::uint16_t kFourWayEntry = 0x4000;

constexpr std::uint16_t kStateAction = 0x0040, kStateReactionClear = 0xDFFE;  // +$10
constexpr std::uint16_t kSpeedStruck = 0x0010, kSpeedReaction = 0x0001;       // +$16
constexpr std::uint16_t kFlags14Charged = 0x0200, kFlags14Hurt = 0x0400;      // +$14
constexpr std::uint16_t kFlagsLoop = 0x0300;                                  // +$12
constexpr std::uint16_t kHitScript = 0x0100, kDeathScript = 0x0200;           // +$68
constexpr std::size_t kMessageRing = 0x0B31, kLootTalk = 0x0EA4, kLootScript = 0x0EAE;
constexpr std::uint16_t kWaitFrames = 20;  // +$38 nach einem Wurf

// Angriffsarten (Sprungtabelle $8FB65F).
constexpr std::uint16_t kKindStrike = 0x00, kKindShot = 0x02, kKindPiercingShot = 0x04, kKindBoyStrike = 0x08,
                        kKindDogStrike = 0x0A;

// Felder des Figurenblocks mit ihrer Bedeutung im Kampf.
constexpr std::size_t at(ActorWord w) {
    return static_cast<std::size_t>(w);
}
constexpr ActorWord kTarget = ActorWord::SpawnArg;      // +$24: auf wen die Figur zielt
constexpr ActorWord kLastAttacker = ActorWord::Timer;   // +$36
constexpr ActorWord kAttackerWait = ActorWord::Timer2;  // +$38
constexpr ActorWord kPending = ActorWord::Field76;      // +$76: anstehender Schaden
constexpr ActorWord kBehaviour = ActorWord::Field78;    // +$78: Zustand der Gegnerlogik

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

std::uint16_t Fight::die(std::uint16_t address, ActorBlock& block) {
    if (block.get(ActorWord::Talk) & kDeathScript) {
        block.set(ActorWord::Talk, wrap16(block.get(ActorWord::Talk) & ~kDeathScript));
        unsupported_ = "Todesskript ($8CD232 aus $9084D7)";
    }
    if (address >= kBoy) {
        unsupported_ = "Tod von Junge oder Hund ($9084E4)";
        return 0;
    }
    const combat::FighterStats monster = stats(block.get(ActorWord::Stats));
    if (monster.experience != 0 || monster.money != 0) unsupported_ = "Erfahrung und Geld ($8F827A, $8F8669)";
    if (!combat::roll_loot(monster, r16(kMessageRing), *this)) return monster.death;
    block.set(ActorWord::Talk, r16(kLootTalk));  // $908580: die Leiche bleibt ansprechbar
    block.set(ActorWord::NpcScript, r16(kLootScript));
    return monster.death_with_loot;
}

std::uint16_t Fight::attack(ActorBlock& block) {
    const combat::AttackChoice choice =
        combat::choose_attack(stats(block.get(ActorWord::Stats)), block.get(ActorWord::Charge));
    if (choice.charged) block.set(ActorWord::Flags14, block.get(ActorWord::Flags14) | kFlags14Charged);
    std::uint16_t action = choice.action;
    if (action == 0) return 0;
    if (combat::costs_ammo(action)) {  // $908323: die Munition sinkt beim Start des Angriffs
        const std::size_t slot = kAmmo + ((r16(kAmmoKind) & 0xFE) >> 1);
        if (wram_[slot] == 0)
            action = combat::kButtStrike;
        else
            --wram_[slot];
    }
    if (rom_.word(kActionFlags + action) & kFourWayEntry)
        block.set(ActorWord::Facing, rom_.word(kFourWay + block.get(ActorWord::Facing)));
    block.set(ActorWord::State, block.get(ActorWord::State) | kStateAction);  // $90811B
    return action;
}

void Fight::strike(std::uint16_t address, ActorBlock& block, const AnimStrike& box) {
    Blow blow;
    blow.attacker = address;
    blow.area.x = wrap16(block.get(ActorWord::X) + box.dx);
    blow.area.y = wrap16(block.get(ActorWord::Y) + box.dy);
    blow.area.width = box.width;
    blow.area.height = box.height;
    blow.area.level = block.get(ActorWord::Level);
    blow.area.z = block.get(ActorWord::Height);
    blow.kind = stats(block.get(ActorWord::Stats)).strike;  // $8FB59C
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

// Die Handler der Angriffsarten; true beendet die Suche nach Zielen.
bool Fight::apply(const Blow& blow, ActorBlock& attacker, std::uint16_t target) {
    const bool projectile = blow.kind == kKindShot || blow.kind == kKindPiercingShot;
    const bool melee = blow.kind == kKindStrike || blow.kind == kKindBoyStrike || blow.kind == kKindDogStrike;
    if (!projectile && !melee) {
        unsupported_ = std::format("Angriffsart ${:02X} ($8FB65F)", blow.kind);
        return false;
    }
    // $8FB98D: ein immunes Ziel bekommt vom Geschoss keinen Wurf und keinen Fehlschlag.
    if (projectile && combat::immune_to_projectiles(stats(r16(target + at(ActorWord::Stats))))) return false;
    if (!roll(blow, attacker, target)) return false;
    const std::uint16_t strength = projectile ? blow.power : power(blow.attacker, attacker);
    if (projectile) w16(kShotPower, strength);
    wound(blow, attacker, target, strength);
    // $8F9714/$8F9787: Waffenübung bei einem tödlichen Treffer; die Bazooka ist ausgenommen.
    const std::uint16_t dealt = r16(kLastDamage);
    const bool kill = dealt != 0 && !cmp_negative(dealt, r16(target + at(ActorWord::Hp)));
    const bool trains = blow.attacker == kBoy ? r16(kWeapon) != kWeaponBazooka : blow.attacker == kDog;
    if (kill && trains && blow.kind != kKindStrike) unsupported_ = "Waffenübung ($8F9714)";
    return blow.kind == kKindShot;
}

// $8FB99B: Trefferwurf; auch ein Fehlschlag sperrt den Angreifer für dieses Ziel 20 Bilder lang.
bool Fight::roll(const Blow& blow, ActorBlock& attacker, std::uint16_t target) {
    attacker.set(ActorWord::Speed, attacker.get(ActorWord::Speed) | kSpeedStruck);
    attacker.set(ActorWord::Flags14, wrap16(attacker.get(ActorWord::Flags14) & ~kFlags14Charged));
    w16(target + at(kLastAttacker), blow.attacker);
    w16(target + at(kAttackerWait), kWaitFrames);
    const std::uint16_t record = attacker.get(ActorWord::Stats);
    combat::HitContext context;
    context.target_is_partner = (target ^ 0x01BE) == r16(kControlled);
    context.attacker_in_party = record == kBoyRecord || record == kDogRecord;
    context.monster_penalty = (r16(kHitFlags) & 0x0020) != 0;
    const std::uint16_t threshold = tables_->hit_threshold(stats(r16(target + at(ActorWord::Stats))).evade,
                                                           combat::hit_chance(stats(record), context));
    if (combat::roll_hit(threshold, *this)) return true;
    const std::size_t flags = target + at(ActorWord::Flags);
    w16(flags, r16(flags) | combat::kHitMissed);
    return false;
}

// $8FC002, $8FC068, $8FC114: Schaden würfeln und beim Ziel eintragen.
void Fight::wound(const Blow& blow, const ActorBlock& attacker, std::uint16_t target, std::uint16_t strength) {
    const std::uint16_t defense = stats(r16(target + at(ActorWord::Stats))).defense;
    const std::uint16_t damage = combat::roll_damage(strength, defense, *this);
    const std::size_t flags = target + at(ActorWord::Flags), pending = target + at(kPending);
    const combat::DamageEntry entry = combat::enter_damage(damage, r16(target + at(ActorWord::State)),
                                                           r16(target + at(ActorWord::Flags14)), r16(flags));
    w16(kLastDamage, entry.amount);
    w16(flags, r16(flags) | entry.flags);
    w16(pending, wrap16(r16(pending) + entry.amount));
    notice(blow.attacker, attacker.get(ActorWord::Stats), target);
}

// $8FC114: wer getroffen ist, kennt den Angreifer; Monster derselben Art nehmen ihn auch ins Ziel.
void Fight::notice(std::uint16_t attacker, std::uint16_t attacker_record, std::uint16_t target) {
    w16(target + at(kTarget), attacker);
    w16(target + at(ActorWord::Partner), attacker);
    const bool monster = target < kBoy;
    w16(kBoy + at(kTarget), monster ? target : attacker);
    w16(kDog + at(kTarget), monster ? target : attacker);
    if (!monster) return;
    const std::uint16_t record = r16(target + at(ActorWord::Stats));
    std::size_t n = 0;
    for (std::uint16_t e = r16(kChain); e != 0 && ++n <= kMaxActors; e = r16(e + at(ActorWord::Next)))
        if (r16(e + at(ActorWord::Stats)) == record && record != attacker_record) w16(e + at(kTarget), attacker);
}

std::uint16_t Fight::suffer(std::uint16_t address, ActorBlock& block) {
    combat::Wound w;
    w.hp = block.get(ActorWord::Hp);
    w.damage = block.get(kPending);
    w.flags = block.get(ActorWord::Flags);
    w.speed = block.get(ActorWord::Speed);
    w.state = block.get(ActorWord::State);
    if (w.hp != 0 && (w.flags & combat::kHitDelay) && (block.get(ActorWord::Talk) & kHitScript))
        unsupported_ = "Treffer-Skript ($8CD232 aus $8FC1B0)";
    const combat::WoundResult r = combat::suffer(w);
    block.set(ActorWord::Hp, r.hp);
    block.set(kPending, r.damage);
    block.set(ActorWord::Flags, r.flags);
    if (r.applied && address >= kBoy) {
        block.set(ActorWord::LastDamage, w.damage);
        if (block.get(ActorWord::HudSlot) != 0) unsupported_ = "HP im HUD ($8F911A)";
    }
    if (r.number) unsupported_ = "Schadenszahl ($90D87B)";
    if (!r.react) return 0;
    // $8FC225: Blick zum Angreifer, ohne Steuerung, Aktion aus dem Werteblock.
    if (const std::uint16_t from = block.get(kLastAttacker))
        block.set(ActorWord::Facing, r16(from + at(ActorWord::Facing)) ^ 0x0008);
    block.set(ActorWord::State, (block.get(ActorWord::State) & kStateReactionClear) | kStateAction);
    block.set(ActorWord::Flags, wrap16(block.get(ActorWord::Flags) & ~kFlagsLoop));
    if (address >= kBoy) block.set(ActorWord::Flags14, block.get(ActorWord::Flags14) | kFlags14Hurt);
    block.set(kBehaviour, 0);
    return stats(block.get(ActorWord::Stats)).reaction;
}

std::uint16_t Fight::evade(ActorBlock& block) {
    block.set(ActorWord::Flags, wrap16(block.get(ActorWord::Flags) & ~combat::kHitMissed));
    if ((block.get(ActorWord::Speed) & kSpeedReaction) || block.get(ActorWord::Hp) == 0) return 0;
    const std::uint16_t action = stats(block.get(ActorWord::Stats)).evasion;
    if (action == 0) {
        unsupported_ = "Anzeige daneben ($90D87B)";
        return 0;
    }
    block.set(kBehaviour, 0);
    block.set(ActorWord::State, block.get(ActorWord::State) | kStateAction);  // $90811B
    return action;
}

}  // namespace evermore
