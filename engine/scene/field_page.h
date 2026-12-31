#pragma once
// Status page flow on the field ($8E92AE onward): Fade out, build the page, fade in, loop, fade out, return to
// the field. Each step is a video frame while the main loop is paused. The state tracks brightness ($0106,
// $0B83) and buttons ($0104) and tells the renderer what to draw.
//
// The engine skips the time the original spends computing while the screen is black (docs/plan.md, lost ticks).
// Only the frames the code explicitly waits for separate the fade-out from setup.
#include <cstdint>
#include <memory>
#include <vector>

#include "scene/page.h"
#include "script/vm.h"

namespace evermore {

// What the renderer should do this frame.
struct PageFrameStep {
    bool clear_sprites = false;  // Empty display list ($808FED)
    bool enter = false;          // Load the menu background ($8CBB0A) and show the page
    bool show = false;           // Redraw screen() after R or a change
    bool draw = false;           // Figures for this iteration: sprites
    bool leave = false;          // Return to the field and run one main loop iteration in the same step
    std::uint8_t sound = 0;
    std::uint8_t apu_cmd = 0;
    std::uint16_t apu_param = 0;
    std::vector<SpriteDraw> sprites;
};

class FieldPage {
public:
    // Starts on the frame in which B selects the page.
    explicit FieldPage(std::unique_ptr<Page> page) : page_(std::move(page)) {}

    PageFrameStep step(const PageContext& c, script::Vm& vm, std::uint16_t held);
    // The menu background replaces the map.
    bool on_menu_screen() const { return on_menu_; }
    const Page& page() const { return *page_; }

private:
    enum class Phase : std::uint8_t { FadeOut, Loop };
    enum class Next : std::uint8_t { Enter, Rebuild, Leave };

    PageFrameStep fade_out(const PageContext& c, script::Vm& vm);
    PageFrameStep loop(const PageContext& c, script::Vm& vm, std::uint16_t held);
    void start_fade_out(Next next);

    std::unique_ptr<Page> page_;
    Phase phase_ = Phase::FadeOut;
    Next next_ = Next::Enter;
    int count_ = 0;
    bool first_pass_ = false;  // First iteration of the loop: request the fade-in before processing buttons
    bool on_menu_ = false;
};

}  // namespace evermore
