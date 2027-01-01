#include "game/menu_stages.h"

#include "game/scene_carry.h"

namespace evermore::game {
namespace {

// Karte des Titels: der Kartenlader lädt Karte 97 ab Bild 387 (trace.csv: map wechselt von 0 auf 97).
constexpr int kTitleMap = 97;
constexpr int kTitleMapFrame = 387;
constexpr int kLogoMap = 0;

}  // namespace

SceneExit after_start(const GameData& data) {
    return data.any_save() ? SceneExit::LoadSelect : SceneExit::NameEntry;
}

void BootStage::step(std::uint16_t buttons) {
    // Titel ohne START verlassen: der Ablauf wechselt die Szene (exit()). Eine Stage für sich allein steht dann, damit
    // clone() nicht mit jedem Bild länger nachspielt.
    if (boot_->title_exit() == BootScene::TitleExit::Attract) return;
    inputs_.push_back(buttons);
    // Neu gedrückt wie $0104. Nach dem letzten Takt wartet das Spiel noch ein Bild, bevor es ausblendet
    // (BootScene, ExitPhase::Waiting): START im Schritt ab Bild 2153 führt wie in den Mesen-Läufen der Szenen zur
    // Namenseingabe in Bild 2173 (Regel für Eingaben und Bildnummern: tests/support.h, kTraceInputLead).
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

// menu_ setzt der Konstruktor und leert es nie; confirm_ nur nach Prüfung.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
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
