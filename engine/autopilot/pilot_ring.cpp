// The goals of the pilot in the ring menu: status entries, weapon, shop and items.
#include "autopilot/pilot.h"
#include "autopilot/pilot_shared.h"
#include "menu/ring_lists.h"

namespace evermore::autopilot {
namespace {

// Eine Seite ist eingeblendet und lässt sich ansehen.
constexpr int kPageSettles = 60;
constexpr int kTargetTries = 3;  // B auf Targeting ohne Ziel, dann Ring zu
constexpr int kTargetWait = 60;  // Bilder auf dem Feld, bis neu geöffnet wird

}  // namespace

bool Pilot::turn_to(const ScriptMap& map, menu::RingKind kind, std::uint16_t parameter) {
    const menu::Ring& ring = map.ring()->menu();
    if (ring.kind() != kind) return tap(bits(Pad::Down), kMenuRest), false;  // nächste Ringart
    if (data_.ring_tables().entry(ring.list().current()).parameter != parameter)
        return tap(bits(Pad::Right), kMenuRest), false;
    return true;
}

// phase_ 0: mit Y öffnen, zum Eintrag drehen, B. 1: die Seite bzw. die Zielwahl benutzen und mit Y zurück aufs Feld.
Buttons Pilot::ring(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !map->ring()) {
        failure_ = "kein Ringmenü ohne Spielerfigur";
        return std::nullopt;
    }
    const menu::Ring& menu = map->ring()->menu();
    const bool targeting = goal_.entry == menu::RingCommand::Targeting;
    const bool opened = map->in_ring() && (targeting ? menu.suspended() : !menu.active());
    inside_ = opened ? inside_ + 1 : 0;
    if (const Buttons held = tapping()) return held;
    // Ohne Ziel im Bild öffnet Targeting nicht (FieldTarget::start), und im offenen Ring steht das Spiel: Ring zu,
    // die Gegner herankommen lassen, neu öffnen.
    if (phase_ == 0 && lost_ >= kTargetTries && targeting) {
        if (map->in_ring()) {
            tap(bits(Pad::Y), 2 * kMenuRest);
        } else {
            lost_ = 0;
            tap(0, kTargetWait);
        }
        return tapping().value_or(kIdle);
    }
    if (phase_ == 0) {
        if (!map->in_ring())
            tap(bits(Pad::Y), kMenuRest);
        else if (menu.active() && turn_to(*map, menu::RingKind::Status, static_cast<std::uint16_t>(goal_.entry))) {
            tap(bits(Pad::B), kMenuRest);
            phase_ = 1;
        }
        return tapping().value_or(kIdle);
    }
    if (phase_ == 1) return ring_page(menu.active(), opened, targeting);
    steady_ = map->in_ring() ? 0 : steady_ + 1;
    if (steady_ >= kSteadyFrames) return std::nullopt;
    if (map->in_ring()) tap(bits(Pad::Y), 2 * kMenuRest);
    return tapping().value_or(kIdle);
}

Buttons Pilot::ring_page(bool active, bool opened, bool targeting) {
    // Ein B, während der Ring noch fliegt, geht wie bei einem Spieler verloren: dann noch einmal.
    if (!opened && active) phase_ = 0, ++lost_;
    if (inside_ < kPageSettles) return kIdle;
    // Weapon Skill: mit R durch die Waffenarten. Zielwahl: einmal zum nächsten Ziel.
    const int turns = goal_.entry == menu::RingCommand::WeaponSkill ? 2 : (targeting ? 1 : 0);
    if (pages_ < turns) {
        ++pages_;
        inside_ = 0;
        tap(bits(targeting ? Pad::Right : Pad::R), kMenuRest);
        return tapping();
    }
    picture_ = "ring-" + goal_.name;
    phase_ = 2;
    return kIdle;
}

