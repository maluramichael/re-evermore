#pragma once
// Figuren einer Karte mit Spielerfigur: ein Bild der Figurenschleife $8FAF5F (Bildtakt $0F38, je Figur Zellwort,
// Höhe, Zeitzähler, Steuerung $8FCBB3 und Animationstakt $9080D2 mit der Bewegung über $8FAD02), danach die
// Trittauslöser ($8FB01E) und die Kamera ($909E98). Herleitung mit Adressen: secret-of-evermore-re
// docs/movement.md. Nachgebaut ist, was die erste spielbare Karte (Karte 70) bis zum Behälter braucht: die
// Spielerfigur mit Steuerkreuz, Laufknopf und B (Ansprechen, Knopfauslöser, Angriff), Figuren gegen Figuren,
// Nebenfiguren, die ihr Stehskript halten, die Gegner (scene/monster), Treffer und Reaktion (scene/fight) und
// Geschosse (scene/effects). Zweige ohne Nachbau (getragene Figuren, Schadenszahlen, Tod) zählt unsupported(); die
// Figur bleibt dort, wie sie ist.
//
// Zustand mit Bedeutung liegt im WRAM-Abbild der Szene (128 KB, $7E0000 bei 0; im Vorspann der Speicher der
// Skript-VM, sonst ein eigenes Abbild der Kartenszene): Figurenblöcke, Kamera, Bildtakt, Tastenstand, Zufall und die
// Einstellungen der Karte, gelesen dort, wo das Spiel sie liest. FieldActors hält ROM-Tabellen, den Steuerer, die
// Ereignisse und Palettenbitten des letzten Durchlaufs, Zähler und Ort der Zweige ohne Nachbau, einen Fehler (danach
// steht es still) und nur während eines Aufrufs Abbild, Karte, Tastenstand, Figur in Arbeit und Merkwerte. Das Abbild
// kommt mit jedem Aufruf, damit Kopien der Szene (Schnappschüsse) ihr eigenes behalten. Daraus macht
// scene/player_snes OAM und Sprite-VRAM. Kein Aufruf wirft: eine kaputte Figurenkette hält an wie eine VM.
#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "core/span.h"

#include "combat/data.h"
#include "core/bytes.h"
#include "scene/fight.h"
#include "scene/pad.h"
#include "sprite/actor.h"
#include "sprite/anim.h"
#include "sprite/segments.h"
#include "sprite/sprite_rom.h"
#include "world/movement.h"
#include "world/path.h"

