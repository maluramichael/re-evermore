#include "scene/field_page.h"

#include "script/main_loop.h"
#include "script/memory.h"

namespace evermore {
namespace {

// $8EE53B: ab dem zweiten Bild die Helligkeit 14 bis 1, dann Zwangsaustastung; danach ein Bild mit leerer
// Anzeigeliste und im nächsten der Aufbau.
constexpr int kLastStep = 15, kBlankStep = 16, kClearStep = 17, kBuildStep = 18;
constexpr std::uint8_t kBlank = 0x8F;
constexpr std::uint16_t kFadeIn = 0x800F;  // $0B83: bis Helligkeit 15

void start_fade_in(script::Vm& vm) {
    vm.mem[script::kBrightness] = 0;
    vm.w16(script::kFadeRequest, kFadeIn);
}

}  // namespace

PageFrameStep FieldPage::step(const PageContext& c, script::Vm& vm, std::uint16_t held) {
    PadLatch latch = read_pad_latch(c.wram, held);
    store_pad_latch(c.wram, latch);
    if (phase_ == Phase::FadeOut) return fade_out(c, vm);
    return loop(c, vm, held);
}

void FieldPage::start_fade_out(Next next) {
    phase_ = Phase::FadeOut;
    next_ = next;
    count_ = 0;
}

PageFrameStep FieldPage::fade_out(const PageContext& c, script::Vm& vm) {
    PageFrameStep out;
    const int n = ++count_;
    if (n <= kLastStep)
        vm.mem[script::kBrightness] = static_cast<std::uint8_t>(kBlankStep - n);
    else if (n == kBlankStep)
        vm.mem[script::kBrightness] = kBlank;
    else if (n == kClearStep)
        out.clear_sprites = true;
    if (n < kBuildStep) return out;
    if (next_ == Next::Leave) {
        on_menu_ = false;
        out.leave = true;
        start_fade_in(vm);
        return out;
    }
    page_->build(c);
    out.enter = next_ == Next::Enter;
    out.show = true;
    on_menu_ = true;
    phase_ = Phase::Loop;
    first_pass_ = true;
    return out;
}

PageFrameStep FieldPage::loop(const PageContext& c, script::Vm& vm, std::uint16_t held) {
    PageFrameStep out;
    if (first_pass_) {
        first_pass_ = false;
        start_fade_in(vm);
    } else {
        PadLatch latch;
        latch.restore(held, peek_u16(c.wram, kPadLatchAddress));
        const PageStep step = page_->input(c, latch);
        store_pad_latch(c.wram, latch);
        out.sound = step.sound;
        out.apu_cmd = step.apu_cmd;
        out.apu_param = step.apu_param;
        if (step.event == PageEvent::Leave || step.event == PageEvent::Rebuild) {
            start_fade_out(step.event == PageEvent::Leave ? Next::Leave : Next::Rebuild);
            return out;
        }
        out.show = step.event == PageEvent::Changed;
    }
    out.draw = true;
    page_->draw(c, out.sprites);
    script::step_fade(vm);
    return out;
}

}  // namespace evermore
