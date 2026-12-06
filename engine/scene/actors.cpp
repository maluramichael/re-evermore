#include "scene/actors.h"

#include <array>
#include <exception>
#include <format>
#include <string>

#include "script/memory.h"
#include "script/ops.h"
#include "sprite/actor_fields.h"
#include "sprite/anim.h"

namespace evermore {

using script::Vm;
using namespace actors;

namespace {

constexpr int kListLimit = kNpcCount + 2;  // länger kann keine Liste der Blöcke sein: sonst ein Ring (Fehler)
constexpr std::uint16_t kNext = w(ActorWord::Next);
constexpr std::uint16_t kState = w(ActorWord::State), kFlags = w(ActorWord::Flags);
constexpr std::uint16_t kState14 = w(ActorWord::Flags14), kSpeed = w(ActorWord::Speed);
constexpr std::uint16_t kLevel = w(ActorWord::Level), kX = w(ActorWord::X), kY = w(ActorWord::Y);
constexpr std::uint16_t kHeight = w(ActorWord::Height), kHeight2 = w(ActorWord::Height2);
constexpr std::uint16_t kFacing = w(ActorWord::Facing), kActive = w(ActorWord::Hp), kDir = w(ActorWord::Charge);
constexpr std::uint16_t kTimer36 = w(ActorWord::Timer), kTimer38 = w(ActorWord::Timer2);
constexpr std::uint16_t kCell = w(ActorWord::Cell), kVis = w(ActorWord::CellAttr), kRefs = w(ActorWord::Refs);
constexpr std::uint16_t kRecord = w(ActorWord::Stats), kCellXY = w(ActorWord::CellPos);
constexpr std::uint16_t kPath6A = w(ActorWord::Attached1);
constexpr std::uint16_t kPath6C = w(ActorWord::Attached2), kFollow98 = w(ActorWord::Attached3);
constexpr std::uint16_t kPalRow = w(ActorWord::Palette), kAttr = w(ActorWord::Attributes);
constexpr std::uint16_t kScript88 = w(ActorWord::ScriptCall);

// Spielvariablen
constexpr std::uint16_t kActiveCount = 0x1072, kWaitingCount = 0x1074, kNpcCount2 = 0x1076, kActiveLimit = 0x1078;
constexpr std::uint16_t kLagPasses = 0x107C, kSmoothPasses = 0x107E;
constexpr std::uint16_t kPalCache = 0x127A, kPalKeep = 0x1434;
constexpr std::uint16_t kPalBuffer = 0x6187, kFadeBuffer = 0x65F1;  // $7E6187: Farbe 0; $7E65F1: Blendziel
constexpr std::uint16_t kSpawnLevel = 0x23DB, kSpawnHomeX = 0x23DF, kSpawnHomeY = 0x23E1, kSpawnField40 = 0x23DD;
constexpr std::uint16_t kSpawnField24 = 0x2533, kActionGate = 0x23D9;
constexpr std::uint16_t kPrioFlag = 0x23C1;
constexpr std::uint16_t kSpawnClearA = 0x15D4, kSpawnClearB = 0x08EA;  // $8FB0F4/$8FB0F7: beim Anlegen 0
constexpr std::uint16_t kNpcScriptA = 0x0EA4, kNpcScriptB = 0x0EAE, kNpcSlots = 5;
constexpr std::uint16_t kNpcScriptCursor = 0x0EBE;  // $8FB18B: = $3DE5 (Bedeutung offen)
constexpr std::uint16_t kIdleTimer = 0x1466;        // Zeitgeber, $8FB23E aus dem Zufall
// Listen, die $8FB15D leert: $90D7EE (vier Wörter ab $0ECC im Abstand $1B, $0F36), $90DC44 (Effekte $6387-$64E6 zu $2C
// Byte, Ring $0EC4), $8FDEBE (60 Plätze zu $10 Byte ab $5DC3, Ringe $0EC0/$0EC2, Zähler $2431-$2433 und $6183/$6185;
// Bedeutung offen).
constexpr std::uint16_t kFxStop = 0x0F36, kFxClear = 0x0ECC;
constexpr int kFxClearLast = 0x51, kFxClearStep = 0x1B;
constexpr std::uint16_t kFxRing = 0x0EC4, kFxFirst = 0x6387, kFxEnd = 0x64E7, kFxSize = 0x2C;
constexpr std::uint16_t kListBTimerA = 0x2433, kListBTimerB = 0x2431, kListBCountA = 0x6183, kListBCountB = 0x6185;
constexpr std::uint16_t kListBRingA = 0x0EC0, kListBRingB = 0x0EC2, kListBFirst = 0x5DC3, kListBSize = 0x10;
constexpr int kListBCount = 60;
constexpr std::uint16_t kLastBlockNext = kNpcFirst + (kNpcCount - 1) * kNpcSize + kNext;    // $4E59
constexpr std::uint16_t kLastBlockState = kNpcFirst + (kNpcCount - 1) * kNpcSize + kState;  // $4E0B

// Steuerblöcke ($3BC9 + X) und die Spur des Hundes
constexpr std::uint16_t kControlFree = 0x3BC7, kControlLink = 0x3BC9, kControlUsed = 0x3C14, kControlStep = 0x59;
constexpr std::uint16_t kMotionWaitSlot = 0x3C18, kMotionWaitBits = 0x3C1A;
constexpr std::uint16_t kFollowRead = 0x3BFF, kFollowWrite = 0x3C01, kFollowLast = 0x3BFC, kFollowCount = 0x3C10;
constexpr std::uint16_t kFollowFlags = 0x3C12, kFollowAt = 0x3BF9, kTrailPrev = 0x3BC6, kTrailLevel = 0x3BCA;
constexpr std::uint16_t kSlotWake = 0x09;  // Slot: Bits, auf die das Skript wartet ($8CD3D9)

// ROM
constexpr std::uint32_t kNpcRecords = 0x8EB55A;  // Zeiger je Figurennummer in Bank $8E
constexpr std::uint32_t kRecordBank = 0x8E0000;
constexpr std::uint16_t kRamRecords = 0x2000;     // Bank $8E darunter: WRAM-Spiegel
constexpr std::uint32_t kActions = 0xC40000;      // 3 Byte je Eintrag: Skript (16 Bit), Bank/Kennbits
constexpr std::uint32_t kActionIndex = 0xC442D2;  // Aktion -> Eintrag ($8CE53D)
constexpr std::uint32_t kFacingStep = 0x90815B;   // $908130: Eintrag je Blickrichtung
constexpr std::uint32_t kRowMask = 0x80A8A0;      // Palettenzeile * 2 -> Bitmaske

// Suchfolge der Palettenzeilen für Effekte ($90CDA3) und die freien Zeilen danach ($90CDD2).
constexpr int kFxRowsSearch[] = {4, 5, 0, 1, 2};
constexpr int kFxRowsFree[] = {4, 5, 0, 1};

constexpr std::uint16_t kStateWaiting = 0x0200, kStateActiveToggle = 0x0300, kStateActive = 0x0100;
constexpr std::uint16_t kStateNoScriptMove = 0x0008;

using script::u16;
bool negative(std::uint16_t v) {
    return v & 0x8000;
}

// ?OP_2SUB $A9 ($8CEAEB, Tabelle $8CEAF9): Wert 0-$0E ist die Blickrichtung, die übrigen setzen oder löschen Bits in
// +$10, +$12 oder +$14. $12 und $14 setzen außerdem +$76 = 0 und löschen Bits in +$12 ($8CEB3B, $8CEB53).
struct FlagOp {
    std::uint8_t field;
    bool set;
    std::uint16_t mask;
};
constexpr std::array<FlagOp, 0x14> kFlagOps = {{
    {0x10, false, 0xBFFF}, {0x10, true, 0x4000},  {0x10, true, 0x0002}, {0x10, false, 0xFFFD},  // $10-$16
    {0x12, false, 0xEFFF}, {0x12, true, 0x1000},  {0x12, true, 0x4000}, {0x12, false, 0xBFFF},  // $18-$1E
    {0x10, true, 0x0400},  {0x10, false, 0xFBFF}, {0x10, true, 0x0080}, {0x10, false, 0xFF7F},  // $20-$26
    {0x12, true, 0xC000},  {0x12, false, 0x3FFF}, {0x14, true, 0x0020}, {0x14, false, 0xFFDF},  // $28-$2E
    {0x14, true, 0x0040},  {0x14, false, 0xFFBF}, {0x14, true, 0x0800}, {0x14, false, 0xF7FF},  // $30-$36
}};

void flag_op(Vm& v, std::uint16_t e, std::uint16_t value) {
    if (value <= 0x0E) return v.w16(e + kFacing, value);
    const std::size_t i = (value - 0x10u) / 2;
    if ((value & 1) || i >= kFlagOps.size())
        return v.fail(std::format("?OP_2SUB mit Wert ${:04X} ohne Nachbau", value));
    const FlagOp& f = kFlagOps[i];
    const std::uint16_t a = u16(e + f.field);
    v.w16(a, f.set ? u16(v.r16(a) | f.mask) : u16(v.r16(a) & f.mask));
    if (value == 0x12 || value == 0x14) {
        v.w16(e + w(ActorWord::Field76), 0);
        v.w16(e + kFlags, v.r16(e + kFlags) & 0xFB87);
    }
}

}  // namespace

ActorEngine::ActorEngine(Bytes rom) : rom_(rom), pass_(rom) {}

std::vector<ObjColorUpload> ActorEngine::take_uploads() {
    std::vector<ObjColorUpload> out;
    out.swap(uploads_);
    return out;
}

std::uint16_t ActorEngine::attribute_at(std::uint16_t x, std::uint16_t y) const {
    return grid ? grid().attribute_at(x, y) : 0;
}

void ActorEngine::reset_new(Vm& vm) {
    uploads_.clear();
    // $8FB15D: Effektlisten frei ($90D7EE, $90DC44, $8FDEBE), Zähler 0, Heimat aus der Lage, Zeitgeber $1466 aus dem
    // Zufall ($8FB23E), Zeichenkette leer, alle 30 Blöcke der Reihe nach in der Freiliste (Block 29 zuletzt, +$10 = 0
    // für die Blöcke 0-28), NPC-Skripte leer, Steuerblöcke frei ($3BC7 = 0, $59, $B2, ..., zuletzt $FFFF).
    vm.w16(kFxStop, 0);
    for (int x = kFxClearLast; x >= 0; x -= kFxClearStep) vm.w16(u16(kFxClear + x), 0);
    vm.w16(kFxRing, kFxFirst);
    for (std::uint16_t x = kFxFirst; x < kFxEnd; x = u16(x + kFxSize)) vm.w16(u16(x + 0x10), 0);
    vm.w16(kListBTimerA, 1);
    vm.w16(kListBTimerB, 0x0258);
    vm.w16(kListBCountA, 0);
    vm.w16(kListBCountB, 0);
    vm.w16(kListBRingA, kListBFirst);
    vm.w16(kListBRingB, kListBFirst);
    for (int k = 0; k < kListBCount; ++k) vm.w16(u16(kListBFirst + k * kListBSize + 0x0C), 0);
    for (const std::uint16_t a : {kNpcCount2, kActiveCount, kWaitingCount, kSpawnField24}) vm.w16(a, 0);
    vm.w16(kSpawnHomeX, 0x8000);
    vm.w16(kSpawnHomeY, 0x8000);
    bool carry = false;  // aus der letzten Addition in $8FDEBE
    const std::uint16_t r = script::random_step(vm.mem, carry);
    vm.w16(kIdleTimer, u16((r & 0x07FF) + 0x04B0 + (carry ? 1 : 0)));
    vm.w16(kChain, 0);
    vm.w16(kNpcScriptCursor, kNpcFirst);
    vm.w16(kNpcScriptA, 0);
    vm.w16(kNpcScriptB, 0xFFFF);
    vm.w16(kLastBlockNext, 0);
    vm.w16(kLastBlockState, 0);
    vm.w16(kFree, kNpcFirst);
    for (unsigned n = 0; n < kNpcCount - 1; ++n) {
        const std::uint16_t e = u16(kNpcFirst + n * kNpcSize);
        vm.w16(e + kNext, u16(e + kNpcSize));
        vm.w16(e + kState, 0);
    }
    vm.w16(kControlFree, 0);
    std::uint16_t x = 0;
    for (int k = 0; k < 5; ++k, x = u16(x + kControlStep)) {
        vm.w16(u16(kControlLink + x), u16(x + kControlStep));
        vm.w16(u16(kControlUsed + x), 0);
    }
    vm.w16(u16(kControlLink + x), 0xFFFF);
    vm.w16(u16(kControlUsed + x), 0);
}

void ActorEngine::reset_map(Vm& vm) {
    uploads_.clear();  // CGRAM-Aufträge der vorigen Karte gehen nicht mehr hinaus
    // $8FB1DA (Kartenlader $908E95): Zeichenkette Hund, Junge; benutzte Liste leer; Blöcke 0-28 frei und der Reihe
    // nach verkettet, Block 29 mit Verkettung 0 ($4E59) und Zustand 0 ($4E0B); Steuerblöcke $59, $B2, $10B, $164,
    // $1BD frei (Block 0 bleibt dem Hund, +$98).
    vm.w16(kNpcCount2, 2);
    vm.w16(kActiveCount, 2);
    vm.w16(kWaitingCount, 0);
    vm.w16(kChain, kDog);
    vm.w16(kDog + kNext, kBoy);
    vm.w16(kBoy + kNext, 0);
    vm.w16(kWaiting, 0);
    vm.w16(kLastBlockNext, 0);
    vm.w16(kLastBlockState, 0);
    vm.w16(kFree, kNpcFirst);
    for (unsigned n = 0; n < kNpcCount - 1; ++n) {
        const std::uint16_t e = u16(kNpcFirst + n * kNpcSize);
        vm.w16(e + kNext, u16(e + kNpcSize));
        vm.w16(e + kState, 0);
    }
    vm.w16(kControlFree, kControlStep);
    std::uint16_t x = kControlStep;
    for (int k = 0; k < 4; ++k, x = u16(x + kControlStep)) {
        vm.w16(u16(kControlLink + x), u16(x + kControlStep));
        vm.w16(u16(kControlUsed + x), 0);
    }
    vm.w16(u16(kControlLink + x), 0xFFFF);
    vm.w16(u16(kControlUsed + x), 0);
}

void ActorEngine::reset_palettes(Vm& vm) {
    constexpr std::uint16_t kQueueA = 0x1290, kQueueB = 0x1292, kCleared = 0x13D4, kClearedEnd = 0x13F4;
    uploads_.clear();
    vm.w16(kQueueA, 0);
    vm.w16(kQueueB, 0);
    for (std::uint16_t row = 0; row < 8; ++row) vm.w16(u16(kPalCache + 2 * row), 0);
    for (std::uint16_t a = kCleared; a < kClearedEnd; a = u16(a + 2)) vm.w16(a, 0);
}

void ActorEngine::move_between(Vm& vm, std::uint16_t e, std::uint16_t from, std::uint16_t to) {
    // $8FB24C: e aus der Liste ab Anker from lösen und vorn an die Liste ab Anker to hängen.
    std::uint16_t p = from;
    for (int guard = 0; vm.r16(p + kNext) != e; ++guard) {
        p = vm.r16(p + kNext);
        if (p == 0 || guard > kListLimit) return vm.fail(std::format("Figur ${:04X} nicht in der Liste", e));
    }
    vm.w16(p + kNext, vm.r16(e + kNext));
    vm.w16(e + kNext, vm.r16(to + kNext));
    vm.w16(to + kNext, e);
}

std::uint16_t ActorEngine::record_word(const Vm& vm, std::uint16_t rec, unsigned offset) const {
    // Bank $8E: unter $2000 der Spiegel des WRAM (Sätze von Junge und Hund ab $0A26), sonst ROM.
    const auto a = static_cast<std::uint16_t>(rec + offset);
    return a < kRamRecords - 1 ? vm.r16(a) : rom_.word(kRecordBank | a);
}

std::uint16_t ActorEngine::create(Vm& vm, std::uint16_t record, std::uint16_t x, std::uint16_t y, std::uint16_t flags) {
    // $8FB26F: Block aus der Freiliste vorn in die wartende Liste.
    const std::uint16_t e = vm.r16(kFree);
    if (e == 0) {
        vm.fail("keine freie Figur ($3DE3)");  // das Original hält mit BRK an
        return 0;
    }
    vm.w16(kFree, vm.r16(e + kNext));
    vm.w16(e + kNext, vm.r16(kWaiting));
    vm.w16(kWaiting, e);
    vm.w16(e + kState, kStateWaiting);
    spawn(vm, e, record, x, y, flags);
    vm.w16(kLastNpc, e);
    return e;
}

void ActorEngine::spawn(Vm& vm, std::uint16_t e, std::uint16_t record, std::uint16_t x, std::uint16_t y,
                        std::uint16_t flags) {
    // $8FB055: Ebene aus dem Kollisionswort am Ziel ($90981A, $8FA8EC), Felder, Lage ($8FC279), eingeblendet
    // ($8FC3A4), Paletten ($90CD19).
    const std::uint16_t c = attribute_at(x, y);
    const auto level = u16((c & 0x2000) ? ((c & 0x30) | 0x40) : (c & 0x30));
    init_fields(vm, e, record, x, y, flags);
    set_position(vm, e, level, x, y);
    show(vm, e);
    npc_palette(vm, e);
}

void ActorEngine::init_fields(Vm& vm, std::uint16_t e, std::uint16_t rec, std::uint16_t x, std::uint16_t y,
                              std::uint16_t flags) {
    // $8FB055 (die Ebene $44 bestimmt $8FA8EC vorher).
    const auto r = [&](unsigned off) { return record_word(vm, rec, off); };
    vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) + 1));
    vm.w16(kNpcCount2, u16(vm.r16(kNpcCount2) + 1));
    vm.w16(e + kRecord, rec);
    vm.w16(e + kState, u16(vm.r16(e + kState) | flags | r(0x05)));
    vm.w16(e + kFacing, 8);
    // Felder in der Reihenfolge von $8FB081-$8FB0F1.
    for (const int f : {0x46, 0x4C, 0x52, 0x58, 0x6A, 0x6C, 0x66}) vm.w16(u16(e + f), 0xFFFF);
    for (const int f : {0x06, 0x08, 0x0A, 0x3E, 0x12, 0x14, 0x82, 0x42, 0x44, 0x48, 0x4A, 0x4E, 0x50, 0x54, 0x56,
                        0x5A, 0x5C, 0x68, 0x64, 0x76, 0x78, 0x7A, 0x7C, 0x7E, 0x1E, 0x20, 0x80, 0x36, 0x38, 0x8C})
        vm.w16(u16(e + f), 0);
    vm.w16(kSpawnClearA, 0);
    vm.w16(kSpawnClearB, 0);
    vm.w16(e + kDir, 0x0400);
    vm.w16(e + w(ActorWord::SpawnArg), vm.r16(kSpawnField24));
    vm.w16(kSpawnField24, 0);
    vm.w16(e + kActive, r(0x0F));
    vm.w16(e + w(ActorWord::Field2C), r(0x11));
    vm.w16(e + w(ActorWord::Field40), r(0x17));
    if (!negative(vm.r16(kSpawnField40))) vm.w16(e + w(ActorWord::Field40), vm.r16(kSpawnField40));
    // $8FB129: Heimat aus $23DF/$23E1, wenn gesetzt, sonst die Lage.
    if (vm.r16(kSpawnHomeX) != 0x8000) {
        vm.w16(e + w(ActorWord::HomeX), vm.r16(kSpawnHomeX));
        vm.w16(e + w(ActorWord::HomeY), vm.r16(kSpawnHomeY));
        vm.w16(kSpawnHomeX, 0x8000);
        vm.w16(kSpawnHomeY, 0x8000);
    } else {
        vm.w16(e + w(ActorWord::HomeX), x);
        vm.w16(e + w(ActorWord::HomeY), y);
    }
}

