#pragma once
// Was Skriptbefehle außerhalb des VM-Speichers bewirken: Ton, Kartenobjekte, Textfenster, Kartenwechsel und die
// Stellen, an denen ein Befehl im Original selbst auf Bilder wartet. Die Szene setzt die Schnittstelle um; die
// Vorgaben tun nichts und machen sofort weiter (so läuft die Titelszene, deren Skript keine Wartestellen braucht).
//
// Warten: then() ist der Teil des Befehls nach der Wartestelle. Eine Szene, die Bilder zählt, hält den Läufer an
// (Vm::suspend), ruft then() nach den Bildern und setzt den Läufer fort (Vm::resume). Alles hier arbeitet nur auf
// Spielzustand, nie auf VRAM, OAM oder Registern.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace evermore::script {

class ScriptHost {
public:
    virtual ~ScriptHost() = default;

    // Ton (engine/audio): Lied laden ($8CDABF, id ist der Skriptwert vor der Tabelle $8C87E0), Klang ($8CDA90),
    // Lautstärke ein- und ausblenden ($8CE088, $8CE075).
    virtual void music(std::uint8_t /*id*/) {}
    virtual void sound(std::uint8_t /*id*/) {}
    virtual void volume_fade(bool /*in*/) {}
    // Lautstärke ($8CE67C) und Tempo ($8CE696) der Musik sofort setzen.
    virtual void music_volume(std::uint8_t /*volume*/) {}
    virtual void music_tempo(std::uint16_t /*tempo*/) {}

    // Kartenobjekte aus Abschnitt 3 ($5C, WAIT_DEST mit Bit 8).
    virtual void set_object(int /*index*/, std::uint16_t /*target*/, bool /*immediate*/) {}
    virtual int object_count() const { return 0; }
    virtual bool object_at_target(int /*index*/) const { return true; }
    // Tile animations of the map ($62), arguments as in Field::set_tile_animation.
    virtual void set_tile_animation(int /*group*/, std::uint16_t /*start*/, std::uint16_t /*end*/) {}

    // $8085D8: ein Bild warten, Bild abschalten ($0106 = $8F), noch ein Bild warten.
    // NOLINTNEXTLINE(performance-unnecessary-value-param): Überschreibungen behalten then, deshalb als Wert.
    virtual void screen_off(std::function<void()> then) { then(); }
    // $9094B0 hat Kamera und Ausschnitt aufs Ziel gesetzt; der Lader füllt dabei die Tilemaps ganz neu ($90937E).
    virtual void camera_placed() {}
    // $80858C: ein Bild warten (etwa $8CB1AC beim Schließen eines offenen Textfensters).
    // NOLINTNEXTLINE(performance-unnecessary-value-param): Überschreibungen behalten then, deshalb als Wert.
    virtual void wait_frame(std::function<void()> then) { then(); }

    // $8CB2F2: Kacheln des Fensters leeren; die Übertragung ins VRAM wartet nach jedem vollen Block von $800 Byte
    // ein Bild (Breite * Höhe * 16 Byte).
    // NOLINTNEXTLINE(performance-unnecessary-value-param): Überschreibungen behalten then, deshalb als Wert.
    virtual void clear_window(int /*width*/, int /*height*/, std::function<void()> then) { then(); }

    // Textfenster $034D: Rahmen setzen ($47, Felder schon im Speicher der VM), Text setzen ($51, Text-ID), leeren
    // und schließen ($55).
    virtual void text_box() {}
    // $8CB051 aus MSGBOX: gerahmte Fenster fährt das Original Zeile für Zeile auf ($8CB165, je ein Durchlauf der
    // Hauptschleife), der Befehl kehrt erst danach zurück. Wer Bilder zählt, hält dafür den Läufer an.
    virtual void open_window() { text_box(); }
    virtual void show_text(int /*id*/) {}
    // The font of the next texts ($9A), index for read_font.
    virtual void set_font(int /*index*/) {}
    virtual void clear_text() {}
    // $8CB1AC aus CLEAR_TEXT: gerahmte Fenster fährt das Original Zeile für Zeile zu (je ein Durchlauf der
    // Hauptschleife), then() ist der Rest des Befehls. Wer Bilder zählt, hält dafür den Läufer an.
    // NOLINTNEXTLINE(performance-unnecessary-value-param): Überschreibungen behalten then, deshalb als Wert.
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
    // (c * (256 - factor) + target * factor) >> 8 (factor 0: unverändert, ab 256: target), dann + add je Kanal,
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
    // Argumente schon ab $0E72 abgelegt. Wer den Flug zeigt, hält den Läufer an, bis er vorbei ist.
    virtual void mode7_flight() {}

    // Kartenwechsel ($8CDF5A): nach screen_off lädt das Spiel die Karte ($908E95), setzt die Figuren zurück
    // ($8FB33F), stellt Junge und Hund an (x, y) ($8FB3E5); then() startet das Kartenskript.
    // NOLINTNEXTLINE(performance-unnecessary-value-param): Überschreibungen behalten then, deshalb als Wert.
    virtual void change_map(int /*map*/, std::uint16_t /*x*/, std::uint16_t /*y*/, std::function<void()> then) {
        then();
    }
};

}  // namespace evermore::script