namespace evermore {

// Klang einer Animation: Kommandowort für $8C8662, oder mit params der Wert für Kommando $30 davor.
struct AnimSound {
    std::uint16_t value = 0;
    bool params = false;
    bool operator==(const AnimSound& o) const { return value == o.value && params == o.params; }
    bool operator!=(const AnimSound& o) const { return !(*this == o); }
};

// Was die Figuren in einem Bild an Ablauf auslösen; Skripte startet die Szene ($8CD241, $8CD232).
struct FieldEvent {
    enum class Kind : std::uint8_t {
        Step,     // Trittauslöser unter der Spielerfigur ($8FAC62)
        Button,   // B vor einer Zelle mit Bit 15 ($8FAC35)
        Talk,     // B vor einer Figur mit +$68 Bit 6 ($8FAB9E, $8CD232)
        Ring,     // Y bzw. X: Ringmenü des Jungen bzw. des Hundes ($05A7, $05A9)
        Struck,   // Treffer-Skript der Figur ($8FC1B0, $8CD232)
        Death,    // Todesskript der Figur ($9084D7, $8CD232)
        Removed,  // ein besiegtes Monster geht aus der Kette ($8FB28F)
        HudHp,    // die HP der Figur haben sich geändert ($8F911A)
        Down,     // Junge oder Hund ist gefallen: Palette der Figur neu ($90CDFF)
    };
    Kind kind = Kind::Step;
    std::uint16_t script = 0;  // Skriptnummer (Auslöserliste bzw. +$66), bei Talk/Ring die Figur
    std::uint16_t actor = 0;   // auslösende bzw. betroffene Figur (WRAM-Platz)
};

// HUD-Figur unten ($8FC5DD Junge links, $8FC619 Hund rechts): Metasprite und Bildschirmlage, direkt gezeichnet vor
// der Anzeigeliste.
struct HudFigure {
    bool visible = false;
    std::uint32_t metasprite = 0;
    std::uint16_t x = 0, y = 0;
    std::uint8_t attr = 0;
};

// Metasprites of the four coins in the order of the money at $0AC6, from the animation script $CA5D8C.
inline constexpr std::array<std::uint32_t, 4> kCoinSprites = {0xD146CA, 0xD146D1, 0xD146D8, 0xD146DF};
inline constexpr std::uint16_t kCoinPalette = 0xAAD0;                   // $8CEA20, $8E9FDD
inline constexpr std::uint16_t kPurseCoinX = 0x60, kPurseCoinY = 0xA2;  // beside the purse ($908D6C)

class FieldActors;
struct PathContext;  // scene/steering.h

// Steuertypen der Gegner (Charakterblock +$03 als Versatz in der Sprungtabelle $8FCB75).
inline constexpr std::uint8_t kEnemyWalker = 0x00;     // $8FD2F5: läuft und greift an (Guardbots)
inline constexpr std::uint8_t kEnemyRooted = 0x08;     // $8FD6A5: festgewachsen, greift in Reichweite an
inline constexpr std::uint8_t kEnemyFlyer = 0x0C;      // $8FD4A5: schwebt, sonst wie $8FD2F5
inline constexpr std::uint8_t kEnemyCommanded = 0x0A;  // $8FD718: Figur auf Befehl (Dorf)
inline constexpr std::uint8_t kEnemyTarSkull = 0x0E;   // $8FD6BF: stands in the tar, strikes with its long neck

// Steuerer außer den Tasten: Skripte (WALK_REL $8FAA33/$8FAA84, WAIT_DEST) und die Hundefolge ($8F98E8, $8FA6D4)
// lenken Figuren über Steuerblöcke im WRAM ($3BC9 + X, Index in +$6A, +$6C, +$98; z. B. Flags $3C12+X, Ziel
// $3C1C/$3C1E+X). FieldActors ruft sie an den Stellen des Originals; Schritt, Teilpixel, Kollision und Anstoßen
// bleiben die gemeinsame Bewegung (Animationsskript mit Opcode $42 über $8FAD02). Ankommen und Warten darauf
// (WAIT_DEST) führt der Steuerer in seinen Steuerblöcken. block ist der Block der Figur in Arbeit (er geht am Ende
// ihres Zugs ins Abbild); das Abbild selbst gibt FieldActors::wram().
class ActorSteering {
public:
    virtual ~ActorSteering() = default;
    // $8F9BC6 (+$6C >= 0, aus $8FCCCA): Richtung +$22 zum Ziel setzen (das Original setzt dabei +$10 Bit 11).
    // Danach wählt FieldActors wie $8FCCD2: +$14 Bit 11 rennen ($908279), sonst gehen ($90824B).
    virtual void steer(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) = 0;
    // $8FA784: nach jedem übernommenen Schritt ($8FC2DF) für jeden Steuerblock in +$6A, +$6C und (ab $4E89) +$98.
    virtual void moved(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) = 0;
    // $8FD03D: der nicht gesteuerte Hund (Typ 6) mit Steuerblock +$98, die ganze Steuerung (Folgen, Ruhen); er
    // startet seine Skripte selbst über walk/run_script/start_action.
    virtual void partner(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) = 0;
    // Die Logik eines Gegners vom Typ type (kEnemy...). opcode ist der Befehl am Zeiger seiner Animation ($8FCCBE).
    virtual void enemy(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint8_t type,
                       std::uint8_t opcode) = 0;
};

class FieldActors final : private AnimHost {
public:
    explicit FieldActors(evermore::span<const std::uint8_t> rom);
    // Steuerer für Skripte und Hundefolge (nullptr: diese Zweige zählen unsupported()). FieldActors besitzt ihn nicht:
    // er muss so lange leben wie FieldActors und jede Kopie davon (Szenen-Schnappschüsse kopieren den Zeiger mit),
    // oder vorher mit set_steering(nullptr) abgemeldet werden.
    void set_steering(ActorSteering* steering) { steering_ = steering; }
    // Skripte der Figur wie das Original sie startet: gehen $90824B, rennen ohne Ladeprüfung $908279, stehen
    // $90828E, ein Eintrag der Aktionstabelle $908124. Für Steuerer.
    void walk(ActorBlock& b);
    void run_script(ActorBlock& b);
    void stand(ActorBlock& b);
    void start_action(ActorBlock& b, std::uint16_t entry);
    // $90811B: wie start_action, und die Steuerung ruht (+$10 Bit 6), bis das Skript sie freigibt.
    void start_held(ActorBlock& b, std::uint16_t entry);
    // Wort des Charakterblocks +$60 (Bank $8E: unter $2000 aus dem Abbild, sonst aus der ROM). Für Steuerer.
    std::uint16_t record(std::uint16_t stats, int offset) const;
    // $8FDD5D: bis hierhin lädt der nicht gesteuerte Junge (Stufe $0B0B) bzw. Hund ($0B0F) von selbst.
    std::uint16_t partner_charge_limit(std::uint16_t address) const;
    // Das Abbild des laufenden tick(), leer außerhalb. Für Steuerer.
    evermore::span<std::uint8_t> wram() const { return wram_; }
    std::uint16_t pad_held() const { return pad_.held(); }  // $0EC8 dieses Bilds; für Steuerer
    // Karte und Tabellen für die Wegprüfung der Steuerblöcke; nur während tick(). Mit einer Karte von außen auch
    // sonst (Skripte, die Figuren versetzen).
    PathContext path_context() const;
    PathContext path_context(const CollisionGrid& grid) const;