void ActorEngine::set_position(Vm& vm, std::uint16_t e, std::uint16_t level, std::uint16_t x, std::uint16_t y) {
    // $8FC279 wie world/movement place(): außerhalb des Rasters bleiben +$3A und +$3C stehen.
    Mover m;
    m.cell = vm.r16(e + kCell);
    m.cell_attr = vm.r16(e + kVis);
    const CollisionGrid g = grid ? grid() : CollisionGrid{};
    evermore::place(m, x, y, level, g);
    vm.w16(e + kLevel, m.level);
    vm.w16(e + kX, m.x);
    vm.w16(e + kY, m.y);
    vm.w16(e + kCellXY, m.cell_pos);
    vm.w16(e + kCell, m.cell);
    vm.w16(e + kVis, m.cell_attr);
    // ponytail: Steuer- und Folgeblöcke (+$6A, +$6C, bei Junge und Hund +$98) bekommen hier die neue Lage
    // ($8FA784, ActorSteering::moved); kommt mit den Laufbefehlen.
}

void ActorEngine::teleport_party(Vm& vm, std::uint16_t x, std::uint16_t y) {
    // $8FB3E5: Ebene aus dem Kollisionswort am Ziel ($8FA8EC), dann Junge und Hund ($0F40, $0F42) dorthin ($8FC279)
    // mit dem Animationsskript ihres Typs + $32, das gleich einen Takt läuft ($9080CE).
    const std::uint16_t c = attribute_at(x, y);
    const auto level = u16((c & 0x2000) ? ((c & 0x30) | 0x40) : (c & 0x30));
    for (const std::uint16_t holder : {script::kBoy, script::kDog}) {
        const std::uint16_t e = vm.r16(holder);
        if (e == 0) continue;
        set_position(vm, e, level, x, y);
        start_animation(vm, e, record_word(vm, vm.r16(e + kRecord), 0x32));
        const int unsupported = pass_.unsupported();
        pass_.animate(vm.mem, grid ? grid() : CollisionGrid{}, e);
        if (pass_.unsupported() != unsupported) return vm.fail(pass_.last_unsupported());
        for (const FieldActors::PaletteRequest& r : pass_.palette_requests()) entity_palette(vm, r.actor, r.palette);
    }
}

