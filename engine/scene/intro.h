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
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "codec/codecs.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "script/figures.h"
#include "script/host.h"
#include "script/vm.h"
#include "text/font.h"
#include "text/window.h"
#include "text/window_snes.h"
#include "gfx/ppu.h"
#include "world/room.h"

namespace evermore {

// Ton, wie ihn die Skripte verlangen; engine/audio spielt ihn ab (Anbindung über den Szenenablauf).
struct IntroSound {
    enum class Kind : std::uint8_t { Music, Sound, VolumeIn, VolumeOut } kind = Kind::Music;
    int frame = 0;
    int id = 0;  // Skriptwert (Lied vor der Tabelle $8C87E0, Klangnummer)
};

class IntroScene final : public script::ScriptHost {
public:
    static constexpr int kFirstMap = 49;
    static constexpr int kFirstFrame = 2647;  // erster Durchlauf nach dem Laden von Karte 49 (Bild 2619)

    // rom: Skripte, Karten, Texte (muss länger leben als die Szene). memory: Speicher der VM beim Verlassen der
    // Namenseingabe (128 KiB, $7E0000 bei 0): Variablen, Zähler, Kamera; Karte 49 ist geladen.
    IntroScene(Bytes rom, std::span<const std::uint8_t> memory);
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
    const std::vector<IntroSound>& sounds() const { return sounds_; }
    std::array<std::uint8_t, 4> layers() const { return layers_; }
    // Lied, das gerade läuft (Nummer der .spc wie $0E4D), 0 = keins.
    int song() const { return vm_.r16(kSong); }
    // Das Skript von Karte 70 ist zu Ende: der Spieler hat die Kontrolle (Prüfpunkt erste-spielbare-karte).
    bool done() const;

    // SNES-Ausgabe des Bildes: Karte (FieldSnes), Textfenster auf BG3 (text/window_snes), Ebenen und Helligkeit aus
    // dem Zustand. Figuren fehlen noch (engine/sprite).
    void compose(PpuState& s) const;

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
    void clear_window(int width, int height, std::function<void()> then) override;
    void text_box() override;
    void show_text(int id) override;
    void clear_text() override;
    void set_layers(std::array<std::uint8_t, 4> v) override;
    void change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) override;

    static constexpr std::uint16_t kSong = 0x0E4D;

private:
    struct Wait {
        bool nmi = true;              // NMI läuft in diesem Bild (aus beim Lied laden)
        std::function<void()> after;  // nach dem Bild, vor dem nächsten
    };
    void load_map(int map);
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

    Bytes rom_;
    script::Vm vm_;
    script::Figures figures_;
    Font font_;
    WindowPattern pattern_;                     // Hintergrundkachel der Fenster ($C4:1F64)
    std::array<std::uint16_t, 4> text_colors_{};  // CGRAM 0-3 der Fenster ($C4:24E4)
    std::map<int, std::unique_ptr<Room>> rooms_;
    const Room* room_ = nullptr;
    std::optional<Field> field_;
    std::optional<FieldSnes> snes_;
    TextWindow text_;
    std::optional<TextWriter> writer_;
    int pause_left_ = 0;
    int clear_waits_ = 0;
    TextStep text_step_ = TextStep::Done;
    bool text_open_ = false;
    std::vector<Wait> waits_;  // ausstehende Bildwarten, vorn das nächste
    bool nmi_ = true;
    std::array<std::uint8_t, 4> layers_{};
    std::vector<IntroSound> sounds_;
    int frame_ = kFirstFrame - 1;
};

}  // namespace evermore