    // Ein Bild auf dem WRAM-Abbild wram (wirft, wenn es kürzer als 128 KB ist): held wie $4218 (Bits wie Pad), grid
    // die Karte mit ihren Kollisionswörtern. Danach stehen Figuren und Kamera im Abbild, die Ereignisse in events().
    // Das ist figures() und camera(); wer die Palettenbitten selbst bedient (ActorEngine), ruft die beiden einzeln.
    void tick(evermore::span<std::uint8_t> wram, std::uint16_t held, const CollisionGrid& grid);
    // Tasten, Figuren $8FAF5F und Trittauslöser $8FB01E.
    void figures(evermore::span<std::uint8_t> wram, std::uint16_t held, const CollisionGrid& grid);
    // Kamera $909E98 ($BF/$C1, $0F3A, $59/$5B, $2401-$2407): Ziel eines Skripts oder die Spielerfigur.
    void camera(evermore::span<std::uint8_t> wram);
    const std::vector<FieldEvent>& events() const { return events_; }
    // Called for every event right after the turn of its figure: the original starts the scripts and takes a beaten
    // monster out of the chain there, so the next figure already walks through its place.
    std::function<void(const FieldEvent&)> happened;
    int unsupported() const { return unsupported_; }
    const std::string& last_unsupported() const { return last_unsupported_; }
    // Alle verschiedenen Orte seit Beginn der Szene, in der Reihenfolge des ersten Auftretens.
    const std::vector<std::string>& gaps() const { return gaps_; }
    // Schalter für Tests und Entwicklung (-godmode, Autopilot): ein Treffer, der Junge oder Hund töten würde,
    // lässt ihnen 1 KP. Sonst ändert er nichts. spared() zählt diese Treffer.
    bool god_mode = false;
    int spared() const { return spared_; }
    // Fehler im Abbild (Kette ohne Ende, Abbild zu kurz); danach machen tick() und pass() nichts mehr.
    const std::string& error() const { return error_; }  // Ort des letzten Zweigs ohne Nachbau
    // Zweig ohne Nachbau zählen (unsupported(), last_unsupported()); auch für Steuerer.
    void note(std::string where) {
        ++unsupported_;
        if (std::find(gaps_.begin(), gaps_.end(), where) == gaps_.end()) gaps_.push_back(where);
        last_unsupported_ = std::move(where);
    }

