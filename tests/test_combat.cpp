// Kampfregeln (engine/combat) gegen secret-of-evermore-re docs/combat.md und die Läufe dahinter:
// 1. ohne Spieldaten die Rechnung und ihre Grenzfälle,
// 2. mit ROM die Testvektoren der Spezifikation aus Lauf 2 (gemessene Zufallswörter, keine ROM-Daten),
// 3. mit ROM und Abzügen jeder Treffer- und Schadenswurf der Läufe 2 bis 4 (35 und 21, tools/field/combat_model.py).
// Abzüge: EVERMORE_COMBAT_RUNS, sonst <rom-ordner>/../combat, sonst assets/dumps/combat im Nachbarrepo
// secret-of-evermore-re. Der Zufall ist überall script::random_step auf einem kleinen Speicher.
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "combat/data.h"
#include "combat/party_values.h"
#include "combat/rules.h"
#include "core/bytes.h"
#include "core/item_tables.h"
#include "scene/party.h"
#include "script/memory.h"
#include "script/vm.h"
#include "support.h"

using namespace evermore;
using namespace evermore::combat;
using evermore::test::check;
using evermore::test::skip;

namespace {

using Words = std::array<std::uint16_t, 4>;  // $0133, $0135, $0137, $0139

// Ein Zug ab gesetzten Wörtern; merkt sich Zahl, Übertrag und Ergebnis.
class OracleRandom final : public RandomSource {
public:
    explicit OracleRandom(const Words& words = {}) : mem_(script::kRng + 8) { set(words); }
    void set(const Words& words) {
        for (std::size_t i = 0; i < words.size(); ++i) write_u16(mem_, script::kRng + 2 * i, words[i]);
    }
    std::uint16_t draw(bool carry) override {
        ++draws;
        last_carry = carry;
        last = script::random_step(mem_, carry);
        return last;
    }
    Words words() const {
        Words w{};
        for (std::size_t i = 0; i < w.size(); ++i) w[i] = read_u16(mem_, script::kRng + 2 * i);
        return w;
    }

    int draws = 0;
    bool last_carry = false;
    std::uint16_t last = 0;

private:
    std::vector<std::uint8_t> mem_;
};

// Ein Zug, der einen festen Wert liefert.
class FixedRandom final : public RandomSource {
public:
    explicit FixedRandom(std::uint16_t value) : value_(value) {}
    std::uint16_t draw(bool carry) override {
        ++draws;
        last_carry = carry;
        return value_;
    }

