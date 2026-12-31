// Öffnen, Bildablauf und Bewegungen des Rings. Eingaben und Bestätigen: ring_input.cpp.
#include "menu/ring.h"

#include "core/bytes.h"

namespace evermore::menu {
namespace {

constexpr std::uint16_t kRestRadius = 0x2A;  // Ruheradius 42
constexpr std::uint16_t kOpenRadius = 0xFC;  // erstes Bild des Aufflugs ($8EB0D6)
constexpr std::uint16_t kOpenTurn = 0x54;    // und sein Winkel vor dem Ziel
constexpr std::uint16_t kRadiusStep = 10;
constexpr std::uint16_t kTurnStep = 4;
constexpr std::uint16_t kSettleRadius = 0x28;  // letztes Bild des Aufflugs
constexpr std::uint16_t kSmallRadius = 0x15;   // $8EB19B, $8EB232
constexpr std::uint16_t kBounceRadius = 0x2C;  // $8EB2FE
constexpr std::uint16_t kFlyLimit = 0xFF;      // Hinausfliegen, solange der Radius darunter bleibt
constexpr std::uint16_t kCenterRise = 13;      // Mitte über den Füßen der Figur ($8EA0FA)

constexpr std::uint8_t kSoundOpen = 0x01, kSoundFly = 0x02;

}  // namespace

std::optional<int> Ring::marked() const {
    if (marked_ < 0) return std::nullopt;
    return marked_;
}

RingPoint Ring::icon_point(int index) const {
    return ring_icon_point(rom_->sine(), center_, radius_, angle_, index, list().count);
}

RingTitle Ring::title(const RingInventory& inventory) const {
    return ring_title(*rom_, inventory, kind(), list().current());
}

RingStep Ring::open(RingOwner owner, const RingActors& actors, const RingInventory& inventory) {
    RingStep out;
    build_ring_lists(lists_, *rom_, inventory);
    owner_ = owner;
    actors_ = actors;
    enter(out);
    return out;
}

// $8EA0DE: Mitte, gemerkter Ring der Figur (leere überspringen), Aufflug.
void Ring::enter(RingStep& out) {
    const bool boy = owner_ == RingOwner::Boy;
    enter_stack(boy ? RingStackId::Boy : RingStackId::Dog, remembered(owner_),
                (boy ? actors_.boy : actors_.dog).position, out);
}

RingStep Ring::open_buy(const ShopList& shop, RingPoint feet) {
    RingStep out;
    if (const auto stack = build_buy_ring(lists_, *rom_, shop)) enter_stack(*stack, 0, feet, out);
    return out;
}

RingStep Ring::open_sell(const ShopList& shop, const RingInventory& inventory, RingPoint feet) {
    RingStep out;
    if (const auto stack = build_sell_ring(lists_, *rom_, shop, inventory)) enter_stack(*stack, 0, feet, out);
    return out;
}

RingStep Ring::restock_sell(const ShopList& shop, const RingInventory& inventory) {
    RingStep out;
    build_sell_ring(lists_, *rom_, shop, inventory);
    current_list().selected = 0;
    if (list().count == 0) {
        close(out);
        return out;
    }
    load_icons(out);
    begin_reload(out);
    return out;
}

void Ring::enter_stack(RingStackId stack, int slot, RingPoint feet, RingStep& out) {
    center_ = {feet.x, wrap16(feet.y - kCenterRise)};
    stack_ = stack;
    parent_.reset();
    slot_ = slot < stacks().count ? slot : 0;
    if (list().count == 0 && !find_ring(+1)) {
        phase_ = Phase::Closed;
        out.outcome = RingOutcome::Closed;
        return;
    }
    load_icons(out);
    window_pending_ = true;
    begin_open(out);
}

// Nächster (+1) oder voriger (-1) Ring des Stapels mit Einträgen.
bool Ring::find_ring(int direction) {
    const int count = stacks().count;
    for (int tried = 0; tried < count; ++tried) {
        slot_ = (slot_ + direction + count) % count;
        if (list().count > 0) return true;
    }
    return false;
}

void Ring::load_icons(RingStep& out) {
    marked_ = -1;
    out.icons_loaded = true;
}

void Ring::draw(RingStep& out, bool cursor) {
    out.drawn = true;
    out.cursor = cursor;
}

void Ring::begin_open(RingStep& out) {
    out.sound = kSoundOpen;
    radius_ = kOpenRadius;
    angle_ = wrap16(target() + kOpenTurn);
    draw(out, false);
    phase_ = Phase::Opening;
}

void Ring::begin_reload(RingStep& out) {
    radius_ = kSmallRadius;
    angle_ = wrap16(target() - kTurnStep);
    draw(out, false);
    phase_ = Phase::Reload1;
}

// Anfang jeder Titelroutine: ein Bild mit Cursor, im nächsten die Zeile.
void Ring::begin_title(RingStep& out) {
    draw(out, true);
    phase_ = Phase::TitlePass;
}

void Ring::push(RingStackId stack, RingStep& out) {
    parent_ = Level{stack_, slot_};
    stack_ = stack;
    slot_ = 0;
    while (slot_ < stacks().count && list().count == 0) ++slot_;
    if (slot_ >= stacks().count) {
        slot_ = 0;
        close(out);
        return;
    }
    load_icons(out);
    begin_reload(out);
}

// Zurück zu Stapel und Platz unter dem Unterring.
void Ring::leave_level() {
    if (!parent_) return;
    stack_ = parent_->stack;
    slot_ = parent_->slot;
    parent_.reset();
}

// Merkt sich den Ring der Figur (den unter einem Unterring).
void Ring::close(RingStep& out) {
    leave_level();
    if (!shop()) remembered_[static_cast<std::size_t>(owner_)] = slot_;  // $8EA3CE
    marked_ = -1;
    phase_ = Phase::Closed;
    if (out.outcome == RingOutcome::None) out.outcome = RingOutcome::Closed;
}

void Ring::step_opening(RingStep& out) {
    if (radius_ >= kRestRadius + kRadiusStep) {
        radius_ = wrap16(radius_ - kRadiusStep);
        angle_ = (angle_ - kTurnStep) & 0xFF;
    } else {
        radius_ = kSettleRadius;
        angle_ = target();
        phase_ = Phase::Settle;
    }
    draw(out, false);
}

void Ring::fly_out(RingStep& out) {
    radius_ = wrap16(radius_ + kRadiusStep);
    angle_ = (angle_ + kTurnStep) & 0xFF;
    draw(out, false);
}

void Ring::step_fly_out(RingStep& out) {
    if (radius_ + kRadiusStep < kFlyLimit) return fly_out(out);
    if (closing_) return close(out);
    find_ring(-1);
    load_icons(out);
    begin_reload(out);
}

RingStep Ring::step(const RingKeys& latched, const RingInventory& inventory) {
    RingStep out;
    switch (phase_) {
        case Phase::Closed:
        case Phase::Suspended:
            break;
        case Phase::Opening:
            step_opening(out);
            break;
        case Phase::Settle:
            radius_ = kRestRadius;
            out.window_opened = window_pending_;
            window_pending_ = false;
            begin_title(out);
            break;
        case Phase::TitlePass:
            out.title = true;
            draw(out, true);
            phase_ = Phase::Input;
            break;
        case Phase::Input:
            step_input(latched, inventory, out);
            break;
        case Phase::Rotating:
            step_rotation(latched, out);
            break;
        case Phase::SwitchDown:
            find_ring(+1);
            load_icons(out);
            begin_open(out);
            break;
        case Phase::LeaveSub:
            leave_level();
            load_icons(out);
            begin_reload(out);
            break;
        case Phase::FlyOut:
            step_fly_out(out);
            break;
        case Phase::Reload1:
            radius_ = kRestRadius;
            angle_ = target();
            draw(out, false);
            phase_ = Phase::Reload2;
            break;
        case Phase::Reload2:
            radius_ = kBounceRadius;
            draw(out, false);
            phase_ = Phase::Reload3;
            break;
        case Phase::Reload3:
            radius_ = kRestRadius;
            begin_title(out);
            break;
    }
    return out;
}

RingStep Ring::resume() {
    RingStep out;
    if (phase_ != Phase::Suspended) return out;
    load_icons(out);
    begin_reload(out);
    return out;
}

RingStep Ring::refuse() {
    RingStep out;
    if (phase_ == Phase::Suspended) begin_title(out);
    return out;
}

RingStep Ring::close_now() {
    RingStep out;
    if (phase_ != Phase::Closed) close(out);
    return out;
}

void Ring::start_switch(bool down, RingStep& out) {
    if (down) {
        radius_ = kSmallRadius;
        angle_ = wrap16(angle_ - kTurnStep);
        draw(out, false);
        phase_ = Phase::SwitchDown;
        return;
    }
    out.sound = kSoundFly;
    closing_ = false;
    phase_ = Phase::FlyOut;
    fly_out(out);
}

// Y: aus dem Unterring zurück, sonst hinausfliegen und schließen.
void Ring::press_back(RingStep& out) {
    if (parent_) {
        radius_ = kSmallRadius;
        angle_ = wrap16(angle_ - kTurnStep);
        draw(out, false);
        phase_ = Phase::LeaveSub;
        return;
    }
    out.sound = kSoundFly;
    closing_ = true;
    phase_ = Phase::FlyOut;
    fly_out(out);
}

// $8EA32E: Ring der anderen Figur, mit neuem Aufflug (nur aus dem Code, in keinem Lauf ausgeführt).
void Ring::switch_owner(RingStep& out) {
    close(out);
    out.outcome = RingOutcome::None;
    owner_ = owner_ == RingOwner::Boy ? RingOwner::Dog : RingOwner::Boy;
    enter(out);
}

}  // namespace evermore::menu
