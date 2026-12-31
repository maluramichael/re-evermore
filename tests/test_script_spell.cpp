// What the recordings of Acid Rain and Flash (tests/test_attacks.cpp) do not show of a spell cast by a script: targets
// that throw it back, a cast with few free slots or none and the name in another language.
#include <cstdint>
#include <string>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "core/format.h"
#include "scene/actors.h"
#include "scene/effect_script.h"
#include "scene/script_spell.h"
#include "script/memory.h"
#include "script/text_box.h"
#include "script/vm.h"
#include "support.h"
#include "text/language.h"

using namespace evermore;
using evermore::script::Vm;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr std::uint16_t kCaster = 0x401D, kBoy = script::kBoyEntity, kDog = script::kDogEntity, kThird = 0x3F8F;
constexpr std::uint16_t kCursor = 0x14, kList = 0x2E;  // of a slot
constexpr std::uint16_t kFlash = 0x02, kFirstSlot = 0x3564, kSlotBytes = 0x76, kSlots = 8;
constexpr std::uint16_t kMessageBytes = 3;
constexpr std::uint16_t kState = 0x10, kFlags14 = 0x14, kHeld = 0x1000, kThrowsBack = 0x10;

// The targets of the slot after the pass with command $52 ($919C3E).
std::string targets_left(Bytes rom, const std::vector<std::uint16_t>& targets,
                         const std::vector<std::uint16_t>& throwing) {
    Vm vm(rom);
    ActorEngine actors(rom);
    for (const std::uint16_t f : throwing) {
        vm.w16(f + kFlags14, kThrowsBack);
        vm.w16(f + kState, kHeld);
    }
    const std::uint16_t slot = free_effect_slot(vm.mem);
    cast_script_spell(vm, {kCaster, 0, 50, targets});
    for (int pass = 0; pass < 2; ++pass) tick_effect_scripts(vm, actors);
    std::string out;
    for (std::uint32_t at = slot + kList; vm.r16(at) != 0; at += 2) out += evermore::format("{:04X} ", vm.r16(at));
    for (const std::uint16_t f : throwing)
        if (vm.r16(f + kState) & kHeld) out += "held ";
    return out;
}

std::string message(const Vm& vm) {
    const std::uint32_t entry = vm.r16(script::kMessageQueue) | std::uint32_t{vm.mem[script::kMessageQueue + 2]} << 16;
    const std::vector<std::uint8_t> text = script::message_text(vm, entry);
    return {text.begin(), text.end() - 1};
}

}  // namespace

EVERMORE_TEST_DATA(script_spell_thrown_back) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    const auto expect = [&](const std::vector<std::uint16_t>& targets, const std::vector<std::uint16_t>& throwing,
                            const std::string& want) {
        const std::string got = targets_left(rom, targets, throwing);
        check(got == want, evermore::format("{} throwing: targets {}(expected {})", throwing.size(), got, want));
    };
    expect({kBoy, kDog}, {}, "4E89 4F37 ");
    expect({kBoy, kDog}, {kDog}, "4E89 401D ");
    expect({kBoy, kDog}, {kBoy, kDog}, "401D ");
    expect({kThird, kBoy, kDog}, {kBoy, kDog}, "401D ");
}

EVERMORE_TEST_DATA(script_spell_needs_free_slot) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    Vm vm(rom);
    while (const std::uint16_t slot = free_effect_slot(vm.mem)) vm.w16(slot + kCursor, 1);
    const std::vector<std::uint8_t> before = vm.mem;
    check(cast_script_spell(vm, {kCaster, 0, 50, {kBoy}}) && vm.mem == before, "all slots taken: nothing is cast");
}

// Flash ($8CD4D6): a slot of the second list and the name once per target. The last free slot takes all targets; when
// the slots run out later, the targets left over get nothing.
EVERMORE_TEST_DATA(script_spell_flash_slots) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    const auto expect = [&rom](std::uint16_t free, const std::vector<std::uint16_t>& targets, const std::string& want) {
        Vm vm(rom);
        const auto slot = [](std::uint32_t n) { return kFirstSlot + kSlotBytes * n; };
        for (std::uint32_t n = free; n < kSlots; ++n) vm.w16(slot(n) + kCursor, 1);
        const bool built = cast_script_spell(vm, {kCaster, kFlash, 200, targets});
        std::string got;
        for (std::uint32_t n = 0; n < free; ++n) {
            if (vm.r16(slot(n) + kCursor) == 0) continue;
            for (std::uint32_t at = slot(n) + kList; vm.r16(at) != 0; at += 2)
                got += evermore::format("{:04X} ", vm.r16(at));
            got += "| ";
        }
        got += evermore::format("names {}", vm.r16(script::kMessageTail) / kMessageBytes);
        check(built && got == want, evermore::format("{} slots free: {} (expected {})", free, got, want));
    };
    expect(8, {kBoy, kDog}, "4E89 | 4F37 | names 2");
    expect(1, {kBoy, kDog, kThird}, "4E89 4F37 3F8F | names 1");
    expect(2, {kBoy, kDog, kThird}, "4E89 | 4F37 | names 2");
    expect(0, {kBoy}, "names 0");
    expect(8, {}, "names 0");
}

EVERMORE_TEST_DATA(script_spell_shows_its_name) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    Vm vm(rom);
    cast_script_spell(vm, {kCaster, 0, 50, {kBoy}});
    check(message(vm) == "Acid Rain", "message: " + message(vm));
    for (const TextLanguage& l : find_text_languages(rom, rom_dir)) {
        text_language() = &l;
        const std::string name = message(vm);
        text_language() = nullptr;
        check(!name.empty() && name != "Acid Rain", std::string(l.name) + ": " + name);
    }
}
