#pragma once
// Titelzeile des Rings: Name des gewählten Eintrags und der Zusatz je Ringart (secret-of-evermore-re
// docs/ring-menu.md, "Titelzeile"). Texte in den Zeichen des Spiels: "*" ist in seiner Schrift das Malzeichen,
// "^" der Pfeil.
#include <cstdint>
#include <string>
#include <string_view>

#include "menu/ring_lists.h"

namespace evermore::menu {

struct RingTitle {
    std::string_view name;   // Sicht in die ROM
    std::string after_name;  // direkt hinter dem Namen (Munition und Laden: " *100")
    std::string right;       // rechtsbündig: "* 2", "200^25", im Laden der Preis, oder leer
};

RingTitle ring_title(const RingRom& rom, const RingInventory& inventory, RingKind ring, std::uint16_t entry_id);
// Title of the selected entry of a shop ring: name, count the player owns (also 0) and price, "5@30" for five of an
// ingredient ($8EA9AB, $8EAA6A, $8EA8DC, $8EAB2A, $8EAC0B).
RingTitle shop_title(const RingRom& rom, const RingInventory& inventory, const ShopEntry& selected);

}  // namespace evermore::menu
