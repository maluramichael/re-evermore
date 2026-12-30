#pragma once
// Vorspann (Slice 1, Schritt S5, docs/plan.md): Podunk 1965 (Karte 49), Villa 1965 (2), Kino 1995 (50), Villa 1995 (3),
// Labor und Omnitopia (70) bis "Now what?", gesteuert von den Skripten des Spiels in der Skript-VM.
//
// Die Hauptschleife, den Wirt der Skriptbefehle und die SNES-Ausgabe teilt er mit der Kartenszene (scene/script_map);
// hier steht nur das neue Spiel, mit dem er beginnt, und woran er endet. Er läuft als Film ohne Spielerfigur; Tasten
// beenden wie im Original Pausen und Knopfwarten im Text.
//
// The demo of the title is the same new game: with flag $49A the enter script of map 49 goes to its maps (24, 10, 25,
// 26, 16, 84) instead of the prologue (docs/slice/eingaben.md, section Demo).
#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>
#include "core/span.h"

#include "scene/script_map.h"

namespace evermore {

class IntroScene final : public ScriptMap {
public:
    static constexpr int kFirstMap = 49;
    // Karten des Vorspanns in der Reihenfolge der Kartenwechsel; der Aufrufer liest sie vor dem Spieltakt (read_room
    // wirft bei kaputten Daten) und reicht sie über RoomLookup herein.
    static constexpr std::array<int, 5> kMaps = {49, 2, 50, 3, 70};
    // Nach einem Game Over mit Flag $499 springt das Startskript von Karte 49 gleich in den Dschungel (Karte 56), dort
    // endet der Film.
    static constexpr int kRetryMap = 56;
    // Im Orakel lädt das Spiel Karte 49 in Bild 2619 (neues Spiel, Lader in der Zwangsaustastung); der erste
    // Durchlauf der Hauptschleife ist dort Bild 2647. Gemessen (secret-of-evermore-re
    // tools/mesen/intro_loader_waits.lua): bis Bild 2645 nur Rechenzeit, die baut die Engine nicht nach (docs/plan.md,
    // verlorene Takte); danach zwei echte Wartestellen ($80858C aus $8F889E und $8F894C): das HUD-Zeichnen $8F8979 im
    // Lader, weil $0B29 Bit 0 von der Namenseingabe noch steht. Die späteren Lader (Karten 2, 50, 3, 70) warten nicht
    // selbst; Ausschalten und Bildwarten danach gehören zu Skriptbefehlen.
    static constexpr int kOracleLoadFrame = 2619;

    // rom: Skripte, Texte (muss länger leben als die Szene), rooms: die Karten aus kMaps (ebenso). memory: Speicher der
    // VM beim Verlassen der Namenseingabe (128 KiB, $7E0000 bei 0), before: Bild dabei (VRAM-Reste, Farben).
    // load_frame: Bild, in dem das neue Spiel Karte 49 lädt; bis zum ersten Durchlauf bleibt das Bild abgeschaltet.
    // carry: SNES-Ausgabe der Titelkarte (Bank $7F, Streaming-Puffer) getrennt vom Spielzustand; nullptr: aus memory
    // (ein WRAM-Abzug enthält beides).
    // slot: statt des neuen Spiels ein geladener Spielstand (restore_slot), der Lader von dessen Karte und das
    // Kartenskript wie bei jedem Kartenwechsel; endet, wenn dieses Skript fertig ist.
    IntroScene(Bytes rom, RoomLookup rooms, evermore::span<const std::uint8_t> memory, const PpuState& before,
               int load_frame = kOracleLoadFrame, const FieldCarry* carry = nullptr, const SaveSlot* slot = nullptr);
    // Speicher der VM nach Titel und Namenseingabe, wenn kein Abzug vorliegt: Flag $492 ohne Spielstand, Kamera wie am
    // Ende der Titelszene (Abzug Prüfpunkt 20: $BF, $59, $242B = $200, $242F = $10).
    static std::vector<std::uint8_t> start_memory(bool save_present);

    // Ein Bild weiter.
    void step(std::uint16_t buttons = 0) { ScriptMap::step(buttons); }
    // Takt ($0B19) des ersten Durchlaufs: der Zähler aus dem übergebenen Speicher plus eins.
    std::uint32_t first_pass_tick() const { return first_pass_tick_; }
    // Das Skript von Karte 70 (nach einem Game Over: des Dschungels) ist zu Ende: der Spieler hat die Kontrolle
    // (Prüfpunkt erste-spielbare-karte).
    bool done() const;
    // The film is the demo of the title, not the prologue (script::kDemoFlag): it never gets to done(). It ends with
    // opcode $AB (restarts) or, after START, with the fade of ScriptMap::leaving.
    bool demo() const { return demo_; }
    bool restarts() const { return restarts_; }

    // Wird zu Beginn jedes Durchlaufs gerufen (nach $0B19++, vor dem Läufer), wie der Mitschnitt ihn aufnimmt.
    std::function<void(const IntroScene&)> on_pass;
    // Prüfnaht: Zufall am Eintritt in den Blitzdurchlauf $90DE81. Das Original dreht ihn in der Leerlaufschleife
    // weiter, so oft die Rechenzeit reicht; die Form der Blitze und damit die Belegung der Sprite-Plätze hängen daran.
    // Das Spiel setzt die Naht nie.
    void set_bolt_rng(std::function<void(script::Vm&)> source) { actors_.before_bolts = std::move(source); }

private:
    void pass_begins() override {
        if (on_pass) on_pass(*this);
    }
    void keep_previous_grid(evermore::span<const std::uint8_t> bank7f);

    std::uint32_t first_pass_tick_ = 0;
    bool demo_ = false, restarts_ = false;
    int slot_map_ = -1;  // Karte des geladenen Spielstands, sonst -1
};

}  // namespace evermore
