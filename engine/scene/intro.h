#pragma once
// Vorspann (Slice 1, Schritt S5, docs/plan.md): Podunk 1965 (Karte 49), Villa 1965 (2), Kino 1995 (50), Villa 1995 (3),
// Labor und Omnitopia (70) bis "Now what?", gesteuert von den Skripten des Spiels in der Skript-VM.
//
// Zustand mit Bedeutung: Speicher der VM (Variablen, Slots, Kamera, Helligkeit, Textfensterstruktur, Figurenblöcke),
// Karte (Field), Textfenster (TextWindow), Figuren (ActorEngine, scene/actors.h), Ton als Befehle mit Bildnummer. Die
// SNES-Ausgabe: Karte FieldSnes, Textfenster auf BG3 (text/window_snes), Figuren PlayerSnes und ObjPaletteSnes.
//
// Takt wie im Original: ein Bild ist ein Durchlauf der Hauptschleife ($8EE3EF). Befehle, die im Original selbst auf
// Bilder warten, unterbrechen den Läufer (script::ScriptHost): Bildwarten ($80858C, $8085D8), Texte (je Pause und
// langsamer Glyphe ein innerer Durchlauf ohne Läufer, $1438), Lied laden (NMI aus) und Kartenwechsel (Lader in der
// Zwangsaustastung). Die Dauer der beiden letzten hängt an der CPU-Zeit des Originals; sie steht gemessen in
// intro.cpp (Mitschnitt secret-of-evermore-re/tools/mesen/intro_trace.lua), wie die Ladebilder der Titelszene.
//
// Bildnummer F wie im Orakel (Mesen ppu.frameCount, PAL).
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/actors.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/player_snes.h"
#include "scene/sound_command.h"
#include "scene/text_screen.h"
#include "scene/text_screen_snes.h"
#include "script/host.h"
#include "script/vm.h"
#include "sprite/obj_palette_snes.h"
#include "text/font.h"
#include "text/window.h"
#include "text/window_snes.h"
#include "world/room.h"

namespace evermore {

// SNES-Ausgabe, Teil des Kartenladers: die Zeilen 28-31 der BG3-Tilemap ($1700-$17FF), die $8CB397 nie hochlädt,
// kommen aus vram_before; die Fensterkacheln dahinter bleiben stehen. bg3 und vram_before sind VRAM-Abbilder.
void restore_bg3_hidden_rows(std::span<const std::uint8_t> vram_before, std::span<std::uint8_t> bg3);

class IntroScene final : public script::ScriptHost {
public:
    static constexpr int kFirstMap = 49;
    // Karten des Vorspanns in der Reihenfolge der Kartenwechsel; der Aufrufer liest sie vor dem Spieltakt (read_room
    // wirft bei kaputten Daten) und reicht sie über RoomLookup herein.
    static constexpr std::array<int, 5> kMaps = {49, 2, 50, 3, 70};
    using RoomLookup = std::function<const Room*(int map)>;
    // Im Orakel lädt das Spiel Karte 49 in Bild 2619 (neues Spiel, Lader in der Zwangsaustastung); der erste
    // Durchlauf der Hauptschleife ist dort Bild 2647. Gemessen (secret-of-evermore-re
    // tools/mesen/intro_loader_waits.lua): bis Bild 2645 nur Rechenzeit, die baut die Engine nicht nach (docs/plan.md,
    // verlorene Takte); danach zwei echte Wartestellen ($80858C aus $8F889E und $8F894C): das HUD-Zeichnen $8F8979 im
    // Lader, weil $0B29 Bit 0 von der Namenseingabe noch steht. Die späteren Lader (Karten 2, 50, 3, 70) warten nicht
    // selbst; Ausschalten und Bildwarten danach gehören zu Skriptbefehlen.
    static constexpr int kOracleLoadFrame = 2619;

