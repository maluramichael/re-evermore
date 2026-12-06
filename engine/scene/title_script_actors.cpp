#include "scene/title_script_actors.h"

#include <format>

#include "sprite/anim.h"

namespace evermore {

using script::Vm;

namespace {

// Figurenblöcke der Nebenfiguren und ihre Listen (Anker: das Wort +$5E des Ankers ist der Listenkopf).
constexpr std::uint16_t kNpcFirst = 0x3DE5, kNpcSize = 0x8E, kNpcCount = 0x1D;  // $8FB18B
constexpr std::uint16_t kAnchorActive = 0x3D81;                                 // +$5E = $3DDF, gezeichnete Kette
constexpr std::uint16_t kAnchorWaiting = 0x3D83;  // +$5E = $3DE1, angelegt, noch nicht aktiv
constexpr std::uint16_t kAnchorFree = 0x3D85;     // +$5E = $3DE3, frei
constexpr std::uint16_t kNext = 0x5E;

// Felder eines Figurenblocks (secret-of-evermore-re docs/sprites.md "Entity block").
constexpr std::uint16_t kAttr = 0x0C, kState = 0x10, kFlags = 0x12, kState14 = 0x14, kSpeed = 0x16;
constexpr std::uint16_t kLevel = 0x18, kX = 0x1A, kY = 0x1C, kHeight = 0x1E, kHeight2 = 0x20, kFacing = 0x22;
constexpr std::uint16_t kHomeX = 0x26, kHomeY = 0x28, kActive = 0x2A, kDir = 0x2E, kTimer36 = 0x36;
constexpr std::uint16_t kTimer38 = 0x38, kCell = 0x3A, kVis = 0x3C, kRefs = 0x3E, kRecord = 0x60, kCellXY = 0x62;
constexpr std::uint16_t kField64 = 0x64, kPath6A = 0x6A, kPath6C = 0x6C, kPalRow = 0x74, kScript88 = 0x88;

// Spielvariablen
constexpr std::uint16_t kActiveCount = 0x1072, kWaitingCount = 0x1074, kNpcCount2 = 0x1076, kActiveLimit = 0x1078;
constexpr std::uint16_t kLagPasses = 0x107C, kSmoothPasses = 0x107E;
constexpr std::uint16_t kPalCache = 0x127A, kPalKeep = 0x1434;
constexpr std::uint16_t kPalBuffer = 0x6187, kFadeBuffer = 0x65F1;  // $7E6187: Farbe 0; $7E65F1: Blendziel
constexpr std::uint16_t kSpawnLevel = 0x23DB, kSpawnHomeX = 0x23DF, kSpawnHomeY = 0x23E1, kSpawnField40 = 0x23DD;
constexpr std::uint16_t kSpawnField24 = 0x2533, kActionGate = 0x23D9, kLastNpc = 0x0341;
constexpr std::uint16_t kPrioFlag = 0x23C1;

// ROM
constexpr std::uint32_t kNpcRecords = 0x8EB55A;  // Zeiger je Figurennummer in Bank $8E
constexpr std::uint32_t kRecordBank = 0x8E0000;
constexpr std::uint32_t kActions = 0xC40000;      // 3 Byte je Eintrag: Skript (16 Bit), Bank/Kennbits
constexpr std::uint32_t kActionIndex = 0xC442D2;  // Aktion -> Eintrag ($8CE53D)
constexpr std::uint32_t kFacingStep = 0x90815B;   // $908130: Eintrag je Blickrichtung
constexpr std::uint32_t kRowMask = 0x80A8A0;      // Palettenzeile * 2 -> Bitmaske
constexpr std::uint32_t kFxTypes = 0x90D9A9, kFxBank = 0x900000;
constexpr std::uint16_t kFxLightning = 0xDB19;  // Satz des Blitzes, Verteiler $0C -> $90DD49

// Suchfolge der Palettenzeilen für Effekte ($90CDA3) und die freien Zeilen danach ($90CDD2).
constexpr int kFxRowsSearch[] = {4, 5, 0, 1, 2};
constexpr int kFxRowsFree[] = {4, 5, 0, 1};

constexpr std::uint16_t kStateWaiting = 0x0200, kStateActiveToggle = 0x0300, kStateActive = 0x0100;

std::uint16_t u16(unsigned v) {
    return static_cast<std::uint16_t>(v);
}

}  // namespace

TitleActors::TitleActors(Bytes rom, Field& field) : rom_bytes_(rom), rom_(rom), field_(field) {}

std::vector<ObjColorUpload> TitleActors::take_uploads() {
    std::vector<ObjColorUpload> out;
    out.swap(uploads);
    return out;
}

void TitleActors::reset(Vm& vm, std::span<const std::uint16_t> obj_cgram) {
    // $8FB15D: Freiliste aller Blöcke in Reihenfolge, Ketten leer, Zähler 0; $90DC44: Effekte frei.
    for (std::uint16_t k = 0; k < kNpcCount; ++k) {
        const auto e = u16(kNpcFirst + k * kNpcSize);
        vm.w16(e + kNext, k + 1 < kNpcCount ? u16(e + kNpcSize) : 0);
    }
    vm.w16(kAnchorFree + kNext, kNpcFirst);
    vm.w16(kAnchorActive + kNext, 0);
    vm.w16(kAnchorWaiting + kNext, 0);
    // Zähler nach dem ersten Durchlauf der Karte (WRAM-Abzug von Bild 507): Junge und Hund aktiv, Grenze 6, ein
    // Durchlauf ohne Verzug. Den Kartenlader dahinter baut die Titelszene nicht Schritt für Schritt nach.
    vm.w16(kActiveCount, 2);
    vm.w16(kWaitingCount, 0);
    vm.w16(kNpcCount2, 2);
    vm.w16(kActiveLimit, 6);
    vm.w16(kLagPasses, 0);
    vm.w16(kSmoothPasses, 0);
    vm.w16(kSpawnField24, 0);
    vm.w16(kSpawnHomeX, 0x8000);
    vm.w16(kSpawnHomeY, 0x8000);
    vm.w16(kSpawnLevel, 0xFFFF);
    vm.w16(kSpawnField40, 0xFFFF);
    for (std::size_t i = 0; i < obj_cgram.size() && i < 128; ++i)
        vm.w16(u16(kPalBuffer + 2 * (128 + static_cast<unsigned>(i))), obj_cgram[i]);
    bolts_.clear();
}

std::uint16_t TitleActors::cell_of(std::uint16_t x, std::uint16_t y) const {
    // $90981A: Zellindex * 2 aus der Lage (Breite aus dem Kartenkopf, $08EE).
    const int w = field_.room().width;
    return u16(2 * (((y & 0x0FF0) >> 4) * w + ((x & 0x0FF0) >> 4)));
}

std::uint16_t TitleActors::collision(const Vm&, std::uint16_t x, std::uint16_t y) const {
    const int cell = cell_of(x, y) / 2;
    const int k = cell < static_cast<int>(field_.cells.size())
                      ? (field_.cells[static_cast<std::size_t>(cell)] - field_.record_base()) / 8
                      : -1;
    if (k < 0 || static_cast<std::size_t>(k) >= field_.room().stamps.size()) return 0;
    return field_.room().stamps[static_cast<std::size_t>(k)].collision;
}

void TitleActors::move(Vm& vm, std::uint16_t e, std::uint16_t from, std::uint16_t to) {
    // $8FB24C: e aus der Liste ab Anker from lösen und vorn an die Liste ab Anker to hängen.
    std::uint16_t p = from;
    for (int guard = 0; vm.r16(p + kNext) != e; ++guard) {
        p = vm.r16(p + kNext);
        if (p == 0 || guard > kNpcCount + 2) return vm.fail(std::format("Figur ${:04X} nicht in der Liste", e));
    }
    vm.w16(p + kNext, vm.r16(e + kNext));
    vm.w16(e + kNext, vm.r16(to + kNext));
    vm.w16(to + kNext, e);
}

std::uint16_t TitleActors::load_npc(Vm& vm, std::uint8_t id, std::uint16_t x, std::uint16_t y) {
    // $8CE0DA LOAD_NPC_B: Satz aus $8E:B55A, Lage in Achtelzellen; $8FA8E4 Ebene aus der Kollision der Zelle.
    const std::uint16_t rec = rom_.word(kNpcRecords + 2u * id);
    const std::uint16_t c = collision(vm, x, y);
    const auto level = u16((c & 0x2000) ? ((c & 0x30) | 0x40) : (c & 0x30));
    // $8FB26F: Block aus der Freiliste vorn in die wartende Liste.
    const std::uint16_t e = vm.r16(kAnchorFree + kNext);
    if (e == 0) {
        vm.fail("keine freie Nebenfigur ($3DE3)");
        return 0;
    }
    vm.w16(kAnchorFree + kNext, vm.r16(e + kNext));
    vm.w16(e + kNext, vm.r16(kAnchorWaiting + kNext));
    vm.w16(kAnchorWaiting + kNext, e);
    vm.w16(e + kState, kStateWaiting);
    init_npc(vm, e, rec, x, y);
    place(vm, e, x, y, level);
    activate(vm, e);
    npc_palette(vm, e);
    vm.w16(kLastNpc, e);
    return e;
}

void TitleActors::init_npc(Vm& vm, std::uint16_t e, std::uint16_t rec, std::uint16_t x, std::uint16_t y) {
    // $8FB055: Felder belegen (die Ebene $44 bestimmt $8FA8EC vorher, load_npc).
    const auto r = [&](unsigned off) { return rom_.word(kRecordBank | u16(rec + off)); };
    vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) + 1));
    vm.w16(kNpcCount2, u16(vm.r16(kNpcCount2) + 1));
    vm.w16(e + kRecord, rec);
    vm.w16(e + kState, u16(vm.r16(e + kState) | r(0x05)));
    vm.w16(e + kFacing, 8);
    for (const int f : {0x46, 0x4C, 0x52, 0x58, 0x6A, 0x6C, 0x66}) vm.w16(u16(e + f), 0xFFFF);
    for (const int f : {0x06, 0x08, 0x0A, 0x3E, 0x12, 0x14, 0x82, 0x42, 0x44, 0x48, 0x4A, 0x4E, 0x50, 0x54, 0x56,
                        0x5A, 0x5C, 0x68, 0x64, 0x76, 0x78, 0x7A, 0x7C, 0x7E, 0x1E, 0x20, 0x80, 0x36, 0x38, 0x8C})
        vm.w16(u16(e + f), 0);
    vm.w16(0x15D4, 0);
    vm.w16(0x08EA, 0);
    vm.w16(e + kDir, 0x0400);
    vm.w16(e + 0x24, vm.r16(kSpawnField24));
    vm.w16(kSpawnField24, 0);
    vm.w16(e + kActive, r(0x0F));
    vm.w16(e + 0x2C, r(0x11));
    vm.w16(e + 0x40, r(0x17));
    if (!(vm.r16(kSpawnField40) & 0x8000)) vm.w16(e + 0x40, vm.r16(kSpawnField40));
    // $8FB129: Heimat aus $23DF/$23E1, wenn gesetzt, sonst die Lage.
    if (vm.r16(kSpawnHomeX) != 0x8000) {
        vm.w16(e + kHomeX, vm.r16(kSpawnHomeX));
        vm.w16(e + kHomeY, vm.r16(kSpawnHomeY));
        vm.w16(kSpawnHomeX, 0x8000);
        vm.w16(kSpawnHomeY, 0x8000);
    } else {
        vm.w16(e + kHomeX, x);
        vm.w16(e + kHomeY, y);
    }
}

