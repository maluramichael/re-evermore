#include "game/flow.h"

#include <algorithm>
#include <type_traits>
#include <utility>

#include "core/log_line.h"
#include "game/field_stage.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"
#include "script/memory.h"

namespace evermore::game {

bool Flow::can_use_party_cheat() const {
    return scene_->kind() == SceneKind::Field && static_cast<const FieldStage&>(*scene_).can_use_party_cheat();
}

bool Flow::use_party_cheat(PartyCheat cheat) {
    if (scene_->kind() != SceneKind::Field || !static_cast<FieldStage&>(*scene_).use_party_cheat(cheat)) return false;
    require_memory_slot();
    return true;
}

bool Flow::set_alchemy_place(std::size_t place, int choice) {
    if (scene_->kind() != SceneKind::Field || !static_cast<FieldStage&>(*scene_).set_alchemy_place(place, choice))
        return false;
    require_memory_slot();
    return true;
}

evermore::span<const std::uint8_t> Flow::field_wram() const {
    if (scene_->kind() != SceneKind::Field) return {};
    return static_cast<const FieldStage&>(*scene_).wram();
}

// Snapshots are copies of the scenes (clone); BootStage, IntroStage and the game of FieldStage replay instead.
static_assert(std::is_copy_constructible_v<NameStage>);
static_assert(std::is_copy_constructible_v<LoadMenuStage>);

namespace {

constexpr const char* kNoHandover = "Vorspann: Karte 70 ohne Übergabe (Rückfall)";

void merge(SceneReport& into, const SceneReport& from) {
    if (into.halt.empty()) into.halt = from.halt;
    for (const std::string& gap : from.gaps)
        if (std::find(into.gaps.begin(), into.gaps.end(), gap) == into.gaps.end()) into.gaps.push_back(gap);
    into.spared += from.spared;
}

}  // namespace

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
            // From the load menu ("Yes") the game loads the slot; after name entry the new game starts with the intro;
            // after the intro it goes on to map 70.
            if (s.kind() == SceneKind::LoadSelect && s.info().slot >= 0)
                return std::make_unique<IntroStage>(data_, s.next_first_frame(), s.song(), s.ppu(), s.carry(),
                                                    data_.sram().slot(s.info().slot));
            if (s.kind() == SceneKind::NameEntry)
                return std::make_unique<IntroStage>(data_, s.next_first_frame(), s.song(), s.ppu(), intro_carry(s));
            if (s.kind() == SceneKind::Intro) return after_intro(s);
            return field_scene(s);
        case SceneExit::Demo:
            return std::make_unique<IntroStage>(data_, s.frame(), s.song(), s.ppu(), s.carry());
        case SceneExit::Title:
            return std::make_unique<BootStage>(data_, true);
        case SceneExit::Retry: {
            const auto carry = s.carry();
            std::vector<std::uint8_t> name;
            if (carry)
                for (std::size_t i = script::kBoyName; i < script::kDogName && carry->memory[i] != 0; ++i)
                    name.push_back(carry->memory[i]);
            return std::make_unique<NameStage>(data_, s.ppu(), s.next_first_frame(), NameEntryScene::From::Title, 0,
                                               carry, name);
        }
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
    // After a game over the start script jumps to the jungle (kRetryMap), otherwise the intro ends on map 70.
    const int loaded = static_cast<const IntroStage&>(s).loaded_map();
    const int end = loaded >= 0 ? loaded : s.info().map == IntroScene::kRetryMap ? IntroScene::kRetryMap : kIntroEndMap;
    const Room* room = data_.room(end);
    if (!room) return nullptr;  // GameData always loads the maps of the intro, the jungle on first access
    // Finished regularly: the map takes over state and picture of the intro as from a dump (figures, camera, HUD,
    // text window), the player controls the player figure.
    if (const auto carry = s.carry(); carry && s.info().map == end)
        if (auto field = FieldStage::after_script(data_, *room, s.next_first_frame(), *carry, s.ppu())) {
            field->set_pass_seam(map_seam_, search_seam_);
            return field;
        }
    // Fallback where the rebuilt intro ends early: visible at the place where the original takes over the player
    // (checkpoint 72-erste-spielbare-karte), with the map's song at once, instead of going on black and silent.
    log_line(kNoHandover);
    FieldStage::Start start;
    start.first_frame = s.next_first_frame();
    start.camera_x = kIntroEndCameraX;
    start.camera_y = kIntroEndCameraY;
    start.song = kIntroEndSong;
    return std::make_unique<FieldStage>(*room, start);
}

