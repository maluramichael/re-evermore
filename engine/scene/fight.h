#pragma once
// Angriff und Treffer auf den Figurenblöcken im WRAM-Abbild der Szene. Die Regeln stehen in engine/combat; hier wird
// der Zustand gelesen, die Regel gerufen und das Ergebnis dorthin geschrieben, wo das Spiel es führt (Figurenblöcke,
// Munition $2345, $0EA2). Herleitung: secret-of-evermore-re docs/combat.md.
//
// Der Zufall ist der der Szene ($80859B auf $0133-$013A). Das Original dreht ihn zusätzlich in der Leerlaufschleife
// weiter, so oft die Rechenzeit reicht; das Spiel baut das nicht nach, nur Tests setzen den Stand aus dem Mitschnitt
// (PassSeam, docs/architecture.md).
//
// Die Figur, deren Zug läuft, gibt der Aufrufer als Arbeitsblock; alle anderen Figuren liest und schreibt Fight im
// Abbild. Ein Objekt lebt nur für einen Aufruf oder Durchlauf (wie ControlBlocks).
#include <cstdint>
#include <optional>
#include <string>
#include "core/span.h"

#include "combat/data.h"
#include "combat/rules.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"

namespace evermore {

// Ein Angriff, der Ziele sucht: wer ihn führt, sein Trefferkasten, die Angriffsart (Index in $8FB65F, $0E9C) und bei
// Geschossen ihre Stärke ($0E9E).
struct Blow {
    std::uint16_t attacker = 0;  // Figurenblock im Abbild
    combat::StrikeArea area;
    std::uint16_t kind = 0;
    std::uint16_t power = 0;
};

// Was ein Treffer beim Ziel auslöst: die Reaktion, die der Aufrufer startet, ein Skript der Figur (+$68 Bit 8) und
// neue HP-Zahlen im HUD ($8F911A).
struct Suffered {
    std::uint16_t action = 0;  // Eintrag der Aktionstabelle, 0 = keiner
    std::optional<std::uint16_t> script;
    bool hud = false;
    bool spared = false;  // immortal hat den Tod verhindert
};

// Damage a script gives a figure: defended takes the defence off and rolls like a blow, reacts starts the hit reaction.
struct ScriptDamage {
    std::uint16_t amount = 0;
    bool defended = false, reacts = true, number = true;  // number: it floats over the head
};

// Was der Tod auslöst: die Todesanimation und das Todesskript (+$68 Bit 9, Nummer aus +$66).
struct Death {
    std::uint16_t action = 0;  // 0 = keine
    std::optional<std::uint16_t> script;
    bool down = false;  // Junge oder Hund ist gefallen: ihre Palette lädt die Szene neu ($90CDFF)
    bool boy_level = false, dog_level = false;  // a level gained, with new HP numbers in the HUD ($8F911A)
};

// $143E: nicht 0 und nicht $FFFF: der Junge ist gefallen, der nächste Durchlauf beginnt das Game Over ($8EE41F).
inline constexpr std::size_t kGameOverRequest = 0x143E;

class Fight final : private combat::RandomSource {
public:
    // wram: 128 KiB, $7E0000 bei 0. tables: nullptr ohne die Kampfbänke (Testdaten), dann trifft nichts.
    Fight(evermore::span<std::uint8_t> wram, const SpriteRom& rom, const combat::CombatRom* tables)
        : wram_(wram), rom_(rom), tables_(tables) {}

    // $9082D8: Angriff der Figur in block. Zieht die Munition ab, setzt Blick und +$10 und gibt den Eintrag der
    // Aktionstabelle, den der Aufrufer startet ($908124); 0 = kein Angriff.
    std::uint16_t attack(ActorBlock& block);
    // $8FB597 (Befehl $47): der Hieb der Figur address mit der Lage, die ihr Block jetzt hat.
    Blow aim(std::uint16_t address, const ActorBlock& block, const AnimStrike& box) const;
    // Der Hieb gegen die Ziele; block ist der Arbeitsblock des Angreifers.
    void strike(const Blow& blow, ActorBlock& block);
    // $8FB5A3: blow gegen alle Figuren der Kette; attacker ist der Block des Angreifers (bei Geschossen sein
    // Besitzer). true, wenn der Angriff verbraucht ist (ein Geschoss hat getroffen).
    bool resolve(const Blow& blow, ActorBlock& attacker);
    // $8FC185 für eine Figur mit anstehendem Schaden: HP, Zahl über dem Kopf, Flags und Reaktion.
    // immortal (god mode): Junge und Hund behalten mindestens 1 KP.
    Suffered suffer(std::uint16_t address, ActorBlock& block, bool immortal = false);
    // $8FC0B6, without reaction $8FC103, without number and reaction $8FC0C7: damage from a script, suffer() takes it
    // in the next pass. Unlike a blow it asks for no immunity, has no upper limit, names no attacker and does not wait
    // a pass (kHitDelay).
    void hurt(std::uint16_t target, const ScriptDamage& damage);
    // $919CA6, $8FC068: a spell of this strength; the figure's resistance takes a part off, a blocking figure all of
    // it. Returns the damage as the script counts it.
    std::uint16_t enchant(std::uint16_t target, std::uint16_t strength);
    // $8FC150 nach einem Fehlschlag: Eintrag der Ausweich-Animation, 0 = keine; ohne sie steht "daneben" über ihr.
    std::uint16_t evade(std::uint16_t address, ActorBlock& block);
    // $9084C4 (Befehl $4F bei HP 0): Todesskript, dann für ein Monster Erfahrung, Geld und Beutewurf (mit Beute wird
    // es ansprechbar). Junge und Hund: mit Todesskript tut das Original sonst nichts (das Skript entscheidet, auf Karte
    // 70 heilt es), ohne Skript fallen sie: der Hund bleibt liegen (scene/partner), mit dem Jungen endet das Spiel
    // (kGameOverRequest).
    Death die(std::uint16_t address, ActorBlock& block);
    // $8FBFC0: Stärke eines Hiebs oder Schusses dieser Figur nach ihrer Ladung.
    std::uint16_t power(std::uint16_t address, const ActorBlock& block) const;

    // Zweig ohne Nachbau seit dem letzten Abholen, leer = keiner.
    const std::string& unsupported() const { return unsupported_; }

private:
    std::uint16_t draw(bool carry) override;
    std::uint16_t r16(std::size_t at) const;
    void w16(std::size_t at, std::uint16_t v);
    combat::FighterStats stats(std::uint16_t record) const;
    bool target_of(const Blow& blow, const ActorBlock& attacker, std::uint16_t target) const;
    bool apply(const Blow& blow, ActorBlock& attacker, std::uint16_t target);
    bool roll(const Blow& blow, ActorBlock& attacker, std::uint16_t target);
    void fall(std::uint16_t address, ActorBlock& block, Death& death);
    std::uint16_t reward(const combat::FighterStats& monster, Death& death);
    bool gain(combat::PartyMember who, std::uint32_t reward);
    void enter(std::uint16_t target, const combat::DamageEntry& entry);
    void wound(const Blow& blow, const ActorBlock& attacker, std::uint16_t target, std::uint16_t power, bool sting);
    void practise(bool boy);  // Waffenübung nach einem tödlichen Treffer
    void notice(std::uint16_t attacker, std::uint16_t attacker_record, std::uint16_t target);

    evermore::span<std::uint8_t> wram_;
    const SpriteRom& rom_;
    const combat::CombatRom* tables_;
    std::string unsupported_;
};

}  // namespace evermore
