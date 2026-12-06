#pragma once
// Einschalten bis zum Titelbild als Szene (Slice 1, Schritte S1 und S2, docs/plan.md).
//
// Die Szene baut Bild für Bild den PpuState so, wie ihn das Spiel ab dem Einschalten (Kaltstart, ohne Eingabe)
// aufbaut: dieselben Registerschreibungen in derselben Reihenfolge, dieselben VRAM- und CGRAM-Inhalte, derselbe
// Takt. Kein ROM-Code läuft: Grafik, Paletten, Tilemaps und Tabellen kommen über extract_boot() aus der ROM, die
// Abläufe sind aus dem Spielcode nachgebaut (Herleitung mit Adressen: secret-of-evermore-re/docs/title.md).
//
// Bildnummer F wie im Orakel: ppu.frameCount von Mesen2 am Bildanfang, das erste Bild nach dem Einschalten ist F = 1.
// Die Europa-ROM läuft mit 50 Hz (PAL), alle Bildzahlen sind PAL-Bilder. state() ist der Stand am Anfang von Bild F.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/ppu_writer.h"
#include "scene/snes_frame.h"
#include "scene/title_script.h"
#include "script/vm.h"
#include "world/room.h"

namespace evermore {

// Daten des Squaresoft-Logos ($80B5B6), einmal aus der ROM gelesen.
struct BootData {
    std::vector<std::uint8_t> logo_chr;                 // $C7:0100, LZSS, 0x1800 Byte, 4bpp für BG1/BG2 -> VRAM $8000
    std::vector<std::uint8_t> logo_map;                 // $C7:13A0, LZSS, 0x800 Byte, Tilemap BG1/BG2 -> VRAM $0000
    std::vector<std::uint8_t> presents_chr;             // $C7:163B, LZSS, 0x1400 Byte, 2bpp für BG3 -> VRAM $4000
    std::array<std::uint8_t, 0x60> presents_map{};      // $C7:1B2D, drei Tilemap-Zeilen zu 16 Einträgen ("PRESENTS")
    std::array<std::uint16_t, 256> palette{};           // $C7:0000, ganze CGRAM
    std::array<std::uint16_t, 4> palette_head{};        // $C7:1633, Farben 0-3
    std::array<std::int16_t, 32> wobble1{}, wobble2{};  // $80B531, $80B551: Wellentabellen der Logo-Schleife

    // Titelszene: Karte 97 im normalen Kartenlader, dazu HUD- und Sprite-Paletten der Engine.
    int title_room = 0;                           // $938006 (Kopf der Skripttabelle), 97
    std::array<std::uint8_t, 4> title_screens{};  // Kopfbytes 4-7 der Karte: TM, TS, CGADSUB, CGWSEL ($90901E)
    std::array<std::array<std::uint16_t, 16>, 7>
        room_palettes{};                            // BG-Paletten 1-7 der Karte ($9D:C323 + 32 * Familie)
    WindowBaseData window_base;                     // Fenstermuster 0 ($C4:1FF4, $C4:2054), Farben 0-7
    HudAssets hud;                                  // $C4:3D44 Zeichen $3E9-$3FD, $C4:3EA4 Farben 8-15
    std::array<std::uint16_t, 15> obj_palette_a{};  // $90:AD72: Farben 1-15 einer Sprite-Zeile
    std::array<std::uint16_t, 15> obj_palette_b{};  // $90:AE12
    std::uint8_t oam_fill = 0;                      // Byte an $808DB2, füllt OAM-Schatten und OAM ($808F0B)
    Room title_room_data;                           // Karte 97
    std::vector<std::uint8_t> hud_char_3fe;         // $C4:3E94, 16 Byte: Zeichen $3FE (die Titelszene lädt es mit)
    std::uint8_t blank_fill = 0, blank_fill2 = 0;   // Bytes an $8CAFD9/$8CAFDB: VRAM $3FF0 und $3FE0 (16 Byte)
};

// Liest die Daten aus der kopflosen Europa-ROM. Wirft bei zu kurzer oder falscher ROM.
BootData extract_boot(Bytes rom);

class BootScene {
public:
    // rom: für die Skript-VM der Titelszene (Startskript von Karte 97).
    BootScene(const BootData& data, Bytes rom);
    // Die Handler der Skript-VM zeigen auf die eigene Karte: nicht kopieren, nicht verschieben.
    BootScene(const BootScene&) = delete;
    BootScene& operator=(const BootScene&) = delete;

