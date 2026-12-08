#pragma once
// Lademenü (Slice 1, Schritt S3, docs/plan.md): nach START im Titel, wenn mindestens ein Spielstand gültig ist. Eine
// Zeile "New Game" und die vier Plätze (leer: "Empty", sonst Ort, Name des Jungen, LV, HP, Exp).
//
// Herleitung am Spielcode (secret-of-evermore-re docs/save.md, Abschnitt "Title with a valid save"):
//   $808C2A  Titel mit Spielstand: $808CAD (dieselbe Grundlage wie die Namenseingabe), Klangoption, $8DC6B1
//            (Textpalette $C4:2524, fünf Fenster, fünf Rahmen, Texte), Musik, Einblenden, $8DCA9D
//   $8DCA9D  Schleife: Cursor $0B3B (-1 "New Game", 0/2/4/6 Platz * 2, Anfang $306001 & 7 aus $808B73),
//            Tasten mit Wiederholung $808838 (Maske $9F00): hoch/links eins zurück, runter/rechts eins vor, mit
//            Umlauf über alle fünf Zeilen, auch leere Plätze. B: "New Game" blendet aus und baut die Namenseingabe
//            auf ($8D8000); leerer Platz blinkt ($8CBF53, Mosaik); gültiger Platz blendet aus und fragt
//            "Load this game?" ($8DD628, hier noch nicht nachgebaut).
//
// Diese Datei hält den Zustand mit Bedeutung (Zeilen, Cursor, Blinken, Helligkeit, Wahl); das Bild im SNES-Format
// baut scene/load_menu_snes.h. Anders als in der Namenseingabe wertet das Spiel die Tasten noch in der
// Austastlücke nach dem Abfragen aus: step(buttons) mit den in diesem Bild abgefragten Tasten.
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"
#include "save/sram.h"
#include "scene/name_entry.h"
#include "scene/pad.h"
#include "text/window.h"

namespace evermore {

// Texte der Plätze, auch im Speichermenü.
constexpr std::uint32_t kEmptyText = 0xC521F1, kLvText = 0xC521E1, kHpText = 0xC521E6, kExpText = 0xC521EB;

struct LoadMenuData {
    std::vector<std::uint8_t> new_game;  // $C5:21F7 "New Game"
    std::vector<std::uint8_t> empty;     // $C5:21F1 "Empty"
    std::vector<std::uint8_t> lv;        // $C5:21E1 "LV: "
    std::vector<std::uint8_t> hp;        // $C5:21E6 "HP: "
    std::vector<std::uint8_t> exp;       // $C5:21EB "Exp: "
};

LoadMenuData extract_load_menu(Bytes rom);

// Text mit abschließender 0, wie der Setzer ihn erwartet.
std::vector<std::uint8_t> with_zero(std::vector<std::uint8_t> s);

// $80B21F: Zahl als Dezimaltext mit Komma alle drei Stellen ("67,890"), 0 als "0".
std::vector<std::uint8_t> menu_number(std::uint32_t n);

// Was ein gültiger Platz im Menü zeigt (Platz +$09D LV, +$06E HP, +$09A Exp mit drei Byte). Ein Platz, dessen Karte
// (+$111) es nicht gibt, gilt als leer: das Original würde sie laden und abstürzen, hier bliebe das Bild schwarz.
struct SlotSummary {
    bool valid = false;
    std::vector<std::uint8_t> location, boy;
    std::uint32_t level = 0, hp = 0, exp = 0;
    int map = 0;
};
SlotSummary slot_summary(const Sram& sram, int k);

class LoadMenuState {
public:
    enum class Choice : std::uint8_t { None, NewGame, Load };
    static constexpr int kLines = 1 + kSaveSlots;  // "New Game" und die Plätze
    // Woher: aus dem Titel ($808C2A, Grundlage $808CAD, Musik) oder neu aufgebaut nach "No" in der Ladefrage
    // ($8DCB81: $8CB3B2, $8DC6B1, ohne Grundlage und Musik; der Cursor bleibt auf dem Platz).
    enum class Entry : std::uint8_t { Title, Rebuild };
    // Takt, am Orakel gemessen (menu_a, menu_c): die Schleife beginnt so viele Bilder nach dem Aufbau.
    static constexpr int kLoopAfter = 93;
    static constexpr int kLoopAfterRebuild = 5;
    static constexpr int kKeepCursor = -2;

    // cursor: kKeepCursor nimmt den zuletzt benutzten Platz aus der SRAM ($808B73), sonst -1 bis 3.
    LoadMenuState(const NameEntryData& base, const LoadMenuData& data, const Sram& sram, int first_frame,
                  Entry entry = Entry::Title, int cursor = kKeepCursor);
    Entry entry() const { return entry_; }
    int loop_after() const { return entry_ == Entry::Title ? kLoopAfter : kLoopAfterRebuild; }
    void step(std::uint16_t buttons);

    int frame() const { return frame_; }
    int first_frame() const { return first_; }
    bool loop_started() const { return loop_on_; }
    // Fensterinhalt: 0 "New Game", 1-4 die Plätze.
    const std::array<TextWindow, kLines>& windows() const { return windows_; }
    int cursor() const { return cursor_; }          // -1 "New Game", sonst Platz 0-3
    int flash_step() const { return flash_step_; }  // Mosaik-Blinken 1-10, 0 = aus
    int brightness() const { return brightness_; }
    bool blank() const { return blank_; }
    // Fertig: ausgeblendet, ab frame() übernimmt die Namenseingabe (Choice::NewGame, NameEntryState::From::LoadMenu)
    // bzw. die Ladefrage (Choice::Load, noch nicht nachgebaut).
    bool done() const { return done_; }
    Choice choice() const { return choice_; }
    int sound() const { return sound_; }

private:
    void build_windows(const NameEntryData& base, const LoadMenuData& d, const Sram& sram);
    void handle(std::uint16_t act);
    void step_brightness(int f);

    int frame_ = 0;
    int first_ = 0;
    Entry entry_ = Entry::Title;
    std::array<TextWindow, kLines> windows_;
    std::array<bool, kSaveSlots> valid_{};
    int cursor_ = 0;
    KeyRepeat repeat_{kPadDirections | Pad::B | Pad::Start};  // $9F00
    bool loop_on_ = false;
    int fade_in_ = 0;
    int flash_step_ = 0;
    int flash_next_ = 0;
    int chosen_at_ = -1;
    int brightness_ = 0;
    bool blank_ = true;
    Choice choice_ = Choice::None;
    bool done_ = false;
    int sound_ = 0;
};

}  // namespace evermore
