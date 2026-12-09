#include "scene/actors.h"

#include <array>
#include <exception>
#include <format>
#include <string>

#include "core/bytes.h"
#include "script/memory.h"
#include "script/ops.h"
#include "sprite/actor_fields.h"
#include "sprite/anim.h"
#include "sprite/obj_palette_snes.h"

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
constexpr std::uint16_t kLink86 = 0x86;       // $8FC4B1: Zeiger auf ein Wort, das beim Entfernen 0 wird
constexpr std::uint16_t kStateGone = 0x0008;  // $8FB2C4: besiegt, nur noch von Haltern gebraucht

// ROM
constexpr std::uint32_t kNpcRecords = 0x8EB55A;  // Zeiger je Figurennummer in Bank $8E
constexpr std::uint32_t kRecordBank = 0x8E0000;
constexpr std::uint16_t kRamRecords = 0x2000;                     // Bank $8E darunter: WRAM-Spiegel
constexpr std::uint32_t kActionIndex = 0xC442D2;                  // Aktion -> Eintrag ($8CE53D)
constexpr std::uint32_t kRowMask = 0x80A8A0;                      // Palettenzeile * 2 -> Bitmaske
constexpr std::uint32_t kFxTypes = 0x90D9A9, kFxBank = 0x900000;  // Effektsatz je Typ ($90DCE3)
constexpr std::uint16_t kFxLightning = 0xDB19;                    // Satz des Blitzes, Verteiler $0C -> $90DD49

// Suchfolge der Palettenzeilen für Effekte ($90CDA3) und die freien Zeilen danach ($90CDD2).
constexpr int kFxRowsSearch[] = {4, 5, 0, 1, 2};
constexpr int kFxRowsFree[] = {4, 5, 0, 1};

constexpr std::uint16_t kStateWaiting = 0x0200, kStateActiveToggle = 0x0300, kStateActive = 0x0100;
constexpr std::uint16_t kStateNoScriptMove = 0x0008;

using script::u16;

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

ActorEngine::ActorEngine(Bytes rom) : rom_(rom), pass_(rom) {
    pass_.set_steering(&steering_);
}

template <class F>
void ActorEngine::with_controls(Vm& vm, std::uint16_t e, F&& f) {
    const CollisionGrid g = grid ? grid() : CollisionGrid{};
    const PathContext path = pass_.path_context(g);
    ControlBlocks c(vm.mem, &path);
    FigureRef fig(vm.mem, e);
    f(c, fig);
    if (!c.unsupported.empty()) vm.fail(c.unsupported + " ohne Nachbau");
}

std::vector<ObjColorUpload> ActorEngine::take_uploads() {
    std::vector<ObjColorUpload> out;
    out.swap(uploads_);
    return out;
}

std::uint16_t ActorEngine::attribute_at(std::uint16_t x, std::uint16_t y) const {
    return grid ? grid().attribute_at(x, y) : 0;
}

std::uint16_t ActorEngine::level_at(std::uint16_t x, std::uint16_t y) const {
    return cell_level(attribute_at(x, y));  // $90981A, $8FA8EC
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
    const std::uint16_t level = level_at(x, y);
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
    vm.w16(e + w(ActorWord::Target), vm.r16(kSpawnField24));
    vm.w16(kSpawnField24, 0);
    vm.w16(e + kActive, r(0x0F));
    vm.w16(e + w(ActorWord::Field2C), r(0x11));
    vm.w16(e + w(ActorWord::Leash), r(0x17));
    if (!negative16(vm.r16(kSpawnField40))) vm.w16(e + w(ActorWord::Leash), vm.r16(kSpawnField40));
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
    // $8FC2DF: die Steuerblöcke der Figur (+$6A, +$6C, bei Junge und Hund +$98) bekommen die neue Lage ($8FA784).
    for (const std::uint16_t field : {kPath6A, kPath6C, kFollow98}) {
        if (field == kFollow98 && e < kBoy) continue;
        const std::uint16_t block = vm.r16(e + field);
        if (negative16(block)) continue;
        with_controls(vm, e, [block](ControlBlocks& c, FigureRef& f) { c.moved(f, block); });
    }
}

