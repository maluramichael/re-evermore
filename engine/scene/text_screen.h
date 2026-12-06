#pragma once
// Textanzeige auf BG3, die eine Szene mit Skripten führt: das Textfenster der Skripte (Fenster 0 der Struktur $034D,
// Inhalt mit Bedeutung als TextWindow), der Spiegel der BG3-Tilemap ($7F:C800) mit den Fensterrändern und den HUD-
// Kästen, und was daraus im VRAM und in den Textfarben wird. Der Vorspann baut sie auf und reicht sie in der Übergabe
// an die Kartenszene weiter (game/scene.h, SceneCarry): das Original schließt ein Fenster nicht in dem Bild, in dem
// ein Skript es schließt, sondern lädt die Zeilen erst im NMI danach hoch ($8CB1AC, $808650, $8083DD).
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "text/window.h"
#include "text/window_snes.h"

namespace evermore {

// VRAM-Bytes der BG3-Tilemap ($1000, 32x32 Einträge) und die Grenzen ihres Teils im Spiegel: $8CB397 lädt die Zeilen
// 0-27 hoch (bis $1700), die HUD-Zeichen ab $3E90 sind nicht Teil der Textanzeige.
constexpr std::size_t kBg3MapByte = 0x1000;
constexpr std::size_t kBg3MirrorBytes = 0x700;
constexpr std::size_t kBg3HudCharsByte = 0x3E90;
constexpr std::uint16_t kBg3BlankEntry = 0x0FFF;   // Leerkachel $3FF der Fenster
constexpr std::uint16_t kBg3ClosedEntry = 0x03FF;  // Leerkachel ohne Priorität, wie $8CB1AC ein Fenster schließt

// Lage des Fensters 0 aus der Struktur im WRAM-Abbild ($034D + $14, $16, $1A, $28).
WindowPlacement window_placement(std::span<const std::uint8_t> memory);

class TextScreen {
public:
    // rom: Hintergrundkachel der Fenster ($C4:1F64) und Textfarben ($C4:24E4).
    explicit TextScreen(Bytes rom);

    TextWindow window;   // Fenster 0: Schreibposition, Abstände, Flags, gesetzte Glyphen
    bool built = false;  // Fenster $034D einmal aufgebaut: Kacheln und Einträge stehen im VRAM
    // VRAM-Abbild der Textanzeige (64 KiB, nur $1000-$3E90 gelangt ins Bild); put_entry, fill, place, close und
    // reset_map schreiben hinein, was das Spiel in den Spiegel und die Übertragungen des NMI schreibt.
    std::vector<std::uint8_t> vram = std::vector<std::uint8_t>(0x10000);

    // Ein Eintrag der BG3-Tilemap (Zeile und Spalte wie im 32x32-Ring).
    void put_entry(int row, int col, std::uint16_t entry);
    void fill(int row0, int rows, int col0, int cols, std::uint16_t entry);
    // $8CB097: Tilemap-Einträge des Fensters; sie bleiben nach dem Schließen stehen, bis ein Fenster sie überschreibt.
    void place(const WindowPlacement& p);
    // $8CB1AC (Fenster der Skripte, +$2A Bit 0: ohne Schließ-Animation): das Fenster samt einer Kachel Rand auf $03FF.
    void close(const WindowPlacement& p);
    // Beim Laden einer Karte steht der Spiegel danach ganz auf der Leerkachel (Abzug Prüfpunkt 27); die Zeilen 28-31
    // im VRAM sind wieder die der Namenseingabe (before: deren VRAM, Abzüge Prüfpunkt 42 und 43).
    void reset_map(std::span<const std::uint8_t> before);

    // Textanzeige ins Bild: Textfarben 1-3, Tilemap-Teil des VRAM und die Kacheln des Fensters.
    void write(PpuState& s, const WindowPlacement& p);

private:
    WindowPattern pattern_;                       // Hintergrundkachel der Fenster ($C4:1F64)
    std::array<std::uint16_t, 4> text_colors_{};  // CGRAM 0-3 der Fenster ($C4:24E4)
};

}  // namespace evermore
