// Ringmenü (engine/menu): ohne Spieldaten Geometrie und Zustandsmaschine gegen ein selbst gebautes ROM-Abbild (nur
// die Tabellen, die die Abläufe brauchen), mit ROM die Ringlisten und Titelzeilen aus dem WRAM von Prüfpunkt 78 und
// den Pokes der Läufe run2 und run3. Die Läufe selbst: test_ring_oracle.cpp.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "core/shop_list.h"
#include "menu/ring.h"
#include "menu/ring_rom.h"
#include "scene/page.h"
#include "support.h"
#include "text/font.h"

using namespace evermore;
using namespace evermore::menu;
using evermore::test::check;
using evermore::test::skip;

namespace {

std::array<std::int16_t, 256> rounded_sine() {
    std::array<std::int16_t, 256> out{};
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<std::int16_t>(
            std::lround(256 * std::sin(2 * 3.14159265358979323846 * static_cast<double>(i) / 256)));
    return out;
}

// --- Eigenes ROM-Abbild ------------------------------------------------------------------------------------------

constexpr std::uint16_t kRecords = 0x8600;  // freie Stelle in Bank $8E für die Eintragssätze

void put(std::vector<std::uint8_t>& rom, std::uint32_t snes, int value) {
    write_u16(rom, hirom_to_file(snes), wrap16(value));
}

void put_entry(std::vector<std::uint8_t>& rom, int id, int parameter) {
    const int record = kRecords + 4 * id;  // IDs sind gerade, ein Satz hat 8 Byte
    put(rom, 0x8E8000 + id, record);
    put(rom, 0x8E0000 + record + 6, parameter);
}

// Stapel, Flags und Eintragssätze wie im Spiel; alle übrigen Tabellen leer.
std::vector<std::uint8_t> made_rom() {
    std::vector<std::uint8_t> rom(0x100000);
    const std::vector<std::vector<int>> stacks = {{0, 2, 4, 6, 8}, {0x0A}, {0x18, 0x1A, 0x1C, 0x1E}, {0x22}};
    const std::array<std::uint32_t, 4> at = {0x8E998C, 0x8E9998, 0x8E99B4, 0x8E99C6};
    for (std::size_t s = 0; s < stacks.size(); ++s) {
        put(rom, at[s], static_cast<int>(stacks[s].size()));
        for (std::size_t k = 0; k < stacks[s].size(); ++k)
            put(rom, at[s] + 2 + 2 * static_cast<std::uint32_t>(k), stacks[s][k]);
    }
    // The five rings of a shop, one stack each, found by the kind bits of the shop list.
    const std::pair<std::uint32_t, int> shops[] = {
        {0x8CE77E, 0x0C}, {0x8CE780, 0x0E}, {0x8CE784, 0x20}, {0x8CF43A, 0x10}, {0x8CF43C, 0x12}};
    for (const auto& [table, kind] : shops) {
        const int stack = 0x9A00 + 4 * kind;
        put(rom, table, stack);
        put(rom, 0x8E0000 + static_cast<std::uint32_t>(stack), 1);
        put(rom, 0x8E0002 + static_cast<std::uint32_t>(stack), kind);
    }
    put(rom, 0x8E9968 + 0x04, 0x42);  // Waffen
    put(rom, 0x8E9968 + 0x22, 0x02);  // Munition
    for (int ring = 0x18; ring <= 0x1E; ring += 2) put(rom, 0x8E9968 + ring, 0x0A);
    const std::pair<int, int> status[] = {{0x16, 0},    {0x18, 2},    {0x1A, 6},    {0x1C, 8}, {0x1E, 0x0A},
                                          {0x20, 0x0C}, {0x22, 0x0E}, {0x24, 0x10}, {0x26, 4}};
    for (const auto& [id, parameter] : status) put_entry(rom, id, parameter);
    put_entry(rom, 0x40, kBazooka);
    put_entry(rom, 0x42, 0);
    // Waffe $0C (Bronze Axe im Spiel): im Besitz-Bit 5 von $22DA, Eintrag $32
    put_entry(rom, 0x32, 0x0C);
    put(rom, 0xC5000A + 0x0C, 0x22DA);
    put(rom, 0xC50026 + 0x0C, 0x40);
    put(rom, 0xC43EB4 + 0x0C, 0x1000);
    put(rom, 0xC4001E + 0x1000, 0x32);
    return rom;
}

struct Made {
    std::vector<std::uint8_t> bytes = made_rom();
    RingRom rom{bytes};
    Ring ring{rom};
    RingInventory inventory;
    RingActors actors{{{500, 260}, true}, {{300, 200}, true}};

