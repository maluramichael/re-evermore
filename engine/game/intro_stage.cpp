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

// Das erste schwarze Bild der Namenseingabe ist schon die Zwangsaustastung des Laders von Karte 49: im Orakel
// Helligkeit 1 in Bild 2618, Karte 49 ($0ADB) und $8F ab 2619 (trace.csv). Die Namenseingabe ist ein Bild nach ihrem
// ersten schwarzen fertig (NameEntryState::step_brightness). Der erste Durchlauf des Vorspanns zählt vom Laden an.
constexpr int kLoaderBeforeNameEnd = 1;

// Spielzustand für die Skript-VM: die Übergabe von Titel und Namenseingabe, ohne sie (Einstieg ohne Titel) der Ersatz
// des Vorspanns.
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
    // Die Bilder des Laders, die die Namenseingabe schon gezeigt hat (schwarz), holt der Vorspann ohne Anzeige nach:
    // höchstens kLoaderBeforeNameEnd + 1 Schritte (die Szene steht nach dem Bau beim Bild vor dem Laden).
    for (int i = 0; i <= kLoaderBeforeNameEnd && scene_->frame() < first_frame; ++i) advance(0);
}

void IntroStage::advance(std::uint16_t buttons) {
    scene_->step(buttons);
    const auto& apu = scene_->apu_commands();
    for (std::size_t i = sounds_.size(); i < apu.size(); ++i) sounds_.push_back(apu[i]);
}

void IntroStage::step(std::uint16_t buttons) {
    // Ton geht über song() an den Ablauf.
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
    // Nur am regulären Ende: wo der Nachbau abbricht, ist der Stand nicht der des Originals (Rückfall im Ablauf).
    if (!scene_->done()) return nullptr;
    auto c = std::make_shared<SceneCarry>();
    c->field = scene_->field_snes().carry();
    c->map.emplace(scene_->handover());
    c->memory = scene_->script().mem;
    if (slot_ && slot_->position) scene_->restore_saved_position(c->memory, *slot_->position);
    // Den Palettenpuffer führt die Karte (Field::palette); im Speicher der VM steht er nur bis zum letzten
    // Kartenwechsel.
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
    // Bis das erste Lied des Vorspanns lädt (Bild 2647), läuft das der Namenseingabe weiter.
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
