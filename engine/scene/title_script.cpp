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
            sound->counter = 3;  // nach dem Hochladen: $02 mit Zähler 2, Start $06 mit 3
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
    if (++counter == 0) counter = 1;  // $8C84F1: $9F + 1, die 0 übersprungen
}

void TitleSound::tick() {
    if (fade == 0) return;
    // 8 Bit mit Übertrag wie $8C89B7.
    const int sum = volume + fade;
    if (fade & 0x80) {
        if (sum < 0x100) {
            fade = 0;
            send(kKeyOffAll, 0);
            send(kKeyOff, 0x8000);
            faded_out = true;
            // Danach springt $8C89B7 in den Zweig "Lautstärke setzen" mit dem, was $8C84F1 im A hinterlässt: Zähler im
            // unteren, Kommando $1C im oberen Byte (Port-Mitschnitt ohne Eingabe, Bild 2614: $28 mit $1C19).
            volume = counter;
            send(kVolume, static_cast<std::uint16_t>(kKeyOff << 8 | counter));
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

void TitleHost::set_object(int index, std::uint16_t target, bool immediate) {
    field_.set_object(index, target, immediate);
}

int TitleHost::object_count() const {
    return static_cast<int>(field_.objects.size());
}

bool TitleHost::object_at_target(int index) const {
    const auto& o = field_.objects[static_cast<std::size_t>(index)];
    return o.state == o.target;
}

void TitleHost::unsupported(const char* what) const {
    vm_.fail(std::string(what) + " in der Titelszene ohne Nachbau");
}
void TitleHost::wait_frame(std::function<void()>) {
    unsupported("Bildwarten");
}
void TitleHost::clear_window(int, int, std::function<void()>) {
    unsupported("Textfenster leeren");
}
void TitleHost::text_box() {
    unsupported("Textfenster");
}
void TitleHost::show_text(int) {
    unsupported("Text");
}
void TitleHost::clear_text() {
    unsupported("Text schließen");
}
void TitleHost::change_map(int, std::uint16_t, std::uint16_t, std::function<void()>) {
    unsupported("Kartenwechsel");
}
void TitleHost::color_fade(const ColorFade& f) {
    if (!on_color_fade) return unsupported("Farbblende");
    on_color_fade(f);
}

void install_title_ops(Vm& vm, TitleHost& host, TitleSound& sound) {
    script::install_common_ops(vm, host);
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
    // Junge und Hund anhalten ($8CDF0E): beide stehen in der Titelszene außerhalb des Bildes (title_script_actors.h).
    install_operand_reader(vm, 0xC0, "");
}

}  // namespace evermore
