#include "menu/ring_rom.h"
#include "text/language.h"

#include <cstdio>
#include <stdexcept>

namespace evermore::menu {
namespace {

constexpr std::uint32_t kSineTable = 0x8088A3;
constexpr std::uint32_t kEntryTable = 0x8E8000;  // word per ID: pointer to the entry record in bank $8E
constexpr std::uint32_t kEntryBank = 0x8E0000;
constexpr std::uint32_t kFlagTable = 0x8E9968;  // index ring kind / 2
constexpr std::uint32_t kStackBoy = 0x8E998C;   // count, then ring kinds
constexpr std::uint32_t kStackDog = 0x8E9998;
constexpr std::uint32_t kStackEquipment = 0x8E99B4;
constexpr std::uint32_t kStackAmmo = 0x8E99C6;
constexpr std::uint32_t kBuyStacks = 0x8CE77C;   // word at the kind bits of the shop list: stack in bank $8E
constexpr std::uint32_t kSellStacks = 0x8CF438;  // the same, without an entry for ingredients
constexpr std::uint16_t kShopItemsBit = 2, kShopGearBit = 4, kShopIngredientsBit = 8;
constexpr std::uint32_t kPouchAddress = 0x8CBF91;
constexpr std::uint32_t kPouchMask = 0x8CBFB9;
constexpr std::uint32_t kWeaponEntryField = 0xC4001E;
constexpr std::uint32_t kGearRecords = 0xC43ED4;
constexpr std::uint32_t kNameBank = 0xC50000;
constexpr std::uint32_t kItemEntries = 0xC50114;
constexpr std::uint32_t kGearEntries = 0xC50124;
constexpr std::uint32_t kIngredientEntries = 0xC50176;
constexpr std::uint32_t kItemPrices = 0xC501A2;
constexpr std::uint32_t kGearPrices = 0xC501B0;
constexpr std::uint32_t kFormulaEntries = 0xC50215;
constexpr std::uint32_t kFormulaCosts = 0xC50685;

// Every access lies in one of the banks $80, $8C, $8E, $C4, $C5 plus at most one bank behind it.
constexpr std::size_t kRingRomSize = 0x100000;

[[noreturn]] void bad_stack(const char* what, unsigned value, std::uint32_t snes) {
    char text[96];
    std::snprintf(text, sizeof text, "ROM: Ringstapel mit %s %u bei $%06X", what, value, static_cast<unsigned>(snes));
    throw std::runtime_error(text);
}

}  // namespace

RingStack RingRom::read_stack(std::uint32_t snes) const {
    RingStack stack;
    const std::uint16_t count = word(snes);
    if (count == 0 || count > stack.kinds.size()) bad_stack("Anzahl", count, snes);
    stack.count = count;
    for (std::size_t k = 0; k < count; ++k) {
        const std::uint32_t at = snes + 2u + 2u * static_cast<std::uint32_t>(k);
        const std::uint16_t kind = word(at);
        if ((kind & 1) != 0 || kind / 2u >= kRingKinds) bad_stack("Ringart", kind, at);
        stack.kinds[k] = static_cast<RingKind>(kind);
    }
    return stack;
}

RingRom::RingRom(Bytes rom) : rom_(rom) {
    require_bytes(rom_, 0, kRingRomSize);
    const auto shop_stack = [this](std::uint32_t table, std::uint16_t bit) { return kEntryBank + word(table + bit); };
    const std::array<std::uint32_t, kRingStacks> stacks = {kStackBoy,
                                                           kStackDog,
                                                           kStackEquipment,
                                                           kStackAmmo,
                                                           shop_stack(kBuyStacks, kShopItemsBit),
                                                           shop_stack(kBuyStacks, kShopGearBit),
                                                           shop_stack(kBuyStacks, kShopIngredientsBit),
                                                           shop_stack(kSellStacks, kShopItemsBit),
                                                           shop_stack(kSellStacks, kShopGearBit)};
    for (std::size_t i = 0; i < stacks.size(); ++i) stacks_[i] = read_stack(stacks[i]);
    for (std::size_t i = 0; i < sine_.size(); ++i)
        sine_[i] = static_cast<std::int16_t>(word(kSineTable + static_cast<std::uint32_t>(2 * i)));
}

std::optional<RingStackId> RingRom::buy_stack(std::uint16_t shop_kinds) {
    if (shop_kinds == kShopItemsBit) return RingStackId::BuyItems;
    if (shop_kinds == kShopGearBit) return RingStackId::BuyGear;
    if (shop_kinds == kShopIngredientsBit) return RingStackId::BuyIngredients;
    return std::nullopt;
}

std::optional<RingStackId> RingRom::sell_stack(std::uint16_t shop_kinds) {
    if (shop_kinds == kShopItemsBit) return RingStackId::SellItems;
    if (shop_kinds == kShopGearBit) return RingStackId::SellGear;
    return std::nullopt;
}

std::uint16_t RingRom::flags(RingKind kind) const {
    return word(kFlagTable + static_cast<std::uint8_t>(kind));
}

RingEntry RingRom::entry(std::uint16_t id) const {
    const std::uint32_t at = kEntryBank + word(kEntryTable + id);
    return {word(at), word(at + 2), word(at + 4), word(at + 6)};
}

std::string_view RingRom::name(const RingEntry& entry) const {
    if (const std::string_view other = translated(kNameBank + entry.name); !other.empty()) return other;
    const std::size_t at = hirom_to_file(kNameBank + entry.name);
    std::size_t end = at;
    while (end < rom_.size() && rom_[end] != 0) ++end;
    return {reinterpret_cast<const char*>(rom_.data() + at), end - at};
}

RamFlag RingRom::weapon_owned(std::uint16_t x) const {
    return {word(kWeaponOwnedAddress + x), word(kWeaponOwnedMask + x)};
}

RamFlag RingRom::formula_known(std::uint16_t formula) const {
    return {word(0xC502A1 + formula), word(0xC502E7 + formula)};
}

std::uint16_t RingRom::weapon_record(std::uint16_t x) const {
    return word(kWeaponRecords + x);
}

std::uint16_t RingRom::weapon_entry(std::uint16_t x) const {
    return word(kWeaponEntryField + weapon_record(x));
}

std::uint16_t RingRom::ammo_record(std::uint16_t param) const {
    return word(kAmmoRecords + param);
}

std::uint16_t RingRom::gear_record(std::uint16_t param) const {
    return word(kGearRecords + param);
}

std::uint16_t RingRom::gear_entry(std::uint16_t param) const {
    return word(kGearEntries + param);
}

std::uint16_t RingRom::attack(std::uint16_t record) const {
    return word(kItemData + record);
}

std::uint16_t RingRom::defense(std::uint16_t record) const {
    return word(kItemData + 2 + record);
}

std::uint16_t RingRom::formula_entry(std::uint8_t value) const {
    return word(kFormulaEntries + value);
}

FormulaCost RingRom::formula_cost(std::uint16_t parameter) const {
    const std::uint32_t at = kFormulaCosts + 2u * parameter;
    const std::uint16_t ingredients = word(at), amounts = word(at + 2);
    return {{static_cast<std::uint8_t>(ingredients), static_cast<std::uint8_t>(ingredients >> 8)},
            {static_cast<std::uint8_t>(amounts), static_cast<std::uint8_t>(amounts >> 8)}};
}

std::uint16_t RingRom::item_entry(int n) const {
    return word(kItemEntries + 2u * static_cast<std::uint32_t>(n));
}

std::uint16_t RingRom::ingredient_entry(int n) const {
    return word(kIngredientEntries + 2u * static_cast<std::uint32_t>(n));
}

std::uint16_t RingRom::item_price(std::uint16_t param) const {
    return word(kItemPrices + 2u * param);
}

std::uint16_t RingRom::gear_price(std::uint16_t param) const {
    return word(kGearPrices + param);
}

RamFlag RingRom::pouch_flag(int i) const {
    const std::uint32_t at = 2u * static_cast<std::uint32_t>(i);
    return {word(kPouchAddress + at), word(kPouchMask + at)};
}

}  // namespace evermore::menu