void TitleActors::place(Vm& vm, std::uint16_t e, std::uint16_t x, std::uint16_t y, std::uint16_t level) {
    // $8FC279: Ebene, Lage, Zelle und ihr Kollisionswort.
    vm.w16(e + kLevel, level);
    vm.w16(e + kX, x);
    vm.w16(e + kY, y);
    const auto col = u16((x >> 4) & 0xFF);
    vm.w16(e + kCellXY, u16(((y << 4) & 0xFF00) | col));
    // Zelle und Kollisionswort: der Vergleich mit $08EF in $8FC28E greift nur für Zeile 0; die Abzüge (Bilder
    // 1636, 1855, 1860) zeigen die Zelle der Lage, wie sie der Bewegungsteil nachträgt.
    if (col < field_.room().width) {
        vm.w16(e + kCell, cell_of(x, y));
        vm.w16(e + kVis, collision(vm, x, y));
    }
}

void TitleActors::activate(Vm& vm, std::uint16_t e) {
    // $8FC3A4 auf dem Weg der Titelfiguren: noch nicht aktiv, +$2A gesetzt, Zustandsbits $70 -> $8FC446.
    const std::uint16_t st = vm.r16(e + kState);
    if (st & kStateActive) return vm.fail("Nebenfigur schon aktiv ($8FC3AE, nicht nachgebaut)");
    if (vm.r16(e + kActive) == 0) return vm.fail("Nebenfigur ohne +$2A ($8FC3F8, nicht nachgebaut)");
    if (st & 0x0008) return;
    if (!(st & 0x0070)) return vm.fail("Nebenfigur ohne Zustandsbits $70 ($8FC40F, nicht nachgebaut)");
    const std::uint16_t rec = vm.r16(e + kRecord);
    if (rom_.word(kRecordBank | u16(rec + 0x07)) & 1) return vm.fail("Nebenfigur mit Platz in $58AF ($8FC458)");
    vm.w16(kActiveCount, u16(vm.r16(kActiveCount) + 1));
    vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) - 1));
    vm.w16(e + kState, u16(st ^ kStateActiveToggle));
    move(vm, e, kAnchorWaiting, kAnchorActive);
    for (const std::uint16_t f :
         {kSpeed, std::uint16_t{0x78}, std::uint16_t{0x06}, std::uint16_t{0x08}, std::uint16_t{0x0A}})
        vm.w16(u16(e + f), 0);
    ActorBlock b;
    std::copy_n(vm.mem.begin() + e, ActorBlock::kSize, b.bytes.begin());
    const std::uint16_t entry = rom_.word(kRecordBank | u16(rec + 0x32));
    b.start_script(rom_.word(kActions + entry) | static_cast<std::uint32_t>(rom_.byte(kActions + entry + 2u)) << 16);
    std::copy_n(b.bytes.begin(), ActorBlock::kSize, vm.mem.begin() + e);
}