    int draws = 0;
    bool last_carry = false;

private:
    std::uint16_t value_;
};

void check_hit_rules() {
    FighterStats monster;
    monster.hit = 20;
    check(hit_chance(monster, {}) == 20, "Trefferzahl: +$21 + 1, auf Vierer abgerundet");
    check(hit_chance(monster, {false, false, true}) == 8, "Trefferzahl: -10 für Monster mit $2262 Bit 5");
    check(hit_chance(monster, {false, true, true}) == 20, "Trefferzahl: kein Abzug für die Gruppe");
    check(hit_chance(monster, {true, false, false}) == 20, "Partnerabzug nur mit +$07 Bit 1");
    monster.flags = 0x0002;
    check(hit_chance(monster, {true, false, false}) == 0, "Partnerabzug: 20 - 29 wird 0");
    monster.hit = 49;
    check(hit_chance(monster, {true, false, false}) == 20, "Partnerabzug: 49 - 29 = 20");
    monster.hit = 48;
    check(hit_chance(monster, {true, false, false}) == 16, "Partnerabzug: 48 - 29 = 19, abgerundet 16");
    monster.hit = 500;
    check(hit_chance(monster, {}) == 100, "Trefferzahl höchstens 100");
    check(!immune_to_projectiles(monster), "ohne +$07 Bit 4 treffen Geschosse");
    monster.flags = 0x0010;
    check(immune_to_projectiles(monster), "+$07 Bit 4: immun gegen Geschosse");

    FixedRandom none(0);
    check(!roll_hit(0, none) && none.draws == 0, "Schwelle 0: daneben ohne Zufallszug");
    FixedRandom top(0xFFFF);
    check(roll_hit(0x8000, top) && top.draws == 1 && !top.last_carry, "Schwelle $8000 trifft immer, Übertrag 0");
    FixedRandom at(0x2B7F);
    check(!roll_hit(0x2B7F, at), "Wert gleich Schwelle ist daneben");
}

void check_power_and_damage() {
    const auto power = [](std::uint16_t charge) { return attack_power({100, charge, false, 0, 0}); };
    check(power(0) == 25 && power(0x1FF) == 25 && power(0x200) == 50 && power(0x3FF) == 50, "Stärke unter $400");
    check(power(0x400) == 100 && power(0x800) == 200 && power(0xC00) == 400, "Stärke ab $400, $800, $C00");
    check(attack_power({200, 0x400, true, 0x1A, 23}) == 23, "Junge mit Bazooka: Kolbenschlag statt Angriff");
    check(attack_power({200, 0x400, false, 0x1A, 23}) == 200, "die Bazooka gilt nur für den Jungen");
    check(attack_power({200, 0x400, true, 0, 23}) == 200, "andere Waffe: Angriff aus dem Werteblock");

    check(damage_base(2, 5) == 1 && damage_base(2, 100) == 1 && damage_base(200, 0) == 200, "Basis mindestens 1");
    FixedRandom low(0);
    check(roll_damage(1, 0, low) == 0 && low.last_carry, "Basis 1 mit r = 0: Schaden 0, Übertrag 1");
    FixedRandom equal(0);
    check(roll_damage(2, 8, equal) == 0 && !equal.last_carry, "Stärke = Verteidigung / 4: Übertrag 0");
    FixedRandom high(0xFFFF);
    check(roll_damage(1250, 0, high) == 1562, "größter Wurf, ohne Deckel");
    FixedRandom wide(0x8006);
    check(roll_damage(0x7FFF, 0, wide) == 1, "der Übertrag des ASL ($8FC029) geht in die Addition ein");

    const DamageEntry capped = enter_damage(1170, 0, 0, 0);
    check(capped.amount == 999 && capped.flags == 0x0438, "Eintrag: höchstens 999");
    check(enter_damage(1170, 0, 0, 0x2000).amount == 585, "Eintrag: halbiert vor dem Deckel");
    const DamageEntry blocked = enter_damage(10, 0, 0x0002, 0);
    check(blocked.amount == 0 && blocked.flags == 0x0080, "Eintrag: geblockt");
    check(enter_damage(10, 0x4000, 0, 0).flags == 0 && enter_damage(10, 0, 0x0100, 0).amount == 0,
          "Eintrag: unverwundbar nach +$10 und +$14");
}

void check_rewards() {
    FighterStats monster;
    monster.loot_chance = 8;
    FixedRandom six(6), eighty_five(85), high_bits(0x0F86);
    check(roll_loot(monster, 0, six) && !six.last_carry, "Beutewert 6 unter 8: Beute");
    check(!roll_loot(monster, 0, eighty_five), "Beutewert 85: keine Beute");
    check(roll_loot(monster, 0, high_bits), "Beute: nur die unteren 7 Bit");
    monster.money = 499;
    roll_loot(monster, 0x18, six);
    check(!six.last_carry, "Beute: unter 500 Geld Übertrag 0");
    monster.money = 500;
    roll_loot(monster, 0x15, six);
    check(!six.last_carry, "Beute: ab 500 Geld Übertrag 0 vor dem Ende des Meldungsrings");
    roll_loot(monster, 0x18, six);
    check(six.last_carry, "Beute: ab 500 Geld Übertrag 1 am Ende des Meldungsrings");
    check(add_money(0x0000FFFF, 2) == 0x00010001, "Geld mit Übertrag ins obere Wort");

    check(experience_recipients(0, 10).boy && experience_recipients(0, 10).dog, "beide bekommen Erfahrung");
    check(!experience_recipients(0x0002, 10).boy && experience_recipients(0x0002, 10).dog, "$2261 Bit 1: Junge");
    check(!experience_recipients(0x0001, 10).dog && !experience_recipients(0, 0).dog, "Hund: Bit 0 oder ohne HP");

    const ExperienceGain under = gain_experience(PartyMember::Boy, {10, 1, 30}, 19);
    check(under.total == 29 && !under.level_up, "unter der Grenze kein Aufstieg");
    check(gain_experience(PartyMember::Boy, {10, 1, 30}, 20).level_up, "Grenze erreicht: Aufstieg");
    check(gain_experience(PartyMember::Boy, {10, 99, 30}, 20).total == 10, "Stufe 99: nichts mehr");
    check(gain_experience(PartyMember::Dog, {0xFFFF, 5, 0x20000}, 1).total == 0x10000, "32 Bit");
    check(gain_experience(PartyMember::Boy, {0, 5, 0x1000}, 0x9000).level_up, "Junge: unteres Wort ohne Vorzeichen");
    check(!gain_experience(PartyMember::Dog, {0, 5, 0x1000}, 0x9000).level_up, "Hund: unteres Wort mit Vorzeichen");
}

void check_attack_rules() {
    FighterStats boy;
    boy.attacks = {kButtStrike, 0x480A, 0x480A, 0x480A};
    check(choose_attack(boy, 0x3FF).action == kButtStrike && choose_attack(boy, 0x400).action == 0x480A,
          "unter voller Ladung der Kolbenschlag, voll der Schuss");
    check(!choose_attack(boy, 0x7FF).charged && choose_attack(boy, 0x800).charged, "ab $800 als geladen markiert");
    check(costs_ammo(0x480A) && costs_ammo(0x4839) && !costs_ammo(0x483A) && !costs_ammo(kButtStrike),
          "nur die Schüsse $480A-$4839 kosten Munition");
    check(load_ammo(0x480A, 3).ammo == 2 && load_ammo(0x480A, 0).action == kButtStrike &&
              load_ammo(kButtStrike, 0).ammo == 0,
          "ein Stück je Schuss, ohne Munition der Kolbenschlag");
    const AttackKind shot = attack_kind(0x02).value_or(AttackKind{});
    const AttackKind pierce = attack_kind(0x04).value_or(AttackKind{});
    check(shot.spent_on_hit && pierce.projectile && !pierce.spent_on_hit && attack_kind(0x00).has_value() &&
              !attack_kind(0x06),
          "Geschoss verbraucht, durchschlagendes nicht, Art $06 ohne Nachbau");
    PracticeHit hit{true, false, 0x02, 10, 10};
    check(trains_weapon(hit), "tödlicher Treffer des Jungen übt");
    hit.target_hp = 11;
    check(!trains_weapon(hit), "nicht tödlich: keine Übung");
    hit = {true, false, 0x1A, 10, 10};
    check(!trains_weapon(hit), "die Bazooka übt nicht");
    check(practise(0x01FC, true) == 0x0200 && practise(0x0200, true) == 0x0202 && practise(0x0010, false) == 0x0012 &&
              practise(0x0300, true) == 0x0300,
          "Übung: Junge um 4 bis $200, sonst um 2, ab $300 nichts");
    check(practice_level_up(0x00FE, 0x0102) && !practice_level_up(0x0100, 0x0104), "neue Stufe je oberes Byte");
    check(attack_kind(0x0E).value_or(AttackKind{}).sting && enter_sting(7, 0, 0).flags == 0x0418 &&
              enter_sting(7, 0, 0x0002).amount == 7 && enter_sting(7, 0x4000, 0).amount == 0 &&
              enter_sting(7, 0, 0x0100).amount == 0,
          "Stich: Schaden ohne Reaktion, auch gegen Blocken");
    FighterStats target;
    check(evasion(0, 5, target).miss_sign && !evasion(1, 5, target).miss_sign && !evasion(0, 0, target).miss_sign,
          "ohne Ausweichaktion die Anzeige, nicht während einer Reaktion oder ohne HP");
}

// Maße aus dem Kampf: Trefferkasten 16 x 16 eines Geschosses gegen einen Guardbot mit Radius 10.
void check_strike_area() {
    const StrikeSide boy{0x0104, false}, robot{0x0100, true};
    const StrikeArea area{200, 116, 16, 16, 0x40, 0xD0};
    StrikeTarget t;
    t.state = 0x0100;
    t.hp = 30;
    t.x = 200;
    t.y = 116;
    t.dy = 0xFFF0;  // Versatz -16 nach dem Skriptanfang: Körpermitte auf der Fußzeile
    t.radius = 10;
    check(strikes(boy, area, t), "Junge trifft den Roboter in der Mitte des Kastens");
    check(!strikes(robot, area, t), "Monster treffen keine Monster");
    StrikeTarget side = t;
    side.x = 217;
    check(strikes(boy, area, side), "2 * (17 - 10) < 16");
    side.x = 218;
    check(!strikes(boy, area, side), "2 * (18 - 10) = 16 liegt außerhalb");
    StrikeTarget held = t;
    held.state |= 0x0020;
    check(strikes(boy, area, held), "der Junge trifft auch vom Skript gehaltene Monster");
    StrikeTarget waits = t;
    waits.attacker_waits = true;
    StrikeTarget gone = t;
    gone.hp = 0;
    check(!strikes(boy, area, waits) && !strikes(boy, area, gone), "kein Ziel nach dem Wurf und ohne HP");
}

void check_suffering() {
    // Der Treffer vom Bild 21419: erst fällt der Verzug, im nächsten Durchlauf sinken die HP.
    const WoundResult first = suffer({30, 1, 0x0438, 0x0004, 0x0104});
    check(first.hp == 30 && first.flags == 0x0038 && !first.applied && !first.react, "ein Durchlauf Verzug");
    const WoundResult second = suffer({30, 1, first.flags, 0x0004, 0x0104});
    check(second.hp == 29 && second.damage == 0 && second.flags == 0 && second.react && second.number,
          "dann Schaden, Zahl und Reaktion");
    const WoundResult again = suffer({26, 3, 0x0038, 0x0001, 0x0140});
    check(again.hp == 23 && !again.react, "zweiter Treffer während der Reaktion startet keine neue");
    const WoundResult fall = suffer({2, 4, 0x0038, 0x0001, 0x0140});
    check(fall.hp == 0 && fall.react, "wer fällt, reagiert immer");
    check(suffer({0, 5, 0x0438, 0, 0}).damage == 0, "ohne HP verfällt der Schaden");
}

// --- Testvektoren der Spezifikation ------------------------------------------------------------------------------

constexpr std::uint16_t kGuardbotRecord = 0xCA20;  // $8E:CA20

// Werte des Jungen mit Bazooka (WRAM-Block $0A26 in Lauf 2) und Stärke seines Kolbenschlags ($146A).
constexpr FighterStats kBoy{0, 200, 5, 34, 30, 0, 0, 0};
constexpr std::uint16_t kButtPower = 23;

struct HitVector {
    int frame;
    bool boy_attacks;
    Words words;
    std::uint16_t threshold, value;
    bool hit;
};

constexpr HitVector kHits[] = {
    {20588, false, {0x6BE6, 0xA5F4, 0x409E, 0x7613}, 0x2B7F, 0x69E9, false},
    {21320, false, {0x4863, 0xEE7D, 0x6C83, 0xDCCB}, 0x2B7F, 0x38DC, false},
    {21419, false, {0x400C, 0xF7B9, 0xC08B, 0x8948}, 0x2B7F, 0x0A65, true},
    {21532, false, {0xDCE9, 0x915B, 0x0D8F, 0x5784}, 0x2B7F, 0x7A3A, false},
    {21579, true, {0x114D, 0x0593, 0xA248, 0x16F4}, 0x8000, 0x5615, true},
    {21787, false, {0x8BA5, 0x7D35, 0x8281, 0x2F9A}, 0x2B7F, 0x73B6, false},
    {21946, true, {0x65F0, 0x74D2, 0xB312, 0x67D5}, 0x8000, 0x105D, true},
    {21986, true, {0x18D8, 0x23F4, 0x1D2D, 0x2EB5}, 0x8000, 0x330E, true},
    {21995, false, {0xEF91, 0xA8D6, 0x08D8, 0x70DD}, 0x2B7F, 0x69B6, false},
    {22026, true, {0xCA63, 0xC0D8, 0xE38A, 0x0F98}, 0x8000, 0x74D3, true},
    {22066, true, {0xDCDA, 0x570B, 0x0942, 0xBE40}, 0x8000, 0x0D43, true},
    {22091, false, {0x7E79, 0xA1B2, 0x7043, 0x4D6C}, 0x2B7F, 0x397E, false},
    {22146, true, {0x791D, 0xC6E3, 0xBB0B, 0x92AC}, 0x8000, 0x5E79, true},
    {22186, true, {0x727E, 0x1B34, 0xACE3, 0xC7BC}, 0x8000, 0x0FAA, true},
    {22226, true, {0x6D98, 0x5DA4, 0xF45E, 0x1EF7}, 0x8000, 0x76C3, true},
};

// Wer die Stärke liefert: das Geschoss der Bazooka, ihr Kolbenschlag oder der Schuss des Guardbots.
enum class Blow { Shot, Butt, Robot };

struct DamageVector {
    int frame;
    Blow blow;
    std::uint16_t charge;
    Words words;
    std::uint16_t base, damage;
};

constexpr DamageVector kDamages[] = {
    {21419, Blow::Robot, 0x400, {0x8A65, 0xB09B, 0xC126, 0x0A4A}, 1, 1},
    {21579, Blow::Shot, 0x400, {0x5615, 0x6106, 0x55DE, 0x337B}, 200, 195},
    {21946, Blow::Butt, 0x096, {0x105D, 0xB5BC, 0xCC16, 0x447C}, 5, 4},
    {21986, Blow::Butt, 0x096, {0xB30E, 0x9B1A, 0x5332, 0x815E}, 5, 3},
    {22026, Blow::Butt, 0x0AA, {0x74D3, 0x132C, 0x9178, 0xE009}, 5, 5},
    {22066, Blow::Butt, 0x096, {0x8D43, 0x9D76, 0xEF60, 0xD38D}, 5, 4},
    {22146, Blow::Butt, 0x226, {0xDE79, 0x7CFF, 0xEF36, 0xEC3C}, 11, 8},
    {22186, Blow::Butt, 0x096, {0x8FAA, 0x02B1, 0xCC47, 0xAAAD}, 5, 4},
    {22226, Blow::Butt, 0x096, {0x76C3, 0x11A0, 0x5655, 0x9B92}, 5, 4},
};

void check_hit_vector(const CombatRom& rom, const FighterStats& robot, const HitVector& v) {
    const FighterStats& attacker = v.boy_attacks ? kBoy : robot;
    const FighterStats& target = v.boy_attacks ? robot : kBoy;
    const HitContext context{false, v.boy_attacks, false};
    const std::uint16_t threshold = rom.hit_threshold(target.evade, hit_chance(attacker, context));
    OracleRandom random(v.words);
    const bool hit = roll_hit(threshold, random);
    check(threshold == v.threshold && hit == v.hit && (random.last & 0x7FFF) == v.value && !random.last_carry,
          "Trefferwurf Bild " + std::to_string(v.frame));
}

void check_damage_vector(const FighterStats& robot, const DamageVector& v) {
    const bool boy = v.blow != Blow::Robot;
    const FighterStats& attacker = boy ? kBoy : robot;
    const std::uint16_t defense = boy ? robot.defense : kBoy.defense;
    const std::uint16_t power = v.blow == Blow::Shot
                                    ? attacker.attack
                                    : attack_power({attacker.attack, v.charge, boy, std::uint16_t{0x1A}, kButtPower});
    OracleRandom random(v.words);
    const std::uint16_t damage = roll_damage(power, defense, random);
    check(damage_base(power, defense) == v.base && damage == v.damage && random.last_carry,
          "Schadenswurf Bild " + std::to_string(v.frame) + ": " + std::to_string(damage));
}

void check_loot_vector(const FighterStats& robot, const Words& words, int value, bool loot) {
    OracleRandom random(words);
    const bool got = roll_loot(robot, 0, random);
    check(got == loot && (random.last & 0x7F) == value && !random.last_carry,
          "Beutewurf mit Wert " + std::to_string(value));
}

// --- Läufe --------------------------------------------------------------------------------------------------------

// frames.bin von tools/mesen/combat_watch.lua: je Bild die Nummer (32 Bit) und diese WRAM-Bereiche (CMB_DUMP).
constexpr std::pair<std::uint32_t, std::uint32_t> kDumped[] = {
    {0x0000, 0x01FF}, {0x0A00, 0x0BFF}, {0x0E00, 0x0FFF}, {0x2200, 0x29FF},
    {0x3364, 0x3DE4}, {0x3DE5, 0x4E88}, {0x4E89, 0x50A6}, {0x6387, 0x66FF},
};

struct Event {  // Zeile aus events.txt
    int frame = 0;
    std::string pc;
    std::uint16_t a = 0, y = 0, attacker = 0 /* $4C */, dp12 = 0, ea2 = 0;
};

struct Draw {  // Zeile aus rng.txt: Zustand vor einem Zug
    bool carry = false;
    Words words{};
};

std::uint16_t hex16(const std::string& text) {
    return static_cast<std::uint16_t>(std::stoul(text, nullptr, 16));
}

std::vector<std::string> fields_of(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    for (std::string f; in >> f;) out.push_back(f);
    return out;
}

class CombatRun {
public:
    explicit CombatRun(const std::filesystem::path& dir) {
        load_frames(dir / "frames.bin");
        load_events(dir / "events.txt");
        load_draws(dir / "rng.txt");
    }
    // n Byte WRAM ab addr am Ende von Bild frame.
    Bytes bytes(int frame, std::uint32_t addr, std::size_t n) const {
        std::size_t at = 0;
        for (const auto& [lo, hi] : kDumped) {
            if (addr >= lo && addr <= hi) return Bytes(frames_.at(frame)).subspan(at + addr - lo, n);
            at += hi - lo + 1;
        }
        throw std::runtime_error("WRAM-Adresse nicht im Abzug: " + std::to_string(addr));
    }
    std::uint16_t word(int frame, std::uint32_t addr) const { return read_u16(bytes(frame, addr, 2), 0); }
    // Der nächste noch nicht benutzte Zug dieses Aufrufers in diesem Bild.
    Draw next_draw(int frame, const std::string& caller) {
        const auto key = std::make_pair(frame, caller);
        return draws_.at(key).at(used_[key]++);
    }
    const std::vector<Event>& events() const { return events_; }

private:
    void load_frames(const std::filesystem::path& path) {
        std::size_t size = 0;
        for (const auto& [lo, hi] : kDumped) size += hi - lo + 1;
        std::vector<std::uint8_t> data;
        if (!evermore::test::read_file(path, data)) return;
        for (std::size_t at = 0; at + 4 + size <= data.size(); at += 4 + size) {
            const int frame = static_cast<int>(peek_u32(data, at));
            frames_[frame].assign(data.begin() + static_cast<std::ptrdiff_t>(at + 4),
                                  data.begin() + static_cast<std::ptrdiff_t>(at + 4 + size));
        }
    }
    // "<Bild> <pc> a= x= y= c= $4C $02 $12 $3E $40 $42 $44 $46 $48 $4A $0EA2"
    void load_events(const std::filesystem::path& path) {
        std::ifstream in(path);
        for (std::string line; evermore::test::read_line(in, line);) {
            const auto f = fields_of(line);
            if (f.size() < 17) continue;
            events_.push_back({std::stoi(f[0]), f[1], hex16(f[2].substr(2)), hex16(f[4].substr(2)), hex16(f[6]),
                               hex16(f[8]), hex16(f[16])});
        }
    }
    // "<Bild> <Aufrufer> c=<Übertrag> <$0133> <$0135> <$0137> <$0139> s=..."
    void load_draws(const std::filesystem::path& path) {
        std::ifstream in(path);
        for (std::string line; evermore::test::read_line(in, line);) {
            const auto f = fields_of(line);
            if (f.size() < 7) continue;
            draws_[{std::stoi(f[0]), f[1]}].push_back(
                {f[2] == "c=1", {hex16(f[3]), hex16(f[4]), hex16(f[5]), hex16(f[6])}});
        }
    }