void ActorEngine::place(Vm& vm, std::uint16_t e, std::uint16_t x, std::uint16_t y) {
    // $8FC266: Ebene aus der alten (+$18) und dem Kollisionswort am Ziel ($8FA8C5).
    std::uint16_t level = vm.r16(e + kLevel);
    const std::uint16_t c = attribute_at(x, y);
    if (!(c & 0x2040))
        level = u16(c & 0x30);
    else if (!(c & 0x40))
        level = u16((c & 0x30) | 0x40);
    else
        level = u16(level & ~0x40u);
    set_position(vm, e, level, x, y);
}

void ActorEngine::show(Vm& vm, std::uint16_t e) {
    // $8FC3A4 für eine neue Figur: noch nicht aktiv, +$2A gesetzt; mit Bit 3 bleibt sie verborgen, mit Bits 4-6 kommt
    // sie ohne Sichtprüfung in die Zeichenkette ($8FC446) und bekommt ihr Animationsskript aus Typ + $32.
    const std::uint16_t st = vm.r16(e + kState);
    if (st & kStateActive) return vm.fail("Figur schon aktiv ($8FC3AE, nicht nachgebaut)");
    if (vm.r16(e + kActive) == 0) return vm.fail("Figur ohne +$2A ($8FC3F8, nicht nachgebaut)");
    if (st & kStateNoScriptMove) return;
    if (!(st & 0x0070)) return vm.fail("Figur ohne Zustandsbits $70 ($8FC40F, nicht nachgebaut)");
    const std::uint16_t rec = vm.r16(e + kRecord);
    if (record_word(vm, rec, 0x07) & 1) return vm.fail("Figur mit Platz in $58AF ($8FC458)");
    vm.w16(kActiveCount, u16(vm.r16(kActiveCount) + 1));
    vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) - 1));
    vm.w16(e + kState, u16(st ^ kStateActiveToggle));
    move_between(vm, e, kAnchorWaiting, kAnchorActive);
    for (const std::uint16_t f : {kSpeed, w(ActorWord::Field78), w(ActorWord::Body), u16(0x08), u16(0x0A)})
        vm.w16(u16(e + f), 0);
    start_animation(vm, e, record_word(vm, rec, 0x32));
}

