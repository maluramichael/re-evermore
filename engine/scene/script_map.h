#pragma once
// Karte mit Skripten: die Hauptschleife des Spiels ($8EE3EF) mit Skript-VM und deren Wirt (script::ScriptHost), geteilt
// vom Vorspann (scene/intro) und der Kartenszene (game/field_stage). Der Vorspann läuft ohne Tasten als Film, auf der
// Karte steuern die Tasten die Spielerfigur.
//
// Zustand mit Bedeutung: Speicher der VM (Variablen, Slots, Kamera, Helligkeit, Textfensterstruktur, Figurenblöcke),
// Karte (Field), Textfenster (TextScreen), Figuren (ActorEngine, scene/actors.h), Ton als Befehle mit Bildnummer. Die
// SNES-Ausgabe steht in MapSnes (scene/map_snes); hier wird sie nur beauftragt.
//
// Takt wie im Original: ein Bild ist ein Durchlauf der Hauptschleife. Befehle, die im Original selbst auf Bilder
// warten, unterbrechen den Läufer: Bildwarten ($80858C, $8085D8), Texte (je Pause und langsamer Glyphe ein innerer
// Durchlauf ohne Läufer, $1438) und Kartenwechsel (Lader in der Zwangsaustastung). Rechenzeit des Originals (Lied
// laden, Lader) baut die Engine nicht nach (docs/plan.md, verlorene Takte).
//
// Bildnummer F wie im Orakel (Mesen ppu.frameCount, PAL).
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/actors.h"
#include "scene/effect_script.h"
#include "scene/field.h"
#include "scene/field_page.h"
#include "scene/field_ring.h"
#include "scene/field_target.h"
#include "scene/flight.h"
#include "scene/flight_snes.h"
#include "scene/game_over.h"
#include "scene/game_over_snes.h"
#include "scene/leave_fade.h"
#include "scene/map_handover.h"
#include "scene/map_snes.h"
#include "scene/name_entry_snes.h"
#include "scene/page_snes.h"
#include "scene/pass_seam.h"
#include "scene/ring_snes.h"
#include "scene/sound_command.h"
#include "scene/text_screen.h"
#include "script/host.h"
#include "script/vm.h"
#include "text/font.h"
#include "text/window.h"
#include "text/window_snes.h"
#include "world/room.h"

namespace evermore {

class ScriptMap : public script::ScriptHost {
public:
    using RoomLookup = std::function<const Room*(int map)>;
    static constexpr std::uint16_t kSong = 0x0E4D;

