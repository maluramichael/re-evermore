// The goals of the pilot in the ring menu: status entries, weapon, shop and items.
#include <cstdlib>
#include <iterator>

#include "autopilot/pilot.h"
#include "autopilot/pilot_shared.h"
#include "core/bytes.h"
#include "menu/ring_lists.h"
#include "scene/actors.h"
#include "script/memory.h"
#include "sprite/actor_word.h"

namespace evermore::autopilot {
namespace {

// Eine Seite ist eingeblendet und lässt sich ansehen.
constexpr int kPageSettles = 60;
constexpr int kTargetTries = 3;  // B auf Targeting ohne Ziel, dann Ring zu
constexpr std::uint16_t kParty[] = {actors::kBoy, actors::kDog};
// An item heals over a while, and who is out of the picture cannot be chosen: so long until the next try.
constexpr std::uint64_t kDoseFrames = 300;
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

// In the open ring of a shop: turn to the item, B until the count changes (the first marks it, the second trades),
// again while more is wanted and possible, then Y until the ring is shut.
Buttons Pilot::trade(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !map->ring()) {
        failure_ = "no shop ring without a player figure";
        return std::nullopt;
    }
    const Bytes mem = map->script().mem;
    const int owned = mem[menu::kItemCounts + static_cast<std::size_t>(goal_.value)];
    const int purse = peek_u16(mem, script::kMoney);
    if (const Buttons held = tapping()) return held;
    const menu::Ring& menu = map->ring()->menu();
    const bool open = menu.active() && menu.shop();
    if (phase_ == 0) {
        if (!open) return kIdle;  // the script opens it
        phase_ = 1;
        owned_ = owned;
        purse_ = purse;
    }
    const int traded = std::abs(owned - owned_);
    if (phase_ == 1 && traded > 0) {
        const bool more = owned > owned_ ? purse >= (purse_ - purse) / traded : owned > 0;
        if (traded >= goal_.count || !more) {
            phase_ = 2;
            picture_ = "trade-" + goal_.name;
            return kIdle;
        }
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

Buttons Pilot::use(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !map->ring()) {
        failure_ = "no ring menu without a player figure";
        return std::nullopt;
    }
    return use_on(*map, actors::kBoy);
}

// Whoever is down (0 hit points) cannot be helped with an item.
std::uint16_t Pilot::patient(const Goal& heal, const game::Flow& flow) const {
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !map->ring()) return 0;
    const Bytes mem = map->script().mem;
    if (mem[menu::kItemCounts + static_cast<std::size_t>(heal.value)] == 0) return 0;
    for (std::size_t i = 0; i < std::size(kParty); ++i) {
        const int hp = peek_u16(mem, kParty[i] + static_cast<std::size_t>(ActorWord::Hp));
        const auto now = static_cast<std::uint64_t>(flow.ticks());
        const auto& dosed = dosed_[i];
        const bool waits = dosed && now >= *dosed && now - *dosed < kDoseFrames;
        if (hp > 0 && hp < heal.count && !waits) return kParty[i];
    }
    return 0;
}

bool Pilot::needs(const Goal& heal, const game::Flow& flow, bool in_fight) const {
    const ScriptMap* map = map_of(flow.scene());
    return map && (in_fight ? obeys(*map) : in_control(*map)) && patient(heal, flow) != 0;
}

Buttons Pilot::heal(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (patient_ == 0) patient_ = patient(goal_, flow);
    if (patient_ == 0 || !map) return std::nullopt;
    const Buttons held = use_on(*map, patient_);
    if (!held) dosed_[patient_ == kParty[0] ? 0 : 1] = static_cast<std::uint64_t>(flow.ticks());
    return held;
}

// Open the ring with Y, turn to the item, B, turn the pointer of the target choice to the figure, B again.
Buttons Pilot::use_on(const ScriptMap& map, std::uint16_t figure) {
    const int owned = map.script().mem[menu::kItemCounts + static_cast<std::size_t>(goal_.value)];
    if (const Buttons held = tapping()) return held;
    if (phase_ == 0) {
        if (owned == 0) {
            failure_ = "nothing to use: no " + goal_.name;
            return std::nullopt;
        }
        phase_ = 1;
        owned_ = owned;
    }
    constexpr int kGivenUp = 3;  // phase_: the figure is out of the picture, the choice does not offer it
    if (owned < owned_ || phase_ == kGivenUp) {
        if (phase_ == kGivenUp && map.in_ring()) return tap(bits(Pad::Y), 2 * kMenuRest), tapping();
        steady_ = map.in_ring() ? 0 : steady_ + 1;
        return steady_ >= kSteadyFrames ? Buttons{} : Buttons{kIdle};
    }
    const menu::Ring& menu = map.ring()->menu();
    if (!map.in_ring()) {
        tap(bits(Pad::Y), kMenuRest);
    } else if (menu.suspended()) {
        if (map.pointed_at() != 0 && map.pointed_at() != figure) {
            if (++lost_ > kTargetTries) phase_ = kGivenUp;
            tap(bits(Pad::Right), kMenuRest);
            return tapping();
        }
        if (phase_ == 1) {
            phase_ = 2;
            picture_ = "target-" + goal_.name;
            return kIdle;  // the picture before the button
        }
        tap(bits(Pad::B), kMenuRest);
    } else if (menu.active() && turn_to(map, menu::RingKind::Items, static_cast<std::uint16_t>(goal_.value))) {
        tap(bits(Pad::B), kMenuRest);
    }
    return tapping().value_or(kIdle);
}

}  // namespace evermore::autopilot
