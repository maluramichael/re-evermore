#include "scene/title_script.h"

#include <string_view>

#include "script/main_loop.h"

namespace evermore {

using script::Vm;

namespace {
// Operanden nach Vorlage lesen: B Byte, W Wort, S Ausdruck (soe/script.py, Vorlagen geprüft an allen Skripten).
void read_operands(Vm& vm, std::string_view pattern) {
    for (const char c : pattern) {
        if (c == 'B')
            vm.fetch8();
        else if (c == 'W')
            vm.fetch16();
        else
            vm.expr();
    }
}

// Befehl, der bis zur Figuren-Engine nur seine Operanden liest und weiterläuft (alle mit SEC im Original).
void install_figure_stub(Vm& vm, std::uint8_t op, std::string_view pattern) {
    vm.set_op(op, [pattern](Vm& v) {
        read_operands(v, pattern);
        return true;
    });
}

void install_fades(Vm& vm) {
    using namespace script;
    vm.set_op(0x27, [](Vm& v) {  // FADE_OUT ($8CDFF9)
        v.w16(kFadeMax, 0x0F);
        v.w16(kFadeRequest, 0x8000);
        return true;
    });
    vm.set_op(0x26, [](Vm& v) {  // Karte zeigen ($8CE007): Kamera aufs Ziel, dann auf Helligkeit 15 einblenden
        v.w16(kFadeMax, 0x0F);
        const std::uint8_t b = v.mem[kBrightness];
        if ((b & 0x80) || (b & 0x0F) == 0) {
            // $8085D8 (Bild aus, nur wenn nicht schon abgeschaltet) gehört zur SNES-Ausgabe der Szene.
            place_camera(v);
            v.w16(kBrightness, 0);
        }
        v.w16(kFadeRequest, 0x800F);
        return true;
    });
}
}  // namespace

void install_title_ops(Vm& vm) {
    install_fades(vm);
    vm.set_op(0x83, [](Vm& v) {  // UPD_LAYERS ($8CE648)
        // Das Original schreibt hier TM/TS/CGADSUB/CGWSEL aus $0F82-$0F85; die Register setzt die SNES-Ausgabe der
        // Szene aus dem Kartenkopf. Zustand ist nur das HUD-Bit $0B29 = Flag $497 (Byte $22EA, Bit 7).
        constexpr std::uint16_t kHudShown = 0x0B29;
        constexpr std::uint16_t kHudFlagByte = script::kVarsA + (0x497 >> 3);
        v.mem[kHudShown] &= 0xFE;
        if (v.mem[kHudFlagByte] & 0x80) v.mem[kHudShown] = 1;
        return true;
    });
    vm.set_op(0x33, [](Vm& v) {  // MUSIC ($8CDABF): Lied laden, das macht engine/audio
        v.fetch8();
        return true;
    });
    install_figure_stub(vm, 0x30, "B");         // SFX, das macht engine/audio
    install_figure_stub(vm, 0x31, "B");         // SFX2
    install_figure_stub(vm, 0x59, "");          // FADEOUT_VOL ($8CE075)
    install_figure_stub(vm, 0x86, "S");         // ?AUDIO_VOL ($8CE67C)
    install_figure_stub(vm, 0xC0, "");          // Junge und Hund anhalten ($8CDF0E)
    install_figure_stub(vm, 0x2A, "S");         // Figur anhalten ($8CDF50)
    install_figure_stub(vm, 0x43, "SSS");       // TP_ENT_SUB ($8CE40E)
    install_figure_stub(vm, 0x5C, "SS");        // SET_OBJ_STATE ($8CE1CC)
    install_figure_stub(vm, 0x78, "SWS");       // SET_SPRITE ($8CE4B1)
    install_figure_stub(vm, 0x97, "SSSSSSS");   // Farbblende ($8CE8B2)
    install_figure_stub(vm, 0x9B, "S");         // ?DEALLOC ($8CE134)
    install_figure_stub(vm, 0xB5, "SSSSSSSS");  // Blitz ($8CEC1C)
    install_figure_stub(vm, 0xBA, "BBB");       // LOAD_NPC_B ($8CE0DA)
}

}  // namespace evermore
