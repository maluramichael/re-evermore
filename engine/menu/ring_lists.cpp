#include "menu/ring_lists.h"

#include <algorithm>

#include "core/shop_list.h"

namespace evermore::menu {
namespace {

// Adressen im Arbeitsspeicher ($7E)
constexpr std::size_t kAlchemyFlagBytes = 5;
constexpr std::size_t kLoadedAmmo = 0x2349;
constexpr std::size_t kPouchWords = 0x2517;  // 13 Wörter, $8CC7DE
constexpr int kPouchWordCount = 13;
constexpr std::size_t kInventoryWram = 0x10000;  // jede Adresse der Tabellen liegt in Bank $7E

constexpr int kWeaponCount = 13;
constexpr std::uint8_t kEmptyFormula = 0x80;  // Bit 7 eines Alchemieplatzes
constexpr std::uint16_t kBazookaEntry = 0x40, kPouchEntry = 0x9E;
constexpr std::array<std::uint16_t, 3> kAmmoEntries = {0x42, 0x44, 0x46};
// Einträge der Statusringe
constexpr std::uint16_t kBoyStatus = 0x16, kDogStatus = 0x18, kAction = 0x1A, kControls = 0x1C, kWindows = 0x1E,
                        kEquipment = 0x20, kTargeting = 0x22, kAlchemyPage = 0x24, kSkills = 0x26;

// Ausrüstung je Platz: erster und letzter Parameter ($8E9DAE); der Zähler im Inventar ist Parameter / 2 - 1.
struct GearRange {
    std::uint16_t first, last;
    RingKind ring;
    GearSlot slot;
};
constexpr GearRange kBoyGear[] = {{0x32, 0x48, RingKind::Gloves, GearSlot::Gloves},
                                  {0x1A, 0x30, RingKind::Helmets, GearSlot::Helmet},
                                  {0x02, 0x18, RingKind::Armor, GearSlot::Armor}};
constexpr GearRange kDogGear = {0x4A, 0x50, RingKind::Collars, GearSlot::Collar};
constexpr std::size_t kBoyGearBytes = 36;  // gear[0..35] gehört dem Jungen, der Rest dem Hund

template <std::size_t N>
void copy_bytes(std::array<std::uint8_t, N>& out, Bytes wram, std::size_t at) {
    std::copy_n(wram.begin() + static_cast<std::ptrdiff_t>(at), N, out.begin());
}

bool any_set(Bytes bytes) {
    return std::any_of(bytes.begin(), bytes.end(), [](std::uint8_t b) { return b != 0; });
}

// Die Adressen kommen aus ROM-Tabellen: an $FFFF passt in 64 KiB nur noch das untere Byte.
std::uint16_t flag_word(Bytes wram, std::uint16_t address) {
    return address + 1u < wram.size() ? peek_u16(wram, address) : wram[address];
}

bool read_pouch(const RingRom& rom, Bytes wram) {
    for (int i = 0; i < RingRom::kPouchFlags; ++i) {
        const RamFlag flag = rom.pouch_flag(i);
        if ((flag_word(wram, flag.address) & flag.mask) != 0) return true;
    }
    std::uint16_t sum = 0;
    for (int i = 0; i < kPouchWordCount; ++i)
        sum = wrap16(sum + peek_u16(wram, kPouchWords + 2 * static_cast<std::size_t>(i)));
    return sum != 0;
}

// $8E99D2: von der letzten Waffe zur ersten, gewählt ist die angelegte.
void build_weapons(RingList& list, const RingRom& rom, const RingInventory& inv) {
    list.clear();
    list.selected = 0;
    for (std::uint16_t x = 2 * kWeaponCount; x != 0; x = wrap16(x - 2)) {
        if ((inv.weapons & (1u << (x / 2 - 1))) == 0) continue;
        if (x == inv.equipped_weapon) list.selected = list.count;
        list.add(x == kBazooka ? kBazookaEntry : rom.weapon_entry(x));
    }
}

void keep_selected(RingList& list) {
    if (list.selected >= list.count) list.selected = 0;
}

void build_items(RingList& list, const RingRom& rom, const RingInventory& inv) {
    list.clear();
    if (inv.pouch) list.add(kPouchEntry);
    for (int n = 0; n < static_cast<int>(inv.items.size()); ++n)
        if (inv.items[static_cast<std::size_t>(n)] != 0) list.add(rom.item_entry(n));
    keep_selected(list);
}

void build_alchemy(RingList& list, const RingRom& rom, const RingInventory& inv) {
    list.clear();
    for (std::size_t i = inv.formulas.size(); i-- > 0;)
        if ((inv.formulas[i] & kEmptyFormula) == 0) list.add(rom.formula_entry(inv.formulas[i]));
    keep_selected(list);
}

void build_status(RingList& boy, RingList& dog, const RingInventory& inv) {
    const Bytes gear = inv.gear;
    boy.clear();
    for (const std::uint16_t id : {kBoyStatus, kAction, kControls, kWindows, kTargeting}) boy.add(id);
    if (inv.alchemy_page) boy.add(kAlchemyPage);
    if (any_set(gear.first(kBoyGearBytes))) boy.add(kEquipment);
    boy.add(kSkills);
    keep_selected(boy);

    dog.clear();
    for (const std::uint16_t id : {kDogStatus, kAction, kControls, kWindows, kTargeting}) dog.add(id);
    if (any_set(gear.subspan(kBoyGearBytes))) dog.add(kEquipment);
    keep_selected(dog);
}

// Absteigend; gewählt wird der Eintrag, der bis zum angelegten Satz zuletzt dazukam.
void build_gear(RingList& list, const RingRom& rom, const RingInventory& inv, const GearRange& range) {
    list.clear();
    list.selected = 0;
    for (std::uint16_t param = range.last; param >= range.first; param = wrap16(param - 2)) {
        if (inv.gear[param / 2u - 1] != 0) list.add(rom.gear_entry(param));
        // Ohne ein Stück davor bliebe im Original -1 stehen (angelegt, aber nicht im Inventar).
        if (rom.gear_record(param) == inv.worn[static_cast<std::size_t>(range.slot)])
            list.selected = std::max(list.count - 1, 0);
    }
}

// In the order of memory. The last piece (Spot's Collar) is never offered: the original counts one too few ($8E9CA1).
void build_sell_gear(RingList& list, const RingRom& rom, const RingInventory& inv) {
    for (std::uint16_t param = 2; param < kDogGear.last; param = wrap16(param + 2))
        if (inv.gear[param / 2u - 1] != 0) list.add(rom.gear_entry(param));
}

void build_sell_items(RingList& list, const RingRom& rom, const RingInventory& inv) {
    for (std::size_t n = 0; n < inv.items.size(); ++n)
        if (inv.items[n] != 0) list.add(rom.item_entry(static_cast<int>(n)));
}

std::uint16_t buy_entry(const RingRom& rom, RingStackId stack, std::uint8_t item) {
    if (stack == RingStackId::BuyGear) return rom.gear_entry(item);
    return stack == RingStackId::BuyItems ? rom.item_entry(item) : rom.ingredient_entry(item);
}

// Half of the shop's own price when it sells the thing itself, else the price of the table ($8EAB92, $8EAC74).
std::uint16_t sell_price(const RingRom& rom, const ShopList& shop, RingKind ring, std::uint16_t parameter) {
    for (std::size_t n = 0; n < static_cast<std::size_t>(shop.count); ++n)
        if (shop.items[n] == parameter) return shop.prices[n] / 2;
    return ring == RingKind::SellGear ? rom.gear_price(parameter) : rom.item_price(parameter);
}

}  // namespace

RingInventory read_ring_inventory(const RingRom& rom, Bytes wram) {
    RingInventory inv;
    if (wram.size() < kInventoryWram) return inv;
    for (std::uint16_t x = 2; x <= 2 * kWeaponCount; x = wrap16(x + 2)) {
        const RamFlag flag = rom.weapon_owned(x);
        if ((flag_word(wram, flag.address) & flag.mask) != 0)
            inv.weapons = static_cast<std::uint16_t>(inv.weapons | 1u << (x / 2 - 1));
    }
    inv.equipped_weapon = peek_u16(wram, kEquippedWeapon);
    copy_bytes(inv.formulas, wram, kFormulaSlots);
    copy_bytes(inv.ingredients, wram, kIngredients);
    copy_bytes(inv.items, wram, kItemCounts);
    copy_bytes(inv.gear, wram, kGearCounts);
    copy_bytes(inv.ammo, wram, kAmmoCounts);
    inv.loaded_ammo = wram[kLoadedAmmo];
    for (std::size_t i = 0; i < inv.worn.size(); ++i) inv.worn[i] = peek_u16(wram, kGearAddress[i]);
    inv.alchemy_page = any_set(wram.subspan(kAlchemyFlags, kAlchemyFlagBytes));
    inv.pouch = read_pouch(rom, wram);
    return inv;
}

void build_ring_lists(RingLists& lists, const RingRom& rom, const RingInventory& inventory) {
    build_weapons(lists.of(RingKind::Weapons), rom, inventory);
    build_items(lists.of(RingKind::Items), rom, inventory);
    build_alchemy(lists.of(RingKind::Alchemy), rom, inventory);
    build_status(lists.of(RingKind::Status), lists.of(RingKind::DogStatus), inventory);
}

void build_ammo_ring(RingLists& lists, const RingInventory& inventory) {
    RingList& list = lists.of(RingKind::Ammo);
    list.clear();
    for (std::size_t i = 0; i < kAmmoEntries.size(); ++i)
        if (inventory.ammo[i] != 0) list.add(kAmmoEntries[i]);
    list.selected = inventory.loaded_ammo / 2;
    keep_selected(list);
}

void build_equipment_rings(RingLists& lists, const RingRom& rom, const RingInventory& inventory, RingOwner owner) {
    if (owner == RingOwner::Boy) {
        for (const GearRange& range : kBoyGear) build_gear(lists.of(range.ring), rom, inventory, range);
        lists.of(RingKind::Collars).clear();
        return;
    }
    build_gear(lists.of(kDogGear.ring), rom, inventory, kDogGear);
    for (const GearRange& range : kBoyGear) lists.of(range.ring).clear();
}

ShopList read_shop_list(Bytes wram) {
    constexpr std::uint8_t kEnd = 0x80;
    ShopList shop;
    if (wram.size() < kInventoryWram) return shop;
    shop.kinds = peek_u16(wram, kShopKinds);
    for (std::size_t n = 0; n < shop.items.size() && (wram[kShopItems + n] & kEnd) == 0; ++n) {
        shop.items[n] = wram[kShopItems + n];
        shop.prices[n] = peek_u16(wram, kShopPrices + 2 * n);
        ++shop.count;
    }
    return shop;
}

std::optional<RingStackId> build_buy_ring(RingLists& lists, const RingRom& rom, const ShopList& shop) {
    const std::optional<RingStackId> stack = RingRom::buy_stack(shop.kinds);
    if (!stack) return stack;
    RingList& list = lists.of(rom.stack(*stack).kinds[0]);
    list.clear();
    for (int n = 0; n < shop.count; ++n) list.add(buy_entry(rom, *stack, shop.items[static_cast<std::size_t>(n)]));
    keep_selected(list);
    return stack;
}

std::optional<RingStackId> build_sell_ring(RingLists& lists, const RingRom& rom, const ShopList& shop,
                                           const RingInventory& inventory) {
    const std::optional<RingStackId> stack = RingRom::sell_stack(shop.kinds);
    if (!stack) return stack;
    RingList& list = lists.of(rom.stack(*stack).kinds[0]);
    list.clear();
    if (*stack == RingStackId::SellGear)
        build_sell_gear(list, rom, inventory);
    else
        build_sell_items(list, rom, inventory);
    keep_selected(list);
    return stack;
}

ShopEntry shop_entry(const RingRom& rom, const ShopList& shop, RingKind ring, const RingList& list) {
    const std::uint16_t id = list.current();
    if (ring != RingKind::SellItems && ring != RingKind::SellGear)
        return {ring, id, shop.prices[static_cast<std::size_t>(list.selected)]};
    return {ring, id, sell_price(rom, shop, ring, rom.entry(id).parameter)};
}

int formula_uses(const RingRom& rom, const RingInventory& inventory, std::uint16_t parameter) {
    const FormulaCost cost = rom.formula_cost(parameter);
    std::array<std::uint16_t, 2> uses{};
    for (std::size_t i = 0; i < uses.size(); ++i) {
        const std::size_t at = cost.ingredient[i];
        const int have = at < inventory.ingredients.size() ? inventory.ingredients[at] : 0;
        // Division durch 0 gibt auf der SNES $FFFF
        uses[i] = wrap16(cost.amount[i] != 0 ? have / cost.amount[i] : 0xFFFF);
    }
    return cmp_negative(uses[1], uses[0]) ? uses[1] : uses[0];
}

GearSlot gear_slot(std::uint16_t parameter) {
    if (parameter >= kDogGear.first) return kDogGear.slot;
    for (const GearRange& range : kBoyGear)
        if (parameter >= range.first) return range.slot;
    return GearSlot::Armor;
}

RingMark ring_mark(const RingRom& rom, const RingInventory& inventory, std::uint16_t flags, std::uint16_t parameter) {
    if (flags & kRingMarksWeapon) return inventory.equipped_weapon == parameter ? RingMark::Equipped : RingMark::None;
    if (!(flags & kRingMarksGear)) return RingMark::None;
    const std::uint16_t record = rom.gear_record(parameter);
    for (const GearSlot slot : {GearSlot::Armor, GearSlot::Gloves, GearSlot::Helmet})
        if (inventory.worn[static_cast<std::size_t>(slot)] == record) return RingMark::Equipped;
    return inventory.worn[static_cast<std::size_t>(GearSlot::Collar)] == record ? RingMark::Collar : RingMark::None;
}

void toggle_gear(RingInventory& inventory, const RingRom& rom, std::uint16_t parameter) {
    std::uint16_t& worn = inventory.worn[static_cast<std::size_t>(gear_slot(parameter))];
    const std::uint16_t record = rom.gear_record(parameter);
    worn = worn == record ? std::uint16_t{0} : record;
}

}  // namespace evermore::menu
