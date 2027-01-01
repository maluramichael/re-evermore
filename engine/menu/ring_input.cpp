// Input loop $8EADBC, rotating and the effect of B per ring kind.
#include "core/bytes.h"
#include "menu/ring.h"

namespace evermore::menu {
namespace {

constexpr int kTurnStep = 4;
constexpr std::uint8_t kSoundTurned = 0x03, kSoundConfirm = 0x12;

}  // namespace

// Two B until the effect. On the bazooka the title routine switches that off ($8EA4F9).
bool Ring::two_step() const {
    if ((flags() & kRingTwoStep) == 0) return false;
    return !(kind() == RingKind::Weapons && rom_->entry(list().current()).parameter == kBazooka);
}

// Order as in the original: left, right, down, up, B, Y, X; only the first key acts.
void Ring::step_input(const RingKeys& keys, const RingInventory& inventory, RingStep& out) {
    if (keys.left) return start_rotation(+1, out);
    if (keys.right) return start_rotation(-1, out);
    // A stack with one ring kind swallows up and down, and all keys behind them with it.
    if (keys.down || keys.up) {
        if (stacks().count > 1) return start_switch(keys.down, out);
    } else if (keys.confirm) {
        return press_confirm(inventory, out);
    } else if (keys.back) {
        out.consumed.back = true;
        if (two_step() && marked_ >= 0) {
            marked_ = -1;
        } else {
            // The original collects a second time here, with the rest in the register ($8EAE50): without a mark in
            // a ring with two B everything, else the flags of the ring (bit $40 is X).
            if (two_step())
                out.consumed = {true, true, true, true, true, true, true, true};
            else
                out.consumed.partner = (flags() & kRingMarksWeapon) != 0;
            return press_back(out);
        }
    } else if (keys.partner && (flags() & kRingKeepsOwner) == 0) {
        const RingFigure& other = owner_ == RingOwner::Boy ? actors_.dog : actors_.boy;
        if (other.available) {
            out.consumed.partner = true;
            return switch_owner(out);
        }
    }
    draw(out, true);
}

void Ring::press_confirm(const RingInventory& inventory, RingStep& out) {
    out.consumed.confirm = true;
    if (two_step()) {
        // The first B marks, a B on another entry moves the mark.
        if (marked_ != list().selected) {
            marked_ = list().selected;
            return draw(out, true);
        }
        marked_ = -1;
    }
    confirm(inventory, out);
}

void Ring::rotate_selection(int direction) {
    RingList& ring = current_list();
    ring.selected = (ring.selected + direction + ring.count) % ring.count;
}

void Ring::start_rotation(int direction, RingStep& out) {
    direction_ = direction;
    rotate_selection(direction);
    draw(out, true);
    phase_ = Phase::Rotating;
}

// Four angle steps per frame; whoever holds the direction keeps rotating without a stop.
void Ring::step_rotation(const RingKeys& keys, RingStep& out) {
    const std::uint16_t next = (angle_ + direction_ * kTurnStep) & 0xFF;
    const int rest = (direction_ > 0 ? next - target() : target() - next) & 0xFF;
    if (rest < kTurnStep) {
        out.sound = kSoundTurned;
        if (!(direction_ > 0 ? keys.left : keys.right)) {
            angle_ = target();
            return begin_title(out);
        }
        rotate_selection(direction_);
    }
    angle_ = next;
    draw(out, true);
}

void Ring::confirm_status(const RingInventory& inventory, RingStep& out) {
    out.command = static_cast<RingCommand>(out.parameter);
    switch (out.command) {
        case RingCommand::Equipment:
            build_equipment_rings(lists_, *rom_, inventory, owner_);
            push(RingStackId::Equipment, out);
            break;
        case RingCommand::Targeting:
            out.outcome = RingOutcome::Targeting;
            phase_ = Phase::Suspended;
            break;
        default:  // a page leaves the ring
            out.outcome = RingOutcome::Page;
            close(out);
            break;
    }
}

void Ring::confirm(const RingInventory& inventory, RingStep& out) {
    out.parameter = rom_->entry(list().current()).parameter;
    switch (kind()) {
        case RingKind::Status:
        case RingKind::DogStatus:
            confirm_status(inventory, out);
            break;
        case RingKind::Weapons:
            out.sound = kSoundConfirm;
            if (out.parameter == kBazooka) {
                build_ammo_ring(lists_, inventory);
                push(RingStackId::Ammo, out);
            } else {
                out.outcome = RingOutcome::EquipWeapon;
                close(out);
            }
            break;
        case RingKind::Ammo:
            out.sound = kSoundConfirm;
            out.outcome = RingOutcome::LoadAmmo;
            close(out);
            break;
        case RingKind::Alchemy:
            out.outcome = RingOutcome::CastFormula;
            phase_ = Phase::Suspended;
            break;
        case RingKind::Items:
            out.outcome = RingOutcome::UseItem;
            phase_ = Phase::Suspended;
            break;
        case RingKind::BuyItems:
        case RingKind::BuyGear:
        case RingKind::BuyIngredients:
            out.outcome = RingOutcome::Buy;
            begin_title(out);
            break;
        case RingKind::SellItems:
        case RingKind::SellGear:
            out.outcome = RingOutcome::Sell;
            begin_title(out);
            break;
        default:  // equipment: the ring stays, the title routine runs anew
            out.sound = kSoundConfirm;
            out.outcome = RingOutcome::ToggleGear;
            begin_title(out);
            break;
    }
}

}  // namespace evermore::menu
