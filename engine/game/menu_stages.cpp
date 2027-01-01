#include "game/menu_stages.h"

#include "game/scene_carry.h"

namespace evermore::game {
namespace {

// Map of the title: the map loader loads map 97 from frame 387 (trace.csv: map changes from 0 to 97).
constexpr int kTitleMap = 97;
constexpr int kTitleMapFrame = 387;
constexpr int kLogoMap = 0;

}  // namespace

SceneExit after_start(const GameData& data) {
    return data.any_save() ? SceneExit::LoadSelect : SceneExit::NameEntry;
}

void BootStage::step(std::uint16_t buttons) {
    // Title left without START: the flow changes the scene (exit()). A stage on its own then stands, so that clone()
    // does not replay longer with every frame.
    if (boot_->title_exit() == BootScene::TitleExit::Attract) return;
    inputs_.push_back(buttons);
    // Newly pressed as $0104. After the last tick the game waits one more frame before fading out (BootScene,
    // ExitPhase::Waiting): START in the step from frame 2153 leads, as in the Mesen runs of the scenes, to the name
    // entry in frame 2173 (rule for inputs and frame numbers: tests/support.h, kTraceInputLead).
    const auto pressed_now = static_cast<std::uint16_t>(buttons & ~held_);
    held_ = buttons;
    boot_->step(pressed_now);
}

std::shared_ptr<const SceneCarry> BootStage::carry() const {
    return carry_from_title(*boot_, data_.rom());
}

std::shared_ptr<const SceneCarry> NameStage::carry() const {
    return carry_with_name(carry_in_, false, scene_.name());
}

SceneInfo BootStage::info() const {
    SceneInfo i;
    i.map = boot_->frame() >= kTitleMapFrame ? kTitleMap : kLogoMap;
    return i;
}

SceneExit BootStage::exit() const {
    if (boot_->title_exit() == BootScene::TitleExit::Attract) return SceneExit::Demo;
    if (boot_->title_exit() != BootScene::TitleExit::Start) return SceneExit::None;
    return after_start(data_);
}

std::unique_ptr<Scene> BootStage::clone() const {
    auto copy = std::make_unique<BootStage>(data_, restarted_);
    for (const std::uint16_t b : inputs_) copy->step(b);
    return copy;
}

void NameStage::step(std::uint16_t buttons) {
    const int frame = scene_.frame();
    taken_ &= buttons;
    scene_.step(static_cast<std::uint16_t>(buttons & ~taken_));
    if (const auto effect = static_cast<std::uint8_t>(scene_.sound()); effect != 0)
        sounds_.push_back({frame, kSoundSfx, effect, 0, song()});
}

int NameStage::song() const {
    const NameEntryState& st = scene_.logic();
    if (st.from() == NameEntryScene::From::Title && st.frame() >= st.first_frame() + kNameSongDelay) return kNameSong;
    return inherited_song_;
}

// The constructor sets menu_ and never empties it; confirm_ only after a check.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
void LoadMenuStage::step(std::uint16_t buttons) {
    if (confirm_) {
        confirm_->step(buttons);
        if (confirm_->done() && confirm_->choice() == LoadConfirmScene::Choice::No) {
            // $8DCB81: rebuild the menu, the cursor stays on the slot.
            menu_.emplace(data_.name_entry(), data_.load_menu(), data_.sram(), confirm_->state(), confirm_->frame(),
                          confirm_->logic().slot());
            confirm_.reset();
        }
        return;
    }
    menu_->step(buttons);
    if (menu_->done() && menu_->choice() == LoadMenuScene::Choice::Load)
        confirm_.emplace(data_.name_entry(), data_.load_confirm(), data_.rom(), data_.sram(), menu_->cursor(),
                         menu_->state(), menu_->frame());
}

SceneInfo LoadMenuStage::info() const {
    SceneInfo i;
    if (confirm_ && confirm_->choice() == LoadConfirmScene::Choice::Yes) {
        i.map = confirm_->logic().summary().map;
        i.slot = confirm_->logic().slot();
    }
    return i;
}

SceneExit LoadMenuStage::exit() const {
    if (confirm_)
        return confirm_->done() && confirm_->choice() == LoadConfirmScene::Choice::Yes ? SceneExit::Field
                                                                                       : SceneExit::None;
    return menu_->done() && menu_->choice() == LoadMenuScene::Choice::NewGame ? SceneExit::NameEntry : SceneExit::None;
}
// NOLINTEND(bugprone-unchecked-optional-access)

}  // namespace evermore::game
