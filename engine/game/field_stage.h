#pragma once
// Map scene as a scene of the flow, of two kinds:
// - game (after the intro or from a dump without a running script, e.g. 72-erste-spielbare-karte): the main loop
//   with the script VM (scene/script_map), the buttons control the boy.
// - map view (without a player figure): map with tile animation and color cycles, the camera scrolls with the
//   arrow keys (faster with B held). Developer flow, it does not exist in the game.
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

// First map of the intro (kPrologueMap, game_data.h): loaded in frame 2619, camera from frame 2732 on (120, 8),
// song 29 from frame 2647 (trace.csv).
constexpr int kPrologueCameraX = 120;
constexpr int kPrologueCameraY = 8;
constexpr int kPrologueSong = 29;
constexpr int kPrologueSongDelay = 2647 - 2619;

class FieldStage final : public Scene {
public:
    struct Start {
        int first_frame = 1;
        int camera_x = 0, camera_y = 0;
        int song = 0;            // the map's own song, 0 = none
        int song_delay = 0;      // frames after first_frame from which it runs
        int inherited_song = 0;  // song of the previous scene, runs until then
    };

    // Map view of one map: camera fixed, tilemaps filled, no HUD, no figures.
    FieldStage(const Room& room, const Start& start);
    // Entry from an oracle dump (as in tests/test_field.cpp): as a game without a running script, otherwise as a map
    // view whose picture (registers, BG3, figures) stays as in base. data must outlive the scene.
    // go_on: a game also while scripts run (a boss fight). They go on from their slots, so the state must be one where
    // they only wait, with no text or ring open.
    FieldStage(const GameData& data, const Room& room, int frame, evermore::span<const std::uint8_t> wram,
               const PpuState& base, bool go_on = false);
    // Handover after a script in the game tick (end of the intro): game state (memory of the VM), map and output from
    // carry; without a map in it read as from a dump. nullptr if the state cannot be read (figure chain broken);
    // nothing is thrown in the game tick.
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
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the constructors set exactly play_ or view_.
    const PpuState& ppu() const override { return play_ ? play_->ppu() : view_->ppu; }
    std::optional<Image> wide_picture(const WideSpec& spec, std::uint8_t hidden_layers) const override;
    SceneInfo info() const override;
    int song() const override;
    evermore::span<const SoundCommand> sounds() const override;
    // Only after the game over: restart or name entry with a new game.
    SceneExit exit() const override;
    // Only for Retry: game state and SNES output for name entry and new game (game/scene_carry.h).
    std::shared_ptr<const SceneCarry> carry() const override;
    // The map view copies itself; the game replays its inputs from the entry on (the script commands point to the
    // scene).
    std::unique_ptr<Scene> clone() const override;
    SceneReport report() const override;
    // -godmode (FieldActors::god_mode), also for snapshots; no effect in the map view.
    void set_god_mode(bool on);
    void set_max_damage(bool on);
    void set_walk_through_walls(bool on);
    void set_spell_target_width(int width) { spell_target_width_ = width; }
    bool wide_spell_selection() const { return play_ && play_->wide_spell_selection(); }

    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the constructors set exactly play_ or view_.
    const Field& field() const { return play_ ? play_->field() : view_->field; }
    // Figures with a player figure, nullptr in the map view; their state is in wram().
    const FieldActors* actors() const { return play_ ? &play_->actors() : nullptr; }
    FieldActors* actors() { return play_ ? &play_->actors() : nullptr; }
    // Game state (memory of the script VM) in the game, otherwise empty.
    evermore::span<const std::uint8_t> wram() const;
    // The game with its script VM, nullptr in the map view.
    const ScriptMap* script_map() const { return play_.get(); }
    bool script_running() const;
    bool can_use_party_cheat() const;
    bool use_party_cheat(PartyCheat cheat);
    bool set_alchemy_place(std::size_t place, int choice);
    // Test seams (scene/script_map.h), also for snapshots.
    void set_pass_seam(PassSeam seam, SearchSeam search = {});
    // Frames that clone() has to replay: since the entry or the last cached copy.
    std::size_t replay_length() const { return inputs_.size(); }
    static constexpr std::size_t kSnapshotEvery = 600;
    // Created via after_script, so from the handover of a regularly finished script (end of the intro), not from a
    // dump or as a fallback of the flow (Flow::after_intro).
    bool handed_over() const { return handed_over_; }

private:
    void keep_outside_change();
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
    std::shared_ptr<const ScriptMap> base_;  // last cached copy of the game, empty: only the entry
    // State at the entry into the game, unchangeable: the scene is built from it, and clone() replays from there.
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
        std::optional<PpuState> base;  // only from a dump: what the view does not write (registers, BG3, OAM)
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
    bool logged_ = false;  // the script VM's stop is already in the log
};

}  // namespace evermore::game
