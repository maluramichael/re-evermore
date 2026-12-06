#pragma once
// Lademenü als Szene (Slice 1, Schritt S3, docs/plan.md): nach START im Titel, wenn mindestens ein Spielstand gültig
// ist. Eine Zeile "New Game" und die vier Plätze (leer: "Empty", sonst Ort, Name des Jungen, LV, HP, Exp).
//
// Herleitung am Spielcode (secret-of-evermore-re docs/save.md, Abschnitt "Title with a valid save"):
//   $808C2A  Titel mit Spielstand: $808CAD (dieselbe Grundlage wie die Namenseingabe), Klangoption, $8DC6B1
//            (Textpalette $C4:2524, fünf Fenster, fünf Rahmen, Texte), Musik, Einblenden, $8DCA9D
//   $8DCA9D  Schleife: Cursor $0B3B (-1 "New Game", 0/2/4/6 Platz * 2, Anfang $306001 & 7 aus $808B73),
//            hervorgehobener Rahmen $8DCBF1 ($8CBA8C), alter Rahmen zurück $8DCC13 ($8CBA0E), Tasten mit
//            Wiederholung $808838 (Maske $9F00): hoch/links eins zurück, runter/rechts eins vor, mit Umlauf über alle
//            fünf Zeilen, auch leere Plätze. B: "New Game" blendet aus und baut die Namenseingabe auf ($8D8000);
//            leerer Platz blinkt ($8CBF53, Mosaik); gültiger Platz blendet aus und fragt "Load this game?" ($8DD628,
//            hier noch nicht nachgebaut).
//
// Bildnummern wie in scene/name_entry.h. Anders als dort wertet das Spiel die Tasten noch in der Austastlücke nach
// dem Abfragen aus: step(buttons) mit den in diesem Bild abgefragten Tasten; direkte Registerschreibzugriffe (Mosaik)
// stehen im nächsten Bild, über den Tilemap-Spiegel Gezeichnetes ($8CB397, DMA im NMI) ein Bild später.
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "save/sram.h"
#include "scene/name_entry.h"
#include "scene/ppu_writer.h"
#include "text/window.h"

namespace evermore {

struct LoadMenuData {
    std::vector<std::uint8_t> pal_text;  // $C4:2524, Farben 0-3 ($8DC6E1)
    std::vector<std::uint8_t> new_game;  // $C5:21F7 "New Game"
    std::vector<std::uint8_t> empty;     // $C5:21F1 "Empty"
    std::vector<std::uint8_t> lv;        // $C5:21E1 "LV: "
    std::vector<std::uint8_t> hp;        // $C5:21E6 "HP: "
    std::vector<std::uint8_t> exp;       // $C5:21EB "Exp: "
};

LoadMenuData extract_load_menu(Bytes rom);

// $80B21F: Zahl als Dezimaltext mit Komma alle drei Stellen ("67,890"), 0 als "0".
std::vector<std::uint8_t> menu_number(std::uint32_t n);

class LoadMenuScene {
public:
    enum class Choice : std::uint8_t { None, NewGame, Load };

    // first_frame: Bild, in dem das Spiel das Menü aufbaut (nach dem Titel wie bei der Namenseingabe 2173).
    LoadMenuScene(const NameEntryData& base, const LoadMenuData& data, Bytes rom, const Sram& sram,
                  const PpuState& start, int first_frame);

    int frame() const { return frame_; }
    const PpuState& state() const { return ppu_; }
    void step(std::uint16_t buttons);
    // Fertig: ausgeblendet, ab frame() übernimmt die Namenseingabe (Choice::NewGame, NameEntryScene mit
    // kSpritesAfterMenu) bzw. die Ladefrage (Choice::Load, noch nicht nachgebaut).
    bool done() const { return done_; }
    Choice choice() const { return choice_; }
    int cursor() const { return cursor_; }  // -1 "New Game", sonst Platz 0-3
    int sound() const { return sound_; }

    // Takt, am Orakel gemessen: die Schleife beginnt kLoopAfter Bilder nach dem Aufbau (Musik dazwischen).
    static constexpr int kLoopAfter = 93;

private:
    void setup_frame();
    void draw_slot(TextWindow& w, const SaveSlot& s);
    void border(int cursor, bool selected);
    void upload_mirror();
    void nmi_copy();

    const NameEntryData& base_;
    const LoadMenuData& d_;
    Bytes rom_;
    Sram sram_;
    PpuState ppu_;
    PpuRegWriter writer_;
    std::uint8_t inidisp_ = 0x8F;
    std::array<std::uint16_t, 4> hofs_{}, vofs_{};
    std::uint8_t w12sel_ = 0, w34sel_ = 0, wobjsel_ = 0;
    std::vector<std::uint8_t> mirror_;  // Tilemap-Spiegel $7F:C800 (hier an seiner VRAM-Byteadresse)
    int frame_ = 0;
    int first_ = 0;
    int cursor_ = 0;
    bool loop_on_ = false;
    bool upload_queued_ = false;
    std::uint16_t held_prev_ = 0;
    int repeat_ = 15;
    int fade_in_ = 0;
    int flash_ = 0;      // Schritt des Mosaik-Blinkens, 0 = aus
    int chosen_at_ = -1;
    Choice choice_ = Choice::None;
    bool done_ = false;
    int sound_ = 0;
};

}  // namespace evermore