void ActorEngine::start_animation(Vm& vm, std::uint16_t e, std::uint16_t entry) {
    // $90817B über ActorBlock::start_script: Zeiger und Marke, +$0E = 0, Bank, Warten 1.
    ActorBlock b;
    std::copy_n(vm.mem.begin() + e, ActorBlock::kSize, b.bytes.begin());
    b.start_script(rom_.word(kActions + entry) | static_cast<std::uint32_t>(rom_.byte(kActions + entry + 2u)) << 16);
    std::copy_n(b.bytes.begin(), ActorBlock::kSize, vm.mem.begin() + e);
}

void ActorEngine::set_animation(Vm& vm, std::uint16_t e, std::uint16_t x) {
    // $908124: Richtungsvarianten (Bankwort Bit 15: 2 * +$22, Bit 14: Tabelle $90815B); nur neu starten, wenn Skript
    // oder Bank sich ändern.
    const std::uint16_t flags = rom_.word(kActions + x + 2u);
    if (flags & 0x8000)
        x = u16(x + 2 * vm.r16(e + kFacing));
    else if (flags & 0x4000)
        x = u16(x + rom_.word(kFacingStep + vm.r16(e + kFacing)));
    const std::uint16_t ptr = rom_.word(kActions + x);
    const std::uint8_t bank = rom_.byte(kActions + x + 2u);
    if (ptr == vm.r16(u16(e + actor_field::kAnimLoop)) && bank == vm.mem[e + actor_field::kAnimBank]) return;
    start_animation(vm, e, x);
}

