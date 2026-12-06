#include "game/intro_stage.h"

namespace evermore::game {

IntroStage::IntroStage(const GameData& data, int first_frame, int inherited_song, const PpuState& before)
    : data_(data),
      first_frame_(first_frame),
      inherited_song_(inherited_song),
      before_(before),
      scene_(std::make_unique<IntroScene>(data.rom(), IntroScene::start_memory(data.any_save()), before_,
                                          first_frame + 1)) {}

void IntroStage::step(std::uint16_t /*buttons*/) {
    // Der Vorspann wertet keine Tasten aus; Ton geht über song() an den Ablauf.
    scene_->step();
    ++steps_;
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
    // Bis das erste Lied des Vorspanns lädt (Bild 2647), läuft das der Namenseingabe weiter.
    return scene_->song() ? scene_->song() : inherited_song_;
}

std::unique_ptr<Scene> IntroStage::clone() const {
    auto copy = std::make_unique<IntroStage>(data_, first_frame_, inherited_song_, before_);
    for (int i = 0; i < steps_; ++i) copy->scene_->step();
    copy->steps_ = steps_;
    return copy;
}

}  // namespace evermore::game
