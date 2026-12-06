#pragma once
// Vorspann (Slice 1, Schritt S5, docs/plan.md): Podunk 1965 (Karte 49), Villa 1965 (2), Kino 1995 (50), Villa 1995 (3),
// Labor und Omnitopia (70) bis "Now what?", gesteuert von den Skripten des Spiels in der Skript-VM.
//
// Zustand mit Bedeutung: Speicher der VM (Variablen, Slots, Kamera, Helligkeit, Textfensterstruktur, Figurenblöcke),
// Karte (Field), Textfenster (TextWindow), Figuren (script::Figures), Ton als Befehle mit Bildnummer. Die SNES-Ausgabe
// der Karte macht FieldSnes; Textfenster auf BG3 und Figuren (engine/sprite) fehlen dort noch.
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
#include "scene/field.h"
#include "scene/field_snes.h"
#include "script/figures.h"
#include "script/host.h"
#include "script/vm.h"
#include "text/font.h"
#include "text/window.h"
#include "text/window_snes.h"
#include "world/room.h"

namespace evermore {

// Kommando an den Soundtreiber, wie das Spiel es über $8C84F1 schickt: Bild, Kommando (Port 3), Parameter (Port 0 und
// 1). Lieder laufen über song() ($0E4D, der Ablauf startet sie); hier stehen Klänge ($30, $04) und die Lautstärke
// ($28, beim Ausblenden am Ende $1A und $1C).
struct ApuCommand {
    int frame = 0;
    std::uint8_t cmd = 0, p0 = 0, p1 = 0;
};

class IntroScene final : public script::ScriptHost {
public:
    static constexpr int kFirstMap = 49;
    // Karten des Vorspanns in der Reihenfolge der Kartenwechsel; der Aufrufer liest sie vor dem Spieltakt (read_room
    // wirft bei kaputten Daten) und reicht sie über RoomLookup herein.
    static constexpr std::array<int, 5> kMaps = {49, 2, 50, 3, 70};
    using RoomLookup = std::function<const Room*(int map)>;
    // Im Orakel lädt das Spiel Karte 49 in Bild 2619 (neues Spiel, Lader in der Zwangsaustastung); der erste
    // Durchlauf der Hauptschleife ist Bild 2647. Die Ladezeit ist gemessen (CPU-Zeit des Laders).
    static constexpr int kOracleLoadFrame = 2619;
    static constexpr int kLoadFrames = 2647 - 2619;

    // rom: Skripte, Texte (muss länger leben als die Szene), rooms: die Karten aus kMaps (ebenso). memory: Speicher der
    // VM beim Verlassen der Namenseingabe (128 KiB, $7E0000 bei 0), before: Bild dabei (VRAM-Reste, Farben).
    // load_frame: Bild, in dem das neue Spiel Karte 49 lädt; bis zum ersten Durchlauf bleibt das Bild abgeschaltet.
    IntroScene(Bytes rom, RoomLookup rooms, std::span<const std::uint8_t> memory, const PpuState& before,
               int load_frame = kOracleLoadFrame);
    // Speicher der VM nach Titel und Namenseingabe, wenn kein Abzug vorliegt: Flag $492 ohne Spielstand, Kamera wie am
    // Ende der Titelszene (Abzug Prüfpunkt 20: $BF, $59, $242B = $200, $242F = $10).
    static std::vector<std::uint8_t> start_memory(bool save_present);
    IntroScene(const IntroScene&) = delete;
    IntroScene& operator=(const IntroScene&) = delete;