    Made() { inventory.formulas.fill(0x80); }  // keine Formel

    RingStep open(RingOwner owner = RingOwner::Boy) { return ring.open(owner, actors, inventory); }
    RingStep step(const RingKeys& keys = {}) { return ring.step(keys, inventory); }
    // Leere Bilder bis zur Titelzeile; Zahl der Schritte.
    int to_input() {
        for (int n = 1; n <= 60; ++n)
            if (step().title) return n;
        return -1;
    }
};

// Die genannten Tasten gedrückt, alle anderen nicht (statt Designated Initializers, C++20).
RingKeys keys(std::initializer_list<bool RingKeys::*> held) {
    RingKeys k;
    for (const auto key : held) k.*key = true;
    return k;
}

RingKeys left() {
    return keys({&RingKeys::left});
}
RingKeys confirm() {
    return keys({&RingKeys::confirm});
}
RingKeys back() {
    return keys({&RingKeys::back});
}

void check_open_turn_close() {
    Made m;
    const RingStep first = m.open();
    check(first.sound == 1 && first.drawn && !first.cursor && m.ring.radius() == 252, "Öffnen: Klang 1, Radius 252");
    check(m.ring.center() == RingPoint{500, 247}, "Mitte 13 Punkte über der Figur");
    check(m.ring.list().count == 6, "Statusring mit sechs Einträgen");
    check(m.to_input() == 24 && m.ring.radius() == 42 && m.ring.angle() == 0,
          "Titelzeile 24 Bilder nach dem ersten, Radius 42");

    RingStep out = m.step(keys({&RingKeys::right}));
    check(out.drawn && out.cursor && m.ring.list().selected == 5 && m.ring.angle() == 0, "rechts: Eintrag 5");
    int frames = 1;
    for (; frames < 20 && out.sound == 0; ++frames) out = m.step();
    check(out.sound == 3 && frames == 12 && m.ring.angle() == 0xD5, "angekommen nach 11 Bildern, Winkel $D5");

    m.to_input();
    out = m.step(back());
    check(out.sound == 2 && out.consumed.back && !out.consumed.confirm && m.ring.radius() == 52, "Y: hinaus");
    for (frames = 1; frames < 30 && out.outcome == RingOutcome::None; ++frames) out = m.step();
    check(out.outcome == RingOutcome::Closed && !out.drawn && frames == 22 && !m.ring.active(), "nach 21 Bildern zu");
    m.open();
    check(m.ring.list().selected == 5, "die gewählte Stelle bleibt über das Schließen");
}

void check_commands() {
    Made m;
    m.open();
    m.to_input();
    RingStep out = m.step(confirm());
    check(out.outcome == RingOutcome::Page && out.command == RingCommand::BoyStatus && !m.ring.active(),
          "B auf Player Status: Seite, Ring verlassen");
    m.open();
    m.to_input();
    m.step(left());
    m.to_input();
    out = m.step(confirm());
    check(out.outcome == RingOutcome::Page && out.command == RingCommand::Action, "Action: nur gemeldet");

    m.open();
    m.to_input();
    for (int i = 0; i < 3; ++i) {  // Action -> Targeting
        m.step(left());
        m.to_input();
    }
    out = m.step(confirm());
    check(out.outcome == RingOutcome::Targeting && m.ring.suspended() && !m.step().drawn, "Zielwahl hält den Ring an");
    out = m.ring.resume();
    check(out.drawn && out.icons_loaded && m.ring.radius() == 21, "zurück: Neu-laden-Bewegung");
    m.to_input();
    m.step(confirm());
    check(m.ring.close_now().outcome == RingOutcome::Closed && !m.ring.active(), "Ziel gewählt: sofort zu");
}

void check_two_step_and_sub_ring() {
    Made m;
    m.inventory.weapons = 1u << 12 | 1u << 5;  // Bazooka und Waffe $0C
    m.inventory.equipped_weapon = kBazooka;
    m.inventory.ammo = {100, 0, 0};
    m.open();
    m.to_input();
    RingStep out = m.step(keys({&RingKeys::down}));
    check(out.drawn && m.ring.radius() == 21 && m.ring.kind() == RingKind::Status,
          "unten: ein Bild mit der alten Liste");
    out = m.step();
    check(out.sound == 1 && m.ring.kind() == RingKind::Weapons, "dann Aufflug des Waffenrings (Alchemie ist leer)");
    m.to_input();
    check(m.ring.list().count == 2 && m.ring.list().current() == 0x40, "angelegt und gewählt: Bazooka");
    m.step(left());
    m.to_input();
    out = m.step(confirm());
    check(m.ring.marked() == 1 && out.outcome == RingOutcome::None, "erstes B markiert");
    out = m.step(back());
    check(!m.ring.marked() && m.ring.active() && !out.consumed.confirm, "Y löscht nur die Markierung");
    m.step(confirm());
    out = m.step(confirm());
    check(out.outcome == RingOutcome::EquipWeapon && out.parameter == 0x0C && out.sound == 0x12, "zweites B rüstet");

    m.open();
    m.to_input();
    check(m.ring.kind() == RingKind::Weapons, "gemerkter Ring: Waffen");
    out = m.step(confirm());
    check(m.ring.depth() == 1 && m.ring.kind() == RingKind::Ammo && out.sound == 0x12, "Bazooka: ein B, Munitionsring");
    m.to_input();
    out = m.step(back());
    check(out.consumed.rest && out.consumed.left, "Y ohne Markierung im Ring mit zwei B holt alles ab");
    m.step();
    check(m.ring.depth() == 0 && m.ring.kind() == RingKind::Weapons, "zurück im Waffenring");
}

void check_partner() {
    Made m;
    m.open();
    m.to_input();
    RingStep out = m.step(keys({&RingKeys::partner}));
    check(out.consumed.partner && out.window_opened == false && m.ring.owner() == RingOwner::Dog &&
              m.ring.center() == RingPoint{300, 187},
          "X: Ring des Hundes");
    check(m.ring.list().count == 5 && out.sound == 1, "Hunde-Statusring ohne Ausrüstung");
    m.to_input();
    out = m.step(keys({&RingKeys::down, &RingKeys::confirm}));
    check(out.outcome == RingOutcome::None && m.ring.active() && !out.consumed.confirm,
          "ein Stapel mit einer Art verschluckt unten und alles dahinter");
    m.actors.boy.available = false;
    m.ring.close_now();
    m.open(RingOwner::Dog);
    m.to_input();
    check(!m.step(keys({&RingKeys::partner})).consumed.partner && m.ring.owner() == RingOwner::Dog,
          "X ohne verfügbare Figur wirkt nicht");
}

// Kaputte Tabellen: der Konstruktor wirft mit der Adresse, Adressen am Ende der Bank bleiben im Speicher.
std::string rom_error(const std::vector<std::uint8_t>& bytes) {
    try {
        const RingRom rom(bytes);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "";
}

void check_rom_limits() {
    const auto broken = [](std::uint32_t at, int value) {
        auto bytes = made_rom();
        put(bytes, at, value);
        return rom_error(bytes);
    };
    check(rom_error(made_rom()).empty(), "heile Tabellen: keine Ausnahme");
    check(broken(0x8E998C, 0).find("$8E998C") != std::string::npos, "Stapel ohne Ring wirft mit Adresse");
    check(broken(0x8E998C, 6).find("$8E998C") != std::string::npos, "mehr als fünf Ringe werfen");
    check(broken(0x8E999A, 0x24).find("$8E999A") != std::string::npos, "Ringart hinter den Tabellen wirft");
    check(broken(0x8CE77E, 0x9F00).find("$8E9F00") != std::string::npos, "the stack of a shop is checked too");
    check(broken(0x8E99C8, 0x03).find("$8E99C8") != std::string::npos, "ungerade Ringart wirft");

    auto bytes = made_rom();
    put(bytes, 0xC5000A + 0x0C, 0xFFFF);  // Besitzwort der Waffe $0C am letzten Byte
    put(bytes, 0xC50026 + 0x0C, 0x01);
    std::vector<std::uint8_t> wram(0x10000);
    wram[0xFFFF] = 0x01;
    check(read_ring_inventory(RingRom(bytes), wram).weapons == 1u << 5, "Wort an $FFFF: nur das untere Byte");
}

// --- Rings of a shop (docs/slice/laden.md) -----------------------------------------------------------------------

std::vector<std::uint8_t> shop_memory(int kinds, const std::vector<std::uint8_t>& items,
                                      const std::vector<std::uint16_t>& prices) {
    std::vector<std::uint8_t> wram(0x10000);
    std::copy(items.begin(), items.end(), wram.begin() + kShopItems);
    wram[kShopItems + items.size()] = 0xFF;
    for (std::size_t n = 0; n < prices.size(); ++n) write_u16(wram, kShopPrices + 2 * n, prices[n]);
    write_u16(wram, kShopKinds, wrap16(kinds));
    return wram;
}

void check_shop_kinds() {
    const Made m;
    RingLists lists;
    ShopList shop;
    for (const int kinds : {0, 1, 6, 0x0C, 0x0E, 0xFFFF}) {
        shop.kinds = wrap16(kinds);
        check(!build_buy_ring(lists, m.rom, shop) && !build_sell_ring(lists, m.rom, shop, m.inventory),
              "no ring for a mix of kinds or none");
    }
    shop.kinds = 8;
    check(build_buy_ring(lists, m.rom, shop) == RingStackId::BuyIngredients, "ingredients can be bought");
    check(!build_sell_ring(lists, m.rom, shop, m.inventory), "ingredients cannot be sold");
    shop.kinds = 4;
    const auto sell = build_sell_ring(lists, m.rom, shop, m.inventory);
    check(sell == RingStackId::SellGear && lists.of(RingKind::SellGear).count == 0, "nothing to sell: an empty ring");
}

void check_shop_limits() {
    const Made m;
    check(read_shop_list(std::vector<std::uint8_t>(0x1000)).count == 0, "memory too short: an empty list");
    const ShopList full = read_shop_list(shop_memory(2, std::vector<std::uint8_t>(20, 1), {}));
    check(full.count == RingList::kMax, "a list without an end stops at the size of the ring");

    RingInventory inv;
    inv.gear[39] = 1;
    RingLists lists;
    ShopList shop;
    shop.kinds = 4;
    build_sell_ring(lists, m.rom, shop, inv);
    check(lists.of(RingKind::SellGear).count == 0, "the last piece of gear is never offered");
    inv.gear.fill(1);
    build_sell_ring(lists, m.rom, shop, inv);
    check(lists.of(RingKind::SellGear).count == 16, "sixteen pieces at most");
}

// --- Mit ROM -----------------------------------------------------------------------------------------------------

std::vector<std::uint16_t> ids(const RingList& list) {
    return {list.ids.begin(), list.ids.begin() + list.count};
}

std::string title_of(const RingRom& rom, const RingInventory& inv, RingKind ring, std::uint16_t id) {
    const RingTitle t = ring_title(rom, inv, ring, id);
    return std::string(t.name) + t.after_name + (t.right.empty() ? "" : " " + t.right);
}

std::string shop_line(const RingRom& rom, const RingInventory& inv, const ShopEntry& selected) {
    const RingTitle t = shop_title(rom, inv, selected);
    return std::string(t.name) + t.after_name + " " + t.right;
}

// One checkpoint of the shop on map 81: the ring list $0BA3 of the original and the title of its selected entry.
void check_shop_checkpoint(const RingRom& rom, const std::vector<std::uint8_t>& wram, bool sells,
                           const std::string& title) {
    constexpr std::size_t kCount = 0x0BA3, kSelected = 0x0BA5, kIds = 0x0BA7, kSellPrice = 0x0BF7;
    const RingKind ring = sells ? RingKind::SellItems : RingKind::BuyItems;
    const ShopList shop = read_shop_list(wram);
    const RingInventory inv = read_ring_inventory(rom, wram);
    RingLists lists;
    RingList& list = lists.of(ring);
    list.selected = peek_u16(wram, kSelected);
    const auto stack = sells ? build_sell_ring(lists, rom, shop, inv) : build_buy_ring(lists, rom, shop);
    check(stack && rom.stack(*stack).count == 1 && rom.stack(*stack).kinds[0] == ring, title + ": the ring");
    std::vector<std::uint16_t> original(peek_u16(wram, kCount));
    for (std::size_t n = 0; n < original.size(); ++n) original[n] = peek_u16(wram, kIds + 2 * n);
    check(ids(list) == original && list.selected == peek_u16(wram, kSelected), title + ": entries as in the recording");
    const ShopEntry selected = shop_entry(rom, shop, ring, list);
    const std::string line = shop_line(rom, inv, selected);
    check(line == title, title + ": title, here " + line);
    if (sells) check(selected.price == peek_u16(wram, kSellPrice), title + ": price in $0BF7");
}

// The states of "run B" in docs/slice/laden.md: gear and ingredients, which the shop on map 81 does not sell.
void check_shop_gear_and_ingredients(const RingRom& rom) {
    auto wram = shop_memory(8, {1, 0, 4, 3}, {30, 80, 60, 60});
    wram[kIngredients + 1] = 90;
    ShopList shop = read_shop_list(wram);
    RingLists lists;
    build_buy_ring(lists, rom, shop);
    const RingList& list = lists.of(RingKind::BuyIngredients);
    check(ids(list) == std::vector<std::uint16_t>{0x013E, 0x0140, 0x0138, 0x013A}, "ingredients in the shop's order");
    const auto line = [&](const RingInventory& inv, RingKind ring) {
        return shop_line(rom, inv, shop_entry(rom, shop, ring, lists.of(ring)));
    };
    check(line(read_ring_inventory(rom, wram), RingKind::BuyIngredients) == "Water *90 5@30", "price for five");

    wram = shop_memory(4, {2}, {120});
    wram[kGearCounts] = 2;
    wram[kGearCounts + 1] = 1;
    shop = read_shop_list(wram);
    const RingInventory inv = read_ring_inventory(rom, wram);
    lists.of(RingKind::BuyIngredients).selected = 3;
    build_buy_ring(lists, rom, shop);
    check(list.selected == 0, "all shop rings share the selected place, one that does not fit becomes 0");
    check(line(inv, RingKind::BuyGear) == "Grass Vest *2 120", "buy gear");
    build_sell_ring(lists, rom, shop, inv);
    check(ids(list) == std::vector<std::uint16_t>{0xA0, 0xA2}, "gear in the order of memory");
    check(line(inv, RingKind::SellGear) == "Grass Vest *2 60", "half of the shop's own price");
    lists.of(RingKind::SellGear).selected = 1;
    check(line(inv, RingKind::SellGear) == "Shell Plate *1 50", "price from the table");
}

struct Poke {
    std::uint16_t at, value;
};

void poke(std::vector<std::uint8_t>& wram, std::uint16_t at, std::uint16_t value) {
    write_u16(wram, at, value);
}

void check_checkpoint_lists(const RingRom& rom, const std::vector<std::uint8_t>& wram) {
    const RingInventory inv = read_ring_inventory(rom, wram);
    RingLists lists;
    build_ring_lists(lists, rom, inv);
    check(ids(lists.of(RingKind::Status)) == std::vector<std::uint16_t>{0x16, 0x1A, 0x1C, 0x1E, 0x22, 0x26},
          "Prüfpunkt 78: Statusring 16 1A 1C 1E 22 26");
    check(ids(lists.of(RingKind::Weapons)) == std::vector<std::uint16_t>{0x40}, "Prüfpunkt 78: Waffen 40");
    check(lists.of(RingKind::Alchemy).count == 0 && lists.of(RingKind::Items).count == 0,
          "Prüfpunkt 78: Alchemie und Gegenstände leer");
    build_ammo_ring(lists, inv);
    check(title_of(rom, inv, RingKind::Ammo, 0x42) == "Thunder Ball *100 200^200", "Munition wie im Lauf oracle");
    check(title_of(rom, inv, RingKind::Status, 0x1A) == "Action", "sechster Eintrag: Action");
}

// Pokes aus ring_probe.py run3 (run2 hat davon eine Teilmenge).
void check_poked_lists(const RingRom& rom, std::vector<std::uint8_t> wram) {
    const Poke pokes[] = {{0x2315, 0x0302}, {0x2317, 0x0001}, {0x22DA, 0x2042}, {0x231D, 0x0101}, {0x2329, 0x0101},
                          {0x2335, 0x0001}, {0x2341, 0x0001}, {0x0AD2, 0x0200}, {0x0AD4, 0xFF04}, {0x2258, 0x0007}};
    for (const auto& [at, value] : pokes) poke(wram, at, value);
    RingInventory inv = read_ring_inventory(rom, wram);
    RingLists lists;
    build_ring_lists(lists, rom, inv);
    check(ids(lists.of(RingKind::Status)) == std::vector<std::uint16_t>{0x16, 0x1A, 0x1C, 0x1E, 0x22, 0x24, 0x20, 0x26},
          "mit Alchemie und Ausrüstung: acht Einträge");
    check(lists.of(RingKind::Alchemy).count > 0 && lists.of(RingKind::Items).count > 0, "Alchemie und Gegenstände");
    check(title_of(rom, inv, RingKind::Alchemy, 0x5E) == "Barrier * 0", "Titel: Barrier * 0");
    check(title_of(rom, inv, RingKind::Weapons, 0x32) == "Bronze Axe 200^25", "Titel: Bronze Axe 200^25");
    check(title_of(rom, inv, RingKind::Items, 0x8E) == "Petals * 2", "Titel: Petals * 2");
    build_equipment_rings(lists, rom, inv, RingOwner::Boy);
    check(title_of(rom, inv, RingKind::Armor, 0xA2) == "Shell Plate 0^4", "Titel: Shell Plate 0^4");
    check(lists.of(RingKind::Armor).count == 2 && lists.of(RingKind::Collars).count == 0, "Ausrüstung des Jungen");
    const std::uint16_t shell = rom.entry(0xA2).parameter;
    toggle_gear(inv, rom, shell);
    check(inv.worn[static_cast<std::size_t>(GearSlot::Armor)] == rom.gear_record(shell), "anlegen");
    build_equipment_rings(lists, rom, inv, RingOwner::Boy);
    check(lists.of(RingKind::Armor).current() == 0xA2, "das angelegte Stück ist gewählt");
    toggle_gear(inv, rom, shell);
    check(inv.worn[static_cast<std::size_t>(GearSlot::Armor)] == 0, "und wieder ablegen");
}

}  // namespace

EVERMORE_TEST(ring_geometry_arithmetic) {
    const auto sine = rounded_sine();
    const RingPoint center{100, 100};
    check(ring_target(5, 6) == 0xD5 && ring_target(0, 6) == 0 && ring_target(1, 4) == 64, "Zielwinkel");
    check(ring_icon_point(sine, center, 42, 0, 0, 4) == RingPoint{100, 69}, "gewählt oben, Radius drei Viertel");
    check(ring_icon_point(sine, center, 42, 0, 1, 4) == RingPoint{142, 100}, "ein Viertel weiter rechts");
    check(ring_icon_point(sine, center, 42, 0x0140, 0, 4) == RingPoint{58, 100}, "Winkel zählt nur bis 256");
    check(ring_cursor_point(center, 42) == RingPoint{100, 69}, "Cursor über dem gewählten Eintrag");
    check(ring_screen_point(center, {120, 0}) == RingPoint{65516, 100}, "16 Bit wie im Original");
    check(!ring_blink_visible(0x4BA0) && ring_blink_visible(0x4BA8), "Blinken nach Bit 3 des Bildzählers");
}

EVERMORE_TEST(ring_state_machine) {
    check_open_turn_close();
    check_commands();
    check_two_step_and_sub_ring();
    check_partner();
}

EVERMORE_TEST(ring_rom_limits) {
    check_rom_limits();
}

EVERMORE_TEST(ring_shop_rules) {
    check_shop_kinds();
    check_shop_limits();
}

EVERMORE_TEST_DATA(ring_shop_gear_and_ingredients) {
    const auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    check_shop_gear_and_ingredients(RingRom(bytes));
}

// The item shop on map 81 against the recording of docs/slice/dorf.md.
EVERMORE_TEST_DATA(ring_shop_lists_match_oracle) {
    struct Shown {
        const char* checkpoint;
        bool sells;
        const char* title;
    };
    constexpr Shown kShown[] = {
        {"166-shop-buy-ring", false, "Petals *0 15"},        {"167-shop-buy-ring-turned", false, "Pixie Dust *0 150"},
        {"169-shop-bought", false, "Petals *1 15"},          {"174-shop-sell-ring", true, "Petals *1 7"},
        {"175-shop-sell-ring-turned", true, "Nectar *1 10"}, {"176-shop-sold", true, "Petals *1 7"}};
    const auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const RingRom rom(bytes);
    const auto base =
        test::dump_dir(rom_dir, "EVERMORE_VILLAGE_SHOP", std::filesystem::path("fight") / "village-shop") / "oracle";
    for (const Shown& shown : kShown) {
        std::vector<std::uint8_t> wram;
        const auto path = base / shown.checkpoint / "wram.bin";
        if (!test::require_dump(path, shown.checkpoint)) return;
        if (!test::read_file(path, wram) || wram.size() < 0x10000) return skip("WRAM dump too short");
        check_shop_checkpoint(rom, wram, shown.sells, shown.title);
    }
}

// Seite Action nach $8D85F8: B schaltet Junge, Hund, Leiste Junge, Leiste Hund; die Leisten enden an der Stufe.
EVERMORE_TEST_DATA(ring_action_page_keys) {
    const auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const RingRom tables(bytes);
    const Font font = read_font(bytes, 0);
    std::vector<std::uint8_t> wram(0x20000);
    const PageContext c{bytes, tables, font, wram};
    write_u16(wram, 0x05A7, 0x4F37);  // der Hund hat das Menü geöffnet
    write_u16(wram, 0x0ABA, 2);
    wram[0x0AE0] = 1;  // Stufe 1 der geführten Waffe
    const auto page = make_action_page();
    page->build(c);
    const auto press = [&](Pad button) {
        PadLatch latch;
        latch.update(static_cast<std::uint16_t>(button));
        return page->input(c, latch);
    };
    press(Pad::Right);
    check(peek_u16(wram, 0x0B0D) == 1, "beim Hund beginnt die Seite auf seinem Wert");
    press(Pad::B);
    for (int i = 0; i < 3; ++i) press(Pad::Down);
    check(peek_u16(wram, 0x0B0B) == 2, "die Leiste des Jungen endet an der Stufe seiner Waffe");
    press(Pad::B);
    check(press(Pad::Right).sound == 0x03 && peek_u16(wram, 0x0B0F) == 0, "Hund ohne Stufe: Klang, keine Bewegung");
}

EVERMORE_TEST_DATA(ring_lists_checkpoint) {
    const auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const auto path = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "78-kampf-beginn" / "wram.bin";
    if (!test::require_dump(path, "Prüfpunkt 78")) return;
    std::vector<std::uint8_t> wram;
    if (!test::read_file(path, wram) || wram.size() < 0x10000) return skip("WRAM-Abzug zu kurz");
    const RingRom rom(bytes);
    check_checkpoint_lists(rom, wram);
    check_poked_lists(rom, wram);
}
