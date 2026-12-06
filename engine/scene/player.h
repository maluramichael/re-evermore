#pragma once
// Figuren einer Karte mit Spielerfigur: ein Bild der Figurenschleife $8FAF5F (Bildtakt $0F38, je Figur Zellwort,
// Höhe, Zeitzähler, Steuerung $8FCBB3 und Animationstakt $9080D2 mit der Bewegung über $8FAD02), danach die
// Trittauslöser ($8FB01E) und die Kamera ($909E98). Herleitung mit Adressen: secret-of-evermore-re
// docs/movement.md. Nachgebaut ist, was die erste spielbare Karte (Karte 70) bis zum Behälter braucht: die
// Spielerfigur mit Steuerkreuz, Laufknopf und B (Ansprechen, Knopfauslöser), Figuren gegen Figuren, Nebenfiguren,
// die ihr Stehskript halten. Zweige ohne Nachbau (Gegnerlogik, getragene Figuren, Angriff, Effektliste $6387) zählt
// unsupported(); die Figur bleibt dort, wie sie ist.
//
// Zustand mit Bedeutung: die Figurenblöcke (ActorBlock wie im WRAM, weil Animationsskripte beliebige Felder setzen),
// Kamera, Bildtakt, Tastenstand und die Einstellungen der Karte. Daraus macht scene/player_snes OAM und Sprite-VRAM.
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "scene/pad.h"
#include "sprite/actor.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "world/movement.h"

namespace evermore {

// Was die Figuren in einem Bild an Ablauf auslösen; Skripte startet die Szene ($8CD241, $8CD232).
struct FieldEvent {
    enum class Kind : std::uint8_t {
        Step,    // Trittauslöser unter der Spielerfigur ($8FAC62)
        Button,  // B vor einer Zelle mit Bit 15 ($8FAC35)
        Talk,    // B vor einer Figur mit +$68 Bit 6 ($8FAB9E, $8CD232)
        Ring,    // Y bzw. X: Ringmenü des Jungen bzw. des Hundes ($05A7, $05A9)
    };
    Kind kind = Kind::Step;
    std::uint16_t script = 0;  // Skriptnummer aus der Auslöserliste, bei Talk/Ring die Figur
    std::uint16_t actor = 0;   // auslösende Figur (WRAM-Platz)
};

// HUD-Figur unten links ($8FC5DD): Metasprite und Bildschirmlage, direkt gezeichnet vor der Anzeigeliste.
struct HudFigure {
    bool visible = false;
    std::uint32_t metasprite = 0;
    std::uint16_t x = 0, y = 0;
    std::uint8_t attr = 0;
};

class FieldActors;

// Steuerer außer den Tasten: Skripte (WALK_REL $8FAA33/$8FAA84, WAIT_DEST) und die Hundefolge ($8F98E8, $8FA6D4)
// lenken Figuren über Steuerblöcke im WRAM ($3BC9 + X, Index in +$6A, +$6C, +$98; z. B. Flags $3C12+X, Ziel
// $3C1C/$3C1E+X). FieldActors ruft sie an den Stellen des Originals; Schritt, Teilpixel, Kollision und Anstoßen
// bleiben die gemeinsame Bewegung (Animationsskript mit Opcode $42 über $8FAD02). Ankommen und Warten darauf
// (WAIT_DEST) führt der Steuerer in seinen Steuerblöcken.
class ActorSteering {
public:
    virtual ~ActorSteering() = default;
    // $8F9BC6 (+$6C >= 0, aus $8FCCCA): Richtung +$22 zum Ziel setzen (das Original setzt dabei +$10 Bit 11).
    // Danach wählt FieldActors wie $8FCCD2: +$14 Bit 11 rennen ($908279), sonst gehen ($90824B).
    virtual void steer(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) = 0;
    // $8FA784: nach jedem übernommenen Schritt ($8FC2DF) für jeden Steuerblock in +$6A, +$6C und (ab $4E89) +$98.
    virtual void moved(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) = 0;
    // $8FCFFB: der nicht gesteuerte Junge bzw. Hund (Typ 4) mit Steuerblock +$98, die ganze Steuerung (Folgen);
    // er startet seine Skripte selbst über walk/run/stand/start_action.
    virtual void partner(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) = 0;
};

class FieldActors final : private AnimMotion {
public:
    explicit FieldActors(std::span<const std::uint8_t> rom);
    // Steuerer für Skripte und Hundefolge (nullptr: diese Zweige zählen unsupported()). FieldActors besitzt ihn nicht:
    // er muss so lange leben wie FieldActors und jede Kopie davon (Szenen-Schnappschüsse kopieren den Zeiger mit),
    // oder vorher mit set_steering(nullptr) abgemeldet werden.
    void set_steering(ActorSteering* steering) { steering_ = steering; }
    ActorBlock* find(std::uint16_t address);
    // Skripte der Figur wie das Original sie startet: gehen $90824B, rennen ohne Ladeprüfung $908279, stehen
    // $90828E, ein Eintrag der Aktionstabelle $908124. Für Steuerer.
    void walk(ActorBlock& b);
    void run_script(ActorBlock& b);
    void stand(ActorBlock& b);
    void start_action(ActorBlock& b, std::uint16_t entry);
    // Einstieg mitten im Spiel aus einem WRAM-Abzug (128 KB, $7E0000 bei 0): Figurenkette ab $3DDF, Tastenstand,
    // Bildtakt, Zufall, Kamera und die Einstellungen der Karte. Wirft bei zu kurzem Abzug.
    void restore_from_wram(std::span<const std::uint8_t> wram);

