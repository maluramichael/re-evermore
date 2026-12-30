#pragma once
// The shop list in WRAM: the script commands $88 and $89 write it, the rings of a shop read it.
#include <cstdint>

namespace evermore {

// Item bytes (bit 7 ends them), one price word for each and one bit per kind of item.
constexpr std::uint16_t kShopItems = 0x0B97, kShopPrices = 0x0BC7, kShopKinds = 0x0E6E;

}  // namespace evermore