void ActorEngine::teleport_party(Vm& vm, std::uint16_t x, std::uint16_t y) {
    // $8FB3E5: Ebene aus dem Kollisionswort am Ziel ($8FA8EC), dann Junge und Hund ($0F40, $0F42) dorthin ($8FC279)
    // mit dem Animationsskript ihres Typs + $32, das gleich einen Takt läuft ($9080CE).
    const std::uint16_t level = level_at(x, y);
    for (const std::uint16_t holder : {script::kBoy, script::kDog}) {
        const std::uint16_t e = vm.r16(holder);
        if (e == 0) continue;
        set_position(vm, e, level, x, y);
        start_animation(vm, e, record_word(vm, vm.r16(e + kRecord), 0x32));
        const int unsupported = pass_.unsupported();
        pass_.animate(vm.mem, grid ? grid() : CollisionGrid{}, e);
        if (pass_.unsupported() != unsupported) return vm.fail(pass_.last_unsupported());
        apply_palette_requests(vm);
    }
}

void ActorEngine::pose(Vm& vm, std::uint16_t e, std::uint16_t entry) {
    constexpr std::uint16_t kNoControl = 0x0040, kRepeat = 0x0100;
    vm.w16(e + kState, u16(vm.r16(e + kState) | kNoControl));
    vm.w16(e + kFlags, u16(vm.r16(e + kFlags) | kRepeat));
    set_animation(vm, e, entry);
    const int unsupported = pass_.unsupported();
    pass_.animate(vm.mem, grid ? grid() : CollisionGrid{}, e);
    if (pass_.unsupported() != unsupported) return vm.fail(pass_.last_unsupported());
    apply_palette_requests(vm);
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
    if (st & kStateActive) return vm.fail("Figur schon aktiv ($8FC3AE) ohne Nachbau");
    if (vm.r16(e + kActive) == 0) return vm.fail("Figur ohne +$2A ($8FC3F8) ohne Nachbau");
    if (st & kStateNoScriptMove) return;
    if (!(st & 0x0070) && !visible_now(vm, e)) return;  // $8FC40F: wartet, bis sie eingeblendet wird
    const std::uint16_t rec = vm.r16(e + kRecord);
    if (record_word(vm, rec, 0x07) & 1) return vm.fail("Figur mit Platz in $58AF ($8FC458) ohne Nachbau");
    vm.w16(kActiveCount, u16(vm.r16(kActiveCount) + 1));
    vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) - 1));
    vm.w16(e + kState, u16(st ^ kStateActiveToggle));
    move_between(vm, e, kAnchorWaiting, kAnchorActive);
    for (const std::uint16_t f : {kSpeed, w(ActorWord::Behaviour), w(ActorWord::Body), u16(0x08), u16(0x0A)})
        vm.w16(u16(e + f), 0);
    start_animation(vm, e, record_word(vm, rec, 0x32));
}

bool ActorEngine::visible_now(const Vm& vm, std::uint16_t e) const {
    // $8FC40F: ohne Bewegung, bei vielen aktiven Figuren ($1072 + 2 >= $1078) und ohne +$8C nur, wenn sie im
    // Ausschnitt ($59, $5B) bis 16 Pixel davor liegt.
    if (!negative16(vm.r16(e + kPath6C))) return true;
    if (u16(vm.r16(kActiveCount) + 2) < vm.r16(kActiveLimit)) return true;
    if (vm.r16(e + w(ActorWord::Field8C)) != 0) return true;
    const auto inside = [](std::uint16_t d) { return !cmp_negative(d, 0xFFF0) && cmp_negative(d, 0x0110); };
    return inside(u16(vm.r16(e + kX) - vm.r16(script::kScrollX))) &&
           inside(u16(vm.r16(e + kY) - vm.r16(script::kScrollY)));
}

void ActorEngine::start_animation(Vm& vm, std::uint16_t e, std::uint16_t entry) {
    // $90817B über ActorBlock::start_script: Zeiger und Marke, +$0E = 0, Bank, Warten 1.
    ActorBlock b;
    std::copy_n(vm.mem.begin() + e, ActorBlock::kSize, b.bytes.begin());
    b.start_script(action_script(rom_, entry));
    std::copy_n(b.bytes.begin(), ActorBlock::kSize, vm.mem.begin() + e);
}

void ActorEngine::set_animation(Vm& vm, std::uint16_t e, std::uint16_t x) {
    // $908124: Richtungsvarianten (Bankwort Bit 15: 2 * +$22, Bit 14: Tabelle $90815B); nur neu starten, wenn Skript
    // oder Bank sich ändern.
    x = facing_entry(rom_, x, vm.r16(e + kFacing));
    const std::uint32_t script = action_script(rom_, x);
    const auto ptr = static_cast<std::uint16_t>(script);
    const auto bank = static_cast<std::uint8_t>(script >> 16);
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
            return vm.fail(std::format("SET_SPRITE mit Variante {} ohne Nachbau", variant));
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
    vm.fail("keine freie OBJ-Palettenzeile ($90CEB5) ohne Nachbau");
    return -1;
}