void ActorEngine::set_sprite(Vm& vm, std::uint16_t e, std::uint16_t action, std::uint16_t variant) {
    // SET_SPRITE ($8CE4B1): eine verborgene Nebenfigur (+$2A = 0) übernimmt die Aktion nur mit $23D9 und ohne +$10
    // Bit 3; $23D9 danach 0.
    const bool npc = e < kBoy;
    if (npc && vm.r16(e + kActive) == 0 && ((vm.r16(e + kState) & kStateNoScriptMove) || vm.r16(kActionGate) == 0)) {
        vm.w16(kActionGate, 0);
        return;
    }
    vm.w16(kActionGate, 0);
    vm.w16(e + kDir, 0x0400);
    vm.w16(e + kState, u16((vm.r16(e + kState) | 0x0040) & 0xDFFE));
    vm.w16(e + kFlags, u16(vm.r16(e + kFlags) & 0xFCFF));
    switch (variant) {  // $8CE501
        case 0:
            break;
        case 2:
            vm.w16(e + kFlags, u16(vm.r16(e + kFlags) | 0x0200));
            break;
        case 4:
            vm.w16(e + kFlags, u16(vm.r16(e + kFlags) | 0x0100));
            break;
        case 6:
            vm.w16(e + kState, u16(vm.r16(e + kState) | 0x2000));
            break;
        case 8:
            vm.w16(e + 0x03, 0);
            vm.w16(e + 0x01, 0);
            break;
        case 10:
            vm.w16(e + kState, u16(vm.r16(e + kState) | 0x0001));
            break;
        default:
            return vm.fail(std::format("SET_SPRITE mit Variante {} nicht nachgebaut", variant));
    }
    // $8CE53A: Aktion -> Eintrag ($C4:42D2, mit Bit 15 aus dem Typ + $32).
    const std::uint16_t entry = (action & 0x8000) ? record_word(vm, vm.r16(e + kRecord), (action & 0x7FFFu) + 0x32u)
                                                  : rom_.word(kActionIndex + action);
    set_animation(vm, e, entry);
}

void ActorEngine::npc_palette(Vm& vm, std::uint16_t e) {
    // $90CD19: eigene Paletten aus dem Typ (+$0B Zeile 1, +$09 Zeile 0) oder eine Effektzeile (+$09 allein) oder
    // keine (Palette 4 als Attribut, Zeilenbyte 8).
    const std::uint16_t rec = vm.r16(e + kRecord);
    const std::uint16_t p1 = record_word(vm, rec, 0x0B), p0 = record_word(vm, rec, 0x09);
    if (p1 != 0) {
        if (vm.r16(kPalCache + 2) != p1) {
            vm.w16(kPalCache + 2, p1);
            load_palette(vm, 1, p1);
        }
        if (vm.r16(kPalCache) != p0) {
            vm.w16(kPalCache, p0);
            load_palette(vm, 0, p0);
        }
        vm.w16(kPalKeep, 3);
        vm.w16(e + kPalRow, 0);
        vm.w16(e + kAttr, 0);
        return;
    }
    if (p0 == 0) {
        vm.w16(e + kAttr, 8);
        vm.w16(e + kPalRow, 0x0808);
        return;
    }
    entity_palette(vm, e, p0);
}

void ActorEngine::entity_palette(Vm& vm, std::uint16_t e, std::uint16_t ptr) {
    // $90CD7F: Zeilenbyte vorläufig 4, dann Zeile suchen oder laden ($90CDA3); Attribut und Zeilenbytes = 2 * Zeile.
    vm.w16(e + kPalRow, 0x0404);
    const int row = fx_palette(vm, ptr);
    if (row < 0) return;
    vm.mem[e + kAttr] = static_cast<std::uint8_t>(2 * row);
    vm.mem[e + kPalRow] = static_cast<std::uint8_t>(2 * row);
    vm.mem[e + kPalRow + 1u] = static_cast<std::uint8_t>(2 * row);
}

void ActorEngine::reclaim_palettes(Vm& vm) {
    // $90CE43: Zeilen, die keine Figur der beiden Ketten nennt (+$75) und $1434 nicht schützt, werden frei.
    std::uint16_t keep = vm.r16(kPalKeep);
    for (const std::uint16_t anchor : {kAnchorActive, kAnchorWaiting}) {
        int n = 0;
        for (std::uint16_t e = vm.r16(anchor + kNext); e != 0; e = vm.r16(e + kNext)) {
            if (++n > kListLimit) return vm.fail("Figurenliste ohne Ende ($90CE43)");
            keep |= rom_.word(kRowMask + vm.mem[e + kPalRow + 1u]);
        }
    }
    for (const int row : kFxRowsFree)
        if (!(keep & (1u << row))) vm.w16(u16(kPalCache + 2 * row), 0);
}

