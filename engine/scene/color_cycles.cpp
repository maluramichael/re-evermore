#include "scene/color_cycles.h"

namespace evermore {

using script::Vm;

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

}  // namespace evermore