void TitleActors::npc_palette(Vm& vm, std::uint16_t e) {
    // $90CD19: eigene Paletten aus dem Satz (+$0B Zeile 1, +$09 Zeile 0) oder eine Effektzeile (+$09 allein) oder
    // keine (Palette 4 als Attribut, Zeilenbyte 8).
    const std::uint16_t rec = vm.r16(e + kRecord);
    const std::uint16_t p1 = rom_.word(kRecordBank | u16(rec + 0x0B)), p0 = rom_.word(kRecordBank | u16(rec + 0x09));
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

void TitleActors::entity_palette(Vm& vm, std::uint16_t e, std::uint16_t ptr) {
    // $90CD7F: Zeilenbyte vorläufig 4, dann Zeile suchen oder laden ($90CDA3); Attribut und Zeilenbytes = 2 * Zeile.
    vm.w16(e + kPalRow, 0x0404);
    const int row = fx_palette(vm, ptr);
    if (row < 0) return;
    vm.mem[e + kAttr] = static_cast<std::uint8_t>(2 * row);
    vm.mem[e + kPalRow] = static_cast<std::uint8_t>(2 * row);
    vm.mem[e + kPalRow + 1u] = static_cast<std::uint8_t>(2 * row);
}

void TitleActors::reclaim_palettes(Vm& vm) {
    // $90CE43: Zeilen, die keine Figur der beiden Ketten nennt (+$75) und $1434 nicht schützt, werden frei.
    std::uint16_t keep = vm.r16(kPalKeep);
    for (const std::uint16_t anchor : {kAnchorActive, kAnchorWaiting})
        for (std::uint16_t e = vm.r16(anchor + kNext); e != 0; e = vm.r16(e + kNext))
            keep |= rom_.word(kRowMask + vm.mem[e + kPalRow + 1u]);
    for (const int row : kFxRowsFree)
        if (!(keep & (1u << row))) vm.w16(u16(kPalCache + 2 * row), 0);
}

int TitleActors::fx_palette(Vm& vm, std::uint16_t ptr) {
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

void TitleActors::load_palette(Vm& vm, int row, std::uint16_t ptr) {
    // $90CF5D: Farben 1-15 in den Palettenpuffer und über die CGRAM-Warteschlange.
    const auto colors = rom_.obj_palette(ptr);
    ObjColorUpload u{129 + 16 * row, std::vector<std::uint16_t>(colors.begin(), colors.end())};
    for (std::size_t i = 0; i < colors.size(); ++i)
        vm.w16(u16(kPalBuffer + 2 * (u.first + static_cast<int>(i))), colors[i]);
    uploads.push_back(std::move(u));
}

void TitleActors::set_action(Vm& vm, std::uint16_t e, std::uint16_t action) {
    // $8CE53A: Aktion -> Eintrag ($C4:42D2, mit Bit 15 aus dem Satz +$32), dann $908124: Richtungsvarianten, und nur
    // neu starten, wenn Skript oder Bank sich ändern.
    std::uint16_t x = (action & 0x8000) ? rom_.word(kRecordBank | u16((action & 0x7FFF) + vm.r16(e + kRecord) + 0x32))
                                        : rom_.word(kActionIndex + action);
    const std::uint16_t flags = rom_.word(kActions + x + 2u);
    if (flags & 0x8000)
        x = u16(x + 2 * vm.r16(e + kFacing));
    else if (flags & 0x4000)
        x = u16(x + rom_.word(kFacingStep + vm.r16(e + kFacing)));
    const std::uint16_t ptr = rom_.word(kActions + x);
    const std::uint8_t bank = rom_.byte(kActions + x + 2u);
    if (ptr == vm.r16(e + 0x03) && bank == vm.mem[e + 0x02u]) return;
    ActorBlock b;
    std::copy_n(vm.mem.begin() + e, ActorBlock::kSize, b.bytes.begin());
    b.start_script(ptr | static_cast<std::uint32_t>(bank) << 16);
    std::copy_n(b.bytes.begin(), ActorBlock::kSize, vm.mem.begin() + e);
}

void TitleActors::release(Vm& vm, std::uint16_t e) {
    // $8FB28F (DEALLOC nach dem Herunterzählen von +$3E).
    if (vm.r16(e + kScript88) != 0) return vm.fail("Figur mit eigenem Skript freigeben ($8FB29D)");
    if (!(vm.r16(e + kPath6C) & 0x8000)) return vm.fail("Figur mit Wegsuche freigeben ($8FA89A)");
    vm.w16(e + kState14, u16(vm.r16(e + kState14) & 0xF7FF));
    vm.w16(e + kActive, 0);
    if (vm.r16(e + kRefs) == 0) return free_npc(vm, e);
    if (vm.r16(e + kState) & kStateActive) vm.fail("Figur mit Referenzen deaktivieren ($8FB2C4, nicht nachgebaut)");
}

void TitleActors::free_npc(Vm& vm, std::uint16_t e) {
    // $8FB2CF: aus der Kette nehmen ($8FC4A9), Felder leeren, hinten an die Freiliste.
    if (vm.r16(e + kState) & kStateActive) {
        if (!(vm.r16(e + kPath6A) & 0x8000)) return vm.fail("Figur mit Wegsuche freigeben ($8FC4BD)");
        vm.w16(kActiveCount, u16(vm.r16(kActiveCount) - 1));
        vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) + 1));
        for (const std::uint16_t f : {std::uint16_t{0x78}, kSpeed, kHeight, kHeight2}) vm.w16(u16(e + f), 0);
        vm.w16(e + kState, u16(vm.r16(e + kState) ^ kStateActiveToggle));
        move(vm, e, kAnchorActive, kAnchorWaiting);
    }
    vm.w16(kWaitingCount, u16(vm.r16(kWaitingCount) - 1));
    vm.w16(kNpcCount2, u16(vm.r16(kNpcCount2) - 1));
    for (const std::uint16_t f :
         {kState, kFlags, kState14, kSpeed, std::uint16_t{0x24}, std::uint16_t{0x80}, kTimer36, kTimer38, kActive})
        vm.w16(u16(e + f), 0);
    // $8FB310: aus der wartenden Liste lösen (das Original sucht ohne Ende-Prüfung).
    std::uint16_t p = kAnchorWaiting;
    for (int guard = 0; vm.r16(p + kNext) != e; ++guard) {
        p = vm.r16(p + kNext);
        if (p == 0 || guard > kNpcCount + 2) return vm.fail(std::format("Figur ${:04X} nicht wartend", e));
    }
    vm.w16(p + kNext, vm.r16(e + kNext));
    std::uint16_t tail = kAnchorFree;
    while (vm.r16(tail + kNext) != 0) tail = vm.r16(tail + kNext);
    vm.w16(tail + kNext, e);
    vm.w16(e + kNext, 0);
}