int ActorEngine::fx_palette(Vm& vm, std::uint16_t ptr) {
    for (const int row : kFxRowsSearch)
        if (vm.r16(u16(kPalCache + 2 * row)) == ptr) return row;
    reclaim_palettes(vm);
    for (const int row : kFxRowsFree) {
        if (vm.r16(u16(kPalCache + 2 * row)) != 0) continue;
        vm.w16(u16(kPalCache + 2 * row), ptr);
        load_palette(vm, row, ptr);
        return row;
    }
    vm.fail("keine freie OBJ-Palettenzeile ($90CEB5, nicht nachgebaut)");
    return -1;
}

void ActorEngine::load_palette(Vm& vm, int row, std::uint16_t ptr) {
    // $90CF5D: Farben 1-15 in den Palettenpuffer und über die CGRAM-Warteschlange.
    const auto colors = rom_.obj_palette(ptr);
    ObjColorUpload u{129 + 16 * row, std::vector<std::uint16_t>(colors.begin(), colors.end())};
    for (std::size_t i = 0; i < colors.size(); ++i)
        vm.w16(u16(kPalBuffer + 2 * (u.first + static_cast<int>(i))), colors[i]);
    uploads_.push_back(std::move(u));
}

void ActorEngine::release(Vm& vm, std::uint16_t e) {
    // $8FB28F (DEALLOC nach dem Herunterzählen von +$3E).
    if (vm.r16(e + kScript88) != 0) return vm.fail("Figur mit eigenem Skript freigeben ($8FB29D)");
    if (!negative(vm.r16(e + kPath6C))) return vm.fail("Figur mit Wegsuche freigeben ($8FA89A)");
    vm.w16(e + kState14, u16(vm.r16(e + kState14) & 0xF7FF));
    vm.w16(e + kActive, 0);
    if (vm.r16(e + kRefs) == 0) return free_npc(vm, e);
    if (vm.r16(e + kState) & kStateActive) vm.fail("Figur mit Referenzen deaktivieren ($8FB2C4, nicht nachgebaut)");
}

void ActorEngine::free_npc(Vm& vm, std::uint16_t e) {
    // $8FB2CF: aus der Kette nehmen ($8FC4A9), Felder leeren, hinten an die Freiliste.
    if (vm.r16(e + kState) & kStateActive) {
        if (!negative(vm.r16(e + kPath6A))) return vm.fail("Figur mit Wegsuche freigeben ($8FC4BD)");
        vm.w16(kActiveCount, u16(vm.r16(kActiveCount) - 1));
        vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) + 1));
        for (const std::uint16_t f : {w(ActorWord::Field78), kSpeed, kHeight, kHeight2}) vm.w16(u16(e + f), 0);
        vm.w16(e + kState, u16(vm.r16(e + kState) ^ kStateActiveToggle));
        move_between(vm, e, kAnchorActive, kAnchorWaiting);
    }
    vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) - 1));
    vm.w16(kNpcCount2, u16(vm.r16(kNpcCount2) - 1));
    for (const std::uint16_t f :
         {kState, kFlags, kState14, kSpeed, w(ActorWord::SpawnArg), w(ActorWord::Partner), kTimer36, kTimer38, kActive})
        vm.w16(u16(e + f), 0);
    // $8FB310: aus der wartenden Liste lösen (das Original sucht ohne Ende-Prüfung).
    std::uint16_t p = kAnchorWaiting;
    for (int guard = 0; vm.r16(p + kNext) != e; ++guard) {
        p = vm.r16(p + kNext);
        if (p == 0 || guard > kListLimit) return vm.fail(std::format("Figur ${:04X} nicht wartend", e));
    }
    vm.w16(p + kNext, vm.r16(e + kNext));
    std::uint16_t tail = kAnchorFree;
    for (int guard = 0; vm.r16(tail + kNext) != 0; ++guard) {
        if (guard > kListLimit) return vm.fail("Freiliste $3DE3 ohne Ende");
        tail = vm.r16(tail + kNext);
    }
    vm.w16(tail + kNext, e);
    vm.w16(e + kNext, 0);
}

void ActorEngine::color_fade(Vm& vm, const script::ScriptHost::ColorFade& f) {
    // $8CE8B2: rechnet count + 1 Farben aus dem Palettenpuffer nach $7E65F1 und schickt count davon ins CGRAM.
    const auto first = u16(f.first), count = u16(f.count);
    ObjColorUpload u{first, {}};
    for (unsigned i = 0; i <= count; ++i) {
        const std::uint16_t c = script::fade_color(vm.r16(u16(kPalBuffer + 2 * (first + i))), f);
        vm.w16(u16(kFadeBuffer + 2 * (first + i)), c);
        if (i < count) u.colors.push_back(c);
    }
    if (!u.colors.empty()) uploads_.push_back(std::move(u));
}

void ActorEngine::free_motion_block(Vm& vm, std::uint16_t x) {
    // $8F98C7: Steuerblock x zurück in die Freiliste.
    vm.w16(u16(kControlUsed + x), 0);
    vm.w16(u16(kControlLink + x), vm.r16(kControlFree));
    vm.w16(kControlFree, x);
}

void ActorEngine::release_control(Vm& vm, std::uint16_t e) {
    // $8F98AF: Steuerblock aus +$6A freigeben, +$6A = $FFFF.
    const std::uint16_t x = vm.r16(e + kPath6A);
    if (negative(x)) return;
    free_motion_block(vm, x);
    vm.w16(e + kPath6A, 0xFFFF);
}

void ActorEngine::stop_motion(Vm& vm, std::uint16_t e) {
    // $8FA893: laufende Bewegung (+$6C) beenden; wartet ein Skript darauf ($3C1A), bekommt dessen Slot die Bits.
    const std::uint16_t x = vm.r16(e + kPath6C);
    if (!negative(x)) {
        if (const std::uint16_t bits = vm.r16(u16(kMotionWaitBits + x))) {
            const std::uint16_t slot = vm.r16(u16(kMotionWaitSlot + x));
            vm.w16(slot + kSlotWake, u16(vm.r16(slot + kSlotWake) | bits));
        }
        free_motion_block(vm, vm.r16(e + kPath6C));
        vm.w16(e + kPath6C, 0xFFFF);
    }
    vm.w16(e + kState14, vm.r16(e + kState14) & 0xF7FF);
}

