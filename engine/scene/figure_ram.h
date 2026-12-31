#pragma once
// WRAM addresses used by several parts of the figure pass (bank $7E): controls, tracks, dog, enemies, and
// random draws before the figures.
#include <cstddef>
#include <cstdint>

#include "core/bytes.h"
#include "sprite/actor_word.h"

namespace evermore::figure_ram {

inline constexpr std::size_t kChainHead = 0x3DDF;  // Figure chain, linked through +$5E
inline constexpr std::size_t kMaxActors = 256;     // Guard against a broken chain in the image.

// Is address in the chain starting at $3DDF? The figure pass reports a chain with no end as an error. Here it counts as
// no.
inline bool in_chain(Bytes wram, std::uint16_t address) {
    std::size_t n = 0;
    for (std::uint16_t e = read_u16(wram, kChainHead); e != 0 && ++n <= kMaxActors;
         e = read_u16(wram, e + static_cast<std::size_t>(ActorWord::Next)))
        if (e == address) return true;
    return false;
}

// $8FCBB3: +$10 and +$12 of the working figure before its control routine.
inline constexpr std::uint16_t kOldState = 0x0EB8, kOldFlags = 0x0EBA;

// DP $4E: Last used control block. The idle loop ($8F97C8) and steering write it. An enemy without its own
// block follows this block's target on its way home ($8FDAAD).
inline constexpr std::uint16_t kDpControl = 0x004E;

// Dog's sniff point ($8FDC7A sets it, $8FD0A1 heads there): Position, layer, set flag and cell byte offset.
inline constexpr std::uint16_t kSniffX = 0x1455, kSniffY = 0x1457, kSniffLevel = 0x1459, kSniffSet = 0x145B,
                               kSniffCell = 0x145D;
inline constexpr std::uint16_t kDogToSniff = 9;  // Dog's +$78: On the way there

}  // namespace evermore::figure_ram