    // Ein Bild: held wie $4218 (Bits wie Pad), grid die Karte mit ihren Kollisionswörtern. Danach stehen Figuren,
    // Kamera und Ereignisse dieses Bildes fest.
    void tick(std::uint16_t held, const CollisionGrid& grid);

    struct Entity {
        std::uint16_t address = 0;  // WRAM-Platz (die Logik unterscheidet Figuren danach)
        ActorBlock block;
    };
    const std::vector<Entity>& entities() const { return chain_; }
    const ActorBlock* find(std::uint16_t address) const;
    std::uint16_t controlled() const { return controlled_; }  // $0F44, 0 = keine Spielerfigur
    std::uint8_t phase() const { return phase_; }

    std::uint16_t camera_x() const { return view_x_; }          // $59
    std::uint16_t camera_y() const { return view_y_; }          // $5B
    std::uint16_t camera_frac() const { return camera_.frac; }  // $0F3A, auch Grundwert der Parallaxe (Field)
    std::vector<Actor> actors() const;                          // Figuren in Kettenfolge für die Anzeigeliste
    ActorView view() const;
    HudFigure hud_figure() const;
    const std::vector<FieldEvent>& events() const { return events_; }
    int unsupported() const { return unsupported_; }

private:
    void step(ActorBlock& block, std::int8_t operand) override;
    void stop(ActorBlock& block) override;

    void prelude(ActorBlock& b);
    void control(Entity& e);
    void charge_partner(std::uint16_t address);
    void player_input(ActorBlock& b);
    enum class BPress : std::uint8_t { Idle, Continue, Direction, Done };
    BPress press_b(ActorBlock& b);
    void directions(ActorBlock& b);
    void idle(ActorBlock& b);
    bool talk_search(const ActorBlock& b);
    void button_trigger(const ActorBlock& b);
    void step_trigger(const ActorBlock& b);
    bool find_trigger(std::uint32_t list, int bytes, int x, int y, std::uint16_t& script) const;
    void run(ActorBlock& b);
    void do_move(ActorBlock& b, int distance, int facing);
    bool actor_free(const ActorBlock& self, int x, int y, std::uint16_t level);
    std::uint16_t record(std::uint16_t stats, int offset) const;
    std::uint16_t rng(bool carry_in, bool& carry_out);
    void follow_camera();

    SpriteRom rom_;
    MovementTables tables_;
    const CollisionGrid* grid_ = nullptr;  // nur während tick()
    std::uint16_t current_ = 0;            // $4C: Figur in Arbeit

    std::vector<Entity> chain_;
    std::uint16_t controlled_ = 0;                  // $0F44
    std::uint8_t phase_ = 0;                        // $0F38
    PadLatch pad_;                                  // $0104 und $0EC8
    std::array<std::uint16_t, 4> rng_{};            // $0133-$0139
    std::array<std::uint8_t, 0x2000> stats_ram_{};  // Charakterblöcke im WRAM ($0A26 Junge), Stand beim Einstieg

    // Spielerfigur: Laufknopf $0B23, Angriffsknopf $0B25, Laufen erlaubt ($2262 Bit 1), Angriff gesperrt ($23BF),
    // Ladestand ($0A52 Höchstwert, $0A54 Tempo; $0A9C/$0A9E Hund), Partnertabellen ($0B0B, $0B0F), Hund da ($4F61).
    std::uint16_t run_button_ = 0, attack_button_ = 0, run_flags_ = 0, attack_lock_ = 0;
    std::uint16_t charge_max_ = 0, charge_rate_ = 0, dog_charge_rate_ = 0, boy_level_ = 0, dog_level_ = 0;
    std::uint16_t dog_present_ = 0;
    // Wartezeit bis zur Ruheanimation ($1466), ihre Skripte ($1462, $1464) und die Wahl ($1468).
    std::uint16_t idle_timer_ = 0, idle_a_ = 0, idle_b_ = 0, idle_pick_ = 0;
    std::uint16_t saved_idle_ = 0;                 // DP $10: $1466 vor dem Neuwürfeln
    std::uint16_t old_state_ = 0, old_flags_ = 0;  // $0EB8, $0EBA

    MoveBounds bounds_;
    // Auslöserlisten der Karte (24-Bit-Zeiger und Länge in Byte, $1066/$1064 Tritt, $106B/$1069 Knopf), Zellversatz
    // ($0F88, $0F8A) und zuletzt betretener Trittauslöser ($2429).
    std::uint32_t step_list_ = 0, button_list_ = 0;
    int step_bytes_ = 0, button_bytes_ = 0, trigger_dx_ = 0, trigger_dy_ = 0;
    std::uint16_t last_step_ = 0xFFFF;

    CameraRules camera_rules_;
    CameraFollow camera_;
    std::uint16_t second_target_ = 0;  // $143C
    std::uint16_t view_x_ = 0, view_y_ = 0;

    // Anzeige: $23C1, $23C5, $241F, BG1-Lage ($010E/$0110), HUD-Figur ($0B77, $0B29, $2261, $011E) und die
    // HUD-Plätze im WRAM (Spalte, Zeile über +$8E).
    ActorView view_base_;
    std::uint16_t prio_flag_ = 0, hud_on_ = 0, hud_flags_ = 0, party_flags_ = 0, bg3_scroll_ = 0;

    std::vector<FieldEvent> events_;
    int unsupported_ = 0;
    ActorSteering* steering_ = nullptr;
    std::vector<std::uint16_t> pending_moved_;  // Steuerblöcke des laufenden Takts für ActorSteering::moved
};

}  // namespace evermore
