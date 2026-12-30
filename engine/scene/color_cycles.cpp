#include "scene/color_cycles.h"

namespace evermore {

using script::Vm;

namespace {
constexpr int kRows = 16, kFirstSpriteRow = 8;
}  // namespace

ColorCycles load_sprite_cycles(const Vm& vm) {
    ColorCycles out{};
    for (std::size_t i = kSpriteCycles; i < out.size(); ++i)
        out[i] = {vm.mem[kCycleFirst + i], vm.mem[kCycleA + i], vm.mem[kCycleB + i], vm.mem[kCycleCounter + i],
                  static_cast<std::int8_t>(vm.mem[kCycleSpeed + i])};
    return out;
}

void store_sprite_cycles(Vm& vm, const ColorCycles& cycles) {
    for (std::size_t i = kSpriteCycles; i < cycles.size(); ++i) {
        const Field::CycleSlot& s = cycles[i];
        vm.mem[kCycleFirst + i] = s.first;
        vm.mem[kCycleA + i] = s.a;
        vm.mem[kCycleB + i] = s.b;
        vm.mem[kCycleCounter + i] = s.counter;
        vm.mem[kCycleSpeed + i] = static_cast<std::uint8_t>(s.speed);
    }
}

void start_color_cycle(Vm& vm, ActorEngine& actors, Field& field, const script::ScriptHost::ColorCycle& cycle) {
    // The original takes any number and then writes beside its tables.
    if (cycle.row < 0 || cycle.row >= kRows) return vm.fail("$B6: no such palette row");
    const std::uint16_t palette = vm.r16(kRowPalette);
    if (cycle.row >= kFirstSpriteRow && palette != 0) {
        const int row = cycle.row - kFirstSpriteRow;
        const std::uint16_t ptr = script::u16(palette + actors::kPaletteOverrideBase);
        vm.w16(script::u16(actors::kPalCache + 2 * row), ptr);
        actors.load_palette(vm, row, ptr);
    }
    const Field::CycleSlot slot{static_cast<std::uint8_t>(cycle.row * 16 + cycle.first), 0,
                                static_cast<std::uint8_t>(cycle.length), 0, static_cast<std::int8_t>(cycle.speed)};
    if (cycle.row < kFirstSpriteRow) return register_cycle_at(field.cycles, 2 * cycle.row, slot);
    ColorCycles cycles = load_sprite_cycles(vm);
    register_cycle_at(cycles, 2 * cycle.row, slot);
    store_sprite_cycles(vm, cycles);
}

}  // namespace evermore
