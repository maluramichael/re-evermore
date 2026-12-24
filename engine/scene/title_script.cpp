#include "scene/title_script.h"

#include <string>
#include "re/string_view.h"

#include "script/ops.h"

namespace evermore {

using script::Vm;

namespace {
// Operanden nach Vorlage lesen: B Byte, W Wort, S Ausdruck (soe/script.py, Vorlagen geprüft an allen Skripten).
void read_operands(Vm& vm, re::string_view pattern) {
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
void install_operand_reader(Vm& vm, std::uint8_t op, re::string_view pattern) {
    vm.set_op(op, [pattern](Vm& v) {
        read_operands(v, pattern);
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
        if (song >= 0) {
            // $8C85E7: Stimmen aus, dann Hochladen ($0E), $02 und Start $06; die schickt engine/audio zum Lied
            // (Scene::song). Der Lader kehrt erst nach dem Start zurück: bis dahin halten die folgenden Befehle.
            sound->send(TitleSound::kKeyOff, 0x8080);
            sound->send(TitleSound::kKeyOffAll, 0);
            sound->song = song;
            sound->faded_out = false;
            sound->counter = 3;  // nach dem Hochladen: $02 mit Zähler 2, Start $06 mit 3
            sound->frame += sound->music_wait;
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

}  // namespace

void TitleSound::send(std::uint8_t command, std::uint16_t param) {
    const SoundCommand c{frame, command, static_cast<std::uint8_t>(param), static_cast<std::uint8_t>(param >> 8)};
    (held.empty() && frame <= now ? out : held).push_back(c);
    if (++counter == 0) counter = 1;  // $8C84F1: $9F + 1, die 0 übersprungen
}

void TitleSound::release(int f) {
    now = f;
    std::size_t n = 0;
    while (n < held.size() && held[n].frame <= f) out.push_back(held[n++]);
    held.erase(held.begin(), held.begin() + static_cast<std::ptrdiff_t>(n));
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
            send(kVolume, static_cast<std::uint16_t>(kKeyOff << 8 | counter));  // counter: der des $1C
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
    // Junge und Hund anhalten ($8CDF0E): beide stehen in der Titelszene außerhalb des Bildes (title_script_actors.h).
    install_operand_reader(vm, 0xC0, "");
}

}  // namespace evermore