void ActorEngine::load_palette(Vm& vm, int row, std::uint16_t ptr) {
    // $90CF5D: Farben 1-15 in den Palettenpuffer und über die CGRAM-Warteschlange.
    const auto colors = rom_.obj_palette(ptr);
    ObjColorUpload u{ObjPaletteSnes::row_first_color(row), std::vector<std::uint16_t>(colors.begin(), colors.end())};
    for (std::size_t i = 0; i < colors.size(); ++i)
        vm.w16(u16(kPalBuffer + 2 * (u.first + static_cast<int>(i))), colors[i]);
    uploads_.push_back(std::move(u));
}

void ActorEngine::release(Vm& vm, std::uint16_t e) {
    // $8FB28F: wartende Skripte wecken (+$88, und die der Bewegung in $8FA893), HP 0.
    if (const std::uint16_t slot = vm.r16(e + kScript88)) {
        script::wake_slot(vm.mem, slot, vm.r16(e + kScript88 + 2));
        vm.w16(e + kScript88, 0);
        vm.w16(e + kScript88 + 2, 0);
    }
    stop_motion(vm, e);
    vm.w16(e + kActive, 0);
    if (vm.r16(e + kRefs) == 0) return free_npc(vm, e);
    if (!(vm.r16(e + kState) & kStateActive)) return;
    vm.w16(e + kState, u16(vm.r16(e + kState) | kStateGone));
    deactivate(vm, e);
}

void ActorEngine::deactivate(Vm& vm, std::uint16_t e) {
    vm.w16(kActiveCount, u16(vm.r16(kActiveCount) - 1));
    vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) + 1));
    if (const std::uint16_t link = vm.r16(e + kLink86)) {
        vm.w16(link, 0);
        vm.w16(e + kLink86, 0);
    }
    release_control(vm, e);  // +$6A
    for (const std::uint16_t f : {w(ActorWord::Behaviour), kSpeed, kHeight, kHeight2}) vm.w16(u16(e + f), 0);
    vm.w16(e + kState, u16(vm.r16(e + kState) ^ kStateActiveToggle));
    move_between(vm, e, kAnchorActive, kAnchorWaiting);
}

void ActorEngine::free_npc(Vm& vm, std::uint16_t e) {
    // $8FB2CF: Bewegungsblock frei, aus der Kette nehmen ($8FC4A9), Felder leeren, hinten an die Freiliste.
    drop_motion(vm, e);
    if (vm.r16(e + kState) & kStateActive) deactivate(vm, e);
    vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) - 1));
    vm.w16(kNpcCount2, u16(vm.r16(kNpcCount2) - 1));
    for (const std::uint16_t f :
         {kState, kFlags, kState14, kSpeed, w(ActorWord::Target), w(ActorWord::Partner), kTimer36, kTimer38, kActive})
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

void ActorEngine::release_control(Vm& vm, std::uint16_t e) {
    with_controls(vm, e, [](ControlBlocks& c, FigureRef& f) { c.release(f); });
}

void ActorEngine::stop_motion(Vm& vm, std::uint16_t e) {
    with_controls(vm, e, [](ControlBlocks& c, FigureRef& f) { c.stop_motion(f); });
}

void ActorEngine::drop_motion(Vm& vm, std::uint16_t e) {
    with_controls(vm, e, [](ControlBlocks& c, FigureRef& f) { c.drop_motion(f); });
}

std::uint16_t ActorEngine::take_control(Vm& vm, std::uint16_t e) {
    std::uint16_t x = 0xFFFF;
    with_controls(vm, e, [&x](ControlBlocks& c, FigureRef& f) { x = c.take_path(f); });
    return x;
}

void ActorEngine::reset_follow(Vm& vm, std::uint16_t e, std::uint16_t x) {
    with_controls(vm, e, [x](ControlBlocks& c, FigureRef& f) { c.reset_follow(f, x); });
}