void TitleActors::spawn_bolt(Vm& vm) {
    // $8CEC1C: acht Ausdrücke; Typ, Figur, Start (x, y, Höhe), Ziel (x, y), Lebensdauer.
    std::uint16_t p[8];
    for (std::uint16_t& v : p) v = vm.expr();
    const std::uint16_t type = rom_.word(kFxTypes + p[0]);
    if (type != kFxLightning) return vm.fail(std::format("Effekt-Typ ${:04X} ($90DCE3) nicht nachgebaut", type));
    const auto r = [&](unsigned off) { return rom_.word(kFxBank | u16(type + off)); };
    if (r(0x00) != 0 || r(0x0A) != 0x000C) return vm.fail("Blitzsatz $90:DB19 unerwartet");
    TitleBolt b;
    b.owner = p[1];
    b.x = p[2];
    b.y = p[3];
    b.target_x = p[5];
    b.target_y = p[6];
    b.life = static_cast<std::int16_t>(p[7]);
    const int row = r(0x02) ? fx_palette(vm, r(0x02)) : static_cast<int>((vm.r16(p[1] + kAttr) >> 1) & 7);
    if (row < 0) return;
    b.palette = static_cast<std::uint8_t>(row);
    bolts_.spawn(b);
}

void TitleActors::color_fade(Vm& vm) {
    // $8CE8B2: p1-p3 Zuschlag je Farbkanal, p4 Anteil (0 Quelle, ab $100 Ziel), p5 Zielfarbe, p6 erste Farbe, p7
    // Zahl. Rechnet p7 + 1 Farben aus dem Palettenpuffer nach $7E65F1 und schickt p7 davon ins CGRAM.
    std::uint16_t p[7];
    for (std::uint16_t& v : p) v = vm.expr();
    const std::uint16_t add_r = p[0], add_g = u16(p[1] << 5);
    const std::uint16_t add_b = u16((u16((p[2] << 8) | (p[2] >> 8))) << 2);
    const std::uint16_t f = p[3], target = p[4];
    const auto mul = [](std::uint16_t v) { return (v & 0xFF) * (v >> 8); };  // $4202/$4203
    const auto channel = [&](std::uint16_t s8, std::uint16_t t8) {           // Kanal in Bits 8-12
        const std::uint16_t a = u16(((s8 & 0x1F00) | f) ^ 0x00FF), b = u16((t8 & 0x1F00) | f);
        return u16(mul(u16(a + 1)) + mul(b));
    };
    ObjColorUpload u{p[5], {}};
    for (unsigned i = 0; i <= p[6]; ++i) {
        const std::uint16_t s = vm.r16(u16(kPalBuffer + 2 * (p[5] + i)));
        std::uint16_t c = s;  // $90D36F
        if (f >= 0x0100 && !(f & 0x8000))
            c = target;
        else if (f != 0)
            c = u16(((channel(u16(s << 8), u16(target << 8)) >> 8) & 0x1F) |
                    ((channel(u16(s << 3), u16(target << 3)) >> 3) & 0x3E0) |
                    ((channel(u16(s >> 2), u16(target >> 2)) << 2) & 0x7C00));
        // $8CE92B: Kanal + Zuschlag; negativ 0, zu groß das Maximum.
        const auto clamp = [](std::uint16_t v, std::uint16_t limit, std::uint16_t max) -> std::uint16_t {
            if (v & 0x8000) return 0;
            return v >= limit ? max : v;
        };
        const std::uint16_t red = clamp(u16((c & 0x1F) + add_r), 0x20, 0x1F);
        const std::uint16_t green = clamp(u16((c & 0x3E0) + add_g), 0x400, 0x3E0);
        const std::uint16_t blue = u16((c & 0x7C00) + add_b) & 0x8000 ? 0 : u16((c & 0x7C00) + add_b);
        c = u16(red | green | blue);
        vm.w16(u16(kFadeBuffer + 2 * (p[5] + i)), c);
        if (i < p[6]) u.colors.push_back(c);
    }
    if (!u.colors.empty()) uploads.push_back(std::move(u));
}

