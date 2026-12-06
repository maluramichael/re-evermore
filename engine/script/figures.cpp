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
    vm.w16(kFreeFigures, kFigureBase);
    for (unsigned n = 0; n < kFigureCount - 1; ++n) {
        const std::uint16_t f = u16(kFigureBase + n * kFigureSize);
        vm.w16(f + kFigNext, u16(f + kFigureSize));
        vm.w16(f + kFigFlags, 0);
    }
    // Im Mitschnitt hängen neue Figuren vor Hund und Junge, und die Kette ab $3DDF ist die benutzte Liste.
    vm.w16(kUsedFigures, kDogEntity);
    vm.w16(kDrawChain, kDogEntity);
    vm.w16(kDogEntity + kFigNext, kBoyEntity);
    vm.w16(kBoyEntity + kFigNext, 0);
    for (auto& a : actions_) a = 0;
}

std::uint16_t Figures::create(Vm& vm, std::uint16_t record, std::uint16_t x, std::uint16_t y) {
    // $8FB26F: Block aus der Freiliste vorn in die benutzte Liste; die Zeichenkette bekommt ihn vorn ($8FC3A4).
    const std::uint16_t f = vm.r16(kFreeFigures);
    if (f == 0) {
        vm.fail("keine freie Figur");  // das Original hält hier mit BRK an
        return 0;
    }
    vm.w16(kFreeFigures, vm.r16(f + kFigNext));
    vm.w16(f + kFigNext, vm.r16(kUsedFigures));
    vm.w16(kUsedFigures, f);
    vm.w16(kDrawChain, f);
    vm.w16(f + kFigFlags, 0x0200);
    vm.w16(f + kFigRecord, record);
    vm.w16(f + kFigFacing, 8);
    vm.w16(f + kEntityRefs, 0);
    place(vm, f, x, y);
    action_of(f) = 0;
    vm.w16(kLastNpc, f);
    return f;
}

void Figures::place(Vm& vm, std::uint16_t fig, std::uint16_t x, std::uint16_t y) {
    vm.w16(fig + kFigX, x);
    vm.w16(fig + kFigY, y);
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
        v.w16(kPlaceLevel, 0xFFFF);
        Figures::place(v, fig, x, y);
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
        const std::uint16_t fig = v.expr(), action = v.fetch16();
        v.expr();
        fs->set_action(fig, action);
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