    // Spiel auf einer Karte: memory ist der Spielzustand (128 KiB, $7E0000 bei 0, ohne laufendes Skript), from Karte
    // und Ausgabe, wie die vorige Szene sie hinterlässt. rom, die Karten aus rooms, die Tabellen des Ringmenüs und
    // das Menübild seiner Seiten und die Daten des Flugs müssen länger leben.
    ScriptMap(Bytes rom, RoomLookup rooms, span<const std::uint8_t> memory, const MapHandover& from, int frame,
              const menu::RingRom& ring_tables, const NameEntryData& menu_screen, const FlightData& flight_data);
    // Die Skriptbefehle zeigen auf die Szene: nicht kopierbar (game/field_stage spielt für Schnappschüsse nach).
    ScriptMap(const ScriptMap&) = delete;
    ScriptMap& operator=(const ScriptMap&) = delete;
    PassSeam before_figures;  // leer im Spiel; läuft auch beim Start eines Flugs ($0E72 = Art), vor dem Aufbau
    void teleport(int map, std::uint16_t x, std::uint16_t y);  // game/teleport.h; before the first step
    // Ein Bild weiter; buttons: Pad-Bits (scene/pad.h). Ohne Spielerfigur beenden sie nur Pausen und Knopfwarten.
    void step(std::uint16_t buttons);
    int frame() const { return frame_; }
    // Flug der Fluchtkapsel ($99, script_map_flight.cpp): die Karte steht, je Bild ein Durchlauf; flight() ist er.
    bool flying() const { return flight_.has_value(); }
    const Flight* flight() const { return flight_ ? &*flight_ : nullptr; }
    const NameEntryState* name_input() const { return naming_ ? &naming_->logic() : nullptr; }  // Skript $7F
    // Das Game Over nach dem Tod des Jungen, sonst nullptr; mit Phase Done ist die Karte zu Ende.
    const GameOver* game_over() const { return over_ ? &*over_ : nullptr; }
    // START ends the demo: the fade out of the map loop, otherwise nullptr.
    const LeaveFade* leaving() const { return leaving_ ? &*leaving_ : nullptr; }
    const script::Vm& script() const { return vm_; }
    void recover_gaps();  // im Spiel: ein Skript mit Lücke endet, Fenster zu, Figuren frei (script::Vm::gap)
    int map() const { return vm_.r16(script::kMap); }
    const Field& field() const { return *field_; }  // NOLINT(bugprone-unchecked-optional-access): Karte geladen
    const FieldSnes& field_snes() const { return out_.map(); }
    const TextWindow& text() const { return text_.main.content; }
    bool text_shown() const { return text_.main.open; }
    // Figuren der Zeichenkette $3DDF (Adresse) in ihrer Reihenfolge.
    std::vector<std::uint16_t> figures() const;
    // Der Figurendurchlauf mit den Ereignissen und Zweigen ohne Nachbau des letzten Bildes.
    const FieldActors& actors() const { return actors_.figure_pass(); }
    FieldActors& actors() { return actors_.figure_pass(); }
    const std::vector<SoundCommand>& apu_commands() const { return apu_; }
    std::array<std::uint8_t, 4> layers() const { return out_.layers; }
    // What flies or shines at figures in the last pass ($90DBC1, $9081F0), for the display list and the wide picture.
    std::vector<ShotSprite> shot_sprites() const;
    // Ringmenü offen, angefordert oder eine seiner Seiten: Videobilder ohne Durchlauf der Hauptschleife.
    bool in_ring() const {
        return (ring_ && ring_->active()) || page_ || ring_after_message_ || FieldRing::requested(vm_.mem);
    }
    bool choosing() const { return choosing_.has_value(); }              // a text waits for an answer
    const FieldRing* ring() const { return ring_ ? &*ring_ : nullptr; }  // nullptr ohne Spielerfigur (Film)
    // Ein gewöhnliches Kartenbild: weder der Flug noch ein Menübild (Breitbild, scene/wide_view).
    bool plain_field() const { return !flight_ && !(page_ && page_->on_menu_screen()); }
    // Lied, das gerade läuft (Nummer der .spc wie $0E4D), 0 = keins.
    int song() const { return vm_.r16(kSong); }
    // Bild F im SNES-Format (am NMI gebaut, MapSnes::compose).
    const PpuState& ppu() const { return shown_; }
    // Karte, Ausgabe und Textanzeige am Ende des letzten Durchlaufs, vor dem NMI, der ihn ins Bild bringt.
    MapHandover handover() const;
    // Gleiche Szene noch einmal, nullptr, solange ein Befehl auf Bilder wartet oder ein Text läuft (zeigt auf diese).
    std::unique_ptr<ScriptMap> copy() const;
    void set_save_ram(const Sram& ram, std::function<void(const Sram&)> saved);

    CollisionGrid grid() const;  // Kollisionsraster der Karte (auch für die Wegfindung des Autopiloten)
    // ScriptHost
    void music(std::uint8_t id) override;
    void sound(std::uint8_t id) override;
    void volume_fade(bool in) override;
    void music_volume(std::uint8_t volume) override;
    void music_tempo(std::uint16_t tempo) override;
    void set_object(int index, std::uint16_t target, bool immediate) override;
    void set_tile_animation(int group, std::uint16_t start, std::uint16_t end) override;
    int object_count() const override;
    bool object_at_target(int index) const override;
    void screen_off(std::function<void()> then) override;
    void wait_frame(std::function<void()> then) override;
    void camera_placed() override;
    void clear_window(int width, int height, std::function<void()> then) override;
    void text_box() override;
    void open_window() override;
    void show_text(int id) override;
    void set_font(int index) override;
    void clear_text() override;
    void close_window(std::function<void()> then) override;
    void show_message(std::uint32_t entry) override;
    void open_purse() override;
    void show_purse(std::uint32_t amount) override;
    void close_purse() override;
    bool open_shop_ring(std::uint16_t keeper, bool sell) override;
    void set_layers(std::array<std::uint8_t, 4> v) override;
    void color_fade(const ColorFade& f) override;
    void cycle_colors(const ColorCycle& c) override;
    void change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) override;
    void mode7_flight() override;

protected:
    // Noch ohne Karte: wer so beginnt, lädt sie mit load_map (Vorspann, neues Spiel).
    ScriptMap(Bytes rom, RoomLookup rooms, span<const std::uint8_t> memory, MapSnes out, int frame);
    void loader_hud();  // $9092B1: das HUD des Laders (Kästen, HP, Ladezeile)
    // Zu Beginn jedes Durchlaufs (nach $0B19++, vor dem Läufer).
    virtual void pass_begins() {}
    // Ergebnis des Kartenladers $908E95, soweit Skripte, Kamera und Ausgabe es lesen.
    void load_map(int map, FieldCarry carry, span<const std::uint8_t> vram_before);
    void compose();

