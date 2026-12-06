#pragma once
// Steuerblöcke der Figuren ($3BC9 + X, sechs Blöcke zu $59 Byte, Freiliste $3BC7, Halter $3C14 + X): die Lenkung durch
// Skripte (WALK-Befehle über $8FAA84: Ziel $3C1C/$3C1E, mit Bit 9 in $3C12 geradewegs dorthin) und die Spur, der ein
// Begleiter folgt (+$98: Punkte zu 3 Byte, Zelle x, Zelle y, Ebene, ab $3BC9 + X bis zum Ende $3BFF + X). Eine Figur
// hält ihre Blöcke in +$6A, +$6C und (Junge und Hund) +$98. Nachgebaut aus $8F9866-$8FA8BC (Adressen an den
// Funktionen); Zweige ohne Nachbau stehen danach in unsupported, die Szene hält ihre VM an, statt zu raten.
// Herleitung: secret-of-evermore-re docs/movement.md, Abschnitt "Control blocks".
//
// Zustand liegt im WRAM-Abbild der Szene. Während ihres Zugs im Figurendurchlauf stehen die Felder einer Figur in
// einem Arbeitsblock (scene/player), sonst im Abbild: FigureRef fasst beides.
#include <cstdint>
#include <span>
#include <string>

#include "scene/player.h"
#include "sprite/actor_word.h"
#include "sprite/anim.h"

namespace evermore {

class FigureRef {
public:
    // block: Arbeitsblock der Figur address, falls sie gerade ihren Zug macht (Schreibzugriffe gehen dorthin).
    FigureRef(std::span<std::uint8_t> wram, std::uint16_t address, ActorBlock* block = nullptr)
        : wram_(wram), address_(address), block_(block) {}
    std::uint16_t address() const { return address_; }
    std::uint16_t get(ActorWord w) const { return word(static_cast<std::size_t>(w)); }
    void set(ActorWord w, std::uint16_t v);
    std::uint16_t word(std::size_t at) const;  // Wort an einem beliebigen Versatz (z. B. +$17)

private:
    std::span<std::uint8_t> wram_;
    std::uint16_t address_;
    ActorBlock* block_;
};

class ControlBlocks {
public:
    explicit ControlBlocks(std::span<std::uint8_t> wram) : m_(wram) {}

    // $8F9866: Bewegungsblock der Figur (+$6C, sonst einer aus der Freiliste, sonst der +$6A-Block einer anderen
    // Figur), neu belegt mit Folge zurückgesetzt; $FFFF, wenn keiner zu haben ist.
    std::uint16_t take_motion(FigureRef& f);
    // $8F9828: Block für +$6A (sonst aus der Freiliste), neu belegt mit Folge zurückgesetzt; $FFFF ohne freien.
    std::uint16_t take_path(FigureRef& f);
    // $8FAA84 (WALK_REL_BYTE $6E, WALK_REL_SUB $6F, WALK_ABS $73): geradewegs nach (x, y); das Skript slot kann mit
    // WAIT_DEST darauf warten.
    void walk_to(FigureRef& f, std::uint16_t slot, std::uint16_t x, std::uint16_t y);
    // $8F98AF: Block aus +$6A frei.
    void release(FigureRef& f);
    // $8FA893: Bewegung (+$6C) beenden; wartet ein Skript darauf ($3C1A), bekommt dessen Slot die Bits.
    void stop_motion(FigureRef& f);
    // Block aus +$6C frei ohne Wecken ($8FB2D5, $8FB3D8).
    void drop_motion(FigureRef& f);
    // $8F98E8: Spur x auf die Zelle der Figur, dann $8FA6D4.
    void reset_follow(FigureRef& f, std::uint16_t x);
    // $8FA6D4: steht der letzte Punkt der Spur auf dem Ziel $3BF9, Bits 4-5 in $3C12, sonst Bit 4 aus.
    void follow_check(std::uint16_t x);
    // $8FA784: nach einem Schritt der Figur (und nach $8FC279) für jeden ihrer Blöcke.
    void moved(FigureRef& f, std::uint16_t x);
    // $8F9BC6 (+$6C >= 0, aus $8FCCCA): Richtung +$22 und Schrittweite +$64 zum Ziel.
    void steer(FigureRef& f, std::uint16_t x);
    // WAIT_DEST auf eine Figur ($8CD62D, Zweig >= $2000) für den Slot slot: Bits, auf die er warten soll (Zustand 6),
    // 0 = er gibt nur ab.
    std::uint16_t wait_bits(FigureRef& f, std::uint16_t slot);

    std::string unsupported;  // Ort des ersten Zweigs ohne Nachbau

private:
    std::uint16_t r16(unsigned a) const;
    void w16(unsigned a, std::uint16_t v);
    std::uint16_t claim(FigureRef& f, ActorWord slot, std::uint16_t x, bool from_free);
    void free_block(std::uint16_t x);
    void aim(FigureRef& f, std::uint16_t tx, std::uint16_t ty);
    void arrive(FigureRef& f, std::uint16_t x);
    void drop_first(std::uint16_t x);
    void trail_step(FigureRef& f, std::uint16_t x);
    void note(const char* where);

    std::span<std::uint8_t> m_;
};

// Steuerer für den Figurendurchlauf (FieldActors::set_steering) aus den Steuerblöcken; die Partner-Steuerung
// ($8FCFFB) fehlt und meldet sich als Zweig ohne Nachbau.
class ScriptSteering final : public ActorSteering {
public:
    void steer(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) override;
    void moved(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) override;
    void partner(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) override;
};

}  // namespace evermore
