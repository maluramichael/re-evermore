#pragma once
// Datensicht des Ringmenüs auf die geprüfte Europa-ROM: Ringarten und Stapel, Eintragssätze, Sinustabelle und die
// Tabellen, mit denen die Ringlisten und die Titelzeile aus dem Inventar entstehen. Formate nach
// secret-of-evermore-re docs/ring-menu.md ("Ringe und Einträge"). Der Konstruktor ist die Extraktionsgrenze und
// wirft, wenn die Bänke fehlen oder ein Ringstapel nicht zu den Tabellen passt; danach liest die Sicht ohne
// Ausnahmen.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include "core/span.h"

#include "core/bytes.h"
#include "core/item_tables.h"

namespace evermore::menu {

// Ringart wie im Stapel (Index der Tabellen ist Art / 2). $06 steht im Stapel des Jungen, wird aber nie gefüllt;
// $14 und $16 sind nicht untersucht. Die Ringe eines Ladens: docs/slice/laden.md.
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

// Zahl der Ringarten in den Tabellen $8E9920 bis $8E9968 (Index Art / 2, Arten $00 bis $22).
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

// Ringarten, zwischen denen oben und unten wechseln.
struct RingStack {
    std::array<RingKind, 5> kinds{};
    int count = 0;
};

// Flags eines Rings ($05AB)
inline constexpr std::uint16_t kRingKeepsOwner = 0x01;   // X wechselt nicht zur anderen Figur
inline constexpr std::uint16_t kRingTwoStep = 0x02;      // bestätigen mit zwei B
inline constexpr std::uint16_t kRingMarksGear = 0x08;    // Markierung der angelegten Ausrüstung
inline constexpr std::uint16_t kRingMarksWeapon = 0x40;  // Markierung der angelegten Waffe

// Parameter der Waffe Bazooka (Eintrag $40, Wert von $0ABA)
using evermore::kBazooka;

// Eintragssatz ($8E:xxxx)
struct RingEntry {
    std::uint16_t name = 0;       // +0, Bank $C5
    std::uint16_t animation = 0;  // +2, Animation des Symbols
    std::uint16_t palette = 0;    // +4, Bank $90
    std::uint16_t parameter = 0;  // +6, Bedeutung je Ringart
};

// Wort im Arbeitsspeicher ($7E) und die Maske darin.
struct RamFlag {
    std::uint16_t address = 0;
    std::uint16_t mask = 0;
};

// Zutaten einer Formel ($C50685): zwei Plätze der Zutatenliste ($22FF) und die Menge je Anwendung.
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
    // Worttabelle $8088A3, Amplitude $100
    evermore::span<const std::int16_t, 256> sine() const { return sine_; }

    // Waffen: x ist der Parameter 2 bis $1A, bei den Sätzen auch $1A + geladene Munition
    RamFlag weapon_owned(std::uint16_t x) const;           // $C5000A, $C50026
    std::uint16_t weapon_record(std::uint16_t x) const;    // $C43EB4
    std::uint16_t weapon_entry(std::uint16_t x) const;     // $C4001E über den Satz
    std::uint16_t ammo_record(std::uint16_t param) const;  // $C43ECE
    std::uint16_t gear_record(std::uint16_t param) const;  // $C43ED4
    std::uint16_t gear_entry(std::uint16_t param) const;   // $C50124
    std::uint16_t attack(std::uint16_t record) const;      // $C4:0000 + Satz
    std::uint16_t defense(std::uint16_t record) const;     // $C4:0002 + Satz

    std::uint16_t formula_entry(std::uint8_t value) const;    // $C50215, value als Byteversatz
    FormulaCost formula_cost(std::uint16_t parameter) const;  // $C50685
    std::uint16_t item_entry(int n) const;                    // $C50114
    std::uint16_t ingredient_entry(int n) const;              // $C50176
    std::uint16_t item_price(std::uint16_t param) const;      // $C501A2, what a shop pays for an item it does not sell
    std::uint16_t gear_price(std::uint16_t param) const;      // $C501B0, the same for gear
    RamFlag pouch_flag(int i) const;                          // $8CBF91, $8CBFB9

private:
    std::uint16_t word(std::uint32_t snes) const { return peek_u16(rom_, hirom_to_file(snes)); }
    RingStack read_stack(std::uint32_t snes) const;  // wirft bei Anzahl oder Ringart außerhalb der Tabellen

    Bytes rom_;
    std::array<RingStack, kRingStacks> stacks_{};
    std::array<std::int16_t, 256> sine_{};
};

}  // namespace evermore::menu
