#include "script/ops.h"

#include "script/main_loop.h"
#include "script/text_box.h"

namespace evermore::script {

namespace {

constexpr std::uint32_t kSubScripts = 0x938008;  // $93:8008: Versatz der Unterskripttabelle für $A3 ($8CD789)
constexpr std::uint16_t kHudShown = 0x0B29;      // Bit 0: HUD sichtbar, folgt Flag $497 ($8CE648)
constexpr std::uint16_t kHudFlagByte = kVarsA + (0x497 >> 3);
constexpr std::uint16_t kMapLayers = 0x0F82;     // TM, TS, CGADSUB, CGWSEL aus dem Kartenkopf ($90901E)
constexpr std::uint16_t kScriptLayers = 0x235B;  // dieselben vier aus Skriptvariablen ($2258 + $103)

void install_variable_writes(Vm& vm) {
    // $8CDBED/$8CDBE8: Byte = Ausdruck; $14/$15 nutzen denselben Handler wie $10/$11, $1C/$1D wie $18/$19.
    const auto write_byte = [](std::uint16_t base) {
        return [base](Vm& v) {
            const std::uint32_t a = u16(base + v.fetch16());
            v.mem[a] = static_cast<std::uint8_t>(v.expr());
            return true;
        };
    };
    const auto write_word = [](std::uint16_t base) {
        return [base](Vm& v) {
            const std::uint32_t a = u16(base + v.fetch16());
            v.w16(a, v.expr());
            return true;
        };
    };
    vm.set_op(0x10, write_byte(kVarsA));
    vm.set_op(0x14, write_byte(kVarsA));
    vm.set_op(0x11, write_byte(kVarsB));
    vm.set_op(0x15, write_byte(kVarsB));
    vm.set_op(0x1C, write_word(kVarsA));
    vm.set_op(0x1D, write_word(kVarsB));
    vm.set_op(0x0D, [](Vm& v) {  // SETBIT_2834 ($8CDC17), wie $0C mit $2834
        const std::uint16_t n = v.fetch16();
        const std::uint32_t addr = u16(kVarsB + (n >> 3u));
        if (v.expr())
            v.mem[addr] |= v.rom8(kBitMask + (n & 7u));
        else
            v.mem[addr] &= v.rom8(kBitClear + (n & 7u));
        return true;
    });
}

void install_brightness(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0x27, [](Vm& v) {  // FADE_OUT ($8CDFF9)
        v.w16(kFadeMax, kFullBrightness);
        v.w16(kFadeRequest, kFadeRunning);  // Ziel 0
        return true;
    });
    // $26 ($8CE007) und $91 ($8CE051): ist das Bild aus oder schwarz, erst $8085D8 (nur wenn es nicht schon
    // abgeschaltet ist), dann Kamera aufs Ziel und Helligkeit 0. $26 blendet danach auf 15 ein, $91 setzt die
    // Helligkeit sofort auf den Ausdruck.
    const auto dark_then = [h](Vm& v, std::function<void()> then) {
        const std::uint8_t b = v.mem[kBrightness];
        if (!(b & kForcedBlank) && (b & kFullBrightness) != 0) return then();
        const auto place = [&v, h, then] {
            place_camera(v);
            h->camera_placed();
            v.w16(kBrightness, 0);
            then();
        };
        if (b & kForcedBlank) return place();
        h->screen_off(place);
    };
    vm.set_op(0x26, [dark_then](Vm& v) {
        dark_then(v, [&v] {
            v.w16(kFadeMax, kFullBrightness);
            v.w16(kFadeRequest, kFadeRunning | kFullBrightness);
        });
        return true;
    });
    vm.set_op(0x91, [dark_then](Vm& v) {
        const std::uint16_t level = v.expr() & 0x0F;
        dark_then(v, [&v, level] {
            v.w16(kFadeMax, level);
            v.w16(kBrightness, level);
        });
        return true;
    });
}

void install_layers(Vm& vm, ScriptHost& host) {
    // $82 ($8CE610) und $83 ($8CE648) schreiben TM/TS/CGADSUB/CGWSEL direkt in die Register (an den Wirt); Zustand
    // ist dazu das HUD-Bit $0B29 = Flag $497.
    ScriptHost* h = &host;
    const auto layers = [h](std::uint16_t from) {
        return [h, from](Vm& v) {
            h->set_layers({v.mem[from], v.mem[from + 1u], v.mem[from + 2u], v.mem[from + 3u]});
            v.mem[kHudShown] &= 0xFE;
            if (v.mem[kHudFlagByte] & 0x80) v.mem[kHudShown] = 1;
            return true;
        };
    };
    vm.set_op(0x82, layers(kScriptLayers));
    vm.set_op(0x83, layers(kMapLayers));
}

void install_color_fade(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0x97, [h](Vm& v) {  // ?OP_7SUB ($8CE8B2): Rot, Grün, Blau dazu, Anteil, Zielfarbe, erste Farbe, Anzahl
        ScriptHost::ColorFade f;
        f.add_r = static_cast<std::int16_t>(v.expr());
        f.add_g = static_cast<std::int16_t>(v.expr());
        f.add_b = static_cast<std::int16_t>(v.expr());
        f.factor = v.expr();
        f.target = v.expr();
        f.first = v.expr();
        f.count = v.expr();
        h->color_fade(f);
        return true;
    });
}