    int frame() const { return frame_; }
    const PpuState& state() const { return ppu_; }
    // Ein Bild weiter: führt aus, was das Spiel zwischen dem Anfang von Bild F und dem von F + 1 tut (NMI-Kopie der
    // Schattenregister, danach die Arbeit der Hauptschleife in der Austastlücke).
    // pad_new: in diesem Bild neu gedrückte Tasten wie $0104 (Start = kPadStart). Die Titelszene wertet Start aus,
    // sobald ihr Skript Flag $493 gesetzt hat (ab dem Laden der Karte).
    void step(std::uint16_t pad_new = 0);
    static constexpr std::uint16_t kPadStart = 0x1000;
    // Die Kartenschleife hat die Titelszene verlassen ($8EE518: nach einem Durchlauf mit den Flags $493, $494 und
    // $495); danach blendet $8EE563 je Bild eine Stufe aus und schaltet das Bild ab.
    bool title_done() const { return exit_phase_ != ExitPhase::Running; }
    // Ausblenden fertig, das Bild ist abgeschaltet ($8F). Wohin es weitergeht, sagt title_exit(): mit Start lädt im
    // nächsten Bild die Namenseingabe (NameEntryScene mit state() als Startzustand, geprüft gegen name/oracle_boy,
    // Bilder 2172/2173), ohne Start lädt das Spiel die Startkarte neu und spielt die Vorführung (Karte 49, dann 24,
    // 10, 25 ...; Bild 2665 mit Skript $93:E1D4), die nicht mehr zur Titelszene gehört.
    bool title_faded() const { return exit_phase_ == ExitPhase::Done; }
    enum class TitleExit : std::uint8_t { None, Start, Attract };
    TitleExit title_exit() const {
        if (!title_faded()) return TitleExit::None;
        return start_taken_ ? TitleExit::Start : TitleExit::Attract;
    }
    // Ton: Befehle an den Tontreiber aus dem letzten step() in ihrer Reihenfolge, Lautstärke, Lied; nach dem
    // Ausblenden ist die Musik aus (faded_out).
    const TitleSound& sound() const { return sound_; }
    // Übergabe an die nächste Karte (Bank $7F, Streaming-Puffer der Titelszene).
    FieldCarry carry() const { return snes_ ? snes_->carry() : FieldCarry{}; }
    // Spielzustand der Titelszene (Skriptvariablen, Kamera, Helligkeit) im Speicher der VM.
    const script::Vm& script() const { return vm_; }

    // Wie weit die Szene das Original nachbaut (Bilder mit Abzug geprüft, tests/test_title.cpp):
    //   Register bis kLastFrame, CGRAM und OAM bis kExactPalettes (danach Blitz und Copyright, offen),
    //   VRAM bis kExactVram, ohne die Ladebilder 387-506 in der Zwangsaustastung (Bild schwarz, die einzelnen
    //   Ladeschritte des Kartenladers sind dort nicht nachgebaut, erst ihr Ergebnis ab Bild 507).
    static constexpr int kLastFrame = 2300;
    static constexpr int kExactPalettes = 1635;
    static constexpr int kExactVram = 1636;

private:
    void reset_registers();
    void nmi_copy();
    void logo_registers();
    void logo_upload_presents();
    void logo_upload_rest();
    void logo_iteration_before_nmi();
    void logo_iteration_after_nmi();
    void vram_copy(unsigned byte_addr, const std::uint8_t* src, std::size_t n);
    void title_registers();
    void put_window_palettes();
    void title_palettes(bool second);
    void title_vram();
    void title_load_map();
    void title_tick(bool first, std::uint16_t pad_new);
    void title_exit_fade();
    void copy_map_vram();

    const BootData& d_;
    PpuState ppu_;
    PpuRegWriter writer_;
    TilemapMirror bg3_;  // $7F:C800, BG3-Tilemap der Engine-Initialisierung
    NmiShadows sh_;      // Schattenregister im WRAM ($0106, $010E-$011D, $0122-$0124)
    int frame_ = 1;
    bool nmi_on_ = false;
    // Zustand der Logo-Schleife $80B66B (direkte Seite $02-$0E).
    std::uint16_t x1_ = 0, y1_ = 0, x2_ = 0, y2_ = 0, wobble_ = 0, fade_ = 0;
    bool loop_on_ = false;
    int loop_end_ = 0;  // letztes Bild der Schleife
    // Titelszene: Skript, Karte (Zustand) und ihre SNES-Ausgabe, ab dem Laden von Karte 97.
    script::Vm vm_;
    std::optional<Field> field_;
    std::optional<FieldSnes> snes_;
    TitleSound sound_;
    bool start_taken_ = false;  // Flag $495 kam von Start ($8EE3FB), nicht vom Skript
    enum class ExitPhase : std::uint8_t { Running, Fading, Blank, Done };
    ExitPhase exit_phase_ = ExitPhase::Running;
    int exit_counter_ = 0;  // $0B7F in $8EE563
};

}  // namespace evermore
