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
#include <string>
#include "core/span.h"
#include "re/optional.h"

#include "scene/player.h"
#include "sprite/actor_word.h"
#include "sprite/anim.h"
#include "world/path.h"

namespace evermore {

// Karte für die Wegprüfung der Spuren ($8F9EB6).
struct PathContext {
    const CollisionGrid& grid;
    const MovementTables& movement;
    const PathTables& path;
};

class FigureRef {
public:
    // block: Arbeitsblock der Figur address, falls sie gerade ihren Zug macht (Schreibzugriffe gehen dorthin).
    FigureRef(evermore::span<std::uint8_t> wram, std::uint16_t address, ActorBlock* block = nullptr)
        : wram_(wram), address_(address), block_(block) {}
    std::uint16_t address() const { return address_; }
    std::uint16_t get(ActorWord w) const { return word(static_cast<std::size_t>(w)); }
    void set(ActorWord w, std::uint16_t v);
    std::uint16_t word(std::size_t at) const;  // Wort an einem beliebigen Versatz (z. B. +$17)

private:
    evermore::span<std::uint8_t> wram_;
    std::uint16_t address_;
    ActorBlock* block_;
};

class ControlBlocks {
public:
    // path: Karte für die Wegprüfung der Spuren; ohne sie melden die Zweige, die sie brauchen, "ohne Nachbau".
    explicit ControlBlocks(evermore::span<std::uint8_t> wram, const PathContext* path = nullptr)
        : m_(wram), path_(path) {}

    // $8F9866: Bewegungsblock der Figur (+$6C, sonst einer aus der Freiliste, sonst der +$6A-Block einer anderen
    // Figur), neu belegt mit Folge zurückgesetzt; $FFFF, wenn keiner zu haben ist.
    std::uint16_t take_motion(FigureRef& f);
    // $8F9828: Block für +$6A (sonst aus der Freiliste), neu belegt mit Folge zurückgesetzt; $FFFF ohne freien.
    std::uint16_t take_path(FigureRef& f);
    // $8FAA84 (WALK_REL_BYTE $6E, WALK_REL_SUB $6F, WALK_ABS $73): geradewegs nach (x, y). Mit trail (der Ebene am
    // Ziel) $8FAA33 ($6C, $6D, $9D): auf dem gesuchten Weg dorthin. Das Skript slot kann mit WAIT_DEST darauf warten.
    void walk_to(FigureRef& f, std::uint16_t slot, std::uint16_t x, std::uint16_t y,
                 re::optional<std::uint8_t> trail = re::nullopt);
    // $8F98AF: Block aus +$6A frei.
    void release(FigureRef& f);
    // $8FA893: Bewegung (+$6C) beenden; wartet ein Skript darauf ($3C1A), bekommt dessen Slot die Bits.
    void stop_motion(FigureRef& f);
    // Block aus +$6C frei ohne Wecken ($8FB2D5, $8FB3D8).
    void drop_motion(FigureRef& f);
    // $8F98E8: Spur x auf die Zelle der Figur, dann $8FA6D4.
    void reset_follow(FigureRef& f, std::uint16_t x);
    // Merkt x als zuletzt benutzten Block in DP $4E (figure_ram::kDpControl) und gibt ihn zurück.
    std::uint16_t use(std::uint16_t x);
    // $8FA6D4: steht der letzte Punkt der Spur auf dem Ziel $3BF9, Bits 4-5 in $3C12, sonst Bit 4 aus.
    void follow_check(std::uint16_t x);
    // $8FA784: nach einem Schritt der Figur (und nach $8FC279) für jeden ihrer Blöcke.
    void moved(FigureRef& f, std::uint16_t x);
    // $8F9BC6 (+$6C >= 0, aus $8FCCCA): Richtung +$22 und Schrittweite +$64 zum Ziel, +$10 Bit 11.
    void steer(FigureRef& f, std::uint16_t x);
    // $8F9BD5: dasselbe ohne Bit 11: geradewegs (Bit 9), der Spur nach, oder ohne fertigen Weg aufs Ziel zu.
    void follow_trail(FigureRef& f, std::uint16_t x);
    // $8F9D6E: Blick +$22 auf den Punkt (tx, ty), ein Rest unter 16 Pixeln wird die Schrittweite +$64 (am Ziel 0).
    // Gibt den Übertrag zurück, den die Routine hinterlässt (er geht in den Zufallszug $8FDBAB).
    bool face_point(FigureRef& f, std::uint16_t tx, std::uint16_t ty);
    // $8FAB43: ohne fertigen Weg dreht sich die Figur zwischen den Schritten ihrer Animation nach Zufall zum Ziel,
    // sonst bleibt sie stehen.
    void head_open(FigureRef& f, std::uint16_t tx, std::uint16_t ty);
    // $8FA73B: Ziel des Blocks x ist die Figur target (Lage, Zelle, Ebene).
    void aim_at(const FigureRef& target, std::uint16_t x);
    // $8FA75B: Ziel des Blocks x ist der Punkt (tx, ty) auf der Ebene level.
    void aim_point(std::uint16_t x, std::uint16_t tx, std::uint16_t ty, std::uint8_t level);
    // $8FAABC: Länge der Spur bis limit Zellen (waagerecht zählt, senkrecht doppelt). within ist false, wenn sie
    // länger ist; ohne fertigen Weg gilt sie als 0 lang.
    struct TrailLength {
        bool within = true;
        std::uint8_t cells = 0;
    };
    TrailLength trail_length(std::uint16_t x, std::uint8_t limit) const;
    // $8F97C8: ein Block der Reihe nach ($3BC3, Phase $3BC5): die Spur verlängern oder glätten. Das Original macht das
    // in der Rechenzeit, die ein Bild übrig lässt, so oft sie reicht.
    void search_next();
    // WAIT_DEST auf eine Figur ($8CD62D, Zweig >= $2000) für den Slot slot: Bits, auf die er warten soll (Zustand 6),
    // 0 = er gibt nur ab.
    std::uint16_t wait_bits(FigureRef& f, std::uint16_t slot);

