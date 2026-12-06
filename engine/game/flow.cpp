#include "game/flow.h"

#include <type_traits>
#include <utility>

#include "core/log.h"
#include "game/field_stage.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"

namespace evermore::game {

// Schnappschüsse sind Kopien der Szenen (clone); BootStage spielt stattdessen nach (menu_stages.h).
static_assert(std::is_copy_constructible_v<NameStage>);
static_assert(std::is_copy_constructible_v<LoadMenuStage>);
static_assert(std::is_copy_constructible_v<FieldStage>);

Flow::Flow(const GameData& data, std::unique_ptr<Scene> first)
    : data_(data), origin_(first->clone()), scene_(std::move(first)), entry_(scene_->clone()) {}

std::unique_ptr<Scene> Flow::next_scene() const {
    const Scene& s = *scene_;
    switch (s.exit()) {
        case SceneExit::None:
            return nullptr;
        case SceneExit::NameEntry: {
            const auto from =
                s.kind() == SceneKind::LoadSelect ? NameEntryScene::From::LoadMenu : NameEntryScene::From::Title;
            return std::make_unique<NameStage>(data_, s.ppu(), s.next_first_frame(), from, s.song());
        }
        case SceneExit::LoadSelect:
            return std::make_unique<LoadMenuStage>(data_, s.ppu(), s.next_first_frame(), s.song());
        case SceneExit::Field: {
            // Nach der Namenseingabe beginnt das neue Spiel mit dem Vorspann; nach dem Vorspann geht es auf Karte 70.
            if (s.kind() == SceneKind::NameEntry)
                return std::make_unique<IntroStage>(data_, s.next_first_frame(), s.song(), s.ppu());
            const bool after_intro = s.kind() == SceneKind::Intro;
            // Aus dem Lademenü ("Yes") die Karte des Spielstands, sonst der Vorspann.
            const int map = after_intro                                              ? kIntroEndMap
                            : s.kind() == SceneKind::LoadSelect && s.info().map >= 0 ? s.info().map
                                                                                     : kPrologueMap;
            const Room* room = data_.room(map);
            if (!room) return nullptr;  // GameData lädt den Vorspann und die Karten gültiger Spielstände; Plätze mit
            // unbekannter Karte gelten im Lademenü als leer (slot_summary), ohne Karte bliebe die Szene stehen
            FieldStage::Start start;
            start.first_frame = s.next_first_frame();
            start.inherited_song = s.song();
            if (after_intro) {
                // Kamera des Vorspanns, wenn er bis Karte 70 kam; Figuren und Skripte der Karte baut die Kartenszene.
                if (s.info().map == kIntroEndMap) {
                    start.camera_x = s.info().camera_x;
                    start.camera_y = s.info().camera_y;
                }
                return std::make_unique<FieldStage>(*room, start);
            }
            start.camera_x = kPrologueCameraX;
            start.camera_y = kPrologueCameraY;
            start.song = kPrologueSong;
            start.song_delay = kPrologueSongDelay;
            return std::make_unique<FieldStage>(*room, start);
        }
    }
    return nullptr;
}

void Flow::enter(std::unique_ptr<Scene> next) {
    log_line(std::string("Szene ") + next->name() + " ab Bild " + std::to_string(next->frame()));
    scene_ = std::move(next);
    entry_ = scene_->clone();
    entry_ticks_ = inputs_.size();
}

void Flow::step(std::uint16_t buttons) {
    scene_->step(buttons);
    inputs_.push_back(buttons);
    if (auto next = next_scene()) enter(std::move(next));
}

Snapshot Flow::save() const {
    return {scene_->clone(), entry_->clone(), inputs_, entry_ticks_};
}

void Flow::load(const Snapshot& s) {
    scene_ = s.scene->clone();
    entry_ = s.entry->clone();
    inputs_ = s.inputs;
    entry_ticks_ = s.entry_ticks;
}

void Flow::restart_scene() {
    scene_ = entry_->clone();
    inputs_.resize(entry_ticks_);
}

void Flow::replay(const std::vector<std::uint16_t>& inputs) {
    scene_ = origin_->clone();
    entry_ = scene_->clone();
    inputs_.clear();
    entry_ticks_ = 0;
    for (const std::uint16_t b : inputs) step(b);
}

}  // namespace evermore::game