    // Kollisionsraster vor dem Laden der Karte (das neue Spiel stellt Junge und Hund auf das der Karte davor).
    struct GridBefore {
        std::vector<std::uint16_t> cells;
        std::vector<Stamp> stamps;
        int width = 0, height = 0, base = 0;
    };

    Bytes rom_;
    script::Vm vm_;
    ActorEngine actors_;
    MapSnes out_;
    GridBefore grid_before_;
    int first_pass_frame_ = 0;  // davor steht die Hauptschleife noch (Lader des neuen Spiels)

private:
    struct Wait {
        bool nmi = true;              // NMI läuft in diesem Bild (aus beim Lied laden)
        std::function<void()> after;  // nach dem Bild, vor dem nächsten
    };
    enum class TextStep : std::uint8_t { Pass, Wait, Done };

    WindowPlacement placement(const ScriptWindow& w) const { return window_placement(vm_.mem, w.record); }
    void sync_field_camera();
    void request_loader_output();
    void begin_pass();
    void end_pass();
    void figure_pass();
    void start_triggers();
    void start_event(const FieldEvent& event);
    void glow_pass();
    void charge_rows();
    void redraw_hp(std::uint16_t figure);
    void finish_pass();
    // Ringmenü (script_map_ring.cpp): true, wenn dieses Bild dem Ring gehört.
    bool ring_pass();
    void open_ring(menu::RingOwner owner);
    void ring_frame(const menu::RingStep& step);
    // Ein Bild ohne Durchlauf: Kamera, Streaming und, mit compose_figures, draws, HUD-Figur und Figuren.
    void standing_frame(span<const SpriteDraw> draws, bool compose_figures);
    void open_ring_title();
    void close_ring();
    void open_second_window();
    void close_shop_windows();
    std::vector<SpriteDraw> run_effect_scripts();
    void start_target(std::uint16_t mode, std::uint16_t first);
    void start_item_target(std::uint16_t item);
    void target_frame();
    void show_target(bool title);
    // Ein Bild einer Statusseite; false, wenn sie in diesem Bild aufs Feld zurückgekehrt ist.
    bool page_frame();
    void leave_page();
    void message_pass();
    // Flug (script_map_flight.cpp): ein Durchlauf seiner Schleife und der Weg zurück.
    void flight_frame();
    void leave_flight();
    void restore_after_flight(int box);
    void open_name_input(std::uint16_t operand);  // $7F (script_map_naming.cpp), der Befehl wartet bis zum Ende
    void name_input_frame();
    void search_paths();
    // Tod (script_map_death.cpp): Heilbefehl $95, Beginn und je Bild ein Schritt des Game Over.
    void install_heal_op();
    void start_game_over();
    void lay_down();
    void game_over_frame();
    void leave_frame();
    void play_figure_sounds();
    void draw_hud_boxes(int next);
    void inner_pass();
    void continue_pass();
    void after_runner();
    void wait_frames(int n, bool nmi, const std::function<void()>& then);
    // Ein Schritt des Zufahrens bzw. Auffahrens eines gerahmten Fensters (script_map_text.cpp).
    void close_pass();
    void open_pass();
    bool start_choice(int first);
    void open_script_page(std::unique_ptr<Page> page);
    void script_page_frame();
    void writer_frame();  // ein Bild, solange der Textsetzer läuft
    void choice_pointer(bool shown);
    void choice_pass();
    TextStep advance_text();
    TextStep run_writer();
    // Warten auf einen Knopf im Text ($8CA605, $8CA66A).
    TextStep wait_for_button();
    bool take_confirm();
    bool framed_window(const ScriptWindow& w) const;
    void more_mark(bool shown);
    void sync_text_from_vm(ScriptWindow& w);
    void sync_text_to_vm(const ScriptWindow& w);
    void send_apu(std::uint8_t cmd, std::uint16_t param);
    void play_sound(std::uint16_t command);
    void volume_step();

