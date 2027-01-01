#include "game/intro_stage.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/log_line.h"
#include "game/menu_stages.h"
#include "game/scene_carry.h"
#include "script/memory.h"

namespace evermore::game {
namespace {

// The first black frame of the name entry is already the forced blank of the loader of map 49: in the oracle
// brightness 1 in frame 2618, map 49 ($0ADB) and $8F from 2619 (trace.csv). The name entry is done one frame
// after its first black one (NameEntryState::step_brightness). The first pass of the intro counts from loading.
constexpr int kLoaderBeforeNameEnd = 1;

// Game state for the script VM: the handover of title and name entry, without it (entry without title) the
// intro's substitute.
std::vector<std::uint8_t> start_memory(const GameData& data, const SceneCarry* carry) {
    if (carry && !carry->memory.empty()) return carry->memory;
    return IntroScene::start_memory(data.any_save());
}

}  // namespace

IntroStage::IntroStage(const GameData& data, int first_frame, int inherited_song, const PpuState& before,
                       std::shared_ptr<const SceneCarry> carry, std::optional<SaveSlot> slot)
    : data_(data),
      first_frame_(first_frame),
      inherited_song_(inherited_song),
      before_(before),
      carry_(std::move(carry)),
      slot_(slot),
      scene_(std::make_unique<IntroScene>(
          data.rom(), [&data](int map) { return data.room(map); }, start_memory(data, carry_.get()), before_,
          first_frame - (slot_ ? 0 : kLoaderBeforeNameEnd), carry_ ? &carry_->field : nullptr,
          slot_ ? &*slot_ : nullptr)) {
    // The intro catches up without display on the frames of the loader that the name entry has already shown (black):
    // at most kLoaderBeforeNameEnd + 1 steps (after construction the scene is at the frame before loading).
    for (int i = 0; i <= kLoaderBeforeNameEnd && scene_->frame() < first_frame; ++i) advance(0);
}

void IntroStage::advance(std::uint16_t buttons) {
    scene_->step(buttons);
    const auto& apu = scene_->apu_commands();
    for (std::size_t i = sounds_.size(); i < apu.size(); ++i) sounds_.push_back(apu[i]);
}

void IntroStage::step(std::uint16_t buttons) {
    // Sound goes to the flow via song().
    advance(buttons);
    inputs_.push_back(buttons);
    if (const std::string& e = scene_->script().error; !e.empty() && !logged_)
        log_line("Vorspann: Nachbau endet in Bild " + std::to_string(scene_->frame()) + ": " + e);
    logged_ = !scene_->script().error.empty();
}

SceneExit IntroStage::exit() const {
    if (scene_->demo()) {
        if (scene_->restarts() || !scene_->script().error.empty()) return SceneExit::Title;
        // The next scene begins in the frame after the first black one, as after the title.
        const bool black = scene_->ppu().regs.inidisp & script::kForcedBlank;
        return scene_->leaving() && scene_->leaving()->done() && black ? after_start(data_) : SceneExit::None;
    }
    return scene_->done() || !scene_->script().error.empty() ? SceneExit::Field : SceneExit::None;
}

SceneReport IntroStage::report() const {
    const FieldActors& figures = scene_->actors();
    const std::string& halt = scene_->script().error.empty() ? figures.error() : scene_->script().error;
    return {halt, figures.gaps(), 0};
}

std::shared_ptr<const SceneCarry> IntroStage::carry() const {
    if (scene_->leaving()) return carry_from_demo(*scene_, data_.rom());
    // Only at the regular end: where the rebuild breaks off, the state is not the original's (fallback in the flow).
    if (!scene_->done()) return nullptr;
    auto c = std::make_shared<SceneCarry>();
    c->field = scene_->field_snes().carry();
    c->map.emplace(scene_->handover());
    c->memory = scene_->script().mem;
    if (slot_ && slot_->position) scene_->restore_saved_position(c->memory, *slot_->position);
    // The map keeps the palette buffer (Field::palette); in the VM memory it is only there up to the last map
    // change.
    write_palette_buffer(scene_->field(), c->memory);
    return c;
}

SceneInfo IntroStage::info() const {
    SceneInfo i;
    i.map = scene_->map();
    i.has_camera = true;
    i.camera_x = scene_->field().camera_x();
    i.camera_y = scene_->field().camera_y();
    return i;
}

int IntroStage::song() const {
    if (scene_->leaving() && scene_->leaving()->silent()) return 0;
    // Until the first song of the intro loads (frame 2647), that of the name entry runs on.
    return scene_->song() ? scene_->song() : inherited_song_;
}

std::unique_ptr<Scene> IntroStage::clone() const {
    auto copy = std::make_unique<IntroStage>(data_, first_frame_, inherited_song_, before_, carry_, slot_);
    for (const std::uint16_t b : inputs_) copy->advance(b);
    copy->inputs_ = inputs_;
    copy->logged_ = logged_;
    return copy;
}

}  // namespace evermore::game