void ActorEngine::follow_check(Vm& vm, std::uint16_t x) {
    // $8FA6D4: steht die Figur noch auf dem letzten Punkt der Spur (Lesestelle $3BFF), Bits 4-5 in $3C12, sonst Bit 4
    // aus. Mit Bit 12 genügt ein Abstand unter 2 Pixeln je Achse (Bytevergleich).
    const std::uint16_t y = vm.r16(u16(kFollowRead + x));
    const std::uint16_t flags = vm.r16(u16(kFollowFlags + x));
    bool on_point;
    if (!(flags & 0x1000)) {
        on_point = vm.r16(u16(kTrailPrev + y)) == vm.r16(u16(kFollowAt + x)) &&
                   vm.r16(u16(kTrailPrev + 1 + y)) == vm.r16(u16(kFollowAt + 1 + x));
    } else {
        const auto near = [&](std::uint16_t a, std::uint16_t b) {
            return static_cast<std::uint8_t>(vm.mem[u16(a + y)] - vm.mem[u16(b + x)] + 1) < 3;
        };
        on_point = near(kTrailPrev, kFollowAt) && near(u16(kTrailPrev + 1), u16(kFollowAt + 1));
    }
    vm.w16(u16(kFollowFlags + x), on_point ? u16(flags | 0x0030) : u16(flags & 0xFFEF));
}

std::uint16_t ActorEngine::take_control(Vm& vm, std::uint16_t e) {
    // $8F9828
    if (const std::uint16_t own = vm.r16(e + kPath6A); !negative(own)) return own;
    const std::uint16_t x = vm.r16(kControlFree);
    if (negative(x)) return 0xFFFF;
    vm.w16(kControlFree, vm.r16(u16(kControlLink + x)));
    vm.w16(u16(kControlUsed + x), e);
    vm.w16(e + kPath6A, x);
    vm.w16(u16(kFollowFlags + x), 0);
    reset_follow(vm, e, x);
    return x;
}

void ActorEngine::reset_follow(Vm& vm, std::uint16_t e, std::uint16_t x) {
    // $8F98E8: Folge-Block x auf die Lage der Figur; zwei überlappende Wortzugriffe wie im Original ($3BCA = Wort ab
    // dem Byte vor der Ebene, dann $3BC9 = +$62).
    vm.w16(u16(kFollowWrite + x), x);
    vm.w16(u16(kFollowRead + x), u16(x + 3));
    vm.w16(u16(kFollowCount + x), 0);
    vm.w16(u16(kTrailLevel + x), vm.r16(e + kLevel - 1u));
    vm.w16(u16(kControlLink + x), vm.r16(e + kCellXY));
    vm.w16(u16(kFollowLast + x), 0xFFFF);
    vm.w16(u16(kFollowFlags + x), vm.r16(u16(kFollowFlags + x)) & 0x1000);
    follow_check(vm, x);
}

bool ActorEngine::lag_carry(Vm& vm, int frames) {
    // $8FDBFD: Durchläufe ohne und mit Verzug zählen; der Übertrag der letzten Prüfung geht in den Zufallszug
    // $8FDCCF ($8FDC7A). Beim dritten Durchlauf mit Verzug in Folge setzt das Spiel die Grenze $1078 auf die Zahl
    // der aktiven Figuren, sobald es mindestens fünf sind (in der Titelszene Pass $4D0, Bild 1750).
    bool carry = false;
    if (frames == 1) {
        vm.w16(kLagPasses, 0);
        vm.w16(kSmoothPasses, u16(vm.r16(kSmoothPasses) + 1));
        if (vm.r16(kSmoothPasses) >= 0x0708) {
            carry = vm.r16(kActiveLimit) >= 6;
            if (!carry) vm.w16(kActiveLimit, u16(vm.r16(kActiveLimit) + 1));
        }
    } else {
        vm.w16(kLagPasses, u16(vm.r16(kLagPasses) + 1));
        if (vm.r16(kLagPasses) >= 3) {
            vm.w16(kSmoothPasses, 0);
            vm.w16(kLagPasses, 0);
            const std::uint16_t active = vm.r16(kActiveCount);
            carry = active >= vm.r16(kActiveLimit) || active >= 5;
            if (active < vm.r16(kActiveLimit) && active >= 5) vm.w16(kActiveLimit, active);
        }
    }
    return carry;
}

void ActorEngine::tick_standing(Vm& vm, int frames) {
    const bool carry = lag_carry(vm, frames);
    // $8FDC7A: ein Zufallszug je Durchlauf; die Zelle neben dem Hund, die er auswählt, bleibt in der Titelszene
    // ohne Wirkung. Die seltenen Züge des Zeitgebers $0E9A davor ($8FDBE3) fehlen.
    vm.rand(carry);
    // $8FAF5F für alle Szenen in FieldActors; Zweige ohne Nachbau halten die VM an, statt zu raten.
    const int unsupported = pass_.unsupported();
    pass_.pass(vm.mem, grid ? grid() : CollisionGrid{});
    if (!pass_.error().empty()) return vm.fail("Figurendurchlauf: " + pass_.error());
    if (pass_.unsupported() != unsupported)
        return vm.fail(std::string("Figurendurchlauf ohne Nachbau: ") + pass_.last_unsupported());
    for (const FieldActors::PaletteRequest& r : pass_.palette_requests()) entity_palette(vm, r.actor, r.palette);
}

std::vector<Actor> ActorEngine::actors(const Vm& vm) const {
    std::vector<Actor> out;
    const std::uint16_t prio = vm.r16(kPrioFlag);
    for (std::uint16_t e = vm.r16(kChain); e != 0 && out.size() < kNpcCount + 2u; e = vm.r16(e + kNext))
        out.push_back(actor_from_bytes(vm.mem, e, prio));
    return out;
}

