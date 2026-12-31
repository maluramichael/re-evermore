#pragma once
// Das Ringmenü als Zustand mit Bedeutung: welcher Ring offen ist, wie weit er aufgeflogen ist, was gewählt ist.
// Ein Schritt ist ein Videobild (die Ringschleife wartet je Bild auf $80858C, die Hauptschleife steht). Ein Bild
// zeichnet es nicht und es kennt kein SNES-Format; die Ausgabe liest die Zugriffe unten und RingStep.
// Abläufe nach secret-of-evermore-re docs/ring-menu.md und dem Code ab $8EA0B3.
//
// Bildverluste des Originals (nach manchen Titelzeilen ein Videobild) baut es nicht nach (docs/architecture.md,
// "Deterministic").
#include <array>
#include <cstdint>
#include <optional>

#include "menu/ring_geometry.h"
#include "menu/ring_lists.h"
#include "menu/ring_title.h"

namespace evermore::menu {

// Tasten mit ihrer Wirkung im Ring. Als Eingabe: was gerade in $0104 steht (neu gedrückt und noch nicht abgeholt,
// scene/pad.h PadLatch). Als Ausgabe: was der Ring daraus abgeholt hat.
struct RingKeys {
    bool left = false, right = false, down = false, up = false;
    bool confirm = false;  // B
    bool back = false;     // Y
    bool partner = false;  // X
    bool rest = false;     // alle übrigen (A, L, R, Start, Select): ohne Wirkung, Y holt sie manchmal mit ab
};

// Eine Figur, wie der Ring sie braucht.
struct RingFigure {
    RingPoint position;     // +$1A, +$1C
    bool available = true;  // +$10 & $1021 frei: X darf zu ihrem Ring wechseln
};

struct RingActors {
    RingFigure boy, dog;
};

// Parameter eines Eintrags im Statusring (Sprungtabelle $8EA444).
enum class RingCommand : std::uint8_t {
    BoyStatus = 0x00,
    DogStatus = 0x02,
    WeaponSkill = 0x04,
    Action = 0x06,
    ControlPrefs = 0x08,
    WindowPrefs = 0x0A,
    Equipment = 0x0C,  // öffnet die Ausrüstungsringe, verlässt den Ring nicht
    Targeting = 0x0E,
    AlchemyPage = 0x10,
};

// Was der Aufrufer tun muss.
enum class RingOutcome : std::uint8_t {
    None,
    Closed,       // Ring zu (nach dem Hinausfliegen)
    Page,         // Ring verlassen, Seite command zeigen
    Targeting,    // Zielwahl; danach resume() (abgebrochen) oder close_now() (gewählt)
    EquipWeapon,  // Waffe parameter anfordern ($2441), Ring zu
    LoadAmmo,     // Munition parameter laden ($2349), Bazooka anfordern, Ring zu
    ToggleGear,   // Ausrüstung parameter an- oder ablegen (toggle_gear), Ring bleibt
    UseItem,      // choose a target for item parameter; danach resume() oder close_now()
    CastFormula,  // cast the formula parameter; then resume(), refuse() or close_now()
    Buy,          // buy the selected entry; the ring stays, a refusal closes it with close_now()
    Sell,         // sell one of the selected entry; the ring stays, restock_sell() after the last one
};

// Was in einem Videobild geschah.
struct RingStep {
    bool drawn = false;          // Symbole gezeichnet (jede Zeichnung ist ein Takt ihrer Animation)
    bool cursor = false;         // mit Klammer über dem gewählten Eintrag
    bool icons_loaded = false;   // neue Symbole, ihre Animationen beginnen ($8EAEBC)
    bool window_opened = false;  // Titelfenster geht auf ($8CB051)
    bool title = false;          // die Titelzeile wird geschrieben (title())
    std::uint8_t sound = 0;      // Klang an den Treiber ($8C8662), 0 = keiner
    RingKeys consumed;
    RingOutcome outcome = RingOutcome::None;
    RingCommand command = RingCommand::BoyStatus;  // zu Page
    std::uint16_t parameter = 0;                   // Parameter des bestätigten Eintrags
};

// Hält die Ringlisten (mit der gewählten Stelle) und den gemerkten Ring je Figur über das Schließen hinaus.
class Ring {
public:
    explicit Ring(const RingRom& rom) : rom_(&rom) {}

    // $8EA0B3: Listen bauen und den gemerkten Ring der Figur öffnen; zeichnet das erste Bild.
    RingStep open(RingOwner owner, const RingActors& actors, const RingInventory& inventory);
    // $8E9FA8: the ring in which the player buys, around the shopkeeper at feet. It stays closed without a ring for the
    // shop list and for an empty one (assumption: no script opens one, the original would search on forever).
    RingStep open_buy(const ShopList& shop, RingPoint feet);
    // $8E9EBE: the ring in which the player sells what they own of the shop's kind. Closed when there is nothing.
    RingStep open_sell(const ShopList& shop, const RingInventory& inventory, RingPoint feet);
    // $8E915C: after the last piece of a kind was sold the list is built anew, on its first place, and comes back with
    // the short reload. An empty list closes the ring at once.
    RingStep restock_sell(const ShopList& shop, const RingInventory& inventory);
    // Ein Videobild. Ohne offenen Ring und während eines Zwischenspiels (suspended()) geschieht nichts.
    RingStep step(const RingKeys& latched, const RingInventory& inventory);
    // Nach Zielwahl, Gegenstand oder Formel: zurück in den Ring, oder sofort zu ($8EAD67).
    RingStep resume();
    // $8EA6CD: the entry has no effect now (no ingredients); the ring stays as it is, with its title written again.
    RingStep refuse();
    RingStep close_now();