std::unique_ptr<Scene> Flow::field_scene(const Scene& s) const {
    // From the load menu ("Yes") the map of the save, otherwise the intro.
    const int map = s.kind() == SceneKind::LoadSelect && s.info().map >= 0 ? s.info().map : kPrologueMap;
    const Room* room = data_.room(map);
    if (!room) return nullptr;  // GameData loads the intro and the maps of valid saves; slots with
    // an unknown map count as empty in the load menu (slot_summary), without a map the scene would stand still
    FieldStage::Start start;
    start.first_frame = s.next_first_frame();
    start.inherited_song = s.song();
    start.camera_x = kPrologueCameraX;
    start.camera_y = kPrologueCameraY;
    start.song = kPrologueSong;
    start.song_delay = kPrologueSongDelay;
    return std::make_unique<FieldStage>(*room, start);
}

void Flow::set_god_mode(bool on) {
    god_mode_ = on;
    apply_cheats(*scene_);
}

void Flow::set_max_damage(bool on) {
    max_damage_ = on;
    apply_cheats(*scene_);
}

void Flow::set_walk_through_walls(bool on) {
    if (walk_through_walls_ == on) return;
    if (walk_through_walls_) require_memory_slot();  // turning it off can also move the party
    walk_through_walls_ = on;
    apply_cheats(*scene_);
}

void Flow::apply_cheats(Scene& scene) const {
    if (scene.kind() != SceneKind::Field) return;
    auto& field = static_cast<FieldStage&>(scene);
    field.set_god_mode(god_mode_);
    field.set_max_damage(max_damage_);
    field.set_walk_through_walls(walk_through_walls_);
}

SceneReport Flow::report() const {
    SceneReport r = past_;
    merge(r, scene_->report());
    return r;
}

void Flow::enter(std::unique_ptr<Scene> next) {
    merge(past_, scene_->report());
    if (scene_->kind() == SceneKind::Intro && next->kind() == SceneKind::Field &&
        !static_cast<const FieldStage&>(*next).handed_over())
        merge(past_, {{}, {kNoHandover}, 0});
    apply_cheats(*next);
    log_line(std::string("Szene ") + next->name() + " ab Bild " + std::to_string(next->frame()));
    scene_ = std::move(next);
    entry_ = scene_->clone();
    entry_ticks_ = inputs_.size();
}

void Flow::step(std::uint16_t buttons) {
    if (max_damage_ || walk_through_walls_) require_memory_slot();
    if (scene_->kind() == SceneKind::Field)
        static_cast<FieldStage&>(*scene_).set_spell_target_width(spell_target_width_);
    scene_->step(buttons);
    if (scene_->kind() == SceneKind::Field && static_cast<const FieldStage&>(*scene_).wide_spell_selection())
        require_memory_slot();
    inputs_.push_back(buttons);
    if (auto next = next_scene()) enter(std::move(next));
}

bool Flow::film_running() const {
    const Scene& s = *scene_;
    if (s.exit() != SceneExit::None) return false;
    if (s.kind() == SceneKind::Intro || s.kind() == SceneKind::Demo) return true;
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
    return {scene_->clone(), entry_->clone(), inputs_, entry_ticks_, memory_only_};
}

void Flow::load(const Snapshot& s) {
    scene_ = s.scene->clone();
    entry_ = s.entry->clone();
    inputs_ = s.inputs;
    entry_ticks_ = s.entry_ticks;
    memory_only_ = s.memory_only;
    apply_cheats(*scene_);
}

void Flow::restart_scene() {
    scene_ = entry_->clone();
    apply_cheats(*scene_);
    inputs_.resize(entry_ticks_);
}

void Flow::replay(const std::vector<std::uint16_t>& inputs) {
    scene_ = origin_->clone();
    apply_cheats(*scene_);
    entry_ = scene_->clone();
    inputs_.clear();
    entry_ticks_ = 0;
    memory_only_ = false;
    past_ = {};
    for (const std::uint16_t b : inputs) step(b);
}

}  // namespace evermore::game