    // $8FAF5F ohne Tasten, Auslöser und Kamera (Titel, Vorspann): Bildtakt $0F38 und je Figur der Kette Zellwort,
    // Höhe, Zähler, Steuerung und Animationstakt. tick() ist pass() mit Tasten davor, Auslösern und Kamera danach.
    void pass(evermore::span<std::uint8_t> wram, const CollisionGrid& grid);
    // $9080D2 außerhalb des Durchlaufs (z. B. nach $9080CE): ein Animationstakt der Figur address auf wram. Ein Takt
    // ohne Nachbau wird verworfen und zählt unsupported().
    void animate(evermore::span<std::uint8_t> wram, const CollisionGrid& grid, std::uint16_t address);
    // $8FAEF9 outside of the pass: the level the figure would have at the spot, nothing when a wall, the edge of
    // the map or another figure is in the way.
    struct Spot {
        std::uint16_t figure = 0, x = 0, y = 0;
    };
    std::optional<std::uint16_t> free_level(evermore::span<std::uint8_t> wram, const CollisionGrid& grid,
                                            const Spot& spot);
    // Paletten, um die Animationstakte des letzten Durchlaufs gebeten haben ($4B, für $90CD7F; $49 und $4A mit fester
    // Zeile, $90CE9B und $90CEB5), in ihrer Reihenfolge.
    struct PaletteRequest {
        std::uint16_t actor = 0, palette = 0;
        int row = -1;  // feste OBJ-Zeile, -1: eine freie suchen
    };
    const std::vector<PaletteRequest>& palette_requests() const { return palette_requests_; }
    // Klänge der Animationen ($2E, $3F, $40) seit der letzten Abholung, auch die von animate(), in ihrer Reihenfolge.
    std::vector<AnimSound> take_sounds() { return std::exchange(sounds_, {}); }

    // $9082D8: Angriff der Figur address (Munition, Blickrichtung, Aktion), auf ihrem Arbeitsblock; nur im Durchlauf.
    void attack(std::uint16_t address, ActorBlock& b);
    // Prüfnaht der Leerlaufschleife ($8F97C8), leer im Spiel: ob die Wegsuche nach done Schritten dieses Durchlaufs
    // weitermacht. Wie weit das Original kommt, hängt wie sein Zufall an der freien Rechenzeit; das Spiel sucht je
    // Durchlauf eine feste Runde (scene/script_map).
    std::function<bool(evermore::span<const std::uint8_t> wram, int done)> idle_search;

    // Kampfdaten der ROM, nullptr mit Testdaten ohne die Kampfbänke.
    const combat::CombatRom* combat_rom() const { return combat_ ? &*combat_ : nullptr; }

    // Aus dem Abbild für die Ausgabe: Kamera der Karte ($59, $5B), Teilpixel $0F3A (auch Grundwert der Parallaxe,
    // Field), Figuren in Kettenfolge für die Anzeigeliste, Lage der Ebenen und die HUD-Figur.
    static std::uint16_t camera_x(Bytes wram);
    static std::uint16_t camera_y(Bytes wram);
    static std::vector<Actor> actors(Bytes wram);
    static ActorView view(Bytes wram);
    // Junge, dann Hund.
    static std::array<HudFigure, 2> hud_figures(Bytes wram);
    // The coin beside the purse, while a script shows it.
    static HudFigure purse_coin(Bytes wram);
    // Both together, in the order they are drawn.
    static std::array<HudFigure, 3> hud_draws(Bytes wram);
    static std::uint32_t coin_sprite(Bytes wram);  // coin of the area's currency ($2348), 0 without one

private:
    std::uint16_t r16(std::size_t at) const;
    void w16(std::size_t at, std::uint16_t v);
    ActorBlock load(std::uint16_t address) const;
    void store(std::uint16_t address, const ActorBlock& before, const ActorBlock& after);
    bool attach(evermore::span<std::uint8_t> wram, const CollisionGrid& grid);
    void run_chain();

