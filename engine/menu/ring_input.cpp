// Eingabeschleife $8EADBC, Drehen und die Wirkung von B je Ringart.
#include "core/bytes.h"
#include "menu/ring.h"

namespace evermore::menu {
namespace {

constexpr int kTurnStep = 4;
constexpr std::uint8_t kSoundTurned = 0x03, kSoundConfirm = 0x12;

}  // namespace

// Zwei B bis zur Wirkung. Auf der Bazooka schaltet die Titelroutine das ab ($8EA4F9).
bool Ring::two_step() const {
    if ((flags() & kRingTwoStep) == 0) return false;
    return !(kind() == RingKind::Weapons && rom_->entry(list().current()).parameter == kBazooka);
}

// Reihenfolge wie im Original: links, rechts, unten, oben, B, Y, X; nur die erste Taste wirkt.
void Ring::step_input(const RingKeys& keys, const RingInventory& inventory, RingStep& out) {
    if (keys.left) return start_rotation(+1, out);
    if (keys.right) return start_rotation(-1, out);
    // Ein Stapel mit einer Ringart verschluckt oben und unten, und alle Tasten dahinter mit.
    if (keys.down || keys.up) {
        if (stacks().count > 1) return start_switch(keys.down, out);
    } else if (keys.confirm) {
        return press_confirm(inventory, out);
    } else if (keys.back) {
        out.consumed.back = true;
        if (two_step() && marked_ >= 0) {
            marked_ = -1;
        } else {
            // Das Original holt hier ein zweites Mal ab, mit dem Rest im Register ($8EAE50): ohne Markierung in
            // einem Ring mit zwei B alles, sonst die Flags des Rings (Bit $40 ist X).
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
        // Das erste B markiert, ein B auf einem anderen Eintrag verschiebt die Markierung.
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

// Vier Winkelschritte je Bild; wer die Richtung hält, dreht ohne Halt weiter.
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
        default:  // eine Seite verlässt den Ring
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
        default:  // Ausrüstung: der Ring bleibt, die Titelroutine läuft neu
            out.sound = kSoundConfirm;
            out.outcome = RingOutcome::ToggleGear;
            begin_title(out);
            break;
    }
}

}  // namespace evermore::menu
