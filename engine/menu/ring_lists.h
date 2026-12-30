#pragma once
// Inventar, wie das Ringmenü es liest, und die Ringlisten daraus (secret-of-evermore-re docs/ring-menu.md,
// "Listenaufbau"). Reine Funktionen: sie kennen keine Eingabe und kein Bild.
#include <array>
#include <cstdint>
#include <optional>

#include "menu/ring_rom.h"

namespace evermore::menu {

inline constexpr std::size_t kEquippedWeapon = 0x0ABA;  // geführte Waffe des Jungen

// Die Ringplätze der Alchemie im WRAM: je Platz eine Formel, Bit 7 = leer.
constexpr std::size_t kFormulaSlots = 0x0AD2, kFormulaSlotCount = 9;

// Inventory in WRAM: the alchemy formulas known (five bytes of flags), then one count per ingredient, item, piece of
// gear and kind of ammunition, each block ending where the next begins ($2348 after the ammunition).
constexpr std::size_t kAlchemyFlags = 0x2258, kIngredients = 0x22FF, kItemCounts = 0x2315, kGearCounts = 0x231D,
                      kAmmoCounts = 0x2345;

enum class RingOwner : std::uint8_t { Boy, Dog };

// Angelegte Ausrüstung: je Platz ein Satz in Bank $C4 (0 = nichts), mit seiner Adresse im Arbeitsspeicher.
enum class GearSlot : std::uint8_t { Armor, Helmet, Gloves, Collar };
inline constexpr std::array<std::uint16_t, 4> kGearAddress = {0x0AC0, 0x0AC2, 0x0AC4, 0x0ABE};

struct RingInventory {
    std::uint16_t weapons = 0;                   // Bit n: Waffe mit Parameter 2 * (n + 1) im Besitz
    std::uint16_t equipped_weapon = 0;           // $0ABA, Parameter (0 = bloße Hände)
    std::array<std::uint8_t, 9> formulas{};      // $0AD2-$0ADA, Bit 7 = leer
    std::array<std::uint8_t, 22> ingredients{};  // $22FF-$2314
    std::array<std::uint8_t, 8> items{};         // $2315-$231C, Anzahl je Verbrauchsgut
    std::array<std::uint8_t, 40> gear{};         // $231D-$2344: Rüstung, Helme, Handschuhe, Halsbänder
    std::array<std::uint8_t, 3> ammo{};          // $2345-$2347
    std::uint8_t loaded_ammo = 0;                // $2349, Parameter 0, 2 oder 4
    std::array<std::uint16_t, 4> worn{};         // Index GearSlot
    bool alchemy_page = false;                   // $2258-$225C nicht leer: Eintrag Alchemy im Statusring
    bool pouch = false;                          // $8CC7BB oder $8CC7DE nicht 0 (Bedeutung offen)
};

// Liest das Inventar aus dem Arbeitsspeicher ($7E). Zu kurzer Speicher: leeres Inventar.
RingInventory read_ring_inventory(const RingRom& rom, Bytes wram);

struct RingList {
    static constexpr int kMax = 16;
    std::array<std::uint16_t, kMax> ids{};
    int count = 0;
    int selected = 0;  // bleibt über das Schließen hinaus erhalten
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

// Beim Öffnen: Waffen ($8E99D2), Gegenstände ($8E9B6F), Alchemie ($8E9B3A), beide Statusringe ($8E9A86).
void build_ring_lists(RingLists& lists, const RingRom& rom, const RingInventory& inventory);
// Beim Unterring: Munition ($8E9A2F).
void build_ammo_ring(RingLists& lists, const RingInventory& inventory);
// Beim Unterring: Ausrüstung der Figur ($8E9DAE).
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

// $91CD0B: wie oft die Zutaten für die Formel reichen.
int formula_uses(const RingRom& rom, const RingInventory& inventory, std::uint16_t parameter);

// Platz, den ein Ausrüstungsstück mit diesem Parameter belegt ($8E9254).
GearSlot gear_slot(std::uint16_t parameter);
// Markierung eines Eintrags ($8EB44D-$8EB4C9): die angelegte Waffe oder das angelegte Stück; das Halsband hat eigene
// Varianten. flags sind die des Rings.
enum class RingMark : std::uint8_t { None, Equipped, Collar };
RingMark ring_mark(const RingRom& rom, const RingInventory& inventory, std::uint16_t flags, std::uint16_t parameter);

// $8E922B: legt das Stück an, oder ab, wenn es schon angelegt ist. Die Werte der Figur rechnet der Aufrufer neu.
void toggle_gear(RingInventory& inventory, const RingRom& rom, std::uint16_t parameter);

}  // namespace evermore::menu