    // rom: Skripte, Texte (muss länger leben als die Szene), rooms: die Karten aus kMaps (ebenso). memory: Speicher der
    // VM beim Verlassen der Namenseingabe (128 KiB, $7E0000 bei 0), before: Bild dabei (VRAM-Reste, Farben).
    // load_frame: Bild, in dem das neue Spiel Karte 49 lädt; bis zum ersten Durchlauf bleibt das Bild abgeschaltet.
    // carry: SNES-Ausgabe der Titelkarte (Bank $7F, Streaming-Puffer) getrennt vom Spielzustand; nullptr: aus memory
    // (ein WRAM-Abzug enthält beides).
    IntroScene(Bytes rom, RoomLookup rooms, std::span<const std::uint8_t> memory, const PpuState& before,
               int load_frame = kOracleLoadFrame, const FieldCarry* carry = nullptr);
    // Speicher der VM nach Titel und Namenseingabe, wenn kein Abzug vorliegt: Flag $492 ohne Spielstand, Kamera wie am
    // Ende der Titelszene (Abzug Prüfpunkt 20: $BF, $59, $242B = $200, $242F = $10).
    static std::vector<std::uint8_t> start_memory(bool save_present);
    IntroScene(const IntroScene&) = delete;
    IntroScene& operator=(const IntroScene&) = delete;

    // Ein Bild weiter.
    void step();
    int frame() const { return frame_; }
    // Takt ($0B19) des ersten Durchlaufs: der Zähler aus dem übergebenen Speicher plus eins.
    std::uint32_t first_pass_tick() const { return first_pass_tick_; }
    const script::Vm& script() const { return vm_; }
    int map() const { return vm_.r16(script::kMap); }
    const Field& field() const { return *field_; }
    const FieldSnes& field_snes() const { return *snes_; }
    const PlayerSnes& figure_output() const { return sprites_; }
    const TextWindow& text() const { return text_.window; }
    bool text_shown() const { return text_.open; }
    // Textanzeige am Ende des letzten Durchlaufs, vor dem NMI, der sie ins Bild bringt: wer die Szene fortsetzt, führt
    // Zustand und SNES-Ausgabe weiter (game/scene.h, SceneCarry).
    const TextScreen& text_screen() const { return text_; }
    const TextScreenSnes& text_output() const { return text_out_; }
    // Figuren der Zeichenkette $3DDF (Adresse) in ihrer Reihenfolge.
    std::vector<std::uint16_t> figures() const;
    const std::vector<SoundCommand>& apu_commands() const { return apu_; }
    std::array<std::uint8_t, 4> layers() const { return layers_; }
    // Lied, das gerade läuft (Nummer der .spc wie $0E4D), 0 = keins.
    int song() const { return vm_.r16(kSong); }
    // Das Skript von Karte 70 ist zu Ende: der Spieler hat die Kontrolle (Prüfpunkt erste-spielbare-karte).
    bool done() const;

    // Bild F im SNES-Format (am NMI gebaut): Karte (FieldSnes), Textfenster auf BG3 (text/window_snes), Ebenen und
    // Helligkeit aus
    // dem Zustand, Figuren (PlayerSnes) und OBJ-Farben (ObjPaletteSnes).
    const PpuState& ppu() const { return shown_; }

    // Wird zu Beginn jedes Durchlaufs gerufen (nach $0B19++, vor dem Läufer), wie der Mitschnitt ihn aufnimmt.
    std::function<void(const IntroScene&)> on_pass;
    // Prüfnaht: Versatz des Bebens ($C5, $C7) im Takt tick wie im Original statt aus dem eigenen Zufall. Dessen Stand
    // hängt dort an der Leerlaufschleife ($8F97C8), und am Versatz hängt, welche Zeilen und Spalten das Streaming
    // schreibt. Das Spiel setzt sie nie.
    std::function<std::optional<std::array<std::uint16_t, 2>>(std::uint32_t tick)> shake_source;

    // Prüfnaht: Zufall am Eintritt in den Blitzdurchlauf $90DE81. Das Original dreht ihn in der Leerlaufschleife
    // weiter, so oft die Rechenzeit reicht; die Form der Blitze und damit die Belegung der Sprite-Plätze hängen daran.
    // Das Spiel setzt die Naht nie.
    void set_bolt_rng(std::function<void(script::Vm&)> source) { actors_.before_bolts = std::move(source); }