void install_audio(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0x33, [h](Vm& v) {  // MUSIC ($8CDABF)
        h->music(v.fetch8());
        return true;
    });
    for (const std::uint8_t op : {std::uint8_t{0x30}, std::uint8_t{0x31}}) {  // SFX, SFX2 ($8CDA90)
        vm.set_op(op, [h](Vm& v) {
            h->sound(v.fetch8());
            return true;
        });
    }
    vm.set_op(0x58, [h](Vm&) {  // FADEIN_VOL ($8CE088)
        h->volume_fade(true);
        return true;
    });
    vm.set_op(0x59, [h](Vm&) {  // FADEOUT_VOL ($8CE075)
        h->volume_fade(false);
        return true;
    });
    vm.set_op(0x86, [](Vm& v) {  // ?AUDIO_VOL ($8CE67C), Lautstärke macht engine/audio
        v.expr();
        return true;
    });
}

void install_objects(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0x5C, [h](Vm& v) {  // SET_OBJ_STATE ($8CE1CC, $90A372): sofort mit Bit 15 oder schwarzem Bild
        const std::uint16_t index = v.expr();
        const std::uint16_t target = v.expr();
        h->set_object(index, target, (target & 0x8000) || (v.mem[kBrightness] & kForcedBlank));
        return true;
    });
    vm.object_count = [h] { return h->object_count(); };
    vm.object_at_target = [h](int i) { return h->object_at_target(i); };
}

void install_text(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0x47, [h](Vm& v) {  // MSGBOX ($8CDC79) für das Fenster $034D + Byte * $2C
        TextBoxArgs a;
        a.window = v.fetch8();
        a.col = v.fetch8();
        a.row = v.fetch8();
        a.width = v.fetch8();
        a.height = v.fetch8();
        open_text_box(v, *h, a);
        return true;
    });
    vm.set_op(0x51, [h](Vm& v) {  // SHOW_TEXT ($8CDDF3): Wort / 3 = Text-ID
        h->show_text(v.fetch16() / 3);
        return true;
    });
    vm.set_op(0x55, [h](Vm& v) {  // CLEAR_TEXT ($8CDD71)
        close_text_box(v, *h);
        return true;
    });
}

void install_calls(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0xA3, [](Vm& v) {  // CALL_SUB ($8CD789): Eintrag Byte * 3 der Tabelle ab $93:8000 + [$93:8008]
        const std::uint16_t n = v.fetch8();
        const auto rd16 = [&v](std::uint32_t a) { return u16(v.rom8(a) | v.rom8(a + 1) << 8); };
        const std::uint32_t t = 0x938000u + u16(n * 3 + rd16(kSubScripts) + rd16(0x938000));
        v.call_packed(rd16(t) | static_cast<std::uint32_t>(v.rom8(t + 2)) << 16);
        return false;
    });
    vm.set_op(0x22, [h](Vm& v) {  // CHANGE_MAP ($8CDF5A): x, y (Kacheln), Karte
        const std::uint16_t x = u16(v.fetch8() << 3), y = u16(v.fetch8() << 3);
        const int map = v.fetch16() & 0xFF;
        v.restart_list();
        h->screen_off([&v, h, map, x, y] {
            v.clear_slots();
            v.w16(kMap, static_cast<std::uint16_t>(map));
            // Lader $908E95 und Figuren ($8FB33F, $8FB3E5 an x, y) gehören zur Szene; danach das Kartenskript.
            h->change_map(map, x, y, [&v, map] { v.start_map(map); });
        });
        return false;
    });
}

}  // namespace

void install_common_ops(Vm& vm, ScriptHost& host) {
    install_variable_writes(vm);
    install_brightness(vm, host);
    install_layers(vm, host);
    install_audio(vm, host);
    install_color_fade(vm, host);
    install_objects(vm, host);
    install_text(vm, host);
    install_calls(vm, host);
}

}  // namespace evermore::script
