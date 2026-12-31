// The messages the game builds itself (scene/built_message.h) and the thrown projectiles no recording shows. The
// expected values come from the routines of the original, run by tools/oracle/rom_run.py (messages, throws). It is
// calibrated on record $90:D9E1: its throw is also compared with a recording (tests/test_e2e.cpp).
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "combat/data.h"
#include "core/bytes.h"
#include "scene/actors.h"
#include "scene/built_message.h"
#include "scene/effects.h"
#include "scene/fight.h"
#include "script/memory.h"
#include "script/text_box.h"
#include "script/vm.h"
#include "sprite/actor_word.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

struct Sent {
    std::string text;
    std::uint32_t pointer = 0;
    std::uint16_t tail = 0, next = 0;
};

// Sends one message with the queue at tail and the buffer pointer at ring and reads it back.
template <class Send>
Sent sent(std::uint16_t tail, std::uint16_t ring, Send send) {
    std::vector<std::uint8_t> wram(script::kWramSize);
    write_u16(wram, script::kMessageTail, tail);
    write_u16(wram, kMessageBuffer, ring);
    constexpr std::string_view kBoy = "Boy1", kDog = "Dog2";
    std::copy(kBoy.begin(), kBoy.end(), wram.begin() + script::kBoyName);
    std::copy(kDog.begin(), kDog.end(), wram.begin() + script::kDogName);
    send(wram);
    Sent out;
    out.pointer = peek_u16(wram, script::kMessageQueue + tail) |
                  static_cast<std::uint32_t>(wram[script::kMessageQueue + tail + 2]) << 16;
    for (std::size_t at = out.pointer & 0xFFFF; wram[at] != 0; ++at) out.text += static_cast<char>(wram[at]);
    out.tail = peek_u16(wram, script::kMessageTail);
    out.next = peek_u16(wram, kMessageBuffer);
    return out;
}

void expect(const Sent& got, const std::string& text, std::uint32_t pointer, std::uint16_t tail, std::uint16_t next) {
    check(got.text == text && got.pointer == pointer && got.tail == tail && got.next == next,
          evermore::format("\"{}\" at ${:06X}, tail {:02X}, next ${:04X} (original: \"{}\")", got.text, got.pointer,
                           got.tail, got.next, text));
}

