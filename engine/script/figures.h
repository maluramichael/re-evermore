#pragma once
// Figuren, wie die Skripte sie anlegen und bewegen: Figurenblöcke im Speicher der VM ($7E3DE5 + n * $8E, 30 Stück,
// dazu Junge $4E89 und Hund $4F37), die Liste der freien Blöcke $3DE3, die der benutzten $3DE1 und die Zeichenkette
// $3DDF (Verkettung über +$5E). Herleitung: secret-of-evermore-re docs/sprites.md und docs/oam.md, Code in Bank $8F.
//
// Nachgebaut ist, was der Skriptablauf braucht und was eine Figur auf der Karte ausmacht: Adresse (Skripte rechnen
// mit ihr), Lage, Blickrichtung, Aktion (Nummer des Animationsskripts) und sichtbar. Das Animationsskript selbst
// (Metasprites, Bildfolge, +$00-+$0B) läuft in der Figuren-Engine (engine/sprite); sie liest die Blöcke wie aus einem
// WRAM-Abzug (actors_from_wram).
#include <cstdint>
#include <utility>
#include <vector>

#include "script/host.h"
#include "script/vm.h"
#include "sprite/actor_word.h"

namespace evermore::script {

constexpr std::uint16_t kFigureBase = 0x3DE5, kFigureSize = 0x8E, kFigureCount = 30;
constexpr std::uint16_t kDrawChain = 0x3DDF, kUsedFigures = 0x3DE1, kFreeFigures = 0x3DE3;
constexpr std::uint16_t kMapCells = 0x08EE;  // Breite der Karte in Zellen (Wort), $08F0 die Höhe
constexpr std::uint32_t kMapGrid = 0x10000;  // $7F:0000: Zellraster (Stempelwörter), danach die Stempel zu 8 Byte
constexpr std::uint16_t kFiguresMade = 0x1074, kFiguresLoaded = 0x1076;
constexpr std::uint16_t kNextFigureArg = 0x2533;  // +$24 der nächsten Figur, danach 0
constexpr std::uint16_t kNextHome = 0x23DF;       // Heimatlage der nächsten Figur ($23DF/$23E1), $8000 = ihre Lage
constexpr std::uint16_t kObjPalette0 = 0x127A, kObjPalette2 = 0x127C;  // zuletzt geladene Figurenpaletten

// Versätze im Figurenblock: die gemeinsame Stelle ist ActorWord (sprite/actor_word.h).
constexpr std::uint16_t fw(ActorWord w) {
    return static_cast<std::uint16_t>(w);
}
constexpr std::uint16_t kFigFlags = fw(ActorWord::State);  // Bit 3: von Skripten nicht zu versetzen ($8CE41E)
constexpr std::uint16_t kFigFlags2 = fw(ActorWord::Flags);
constexpr std::uint16_t kFigLevel = fw(ActorWord::Level);  // Ebene (Bits 4-5)
constexpr std::uint16_t kFigX = fw(ActorWord::X), kFigY = fw(ActorWord::Y);
constexpr std::uint16_t kFigFacing = fw(ActorWord::Facing);  // Blickrichtung, 8 nach dem Anlegen ($8FB07B)
constexpr std::uint16_t kFigNext = fw(ActorWord::Next);      // nächste Figur in der Kette
constexpr std::uint16_t kFigRecord = fw(ActorWord::Stats);   // Figurentyp, Zeiger in Bank $8E ($8EB55A)

// Was eine Figur nach den Skripten ist (für Tests, Fehlersuche und die Figuren-Engine).
struct FigureView {
    std::uint16_t addr = 0, record = 0, x = 0, y = 0, facing = 0;
    std::uint16_t action = 0;  // zuletzt gesetzte Aktion (SET_SPRITE), 0 = keine
};

class Figures {
public:
    // $8FB1DA (beim Laden einer Karte): Zeichenkette Hund, Junge; alle 30 Blöcke frei; Steuerblöcke frei.
    void reset(Vm& vm);
    // LOAD_NPC_B ($8CE0DA, $8FB045, $8FB055): Block aus der Freiliste in die benutzte Liste, Felder aus dem Typ
    // (Bank $8E), Lage, dann eingeblendet (Zeichenkette, Animationsskript) und Paletten; $0341 = Block.
    std::uint16_t create(Vm& vm, std::uint16_t record, std::uint16_t x, std::uint16_t y, std::uint16_t flags = 0);
    // $8FC266: Ebene aus Kollisionswort am Ziel, dann set_position.
    static void place(Vm& vm, std::uint16_t fig, std::uint16_t x, std::uint16_t y);
    // $8FC279: Ebene, Lage, Zelle (+$62, +$3A, +$3C).
    static void set_position(Vm& vm, std::uint16_t fig, std::uint16_t level, std::uint16_t x, std::uint16_t y);
    // $90817B: Animationsskript aus der Tabelle $C4:0000 + entry starten.
    static void start_animation(Vm& vm, std::uint16_t fig, std::uint16_t entry);
    // $908124: wie start_animation, mit Richtungseintrag; läuft das Skript schon, bleibt es.
    static void set_animation(Vm& vm, std::uint16_t fig, std::uint16_t entry);
    // OBJ-Paletten, die Figuren verlangt haben (Zeile, Zeiger in Bank $90), für die SNES-Ausgabe; in Reihenfolge.
    struct PaletteLoad {
        int row;
        std::uint16_t ptr;
    };
    // Abholen und leeren (die SNES-Ausgabe lädt sie in ObjPaletteSnes); reset() leert sie auch.
    std::vector<PaletteLoad> take_palette_loads() { return std::exchange(palette_loads_, {}); }
    void set_action(std::uint16_t fig, std::uint16_t action);
    std::vector<FigureView> chain(const Vm& vm) const;

private:
    void show(Vm& vm, std::uint16_t fig);
    void load_palettes(Vm& vm, std::uint16_t fig);
    std::uint16_t& action_of(std::uint16_t fig);
    std::vector<PaletteLoad> palette_loads_;
    std::uint16_t actions_[kFigureCount + 2] = {};  // je Block, dazu Junge und Hund
};

// Figurenbefehle der Skripte ($20, $3F, $43, $78, $A9, $BA; anhalten und Gesichter in script/motion.h). figures muss
// länger leben als die VM-Handler.
// SET_SPRITE ($8CE4B1): Aktion action mit Art kind für die Figur.
void set_sprite(Vm& vm, std::uint16_t fig, std::uint16_t action, std::uint16_t kind);
void install_figure_ops(Vm& vm, Figures& figures);

}  // namespace evermore::script