    // ScriptHost
    void music(std::uint8_t id) override;
    void sound(std::uint8_t id) override;
    void volume_fade(bool in) override;
    void set_object(int index, std::uint16_t target, bool immediate) override;
    int object_count() const override;
    bool object_at_target(int index) const override;
    void screen_off(std::function<void()> then) override;
    void wait_frame(std::function<void()> then) override;
    void camera_placed() override;
    void clear_window(int width, int height, std::function<void()> then) override;
    void text_box() override;
    void show_text(int id) override;
    void clear_text() override;
    void set_layers(std::array<std::uint8_t, 4> v) override;
    void color_fade(const ColorFade& f) override;
    void change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) override;

    static constexpr std::uint16_t kSong = 0x0E4D;

private:
    struct Wait {
        bool nmi = true;              // NMI läuft in diesem Bild (aus beim Lied laden)
        std::function<void()> after;  // nach dem Bild, vor dem nächsten
    };
    void compose(PpuState& s);
    void init_bg3(const PpuState& before);
    WindowPlacement placement() const { return window_placement(vm_.mem); }
    void keep_previous_grid(std::span<const std::uint8_t> bank7f);
    void load_map(int map, FieldCarry carry, std::span<const std::uint8_t> vram_before);
    void sync_field_camera();
    void sync_window_mirror();
    void take_shake_source();
    void init_obj_output(const PpuState& before);
    void request_loader_output();
    void apply_loader_output();
    void send_obj_colors();
    void begin_pass();
    void end_pass();
    void finish_pass();
    void draw_hud_boxes(int next);
    void put_hud_box(const Field::Hud& box);
    void inner_pass();
    void continue_pass();
    void after_runner();
    void wait_frames(int n, bool nmi, std::function<void()> then);
    enum class TextStep : std::uint8_t { Pass, Wait, Done };
    TextStep advance_text();
    void sync_text_from_vm();
    void sync_text_to_vm();
    void send_apu(std::uint8_t cmd, std::uint16_t param);
    void volume_step();

    Bytes rom_;
    script::Vm vm_;
    ActorEngine actors_;
    PlayerSnes sprites_;      // OAM und Sprite-Zeichen aus den Figuren (SNES-Ausgabe)
    ObjPaletteSnes obj_pal_;  // CGRAM 128-255
    // Auftrag des Kartenladers an die Ausgabe (apply_loader_output): die OBJ-Farben, die er aus dem Puffer lädt.
    std::optional<std::vector<std::uint16_t>> loader_output_;
    Font font_;
    TextScreenSnes text_out_;  // BG3: Tilemap, Fensterkacheln, Textfarben
    TextScreen text_;          // Textfenster der Skripte
    HudAssets hud_;            // HUD-Zeichen und -Farben ($CF86E6), auch ohne sichtbares HUD im VRAM
    RoomLookup rooms_;
    // Kollisionsraster der Karte vor dem Vorspann (Titel), nur bis zum ersten Lader: das neue Spiel stellt Junge und
    // Hund darauf an (0, 0) ($8FB055 liest die Ebene aus $7F:0000).
    std::vector<std::uint16_t> prev_cells_;
    std::vector<Stamp> prev_stamps_;
    int prev_width_ = 0, prev_height_ = 0, prev_base_ = 0;
    const Room* room_ = nullptr;
    std::optional<Field> field_;
    std::optional<FieldSnes> snes_;
    std::optional<TextWriter> writer_;
    int pause_left_ = 0;
    int clear_waits_ = 0;
    TextStep text_step_ = TextStep::Done;
    std::vector<Wait> waits_;  // ausstehende Bildwarten, vorn das nächste
    // Rest eines Durchlaufs nach einem Bildwarten außerhalb des Läufers (HUD-Kästen, $8F87D4 -> $80858C).
    std::function<void()> pass_rest_;
    bool nmi_ = true;
    std::array<std::uint8_t, 4> layers_{};
    std::vector<SoundCommand> apu_;
    int frame_ = 0;
    int first_pass_frame_ = 0;
    int last_figure_frame_ = 0;  // Bild des vorigen Figurendurchlaufs (Verzug für ActorEngine::tick_standing)
    std::uint32_t first_pass_tick_ = 0;
    PpuState shown_;
    PpuState before_;  // Bild beim Verlassen der Namenseingabe
};

}  // namespace evermore