    std::map<int, std::vector<std::uint8_t>> frames_;
    std::vector<Event> events_;
    std::map<std::pair<int, std::string>, std::vector<Draw>> draws_;
    std::map<std::pair<int, std::string>, std::size_t> used_;
};

// Spielt die Ereignisse eines Laufs nach und zählt Abweichungen.
class Replay {
public:
    Replay(const CombatRom& rom, CombatRun& run, std::string name) : rom_(rom), run_(run), name_(std::move(name)) {}

    void play() {
        const auto& events = run_.events();
        for (std::size_t i = 0; i < events.size(); ++i) {
            const Event& e = events[i];
            if (e.pc == "8FB99B") threshold_ = threshold_of(e);
            if (e.pc == "8FBA2C") expect(e.a == threshold_, e, "Schwelle");
            if (e.pc == "8FBA37" || e.pc == "8FBA39") hit_roll(e);
            if (e.pc == "8FC021") strength(e);
            if (e.pc == "8FC02E") damage_roll(e);
            if (e.pc == "8FC068" && i + 1 < events.size()) entry(e, events[i + 1]);
        }
    }

    int hits = 0, damages = 0, entries = 0, mismatches = 0;

private:
    void expect(bool ok, const Event& e, const char* what) {
        if (ok) return;
        ++mismatches;
        std::printf("     %s Bild %d: %s weicht ab\n", name_.c_str(), e.frame, what);
    }
    std::uint16_t record_of(int frame, std::uint16_t figure) const { return run_.word(frame - 1, figure + 0x60u); }
    FighterStats stats(int frame, std::uint16_t figure) const {
        const std::uint16_t record = record_of(frame, figure);
        if (const auto monster = rom_.monster_stats(record)) return *monster;
        return parse_fighter_stats(run_.bytes(frame - 1, record, kStatsSize));
    }
    std::uint16_t threshold_of(const Event& e) const {
        const std::uint16_t record = record_of(e.frame, e.attacker);
        const HitContext context{(e.y ^ 0x01BE) == run_.word(e.frame, 0x0F44), record == 0x0A26 || record == 0x0A70,
                                 (run_.word(e.frame, 0x2262) & 0x20) != 0};
        return rom_.hit_threshold(stats(e.frame, e.y).evade, hit_chance(stats(e.frame, e.attacker), context));
    }
    OracleRandom random_for(const Event& e, const char* caller, bool& carry) {
        const Draw draw = run_.next_draw(e.frame, caller);
        carry = draw.carry;
        return OracleRandom(draw.words);
    }
    void hit_roll(const Event& e) {
        ++hits;
        OracleRandom random;
        bool carry = false;
        if (threshold_ != 0) random = random_for(e, "8FBA2C", carry);
        const bool hit = roll_hit(threshold_, random);
        expect(hit == (e.pc == "8FBA37"), e, "Treffer");
        if (threshold_ == 0) return expect(random.draws == 0, e, "kein Zug bei Schwelle 0");
        expect((random.last & 0x7FFF) == e.a && random.last_carry == carry, e, "Trefferwert");
    }
    // Stärke aus dem Zustand: der Junge schießt nur mit voller Ladung, darunter ist es der Kolbenschlag.
    void strength(const Event& e) {
        const FighterStats attacker = stats(e.frame, e.attacker);
        const std::uint16_t charge = run_.word(e.frame - 1, e.attacker + 0x2Eu);
        const bool boy = e.attacker == 0x4E89;
        // $146A liegt nicht im Abzug; Lauf 4 setzt ihn bis Bild 22000 von außen auf 5000 (CMB_POKE).
        const std::uint16_t butt = name_ == "run4" && e.frame < 22000 ? std::uint16_t{5000} : kButtPower;
        power_ = boy && charge >= 0x400
                     ? attacker.attack
                     : attack_power({attacker.attack, charge, boy, run_.word(e.frame, 0x0ABA), butt});
        defense_ = stats(e.frame, e.y).defense;
        expect(damage_base(power_, defense_) == e.dp12, e, "Stärke und Basis");
    }
    void damage_roll(const Event& e) {
        ++damages;
        bool carry = false;
        OracleRandom random = random_for(e, "80AD67", carry);
        expect(roll_damage(power_, defense_, random) == e.a && random.last_carry == carry, e, "Schaden");
    }
    // $0EA2 des nächsten Ereignisses ist der eingetragene Schaden.
    void entry(const Event& e, const Event& next) {
        ++entries;
        const auto field = [&](unsigned at) { return run_.word(e.frame - 1, e.y + at); };
        expect(enter_damage(e.a, field(0x10), field(0x14), field(0x12)).amount == next.ea2, e, "Eintrag");
    }