    void step(ActorBlock& block, std::int8_t operand) override;
    void stop(ActorBlock& block) override;
    std::uint16_t random(bool carry) override {
        bool out = false;
        return rng(carry, out);
    }
    // Angriff und Treffer im Animationstakt und davor (player_combat.cpp).
    bool strike(ActorBlock& attacker, const AnimStrike& box) override;
    bool launch(ActorBlock& owner, const AnimLaunch& shot) override;
    bool sound(std::uint16_t command) override;
    bool idle_timer() override;
    evermore::span<std::uint8_t> segment_slot(std::uint16_t address) override {
        return segments::slot_at(wram_, address);
    }
    std::optional<std::uint16_t> flight_height() override { return r16(0x0E98); }
    bool sound_params(std::uint16_t value) override;
    std::optional<bool> end_on_ground(ActorBlock& block) override;
    bool die(ActorBlock& block) override;
    bool gone(ActorBlock& block, bool script, bool monster) override;
    void defer(const FieldEvent& event);
    void report_events();
    std::optional<std::uint16_t> partner_word(std::uint16_t partner, ActorWord field) override;
    Fight fight() { return {wram_, rom_, combat_rom()}; }
    void hit_reactions(std::uint16_t address, ActorBlock& b);
    // Gemerkte Wirkungen des Takts ausführen; ein verworfener Takt (complete false) verwirft sie.
    void finish_effects(bool complete, ActorBlock& b);

    void request_palettes(std::uint16_t address, const AnimTick& t);
    void wake(const AnimTick& t);
    void prelude(ActorBlock& b);
    void control(std::uint16_t address, ActorBlock& b);
    void charge_partner(std::uint16_t address, ActorBlock& b);
    void player_input(ActorBlock& b);
    enum class BPress : std::uint8_t { Idle, Continue, Direction, Done };
    BPress press_b(ActorBlock& b);
    void charge_attack(ActorBlock& b);
    void directions(ActorBlock& b);
    void idle(ActorBlock& b);
    bool talk_search(const ActorBlock& b);
    void note_trigger(std::uint16_t x, std::uint16_t y, std::uint16_t level);
    bool button_trigger(const ActorBlock& b);  // true: ein Auslöser lag dort
    void step_trigger(const ActorBlock& b);
    bool find_trigger(std::uint32_t list, int bytes, int x, int y, std::uint16_t& script) const;
    void run(ActorBlock& b);
    void do_move(ActorBlock& b, int distance, int facing);
    Mover mover(const ActorBlock& b) const;
    MoveContext move_context(const ActorBlock& self);  // self has to live as long as the result
    bool actor_free(const ActorBlock& self, int x, int y, std::uint16_t level);
    std::uint16_t rng(bool carry_in, bool& carry_out);
    void follow_camera();

    SpriteRom rom_;
    MovementTables tables_;
    PathTables paths_;
    // Nur während tick(): Abbild, Karte, Tasten ($0104/$0EC8, am Ende zurück ins Abbild), Figur in Arbeit ($4C) und
    // DP $10 ($1466 vor dem Neuwürfeln).
    evermore::span<std::uint8_t> wram_;
    const CollisionGrid* grid_ = nullptr;
    PadLatch pad_;
    std::uint16_t current_ = 0;
    std::uint16_t saved_idle_ = 0;
    bool idle_carry_ = false;  // C-Flag auf dem Weg durch $8FCD1D bis $8FCE40

    std::optional<combat::CombatRom> combat_;
    std::vector<FieldEvent> events_;
    std::size_t reported_ = 0;  // so many of them went to happened
    std::vector<PaletteRequest> palette_requests_;
    std::vector<AnimSound> sounds_;
    int unsupported_ = 0;
    std::string last_unsupported_;
    std::vector<std::string> gaps_;
    int spared_ = 0;
    std::string error_;
    ActorSteering* steering_ = nullptr;
    std::vector<std::uint16_t> pending_moved_;  // Steuerblöcke des laufenden Takts für ActorSteering::moved
    std::vector<std::function<void(ActorBlock&)>> pending_effects_;  // $47, $4C, $2E des laufenden Takts
};

}  // namespace evermore