namespace {
std::uint16_t tiles(Vm& v) {
    return u16(v.fetch8() << 3);
}

// $8CE41E: versetzen, außer die Figur hat +$10 Bit 3; mit $23DB >= 0 in diese Ebene ($8FC279), sonst $8FC266.
void teleport(Vm& v, ActorEngine& a, std::uint16_t e, std::uint16_t x, std::uint16_t y) {
    if (v.r16(e + kState) & kStateNoScriptMove) return;
    const std::uint16_t level = v.r16(kSpawnLevel);
    if (negative(level)) return a.place(v, e, x, y);
    v.w16(kSpawnLevel, 0xFFFF);
    a.set_position(v, e, level, x, y);
}

void set_npc_script(Vm& v, std::uint16_t who, std::uint16_t first, std::uint16_t second) {
    // $8CE161. Figur: +$68 = erstes, +$66 = zweites Wort; mit Bit $0400 startet $8CD232 gleich ein Skript für sie.
    if (who >= 0x2000) {
        v.w16(who + w(ActorWord::Talk), first);
        v.w16(who + w(ActorWord::NpcScript), second);
        if (first & 0x0400) v.fail("SET_NPC_SCRIPT mit Skriptstart ($8CD232) ohne Nachbau");
        return;
    }
    // NPC-Nummer n (1-5): $0EA4 + 2(n-1) = erstes Wort, $0EAE + 2(n-1) = zweites oder $FFFF, wenn das erste 0 ist.
    if (who == 0 || who > kNpcSlots) return v.fail(std::format("SET_NPC_SCRIPT mit NPC-Nummer {}", who));
    const std::uint16_t i = u16(2 * (who - 1));
    v.w16(kNpcScriptA + i, first);
    v.w16(kNpcScriptB + i, first ? second : 0xFFFF);
}

void install_moves(Vm& vm, ActorEngine* a) {
    vm.set_op(0x43, [a](Vm& v) {  // TP_ENT_SUB ($8CE40E): Figur, x, y
        const std::uint16_t e = v.expr(), x = v.expr(), y = v.expr();
        teleport(v, *a, e, x, y);
        return true;
    });
    vm.set_op(0x42, [a](Vm& v) {  // TP_ENT_BYTE ($8CE3EF): Figur, x und y in Kacheln
        const std::uint16_t e = v.expr(), x = tiles(v), y = tiles(v);
        teleport(v, *a, e, x, y);
        return true;
    });
    vm.set_op(0x20, [a](Vm& v) {  // TELEPORT_BOTH ($8CDFD9, $8FB3E5): Junge und Hund an x, y in Kacheln
        const std::uint16_t x = tiles(v), y = tiles(v);
        a->teleport_party(v, x, y);
        return true;
    });
    // $8FCD0D: Steuerblock frei, +$10 Bit 5 (steht).
    const auto hold = [a](Vm& v, std::uint16_t e) {
        a->release_control(v, e);
        v.w16(e + kState, u16(v.r16(e + kState) | 0x0020));
    };
    vm.set_op(0x2A, [hold](Vm& v) {  // Figur anhalten ($8CDF50)
        hold(v, v.expr());
        return true;
    });
    vm.set_op(0xC0, [hold](Vm& v) {  // Junge und Hund anhalten ($8CDF0E, Bits 1 und 2)
        hold(v, kBoy);
        hold(v, kDog);
        return true;
    });
    vm.set_op(0x2B, [a](Vm& v) {  // Figur freigeben ($8CDEFA, $8FCCE2)
        const std::uint16_t e = v.expr();
        a->stop_motion(v, e);
        v.w16(e + kState, v.r16(e + kState) & 0xDFDE);
        v.w16(e + kFlags, v.r16(e + kFlags) & 0xFCFF);
        v.w16(e + w(ActorWord::Field78), 0);
        if (e >= kBoy && !negative(v.r16(e + kFollow98))) a->reset_follow(v, e, v.r16(e + kFollow98));
        return true;
    });
}
}  // namespace

void install_actor_ops(Vm& vm, ActorEngine& engine) {
    ActorEngine* a = &engine;
    vm.set_op(0xBA, [a](Vm& v) {  // LOAD_NPC_B ($8CE0DA): Typ, x, y in Kacheln
        const std::uint8_t type = v.fetch8();
        const std::uint16_t x = tiles(v), y = tiles(v);
        a->create(v, a->rom().word(kNpcRecords + 2u * type), x, y);
        return true;
    });
    vm.set_op(0x78, [a](Vm& v) {  // SET_SPRITE ($8CE4B1): Figur, Aktion, Art
        const std::uint16_t e = v.expr(), action = v.fetch16(), kind = v.expr();
        a->set_sprite(v, e, action, kind);
        return true;
    });
    vm.set_op(0x9B, [a](Vm& v) {  // ?DEALLOC ($8CE134)
        const std::uint16_t e = v.expr();
        v.w16(e + kRefs, u16(v.r16(e + kRefs) - 1));
        a->release(v, e);
        return true;
    });
    vm.set_op(0xA9, [](Vm& v) {  // ?OP_2SUB ($8CEAEB): Figur, Wert
        const std::uint16_t e = v.expr();
        flag_op(v, e, v.expr());
        return true;
    });
    // SET_NPC_SCRIPT ($8CE161): Figur oder NPC-Nummer, dann zwei Wörter. Ist bei einer NPC-Nummer das erste 0,
    // überspringt das Original das zweite ungelesen ($8CE1A5); hier wird es gelesen und verworfen, der Zeiger steht
    // danach gleich.
    vm.set_op(0x3F, [](Vm& v) {
        const std::uint16_t who = v.expr(), first = v.fetch16(), second = v.fetch16();
        set_npc_script(v, who, first, second);
        return true;
    });
    // Gesichter ($8CE2E0-$8CE302): +$22 = 0 (Norden), 4 (Osten), 8 (Süden), $0C (Westen).
    for (const auto [op, facing] :
         {std::pair{0x74, 0x0}, std::pair{0x77, 0x4}, std::pair{0x75, 0x8}, std::pair{0x76, 0xC}}) {
        vm.set_op(static_cast<std::uint8_t>(op), [facing](Vm& v) {
            v.w16(v.expr() + kFacing, static_cast<std::uint16_t>(facing));
            return true;
        });
    }
    install_moves(vm, a);
}

}  // namespace evermore
