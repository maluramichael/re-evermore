#include "game/menu_stages.h"

#include <algorithm>

#include "scene/pad.h"

namespace evermore::game {
namespace {

// Karte des Titels: der Kartenlader lädt Karte 97 ab Bild 387 (trace.csv: map wechselt von 0 auf 97).
constexpr int kTitleMap = 97;
constexpr int kTitleMapFrame = 387;
constexpr int kLogoMap = 0;

}  // namespace

void BootStage::step(std::uint16_t buttons) {
    if (!exit_at_ && pressed(buttons, Pad::Start) && boot_.frame() >= kTitleWaitsForStart)
        exit_at_ = boot_.frame() + kTitleExitFrames;
    // Weiter als bis kLastFrame ist die Szene nicht nachgebaut (sie wirft dann): dort bleibt das Bild stehen.
    if (boot_.frame() < BootScene::kLastFrame) boot_.step();
}

SceneInfo BootStage::info() const {
    SceneInfo i;
    i.map = boot_.frame() >= kTitleMapFrame ? kTitleMap : kLogoMap;
    return i;
}

SceneExit BootStage::exit() const {
    if (!exit_at_ || boot_.frame() < std::min(exit_at_, BootScene::kLastFrame)) return SceneExit::None;
    return data_.any_save() ? SceneExit::LoadSelect : SceneExit::NameEntry;
}

void BootStage::run_to(int frame) {
    const int target = std::min(frame, BootScene::kLastFrame);
    while (boot_.frame() < target) boot_.step();
}

int NameStage::song() const {
    const NameEntryState& st = scene_.logic();
    if (st.from() == NameEntryScene::From::Title && st.frame() >= st.first_frame() + kNameSongDelay) return kNameSong;
    return inherited_song_;
}

SceneExit LoadMenuStage::exit() const {
    if (!scene_.done()) return SceneExit::None;
    // "Load this game?" ist noch nicht nachgebaut: ein gewählter Spielstand endet in der Kartenansicht.
    return scene_.choice() == LoadMenuScene::Choice::NewGame ? SceneExit::NameEntry : SceneExit::Field;
}

}  // namespace evermore::game
