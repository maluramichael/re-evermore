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
#include <span>
#include <string>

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

class Fight final : private combat::RandomSource {
public:
    // wram: 128 KiB, $7E0000 bei 0. tables: nullptr ohne die Kampfbänke (Testdaten), dann trifft nichts.
    Fight(std::span<std::uint8_t> wram, const SpriteRom& rom, const combat::CombatRom* tables)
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
    // $8FC185 für eine Figur mit anstehendem Schaden: HP, Flags und Reaktion. Gibt den Eintrag der Reaktion, die der
    // Aufrufer startet, 0 = keine.
    std::uint16_t suffer(std::uint16_t address, ActorBlock& block);
    // $8FC150 nach einem Fehlschlag: Eintrag der Ausweich-Animation, 0 = keine.
    std::uint16_t evade(ActorBlock& block);
    // $9084C4 (Befehl $4F bei HP 0) für ein Monster: Beutewurf, mit Beute wird es ansprechbar. Gibt den Eintrag der
    // Todesanimation, 0 = keine. Todesskript, Erfahrung und Geld fehlen; Junge und Hund sterben ohne Nachbau.
    std::uint16_t die(std::uint16_t address, ActorBlock& block);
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
    void wound(const Blow& blow, const ActorBlock& attacker, std::uint16_t target, std::uint16_t power);
    void notice(std::uint16_t attacker, std::uint16_t attacker_record, std::uint16_t target);

    std::span<std::uint8_t> wram_;
    const SpriteRom& rom_;
    const combat::CombatRom* tables_;
    std::string unsupported_;
};

}  // namespace evermore
