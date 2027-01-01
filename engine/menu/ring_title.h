#pragma once
// Title line of the ring: name of the selected entry and the addition per ring kind (secret-of-evermore-re
// docs/ring-menu.md, "Titelzeile"). Texts in the characters of the game: "*" is the multiplication sign in its font,
// "^" the arrow.
#include <cstdint>
#include <string>
#include <string_view>

#include "menu/ring_lists.h"

namespace evermore::menu {

struct RingTitle {
    std::string_view name;   // view into the ROM
    std::string after_name;  // directly behind the name (ammunition and shop: " *100")
    std::string right;       // right aligned: "* 2", "200^25", in the shop the price, or empty
};

RingTitle ring_title(const RingRom& rom, const RingInventory& inventory, RingKind ring, std::uint16_t entry_id);
// Title of the selected entry of a shop ring: name, count the player owns (also 0) and price, "5@30" for five of an
// ingredient ($8EA9AB, $8EAA6A, $8EA8DC, $8EAB2A, $8EAC0B).
RingTitle shop_title(const RingRom& rom, const RingInventory& inventory, const ShopEntry& selected);

}  // namespace evermore::menu
