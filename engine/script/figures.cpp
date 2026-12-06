#include "script/figures.h"

#include <array>
#include <format>

namespace evermore::script {

namespace {
constexpr std::uint32_t kFigureTypes = 0x8EB55A;  // $8E:B55A: Typzeiger je Typnummer (LOAD_NPC_B)
constexpr std::uint16_t kPlaceLevel = 0x23DB;     // nicht negativ: Ebene für das nächste Versetzen ($8CE428)
constexpr std::uint16_t kFlagNoScriptMove = 0x0008;
constexpr std::uint16_t kNpcScriptEntity = 0x2000;  // $3F: Werte ab hier sind Figurenblöcke, darunter NPC-Nummern
constexpr std::uint16_t kNpcScriptA = 0x0EA4, kNpcScriptB = 0x0EAE;
constexpr std::uint16_t kForceSprite = 0x23D9;  // SET_SPRITE auch für verborgene Figuren, danach 0

// ?OP_2SUB $A9 ($8CEAEB, Tabelle $8CEAF9): Wert 0-$0E ist die Blickrichtung, die übrigen setzen oder löschen Bits in
// +$10, +$12 oder +$14. $12 und $14 setzen außerdem +$76 = 0 und löschen Bits in +$12 ($8CEB3B, $8CEB53).
struct FlagOp {
    std::uint8_t field;  // 0 = keiner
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

void flag_op(Vm& v, std::uint16_t fig, std::uint16_t value) {
    if (value <= 0x0E) {
        v.w16(fig + kFigFacing, value);
        return;
    }
    const std::size_t i = (value - 0x10u) / 2;
    if ((value & 1) || i >= kFlagOps.size()) {
        v.fail(std::format("?OP_2SUB mit Wert ${:04X} ohne Nachbau", value));
        return;
    }
    const FlagOp& f = kFlagOps[i];
    const std::uint16_t a = u16(fig + f.field);
    v.w16(a, f.set ? u16(v.r16(a) | f.mask) : u16(v.r16(a) & f.mask));
    if (value == 0x12 || value == 0x14) {
        v.w16(fig + 0x76u, 0);
        v.w16(fig + kFigFlags2, v.r16(fig + kFigFlags2) & 0xFB87);
    }
}
}  // namespace

void Figures::reset(Vm& vm) {
    // $8FB1DA (Kartenlader $908E95): Zeichenkette Hund, Junge; benutzte Liste leer; alle 30 Blöcke frei und der Reihe
    // nach verkettet; Steuerblöcke $59, $B2, $10B, $164, $1BD frei (Block 0 bleibt dem Hund, +$98).
    vm.w16(kFiguresLoaded, 2);
    vm.w16(0x1072, 2);
    vm.w16(kFiguresMade, 0);
    vm.w16(kDrawChain, kDogEntity);
    vm.w16(kDogEntity + kFigNext, kBoyEntity);
    vm.w16(kBoyEntity + kFigNext, 0);
    vm.w16(kUsedFigures, 0);
    vm.w16(0x4E59, 0);
    vm.w16(0x4E0B, 0);
    vm.w16(kFreeFigures, kFigureBase);
    for (unsigned n = 0; n < kFigureCount - 1; ++n) {
        const std::uint16_t f = u16(kFigureBase + n * kFigureSize);
        vm.w16(f + kFigNext, u16(f + kFigureSize));
        vm.w16(f + kFigFlags, 0);
    }
    constexpr std::uint16_t kControlStep = 0x59;
    vm.w16(0x3BC7, kControlStep);
    std::uint16_t x = kControlStep;
    for (int k = 0; k < 4; ++k, x = u16(x + kControlStep)) {
        vm.w16(u16(0x3BC9 + x), u16(x + kControlStep));
        vm.w16(u16(0x3C14 + x), 0);
    }
    vm.w16(u16(0x3BC9 + x), 0xFFFF);
    vm.w16(u16(0x3C14 + x), 0);
    for (auto& a : actions_) a = 0;
}

namespace {
std::uint16_t map_attribute(const Vm& vm, std::uint16_t x, std::uint16_t y) {
    // $90981A: Zelle (x/16, y/16) im Raster $7F:0000 (Breite $08EE), Stempelwort + 4 = Kollisionswort.
    const unsigned cell = ((y & 0x0FF0u) >> 4) * (vm.mem[kMapCells]) + ((x & 0x0FF0u) >> 4);
    const std::uint16_t stamp = vm.r16(kMapGrid + 2u * (cell & 0x7FFF));
    return vm.r16(kMapGrid + stamp + 4u);
}
}  // namespace

std::uint16_t Figures::create(Vm& vm, std::uint16_t record, std::uint16_t x, std::uint16_t y, std::uint16_t flags) {
    const auto rec16 = [&vm, record](unsigned off) {
        const std::uint32_t a = 0x8E0000u + record + off;
        return u16(vm.rom8(a) | vm.rom8(a + 1) << 8);
    };
    // $8FB26F: Block aus der Freiliste vorn in die benutzte Liste $3DE1.
    const std::uint16_t f = vm.r16(kFreeFigures);
    if (f == 0) {
        vm.fail("keine freie Figur");  // das Original hält hier mit BRK an
        return 0;
    }
    vm.w16(kFreeFigures, vm.r16(f + kFigNext));
    vm.w16(f + kFigNext, vm.r16(kUsedFigures));
    vm.w16(kUsedFigures, f);
    vm.w16(f + kFigFlags, 0x0200);
    // $8FB055
    vm.w16(kFiguresMade, u16(vm.r16(kFiguresMade) + 1));
    vm.w16(kFiguresLoaded, u16(vm.r16(kFiguresLoaded) + 1));
    const std::uint16_t attr = map_attribute(vm, x, y);
    const std::uint16_t level = u16((attr & 0x30) | ((attr & 0x2000) ? 0x40 : 0));  // $8FA8EC
    vm.w16(f + kFigRecord, record);
    vm.w16(f + kFigFlags, u16(vm.r16(f + kFigFlags) | flags | rec16(0x05)));
    vm.w16(f + kFigFacing, 8);
    for (const unsigned o : {0x46u, 0x4Cu, 0x52u, 0x58u, 0x6Au, 0x6Cu, 0x66u}) vm.w16(f + o, 0xFFFF);
    for (const unsigned o :
         {0x06u, 0x08u, 0x0Au, 0x3Eu, 0x12u, 0x14u, 0x82u, 0x42u, 0x44u, 0x48u, 0x4Au, 0x4Eu, 0x50u, 0x54u, 0x56u,
          0x5Au, 0x5Cu, 0x68u, 0x64u, 0x76u, 0x78u, 0x7Au, 0x7Cu, 0x7Eu, 0x1Eu, 0x20u, 0x80u, 0x36u, 0x38u, 0x8Cu})
        vm.w16(f + o, 0);
    vm.w16(0x15D4, 0);
    vm.w16(0x08EA, 0);
    vm.w16(f + 0x2Eu, 0x0400);
    vm.w16(f + 0x24u, vm.r16(kNextFigureArg));
    vm.w16(kNextFigureArg, 0);
    vm.w16(f + 0x2Au, rec16(0x0F));
    vm.w16(f + 0x2Cu, rec16(0x11));
    vm.w16(f + 0x40u, (vm.r16(0x23DD) & 0x8000) ? rec16(0x17) : vm.r16(0x23DD));
    if (vm.r16(kNextHome) != 0x8000) {
        vm.w16(f + 0x26u, vm.r16(kNextHome));
        vm.w16(f + 0x28u, vm.r16(kNextHome + 2u));
        vm.w16(kNextHome, 0x8000);
        vm.w16(kNextHome + 2u, 0x8000);
    } else {
        vm.w16(f + 0x26u, x);
        vm.w16(f + 0x28u, y);
    }
    set_position(vm, f, level, x, y);
    show(vm, f);
    load_palettes(vm, f);
    action_of(f) = 0;
    vm.w16(kLastNpc, f);
    return f;
}

void Figures::show(Vm& vm, std::uint16_t f) {
    // $8FC3A4, Zweig einer neuen Figur (+$10 Bit 8 aus, +$2A gesetzt): mit +$10 Bit 3 bleibt sie verborgen, mit einem
    // der Bits 4-6 kommt sie ohne Sichtprüfung in die Zeichenkette $3DDF ($8FB24C aus der benutzten Liste) und
    // bekommt ihr Animationsskript aus Typ + $32 ($90817B).
    const std::uint16_t flags = vm.r16(f + kFigFlags);
    if (!(flags & 0x0100) && vm.r16(f + 0x2Au) != 0 && (flags & 0x0008)) return;
    if ((flags & 0x0100) || vm.r16(f + 0x2Au) == 0 || !(flags & 0x0070)) {
        vm.fail("Figur einblenden ($8FC3A4) in diesem Zweig ohne Nachbau");
        return;
    }
    const std::uint16_t record = vm.r16(f + kFigRecord);
    const auto rom16 = [&vm](std::uint32_t a) { return u16(vm.rom8(a) | vm.rom8(a + 1) << 8); };
    vm.w16(0x1072, u16(vm.r16(0x1072) + 1));
    vm.w16(kFiguresMade, u16(vm.r16(kFiguresMade) - 1));
    if (rom16(0x8E0007u + record) & 1) {
        vm.fail("Figur einblenden mit Typ-Bit 0 ($8FC456) ohne Nachbau");
        return;
    }
    vm.w16(f + kFigFlags, flags ^ 0x0300);
    // $8FB24C: aus der Liste ab $3DE1 lösen, vorn in die Liste ab $3DDF.
    std::uint16_t prev = u16(kUsedFigures - kFigNext);
    while (vm.r16(prev + kFigNext) != f) {
        prev = vm.r16(prev + kFigNext);
        if (prev == 0) {
            vm.fail("Figur nicht in der benutzten Liste");  // das Original hält mit BRK an
            return;
        }
    }
    vm.w16(prev + kFigNext, vm.r16(f + kFigNext));
    vm.w16(f + kFigNext, vm.r16(kDrawChain));
    vm.w16(kDrawChain, f);
    for (const unsigned o : {0x16u, 0x78u, 0x06u, 0x08u, 0x0Au}) vm.w16(f + o, 0);
    start_animation(vm, f, rom16(0x8E0032u + record));
}

void Figures::set_animation(Vm& vm, std::uint16_t f, std::uint16_t entry) {
    // $908124: Einträge mit Bit 15 im Bankwort haben je Richtung einen Eintrag (Abstand 2 * +$22), mit Bit 14 einen
    // aus der Tabelle $90815B; läuft dasselbe Skript schon (Marke +$03 und Bank +$02), bleibt es.
    const auto rom16 = [&vm](std::uint32_t a) { return u16(vm.rom8(a) | vm.rom8(a + 1) << 8); };
    const std::uint16_t facing = vm.r16(f + kFigFacing);
    const std::uint16_t w = rom16(0xC40002u + entry);
    if (w & 0x8000)
        entry = u16(entry + 2 * facing);
    else if (w & 0x4000)
        entry = u16(entry + rom16(0x90815Bu + facing));
    if (rom16(0xC40000u + entry) == vm.r16(f + 0x03u) && vm.rom8(0xC40002u + entry) == vm.mem[f + 0x02u]) return;
    start_animation(vm, f, entry);
}

void Figures::start_animation(Vm& vm, std::uint16_t f, std::uint16_t entry) {
    // $90817B: Skriptzeiger (Wort) und Bank aus $C4:0000 + entry, Marke = Zeiger, +$0E = 0, Warten 1.
    const std::uint32_t a = 0xC40000u + entry;
    const std::uint16_t ptr = u16(vm.rom8(a) | vm.rom8(a + 1) << 8);
    vm.w16(f + 0x03u, ptr);
    vm.w16(f + 0x00u, ptr);
    vm.w16(f + 0x0Eu, 0);
    vm.mem[f + 0x02u] = vm.rom8(a + 2);
    vm.mem[f + 0x05u] = 1;
}

void Figures::load_palettes(Vm& vm, std::uint16_t f) {
    // $90CD19: Typ + $0B und + $09 sind OBJ-Paletten für die Zeilen 2 und 0 (nur bei Wechsel geladen, $90CF5D);
    // ohne beide eigene Palette: +$0C = 8, +$74 = $0808.
    const std::uint16_t record = vm.r16(f + kFigRecord);
    const auto rom16 = [&vm](std::uint32_t a) { return u16(vm.rom8(a) | vm.rom8(a + 1) << 8); };
    const std::uint16_t row2 = rom16(0x8E000Bu + record), row0 = rom16(0x8E0009u + record);
    if (row2 == 0) {
        if (row0 != 0) {
            vm.fail("Figurenpalette ohne Zeile 2 ($90CD7F) ohne Nachbau");
            return;
        }
        vm.w16(f + 0x0Cu, 8);
        vm.w16(f + 0x74u, 0x0808);
        return;
    }
    if (row2 != vm.r16(kObjPalette2)) {
        vm.w16(kObjPalette2, row2);
        palette_loads_.push_back({2, row2});
    }
    if (row0 != vm.r16(kObjPalette0)) {
        vm.w16(kObjPalette0, row0);
        palette_loads_.push_back({0, row0});
    }
    vm.w16(0x1434, 3);
    vm.w16(f + 0x74u, 0);
    vm.w16(f + 0x0Cu, 0);
}

void Figures::set_position(Vm& vm, std::uint16_t f, std::uint16_t level, std::uint16_t x, std::uint16_t y) {
    // $8FC279: Ebene, Lage, Zelle +$62 (Zeile im oberen Byte), im Raster dazu +$3A (Zellenindex * 2) und +$3C
    // (Kollisionswort der Zelle).
    vm.w16(f + kFigLevel, level);
    vm.w16(f + kFigX, x);
    vm.w16(f + kFigY, y);
    const std::uint16_t col = (x >> 4) & 0xFF, row = u16((y << 4) & 0xFF00);
    vm.w16(f + 0x62u, u16(row | col));
    if (col < vm.r16(kMapCells) && row < vm.r16(u16(kMapCells + 1))) {
        const std::uint16_t idx = u16((col + (row >> 8) * vm.mem[kMapCells]) << 1);
        vm.w16(f + 0x3Au, idx);
        vm.w16(f + 0x3Cu, vm.r16(kMapGrid + vm.r16(kMapGrid + idx) + 4u));
    }
    // ponytail: Steuer- und Folgeblöcke (+$6A, +$6C, bei Junge und Hund +$98) bekommen hier die neue Lage
    // ($8FA784, Spur des Hundes); das gehört zur Figurenbewegung (S6) und fehlt bis zu deren Schnittstelle.
}

void Figures::place(Vm& vm, std::uint16_t fig, std::uint16_t x, std::uint16_t y) {
    // $8FC266: Ebene aus der alten (+$18) und dem Kollisionswort am Ziel ($8FA8C5), dann $8FC279.
    std::uint16_t level = vm.r16(fig + kFigLevel);
    const std::uint16_t attr = map_attribute(vm, x, y);
    if (!(attr & 0x2040))
        level = attr & 0x30;
    else if (!(attr & 0x40))
        level = u16((attr & 0x30) | 0x40);
    else
        level &= u16(~0x40u);
    set_position(vm, fig, level, x, y);
}

std::uint16_t& Figures::action_of(std::uint16_t fig) {
    if (fig == kBoyEntity) return actions_[kFigureCount];
    if (fig == kDogEntity) return actions_[kFigureCount + 1];
    const unsigned n = static_cast<unsigned>(fig - kFigureBase) / kFigureSize;
    return actions_[n < kFigureCount ? n : 0];
}

void Figures::set_action(std::uint16_t fig, std::uint16_t action) {
    action_of(fig) = action;
}

std::vector<FigureView> Figures::chain(const Vm& vm) const {
    std::vector<FigureView> out;
    auto& self = const_cast<Figures&>(*this);
    for (std::uint16_t f = vm.r16(kDrawChain); f != 0 && out.size() < kFigureCount + 2; f = vm.r16(f + kFigNext))
        out.push_back({f, vm.r16(f + kFigRecord), vm.r16(f + kFigX), vm.r16(f + kFigY), vm.r16(f + kFigFacing),
                       self.action_of(f)});
    return out;
}

void set_sprite(Vm& v, std::uint16_t fig, std::uint16_t action, std::uint16_t kind) {
    // $8CE4B1: eine verborgene Figur (unter $4E89, +$2A = 0) übernimmt die Aktion nur mit $23D9 und ohne +$10 Bit 3.
    const bool force = v.r16(kForceSprite) != 0;
    v.w16(kForceSprite, 0);
    if (fig < kBoyEntity && v.r16(fig + 0x2Au) == 0 && ((v.r16(fig + kFigFlags) & 0x0008) || !force)) return;
    v.w16(fig + 0x2Eu, 0x0400);
    v.w16(fig + kFigFlags, u16((v.r16(fig + kFigFlags) | 0x0040) & 0xDFFE));
    const std::uint16_t flags2 = v.r16(fig + kFigFlags2) & 0xFCFF;
    v.w16(fig + kFigFlags2, flags2);
    // Art (Sprungtabelle $8CE501): 2 und 4 setzen Bits 9 bzw. 8 in +$12, 6 Bit 13 und $0A Bit 0 in +$10, 8 löscht
    // +$01-$04.
    switch (kind) {
        case 0:
            break;
        case 2:
            v.w16(fig + kFigFlags2, flags2 | 0x0200);
            break;
        case 4:
            v.w16(fig + kFigFlags2, flags2 | 0x0100);
            break;
        case 6:
            v.w16(fig + kFigFlags, v.r16(fig + kFigFlags) | 0x2000);
            break;
        case 8:
            v.w16(fig + 0x01u, 0);
            v.w16(fig + 0x03u, 0);
            break;
        case 0x0A:
            v.w16(fig + kFigFlags, v.r16(fig + kFigFlags) | 0x0001);
            break;
        default:
            return v.fail(std::format("SET_SPRITE mit Art {} ohne Nachbau", kind));
    }
    // Aktion: nicht negativ = Eintrag aus $C4:42D2, negativ = Eintrag des Typs (+$60) + (Aktion & $7FFF) + $32.
    const auto rom16 = [&v](std::uint32_t a) { return u16(v.rom8(a) | v.rom8(a + 1) << 8); };
    const std::uint16_t entry = (action & 0x8000) ? rom16(0x8E0032u + u16((action & 0x7FFF) + v.r16(fig + kFigRecord)))
                                                  : rom16(0xC442D2u + action);
    Figures::set_animation(v, fig, entry);
}

void install_figure_ops(Vm& vm, Figures& figures) {
    Figures* fs = &figures;
    vm.set_op(0xBA, [fs](Vm& v) {  // LOAD_NPC_B: Typ, x, y in Kacheln
        const std::uint8_t type = v.fetch8();
        const std::uint16_t x = u16(v.fetch8() << 3), y = u16(v.fetch8() << 3);
        const std::uint32_t t = kFigureTypes + 2u * type;
        fs->create(v, u16(v.rom8(t) | v.rom8(t + 1) << 8), x, y);
        return true;
    });
    // $8CE41E: versetzen, außer die Figur hat +$10 Bit 3; $23DB (Ebene fürs nächste Versetzen) danach $FFFF.
    const auto teleport = [](Vm& v, std::uint16_t fig, std::uint16_t x, std::uint16_t y) {
        if (v.r16(fig + kFigFlags) & kFlagNoScriptMove) return;
        const std::uint16_t level = v.r16(kPlaceLevel);
        if (level & 0x8000) return Figures::place(v, fig, x, y);
        v.w16(kPlaceLevel, 0xFFFF);
        Figures::set_position(v, fig, level, x, y);
    };
    vm.set_op(0x43, [teleport](Vm& v) {  // TP_ENT_SUB ($8CE40E): Figur, x, y
        const std::uint16_t fig = v.expr(), x = v.expr(), y = v.expr();
        teleport(v, fig, x, y);
        return true;
    });
    vm.set_op(0x42, [teleport](Vm& v) {  // TP_ENT_BYTE ($8CE3EF): Figur, x und y in Kacheln
        const std::uint16_t fig = v.expr();
        const std::uint16_t x = u16(v.fetch8() << 3), y = u16(v.fetch8() << 3);
        teleport(v, fig, x, y);
        return true;
    });
    vm.set_op(0x20, [](Vm& v) {  // TELEPORT_BOTH ($8CDFD9, $8FB3E5): Junge und Hund an x, y in Kacheln
        const std::uint16_t x = u16(v.fetch8() << 3), y = u16(v.fetch8() << 3);
        for (const std::uint16_t p : {kBoy, kDog})
            if (const std::uint16_t f = v.r16(p)) Figures::place(v, f, x, y);
        return true;
    });
    vm.set_op(0x78, [fs](Vm& v) {  // SET_SPRITE ($8CE4B1): Figur, Aktion, Art
        const std::uint16_t fig = v.expr(), action = v.fetch16(), kind = v.expr();
        fs->set_action(fig, action);
        set_sprite(v, fig, action, kind);
        return true;
    });
    vm.set_op(0xA9, [](Vm& v) {  // ?OP_2SUB ($8CEAEB): Figur, Wert
        const std::uint16_t fig = v.expr();
        flag_op(v, fig, v.expr());
        return true;
    });
    vm.set_op(0x3F, [](Vm& v) {  // SET_NPC_SCRIPT ($8CE161): Figur oder NPC-Nummer, dann zwei Wörter
        const std::uint16_t who = v.expr();
        const std::uint16_t first = v.fetch16();
        if (who >= kNpcScriptEntity) {
            // Figur: +$68 = erstes, +$66 = zweites Wort; mit Bit $0400 startet $8CD232 gleich ein Skript für sie.
            const std::uint16_t second = v.fetch16();
            v.w16(who + 0x68u, first);
            v.w16(who + 0x66u, second);
            if (first & 0x0400) v.fail("SET_NPC_SCRIPT mit Skriptstart ($8CD232) ohne Nachbau");
            return true;
        }
        // NPC-Nummer n (ab 1): $0EA4 + 2(n-1) = erstes Wort, $0EAE + 2(n-1) = zweites oder $FFFF, wenn das erste 0 ist
        // (das zweite Wort wird dann übersprungen).
        const std::uint16_t i = u16(2 * (who - 1));
        v.w16(kNpcScriptA + i, first);
        const std::uint16_t second = v.fetch16();
        v.w16(kNpcScriptB + i, first ? second : 0xFFFF);
        return true;
    });
}

}  // namespace evermore::script
