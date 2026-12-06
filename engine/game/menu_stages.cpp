#include "game/menu_stages.h"

#include "scene/pad.h"

namespace evermore::game {
namespace {

// Karte des Titels: der Kartenlader lädt Karte 97 ab Bild 387 (trace.csv: map wechselt von 0 auf 97).
constexpr int kTitleMap = 97;
constexpr int kTitleMapFrame = 387;
constexpr int kLogoMap = 0;

}  // namespace

void BootStage::step(std::uint16_t buttons) {
    // Titel ohne START verlassen und abgeschaltet: hier steht der Ablauf (exit()). Nicht weiterzählen, damit clone()
    // nicht mit jedem Bild länger nachspielt.
    if (boot_->title_faded() && !start_pressed_) return;
    inputs_.push_back(buttons);
    // Was der Controller in diesem Bild neu meldet, wertet das Spiel im nächsten aus (wie in der Namenseingabe): so
    // führt START in Bild 2153 wie im Orakel zur Namenseingabe in Bild 2173 (tests/test_game.cpp).
    const std::uint16_t polled = pending_;
    pending_ = static_cast<std::uint16_t>(buttons & ~held_);
    held_ = buttons;
    if (pressed(polled, Pad::Start)) start_pressed_ = true;
    boot_->step(polled);
}

SceneInfo BootStage::info() const {
    SceneInfo i;
    i.map = boot_->frame() >= kTitleMapFrame ? kTitleMap : kLogoMap;
    return i;
}

SceneExit BootStage::exit() const {
    // Ohne START verlässt das Spiel den Titel auch, lädt dann aber wieder die Startkarte (boot.h, Bild 2665); das ist
    // noch nicht nachgebaut: der Ablauf bleibt dann im abgeschalteten Bild stehen.
    if (!boot_->title_faded() || !start_pressed_) return SceneExit::None;
    return data_.any_save() ? SceneExit::LoadSelect : SceneExit::NameEntry;
}

std::unique_ptr<Scene> BootStage::clone() const {
    auto copy = std::make_unique<BootStage>(data_);
    for (const std::uint16_t b : inputs_) copy->step(b);
    return copy;
}

int NameStage::song() const {
    const NameEntryState& st = scene_.logic();
    if (st.from() == NameEntryScene::From::Title && st.frame() >= st.first_frame() + kNameSongDelay) return kNameSong;
    return inherited_song_;
}

void LoadMenuStage::step(std::uint16_t buttons) {
    if (confirm_) {
        confirm_->step(buttons);
        if (confirm_->done() && confirm_->choice() == LoadConfirmScene::Choice::No) {
            // $8DCB81: Menü neu aufbauen, der Cursor bleibt auf dem Platz.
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
    if (confirm_ && confirm_->choice() == LoadConfirmScene::Choice::Yes) i.map = confirm_->logic().summary().map;
    return i;
}

SceneExit LoadMenuStage::exit() const {
    if (confirm_)
        return confirm_->done() && confirm_->choice() == LoadConfirmScene::Choice::Yes ? SceneExit::Field
                                                                                       : SceneExit::None;
    return menu_->done() && menu_->choice() == LoadMenuScene::Choice::NewGame ? SceneExit::NameEntry : SceneExit::None;
}

}  // namespace evermore::game