void ActorEngine::walk_to(Vm& vm, std::uint16_t e, std::uint16_t x, std::uint16_t y, bool direct) {
    std::optional<std::uint8_t> trail;
    if (!direct) trail = static_cast<std::uint8_t>(level_at(x, y));
    with_controls(vm, e, [&](ControlBlocks& c, FigureRef& f) { c.walk_to(f, vm.slot(), x, y, trail); });
}

std::uint16_t ActorEngine::wait_bits(Vm& vm, std::uint16_t e) {
    std::uint16_t bits = 0;
    with_controls(vm, e, [&](ControlBlocks& c, FigureRef& f) { bits = c.wait_bits(f, vm.slot()); });
    return bits;
}

void ActorEngine::tick_standing(Vm& vm, int frames) {
    pass_random(vm, frames);
    // $8FAF5F für alle Szenen in FieldActors; Zweige ohne Nachbau halten die VM an, statt zu raten.
    const int unsupported = pass_.unsupported();
    pass_.pass(vm.mem, grid ? grid() : CollisionGrid{});
    if (!pass_.error().empty()) return vm.fail("Figurendurchlauf: " + pass_.error());
    if (pass_.unsupported() != unsupported)
        return vm.fail(std::string("Figurendurchlauf ohne Nachbau: ") + pass_.last_unsupported());
    after_figures(vm);
}

void ActorEngine::tick_player(Vm& vm, std::uint16_t held, int frames) {
    // Den Zeitgeber ziehen nur Karten mit Spielerfigur: im Titel und Vorspann hängt sein Takt am Zufall der
    // Leerlaufschleife, den die Engine nicht nachbaut; dort verschöbe er nur die Formen der Blitze und das Beben.
    timer_random(vm);
    pass_random(vm, frames);
    pass_.figures(vm.mem, held, grid ? grid() : CollisionGrid{});
    if (!pass_.error().empty()) return vm.fail("Figurendurchlauf: " + pass_.error());
    after_figures(vm);
}

// $90CED9: Figuren beider Ketten, die gerade in Zeile row stehen (+$74), gehen zurück in ihre eigene (+$75). Die
// bittende Figure keeper hat die Zeile eben erst bekommen und bleibt.
void ActorEngine::leave_row(Vm& vm, int row, std::uint16_t keeper) {
    for (const std::uint16_t anchor : {kAnchorActive, kAnchorWaiting}) {
        int n = 0;
        for (std::uint16_t e = vm.r16(anchor + kNext); e != 0; e = vm.r16(e + kNext)) {
            if (++n > kListLimit) return vm.fail("Figurenliste ohne Ende ($90CEF9)");
            if (e == keeper || vm.mem[e + kPalRow] != 2 * row) continue;
            vm.mem[e + kPalRow] = vm.mem[e + kPalRow + 1u];
            vm.mem[e + kAttr] = vm.mem[e + kPalRow + 1u];
        }
    }
}

void ActorEngine::apply_palette_requests(Vm& vm) {
    for (const FieldActors::PaletteRequest& r : pass_.palette_requests()) {
        if (r.row < 0) {
            entity_palette(vm, r.actor, r.palette);
            continue;
        }
        const auto cache = static_cast<std::uint16_t>(kPalCache + 2 * r.row);
        if (vm.r16(cache) == r.palette) continue;
        if (r.row == 2) leave_row(vm, r.row, r.actor);  // $90CED9 (Befehl $4A)
        vm.w16(cache, r.palette);
        load_palette(vm, r.row, r.palette);
    }
}

void ActorEngine::after_figures(Vm& vm) {
    apply_palette_requests(vm);
    bolt_draws_.clear();
    if (before_bolts) before_bolts(vm);
    Fight fight(vm.mem, rom_, pass_.combat_rom());
    EffectTick tick{bolt_draws_};
    tick_effects(vm.mem, rom_, fight, tick);
    if (!tick.error.empty()) vm.fail(tick.error);
    for (const std::string& what : {tick.unsupported, fight.unsupported()})
        if (!what.empty()) pass_.note(what);
}

