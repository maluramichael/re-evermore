#pragma once
// Titelzeile des Rings: Name des gewählten Eintrags und der Zusatz je Ringart (secret-of-evermore-re
// docs/ring-menu.md, "Titelzeile"). Texte in den Zeichen des Spiels: "*" ist in seiner Schrift das Malzeichen,
// "^" der Pfeil.
#include <cstdint>
#include <string>
#include "re/string_view.h"

#include "menu/ring_lists.h"

namespace evermore {
namespace menu {

struct RingTitle {
    re::string_view name;    // Sicht in die ROM
    std::string after_name;  // direkt hinter dem Namen (nur Munition: " *100")
    std::string right;       // rechtsbündig: "* 2", "200^25" oder leer
};

RingTitle ring_title(const RingRom& rom, const RingInventory& inventory, RingKind ring, std::uint16_t entry_id);

}  // namespace menu
}  // namespace evermore