// Waffenring: Bazooka (B öffnet den Munitionsring), dort B lädt die gewählte Munition und schließt.
Buttons Pilot::weapon(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !map->ring()) {
        failure_ = "kein Ringmenü ohne Spielerfigur";
        return std::nullopt;
    }
    const menu::Ring& menu = map->ring()->menu();
    if (const Buttons held = tapping()) return held;
    if (phase_ == 2 && menu.active() && menu.kind() == menu::RingKind::Ammo) phase_ = 1;  // B ging verloren
    if (phase_ == 2) {
        steady_ = map->in_ring() ? 0 : steady_ + 1;
        return steady_ >= kSteadyFrames ? Buttons{} : Buttons{kIdle};
    }
    if (!map->in_ring()) {
        tap(bits(Pad::Y), kMenuRest);
    } else if (!menu.active()) {
        return kIdle;
    } else if (phase_ == 1 && menu.kind() == menu::RingKind::Ammo) {
        picture_ = "ring-munition";
        tap(bits(Pad::B), kMenuRest);
        phase_ = 2;
        return kIdle;  // das Bild vor dem Druck
    } else if (menu.kind() != menu::RingKind::Ammo && turn_to(*map, menu::RingKind::Weapons, menu::kBazooka)) {
        picture_ = "ring-waffe";
        tap(bits(Pad::B), kMenuRest);
        phase_ = 1;
        return kIdle;
    }
    return tapping().value_or(kIdle);
}

// In the open ring of a shop: turn to the item, B until the count changes (the first marks it, the second trades), then
// Y until the ring is shut.
Buttons Pilot::trade(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !map->ring()) {
        failure_ = "no shop ring without a player figure";
        return std::nullopt;
    }
    const int owned = map->script().mem[menu::kItemCounts + static_cast<std::size_t>(goal_.value)];
    if (const Buttons held = tapping()) return held;
    const menu::Ring& menu = map->ring()->menu();
    const bool open = menu.active() && menu.shop();
    if (phase_ == 0) {
        if (!open) return kIdle;  // the script opens it
        phase_ = 1;
        owned_ = owned;
    }
    if (phase_ == 1 && owned != owned_) {
        phase_ = 2;
        picture_ = "trade-" + goal_.name;
        return kIdle;
    }
    if (phase_ == 1 && !open) {
        failure_ = "the shop ring closed without trading " + goal_.name;
        return std::nullopt;
    }
    if (phase_ == 1 && turn_to(*map, menu.kind(), static_cast<std::uint16_t>(goal_.value)))
        tap(bits(Pad::B), kMenuRest);
    if (phase_ == 2) {
        steady_ = map->in_ring() ? 0 : steady_ + 1;
        if (steady_ >= kSteadyFrames) return std::nullopt;
        if (open) tap(bits(Pad::Y), 2 * kMenuRest);
    }
    return tapping().value_or(kIdle);
}

// Open the ring with Y, turn to the item, B, and B again on the boy, whom the target choice starts with.
Buttons Pilot::use(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !map->ring()) {
        failure_ = "no ring menu without a player figure";
        return std::nullopt;
    }
    const int owned = map->script().mem[menu::kItemCounts + static_cast<std::size_t>(goal_.value)];
    if (const Buttons held = tapping()) return held;
    if (phase_ == 0) {
        if (owned == 0) {
            failure_ = "nothing to use: no " + goal_.name;
            return std::nullopt;
        }
        phase_ = 1;
        owned_ = owned;
    }
    if (owned < owned_) {
        steady_ = map->in_ring() ? 0 : steady_ + 1;
        return steady_ >= kSteadyFrames ? Buttons{} : Buttons{kIdle};
    }
    const menu::Ring& menu = map->ring()->menu();
    if (!map->in_ring()) {
        tap(bits(Pad::Y), kMenuRest);
    } else if (menu.suspended()) {
        if (phase_ == 1) {
            phase_ = 2;
            picture_ = "target-" + goal_.name;
            return kIdle;  // the picture before the button
        }
        tap(bits(Pad::B), kMenuRest);
    } else if (menu.active() && turn_to(*map, menu::RingKind::Items, static_cast<std::uint16_t>(goal_.value))) {
        tap(bits(Pad::B), kMenuRest);
    }
    return tapping().value_or(kIdle);
}

}  // namespace evermore::autopilot
