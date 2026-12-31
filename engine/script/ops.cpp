#include "script/ops.h"

#include "script/main_loop.h"
#include "script/text_box.h"

namespace evermore::script {

namespace {

constexpr std::uint32_t kSubScripts = 0x938008;  // $93:8008: offset of the subscript table for $A3 ($8CD789)
constexpr std::uint16_t kHudShown = 0x0B29;      // Bit 0: HUD sichtbar, folgt Flag $497 ($8CE648)
constexpr std::uint16_t kHudFlagByte = kVarsA + (0x497 >> 3);
constexpr std::uint16_t kScriptLayers = 0x235B;     // same four as script variables ($2258 + $103)
constexpr std::uint32_t kShopItemTable = 0x8CE712;  // shop list byte of an item number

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
    vm.set_op(0x17, [](Vm& v) {  // SET_WORD_FAST ($8CDB86): Wort ab $2258 + Wort = Wort
        const std::uint32_t a = u16(kVarsA + v.fetch16());
        v.w16(a, v.fetch16());
        return true;
    });
    vm.set_op(0x10, write_byte(kVarsA));
    vm.set_op(0x14, write_byte(kVarsA));
    vm.set_op(0x11, write_byte(kVarsB));
    vm.set_op(0x15, write_byte(kVarsB));
    vm.set_op(0x1C, write_word(kVarsA));
    vm.set_op(0x1D, write_word(kVarsB));
    vm.set_op(0x0D, [](Vm& v) {  // SETBIT_2834 ($8CDC17), like $0C with $2834
        const std::uint16_t n = v.fetch16();
        const std::uint32_t addr = u16(kVarsB + (n >> 3u));
        if (v.expr())
            v.mem[addr] |= v.rom8(kBitMask + (n & 7u));
        else
            v.mem[addr] &= v.rom8(kBitClear + (n & 7u));
        return true;
    });
}

// $8CD971 / $8CD940: add an amount to the 24-bit counter at $0AC6 + offset (money per currency).
void add_money(Vm& v, std::uint16_t offset, std::uint32_t amount) {
    const std::uint32_t at = u16(0x0AC6u + offset);
    const std::uint32_t sum = (v.r16(at) | static_cast<std::uint32_t>(v.mem[at + 2]) << 16) + amount;
    v.w16(at, u16(sum));
    v.mem[at + 2] = static_cast<std::uint8_t>(sum >> 16);
}

void install_words(Vm& vm) {
    vm.set_op(0x7A, [](Vm& v) {  // WRITE_DEREF ($8CE48F): word at address (actor fields)
        const std::uint16_t at = v.expr();
        v.w16(at, v.expr());
        return true;
    });
    vm.set_op(0x84, [](Vm& v) {  // $8CD971: Versatz, Betrag als Ausdruck
        const std::uint16_t offset = v.expr();
        add_money(v, offset, v.expr());
        return true;
    });
    vm.set_op(0x7C, [](Vm& v) {  // GIVE_MONEY ($8CD940): Versatz als Ausdruck, Betrag in drei Bytes
        const std::uint16_t offset = v.expr();
        const std::uint16_t low = v.fetch16();
        add_money(v, offset, low | static_cast<std::uint32_t>(v.fetch8()) << 16);
        return true;
    });
}

void install_shop(Vm& vm, ScriptHost& host) {
    vm.set_shop_ring([h = &host](std::uint16_t keeper, bool sell) { return h->open_shop_ring(keeper, sell); });
    vm.set_op(0x88, [](Vm& v) {  // SHOP_CLEAR ($8CE6AB)
        v.w16(kShopItems, 0xFFFF);
        v.w16(kShopKinds, 0);
        return true;
    });
    vm.set_op(0x89, [](Vm& v) {  // SHOP_ADD ($8CE6B6): item number, price
        // The original looks for the $FF that ends the list without a limit and never checks whether the list is full:
        // item 48 puts its $FF into the first price. The limit here only stops a script that did not clear the list.
        constexpr unsigned kSearched = 0x100;
        unsigned count = 0;
        while (count < kSearched && !(v.mem[kShopItems + count] & 0x80)) ++count;
        if (count == kSearched) {
            v.fail("$89: the shop list has no end");
            return true;
        }
        const std::uint16_t item = v.expr();
        // One kind bit by the range of the item number; what the three ranges are is not decoded.
        const unsigned kind = item < 8 ? 0x02u : item < 0x30 ? 0x04u : 0x08u;
        v.w16(kShopKinds, u16(v.r16(kShopKinds) | kind));
        v.mem[kShopItems + count] = v.rom8(kShopItemTable + item);
        v.mem[kShopItems + count + 1] = 0xFF;
        v.w16(kShopPrices + 2 * count, v.expr());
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
    // $26 ($8CE007) and $91 ($8CE051): if the screen is off or black, first call $8085D8 (only if it is not already
    // off), then move the camera to the target and set brightness to 0. $26 then fades in to 15; $91 sets brightness
    // immediately to the expression value.
    const auto dark_then = [h](Vm& v, const std::function<void()>& then) {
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
        const std::uint16_t level = u16(v.expr() & 0x0F);
        dark_then(v, [&v, level] {
            v.w16(kFadeMax, level);
            v.w16(kBrightness, level);
        });
        return true;
    });
}

void install_shake(Vm& vm) {
    vm.set_op(0x8D, [](Vm& v) {  // SCREEN_SHAKE ($8CE786): on ($90989C, amplitude 4) or off ($909893)
        if (v.fetch8() != 0) {
            constexpr std::uint16_t kDefaultAmount = 4;
            v.w16(kShakeOn, u16(v.r16(kShakeOn) + 1));
            v.w16(kShakeAmount, kDefaultAmount);
            v.w16(kShakeAmount + 2u, kDefaultAmount);
        } else {
            for (const std::uint16_t a : {kShakeOn, kShakeX, kShakeY, kShakeExtra}) v.w16(a, 0);
        }
        return true;
    });
}

void install_layers(Vm& vm, ScriptHost& host) {
    // $82 ($8CE610) and $83 ($8CE648) write TM/TS/CGADSUB/CGWSEL directly to registers (through the host); the state
    // for this is HUD bit $0B29 = flag $497.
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

void install_colors(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0x97,
              [h](Vm& v) {  // ?OP_7SUB ($8CE8B2): red, green, blue additions, amount, target color, first color, count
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
    vm.set_op(0xB6, [h](Vm& v) {  // TILE_FLASH ($8CEC5E): palette row, first and last color, passes per step
        ScriptHost::ColorCycle c;
        c.row = v.expr();
        c.first = v.expr();
        const int last = v.expr();
        c.length = last - c.first + 1;
        c.speed = static_cast<std::int16_t>(v.expr());
        h->cycle_colors(c);
        return true;
    });
}

}  // namespace

std::uint16_t fade_color(std::uint16_t c, const ScriptHost::ColorFade& fade) {
    // Additions as in $8CE8E0: red as is, green << 5, blue with XBA and two ASL (for negative blue this differs from <<
    // 10).
    const std::uint16_t add_r = u16(fade.add_r), add_g = u16(fade.add_g << 5);
    const std::uint16_t raw_b = u16(fade.add_b);
    const std::uint16_t add_b = u16(u16((raw_b << 8) | (raw_b >> 8)) << 2);
    const std::uint16_t f = u16(fade.factor), target = fade.target;
    // $90D36F: for each channel, two 8x8 products ($4202/$4203) in bits 8 to 12, source times (256 - amount) through
    // the complement + 1, target times amount. Amount 0: source; from $100 (positive): target.
    if (f == 0) {
        // unchanged
    } else if (f >= 0x0100 && !(f & 0x8000)) {
        c = target;
    } else {
        const auto mul = [](std::uint16_t v) { return (v & 0xFF) * (v >> 8); };
        const auto channel = [&](std::uint16_t s8, std::uint16_t t8) {
            const std::uint16_t a = u16(((s8 & 0x1F00) | f) ^ 0x00FF), b = u16((t8 & 0x1F00) | f);
            return u16(mul(u16(a + 1)) + mul(b));
        };
        c = u16(((channel(u16(c << 8), u16(target << 8)) >> 8) & 0x1F) |
                ((channel(u16(c << 3), u16(target << 3)) >> 3) & 0x3E0) |
                ((channel(u16(c >> 2), u16(target >> 2)) << 2) & 0x7C00));
    }
    // $8CE92B: channel + addition; negative becomes 0, too large becomes the maximum. Blue checks only the sign.
    const auto clamp = [](std::uint16_t v, std::uint16_t limit, std::uint16_t max) -> std::uint16_t {
        if (v & 0x8000) return 0;
        return v >= limit ? max : v;
    };
    const std::uint16_t red = clamp(u16((c & 0x1F) + add_r), 0x20, 0x1F);
    const std::uint16_t green = clamp(u16((c & 0x3E0) + add_g), 0x400, 0x3E0);
    const std::uint16_t blue_sum = u16((c & 0x7C00) + add_b);
    const std::uint16_t blue = blue_sum & 0x8000 ? 0 : blue_sum;
    return u16(red | green | blue);
}

namespace {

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
    vm.set_op(0x86, [h](Vm& v) {  // ?AUDIO_VOL ($8CE67C): set music volume $9A, command $28
        h->music_volume(static_cast<std::uint8_t>(v.expr()));
        return true;
    });
    vm.set_op(0x87, [h](Vm& v) {  // ?AUDIO_SPD ($8CE696): music tempo, command $2A
        h->music_tempo(v.expr());
        return true;
    });
}

void install_objects(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0x5C, [h](Vm& v) {  // SET_OBJ_STATE ($8CE1CC, $90A372): immediately with bit 15 or a black screen
        const std::uint16_t index = v.expr();
        const std::uint16_t target = v.expr();
        h->set_object(index, target, (target & 0x8000) || (v.mem[kBrightness] & kForcedBlank));
        return true;
    });
    vm.set_op(0x5D, [h](Vm& v) {  // UNLOAD_OBJ_IF ($8CE200): target $7F if the flag is set, otherwise 0
        const std::uint16_t index = v.expr();
        const std::uint16_t flag = v.fetch16();
        const bool set = v.mem[u16(kVarsA + (flag >> 3u))] & v.rom8(kBitMask + (flag & 7u));
        h->set_object(index, set ? 0x7F : 0, v.mem[kBrightness] & kForcedBlank);
        return true;
    });
    vm.set_op(0x62, [h](Vm& v) {  // $8CE3D0: tile animations of a group
        const int group = v.fetch8();
        const std::uint16_t start = v.fetch16();
        h->set_tile_animation(group, start, v.fetch16());
        return true;
    });
    vm.object_count = [h] { return h->object_count(); };
    vm.object_at_target = [h](int i) { return h->object_at_target(i); };
}

// $8CD4B8: caster, spell, strength, then targets up to a zero. A target equal to skipped is left out, 0 skips none.
void cast_spell(Vm& v, ScriptHost& host, std::uint16_t skipped) {
    // The list of a slot of $40 bytes, from +$2E on with a 0 behind it. The original does not check it.
    constexpr std::size_t kMaxTargets = 8;
    ScriptHost::SpellCast cast;
    cast.caster = v.expr();
    cast.spell = v.expr();
    cast.strength = v.expr();
    std::size_t listed = 0;
    while (const std::uint16_t target = v.expr()) {
        if (++listed > kMaxTargets) return v.fail("a spell with more than 8 targets");
        if (target != skipped) cast.targets.push_back(target);
    }
    if (v.error.empty()) host.cast_spell(cast);
}

void install_spells(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0xAC, [h](Vm& v) {  // CAST_SPELL_ALIVE ($8CD4A8): a dog without HP is no target
        constexpr std::uint16_t kDogHp = kDogEntity + 0x2A;
        cast_spell(v, *h, v.r16(kDogHp) == 0 ? kDogEntity : std::uint16_t{0});
        return true;
    });
    vm.set_op(0x9E, [h](Vm& v) {  // CAST_SPELL ($8CD4B5)
        cast_spell(v, *h, 0);
        return true;
    });
}

void install_text(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    for (const std::uint8_t op : {std::uint8_t{0x44}, std::uint8_t{0x45}, std::uint8_t{0x46}, std::uint8_t{0x47}}) {
        vm.set_op(op, [h, op](Vm& v) {  // MSGBOX ($8CDC79) for window $034D + byte * $2C
            TextBoxArgs a;
            a.window = v.fetch8();
            a.col = v.fetch8();
            a.row = v.fetch8();
            a.width = v.fetch8();
            a.height = v.fetch8();
            a.framed = op != 0x47;
            open_text_box(v, *h, a);
            return true;
        });
    }
    vm.set_op(0x81, [h](Vm& v) {  // HIDE_TEXT ($8CE60A)
        hide_messages(v, *h);
        return true;
    });
    vm.set_op(0x51, [h](Vm& v) {  // SHOW_TEXT ($8CDDF3): Wort / 3 = Text-ID
        h->show_text(v.fetch_text());
        return true;
    });
    vm.set_op(0x9A, [h](Vm& v) {  // SET_FONT ($8CEAD0): offset into the word table $8CEAE7
        h->set_font(v.expr() / 2);
        return true;
    });
    vm.set_op(0x80, [h](Vm& v) {  // UNHIDE_TEXT ($8CE604, $8CC920)
        resume_messages(v, *h);
        return true;
    });
    vm.set_op(0x52, [h](Vm& v) {  // SHOW_TEXT_UNWIN2 ($8CDD87): Meldung, Wort / 3 = Text-ID
        queue_message(v, *h, u16(v.fetch_text()));
        return true;
    });
    vm.set_op(0x5A, [h](Vm& v) {  // $8CE290: remove messages and pause
        drop_messages(v, *h);
        return true;
    });
    vm.set_op(0x5B, [h](Vm& v) {  // $8CE296 ($8CC9CC): resume, except while the HUD is sliding
        constexpr std::uint16_t kHudSlide = 0x0B79;
        if (v.mem[kHudSlide] & 0x40) return true;
        if (v.mem[kHudSlide] & 0x80)
            v.fail("$5B während das HUD gleitet ($8CC9D4)");
        else
            resume_messages(v, *h);
        return true;
    });
    vm.set_op(0x55, [h](Vm& v) {  // CLEAR_TEXT ($8CDD71)
        close_text_box(v, *h);
        return true;
    });
}

void install_purse(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0x9F, [h](Vm& v) {  // CURR_PREP ($8CE9B1)
        open_purse(v, *h);
        return true;
    });
    vm.set_op(0xA0, [h](Vm& v) {  // CURR_SHOW ($8CEA29)
        show_purse(v, *h);
        return true;
    });
    vm.set_op(0xA1, [h](Vm& v) {  // CURR_HIDE ($8CEA60)
        close_purse(v, *h);
        return true;
    });
}