// One throw of tools/oracle/rom_run.py: record, facing, aimed at; speed per axis, passes, highest point, last
// position in sixteenths, power and kind.
struct Throw {
    std::uint16_t record, facing, target_x, target_y, vx, vy;
    int ticks, peak;
    std::uint16_t x, y, power, kind;
};
constexpr std::array<Throw, 32> kThrows = {
    Throw{0xD9E1, 0, 0x260, 0x1D0, 0x0000, 0xFFC0, 48, 276, 0x2000, 0x1440, 0x2D20, 2},
    Throw{0xD9E1, 2, 0x260, 0x1D0, 0x0040, 0xFFC0, 48, 276, 0x2BC0, 0x1440, 0x2D20, 2},
    Throw{0xD9E1, 4, 0x260, 0x1D0, 0x0040, 0x0000, 48, 276, 0x2BC0, 0x2000, 0x2D20, 2},
    Throw{0xD9E1, 6, 0x260, 0x1D0, 0x0040, 0x0040, 48, 276, 0x2BC0, 0x2BC0, 0x2D20, 2},
    Throw{0xD9E1, 8, 0x260, 0x1D0, 0x0000, 0x0040, 48, 276, 0x2000, 0x2BC0, 0x2D20, 2},
    Throw{0xD9E1, 10, 0x260, 0x1D0, 0xFFC0, 0x0040, 48, 276, 0x1440, 0x2BC0, 0x2D20, 2},
    Throw{0xD9E1, 12, 0x260, 0x1D0, 0xFFC0, 0x0000, 48, 276, 0x1440, 0x2000, 0x2D20, 2},
    Throw{0xD9E1, 14, 0x260, 0x1D0, 0xFFC0, 0xFFC0, 48, 276, 0x1440, 0x1440, 0x2D20, 2},
    Throw{0xD9F9, 0, 0x260, 0x1D0, 0x0000, 0xFFB0, 10, 10, 0x2000, 0x1D30, 0x2D20, 2},
    Throw{0xD9F9, 2, 0x260, 0x1D0, 0x0050, 0xFFB0, 10, 10, 0x22D0, 0x1D30, 0x2D20, 2},
    Throw{0xD9F9, 4, 0x260, 0x1D0, 0x0050, 0x0000, 10, 10, 0x22D0, 0x2000, 0x2D20, 2},
    Throw{0xD9F9, 6, 0x260, 0x1D0, 0x0050, 0x0050, 10, 10, 0x22D0, 0x22D0, 0x2D20, 2},
    Throw{0xD9F9, 8, 0x260, 0x1D0, 0x0000, 0x0050, 10, 10, 0x2000, 0x22D0, 0x2D20, 2},
    Throw{0xD9F9, 10, 0x260, 0x1D0, 0xFFB0, 0x0050, 10, 10, 0x1D30, 0x22D0, 0x2D20, 2},
    Throw{0xD9F9, 12, 0x260, 0x1D0, 0xFFB0, 0x0000, 10, 10, 0x1D30, 0x2000, 0x2D20, 2},
    Throw{0xD9F9, 14, 0x260, 0x1D0, 0xFFB0, 0xFFB0, 10, 10, 0x1D30, 0x1D30, 0x2D20, 2},
    Throw{0xDA11, 0, 0x260, 0x1D0, 0x0000, 0xFF60, 10, 10, 0x2000, 0x1A60, 0x2D20, 4},
    Throw{0xDA11, 2, 0x260, 0x1D0, 0x00A0, 0xFF60, 10, 10, 0x25A0, 0x1A60, 0x2D20, 4},
    Throw{0xDA11, 4, 0x260, 0x1D0, 0x00A0, 0x0000, 10, 10, 0x25A0, 0x2000, 0x2D20, 4},
    Throw{0xDA11, 6, 0x260, 0x1D0, 0x00A0, 0x00A0, 10, 10, 0x25A0, 0x25A0, 0x2D20, 4},
    Throw{0xDA11, 8, 0x260, 0x1D0, 0x0000, 0x00A0, 10, 10, 0x2000, 0x25A0, 0x2D20, 4},
    Throw{0xDA11, 10, 0x260, 0x1D0, 0xFF60, 0x00A0, 10, 10, 0x1A60, 0x25A0, 0x2D20, 4},
    Throw{0xDA11, 12, 0x260, 0x1D0, 0xFF60, 0x0000, 10, 10, 0x1A60, 0x2000, 0x2D20, 4},
    Throw{0xDA11, 14, 0x260, 0x1D0, 0xFF60, 0xFF60, 10, 10, 0x1A60, 0x1A60, 0x2D20, 4},
    Throw{0xDA59, 4, 0x260, 0x1D0, 0x0072, 0xFFC7, 10, 10, 0x2402, 0x1DFF, 0x2D20, 2},
    Throw{0xDA59, 4, 0x210, 0x180, 0x000F, 0xFF82, 10, 10, 0x2087, 0x1B92, 0x2D20, 2},
    Throw{0xDA59, 4, 0x1F0, 0x190, 0xFFEE, 0xFF82, 10, 10, 0x1F5E, 0x1B92, 0x2D20, 2},
    Throw{0xDA59, 4, 0x180, 0x1F8, 0xFF81, 0xFFF7, 10, 10, 0x1B89, 0x1FAF, 0x2D20, 2},
    Throw{0xDA59, 4, 0x1C0, 0x230, 0xFF9A, 0x004C, 10, 10, 0x1C6A, 0x22AC, 0x2D20, 2},
    Throw{0xDA59, 4, 0x1F8, 0x290, 0xFFFA, 0x0080, 10, 10, 0x1FCA, 0x2480, 0x2D20, 2},
    Throw{0xDA59, 4, 0x240, 0x240, 0x005A, 0x005A, 10, 10, 0x232A, 0x232A, 0x2D20, 2},
    Throw{0xDA59, 4, 0x200, 0x200, 0xFFD0, 0x0076, 10, 10, 0x1E50, 0x2426, 0x2D20, 2},
};

std::string text_of(const Throw& t) {
    return evermore::format("{:04X}/{:04X} {} {} {:04X}/{:04X} {:04X} {}", t.vx, t.vy, t.ticks, t.peak, t.x, t.y,
                            t.power, t.kind);
}