    // Ein Bild weiter.
    void step();
    int frame() const { return frame_; }
    const script::Vm& script() const { return vm_; }
    int map() const { return vm_.r16(script::kMap); }
    const Field& field() const { return *field_; }
    const FieldSnes& field_snes() const { return *snes_; }
    const TextWindow& text() const { return text_; }
    bool text_shown() const { return text_open_; }
    std::vector<script::FigureView> figures() const { return figures_.chain(vm_); }
    const std::vector<ApuCommand>& apu_commands() const { return apu_; }
    std::array<std::uint8_t, 4> layers() const { return layers_; }
    // Lied, das gerade läuft (Nummer der .spc wie $0E4D), 0 = keins.
    int song() const { return vm_.r16(kSong); }
    // Das Skript von Karte 70 ist zu Ende: der Spieler hat die Kontrolle (Prüfpunkt erste-spielbare-karte).
    bool done() const;

    // Bild F im SNES-Format (am NMI gebaut): Karte (FieldSnes), Textfenster auf BG3 (text/window_snes), Ebenen und
    // Helligkeit aus
    // dem Zustand. Figuren fehlen noch (engine/sprite).
    const PpuState& ppu() const { return shown_; }

    // Wird zu Beginn jedes Durchlaufs gerufen (nach $0B19++, vor dem Läufer), wie der Mitschnitt ihn aufnimmt.
    std::function<void(const IntroScene&)> on_pass;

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
    WindowPlacement placement() const;
    void place_window();
    void fill_bg3_map(int row0, int rows, int col0, int cols, std::uint16_t entry);
    void clear_window_map();
    void reset_bg3_map();
    void load_map(int map, FieldCarry carry, std::span<const std::uint8_t> vram_before);
    void sync_field_camera();
    void sync_map_grid();
    void begin_pass();
    void end_pass();
    void inner_pass();
    void continue_pass();
    void after_runner();
    void wait_frames(int n, bool nmi, std::function<void()> then);
    enum class TextStep : std::uint8_t { Pass, Wait, Done };
    TextStep advance_text();
    void sync_text_from_vm();
    void sync_text_to_vm();
    std::uint32_t op_address() const;
    void send_apu(std::uint8_t cmd, std::uint16_t param);
    void volume_step();

    Bytes rom_;
    script::Vm vm_;
    script::Figures figures_;
    Font font_;
    WindowPattern pattern_;                       // Hintergrundkachel der Fenster ($C4:1F64)
    std::array<std::uint16_t, 4> text_colors_{};  // CGRAM 0-3 der Fenster ($C4:24E4)
    HudAssets hud_;                               // HUD-Zeichen und -Farben ($CF86E6), auch ohne sichtbares HUD im VRAM
    RoomLookup rooms_;
    const Room* room_ = nullptr;
    std::optional<Field> field_;
    std::optional<FieldSnes> snes_;
    TextWindow text_;
    std::optional<TextWriter> writer_;
    int pause_left_ = 0;
    int lag_frames_ = 0;         // Bilder ohne Durchlauf, weil der vorige noch rechnet
    std::uint32_t fade_at_ = 0;  // letzte Farbblende $97 im laufenden Durchlauf (Adresse), 0 = keine
    bool fade_mixed_ = false;    // ... und ob eine davon gemischt hat
    int tail_frame_ = 0;         // Kommandos des Durchlaufrests: Bild frame_ + tail_frame_
    bool resume_lag_ = false;    // der Durchlauf setzt nach dem Hochladen eines Lieds fort (kMusicFrames)
    int clear_waits_ = 0;
    TextStep text_step_ = TextStep::Done;
    bool text_open_ = false;
    std::vector<Wait> waits_;  // ausstehende Bildwarten, vorn das nächste
    bool nmi_ = true;
    std::array<std::uint8_t, 4> layers_{};
    std::vector<ApuCommand> apu_;
    int frame_ = 0;
    int first_pass_frame_ = 0;
    PpuState shown_;
    PpuState before_;                // Bild beim Verlassen der Namenseingabe
    std::vector<std::uint8_t> bg3_;  // BG3-Tilemap wie der Spiegel $7F:C800 (VRAM-Bytes $1000-$16FF gültig)
    bool window_built_ = false;      // Fenster $034D einmal aufgebaut: Kacheln und Einträge stehen im VRAM
};

}  // namespace evermore
