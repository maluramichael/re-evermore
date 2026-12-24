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
#include <functional>
#include <vector>
#include "re/optional.h"

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/ppu_writer.h"
#include "scene/snes_frame.h"
#include "scene/title_script.h"
#include "scene/title_script_actors.h"
#include "script/vm.h"
#include "sprite/obj_palette_snes.h"
#include "sprite/sprite_snes.h"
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
    Room title_room_data;                           // Karte 97
    std::vector<std::uint8_t> hud_char_3fe;         // $C4:3E94, 16 Byte: Zeichen $3FE (die Titelszene lädt es mit)
    std::uint8_t blank_fill = 0, blank_fill2 = 0;   // Bytes an $8CAFD9/$8CAFDB: VRAM $3FF0 und $3FE0 (16 Byte)
};

// Liest die Daten aus der kopflosen Europa-ROM. Wirft bei zu kurzer oder falscher ROM.
BootData extract_boot(Bytes rom);

class BootScene {
public:
    // rom: für die Skript-VM der Titelszene (Startskript von Karte 97) und die Figuren. rng_seed: Zufall $0133-$0139
    // beim Start der Titelszene (Bild 506). Auf echter Hardware hängt er von PPU-Zählern und offenem Bus beim
    // Einschalten ab ($8081A1); Vorgabe ist der Stand im Orakel (Mesen2, RAM mit Nullen).
    static constexpr std::array<std::uint16_t, 4> kOracleRngSeed = {0x75FA, 0xEF97, 0xB9C8, 0xB6CD};
    // Restart: der Neustart nach dem Game Over ($8084C9, Bootart 1): das Logo ($80B5B1) beenden B, Y, Select, Start,
    // A, X, L oder R, und nach dem Logo folgt gleich der Titel (der Treiber wird nicht neu hochgeladen).
    enum class Kind : std::uint8_t { PowerOn, Restart };
    BootScene(const BootData& data, Bytes rom, std::array<std::uint16_t, 4> rng_seed = kOracleRngSeed,
              Kind kind = Kind::PowerOn);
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
    // Ton: alle Befehle an den Tontreiber bis zum laufenden Bild (out, je mit seinem Bild im Takt des Originals:
    // Aufbau 386/387, Lader 422/505, Takte im Bild davor, Ausblenden zwei Bilder vor der Helligkeit; ohne Ruckler,
    // außer rng_source liefert sie), Lautstärke, Lied; nach dem Ausblenden ist die Musik aus (faded_out).
    const TitleSound& sound() const { return sound_; }
    // Übergabe an die nächste Karte (Bank $7F, Streaming-Puffer der Titelszene).
    FieldCarry carry() const { return snes_ ? snes_->carry() : FieldCarry{}; }
    // Karte der Titelszene (Zustand mit Palettenpuffer $7E6187), nullptr vor dem Laden; Übergabe an die nächste Szene.
    const Field* title_field() const { return field_ ? &*field_ : nullptr; }
    // Spielzustand der Titelszene (Skriptvariablen, Kamera, Helligkeit, Figuren) im Speicher der VM.
    const script::Vm& script() const { return vm_; }
    // Was ein Durchlauf des Originals von der CPU-Zeit übernimmt: den Zufall ($0133-$0139), den das Spiel auch in der
    // Leerlaufschleife $8F97C8 zieht, so oft die übrige Zeit des Bildes reicht (ein- bis viermal), und die Zahl der
    // Bilder seit dem vorigen Durchlauf ($0100, mehr als 1 unter Last ab dem Blitz). Beides lässt sich ohne
    // CPU-Zeitmodell nicht vorhersagen; die Szene zieht in der Leerlaufschleife nicht und braucht ein Bild je Takt.
    // Vor jedem Takt darf der Aufrufer beides setzen (tick wie $0B19 nach dem Hochzählen; true = übernehmen), die Tests
    // mit dem Stand des Orakels.
    struct PassInput {
        std::array<std::uint16_t, 4> rng{};
        int frames = 1;
    };
    using RngSource = std::function<bool(std::uint32_t tick, PassInput& in)>;
    void set_rng_source(RngSource source) { rng_source_ = std::move(source); }
    // SNES-Ausgabe der Figuren (OAM-Schatten, Platzlisten) für Prüfungen.
    const SpriteSnes& sprites() const { return sprites_; }
    // CGRAM-Aufträge, die der NMI am Ende des letzten step() gesendet hat, in ihrer Reihenfolge.
    const std::vector<ObjColorUpload>& color_uploads() const { return color_uploads_; }
    // Figuren und Blitze der Titelszene (ab dem Laden der Karte), für Prüfungen.
    const TitleActors* title_actors() const { return actors_ ? &*actors_ : nullptr; }