Throw thrown(const SpriteRom& rom, const combat::CombatRom& tables, Bytes rom_bytes, const Throw& like) {
    constexpr std::uint16_t kThrower = actors::kNpcFirst, kStart = 0x200;
    constexpr std::size_t kSlot = effect_list::kFirst, kControlled = 0x0F44;
    script::Vm vm{rom_bytes};
    vm.w16(kControlled, script::kBoyEntity);
    vm.w16(script::kBoyEntity + static_cast<std::size_t>(ActorWord::X), like.target_x);
    vm.w16(script::kBoyEntity + static_cast<std::size_t>(ActorWord::Y), like.target_y);
    ActorBlock owner;
    owner.set(ActorWord::X, kStart);
    owner.set(ActorWord::Y, kStart);
    owner.set(ActorWord::Facing, like.facing);
    owner.set(ActorWord::Stats, 0x8000);
    std::copy(owner.bytes.begin(), owner.bytes.end(), vm.mem.begin() + kThrower);
    clear_effect_list(vm.mem);
    Fight fight(vm.mem, rom, &tables);
    std::string unsupported;
    launch_projectile(vm.mem, rom, tables, fight, kThrower, owner, AnimLaunch{like.record, 0, 0, 0}, unsupported);
    Throw got = like;
    got.vx = vm.r16(kSlot + 0x20);
    got.vy = vm.r16(kSlot + 0x22);
    got.ticks = got.peak = 0;
    std::vector<SpriteDraw> draws;
    while (vm.r16(kSlot + 0x10) != 0 && got.ticks < 200) {
        EffectTick tick{draws};
        tick_effects(vm.mem, rom, fight, tick);
        unsupported += tick.error + tick.unsupported;
        got.peak = std::max<int>(got.peak, vm.r16(kSlot + 0x18));
        ++got.ticks;
    }
    got.x = vm.r16(kSlot + 0x14);
    got.y = vm.r16(kSlot + 0x16);
    got.power = vm.r16(kSlot + 0x28);
    got.kind = vm.r16(kSlot + 0x2A);
    if (!unsupported.empty()) check(false, "not rebuilt: " + unsupported);
    return got;
}

}  // namespace

EVERMORE_TEST_DATA(built_messages_match_original_code) {
    const auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("no Europe ROM in " + rom_dir);
    const combat::CombatRom rom(bytes);
    constexpr std::array<const char*, 12> kWeapons = {
        "Bone Crusher",  "Gladiator Sword", "Crusader Sword", "Neutron Blade", "Spider's Claw", "Bronze Axe",
        "Knight Basher", "Atom Smasher",    "Horn Spear",     "Bronze Spear",  "Lance",         "Laser Lance"};
    for (std::size_t i = 0; i < kWeapons.size(); ++i)
        expect(
            sent(0, 0x3074, [&](auto& w) { weapon_level_message(w, rom, static_cast<std::uint16_t>(2 * i + 2), 2); }),
            std::string(kWeapons[i]) + " is now level 2", 0x7E3074, 3, 0x30B4);
    // The last entry of the queue and the last buffer: both start again.
    expect(sent(0x18, 0x3234, [&](auto& w) { dog_attack_message(w, rom, 3); }), "Dog attack now level 3", 0x7E3234, 0,
           0x3074);
    constexpr std::array<const char*, 4> kCurrencies = {"talons", "jewels", "gold pieces", "credits"};
    for (std::size_t i = 0; i < kCurrencies.size(); ++i)
        expect(sent(0, 0x3074, [&](auto& w) { money_message(w, rom, 12345, static_cast<std::uint8_t>(3 * i)); }),
               std::string("Received 12,345 ") + kCurrencies[i], 0x7E3074, 3, 0x30B4);
    expect(sent(0, 0x3074, [&](auto& w) { party_level_message(w, rom, combat::PartyMember::Boy, 12); }),
           "Boy1 reaches level 12", 0x7E3074, 3, 0x30B4);
    expect(sent(0, 0x3074, [&](auto& w) { party_level_message(w, rom, combat::PartyMember::Dog, 99); }),
           "Dog2 reaches level 99", 0x7E3074, 3, 0x30B4);
    // The first message of a formula's new level is empty, the queue starts again for it ($91CC89).
    expect(sent(3, 0x3074, [&](auto& w) { formula_level_message(w, rom, 0x1E, 1); }), "Flash now level 1", 0x7E3074, 6,
           0x30B4);
    // An unset pointer (a save state of an older version) must not write into the direct page.
    expect(sent(0, 0, [&](auto& w) { dog_attack_message(w, rom, 1); }), "Dog attack now level 1", 0x7E3074, 3, 0x30B4);
}

EVERMORE_TEST_DATA(thrown_projectiles_match_original_code) {
    const auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("no Europe ROM in " + rom_dir);
    const SpriteRom rom(bytes);
    const combat::CombatRom tables(bytes);
    for (const Throw& want : kThrows) {
        const std::string got = text_of(thrown(rom, tables, bytes, want));
        check(got == text_of(want),
              evermore::format("$90:{:04X} facing {}, target {:X}/{:X}: {} (original {})", want.record, want.facing,
                               want.target_x, want.target_y, got, text_of(want)));
    }
}
