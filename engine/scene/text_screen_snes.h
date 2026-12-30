#pragma once
// SNES-Ausgabe der Textanzeige (Zustand: scene/text_screen) auf BG3: der Spiegel der Tilemap ($7F:C800) mit den
// Fensterrändern und den HUD-Kästen, und was daraus im VRAM und in den Textfarben wird. Das Original schließt ein
// Fenster nicht in dem Bild, in dem ein Skript es schließt, sondern lädt die Zeilen erst im NMI danach hoch ($8CB1AC,
// $808650, $8083DD): wer die Anzeige übernimmt, schreibt sie erst mit seinem ersten NMI ins Bild.
#include <array>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/text_screen.h"
#include "text/window.h"
#include "text/window_snes.h"

namespace evermore {

// VRAM-Bytes der BG3-Tilemap ($1000, 32x32 Einträge) und die Grenzen ihres Teils im Spiegel: $8CB397 lädt die Zeilen
// 0-27 hoch (bis $1700), die HUD-Zeichen ab $3E90 sind nicht Teil der Textanzeige.
constexpr std::size_t kBg3MapByte = 0x1000;
constexpr std::size_t kBg3MirrorBytes = 0x700;
constexpr std::size_t kBg3HudCharsByte = 0x3E90;
constexpr std::size_t kBg3MapBytes = 0x800;  // ganze 32x32-Tilemap, dahinter liegen die Fensterkacheln
// Zeilen 0-23: dort steht im Abbild dasselbe wie im Spiegel $7F:C800; darunter liegen die HUD-Kästen nur im VRAM.
constexpr std::size_t kBg3PlainBytes = 24 * 64;
constexpr std::uint16_t kBg3HoleEntry = 0x23FF;   // cleared cells, for the HUD boxes and the coin in a shop title
constexpr std::uint16_t kBg3BlankEntry = 0x0FFF;  // Leerkachel $3FF der Fenster

// Placement of a window from its record in the WRAM image (+ $14, $16, $1A, $26, $28).
WindowPlacement window_placement(evermore::span<const std::uint8_t> memory, std::uint16_t record);

class TextScreenSnes {
public:
    // rom: Hintergrundkachel der Fenster ($C4:1F64) und Textfarben ($C4:24E4).
    explicit TextScreenSnes(Bytes rom);

    // VRAM-Abbild der Textanzeige (64 KiB, nur $1000-$3E90 gelangt ins Bild); put_entry, fill, place, close und
    // reset_map schreiben hinein, was das Spiel in den Spiegel und die Übertragungen des NMI schreibt.
    std::vector<std::uint8_t> vram = std::vector<std::uint8_t>(0x10000);

    // Ein Eintrag der BG3-Tilemap (Zeile und Spalte wie im 32x32-Ring).
    void put_entry(int row, int col, std::uint16_t entry);
    void fill(int row0, int rows, int col0, int cols, std::uint16_t entry);
    // $8CB097: Tilemap-Einträge des Fensters; sie bleiben nach dem Schließen stehen, bis ein Fenster sie überschreibt.
    void place(const TextWindow& window, const WindowPlacement& p);
    // $8CB1AC (Fenster der Skripte, +$2A Bit 0: ohne Schließ-Animation): das Fenster samt einer Kachel Rand auf $03FF.
    void close(const TextWindow& window, const WindowPlacement& p);
    // Ein Schritt des Zufahrens gerahmter Fenster ($8CB247-$8CB280): die untere Rahmenzeile leer, der Rahmen neu um
    // height Zeilen ($8CB426).
    void roll_up(const TextWindow& window, const WindowPlacement& p, int height);
    // Ein Schritt des Auffahrens ($8CB097-$8CB1A4): die ersten rows Zeilen des Fensters (Kachelnummern wie bei voller
    // Höhe) und der Rahmen um sie.
    void roll_down(const TextWindow& window, const WindowPlacement& p, int rows);
    // Zierrahmen um das Fenster (Titelfenster des Ringmenüs, +$2A ohne Bit 0).
    void frame(const TextWindow& window, const WindowPlacement& p);
    // Marke "es geht weiter" der gerahmten Fenster ($8CB922 an, $8CB96B aus): zwei Zellen vor dem rechten Rand in
    // der Zeile unter dem Text.
    void more_mark(const TextWindow& window, const WindowPlacement& p, bool shown);
    // Beim Laden einer Karte steht der Spiegel danach ganz auf der Leerkachel (Abzug Prüfpunkt 27); die Zeilen 28-31
    // im VRAM sind wieder die der Namenseingabe (before: deren VRAM, Abzüge Prüfpunkt 42 und 43). Die Fensterkacheln
    // ab $1800 fasst der Lader nicht an (Orakel: an 26/27, 34/35 und 42/43 über den Wechsel Byte für Byte gleich).
    void reset_map(evermore::span<const std::uint8_t> before);
    // Fenstersystem neu nach einem Menübild ($8CAED7): VRAM-Reste des Menüs, der Spiegel auf der Leerkachel, kein
    // Fenster mehr, dessen Kacheln nachgeladen würden.
    void reset_after_menu(evermore::span<const std::uint8_t> menu_vram);
    // Der Teil des Spiegels, den die Kartenausgabe beim Streaming mitliest (FieldSnes::set_window_mirror).
    evermore::span<const std::uint8_t> mirror_rows() const {
        return evermore::span<const std::uint8_t>(vram).subspan(kBg3MapByte, kBg3PlainBytes);
    }

    // Text display into the picture: text colors 1-3, the tilemap part of the VRAM and the tiles of the windows.
    // memory: WRAM image with the window records.
    void write(PpuState& s, const TextScreen& text, evermore::span<const std::uint8_t> memory);

private:
    void upload(const ScriptWindow& window, evermore::span<const std::uint8_t> memory);

    Bytes rom_;                                   // Hintergrundkacheln der Fenster ($C4:1F64 bis $C4:1FE4)
    std::array<std::uint16_t, 4> text_colors_{};  // CGRAM 0-3 der Fenster ($C4:24E4)
    bool built_ = false;  // das Hauptfenster stand schon in der Tilemap: seine Kacheln gehören ins VRAM
};

}  // namespace evermore