    const CombatRom& rom_;
    CombatRun& run_;
    std::string name_;
    std::uint16_t threshold_ = 0, power_ = 0, defense_ = 0;
};

std::filesystem::path combat_runs_dir(const std::string& rom_dir) {
    auto dir = evermore::test::dump_dir(rom_dir, "EVERMORE_COMBAT_RUNS", "combat");
    std::error_code ec;
    if (std::filesystem::exists(dir, ec)) return dir;
    // <projekte>/re-evermore/.local/roms -> <projekte>/secret-of-evermore-re/assets/dumps/combat
    const auto repos = std::filesystem::absolute(rom_dir, ec).parent_path().parent_path().parent_path();
    return repos / "secret-of-evermore-re" / "assets" / "dumps" / "combat";
}

}  // namespace

EVERMORE_TEST(combat_rules_arithmetic) {
    check_hit_rules();
    check_power_and_damage();
    check_rewards();
    check_attack_rules();
    check_strike_area();
    check_suffering();
    const std::vector<std::uint8_t> short_rom(0x100000);
    bool threw = false;
    try {
        const CombatRom rom(short_rom);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    check(threw, "zu kurze ROM wirft an der Extraktionsgrenze");
}

EVERMORE_TEST_DATA(combat_spec_vectors) {
    const auto bytes = evermore::test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const CombatRom rom(bytes);
    check(!rom.monster_stats(0x0A26) && !rom.monster_stats(0x7FFF), "unter $8000 liegt kein Block in der ROM");
    const auto record = rom.monster_stats(kGuardbotRecord);
    if (!record) return check(false, "Guardbot: Werteblock in der ROM");
    const FighterStats& robot = *record;
    check(robot.attack == 2 && robot.defense == 0 && robot.evade == 0 && robot.hit == 20 && robot.flags == 0,
          "Guardbot: Kampfwerte aus der ROM");
    check(robot.experience == 0 && robot.money == 0 && robot.loot_chance == 8, "Guardbot: Erfahrung, Geld, Beute");
    for (const HitVector& v : kHits) check_hit_vector(rom, robot, v);
    for (const DamageVector& v : kDamages) check_damage_vector(robot, v);
    // Der Schadenswurf zieht direkt nach dem Trefferwurf: dessen Zustand danach ist der des Schadenswurfs.
    OracleRandom chain(kHits[2].words);
    roll_hit(kHits[2].threshold, chain);
    check(chain.words() == kDamages[0].words, "Zufallsfolge Treffer -> Schaden in Bild 21419");
    // Zustände vor den Zügen $908575 aus rng.txt von Lauf 2, Bilder 21581 und 22228.
    check_loot_vector(robot, {0x2034, 0xFE96, 0x7DF0, 0xBF42}, 6, true);
    check_loot_vector(robot, {0x35AE, 0xB0B1, 0xCF06, 0xD1E2}, 85, false);
}

// $8F8388 und $8F855D: die Sätze an den Prüfpunkten 21 (Stufe 1 mit der ersten Waffe), 52 (ohne Waffe) und 75
// (Bazooka mit Thunder Ball) des Slice-Orakels.
EVERMORE_TEST_DATA(combat_party_values) {
    const auto bytes = evermore::test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const CombatRom rom(bytes);
    PartyGear gear;
    gear.level = 1;
    const auto is = [](const PartyValues& v, std::array<std::uint16_t, 6> want) {
        return std::array<std::uint16_t, 6>{v.max_hp, v.attack, v.defense, v.magic_defense, v.evade, v.hit} == want;
    };
    gear.weapon = 2;
    check(is(party_values(PartyMember::Boy, gear, rom), {30, 17, 5, 5, 34, 30}), "Junge mit der ersten Waffe");
    gear.weapon = 0;
    const PartyValues bare = party_values(PartyMember::Boy, gear, rom);
    check(is(bare, {30, 5, 5, 5, 34, 30}) && !bare.butt_power, "Junge ohne Waffe");
    gear.weapon = 0x1A;
    gear.flags2261 = 0x0001;
    const PartyValues bazooka = party_values(PartyMember::Boy, gear, rom);
    check(is(bazooka, {30, 200, 5, 5, 34, 30}) && bazooka.butt_power == 23, "Bazooka: Angriff 200, Kolbenschlag 23");
    PartyGear dog;
    dog.level = 1;
    dog.dog_collar = 2;
    check(is(party_values(PartyMember::Dog, dog, rom), {36, 17, 10, 4, 38, 33}), "Hund");
}

// $8F8310: eine Stufe mehr, die nächste Grenze aus der Tabelle, volle HP nach neuem Höchstmaß.
EVERMORE_TEST_DATA(combat_level_up) {
    const auto bytes = evermore::test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const CombatRom rom(bytes);
    std::vector<std::uint8_t> wram(0x20000);
    write_u16(wram, 0x0A50, 1);
    write_u16(wram, script::kBoyEntity + 0x2Au, 5);
    level_up(wram, rom, PartyMember::Boy);
    PartyGear gear;
    gear.level = 2;
    const std::uint16_t max = party_values(PartyMember::Boy, gear, rom).max_hp;
    check(peek_u16(wram, 0x0A50) == 2 && max > 30, "Stufe 2 mit mehr HP");
    check(peek_u16(wram, 0x0A35) == max && peek_u16(wram, script::kBoyEntity + 0x2Au) == max, "volle HP");
    check(peek_u16(wram, script::kBoyEntity + 0x94u) == rom.word(0x8C8F6Bu), "Grenze der Stufe 2");

    // The dog has tables of its own ($8F84E5).
    write_u16(wram, 0x0A9A, 1);
    write_u16(wram, script::kDogEntity + 0x2Au, 5);
    level_up(wram, rom, PartyMember::Dog);
    const std::uint16_t dog_max = party_values(PartyMember::Dog, gear, rom).max_hp;
    check(peek_u16(wram, 0x0A9A) == 2 && peek_u16(wram, script::kDogEntity + 0x2Au) == dog_max && dog_max > 5,
          "Hund: Stufe 2, volle HP");
    check(peek_u16(wram, script::kDogEntity + 0x94u) == rom.word(0x8C9097u), "Hund: Grenze der Stufe 2");
}

// $8F8388: je ein Anhängerbit wählt die zweite Stufentabelle genau eines Werts.
EVERMORE_TEST_DATA(combat_party_charms) {
    const auto bytes = evermore::test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const CombatRom rom(bytes);
    struct Charm {
        std::uint16_t PartyGear::* flags;
        std::uint16_t bit;
        std::uint16_t PartyValues::* value;
        std::uint32_t table;
    };
    constexpr Charm kCharms[] = {{&PartyGear::flags2261, 0x40, &PartyValues::max_hp, 0x8C953C},
                                 {&PartyGear::flags2262, 0x80, &PartyValues::defense, 0x8C961A},
                                 {&PartyGear::flags2262, 0x01, &PartyValues::hit, 0x8C92A2},
                                 {&PartyGear::flags2263, 0x01, &PartyValues::attack, 0x8C96F8},
                                 {&PartyGear::flags2263, 0x02, &PartyValues::evade, 0x8C91C4},
                                 {&PartyGear::flags2263, 0x04, &PartyValues::magic_defense, 0x8C97DA}};
    PartyGear plain;
    plain.level = 9;
    const PartyValues base = party_values(PartyMember::Boy, plain, rom);
    for (const Charm& c : kCharms) {
        PartyGear gear = plain;
        gear.*c.flags = c.bit;
        const std::uint16_t got = party_values(PartyMember::Boy, gear, rom).*c.value;
        check(got == rom.word(c.table + 2u * gear.level) && got != base.*c.value,
              evermore::format("Anhänger für Tabelle ${:06X}: {} statt {}", c.table, got, base.*c.value));
    }
}

// $8F8388 und $8F855D: Rüstungsanhänger, Schwertbonus, Halsband und Deckeln mit Vorzeichen ($8F841E, $8F8440).
EVERMORE_TEST_DATA(combat_party_gear_rules) {
    const auto bytes = evermore::test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const CombatRom rom(bytes);
    PartyGear gear;
    gear.level = 1;
    const PartyValues base = party_values(PartyMember::Boy, gear, rom);

    const std::uint16_t record = rom.word(kWeaponRecords + 2), power = rom.word(kItemData + record);
    PartyGear armed = gear;
    armed.weapon = 2;
    check(rom.word(kWeaponClasses + 2) == 0 && (power >> 2) != 0 &&
              party_values(PartyMember::Boy, armed, rom).attack == base.attack + power + (power >> 2),
          "Schwert: ein Viertel der Stärke dazu");

    PartyGear armored = gear;
    armored.armor = {record, record, record};
    const int sum = 3 * power;
    check(party_values(PartyMember::Boy, armored, rom).defense == base.defense + sum, "Rüstung zählt je Stück");
    armored.flags2261 = 0x20;
    check((sum >> 4) != 0 && party_values(PartyMember::Boy, armored, rom).defense == base.defense + sum + (sum >> 4),
          "Rüstungsanhänger: ein Sechzehntel dazu");

    const PartyValues dog = party_values(PartyMember::Dog, gear, rom);
    PartyGear collar = gear;
    collar.dog_collar = 0x0C;
    const PartyValues spiked = party_values(PartyMember::Dog, collar, rom);
    check(spiked.attack == dog.attack + 0x50 && spiked.defense == dog.defense + 0xFA, "Halsband $0C");

    PartyGear high = gear;
    high.hit_bonus = high.evade_bonus = 200;
    const PartyValues top = party_values(PartyMember::Boy, high, rom);
    check(top.hit == 99 && top.evade == 99, "Treffsicherheit und Ausweichen höchstens 99");
    PartyGear low = gear;
    low.hit_bonus = 0xFFC0;  // -64: mit Vorzeichen unter der Grenze, vorzeichenlos weit darüber
    check(party_values(PartyMember::Boy, low, rom).hit == static_cast<std::uint16_t>(base.hit - 64),
          "negativer Wert wird nicht gedeckelt");
}

EVERMORE_TEST_DATA(combat_oracle_runs) {
    const auto bytes = evermore::test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const auto root = combat_runs_dir(rom_dir);
    constexpr const char* kRuns[] = {"run2", "run3", "run4"};
    for (const char* name : kRuns)
        for (const char* file : {"events.txt", "rng.txt", "frames.bin"})
            if (!evermore::test::require_dump(root / name / file, "Kampflauf")) return;
    const CombatRom rom(bytes);
    int hits = 0, damages = 0, entries = 0;
    for (const char* name : kRuns) {
        CombatRun run(root / name);
        Replay replay(rom, run, name);
        replay.play();
        check(replay.mismatches == 0, std::string(name) + ": " + std::to_string(replay.hits) + " Trefferwürfe, " +
                                          std::to_string(replay.damages) + " Schadenswürfe ohne Abweichung");
        hits += replay.hits;
        damages += replay.damages;
        entries += replay.entries;
    }
    check(hits == 35 && damages == 21, "alle 35 Trefferwürfe und 21 Schadenswürfe der Läufe 2 bis 4");
    check(entries == damages, "jeder Schaden auch als Eintrag beim Ziel geprüft: " + std::to_string(entries));
}

// Ein Gegnerangriff trifft jede Figur einzeln nach ihrer Lage ($8FB5C6): der Junge in der Fläche wird getroffen, der
// Hund weit weg nicht, und stehen beide darin, bekommen beide den Wurf.
EVERMORE_TEST(strike_hits_only_figures_inside_the_area) {
    const StrikeSide raptor{0, true};
    StrikeArea area;
    area.x = 232;
    area.y = 300;
    area.width = 40;
    area.height = 32;
    area.level = 0x40;
    area.z = 0x280;
    const auto party = [&](std::uint16_t x, std::uint16_t y) {
        StrikeTarget t;
        t.state = 0x0004;
        t.hp = 10;
        t.radius = 8;
        t.x = x;
        t.y = static_cast<std::uint16_t>(y - 16);
        return t;
    };
    check(strikes(raptor, area, party(area.x + 10, area.y + 6)), "Junge in der Trefferfläche");
    check(!strikes(raptor, area, party(area.x + 400, area.y + 6)), "Hund 400 Pixel weiter rechts");
    check(!strikes(raptor, area, party(area.x + 10, area.y + 300)), "Hund 300 Pixel weiter unten");
    check(strikes(raptor, area, party(area.x + 20, area.y + 10)), "Hund neben dem Jungen, beide in der Fläche");
}