    // Wie weit die Szene das Original nachbaut (tests/test_title.cpp, Takt für Takt mit nmi.txt): Register, VRAM,
    // CGRAM und OAM in jedem Bild bis kLastFrame (ohne Eingabe; die Ladebilder 387-506 in der Zwangsaustastung nur in
    // den Registern, und das VRAM nicht in Bildern, in denen der NMI mitten in einen Takt fiel). Danach (letzter Takt
    // $809 mit dem HUD aus UPD_LAYERS, Übergang zur Vorführung) offen. Mit Start bis zum abgeschalteten Bild.
    // kSliceChecked: bis hier auch die Prüfpunkte des Slice-Orakels einzeln (dahinter verliert das Original Takte).
    static constexpr int kLastFrame = 2616;
    static constexpr int kSliceChecked = 1635;

private:
    void reset_registers();
    // Neustart: Knopf im Logo und der Sprung vom Ende des Logos zum Aufbau des Titels.
    void restart_logo(std::uint16_t pad_new);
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
    void title_load_script();
    void title_load_map();
    void title_tick(bool first, std::uint16_t pad_new);
    void title_exit_fade();
    void copy_map_vram();
    void title_sprites(int tile_changes);
    void title_sprites_nmi();

    const BootData& d_;
    Bytes rom_;
    PpuState ppu_;
    PpuRegWriter writer_;
    TilemapMirror bg3_;  // $7F:C800, BG3-Tilemap der Engine-Initialisierung
    NmiShadows sh_;      // Schattenregister im WRAM ($0106, $010E-$011D, $0122-$0124)
    Kind kind_ = Kind::PowerOn;
    int skip_fade_ = -1;  // Stufen bis zum Abschalten nach einem Knopf im Logo ($80B708), -1 = keiner
    bool skipped_ = false;
    int frame_ = 1;
    int lost_ = 0;  // Bilder, die das Original länger brauchte (PassInput::frames, nur mit rng_source)
    bool nmi_on_ = false;
    // Zustand der Logo-Schleife $80B66B (direkte Seite $02-$0E).
    std::uint16_t x1_ = 0, y1_ = 0, x2_ = 0, y2_ = 0, wobble_ = 0, fade_ = 0;
    bool loop_on_ = false;
    int loop_end_ = 0;  // letztes Bild der Schleife
    // Titelszene: Skript, Karte (Zustand) und ihre SNES-Ausgabe, ab dem Laden von Karte 97.
    script::Vm vm_;
    re::optional<Field> field_;
    re::optional<FieldSnes> snes_;
    re::optional<TitleHost> title_host_;  // Wirt der Skriptbefehle, zeigt auf field_
    TitleSound sound_;
    std::array<std::uint16_t, 4> rng_seed_;
    RngSource rng_source_;
    SpriteSnes sprites_;
    ObjPaletteSnes obj_pal_;
    re::optional<TitleActors> actors_;
    std::vector<ObjColorUpload> color_uploads_;
    bool start_taken_ = false;  // Flag $495 kam von Start ($8EE3FB), nicht vom Skript
    enum class ExitPhase : std::uint8_t { Running, Waiting, Fading, Blank, Done };
    ExitPhase exit_phase_ = ExitPhase::Running;
    int exit_counter_ = 0;  // $0B7F in $8EE563
};

}  // namespace evermore