void ActorEngine::spawn_bolt(Vm& vm) {
    std::uint16_t p[8];
    for (std::uint16_t& v : p) v = vm.expr();
    const std::uint16_t type = rom_.word(kFxTypes + p[0]);
    if (type != kFxLightning) return vm.fail(std::format("Effekt-Typ ${:04X} ($90DCE3) ohne Nachbau", type));
    const auto r = [&](unsigned off) { return rom_.word(kFxBank | u16(type + off)); };
    if (r(0x00) != 0 || r(0x0A) != 0x000C) return vm.fail("Blitzsatz $90:DB19 unerwartet");
    BoltLaunch bolt{p[1], p[2], p[3], p[4], p[5], p[6], p[7], vm.r16(p[1] + kAttr)};
    if (r(0x02)) {
        const int row = fx_palette(vm, r(0x02));
        if (row < 0) return;
        bolt.attributes = u16(2 * row);
    }
    bolt.power = r(0x16);
    bolt.kind = r(0x14);
    add_bolt(vm.mem, bolt, Fight(vm.mem, rom_, pass_.combat_rom()));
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
    if (negative16(level)) return a.place(v, e, x, y);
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
    if (who == 0 || who > kNpcSlots) return v.fail(std::format("SET_NPC_SCRIPT mit NPC-Nummer {} ohne Nachbau", who));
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
    // $8FCCE2: Bewegung beendet, Bits 0/5 in +$10 und 8/9 in +$12 aus, Folge von Junge und Hund auf die Figur.
    const auto let_go = [a](Vm& v, std::uint16_t e) {
        a->stop_motion(v, e);
        v.w16(e + kState, v.r16(e + kState) & 0xDFDE);
        v.w16(e + kFlags, v.r16(e + kFlags) & 0xFCFF);
        v.w16(e + w(ActorWord::Behaviour), 0);
        if (e >= kBoy && !negative16(v.r16(e + kFollow98))) a->reset_follow(v, e, v.r16(e + kFollow98));
    };
    vm.set_op(0x2A, [hold](Vm& v) {  // Figur anhalten ($8CDF50)
        hold(v, v.expr());
        return true;
    });
    vm.set_op(0x2B, [let_go](Vm& v) {  // Figur freigeben ($8CDEFA)
        let_go(v, v.expr());
        return true;
    });
    // $8CDF1A/$8CDEC4: Bit 3 die Figur des Skripts (Slot +$0D), Bit 0 Junge, Bit 1 Hund. $BC/$BE/$C0 halten an,
    // $BD/$BF/$C1 geben frei.
    const auto masked = [](Vm& v, unsigned mask, const auto& f) {
        if (mask & 8)
            if (const std::uint16_t e = v.r16(v.slot() + script::kSlotEntity)) f(v, e);
        if (mask & 1) f(v, kBoy);
        if (mask & 2) f(v, kDog);
    };
    for (const auto [op, mask] : {std::pair{0xBC, 1u}, std::pair{0xBE, 2u}, std::pair{0xC0, 3u}})
        vm.set_op(static_cast<std::uint8_t>(op), [hold, masked, mask](Vm& v) {
            masked(v, mask, hold);
            return true;
        });
    // $2C/$2D ($8CDF13/$8CDEBD): dasselbe mit der Maske als Operandbyte statt fest.
    vm.set_op(0x2C, [hold, masked](Vm& v) {
        masked(v, v.fetch8(), hold);
        return true;
    });
    vm.set_op(0x2D, [let_go, masked](Vm& v) {
        masked(v, v.fetch8(), let_go);
        return true;
    });
    for (const auto [op, mask] : {std::pair{0xBD, 1u}, std::pair{0xBF, 2u}, std::pair{0xC1, 3u}})
        vm.set_op(static_cast<std::uint8_t>(op), [let_go, masked, mask](Vm& v) {
            masked(v, mask, let_go);
            return true;
        });
}

// Figuren anlegen und freigeben, Blitz.
void install_spawn_ops(Vm& vm, ActorEngine* a) {
    vm.set_op(0xBA, [a](Vm& v) {  // LOAD_NPC_B ($8CE0DA): Typ, x, y in Kacheln
        const std::uint8_t type = v.fetch8();
        const std::uint16_t x = tiles(v), y = tiles(v);
        a->create(v, a->rom().word(kNpcRecords + 2u * type), x, y);
        return true;
    });
    // LOAD_NPC ($8CE0ED) und SPAWN_NPC ($8CE09B) enden beide in $8CE11A: Versatz in der Typtabelle, Zustandsbits
    // (DP $08), x, y; $3C nennt die Lage als Bytes in Kacheln, $A2 als Ausdrücke in Pixeln.
    const auto load = [a](Vm& v, std::uint16_t offset, std::uint16_t flags, std::uint16_t x, std::uint16_t y) {
        if (flags & 0x8000) {
            v.fail("Figur anlegen mit Bit 15 ($8FDE42) ohne Nachbau");
            return false;
        }
        a->create(v, a->rom().word(kNpcRecords + offset), x, y, flags);
        return true;
    };
    vm.set_op(0x3C, [load](Vm& v) {
        const std::uint16_t offset = v.fetch16(), flags = v.fetch16();
        const std::uint16_t x = tiles(v), y = tiles(v);
        return load(v, offset, flags, x, y);
    });
    vm.set_op(0xA2, [load](Vm& v) {
        const std::uint16_t offset = v.fetch16(), flags = v.fetch16();
        const std::uint16_t x = v.expr(), y = v.expr();
        return load(v, offset, flags, x, y);
    });
    vm.set_op(0x9B, [a](Vm& v) {  // ?DEALLOC ($8CE134)
        const std::uint16_t e = v.expr();
        v.w16(e + kRefs, u16(v.r16(e + kRefs) - 1));
        a->release(v, e);
        return true;
    });
    vm.set_op(0xB5, [a](Vm& v) {  // Blitz ($8CEC1C)
        a->spawn_bolt(v);
        return true;
    });
}