bool TitleActors::teleport_op(Vm& vm) {
    // TP_ENT_SUB ($8CE40E): Figur an (x, y), Ebene aus $23DB oder der Kollision der Zielzelle.
    const std::uint16_t e = vm.expr(), x = vm.expr(), y = vm.expr();
    if (vm.r16(e + kState) & 0x0008) return true;
    std::uint16_t level = vm.r16(kSpawnLevel);
    if (level & 0x8000) {  // $8FC266: Ebene aus der Kollision der Zielzelle ($8FA8C5)
        const std::uint16_t c = collision(vm, x, y), old = vm.r16(e + kLevel);
        if (!(c & 0x2040))
            level = u16(c & 0x30);
        else if (!(c & 0x40))
            level = u16((c & 0x30) | 0x40);
        else
            level = u16(old & ~0x40);
    } else {
        vm.w16(kSpawnLevel, 0xFFFF);
    }
    place(vm, e, x, y, level);
    return true;
}

bool TitleActors::sprite_op(Vm& vm) {
    // SET_SPRITE ($8CE4B1): Figur, Aktion, Variante ($8CE501).
    const std::uint16_t e = vm.expr();
    const std::uint16_t action = vm.fetch16();
    const std::uint16_t variant = vm.expr();
    const bool npc = e < script::kBoyEntity;
    if (npc && vm.r16(e + kActive) == 0 && ((vm.r16(e + kState) & 0x0008) || vm.r16(kActionGate) == 0)) {
        vm.w16(kActionGate, 0);
        return true;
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
            vm.fail(std::format("SET_SPRITE mit Variante {} nicht nachgebaut", variant));
            return true;
    }
    set_action(vm, e, action);
    return true;
}