void install_flight(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    vm.set_op(0x99, [h](Vm& v) {  // MODE7_MAP ($8CEA70): six expressions into $0E72-$0E7B, then flight $80BC00
        constexpr std::uint16_t kMode = 0x0E72, kBytes = 0x0E76, kHeading = 0x0E7A;
        v.w16(kMode, v.expr());
        for (std::uint16_t i = 0; i < 4; ++i) v.mem[kBytes + i] = static_cast<std::uint8_t>(v.expr());
        const std::uint16_t last = v.expr();
        v.w16(kHeading, u16((last << 8) | (last >> 8)));  // XBA
        h->mode7_flight();
        return true;
    });
}

void install_calls(Vm& vm, ScriptHost& host) {
    ScriptHost* h = &host;
    const Vm::Op call_sub = [](Vm& v) {  // CALL_SUB ($8CD789): entry byte * 3 in the table at $93:8000 + [$93:8008]
        const std::uint16_t n = v.fetch8();
        const std::uint32_t t = 0x938000u + u16(n * 3 + v.rom16(kSubScripts) + v.rom16(0x938000));
        v.call_packed(v.rom16(t) | static_cast<std::uint32_t>(v.rom8(t + 2)) << 16);
        return false;
    };
    vm.set_op(0xA3, call_sub);
    vm.set_op(0xB0, Vm::with_args(call_sub));  // $8CD786, falls through into $A3
    vm.set_op(0x22, [h](Vm& v) {               // CHANGE_MAP ($8CDF5A): x, y (Kacheln), Karte
        const std::uint16_t x = u16(v.fetch8() << 3), y = u16(v.fetch8() << 3);
        const int map = v.fetch16() & 0xFF;
        change_to_map(v, *h, {map, x, y});
        return false;
    });
}

}  // namespace

void change_to_map(Vm& v, ScriptHost& host, MapTarget to) {
    ScriptHost* h = &host;
    v.restart_list();
    h->screen_off([&v, h, to] {
        v.clear_slots();
        v.w16(kMap, static_cast<std::uint16_t>(to.map));
        // Loader $908E95 and actors ($8FB33F, $8FB3E5 at x, y) belong to the scene; the map script follows.
        h->change_map(to.map, to.x, to.y, [&v, map = to.map] { v.start_map(map); });
    });
}

void install_common_ops(Vm& vm, ScriptHost& host) {
    install_variable_writes(vm);
    install_words(vm);
    install_shop(vm, host);
    install_brightness(vm, host);
    install_layers(vm, host);
    install_shake(vm);
    install_audio(vm, host);
    install_colors(vm, host);
    install_objects(vm, host);
    install_spells(vm, host);
    install_text(vm, host);
    install_purse(vm, host);
    install_calls(vm, host);
    install_flight(vm, host);
}

}  // namespace evermore::script
