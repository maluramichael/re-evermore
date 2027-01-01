#pragma once
// Kartenszene als Szene des Ablaufs, in zwei Arten:
// - Spiel (nach dem Vorspann oder aus einem Abzug ohne laufendes Skript, z. B. 72-erste-spielbare-karte): die
//   Hauptschleife mit Skript-VM (scene/script_map), die Tasten steuern den Jungen.
// - Kartenansicht (ohne Spielerfigur): Karte mit Kachelanimation und Farbzyklen, die Kamera rollt mit den Pfeiltasten
//   (mit B gehalten schneller). Entwicklerablauf, im Spiel gibt es sie nicht.
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include "core/span.h"

#include "game/game_data.h"
#include "game/scene.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/script_map.h"

namespace evermore::game {

// Erste Karte des Vorspanns (kPrologueMap, game_data.h): geladen in Bild 2619, Kamera ab Bild 2732 auf (120, 8),
// Lied 29 ab Bild 2647 (trace.csv).
constexpr int kPrologueCameraX = 120;
constexpr int kPrologueCameraY = 8;
constexpr int kPrologueSong = 29;
constexpr int kPrologueSongDelay = 2647 - 2619;

class FieldStage final : public Scene {
public:
    struct Start {
        int first_frame = 1;
        int camera_x = 0, camera_y = 0;
        int song = 0;            // eigenes Lied der Karte, 0 = keins
        int song_delay = 0;      // Bilder nach first_frame, ab denen es läuft
        int inherited_song = 0;  // Lied der vorigen Szene, läuft bis dahin weiter
    };

    // Kartenansicht einer Karte: Kamera fest, Tilemaps gefüllt, kein HUD, keine Figuren.
    FieldStage(const Room& room, const Start& start);
    // Einstieg aus einem Orakel-Abzug (wie tests/test_field.cpp): ohne laufendes Skript als Spiel, sonst als
    // Kartenansicht, deren Bild (Register, BG3, Figuren) wie in base bleibt. data muss länger leben als die Szene.
    // go_on: a game also while scripts run (a boss fight). They go on from their slots, so the state must be one where
    // they only wait, with no text or ring open.
    FieldStage(const GameData& data, const Room& room, int frame, evermore::span<const std::uint8_t> wram,
               const PpuState& base, bool go_on = false);
    // Übernahme nach einem Skript im Spieltakt (Ende des Vorspanns): Spielzustand (Speicher der VM), Karte und
    // Ausgabe aus carry; ohne Karte darin wie aus einem Abzug gelesen. nullptr, wenn der Zustand nicht lesbar ist
    // (Figurenkette kaputt); im Spieltakt wird nicht geworfen.
    static std::unique_ptr<FieldStage> after_script(const GameData& data, const Room& room, int frame,
                                                    const SceneCarry& carry, const PpuState& base);
    // Teleporter (game/teleport.h): a new scene that leaves this running map for another one, with memory as the game
    // state (wram() of this scene, edited). nullptr in the map view.
    std::unique_ptr<FieldStage> teleported(int map, std::uint16_t x, std::uint16_t y,
                                           std::vector<std::uint8_t> memory) const;

