#include "scene/title_script.h"

#include <string>
#include <string_view>

#include "script/ops.h"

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

// Befehl, der (noch) nur seine Operanden liest und weiterläuft (alle mit SEC im Original).
void install_operand_reader(Vm& vm, std::uint8_t op, std::string_view pattern) {
    vm.set_op(op, [pattern](Vm& v) {
        read_operands(v, pattern);
        return true;
    });
}

void install_fades(Vm& vm) {
    using namespace script;
    vm.set_op(0x27, [](Vm& v) {  // FADE_OUT ($8CDFF9)
        v.w16(kFadeMax, kFullBrightness);
        v.w16(kFadeRequest, kFadeRunning);  // Ziel 0
        return true;
    });
    vm.set_op(0x26, [](Vm& v) {  // Karte zeigen ($8CE007): Kamera aufs Ziel, dann auf Helligkeit 15 einblenden
        v.w16(kFadeMax, kFullBrightness);
        const std::uint8_t b = v.mem[kBrightness];
        if ((b & kForcedBlank) || (b & kFullBrightness) == 0) {
            // $8085D8 (Bild aus, nur wenn nicht schon abgeschaltet) gehört zur SNES-Ausgabe der Szene.
            place_camera(v);
            v.w16(kBrightness, 0);
        }
        v.w16(kFadeRequest, kFadeRunning | kFullBrightness);
        return true;
    });
}

void install_sound(Vm& vm, TitleSound& s) {
    TitleSound* sound = &s;
    vm.set_op(0x33, [sound](Vm& v) {  // MUSIC ($8CDABF): alles aus, Tempo, dann Lied aus $8C:87E0 laden
        constexpr std::uint32_t kSongTable = 0x8C87E0;
        const std::uint8_t n = v.fetch8();
        sound->send(TitleSound::kKeyOffAll, 0);
        sound->send(TitleSound::kTempo, 0xA0);
        sound->send(TitleSound::kNoop, 0);
        const auto song = static_cast<std::int16_t>(v.rom8(kSongTable + n) | v.rom8(kSongTable + n + 1u) << 8);
        if (song >= 0) {  // $8C85E7: Hochladen und Start schickt engine/audio selbst
            sound->song = song;
            sound->faded_out = false;
        }
        return true;
    });
    const auto sfx = [sound](Vm& v) {  // SFX ($8CDA90): Parameter aus $243B, dann Klang aus $8C:8700
        constexpr std::uint32_t kSfxTable = 0x8C8700;
        constexpr std::uint16_t kSfxParam = 0x243B;
        sound->send(TitleSound::kSfxParams, v.r16(kSfxParam));
        v.w16(kSfxParam, 0);
        const std::uint8_t n = v.fetch8();
        const auto id = static_cast<std::int16_t>(v.rom8(kSfxTable + n) | v.rom8(kSfxTable + n + 1u) << 8);
        if (id >= 0) sound->send(TitleSound::kSfx, static_cast<std::uint16_t>(id & 0xFF));  // $8C8662: 8 Bit
        return true;
    };
    vm.set_op(0x30, sfx);
    vm.set_op(0x31, sfx);
    vm.set_op(0x59, [sound](Vm&) {  // FADEOUT_VOL ($8CE075): je Durchlauf 16 leiser, gleich der erste Schritt
        sound->fade = 0xF0;
        sound->tick();
        return true;
    });
    vm.set_op(0x86, [sound](Vm& v) {  // ?AUDIO_VOL ($8CE67C): Musiklautstärke setzen
        sound->volume = static_cast<std::uint8_t>(v.expr());
        sound->send(TitleSound::kVolume, sound->volume);
        return true;
    });
}

void install_objects(Vm& vm, Field& f) {
    Field* field = &f;
    vm.set_op(0x5C, [field](Vm& v) {  // SET_OBJ_STATE ($8CE1CC, $90A372): sofort mit Bit 15 oder schwarzem Bild
        const std::uint16_t index = v.expr();
        const std::uint16_t target = v.expr();
        const bool immediate = (target & 0x8000) || (v.mem[script::kBrightness] & script::kForcedBlank);
        field->set_object(index, target, immediate);
        return true;
    });
    vm.object_count = [field] { return static_cast<int>(field->objects.size()); };
    vm.object_at_target = [field](int i) {
        const auto& o = field->objects[static_cast<std::size_t>(i)];
        return o.state == o.target;
    };
}
}  // namespace

void TitleSound::send(std::uint8_t command, std::uint16_t param) {
    out.push_back({command, param});
}

void TitleSound::tick() {
    if (fade == 0) return;
    // 8 Bit mit Übertrag wie $8C89B7. Beim Unterlauf bleibt $9A stehen (das LDA #0 davor wird nie gespeichert).
    const int sum = volume + fade;
    if (fade & 0x80) {
        if (sum < 0x100) {
            fade = 0;
            send(kKeyOffAll, 0);
            send(kKeyOff, 0x8000);
            faded_out = true;
            return;
        }
        volume = static_cast<std::uint8_t>(sum);
    } else if (sum >= 0x100) {
        fade = 0;
        volume = 0xFF;
    } else {
        volume = static_cast<std::uint8_t>(sum);
    }
    send(kVolume, volume);
}

void install_title_ops(Vm& vm, Field& field, TitleSound& sound) {
    install_fades(vm);
    install_objects(vm, field);
    install_sound(vm, sound);
    vm.set_op(0x83, [](Vm& v) {  // UPD_LAYERS ($8CE648)
        // Das Original schreibt hier TM/TS/CGADSUB/CGWSEL aus $0F82-$0F85; die Register setzt die SNES-Ausgabe der
        // Szene aus dem Kartenkopf. Zustand ist nur das HUD-Bit $0B29 = Flag $497 (Byte $22EA, Bit 7).
        constexpr std::uint16_t kHudShown = 0x0B29;
        constexpr std::uint16_t kHudFlagByte = script::kVarsA + (0x497 >> 3);
        v.mem[kHudShown] &= 0xFE;
        if (v.mem[kHudFlagByte] & 0x80) v.mem[kHudShown] = 1;
        return true;
    });
    install_operand_reader(vm, 0xC0, "");          // Junge und Hund anhalten ($8CDF0E)
    install_operand_reader(vm, 0x2A, "S");         // Figur anhalten ($8CDF50)
    install_operand_reader(vm, 0x43, "SSS");       // TP_ENT_SUB ($8CE40E)
    install_operand_reader(vm, 0x78, "SWS");       // SET_SPRITE ($8CE4B1)
    install_operand_reader(vm, 0x97, "SSSSSSS");   // Farbblende ($8CE8B2)
    install_operand_reader(vm, 0x9B, "S");         // ?DEALLOC ($8CE134)
    install_operand_reader(vm, 0xB5, "SSSSSSSS");  // Blitz ($8CEC1C)
    install_operand_reader(vm, 0xBA, "BBB");       // LOAD_NPC_B ($8CE0DA)
}

}  // namespace evermore
