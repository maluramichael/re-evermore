#pragma once
// The ring menu as state with a meaning: which ring is open, how far it has flown in, what is selected.
// A step is a video frame (the ring loop waits on $80858C each frame, the main loop stands). It does not draw a
// frame and it knows no SNES format; the output reads the accessors below and RingStep.
// Sequences after secret-of-evermore-re docs/ring-menu.md and the code from $8EA0B3.
//
// It does not rebuild the frame drops of the original (one video frame after some title lines) (docs/architecture.md,
// "Deterministic").
#include <array>
#include <cstdint>
#include <optional>

#include "menu/ring_geometry.h"
#include "menu/ring_lists.h"
#include "menu/ring_title.h"

namespace evermore::menu {

// Keys with their effect in the ring. As input: what is in $0104 right now (newly pressed and not yet collected,
// scene/pad.h PadLatch). As output: what the ring collected from it.
struct RingKeys {
    bool left = false, right = false, down = false, up = false;
    bool confirm = false;  // B
    bool back = false;     // Y
    bool partner = false;  // X
    bool rest = false;     // all others (A, L, R, Start, Select): no effect, Y sometimes collects them too
};

// A figure as the ring needs it.
struct RingFigure {
    RingPoint position;     // +$1A, +$1C
    bool available = true;  // +$10 & $1021 free: X may switch to its ring
};

struct RingActors {
    RingFigure boy, dog;
};

// Parameter of an entry in the status ring (jump table $8EA444).
enum class RingCommand : std::uint8_t {
    BoyStatus = 0x00,
    DogStatus = 0x02,
    WeaponSkill = 0x04,
    Action = 0x06,
    ControlPrefs = 0x08,
    WindowPrefs = 0x0A,
    Equipment = 0x0C,  // opens the equipment rings, does not leave the ring
    Targeting = 0x0E,
    AlchemyPage = 0x10,
};

// What the caller has to do.
enum class RingOutcome : std::uint8_t {
    None,
    Closed,       // ring closed (after flying out)
    Page,         // leave the ring, show page command
    Targeting,    // target selection; then resume() (cancelled) or close_now() (chosen)
    EquipWeapon,  // request weapon parameter ($2441), ring closed
    LoadAmmo,     // load ammunition parameter ($2349), request bazooka, ring closed
    ToggleGear,   // put gear parameter on or take it off (toggle_gear), ring stays
    UseItem,      // choose a target for item parameter; danach resume() oder close_now()
    CastFormula,  // cast the formula parameter; then resume(), refuse() or close_now()
    Buy,          // buy the selected entry; the ring stays, a refusal closes it with close_now()
    Sell,         // sell one of the selected entry; the ring stays, restock_sell() after the last one
};

// What happened in a video frame.
struct RingStep {
    bool drawn = false;          // icons drawn (each drawing is a tick of their animation)
    bool cursor = false;         // with a bracket above the selected entry
    bool icons_loaded = false;   // new icons, their animations begin ($8EAEBC)
    bool window_opened = false;  // title window opens ($8CB051)
    bool title = false;          // the title line is written (title())
    std::uint8_t sound = 0;      // sound to the driver ($8C8662), 0 = none
    RingKeys consumed;
    RingOutcome outcome = RingOutcome::None;
    RingCommand command = RingCommand::BoyStatus;  // for Page
    std::uint16_t parameter = 0;                   // parameter of the confirmed entry
};

// Keeps the ring lists (with the selected spot) and the remembered ring per figure beyond closing.
class Ring {
public:
    explicit Ring(const RingRom& rom) : rom_(&rom) {}

    // $8EA0B3: build lists and open the remembered ring of the figure; draws the first frame.
    RingStep open(RingOwner owner, const RingActors& actors, const RingInventory& inventory);
    // $8E9FA8: the ring in which the player buys, around the shopkeeper at feet. It stays closed without a ring for the
    // shop list and for an empty one (assumption: no script opens one, the original would search on forever).
    RingStep open_buy(const ShopList& shop, RingPoint feet);
    // $8E9EBE: the ring in which the player sells what they own of the shop's kind. Closed when there is nothing.
    RingStep open_sell(const ShopList& shop, const RingInventory& inventory, RingPoint feet);
    // $8E915C: after the last piece of a kind was sold the list is built anew, on its first place, and comes back with
    // the short reload. An empty list closes the ring at once.
    RingStep restock_sell(const ShopList& shop, const RingInventory& inventory);
    // One video frame. Without an open ring and during an interlude (suspended()) nothing happens.
    RingStep step(const RingKeys& latched, const RingInventory& inventory);
    // After target selection, item or formula: back into the ring, or closed at once ($8EAD67).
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
    int depth() const { return parent_ ? 1 : 0; }                // sub-ring ($034B)
    const RingList& list() const { return lists_.of(kind()); }
    const RingLists& lists() const { return lists_; }
    std::uint16_t radius() const { return radius_; }  // $0619
    std::uint16_t angle() const { return angle_; }    // $061B, as in the original not always below 256
    RingPoint center() const { return center_; }      // $0615, $0617
    std::optional<int> marked() const;                // entry marked with the first B ($0BFB), blinks
    int remembered(RingOwner owner) const { return remembered_[static_cast<std::size_t>(owner)]; }
    // Remembered place in the stack as the game state keeps it (+$90 / 2); outside the stack 0 applies.
    void remember(RingOwner owner, int slot) { remembered_[static_cast<std::size_t>(owner)] = slot; }

    RingPoint icon_point(int index) const;  // world, centre of the icon
    RingPoint cursor_point() const { return ring_cursor_point(center_, radius_); }
    RingTitle title(const RingInventory& inventory) const;  // for the selected entry

private:
    // What happens at the start of the next frame (after the wait of the original).
    enum class Phase : std::uint8_t {
        Closed,
        Opening,     // $8EB0CF: radius shrinks
        Settle,      // briefly sprung inwards
        TitlePass,   // write title line
        Input,       // $8EADBC
        Rotating,    // $8EAF1E, $8EAFF4
        SwitchDown,  // $8EB19B before the next ring
        LeaveSub,    // $8EB19B before the ring below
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
    std::array<int, 2> remembered_{};  // place in the stack per figure (+$90)
    RingPoint center_;
    std::uint16_t radius_ = 0, angle_ = 0;
    int marked_ = -1;
    int direction_ = 0;            // direction of rotation: +1 left, -1 right
    bool closing_ = false;         // fly out to close instead of to the previous ring
    bool window_pending_ = false;  // the title window opens only after the fly-in
};

}  // namespace evermore::menu
