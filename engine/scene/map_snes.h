#pragma once
// SNES-Ausgabe einer Karte mit Skripten (Zustand: scene/script_map): Kartenausgabe (FieldSnes), Figuren (PlayerSnes),
// OBJ-Farben, Textanzeige auf BG3 mit den HUD-Kästen und die Schirme. Ein Wert: die Übergabe an die nächste Szene nimmt
// ihn als Ganzes mit, wie im Original dieselbe Hauptschleife auf denselben Resten weiterläuft. Alles hier dient der
// Gleichheit mit dem Original; eine Ausgabe ohne SNES-Grenzen zeichnet Karte, Textfenster und Figuren direkt.
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/actors.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/player_snes.h"
#include "scene/text_screen.h"
#include "scene/text_screen_snes.h"
#include "sprite/obj_palette_snes.h"

namespace evermore {

class MapSnes {
public:
    // rom: Sprite-Daten, Paletten, Fensterkachel und HUD-Grafik; muss länger leben als die Ausgabe.
    explicit MapSnes(Bytes rom);

    // Neues Spiel nach der Namenseingabe (before: deren Bild): Reste im VRAM, OBJ-Farben und OAM, HUD-Grafik,
    // Fensterkacheln $3FE/$3FF und der Spiegel der BG3-Tilemap.
    void new_game(const PpuState& before);
    // Einstieg aus einem Abzug (field: nach Field::restore_from_wram): Karte, Figuren, OBJ-Farben, BG3 und Schirme so,
    // wie das Bild base und das WRAM-Abbild sie zeigen.
    void restore(const Field& field, evermore::span<const std::uint8_t> wram, const PpuState& base);

    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ ab load_map gesetzt.
    FieldSnes& map() { return *map_; }
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ ab load_map gesetzt.
    const FieldSnes& map() const { return *map_; }
    bool has_map() const { return map_.has_value(); }
    // Kartenlader: neue Kartenausgabe auf dem VRAM vor dem Laden und den Resten der vorigen Karte.
    void load_map(const Field& field, FieldCarry carry, evermore::span<const std::uint8_t> vram_before);
    void drop_map() { map_.reset(); }

    TextScreenSnes& text() { return text_; }
    const TextScreenSnes& text() const { return text_; }
    PlayerSnes& figures() { return figures_; }
    const PlayerSnes& figures() const { return figures_; }
    const PpuState& before() const { return before_; }
    // TM, TS, CGADSUB, CGWSEL: Lader, $82 und $83 schreiben sie direkt in die Register.
    std::array<std::uint8_t, 4> layers{};

    // Kartenlader in der Zwangsaustastung ($90CBCD, $90D043, $808E99): colors sind die OBJ-Farben, die er aus dem
    // Palettenpuffer lädt. Wirksam mit apply_loader_output(), bevor die Ausgabe wieder Figuren oder Farben schreibt.
    void request_loader_output(std::vector<std::uint16_t> colors) { loader_colors_ = std::move(colors); }
    void apply_loader_output();
    // Palette ptr (Bank $90) in OBJ-Zeile row ($90CFDB, Ringmenü), mit dem nächsten NMI im CGRAM.
    void load_obj_palette(int row, std::uint16_t ptr) { obj_colors_.load(row, ptr, false); }
    // HUD-Farben (CGRAM 8-15), wenn die Szene sie ändert (Game Over).
    void set_hud_colors(const std::array<std::uint16_t, 8>& colors) {
        std::copy(colors.begin(), colors.end(), before_.cgram.begin() + 8);
    }
    // CGRAM-Farben 128 bis 255, wie die PPU sie hat.
    const std::array<std::uint16_t, 128>& obj_colors() const { return obj_colors_.cgram; }
    // CGRAM-Warteschlange der OBJ-Farben ($8085FA): kommt mit dem nächsten NMI ins CGRAM.
    void queue_colors(const std::vector<ObjColorUpload>& uploads);
    // NMI am Bildanfang: was das vorige Bild bestellt hat, geht an die PPU.
    void nmi();

    // Figuren und OBJ-Farben auf ein Bild, das nicht die Karte ist (Statusseiten).
    void write_sprites(PpuState& s) const {
        figures_.write(s);
        obj_colors_.write(s);
    }
    // Rückweg aus einem Menübild ($8EE08B, $9092CC, $8CAED7) auf dem, was es hinterlässt: Kartengrafik und Tilemaps
    // neu, Fenstersystem neu mit dem Rahmenstil style, HUD-Grafik; die Kästen zeichnet danach put_hud_box.
    void return_from_menu(const Field& field, const PpuState& menu, std::uint16_t style);

    // Ende des Flugs ($80BC26-$80BC72, dann $8EE08B und $8CAED7): VRAM leer, CGRAM ab Farbe 16 leer, Sprite-Tabellen
    // neu, Register der Karte, HUD-Grafik und Fenstersystem mit dem Rahmenstil style; die Kästen zeichnet danach
    // put_hud_box. Die Kartengrafik lädt das Original nicht neu, das tut erst der nächste Kartenwechsel.
    void return_from_flight(std::uint16_t style);

    // HUD-Kästen auf BG3: Fläche leeren ($8F8A20, Zeilen 24-27) und einen Kasten zeichnen ($8F87D4).
    void clear_hud_area();
    void put_hud_box(const Field::Hud& box);
    // Der Kasten ohne Zahlen: so zeichnet ihn $8F87D4, die Zahlen folgen erst nach beiden Kästen (put_hud_hp).
    void put_hud_frame(const Field::Hud& box);
    // Nur die Zahlen "HP/max" eines Kastens ($8F911A) und seine Ladezeile ($8F8ABA).
    void put_hud_hp(const Field::Hud& box);
    void put_hud_charge(const Field::Hud& box, bool solid, int percent);

    // Bild im SNES-Format: Reste der vorigen Szene, Karte, Figuren, OBJ-Farben, Schirme, Textanzeige.
    // memory: WRAM image with the window records.
    void compose(const Field& field, std::uint8_t inidisp, const TextScreen& text,
                 evermore::span<const std::uint8_t> memory, PpuState& out);

private:
    Bytes rom_;
    std::optional<FieldSnes> map_;
    PlayerSnes figures_;
    ObjPaletteSnes obj_colors_;
    std::optional<std::vector<std::uint16_t>> loader_colors_;
    TextScreenSnes text_;
    HudAssets hud_;  // HUD-Zeichen und -Farben ($CF86E6), auch ohne sichtbares HUD im VRAM
    PpuState before_;
};

}  // namespace evermore