    bool active() const { return phase_ != Phase::Closed; }
    bool suspended() const { return phase_ == Phase::Suspended; }
    bool shop() const { return is_shop_ring(kind()); }            // the open ring, or the last one
    bool titled() const { return active() && !window_pending_; }  // the title window is open
    RingOwner owner() const { return owner_; }
    RingKind kind() const { return stacks().kinds[static_cast<std::size_t>(slot_)]; }
    std::uint16_t flags() const { return rom_->flags(kind()); }  // kRing*
    int depth() const { return parent_ ? 1 : 0; }                // Unterring ($034B)
    const RingList& list() const { return lists_.of(kind()); }
    const RingLists& lists() const { return lists_; }
    std::uint16_t radius() const { return radius_; }  // $0619
    std::uint16_t angle() const { return angle_; }    // $061B, wie im Original nicht immer unter 256
    RingPoint center() const { return center_; }      // $0615, $0617
    std::optional<int> marked() const;                // mit dem ersten B markierter Eintrag ($0BFB), blinkt
    int remembered(RingOwner owner) const { return remembered_[static_cast<std::size_t>(owner)]; }
    // Gemerkter Platz im Stapel, wie der Spielzustand ihn führt (+$90 / 2); außerhalb des Stapels gilt 0.
    void remember(RingOwner owner, int slot) { remembered_[static_cast<std::size_t>(owner)] = slot; }

    RingPoint icon_point(int index) const;  // Welt, Mitte des Symbols
    RingPoint cursor_point() const { return ring_cursor_point(center_, radius_); }
    RingTitle title(const RingInventory& inventory) const;  // zum gewählten Eintrag

private:
    // Was am Anfang des nächsten Bildes geschieht (nach dem Warten des Originals).
    enum class Phase : std::uint8_t {
        Closed,
        Opening,     // $8EB0CF: Radius schrumpft
        Settle,      // kurz nach innen gefedert
        TitlePass,   // Titelzeile schreiben
        Input,       // $8EADBC
        Rotating,    // $8EAF1E, $8EAFF4
        SwitchDown,  // $8EB19B vor dem nächsten Ring
        LeaveSub,    // $8EB19B vor dem Ring darunter
        FlyOut,      // $8EB1DA
        Reload1,     // $8EB232
        Reload2,
        Reload3,
        Suspended,
    };
    struct Level {
        RingStackId stack;
        int slot;
    };

    const RingStack& stacks() const { return rom_->stack(stack_); }
    RingList& current_list() { return lists_.of(kind()); }
    std::uint16_t target() const { return ring_target(list().selected, list().count); }
    bool two_step() const;

    void draw(RingStep& out, bool cursor);
    void enter(RingStep& out);
    void enter_stack(RingStackId stack, int slot, RingPoint feet, RingStep& out);
    bool find_ring(int direction);
    void load_icons(RingStep& out);
    void begin_open(RingStep& out);
    void begin_reload(RingStep& out);
    void begin_title(RingStep& out);
    void push(RingStackId stack, RingStep& out);
    void leave_level();
    void close(RingStep& out);

    void step_opening(RingStep& out);
    void step_fly_out(RingStep& out);
    void step_input(const RingKeys& keys, const RingInventory& inventory, RingStep& out);
    void step_rotation(const RingKeys& keys, RingStep& out);
    void rotate_selection(int direction);
    void start_rotation(int direction, RingStep& out);
    void start_switch(bool down, RingStep& out);
    void fly_out(RingStep& out);
    void press_confirm(const RingInventory& inventory, RingStep& out);
    void press_back(RingStep& out);
    void switch_owner(RingStep& out);
    void confirm(const RingInventory& inventory, RingStep& out);
    void confirm_status(const RingInventory& inventory, RingStep& out);

    const RingRom* rom_;
    RingLists lists_;
    RingActors actors_;
    RingOwner owner_ = RingOwner::Boy;
    Phase phase_ = Phase::Closed;
    RingStackId stack_ = RingStackId::Boy;
    int slot_ = 0;
    std::optional<Level> parent_;
    std::array<int, 2> remembered_{};  // Platz im Stapel je Figur (+$90)
    RingPoint center_;
    std::uint16_t radius_ = 0, angle_ = 0;
    int marked_ = -1;
    int direction_ = 0;            // Drehrichtung: +1 links, -1 rechts
    bool closing_ = false;         // Hinausfliegen zum Schließen statt zum vorigen Ring
    bool window_pending_ = false;  // das Titelfenster geht erst nach dem Aufflug auf
};

}  // namespace evermore::menu