void TitleActors::install(Vm& vm) {
    TitleActors* self = this;
    vm.set_op(0xBA, [self](Vm& v) {  // LOAD_NPC_B ($8CE0DA): Figur, x/8, y/8
        const std::uint8_t id = v.fetch8();
        const auto x = u16(v.fetch8() << 3), y = u16(v.fetch8() << 3);
        self->load_npc(v, id, x, y);
        return true;
    });
    vm.set_op(0x2A, [](Vm& v) {  // $8CDF50 -> $8FCD0D: Figur anhalten (Wegsuche $8F98AF ruht in der Titelszene)
        const std::uint16_t e = v.expr();
        v.w16(e + kState, u16(v.r16(e + kState) | 0x0020));
        return true;
    });
    vm.set_op(0x43, [self](Vm& v) { return self->teleport_op(v); });  // TP_ENT_SUB ($8CE40E)
    vm.set_op(0x78, [self](Vm& v) { return self->sprite_op(v); });    // SET_SPRITE ($8CE4B1)
    vm.set_op(0x9B, [self](Vm& v) {                                   // ?DEALLOC ($8CE134)
        const std::uint16_t e = v.expr();
        v.w16(e + kRefs, u16(v.r16(e + kRefs) - 1));
        self->release(v, e);
        return true;
    });
    vm.set_op(0xB5, [self](Vm& v) {  // Blitz ($8CEC1C)
        self->spawn_bolt(v);
        return true;
    });
    vm.set_op(0x97, [self](Vm& v) {  // Farbblende ($8CE8B2)
        self->color_fade(v);
        return true;
    });
}

