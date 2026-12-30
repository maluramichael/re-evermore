#include "scene/party.h"

#include <cstdint>

#include "combat/party_values.h"
#include "core/bytes.h"
#include "core/item_tables.h"
#include "scene/built_message.h"

namespace evermore {

using script::u16;
using script::Vm;

namespace {

// Sätze der Gruppe: $94 Byte ab $8E:B678 nach $0A26 (MVN in $8F803C), Junge ab $0A26, Hund ab $0A70.
constexpr std::uint32_t kPartyRecords = 0x8EB678;
constexpr std::uint16_t kBoyRecord = 0x0A26, kDogRecord = 0x0A70, kRecordsSize = 0x94;
constexpr std::uint16_t kBoyRecordPtr = 0x23E5, kDogRecordPtr = 0x23E7;
constexpr std::uint16_t kBoyHolder = 0x0F40, kDogHolder = 0x0F42, kControlled = 0x0F44;
constexpr std::uint16_t kSpawnFlags = 0x0024;  // DP $08 vor $8FB055
// Grundwerte der Stufe 1 aus Bank $8C ($8F80E3-$8F80F1, $8F816B-$8F8179): Feld +$94 der Figur, $0A47/$0A45 bzw.
// $0A91/$0A8F im Satz.
constexpr std::uint32_t kBoyField94 = 0x8C8F68, kBoyRecord21 = 0x8C929A, kBoyRecord1F = 0x8C91BC;
constexpr std::uint32_t kDogField94 = 0x8C9094, kDogRecord21 = 0x8C9456, kDogRecord1F = 0x8C9378;
constexpr std::uint16_t kBoyField8E = 0x051D, kDogField8E = 0x0561;
// Zähler je Figur, die $8F803C setzt ($0B09/$0B0B Junge, $0B0D/$0B0F Hund; Bedeutung offen) und $0B07.
constexpr std::uint16_t kGearBase = 0x0B07, kBoyCountA = 0x0B09, kBoyCountB = 0x0B0B;
constexpr std::uint16_t kDogCountA = 0x0B0D, kDogCountB = 0x0B0F;
// Waffe anlegen ($8F9288): 24-Bit-Zeiger $145F, Art $2360, Nummer $235F (Byte); feste Aktion $0A6C ($8F8234).
constexpr std::uint16_t kWeaponPointer = 0x145F, kWeaponKindNow = 0x2360, kWeaponByte = 0x235F;
constexpr std::uint16_t kBoyAction6C = 0x0A6C, kBoyAction6CValue = 0x478E;

// Ausrüstung ($8F91E6): Gegenstand dazu/weg ($243D/$243F, Bit aus $8C:BF91/$8C:BFB9), neue Waffe ($2441, Tabellen in
// core/item_tables.h), Waffe ($0ABA) und die gezeigte ($1436); Hund ($8F9441: $2443, Tabelle $8F:9433).
constexpr std::uint16_t kItemAdd = 0x243D, kItemRemove = 0x243F, kWeaponNew = 0x2441, kDogGearNew = 0x2443;
constexpr std::uint16_t kWeapon = 0x0ABA, kWeaponShown = 0x1436, kDogGear = 0x2363;
constexpr std::uint32_t kItemFlagAddr = 0x8CBF91, kItemFlagBits = 0x8CBFB9;
constexpr std::uint32_t kDogGearIndex = 0x8F9433, kDogGearBank = 0x8F0000;
constexpr std::uint16_t kBoyPaletteOverride = 0x23CD, kDogPaletteOverride = 0x23CF, kPaletteOverrideBase = 0xA7D0;
using actors::kPalCache;
constexpr int kBoyPaletteRow = 6, kDogPaletteRow = 7;

// Werte nach Stufe und Ausrüstung: Stufe $0A50/$0A9A, Rüstung $0ABE-$0AC4, Flags $2261-$2263; im Figurenblock die
// Zuschläge ab +$A0 und die HP +$2A, im Satz die Felder +$0F und +$19 bis +$21.
constexpr std::uint16_t kBoyLevel = 0x0A50, kDogLevel = 0x0A9A, kDogArmor = 0x0ABE, kBoyArmor = 0x0AC0;
constexpr std::uint16_t kFlags2261 = 0x2261, kAmmoKind = 0x2349;  // $2349: gewählte Munitionssorte * 2
constexpr std::uint16_t kFigureNextLevel = 0x94;
constexpr std::uint16_t kFigureHp = 0x2A, kAttackBonus = 0xA0, kDefenseBonus = 0xA2, kEvadeBonus = 0xA4;
constexpr std::uint16_t kHitBonus = 0xA6, kMagicBonus = 0xA8, kButtPower = 0x146A;
constexpr std::uint16_t kRecMaxHp = 0x0F, kRecAttack = 0x19, kRecDefense = 0x1B, kRecMagic = 0x1D;
constexpr std::uint16_t kRecEvade = 0x1F, kRecHit = 0x21;

// Felder der Figurenblöcke, die $8F803C selbst setzt (Versatz im Block).
constexpr std::uint16_t kNext = 0x5E, kState = 0x10, kAttr = 0x0C, kPalRows = 0x74, kField3E = 0x3E;
constexpr std::uint16_t kControl6A = 0x6A, kFollow98 = 0x98, kField9A = 0x9A, kField9C = 0x9C, kField9E = 0x9E;
constexpr std::uint16_t kField8E = 0x8E, kField94 = 0x94, kPointers6E = 0x6E;

// Ziel im WRAM und Versatz in der Tabelle.
struct FieldFrom {
    std::uint16_t at;
    unsigned off;
};

// Fester Wert für ein Wort im WRAM.
struct WordAt {
    std::uint16_t at, value;
};

combat::PartyGear gear_of(Bytes wram, combat::PartyMember who) {
    const bool boy = who == combat::PartyMember::Boy;
    const std::uint16_t figure = boy ? script::kBoyEntity : script::kDogEntity;
    combat::PartyGear g;
    g.level = peek_u16(wram, boy ? kBoyLevel : kDogLevel);
    g.flags2261 = peek_u16(wram, kFlags2261);
    g.flags2262 = peek_u16(wram, kFlags2261 + 1u);
    g.flags2263 = peek_u16(wram, kFlags2261 + 2u);
    g.attack_bonus = peek_u16(wram, figure + kAttackBonus);
    g.defense_bonus = peek_u16(wram, figure + kDefenseBonus);
    g.evade_bonus = peek_u16(wram, figure + kEvadeBonus);
    g.hit_bonus = peek_u16(wram, figure + kHitBonus);
    g.magic_defense_bonus = peek_u16(wram, figure + kMagicBonus);
    if (boy) {
        g.weapon = peek_u16(wram, kWeapon);
        g.ammo_kind = wram[kAmmoKind];
        g.armor = {peek_u16(wram, kBoyArmor), peek_u16(wram, kBoyArmor + 2u), peek_u16(wram, kBoyArmor + 4u)};
    } else {
        g.armor = {peek_u16(wram, kDogArmor), 0, 0};
        g.dog_collar = peek_u16(wram, kDogGear);
    }
    return g;
}

// Nur mit den Kampfbänken (Testdaten haben sie nicht).
void refresh_values(Vm& vm, ActorEngine& engine, combat::PartyMember who) {
    if (const combat::CombatRom* rom = engine.figure_pass().combat_rom()) refresh_party_values(vm.mem, *rom, who);
}

// $8F81C9: Felder und Palette der Waffe x des Jungen.
void boy_weapon(Vm& vm, ActorEngine& engine, std::uint16_t x) {
    const SpriteRom& rom = engine.rom();
    const std::uint16_t t = x == kBazooka ? rom.word(kAmmoRecords + vm.mem[kAmmoKind]) : rom.word(kWeaponRecords + x);
    const auto d = [&](unsigned off) { return rom.word(kItemData + t + off); };
    constexpr FieldFrom kFields[] = {{0x0A39, 0x06}, {0x0A58, 0x08}, {0x0A5A, 0x0A}, {0x0A5C, 0x0C},
                                     {0x0A5E, 0x0E}, {0x0A60, 0x10}, {0x0A62, 0x12}, {0x0A64, 0x14},
                                     {0x0A6E, 0x16}, {0x0A66, 0x18}, {0x1462, 0x1A}, {0x1464, 0x1C}};
    for (const FieldFrom& f : kFields) vm.w16(f.at, d(f.off));
    vm.w16(kBoyAction6C, kBoyAction6CValue);
    vm.w16(script::kBoyEntity + kPalRows, 0x0C0C);
    vm.w16(script::kBoyEntity + kAttr, 0x000C);
    const std::uint16_t over = vm.r16(kBoyPaletteOverride);
    const std::uint16_t pal = over ? u16(over + kPaletteOverrideBase) : d(0x04);
    vm.w16(kBoyRecord + 0x09u, pal);
    vm.w16(kPalCache + 2 * kBoyPaletteRow, pal);
    engine.load_palette(vm, kBoyPaletteRow, pal);
    // Stufe der Waffe ($0ADE + x) doppelt, höchstens bis $0B0B; $0A52 = Byte getauscht und verdoppelt.
    constexpr std::uint16_t kWeaponLevels = 0x0ADE, kLevelCap = 0x0B0B, kLevelWord = 0x0A52;
    const std::uint16_t w = vm.r16(kWeapon);
    const auto level = u16(vm.mem[kWeaponLevels + w] * 2);
    if (u16(level - vm.r16(kLevelCap)) & 0x8000) vm.w16(kLevelCap, level);
    vm.w16(kLevelWord, u16(u16((level << 8) | (level >> 8)) << 1));
}

// $8F92CA ($23BF gesetzt): Junge ohne Waffe, einmal je Wechsel ($1436 = 0): feste Aktionen, +$2E = $0400 und +$12
// Bit 11 aus bei Junge und Hund, Palette $AD10 (oder $23CD) in Zeile 6.
void boy_without_weapon(Vm& vm, ActorEngine& engine) {
    if (vm.r16(kWeaponShown) == 0) return;
    vm.w16(kWeaponShown, 0);
    constexpr WordAt kFixed[] = {
        {0x0A58, 0x453E}, {0x0A5A, 0x454E}, {0x0A5C, 0x455E}, {0x0A66, 0x456E}, {kBoyAction6C, kBoyAction6CValue},
        {0x1462, 0x44EE}, {0x1464, 0x44EE}};
    for (const WordAt& f : kFixed) vm.w16(f.at, f.value);
    constexpr std::uint16_t kField2E = 0x2E, kFlags12 = 0x12, kUnarmedPalette = 0xAD10;
    for (const std::uint16_t e : {script::kBoyEntity, script::kDogEntity}) {
        vm.w16(e + kField2E, 0x0400);
        vm.w16(e + kFlags12, vm.r16(e + kFlags12) & 0xF7FF);
    }
    vm.w16(script::kBoyEntity + kPalRows, 0x0C0C);
    vm.w16(script::kBoyEntity + kAttr, 0x000C);
    const std::uint16_t over = vm.r16(kBoyPaletteOverride);
    const std::uint16_t pal = over ? u16(over + kPaletteOverrideBase) : kUnarmedPalette;
    vm.w16(kBoyRecord + 0x09u, pal);
    vm.w16(kPalCache + 2 * kBoyPaletteRow, pal);
    engine.load_palette(vm, kBoyPaletteRow, pal);
}

// $8F91E6-$8F9248: Gegenstand dazu und weg, danach die Werte beider neu. true, wenn einer dabei war (HUD-Zahlen).
bool change_items(Vm& vm, ActorEngine& engine) {
    const SpriteRom& rom = engine.rom();
    bool changed = false;
    for (const bool add : {true, false}) {
        const std::uint16_t slot = add ? kItemAdd : kItemRemove;
        const std::uint16_t x = vm.r16(slot);
        if (x & 0x8000) continue;
        const std::uint16_t at = rom.word(kItemFlagAddr + x), bits = rom.word(kItemFlagBits + x);
        vm.w16(at, add ? u16(vm.r16(at) | bits) : u16(vm.r16(at) & ~bits));
        vm.w16(slot, 0xFFFF);
        refresh_values(vm, engine, combat::PartyMember::Boy);
        refresh_values(vm, engine, combat::PartyMember::Dog);
        changed = true;
    }
    return changed;
}

// $8F9249-$8F9440.
void equip_weapon(Vm& vm, ActorEngine& engine) {
    const SpriteRom& rom = engine.rom();
    constexpr std::uint16_t kNoWeapon = 0x23BF;
    if (const std::uint16_t x = vm.r16(kWeaponNew); x & 0x8000) {
        // $8F9250: alle Waffenbits aus (Einträge 1-13 der Tabellen), keine Waffe ($23BF = 1).
        constexpr unsigned kWeaponEntries = 0x1A;
        for (unsigned k = 2; k <= kWeaponEntries; k += 2) {
            const std::uint16_t at = rom.word(kWeaponOwnedAddress + k);
            vm.w16(at, u16(vm.r16(at) & ~rom.word(kWeaponOwnedMask + k)));
        }
        vm.mem[kWeaponByte] = 0;
        vm.mem[kWeaponKindNow] = 0;
        vm.mem[kNoWeapon] = 1;
        vm.w16(kWeaponNew, 0);
        vm.w16(kWeapon, 0);
        refresh_values(vm, engine, combat::PartyMember::Boy);
    } else if (x != 0) {
        vm.w16(kWeaponShown, 0xFFFF);
        write_u24(vm.mem, kWeaponPointer, kBoyMetasprite);
        vm.mem[kWeaponKindNow] = rom.byte(kWeaponClasses + x);
        const std::uint16_t at = rom.word(kWeaponOwnedAddress + x);
        vm.w16(at, u16(vm.r16(at) | rom.word(kWeaponOwnedMask + x)));
        vm.w16(kWeapon, x);
        vm.mem[kWeaponByte] = static_cast<std::uint8_t>(x);
        vm.w16(kWeaponNew, 0);
        refresh_values(vm, engine, combat::PartyMember::Boy);
    }
    if (vm.r16(kNoWeapon) != 0) return boy_without_weapon(vm, engine);
    const std::uint16_t w = vm.r16(kWeapon);
    if (w == vm.r16(kWeaponShown)) return;
    vm.w16(kWeaponShown, w);
    boy_weapon(vm, engine, w);
}

// $8F9441.
void equip_dog(Vm& vm, ActorEngine& engine) {
    const std::uint16_t x = vm.r16(kDogGearNew);
    if (x == 0) return;
    const SpriteRom& rom = engine.rom();
    vm.w16(kDogGear, x);
    vm.w16(kDogGearNew, 0);
    const std::uint16_t t = rom.word(kDogGearIndex + x);
    const auto d = [&](unsigned off) { return rom.word(kDogGearBank | u16(t + off)); };
    constexpr FieldFrom kFields[] = {{0x1440, 0x00}, {0x1441, 0x01}, {0x4FA5, 0x03}, {0x4FA6, 0x04}, {0x0A83, 0x08},
                                     {0x0AA2, 0x0A}, {0x0AA4, 0x0C}, {0x0AA6, 0x0E}, {0x0AB8, 0x10}, {0x0AB0, 0x12},
                                     {0x0AA8, 0x14}, {0x0AAA, 0x16}, {0x0AAC, 0x18}, {0x0AAE, 0x1A}, {0x1445, 0x1C},
                                     {0x1447, 0x1E}, {0x1449, 0x20}, {0x144B, 0x22}, {0x144D, 0x24}, {0x144F, 0x26}};
    for (const FieldFrom& f : kFields) vm.w16(f.at, d(f.off));  // in dieser Reihenfolge, Wörter überlappen
    vm.w16(script::kDogEntity + kPalRows, 0x0E0E);
    vm.w16(script::kDogEntity + kAttr, 0x000E);
    const std::uint16_t over = vm.r16(kDogPaletteOverride);
    const std::uint16_t pal = over ? u16(over + kPaletteOverrideBase) : d(0x06);
    vm.w16(kDogRecord + 0x09u, pal);
    vm.w16(kPalCache + 2 * kDogPaletteRow, pal);
    engine.load_palette(vm, kDogPaletteRow, pal);
    refresh_values(vm, engine, combat::PartyMember::Dog);
}

// Felder vor $8FB055 ($8F80AF-$8F80F5 bzw. $8F8132-$8F817D).
void prepare(Vm& vm, std::uint16_t e, std::uint16_t record, std::uint16_t field8e, std::uint32_t field94) {
    vm.w16(e == script::kBoyEntity ? kBoyRecordPtr : kDogRecordPtr, record);
    vm.w16(e == script::kBoyEntity ? kBoyHolder : kDogHolder, e);
    if (e == script::kBoyEntity) vm.w16(kControlled, e);
    vm.w16(actors::kWaiting, e);
    vm.w16(e + kNext, 0);
    vm.w16(e + kState, 0x0200);
    vm.w16(e + kFollow98, 0xFFFF);
    vm.w16(e + kField9A, 0);
    vm.w16(e + kField9E, 0);
    vm.w16(e + kField9C, 1);
    vm.w16(e + kField8E, field8e);
    vm.w16(e + kField94, static_cast<std::uint16_t>(field94));
}

}  // namespace

void refresh_party_values(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, combat::PartyMember who) {
    const bool boy = who == combat::PartyMember::Boy;
    const std::uint16_t record = boy ? kBoyRecord : kDogRecord;
    const std::size_t hp = (boy ? script::kBoyEntity : script::kDogEntity) + kFigureHp;
    const combat::PartyValues v = combat::party_values(who, gear_of(wram, who), rom);
    write_u16(wram, record + kRecMaxHp, v.max_hp);
    if (cmp_negative(v.max_hp, peek_u16(wram, hp))) write_u16(wram, hp, v.max_hp);
    write_u16(wram, record + kRecAttack, v.attack);
    write_u16(wram, record + kRecDefense, v.defense);
    write_u16(wram, record + kRecMagic, v.magic_defense);
    write_u16(wram, record + kRecHit, v.hit);
    write_u16(wram, record + kRecEvade, v.evade);
    if (v.butt_power) write_u16(wram, kButtPower, *v.butt_power);
}

// ponytail: ohne den Effekt $8F911A (#3377).
void level_up(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, combat::PartyMember who) {
    const bool boy = who == combat::PartyMember::Boy;
    const std::size_t level_at = boy ? kBoyLevel : kDogLevel;
    const std::size_t figure = boy ? script::kBoyEntity : script::kDogEntity;
    const std::uint16_t record = boy ? kBoyRecord : kDogRecord;
    const std::uint16_t level = static_cast<std::uint16_t>(peek_u16(wram, level_at) + 1);
    write_u16(wram, level_at, level);
    // Die nächste Grenze, 24 Bit je Stufe; die Tabellenwerte für Stufe 1 liegen bei kBoyField94 bzw. kDogField94.
    const std::uint32_t row = (boy ? kBoyField94 : kDogField94) + (level - 1u) * 3u;
    write_u16(wram, figure + kFigureNextLevel, rom.word(row));
    wram[figure + kFigureNextLevel + 2] = static_cast<std::uint8_t>(rom.word(row + 1) >> 8);
    refresh_party_values(wram, rom, who);
    write_u16(wram, figure + kFigureHp, peek_u16(wram, record + kRecMaxHp));  // $8F8327: volle HP
    party_level_message(wram, rom, who, level);
}

bool equip_party(Vm& vm, ActorEngine& engine) {
    const bool items = change_items(vm, engine);
    equip_weapon(vm, engine);
    equip_dog(vm, engine);
    return items;
}

void request_gear_again(Vm& vm) {
    vm.w16(kWeaponShown, 0xFFFF);
    if (vm.r16(kWeaponNew) == 0) vm.w16(kWeaponNew, vm.mem[kWeaponByte]);
    if (vm.r16(kDogGearNew) == 0) vm.w16(kDogGearNew, vm.r16(kDogGear));
}

void heal_figure(Vm& vm, std::uint16_t figure, std::uint16_t amount) {
    constexpr std::uint16_t kMaxHp = 0x0F, kRamRecords = 0x2000, kFlagsKept = 0xFB87;
    const auto field = [figure](ActorWord w) { return u16(figure + actors::w(w)); };
    const std::uint16_t record = u16(vm.r16(field(ActorWord::Stats)) + kMaxHp);
    const std::uint16_t max = record < kRamRecords ? vm.r16(record) : vm.rom16(0x8E0000u | record);
    const std::uint16_t sum = u16(vm.r16(field(ActorWord::Hp)) + amount);
    vm.w16(field(ActorWord::Hp), cmp_negative(sum, max) ? sum : max);
    vm.w16(field(ActorWord::Field76), 0);
    vm.w16(field(ActorWord::Flags), vm.r16(field(ActorWord::Flags)) & kFlagsKept);
}

void remove_status_effects(Vm& vm, std::uint16_t figure, bool only_one) {
    constexpr std::uint16_t kNone = 0xFFFF, kFirst = 0x46, kSize = 6, kSlots = 4, kEffect = 0x154;
    for (unsigned slot = figure + kFirst; slot < static_cast<unsigned>(figure + kFirst + kSize * kSlots);
         slot += kSize) {
        const std::uint16_t at = u16(slot);
        const std::uint16_t id = vm.r16(at);
        if (id == kNone) continue;
        const std::uint16_t effect = id & 0x7FFF;
        if (only_one ? effect != kEffect : (vm.rom16(0x91AE17u + effect) & 0xFF) != 2) continue;
        vm.w16(at, kNone);
        vm.w16(u16(at + 2), 0);
        vm.w16(u16(at + 4), 0);
        if (only_one) return;
    }
}

void restore_party_palette(Vm& vm, ActorEngine& engine, std::uint16_t figure) {
    const bool boy = figure == script::kBoyEntity;
    const int row = boy ? kBoyPaletteRow : kDogPaletteRow;
    const std::uint16_t palette = vm.r16(u16((boy ? kBoyRecord : kDogRecord) + 0x09));
    vm.w16(u16(kPalCache + 2 * row), palette);
    engine.load_palette(vm, row, palette);
}

void load_party_palettes(Vm& vm, ActorEngine& engine) {
    constexpr std::uint16_t kRowLast = 0x62A5, kRowStep = 0x20;         // Farbe 15 der OBJ-Zeile 0
    constexpr std::uint16_t kGlowColor = 0x6303, kGlowSource = 0x0F52;  // Farbe 190
    constexpr int kGlowIndex = 190;
    for (std::uint16_t r = 0; r < 8; ++r) vm.w16(u16(kRowLast + kRowStep * r), 0);
    vm.w16(actors::kPalKeep, 0);
    for (std::uint16_t r = 0; r < kBoyPaletteRow; ++r) vm.w16(u16(kPalCache + 2 * r), 0);
    for (const auto& [row, record] : {std::pair{kBoyPaletteRow, kBoyRecord}, std::pair{kDogPaletteRow, kDogRecord}}) {
        const std::uint16_t pal = vm.r16(u16(record + 0x09));
        vm.w16(u16(kPalCache + 2 * row), pal);
        engine.load_palette(vm, row, pal);
    }
    vm.w16(kGlowColor, vm.r16(kGlowSource));
    engine.queue_color(kGlowIndex, vm.r16(kGlowColor));
}

void new_party(Vm& vm, ActorEngine& engine) {
    const SpriteRom& rom = engine.rom();
    for (std::uint16_t i = 0; i < kRecordsSize; ++i) vm.mem[kBoyRecord + i] = rom.byte(kPartyRecords + i);
    constexpr std::uint16_t kGearLevels = 0x0ADD, kGearLevelsEnd = 0x0AF5;
    vm.w16(kGearBase, 0x0100);
    for (std::uint16_t a = kGearLevels; a <= kGearLevelsEnd; a = u16(a + 2)) vm.w16(a, 0x0100);
    for (const std::uint16_t a : {kWeapon, kWeaponShown, kDogGear, std::uint16_t{0x0ABC}}) vm.w16(a, 0);
    vm.w16(kDogGearNew, 2);
    vm.w16(kWeaponNew, 2);
    equip_party(vm, engine);
    if (!vm.error.empty()) return;

    const std::uint16_t boy = script::kBoyEntity, dog = script::kDogEntity;
    prepare(vm, boy, kBoyRecord, kBoyField8E, rom.word(kBoyField94));
    vm.w16(kBoyRecord + 0x21u, rom.word(kBoyRecord21));
    vm.w16(kBoyRecord + 0x1Fu, rom.word(kBoyRecord1F));
    engine.spawn(vm, boy, kBoyRecord, 0, 0, kSpawnFlags);
    vm.w16(boy + kField3E, 0x4000);
    vm.w16(boy + kAttr, 0x000C);
    vm.w16(boy + kPalRows, 0x0C0C);
    write_u24(vm.mem, boy + kPointers6E, 0xCD3F03);
    write_u24(vm.mem, u16(boy + kPointers6E + 3), 0xCD4D1C);
    vm.w16(kBoyCountB, 2);
    vm.w16(kBoyCountA, 3);

    prepare(vm, dog, kDogRecord, kDogField8E, rom.word(kDogField94));
    vm.w16(kDogRecord + 0x21u, rom.word(kDogRecord21));
    vm.w16(kDogRecord + 0x1Fu, rom.word(kDogRecord1F));
    engine.spawn(vm, dog, kDogRecord, 0, 0, kSpawnFlags);
    vm.w16(dog + kField3E, 0x4000);
    const std::uint16_t follow = engine.take_control(vm, dog);
    vm.w16(dog + kControl6A, 0xFFFF);
    vm.w16(dog + kFollow98, follow);
    vm.w16(dog + kAttr, 0x000E);
    vm.w16(dog + kPalRows, 0x0E0E);
    write_u24(vm.mem, dog + kPointers6E, 0xC900CF);
    write_u24(vm.mem, u16(dog + kPointers6E + 3), 0xCD4D1C);
    vm.w16(kDogCountB, 2);
    vm.w16(kDogCountA, 3);
}

}  // namespace evermore
