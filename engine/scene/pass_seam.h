#pragma once
// Main loop test seams for comparison with the oracle; the game never sets them.
#include <cstdint>
#include <functional>
#include "core/span.h"

#include "script/vm.h"

namespace evermore {

// Test seam before characters on each pass: the original advances random state in its idle loop as often as
// available CPU time allows; paths, the dog, and enemies depend on it.
using PassSeam = std::function<void(script::Vm&)>;
// Test seam for pathfinding in the idle loop (FieldActors::idle_search).
using SearchSeam = std::function<bool(span<const std::uint8_t> wram, int done)>;

}  // namespace evermore
