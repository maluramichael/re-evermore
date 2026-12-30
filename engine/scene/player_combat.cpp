// Angriff und Treffer im Figurendurchlauf (scene/player.h): was die Figurenschleife $8FAF5F vor der Steuerung mit
// anstehenden Treffern macht und was die Animationsbefehle $47, $4C, $2E und $54 an Figuren und Effektliste
// auslösen. Regeln: engine/combat, Zustand: scene/fight und scene/effects.
#include "scene/effects.h"
#include "scene/player.h"
#include "script/memory.h"

namespace evermore {

void FieldActors::attack(std::uint16_t address, ActorBlock& b) {
    if (address != current_ || wram_.empty()) return;
    Fight f = fight();
    if (const std::uint16_t action = f.attack(b)) start_action(b, action);
}

// $8FAFD8-$8FAFEE: anstehender Schaden ($8FC185), dann ein Fehlschlag ($8FC150).
void FieldActors::hit_reactions(std::uint16_t address, ActorBlock& b) {
    Fight f = fight();
    if (b.get(ActorWord::Flags) & combat::kHitPending) {
        const Suffered hit = f.suffer(address, b, god_mode);
        spared_ += hit.spared;
        if (hit.script) events_.push_back({FieldEvent::Kind::Struck, *hit.script, address});
        if (hit.hud) events_.push_back({FieldEvent::Kind::HudHp, 0, address});
        if (hit.action) start_action(b, hit.action);
    }
    if (b.get(ActorWord::Flags) & combat::kHitMissed)
        if (const std::uint16_t action = f.evade(address, b)) start_action(b, action);
    if (!f.unsupported().empty()) note(f.unsupported());
}

// $908597: die Todesanimation startet ohne Richtungswahl ($908139) und läuft im selben Takt weiter.
bool FieldActors::die(ActorBlock& block) {
    Fight f = fight();
    const Death death = f.die(current_, block);
    if (!f.unsupported().empty()) note(f.unsupported());
    if (death.script) defer({FieldEvent::Kind::Death, *death.script, current_});
    if (death.down) defer({FieldEvent::Kind::Down, 0, current_});
    if (death.boy_level) defer({FieldEvent::Kind::HudHp, 0, script::kBoyEntity});
    if (death.dog_level) defer({FieldEvent::Kind::HudHp, 0, script::kDogEntity});
    return death.action != 0 && block.switch_script(action_script(rom_, death.action));
}

// $9083D8-$9083F2 (Befehl $53 bei HP 0): ein Todesskript, das noch aussteht, und ein Monster geht aus der Kette.
bool FieldActors::gone(ActorBlock& block, bool script, bool monster) {
    if (script) defer({FieldEvent::Kind::Death, block.get(ActorWord::NpcScript), current_});
    if (monster) defer({FieldEvent::Kind::Removed, 0, current_});
    return true;
}

// Wie die übrigen Wirkungen eines Takts erst, wenn er ganz übernommen ist.
void FieldActors::defer(const FieldEvent& event) {
    pending_effects_.emplace_back([this, event](ActorBlock&) { events_.push_back(event); });
}

// $47, $4C und $2E wirken außerhalb der Figur: gemerkt mit der Lage zum Zeitpunkt des Befehls, ausgeführt von
// finish_effects. Im Original wirken sie mitten im Takt.
bool FieldActors::strike(ActorBlock& attacker, const AnimStrike& box) {
    const Blow blow = fight().aim(current_, attacker, box);
    pending_effects_.emplace_back([this, blow](ActorBlock& b) {
        Fight f = fight();
        f.strike(blow, b);
        if (!f.unsupported().empty()) note(f.unsupported());
    });
    return true;
}

bool FieldActors::launch(ActorBlock& owner, const AnimLaunch& shot) {
    if (!combat_rom()) return false;
    pending_effects_.emplace_back([this, from = owner, shot](ActorBlock&) {
        std::string unsupported;
        launch_projectile(wram_, rom_, *combat_rom(), fight(), current_, from, shot, unsupported);
        if (!unsupported.empty()) note(unsupported);
    });
    return true;
}

bool FieldActors::sound(std::uint16_t command) {
    pending_effects_.emplace_back([this, command](ActorBlock&) { sounds_.push_back({command}); });
    return true;
}

bool FieldActors::sound_params(std::uint16_t value) {
    pending_effects_.emplace_back([this, value](ActorBlock&) { sounds_.push_back({value, true}); });
    return true;
}

// $8FB885: Hat die Metasprite oben die Art 6, beschreibt sie dahinter einen Kasten (x, y mit Vorzeichen, Breite,
// Höhe). Die Aktion läuft weiter, solange keine der vier Zellen, eine innerhalb seiner Ränder, die Grundart 1 hat
// (Kollisionswort Bits 8-11); sonst Klang $2C und Standbild ($90828E).
std::optional<bool> FieldActors::end_on_ground(ActorBlock& block) {
    constexpr std::uint8_t kBoxKind = 6;
    constexpr std::uint16_t kGroundMask = 0x0F00, kGroundEnds = 0x0100;
    constexpr std::uint32_t kLandSound = 0x8C872C;  // $8C:8700 + $2C
    if (!grid_) return std::nullopt;
    const std::uint32_t body = block.body();
    if ((body >> 8) == 0 || rom_.byte(body + 1) != kBoxKind) return false;
    const auto offset = [this, body](std::uint32_t at) { return static_cast<std::int8_t>(rom_.byte(body + at)); };
    const auto cell = [](std::uint16_t pixel, int step) { return ((pixel & 0x07F0) >> 4) + step; };
    const auto left = static_cast<std::uint16_t>(block.x() + offset(2));
    const auto top = static_cast<std::uint16_t>(block.y() + offset(3));
    const auto right = static_cast<std::uint16_t>(left + rom_.byte(body + 4));
    const auto bottom = static_cast<std::uint16_t>(top + rom_.byte(body + 5));
    bool ends = false;
    for (const int col : {cell(left, 1), cell(right, -1)})
        for (const int row : {cell(top, 1), cell(bottom, -1)})
            ends = ends || (grid_->attribute_at(col * 16, row * 16) & kGroundMask) == kGroundEnds;
    if (!ends) return false;
    if (const std::uint16_t command = rom_.word(kLandSound); !negative16(command)) sound(command);
    stand(block);
    return true;
}

void FieldActors::finish_effects(bool complete, ActorBlock& b) {
    if (complete)
        for (const auto& effect : pending_effects_) effect(b);
    pending_effects_.clear();
}

std::optional<std::uint16_t> FieldActors::partner_word(std::uint16_t partner, ActorWord field) {
    const std::size_t at = partner + static_cast<std::size_t>(field);
    if (at + 1 >= wram_.size()) return std::nullopt;
    return r16(at);
}

}  // namespace evermore
