#pragma once
// The scenes before the first map as scenes of the flow: logo and title (BootScene), name entry (NameEntryScene)
// and load menu (LoadMenuScene). The timings come from the slice oracle (docs/slice.md, .local/oracle/trace.csv,
// columns song and map).
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "game/game_data.h"
#include "game/scene.h"
#include "scene/boot.h"
#include "scene/load_confirm_snes.h"
#include "scene/load_menu_snes.h"
#include "scene/name_entry_snes.h"

namespace evermore::game {

// Song of the name entry (song 22) 14 frames after its build-up (trace.csv: 2187, build-up 2173).
constexpr int kNameSong = 22;
constexpr int kNameSongDelay = 2187 - 2173;

// Where START on the title or in the demo leads: to the load menu when there is a save, otherwise to the name entry.
SceneExit after_start(const GameData& data);

// Logo and title. START passes the stage on to the scene as a newly pressed button; the scene does the exit with
// fade out itself (BootScene::title_faded). BootScene cannot be copied (the script VM points to its own map): a
// snapshot replays the inputs since power on in a new scene.
class BootStage final : public Scene {
public:
    // restarted: restart after the game over (logo skippable, BootScene::Kind::Restart) instead of power on.
    // A button still held at the change does not skip the logo: it is new only in the first step, and there the
    // picture is still off (BootScene::restart_logo). The original fetches it before the logo ($80B5D7: LDA $0104,TRB).
    explicit BootStage(const GameData& data, bool restarted = false)
        : data_(data),
          restarted_(restarted),
          boot_(std::make_unique<BootScene>(data.boot(), data.rom(), BootScene::kOracleRngSeed,
                                            restarted ? BootScene::Kind::Restart : BootScene::Kind::PowerOn)) {}
    BootStage(GameData&&) = delete;  // holds a reference to the data

    SceneKind kind() const override { return SceneKind::Boot; }
    const char* name() const override { return "BOOT"; }
    int frame() const override { return boot_->frame(); }
    // The next scene builds up in the frame after the switched-off one (boot.h, title_faded).
    int next_first_frame() const override { return boot_->frame() + 1; }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return boot_->state(); }
    SceneInfo info() const override;
    // Song from the MUSIC of the title script (frame 422). At the end of the fade out the scene switches off all voices
    // ($1A, BootScene::sound): then silence until the next scene starts its song.
    int song() const override {
        const TitleSound& s = boot_->sound();
        return s.song >= 0 && !s.faded_out ? s.song + 1 : 0;
    }
    // Commands of the title scene to the driver (volume, sounds, fade out), in the original's timing (boot.h, sound).
    evermore::span<const SoundCommand> sounds() const override { return boot_->sound().out; }
    SceneExit exit() const override;
    // Memory of the title VM, palette buffer and bank $7F of the title map (game/scene_carry.h).
    std::shared_ptr<const SceneCarry> carry() const override;
    std::unique_ptr<Scene> clone() const override;
    SceneReport report() const override { return {boot_->script().error, {}, 0}; }

private:
    const GameData& data_;
    bool restarted_ = false;
    std::unique_ptr<BootScene> boot_;
    std::vector<std::uint16_t> inputs_;  // buttons per step since power on, for clone()
    std::uint16_t held_ = 0;             // buttons of the previous step, for the newly pressed ones
};

class NameStage final : public Scene {
public:
    // start, first_frame: end of the previous scene. inherited_song: song of the previous scene, it runs on until the
    // name entry starts its own (only from the title; from the load menu it starts none). carry: handover of the
    // previous scene, the name entry passes it on with the name.
    // name: default in the name field (after the game over the old name), empty as after the title. With a default,
    // buttons still held at the change count only after release: the game over has fetched them (TRB $0104).
    NameStage(const GameData& data, const PpuState& start, int first_frame, NameEntryScene::From from,
              int inherited_song, std::shared_ptr<const SceneCarry> carry = nullptr,
              const std::vector<std::uint8_t>& name = {})
        : scene_(data.name_entry(), start, first_frame, NameEntryScene::Who::Boy, from, name),
          inherited_song_(inherited_song),
          carry_in_(std::move(carry)),
          taken_(name.empty() ? 0 : 0xFFFF) {}

    SceneKind kind() const override { return SceneKind::NameEntry; }
    const char* name() const override { return "NAME ENTRY"; }
    int frame() const override { return scene_.frame(); }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return scene_.state(); }
    SceneInfo info() const override { return {}; }
    int song() const override;
    evermore::span<const SoundCommand> sounds() const override { return sounds_; }
    SceneExit exit() const override { return scene_.done() ? SceneExit::Field : SceneExit::None; }
    std::shared_ptr<const SceneCarry> carry() const override;
    std::unique_ptr<Scene> clone() const override { return std::make_unique<NameStage>(*this); }

    const NameEntryScene& scene() const { return scene_; }

private:
    NameEntryScene scene_;
    std::vector<SoundCommand> sounds_;
    int inherited_song_ = 0;
    std::shared_ptr<const SceneCarry> carry_in_;
    std::uint16_t taken_ = 0;  // fetched and still held
};

// Load menu with load question: B on a valid slot shows "Load this game?" (LoadConfirmScene), "No" rebuilds the
// menu, "Yes" ends black and the flow goes to the map of the save (info().map).
class LoadMenuStage final : public Scene {
public:
    // The song of the load menu is not yet determined on the oracle (docs/save.md only says "starts the music"):
    // until then the song of the previous scene runs on.
    // carry: handover of the title, the load menu passes it on unchanged to the name entry.
    LoadMenuStage(const GameData& data, const PpuState& start, int first_frame, int inherited_song,
                  std::shared_ptr<const SceneCarry> carry = nullptr)
        : data_(data), inherited_song_(inherited_song), carry_(std::move(carry)) {
        menu_.emplace(data.name_entry(), data.load_menu(), data.sram(), start, first_frame);
    }
    LoadMenuStage(GameData&&, const PpuState&, int, int,
                  std::shared_ptr<const SceneCarry> = nullptr) = delete;  // holds a reference to the data

    SceneKind kind() const override { return SceneKind::LoadSelect; }
    // The constructor sets menu_ and never empties it.
    // NOLINTBEGIN(bugprone-unchecked-optional-access)
    const char* name() const override { return confirm_ ? "LOAD CONFIRM" : "LOAD MENU"; }
    int frame() const override { return confirm_ ? confirm_->frame() : menu_->frame(); }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return confirm_ ? confirm_->state() : menu_->state(); }
    // NOLINTEND(bugprone-unchecked-optional-access)
    SceneInfo info() const override;
    int song() const override { return inherited_song_; }
    SceneExit exit() const override;
    std::shared_ptr<const SceneCarry> carry() const override { return carry_; }
    std::unique_ptr<Scene> clone() const override { return std::make_unique<LoadMenuStage>(*this); }

private:
    const GameData& data_;
    std::optional<LoadMenuScene> menu_;
    std::optional<LoadConfirmScene> confirm_;
    int inherited_song_ = 0;
    std::shared_ptr<const SceneCarry> carry_;
};

}  // namespace evermore::game