    SceneKind kind() const override { return SceneKind::Field; }
    const char* name() const override { return "FIELD"; }
    int frame() const override { return frame_; }
    void step(std::uint16_t buttons) override;
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): Konstruktoren setzen genau play_ oder view_.
    const PpuState& ppu() const override { return play_ ? play_->ppu() : view_->ppu; }
    std::optional<Image> wide_picture(const WideSpec& spec, std::uint8_t hidden_layers) const override;
    SceneInfo info() const override;
    int song() const override;
    evermore::span<const SoundCommand> sounds() const override;
    // Nur nach dem Game Over: Neustart oder Namenseingabe mit neuem Spiel.
    SceneExit exit() const override;
    // Nur für Retry: Spielzustand und SNES-Ausgabe für Namenseingabe und neues Spiel (game/scene_carry.h).
    std::shared_ptr<const SceneCarry> carry() const override;
    // Die Kartenansicht kopiert sich; das Spiel spielt seine Eingaben vom Eintritt an nach (die Skriptbefehle zeigen
    // auf die Szene).
    std::unique_ptr<Scene> clone() const override;
    SceneReport report() const override;
    // -godmode (FieldActors::god_mode), auch für Schnappschüsse; ohne Wirkung in der Kartenansicht.
    void set_god_mode(bool on);
    void set_max_damage(bool on);
    void set_walk_through_walls(bool on);
    void set_spell_target_width(int width) { spell_target_width_ = width; }
    bool wide_spell_selection() const { return play_ && play_->wide_spell_selection(); }

    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): Konstruktoren setzen genau play_ oder view_.
    const Field& field() const { return play_ ? play_->field() : view_->field; }
    // Figuren mit Spielerfigur, nullptr in der Kartenansicht; ihr Zustand steht in wram().
    const FieldActors* actors() const { return play_ ? &play_->actors() : nullptr; }
    FieldActors* actors() { return play_ ? &play_->actors() : nullptr; }
    // Spielzustand (Speicher der Skript-VM) im Spiel, sonst leer.
    evermore::span<const std::uint8_t> wram() const;
    // Das Spiel mit seiner Skript-VM, nullptr in der Kartenansicht.
    const ScriptMap* script_map() const { return play_.get(); }
    bool script_running() const;
    bool can_use_party_cheat() const;
    bool use_party_cheat(PartyCheat cheat);
    // Prüfnähte (scene/script_map.h), auch für Schnappschüsse.
    void set_pass_seam(PassSeam seam, SearchSeam search = {});
    // Bilder, die clone() nachspielen muss: seit dem Eintritt oder der letzten gemerkten Kopie.
    std::size_t replay_length() const { return inputs_.size(); }
    static constexpr std::size_t kSnapshotEvery = 600;
    // Entstanden über after_script, also aus der Übergabe eines regulär beendeten Skripts (Ende des Vorspanns), nicht
    // aus einem Abzug oder als Rückfall des Ablaufs (Flow::after_intro).
    bool handed_over() const { return handed_over_; }

private:
    PassSeam pass_seam_;
    int spell_target_width_ = 0;
    struct FrameInput {
        std::uint16_t buttons = 0;
        bool god_mode = false, max_damage = false;
        int spell_target_width = 0;
        bool walk_through_walls = false, resolve_walls = false;
    };
    bool god_mode_ = false, max_damage_ = false;
    bool walk_through_walls_ = false, resolve_walls_ = false;
    void apply_wall_cheat(bool on, bool resolve);
    SearchSeam search_seam_;
    std::shared_ptr<const ScriptMap> base_;  // letzte gemerkte Kopie des Spiels, leer: nur der Eintritt
    // Stand beim Eintritt ins Spiel, unveränderlich: daraus entsteht die Szene, und clone() spielt von dort nach.
    struct Entry {
        const GameData* data = nullptr;
        std::vector<std::uint8_t> memory;
        MapHandover map;
        int frame = 0;
        int inherited_song = 0;
        bool handed_over = false;
        Sram sram;
        struct Teleport {
            int map = -1;  // -1: none
            std::uint16_t x = 0, y = 0;
        } teleport;
    };
    struct View {
        const Room* room = nullptr;
        Field field;
        FieldSnes out;
        std::optional<PpuState> base;  // nur aus einem Abzug: was die Ansicht nicht schreibt (Register, BG3, OAM)
        PpuState ppu;
    };

    explicit FieldStage(std::shared_ptr<const Entry> entry);
    FieldStage(const View& view, const Start& start, int frame);
    void start_play(std::shared_ptr<const Entry> entry);
    void scroll(std::uint16_t buttons);
    void compose_view();

    std::optional<View> view_;
    std::shared_ptr<const Entry> entry_;
    std::unique_ptr<ScriptMap> play_;
    std::vector<FrameInput> inputs_;  // Since entry or the last cached copy
    int frame_ = 0;
    Start start_;
    bool handed_over_ = false;
    bool logged_ = false;  // Halt der Skript-VM schon im Protokoll
};

}  // namespace evermore::game
