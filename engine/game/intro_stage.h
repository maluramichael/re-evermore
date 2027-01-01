#pragma once
// Intro as a scene of the flow (scene/intro.h): follows the name entry. The scene cannot be copied (the script
// commands point to it); a snapshot therefore replays the inputs like BootStage.
// After a title without START the same stage plays the demo (IntroScene::demo).
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "game/game_data.h"
#include "game/scene.h"
#include "scene/intro.h"

namespace evermore::game {

constexpr int kIntroEndMap = 70;  // Omnitopia: here the player controls the boy after the intro
// Where the original takes over the player (checkpoint 72-erste-spielbare-karte: cam_x 368, cam_y 128, song 23).
constexpr int kIntroEndCameraX = 368;
constexpr int kIntroEndCameraY = 128;
constexpr int kIntroEndSong = 23;

// Map in the slot ($0ADB in the block from $0ABA, offset $111).
constexpr std::size_t kSlotMapAt = 0x111;

class IntroStage final : public Scene {
public:
    // first_frame: last frame of the previous scene (name entry done, the loader of map 49 has been running since the
    // frame before). before: picture of the previous scene (VRAM leftovers and colors stay as in the original).
    // carry: handover of title and name entry (VM memory, palette buffer, bank $7F); nullptr: IntroScene::start_memory.
    // slot: a loaded save instead of the new game (IntroScene); first_frame is then the first black frame.
    IntroStage(const GameData& data, int first_frame, int inherited_song, const PpuState& before,
               std::shared_ptr<const SceneCarry> carry = nullptr, std::optional<SaveSlot> slot = std::nullopt);
    IntroStage(GameData&&, int, int, const PpuState&, std::shared_ptr<const SceneCarry> = nullptr,
               std::optional<SaveSlot> = std::nullopt) = delete;  // holds a reference to the data

    SceneKind kind() const override { return scene_->demo() ? SceneKind::Demo : SceneKind::Intro; }
    const char* name() const override { return scene_->demo() ? "DEMO" : "INTRO"; }
    int frame() const override { return scene_->frame(); }
    // After START in the demo the next scene begins like after START on the title (BootStage).
    int next_first_frame() const override { return scene_->leaving() ? frame() + 1 : frame(); }
    void step(std::uint16_t buttons) override;
    const PpuState& ppu() const override { return scene_->ppu(); }
    SceneInfo info() const override;
    int song() const override;
    evermore::span<const SoundCommand> sounds() const override { return sounds_; }
    // After the intro (IntroScene::done) or where the rebuild ends (command without rebuild, Vm::error) it goes on
    // to map 70 (kIntroEndMap) instead of the picture standing still. The demo leads back to the title or, after
    // START, to what follows the title.
    SceneExit exit() const override;
    // At the end of the intro: VM memory and bank $7F of map 70 (for the map scene as a WRAM image).
    std::shared_ptr<const SceneCarry> carry() const override;
    std::unique_ptr<Scene> clone() const override;
    SceneReport report() const override;

    const IntroScene& scene() const { return *scene_; }
    // Map of the loaded save, otherwise -1.
    int loaded_map() const { return slot_ ? slot_->data[kSlotMapAt - 2] : -1; }

private:
    void advance(std::uint16_t buttons);

    const GameData& data_;
    int first_frame_ = 0, inherited_song_ = 0;
    std::vector<std::uint16_t> inputs_;  // buttons per step, for clone()
    std::vector<SoundCommand> sounds_;   // commands of the scene (IntroScene::apu_commands), mirrored
    bool logged_ = false;                // end of the rebuild already in the log
    PpuState before_;
    std::shared_ptr<const SceneCarry> carry_;
    std::optional<SaveSlot> slot_;
    std::unique_ptr<IntroScene> scene_;
};

}  // namespace evermore::game
