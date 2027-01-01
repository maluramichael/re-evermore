#pragma once
// Inventory as the ring menu reads it, and the ring lists made from it (secret-of-evermore-re docs/ring-menu.md,
// list building). Pure functions: they know no input and no picture.
#include <array>
#include <cstdint>
#include <optional>

#include "menu/ring_rom.h"

namespace evermore::menu {

inline constexpr std::size_t kEquippedWeapon = 0x0ABA;  // weapon wielded by the boy

// The ring places of the alchemy in WRAM: one formula per place, bit 7 = empty.
constexpr std::size_t kFormulaSlots = 0x0AD2, kFormulaSlotCount = 9;

// Inventory in WRAM: the alchemy formulas known (five bytes of flags), then one count per ingredient, item, piece of
// gear and kind of ammunition, each block ending where the next begins ($2348 after the ammunition).
constexpr std::size_t kAlchemyFlags = 0x2258, kIngredients = 0x22FF, kItemCounts = 0x2315, kGearCounts = 0x231D,
                      kAmmoCounts = 0x2345;
constexpr std::size_t kPouchWords = 0x2517;  // 13 words, $8CC7DE

enum class RingOwner : std::uint8_t { Boy, Dog };

// Equipped gear: per place a record in bank $C4 (0 = nothing), with its address in work memory.
enum class GearSlot : std::uint8_t { Armor, Helmet, Gloves, Collar };
inline constexpr std::array<std::uint16_t, 4> kGearAddress = {0x0AC0, 0x0AC2, 0x0AC4, 0x0ABE};

struct RingInventory {
    std::uint16_t weapons = 0;                   // bit n: weapon with parameter 2 * (n + 1) owned
    std::uint16_t equipped_weapon = 0;           // $0ABA, parameter (0 = bare hands)
    std::array<std::uint8_t, 9> formulas{};      // $0AD2-$0ADA, bit 7 = empty
    std::array<std::uint8_t, 22> ingredients{};  // $22FF-$2314
    std::array<std::uint8_t, 8> items{};         // $2315-$231C, count per consumable
    std::array<std::uint8_t, 40> gear{};         // $231D-$2344: armour, helmets, gloves, collars
    std::array<std::uint8_t, 3> ammo{};          // $2345-$2347
    std::uint8_t loaded_ammo = 0;                // $2349, parameter 0, 2 or 4
    std::array<std::uint16_t, 4> worn{};         // index GearSlot
    bool alchemy_page = false;                   // $2258-$225C not empty: entry Alchemy in the status ring
    bool pouch = false;                          // $8CC7BB or $8CC7DE not 0 (meaning open)
};

// Reads the inventory from work memory ($7E). Memory too short: empty inventory.
RingInventory read_ring_inventory(const RingRom& rom, Bytes wram);

struct RingList {
    static constexpr int kMax = 16;
    std::array<std::uint16_t, kMax> ids{};
    int count = 0;
    int selected = 0;  // kept beyond closing
    void clear() { count = 0; }
    void add(std::uint16_t id) {
        if (count < kMax) ids[static_cast<std::size_t>(count++)] = id;
    }
    std::uint16_t current() const { return ids[static_cast<std::size_t>(selected)]; }
};

constexpr bool is_shop_ring(RingKind kind) {
    return kind == RingKind::BuyItems || kind == RingKind::BuyGear || kind == RingKind::BuyIngredients ||
           kind == RingKind::SellItems || kind == RingKind::SellGear;
}

class RingLists {
public:
    RingList& of(RingKind kind) { return lists_[index(kind)]; }
    const RingList& of(RingKind kind) const { return lists_[index(kind)]; }

private:
    // The five rings of a shop share one list, and with it the selected place ($0BA3, table $8E9920).
    static std::size_t index(RingKind kind) {
        return static_cast<std::uint8_t>(is_shop_ring(kind) ? RingKind::BuyItems : kind) / 2u;
    }
    std::array<RingList, kRingKinds> lists_{};
};

// On opening: weapons ($8E99D2), items ($8E9B6F), alchemy ($8E9B3A), both status rings ($8E9A86).
void build_ring_lists(RingLists& lists, const RingRom& rom, const RingInventory& inventory);
// On the sub-ring: ammunition ($8E9A2F).
void build_ammo_ring(RingLists& lists, const RingInventory& inventory);
// On the sub-ring: equipment of the figure ($8E9DAE).
void build_equipment_rings(RingLists& lists, const RingRom& rom, const RingInventory& inventory, RingOwner owner);

// What a script put on sale ($88, $89): item bytes and prices in the same order, and the kind bits.
struct ShopList {
    std::array<std::uint8_t, RingList::kMax> items{};
    std::array<std::uint16_t, RingList::kMax> prices{};
    int count = 0;
    std::uint16_t kinds = 0;
};
// Memory that is too short gives an empty list. A list ends at 16 entries, as many as a ring holds: in the original the
// ring entry of a 17th would overwrite the first price ($0BA7 + 32 = $0BC7).
ShopList read_shop_list(Bytes wram);

// Fills the ring in which the player buys ($8E9BF4, $8E9BC1, $8E9C28) or sells ($8E9C68, $8E9CA1) and says which stack
// opens. None: the shop has no such ring. An empty sell list means that the player has nothing to sell.
std::optional<RingStackId> build_buy_ring(RingLists& lists, const RingRom& rom, const ShopList& shop);
std::optional<RingStackId> build_sell_ring(RingLists& lists, const RingRom& rom, const ShopList& shop,
                                           const RingInventory& inventory);
// The selected entry of a shop ring and its price: what buying takes (for ingredients five of them), what selling one
// gives.
struct ShopEntry {
    RingKind ring = RingKind::BuyItems;
    std::uint16_t id = 0;
    std::uint16_t price = 0;
};
ShopEntry shop_entry(const RingRom& rom, const ShopList& shop, RingKind ring, const RingList& list);

// $91CD0B: how often the ingredients suffice for the formula.
int formula_uses(const RingRom& rom, const RingInventory& inventory, std::uint16_t parameter);

// Place that a piece of gear with this parameter takes ($8E9254).
GearSlot gear_slot(std::uint16_t parameter);
// Mark of an entry ($8EB44D-$8EB4C9): the equipped weapon or the equipped piece; the collar has its own
// variants. flags are those of the ring.
enum class RingMark : std::uint8_t { None, Equipped, Collar };
RingMark ring_mark(const RingRom& rom, const RingInventory& inventory, std::uint16_t flags, std::uint16_t parameter);

// $8E922B: puts the piece on, or takes it off if it is already on. The caller recalculates the values of the figure.
void toggle_gear(RingInventory& inventory, const RingRom& rom, std::uint16_t parameter);

}  // namespace evermore::menu