    std::string unsupported;  // Ort des ersten Zweigs ohne Nachbau

private:
    std::uint16_t r16(unsigned a) const;
    void w16(unsigned a, std::uint16_t v);
    std::uint16_t claim(FigureRef& f, ActorWord slot, std::uint16_t x, bool from_free);
    void free_block(std::uint16_t x);
    void arrive(FigureRef& f, std::uint16_t x);
    void trail_step(FigureRef& f, std::uint16_t x);
    void note(const char* where);
    void set_low(FigureRef& f, ActorWord w, std::uint8_t v);
    void halt(FigureRef& f);
    void head_along(FigureRef& f, std::uint16_t x);
    PathCell point(unsigned at) const;  // Punkt ab $3BC9 + at
    PathWalker walker(std::uint16_t holder) const;
    // Wegsuche (trail_search.cpp)
    void extend(FigureRef& f, std::uint16_t x);
    void greedy(FigureRef& f, std::uint16_t x);
    void follow_wall(FigureRef& f, std::uint16_t x, PathCell at);
    void append(std::uint16_t& end, const PathCell& at);
    void commit(std::uint16_t x, std::uint16_t end);
    void drop_point(std::uint16_t x, std::uint16_t at);
    void insert_point(std::uint16_t x, std::uint16_t at);
    std::uint16_t leg(unsigned from, unsigned to) const;
    void smooth_setup(std::uint16_t x);
    bool load_legs(std::uint16_t x, std::uint16_t at);
    void smooth(FigureRef& f, std::uint16_t x);
    bool smooth_middle(FigureRef& f, std::uint16_t x);
    bool smooth_first(std::uint16_t x, std::uint16_t holder);

    evermore::span<std::uint8_t> m_;
    const PathContext* path_ = nullptr;
};

// Eine Figur mit Ziel (+$24) im Kampf, in (dx, dy) von ihr aus: nachladen ($8FDB76), in Linie angreifen ($8FD97B,
// $8FD9F5), sonst näher heran ($8FDA17). Gegner (scene/monster.cpp) und der Hund ($8FD087) teilen das.
struct Engagement {
    std::uint16_t dx = 0, dy = 0;
    bool charged = false;
};
void engage_target(FieldActors& actors, std::uint16_t actor, ActorBlock& block, ControlBlocks& control,
                   const Engagement& e);

// Steuerer für den Figurendurchlauf (FieldActors::set_steering) aus den Steuerblöcken, samt der Steuerung des Hundes
// als Begleiter ($8FD03D, scene/partner.cpp) und der Gegner ($8FD2F5, scene/monster.cpp).
class ScriptSteering final : public ActorSteering {
public:
    void steer(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) override;
    void moved(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) override;
    void partner(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) override;
    // Die Gegnerlogik (scene/monster.cpp).
    void enemy(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint8_t type,
               std::uint8_t opcode) override;
};

}  // namespace evermore
