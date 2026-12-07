// Angriff und Treffer im Figurendurchlauf (scene/player.h): was die Figurenschleife $8FAF5F vor der Steuerung mit
// anstehenden Treffern macht und was die Animationsbefehle $47, $4C, $2E und $54 an Figuren und Effektliste
// auslösen. Regeln: engine/combat, Zustand: scene/fight und scene/effects.
#include "scene/effects.h"
#include "scene/player.h"

namespace evermore {
namespace {
constexpr std::uint32_t kActionTable = 0xC40000;  // Einträge der Aktionsskripte
}

void FieldActors::attack(std::uint16_t address, ActorBlock& b) {
    if (address != current_ || wram_.empty()) return;
    Fight f = fight();
    if (const std::uint16_t action = f.attack(b)) start_action(b, action);
}

// $8FAFD8-$8FAFEE: anstehender Schaden ($8FC185), dann ein Fehlschlag ($8FC150).
void FieldActors::hit_reactions(std::uint16_t address, ActorBlock& b) {
    Fight f = fight();
    if (b.get(ActorWord::Flags) & combat::kHitPending)
        if (const std::uint16_t action = f.suffer(address, b)) start_action(b, action);
    if (b.get(ActorWord::Flags) & combat::kHitMissed)
        if (const std::uint16_t action = f.evade(b)) start_action(b, action);
    if (!f.unsupported().empty()) note(f.unsupported());
}

// $908597: die Todesanimation startet ohne Richtungswahl ($908139) und läuft im selben Takt weiter.
bool FieldActors::die(ActorBlock& block) {
    Fight f = fight();
    const std::uint16_t entry = f.die(current_, block);
    if (!f.unsupported().empty()) note(f.unsupported());
    if (entry == 0) return false;
    const std::uint32_t script =
        rom_.word(kActionTable + entry) | static_cast<std::uint32_t>(rom_.byte(kActionTable + entry + 2u)) << 16;
    if (script == (static_cast<std::uint32_t>(block.script() & 0xFF0000) | block.get(ActorWord::AnimLoop)))
        return false;
    block.start_script(script);
    return true;
}

bool FieldActors::strike(ActorBlock& attacker, const AnimStrike& box) {
    Fight f = fight();
    f.strike(current_, attacker, box);
    if (!f.unsupported().empty()) note(f.unsupported());
    return true;
}

bool FieldActors::launch(ActorBlock& owner, const AnimLaunch& shot) {
    const combat::CombatRom* tables = combat_rom();
    if (!tables) return false;
    std::string unsupported;
    launch_projectile(wram_, rom_, *tables, fight(), current_, owner, shot, unsupported);
    if (!unsupported.empty()) note(unsupported);
    return true;
}

bool FieldActors::sound(std::uint16_t command) {
    sounds_.push_back(command);
    return true;
}

std::optional<std::uint16_t> FieldActors::partner_word(std::uint16_t partner, ActorWord field) {
    const std::size_t at = partner + static_cast<std::size_t>(field);
    if (at + 1 >= wram_.size()) return std::nullopt;
    return r16(at);
}

}  // namespace evermore
