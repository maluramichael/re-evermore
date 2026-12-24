#include "game/headless.h"

#include <string>

#include "core/log.h"
#include "re/optional.h"

namespace evermore {
namespace game {
namespace {

WindowOptions hidden() {
    WindowOptions o;
    o.visible = false;
    o.client_w = kSnesWidth;
    o.client_h = kSnesHeight;
    return o;
}

}  // namespace

HeadlessRun::HeadlessRun(Game& game, const re::optional<KeyScript>& script)
    : game_(game), first_frame_(game.flow().scene().frame()), script_(script), window_(hidden()) {
    if (script_)
        game_.set_before_step(
            [this](int frame) { script_->send([this](int vk, bool down) { window_.post_key(vk, down); }, frame); });
}

HeadlessRun::~HeadlessRun() {
    game_.set_before_step({});
}

bool HeadlessRun::play_to(int frame) {
    if (frame < first_frame_) {
        log_line("Bild " + std::to_string(frame) + " liegt vor dem Stand, ab dem gespielt wird (Bild " +
                 std::to_string(first_frame_) + ")");
        return false;
    }
    const debug::KeyDown keys = [this](int vk) { return window_.key_down(vk); };
    for (int step = 0; step < kMaxHeadlessSteps && game_.flow().scene().frame() < frame; ++step) {
        window_.pump();
        game_.update(keys, 1);
    }
    const Scene& end = game_.flow().scene();
    if (end.frame() >= frame) return true;
    log_line("Bild " + std::to_string(frame) + " nicht erreicht, Ende in " + end.name() + " bei Bild " +
             std::to_string(end.frame()));
    return false;
}

}  // namespace game
}  // namespace evermore
