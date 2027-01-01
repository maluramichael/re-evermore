#pragma once
// Data view of the ring menu on the checked Europe ROM: ring kinds and stacks, entry records, sine table and the
// tables with which ring lists and title line are made from the inventory. Formats after
// secret-of-evermore-re docs/ring-menu.md (rings and entries). The constructor is the extraction boundary and
// throws if the banks are missing or a ring stack does not fit the tables; after that the view reads without
// exceptions.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include "core/span.h"

#include "core/bytes.h"
#include "core/item_tables.h"

namespace evermore::menu {

// Ring kind as in the stack (index of the tables is kind / 2). $06 is in the stack of the boy but is never filled;
// $14 and $16 are not examined. The rings of a shop: docs/slice/laden.md.
enum class RingKind : std::uint8_t {
    Status = 0x00,
    Alchemy = 0x02,
    Weapons = 0x04,
    Unused = 0x06,
    Items = 0x08,
    DogStatus = 0x0A,
    BuyItems = 0x0C,
    BuyGear = 0x0E,
    SellItems = 0x10,
    SellGear = 0x12,
    Armor = 0x18,
    Helmets = 0x1A,
    Gloves = 0x1C,
    Collars = 0x1E,
    BuyIngredients = 0x20,
    Ammo = 0x22,
};

// Number of ring kinds in the tables $8E9920 to $8E9968 (index kind / 2, kinds $00 to $22).
inline constexpr std::size_t kRingKinds = 18;

enum class RingStackId : std::uint8_t {
    Boy,
    Dog,
    Equipment,
    Ammo,
    BuyItems,
    BuyGear,
    BuyIngredients,
    SellItems,
    SellGear,
};
inline constexpr std::size_t kRingStacks = 9;

// Ring kinds between which up and down switch.
struct RingStack {
    std::array<RingKind, 5> kinds{};
    int count = 0;
};

// Flags of a ring ($05AB)
inline constexpr std::uint16_t kRingKeepsOwner = 0x01;   // X does not switch to the other figure
inline constexpr std::uint16_t kRingTwoStep = 0x02;      // confirm with two B
inline constexpr std::uint16_t kRingMarksGear = 0x08;    // mark of the equipped gear
inline constexpr std::uint16_t kRingMarksWeapon = 0x40;  // mark of the equipped weapon

// Parameter of the weapon bazooka (entry $40, value of $0ABA)
using evermore::kBazooka;

// Entry record ($8E:xxxx)
struct RingEntry {
    std::uint16_t name = 0;       // +0, bank $C5
    std::uint16_t animation = 0;  // +2, animation of the icon
    std::uint16_t palette = 0;    // +4, bank $90
    std::uint16_t parameter = 0;  // +6, meaning per ring kind
};

// Word in work memory ($7E) and the mask in it.
struct RamFlag {
    std::uint16_t address = 0;
    std::uint16_t mask = 0;
};

// Ingredients of a formula ($C50685): two places of the ingredient list ($22FF) and the amount per use.
struct FormulaCost {
    std::array<std::uint8_t, 2> ingredient{};
    std::array<std::uint8_t, 2> amount{};
};

class RingRom {
public:
    static constexpr int kPouchFlags = 20;

    explicit RingRom(Bytes rom);

    const RingStack& stack(RingStackId id) const { return stacks_[static_cast<std::size_t>(id)]; }
    // Ring of a shop by the kind bits of its list ($0E6E). None for a mix of kinds, nor for selling ingredients.
    static std::optional<RingStackId> buy_stack(std::uint16_t shop_kinds);
    static std::optional<RingStackId> sell_stack(std::uint16_t shop_kinds);
    std::uint16_t flags(RingKind kind) const;  // $8E9968
    RingEntry entry(std::uint16_t id) const;   // $8E8000
    std::string_view name(const RingEntry& entry) const;
    // Word table $8088A3, amplitude $100
    evermore::span<const std::int16_t, 256> sine() const { return sine_; }

    // Weapons: x is the parameter 2 to $1A, for the records also $1A + loaded ammunition
    RamFlag weapon_owned(std::uint16_t x) const;           // $C5000A, $C50026
    std::uint16_t weapon_record(std::uint16_t x) const;    // $C43EB4
    std::uint16_t weapon_entry(std::uint16_t x) const;     // $C4001E via the record
    std::uint16_t ammo_record(std::uint16_t param) const;  // $C43ECE
    std::uint16_t gear_record(std::uint16_t param) const;  // $C43ED4
    std::uint16_t gear_entry(std::uint16_t param) const;   // $C50124
    std::uint16_t attack(std::uint16_t record) const;      // $C4:0000 + record
    std::uint16_t defense(std::uint16_t record) const;     // $C4:0002 + record

    std::uint16_t formula_entry(std::uint8_t value) const;    // $C50215, value as byte offset
    RamFlag formula_known(std::uint16_t formula) const;       // $C502A1, $C502E7, formula as byte offset
    FormulaCost formula_cost(std::uint16_t parameter) const;  // $C50685
    std::uint16_t item_entry(int n) const;                    // $C50114
    std::uint16_t ingredient_entry(int n) const;              // $C50176
    std::uint16_t item_price(std::uint16_t param) const;      // $C501A2, what a shop pays for an item it does not sell
    std::uint16_t gear_price(std::uint16_t param) const;      // $C501B0, the same for gear
    RamFlag pouch_flag(int i) const;                          // $8CBF91, $8CBFB9

private:
    std::uint16_t word(std::uint32_t snes) const { return peek_u16(rom_, hirom_to_file(snes)); }
    RingStack read_stack(std::uint32_t snes) const;  // throws on a count or ring kind outside the tables

    Bytes rom_;
    std::array<RingStack, kRingStacks> stacks_{};
    std::array<std::int16_t, 256> sine_{};
};

}  // namespace evermore::menu
