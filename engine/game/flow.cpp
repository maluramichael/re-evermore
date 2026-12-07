#include "game/flow.h"

#include <type_traits>
#include <utility>

#include "core/log.h"
#include "game/field_stage.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"

namespace evermore::game {

// Schnappschüsse sind Kopien der Szenen (clone); BootStage, IntroStage und das Spiel der FieldStage spielen
// stattdessen nach.
static_assert(std::is_copy_constructible_v<NameStage>);
static_assert(std::is_copy_constructible_v<LoadMenuStage>);

Flow::Flow(const GameData& data, std::unique_ptr<Scene> first, IntroSeam seam)
    : data_(data), seam_(std::move(seam)), origin_(first->clone()), scene_(std::move(first)), entry_(scene_->clone()) {}

std::unique_ptr<Scene> Flow::next_scene() const {
    const Scene& s = *scene_;
    switch (s.exit()) {
        case SceneExit::None:
            return nullptr;
        case SceneExit::NameEntry: {
            const auto from =
                s.kind() == SceneKind::LoadSelect ? NameEntryScene::From::LoadMenu : NameEntryScene::From::Title;
            return std::make_unique<NameStage>(data_, s.ppu(), s.next_first_frame(), from, s.song(), s.carry());
        }
        case SceneExit::LoadSelect:
            return std::make_unique<LoadMenuStage>(data_, s.ppu(), s.next_first_frame(), s.song(), s.carry());
        case SceneExit::Field:
            // Nach der Namenseingabe beginnt das neue Spiel mit dem Vorspann; nach dem Vorspann geht es auf Karte 70.
            if (s.kind() == SceneKind::NameEntry)
                return std::make_unique<IntroStage>(data_, s.next_first_frame(), s.song(), s.ppu(), intro_carry(s));
            if (s.kind() == SceneKind::Intro) return after_intro(s);
            return field_scene(s);
    }
    return nullptr;
}

std::shared_ptr<const SceneCarry> Flow::intro_carry(const Scene& s) const {
    auto carry = s.carry();
    if (!seam_ || !carry) return carry;
    auto aligned = std::make_shared<SceneCarry>(*carry);
    seam_(*aligned);
    return aligned;
}

std::unique_ptr<Scene> Flow::after_intro(const Scene& s) const {
    const Room* room = data_.room(kIntroEndMap);
    if (!room) return nullptr;  // GameData lädt die Karten des Vorspanns immer
    // Regulär zu Ende: Karte 70 übernimmt Zustand und Bild des Vorspanns wie aus einem Abzug (Figuren, Kamera, HUD,
    // Textfenster), die Spielerfigur steuert der Spieler.
    if (const auto carry = s.carry(); carry && s.info().map == kIntroEndMap)
        if (auto field = FieldStage::after_script(data_, *room, s.next_first_frame(), *carry, s.ppu())) {
            field->set_pass_seam(map_seam_, map_after_seam_);
            return field;
        }
    // Rückfall, wo der Nachbau des Vorspanns vorher endet: sichtbar an der Stelle, an der das Original den Spieler
    // übernimmt (Prüfpunkt 72-erste-spielbare-karte), mit dem Lied der Karte sofort, statt schwarz und still
    // weiterzumachen.
    log_line("Vorspann: Karte 70 ohne Übergabe (Rückfall)");
    FieldStage::Start start;
    start.first_frame = s.next_first_frame();
    start.camera_x = kIntroEndCameraX;
    start.camera_y = kIntroEndCameraY;
    start.song = kIntroEndSong;
    return std::make_unique<FieldStage>(*room, start);
}

std::unique_ptr<Scene> Flow::field_scene(const Scene& s) const {
    // Aus dem Lademenü ("Yes") die Karte des Spielstands, sonst der Vorspann.
    const int map = s.kind() == SceneKind::LoadSelect && s.info().map >= 0 ? s.info().map : kPrologueMap;
    const Room* room = data_.room(map);
    if (!room) return nullptr;  // GameData lädt den Vorspann und die Karten gültiger Spielstände; Plätze mit
    // unbekannter Karte gelten im Lademenü als leer (slot_summary), ohne Karte bliebe die Szene stehen
    FieldStage::Start start;
    start.first_frame = s.next_first_frame();
    start.inherited_song = s.song();
    start.camera_x = kPrologueCameraX;
    start.camera_y = kPrologueCameraY;
    start.song = kPrologueSong;
    start.song_delay = kPrologueSongDelay;
    return std::make_unique<FieldStage>(*room, start);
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

bool Flow::film_running() const {
    const Scene& s = *scene_;
    if (s.exit() != SceneExit::None) return false;
    if (s.kind() == SceneKind::Intro) return true;
    return s.kind() == SceneKind::Boot && s.frame() < kTitlePressStartFrame;
}

int Flow::skip_film() {
    const SceneKind kind = scene_->kind();
    int steps = 0;
    while (steps < kMaxSkipSteps && scene_->kind() == kind && film_running()) {
        step(0);
        ++steps;
    }
    return steps;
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
