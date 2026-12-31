#pragma once
// Effects of script commands outside VM memory: sound, map objects, text windows, map transitions, and
// places where a command itself waits for frames in the original. The scene implements this interface;
// settings do nothing and continue immediately (the title scene's script has no wait points).
//
// Waiting: then() is the part of the command after the wait point. A scene that counts frames suspends the runner
// (Vm::suspend), calls then() after the frames, and resumes the runner (Vm::resume). Everything here operates only on
// game state, never on VRAM, OAM, or registers.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace evermore::script {

class ScriptHost {
public:
    virtual ~ScriptHost() = default;

    // Ton (engine/audio): Lied laden ($8CDABF, id ist der Skriptwert vor der Tabelle $8C87E0), Klang ($8CDA90),
    // Fade volume in and out ($8CE088, $8CE075).
    virtual void music(std::uint8_t /*id*/) {}
    virtual void sound(std::uint8_t /*id*/) {}
    virtual void volume_fade(bool /*in*/) {}
    // Set music volume ($8CE67C) and tempo ($8CE696) immediately.
    virtual void music_volume(std::uint8_t /*volume*/) {}
    virtual void music_tempo(std::uint16_t /*tempo*/) {}

    // Kartenobjekte aus Abschnitt 3 ($5C, WAIT_DEST mit Bit 8).
    virtual void set_object(int /*index*/, std::uint16_t /*target*/, bool /*immediate*/) {}
    virtual int object_count() const { return 0; }
    virtual bool object_at_target(int /*index*/) const { return true; }
    // Tile animations of the map ($62), arguments as in Field::set_tile_animation.
    virtual void set_tile_animation(int /*group*/, std::uint16_t /*start*/, std::uint16_t /*end*/) {}

    // $8085D8: ein Bild warten, Bild abschalten ($0106 = $8F), noch ein Bild warten.
    // NOLINTNEXTLINE(performance-unnecessary-value-param): overrides keep then, so pass it by value.
    virtual void screen_off(std::function<void()> then) { then(); }
    // $9094B0 sets the camera and viewport to the target; the loader rebuilds the tilemaps ($90937E).
    virtual void camera_placed() {}
    // $80858C: wait one frame (for example, $8CB1AC when closing an open text window).
    // NOLINTNEXTLINE(performance-unnecessary-value-param): overrides keep then, so pass it by value.
    virtual void wait_frame(std::function<void()> then) { then(); }

    // $8CB2F2: clear the window tiles; the transfer to VRAM waits one frame after each full $800-byte block
    // (width * height * 16 bytes).
    // NOLINTNEXTLINE(performance-unnecessary-value-param): overrides keep then, so pass it by value.
    virtual void clear_window(int /*width*/, int /*height*/, std::function<void()> then) { then(); }

    // Textfenster $034D: Rahmen setzen ($47, Felder schon im Speicher der VM), Text setzen ($51, Text-ID), leeren
    // and close ($55).
    virtual void text_box() {}
    // $8CB051 from MSGBOX: the original opens framed windows one row at a time ($8CB165, one main-loop iteration
    // each); the command returns only afterward. A frame-counting caller suspends the runner for this.
    virtual void open_window() { text_box(); }
    virtual void show_text(int /*id*/) {}
    // The font of the next texts ($9A), index for read_font.
    virtual void set_font(int /*index*/) {}
    virtual void clear_text() {}
    // $8CB1AC from CLEAR_TEXT: the original closes framed windows one row at a time (one main-loop iteration
    // each); then() is the rest of the command. A frame-counting caller suspends the runner for this.
    // NOLINTNEXTLINE(performance-unnecessary-value-param): overrides keep then, so pass it by value.
    virtual void close_window(std::function<void()> then) {
        clear_text();
        then();
    }
    // Meldung ($52): Fenster aus den Feldern im Speicher der VM aufbauen und den Text (message_text) in einem Zug
    // setzen.
    virtual void show_message(std::uint32_t /*entry*/) {}
    // The purse beside a dialogue ($9F, $A0, $A1): its window from the record $0435 in the memory of the VM and the
    // color row of its coin, the amount as text in it, and the window gone.
    virtual void open_purse() {}
    virtual void show_purse(std::uint32_t /*amount*/) {}
    virtual void close_purse() {}

    // The buy or sell ring of a shop (expressions $5A, $5B) around the figure keeper. true: it is open, the host has
    // stopped the runner and resumes it with Vm::answer(). false: no ring opened, the expression is 0, or the value the
    // host gave at once with Vm::answer() (nothing to sell).
    virtual bool open_shop_ring(std::uint16_t /*keeper*/, bool /*sell*/) { return false; }

    // Farbblende $97 ($8CE8B2, $90D36F): count Farben ab first aus dem Palettenpuffer $7E6187, je Kanal
    // (c * (256 - factor) + target * factor) >> 8 (factor 0: unchanged, 256 or more: target), then + add per channel,
    // begrenzt auf 0-31; das Ergebnis geht in die CGRAM ($8085FA), nicht in den Puffer.
    struct ColorFade {
        int add_r = 0, add_g = 0, add_b = 0, factor = 0;
        std::uint16_t target = 0;
        int first = 0, count = 0;
    };
    virtual void color_fade(const ColorFade& /*f*/) {}
    // Color cycle $B6 ($8CEC5E): length colors of a palette row (0 to 7 background, 8 to 15 sprites) from color first
    // turn by one every |speed| passes, backward with a negative speed. Speed 0 turns nothing.
    struct ColorCycle {
        int row = 0, first = 0, length = 0, speed = 0;
    };
    virtual void cycle_colors(const ColorCycle& /*c*/) {}

    // A spell cast by a script ($AC, $9E). spell is the byte offset in the spell tables ($C505FD), not a formula of the
    // ring menu.
    struct SpellCast {
        std::uint16_t caster = 0, spell = 0, strength = 0;
        std::vector<std::uint16_t> targets;
    };
    virtual void cast_spell(const SpellCast& /*c*/) {}

    // Hauptschirm, Nebenschirm, CGADSUB, CGWSEL ($82, $83 schreiben sie direkt in die Register).
    virtual void set_layers(std::array<std::uint8_t, 4> /*tm_ts_cgadsub_cgwsel*/) {}

    // Mode-7-Flug ($99, $8CEA70 -> $80BC00): eine eigene Schleife des Spiels mit eigenem Lied; der Befehl hat die
    // arguments already stored starting at $0E72. A scene showing the flight suspends the runner until it ends.
    virtual void mode7_flight() {}

    // Map transition ($8CDF5A): after screen_off, the game loads the map ($908E95) and resets the actors
    // ($8FB33F), stellt Junge und Hund an (x, y) ($8FB3E5); then() startet das Kartenskript.
    // NOLINTNEXTLINE(performance-unnecessary-value-param): overrides keep then, so pass it by value.
    virtual void change_map(int /*map*/, std::uint16_t /*x*/, std::uint16_t /*y*/, std::function<void()> then) {
        then();
    }
};

}  // namespace evermore::script