bool TitleActors::lag_carry(Vm& vm, int frames) {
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

void TitleActors::update_entity(Vm& vm, std::uint16_t e) {
    // $8FAF90: Sichtbarkeit aus der Zelle, Höhe, Zähler, dann ($8FCBB3) Bewegung und Animation ($9080D2).
    const std::uint16_t x = vm.r16(e + kX), y = vm.r16(e + kY);
    vm.w16(e + kCell, cell_of(x, y));
    vm.w16(e + kVis, collision(vm, x, y));
    const int h = static_cast<std::int16_t>(vm.r16(e + kHeight2) - 1 + vm.r16(e + kHeight));
    if (h <= 0) {
        vm.w16(e + kHeight2, 0);
        vm.w16(e + kHeight, 0);
    } else {
        vm.w16(e + kHeight, u16(h));
        vm.w16(e + kHeight2, u16(vm.r16(e + kHeight2) - 1));
    }
    if (vm.r16(e + kTimer36) != 0 && static_cast<std::int16_t>(vm.r16(e + kTimer38) - 1) < 0) {
        vm.w16(e + kTimer36, 0);
        vm.w16(e + kTimer38, 0);
    } else if (vm.r16(e + kTimer36) != 0) {
        vm.w16(e + kTimer38, u16(vm.r16(e + kTimer38) - 1));
    }
    const std::uint16_t st = vm.r16(e + kState);
    if (!(st & 0x1000)) {
        if (vm.r16(e + kFlags) & 0x0048) return vm.fail("Figur mit +$12 Bit 3/6 ($8FC185/$8FC150)");
        bool run = true;
        if (st & 0x2001) {
            if (st & 0x0001)
                run = false;
            else
                vm.w16(e + kState, u16((st | 1) & 0xDFFF));
        }
        if (run) {
            // $8FCBB3 für stehende Figuren: Merkbits löschen; die Bewegung selbst fehlt (+$16 bleibt 0).
            vm.w16(e + kState, u16(vm.r16(e + kState) & 0xF7FF));
            vm.w16(e + kFlags, u16(vm.r16(e + kFlags) & 0xFFF8));
            vm.w16(e + kField64, (vm.r16(e + kFlags) & 0x1000) ? 0 : 5);
            if (vm.r16(e + kSpeed) != 0) return vm.fail("Figur in Bewegung ($8FCBB3, nicht nachgebaut)");
            ActorBlock b;
            std::copy_n(vm.mem.begin() + e, ActorBlock::kSize, b.bytes.begin());
            const AnimTick t = anim_tick(rom_, b, e);
            if (!t.complete) return vm.fail(std::format("Animation ${:02X} nicht nachgebaut", t.stopped_at));
            std::copy_n(b.bytes.begin(), ActorBlock::kSize, vm.mem.begin() + e);
            if (t.palette_request) entity_palette(vm, e, t.palette_request);
        }
    }
}

void TitleActors::tick(Vm& vm, int frames) {
    bolt_draws.clear();
    const bool carry = lag_carry(vm, frames);
    // $8FDC7A: ein Zufallszug je Durchlauf; die Zelle neben dem Hund, die er auswählt, bleibt in der Titelszene
    // ohne Wirkung. Die seltenen Züge des Zeitgebers $0E9A davor ($8FDBE3, außerhalb der Blitze) fehlen.
    vm.rand(carry);
    for (std::uint16_t e = vm.r16(kAnchorActive + kNext); e != 0 && vm.error.empty();) {  // $8FAF88
        const std::uint16_t next = vm.r16(e + kNext);
        update_entity(vm, e);
        e = next;
    }
    bolts_.tick(rom_, vm, vm.r16(script::kScrollX), vm.r16(script::kScrollY), bolt_draws);
}

std::vector<Actor> TitleActors::actors(const Vm& vm) const {
    std::vector<Actor> out;
    const std::uint16_t prio = vm.r16(kPrioFlag);
    for (std::uint16_t e = vm.r16(kAnchorActive + kNext); e != 0 && out.size() < kNpcCount; e = vm.r16(e + kNext))
        out.push_back(actor_from_bytes(vm.mem, e, prio));
    return out;
}

}  // namespace evermore