    Font font_;
    TextScreen text_;                // Textfenster der Skripte; writer, choice and rolling belong to its main window
    std::optional<FieldRing> ring_;  // nur mit Spielerfigur
    RingSnes ring_out_;
    std::optional<FieldTarget> target_;  // Zielwahl, solange der Ring dafür ruht
    std::optional<ItemUse> item_;        // the item target_ is chosen for, otherwise the target of the Targeting entry
    std::vector<ShotSprite> effect_sprites_;  // of the last pass
    std::optional<FieldPage> page_;           // Statusseite nach dem Ring
    std::optional<PageSnes> page_out_;        // mit ring_ gesetzt
    // Ring, der auf das Bild wartet, in dem eine laufende Meldung zugeht ($8CC906).
    std::optional<menu::RingOwner> ring_after_message_;
    bool ring_window_closing_ = false;  // das Titelfenster geht mit dem nächsten Bild aus der Tilemap
    RoomLookup rooms_;
    const Room* room_ = nullptr;
    std::optional<Field> field_;
    std::optional<TextWriter> writer_;
    int pause_left_ = 0;
    std::optional<TextStop> button_wait_;  // der Text wartet auf einen Knopf
    struct Closing {
        int rows;  // so hoch steht das Fenster noch
        std::function<void()> then;
    };
    std::optional<Closing> closing_;  // ein gerahmtes Fenster fährt zu
    // Auswahl im Textfenster ($8CAB84): gewählte Zeile; je Bild eine Runde mit eigener Tastenwiederholung.
    struct Choosing {
        int line = 0;
        KeyRepeat repeat{0xDF00};
    };
    std::optional<Choosing> choosing_;
    // Speichermenü ($8C), eigene Kopie der Spielstände (Schnappschüsse spielen das Speichern nach); saved_: nach außen.
    std::optional<Sram> save_ram_;
    std::uint8_t sound_option_ = 1;  // $306000 auch ohne Spielstände: die Seite Control Prefs zeigt und schaltet es
    std::function<void(const Sram&)> saved_;
    bool script_page_ = false;                             // die offene Seite gehört einem Skriptbefehl, nicht dem Ring
    std::array<std::uint16_t, 128> colors_before_page_{};  // OBJ-Farben der Karte, für den Rückweg
    std::optional<int> opening_;               // ein gerahmtes Fenster fährt auf: so viele Zeilen kommen als nächste
    const FlightData* flight_data_ = nullptr;  // nur mit Spielerfigur
    std::optional<Flight> flight_;
    std::optional<FlightSnes> flight_out_;  // mit flight_ gesetzt
    std::optional<NameEntryScene> naming_;
    std::uint16_t naming_buffer_ = 0;  // Namenspuffer der laufenden Eingabe im Speicher der VM
    std::optional<GameOver> over_;
    std::optional<GameOverSnes> over_out_;  // mit over_ gesetzt, außer ohne Bild beim Tod
    std::optional<LeaveFade> leaving_;
    int clear_waits_ = 0;
    TextStep text_step_ = TextStep::Done;
    std::vector<Wait> waits_;  // ausstehende Bildwarten, vorn das nächste
    // Rest eines Durchlaufs nach einem Bildwarten außerhalb des Läufers (HUD-Kästen, $8F87D4 -> $80858C).
    std::function<void()> pass_rest_;
    bool nmi_ = true;
    bool player_ = false;  // die Tasten steuern (Karte), sonst läuft ein Film ohne Tasten (Vorspann)
    // The map runs whole passes like in the game: figures with triggers, camera on the boy, path search. The demo of
    // the title does, its scripts walk the boy over maps of the game.
    bool plays_map() const;
    std::uint16_t buttons_ = 0;  // Tasten des laufenden Bildes
    std::vector<SoundCommand> apu_;
    int frame_ = 0;
    int last_figure_frame_ = 0;  // Bild des vorigen Figurendurchlaufs (Verzugszähler $8FDBFD)
    PpuState shown_;
};

}  // namespace evermore
