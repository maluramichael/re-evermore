#include "menu/ring_title.h"

#include "text/number.h"

namespace evermore::menu {
namespace {

constexpr std::uint16_t kPouchParameter = 8;  // Beutel: ohne Anzahl

std::string compare(std::uint16_t before, std::uint16_t after) {
    return game_number(before) + '^' + game_number(after);
}

std::string times(int n) {
    return "* " + game_number(static_cast<std::uint32_t>(n));
}

// Count of thing n, directly behind the name.
std::string stock(Bytes counts, std::size_t n) {
    return " *" + game_number(n < counts.size() ? counts[n] : 0u);
}

// $8EA456: außer bei der Bazooka der Angriff der angelegten und der gewählten Waffe.
void weapon_title(RingTitle& title, const RingRom& rom, const RingInventory& inv, std::uint16_t param) {
    if (param == kBazooka) return;
    title.right = compare(rom.attack(rom.weapon_record(inv.equipped_weapon)), rom.attack(rom.weapon_record(param)));
}

// $8EA51D: Vorrat hinter dem Namen, rechts der Angriff jetzt (mit Bazooka: der geladenen Munition) und danach.
void ammo_title(RingTitle& title, const RingRom& rom, const RingInventory& inv, std::uint16_t param) {
    title.after_name = stock(inv.ammo, param / 2u);
    std::uint16_t x = inv.equipped_weapon;
    if (x == kBazooka) x = wrap16(x + inv.loaded_ammo);
    title.right = compare(rom.attack(rom.weapon_record(x)), rom.attack(rom.ammo_record(param)));
}

// $8EA606: Verteidigung des angelegten und des gewählten Stücks.
void gear_title(RingTitle& title, const RingRom& rom, const RingInventory& inv, std::uint16_t param) {
    const std::uint16_t worn = inv.worn[static_cast<std::size_t>(gear_slot(param))];
    const std::uint16_t before = worn != 0 ? rom.defense(worn) : std::uint16_t{0};
    title.right = compare(before, rom.defense(rom.gear_record(param)));
}

}  // namespace

RingTitle ring_title(const RingRom& rom, const RingInventory& inventory, RingKind ring, std::uint16_t entry_id) {
    const RingEntry entry = rom.entry(entry_id);
    RingTitle title;
    title.name = rom.name(entry);
    const std::uint16_t param = entry.parameter;
    switch (ring) {
        case RingKind::Weapons:
            weapon_title(title, rom, inventory, param);
            break;
        case RingKind::Ammo:
            ammo_title(title, rom, inventory, param);
            break;
        case RingKind::Armor:
        case RingKind::Helmets:
        case RingKind::Gloves:
        case RingKind::Collars:
            gear_title(title, rom, inventory, param);
            break;
        case RingKind::Alchemy:
            title.right = times(formula_uses(rom, inventory, param));
            break;
        case RingKind::Items:
            if (param != kPouchParameter && param < inventory.items.size()) title.right = times(inventory.items[param]);
            break;
        default:
            break;  // Statusringe: nur der Name
    }
    return title;
}

RingTitle shop_title(const RingRom& rom, const RingInventory& inventory, const ShopEntry& selected) {
    const RingEntry entry = rom.entry(selected.id);
    const RingKind ring = selected.ring;
    RingTitle title;
    title.name = rom.name(entry);
    title.right = game_number(selected.price);
    if (ring == RingKind::BuyIngredients) {
        title.after_name = stock(inventory.ingredients, entry.parameter);
        title.right.insert(0, "5@");
    } else if (ring == RingKind::BuyGear || ring == RingKind::SellGear) {
        title.after_name = stock(inventory.gear, entry.parameter / 2u - 1u);  // parameter 0 wraps: count 0
    } else {
        title.after_name = stock(inventory.items, entry.parameter);
    }
    return title;
}

}  // namespace evermore::menu