// Bild, Flags, Gespräch und Blickrichtung einer Figur.
void install_look_ops(Vm& vm, ActorEngine* a) {
    vm.set_op(0x78, [a](Vm& v) {  // SET_SPRITE ($8CE4B1): Figur, Aktion, Art
        const std::uint16_t e = v.expr(), action = v.fetch16(), kind = v.expr();
        a->set_sprite(v, e, action, kind);
        return true;
    });
    vm.set_op(0x79, [a](Vm& v) {  // SET_SPRITE2 ($8CE557): wie $78, dann wartet der Slot auf das Ende der Animation
        const std::uint16_t e = v.expr(), action = v.fetch16(), kind = v.expr();
        a->set_sprite(v, e, action, kind);
        if (v.r16(e + kScript88) != 0) return false;
        constexpr std::uint16_t kAnimEndBit = 0x20;  // Animationsbefehl $53 weckt mit +$8A
        v.w16(e + kScript88, v.slot());
        v.w16(e + w(ActorWord::ScriptArg), kAnimEndBit);
        v.set_state(static_cast<std::uint16_t>(script::SlotState::WaitEvents), kAnimEndBit);
        v.w16(v.slot() + script::kSlotEvents, 0);
        return false;
    });
    vm.set_op(0xA9, [](Vm& v) {  // ?OP_2SUB ($8CEAEB): Figur, Wert
        const std::uint16_t e = v.expr();
        flag_op(v, e, v.expr());
        return true;
    });
    vm.set_op(0x3D, [](Vm& v) {  // SET_NPC_TALK ($8CE14C): Figur, Skriptnummer; ansprechbar (+$68 = Bit 6)
        const std::uint16_t e = v.expr();
        v.w16(e + w(ActorWord::NpcScript), v.fetch16());
        constexpr std::uint16_t kTalkable = 0x0040;
        v.w16(e + w(ActorWord::Talk), kTalkable);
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
    // $70 FACE_ENT / $71 FACE_EACH ($8CE30E/$8CE31E, Unterprogramm $8CE334): die erste Figur schaut zur zweiten, bei
    // $71 schaut die zweite in die Gegenrichtung. Der größere Abstand entscheidet, bei Gleichstand die Senkrechte.
    const auto face_to = [](Vm& v, std::uint16_t who, std::uint16_t target) {
        const int dx = static_cast<std::int16_t>(v.r16(who + kX) - v.r16(target + kX));
        const int dy = static_cast<std::int16_t>(v.r16(who + kY) - v.r16(target + kY));
        const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        const std::uint16_t facing = ay >= ax ? (dy >= 0 ? 0 : 8) : (dx >= 0 ? 0x0C : 4);
        v.w16(who + kFacing, facing);
        return facing;
    };
    vm.set_op(0x70, [face_to](Vm& v) {
        const std::uint16_t who = v.expr(), target = v.expr();
        face_to(v, who, target);
        return true;
    });
    vm.set_op(0x71, [face_to](Vm& v) {
        const std::uint16_t who = v.expr(), target = v.expr();
        v.w16(target + kFacing, face_to(v, who, target) ^ 8);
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
}
}  // namespace

void install_actor_ops(Vm& vm, ActorEngine& engine) {
    install_spawn_ops(vm, &engine);
    install_look_ops(vm, &engine);
    install_moves(vm, &engine);
    install_walk_ops(vm, engine);
}

}  // namespace evermore
