// The buy and sell rings of a shop on the map (script expressions $5A and $5B, docs/slice/laden.md). The script stands
// while it is open: the ring runs in ring_pass() like the one of a figure (script_map_ring.cpp), beside it stands the
// purse.
#include "scene/script_map.h"
#include "script/text_box.h"

namespace evermore {

bool ScriptMap::open_shop_ring(std::uint16_t keeper, bool sell) {
    if (!ring_) return false;
    const menu::RingStep step = ring_->open_shop(vm_.mem, keeper, sell);
    if (!ring_->active()) {
        vm_.answer(FieldRing::shop_result(vm_.mem, sell));
        return false;
    }
    text_.second.record = script::kShopPurseWindow;
    script::build_purse_window(vm_, text_.second.record);
    open_second_window();
    script::show_purse(vm_, *this);
    ring_out_.darken(*ring_, *field_, out_);
    ring_frame(step);
    return true;
}

// $8EA3BA, $8EA3C9: a frame, the title window, another frame, the purse. Then the expression has its value.
void ScriptMap::close_shop_windows() {
    const auto close_title = [this] {
        vm_.w16(text_.main.record + script::kTextState, 0);
        out_.text().close(text_.main.content, placement(text_.main));
    };
    const auto close_purse_window = [this] {
        vm_.w16(text_.second.record + script::kTextState, 0);
        close_purse();
        text_.second.record = script::kSecondTextWindow;
        vm_.answer(FieldRing::shop_result(vm_.mem, ring_->selling()));
    };
    wait_frame(close_title);
    wait_frame(close_purse_window);
}

}  // namespace evermore
