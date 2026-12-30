// The purse beside a dialogue on the map (script commands $9F, $A0, $A1; script/text_box.h): the second window of the
// text display and the color row of the coin beside it. The coin itself is a sprite (FieldActors::purse_coin).
#include <string>

#include "scene/script_map.h"
#include "text/number.h"

namespace evermore {

void ScriptMap::open_purse() {
    constexpr int kCoinRow = 2;
    open_second_window();
    actors_.share_palette_row(vm_, kCoinRow, kCoinPalette);
}

void ScriptMap::open_second_window() {
    ScriptWindow& w = text_.second;
    sync_text_from_vm(w);
    text_window_clear(w.content);
    w.open = true;
    text_window_tilemap(w.content, placement(w), out_.text().vram);
}

void ScriptMap::show_purse(std::uint32_t amount) {
    ScriptWindow& w = text_.second;
    text_window_clear(w.content);  // $8CB2F2
    const std::string text = game_number(amount);
    TextWriter(w.content, font_, {text.begin(), text.end()}).run();
    sync_text_to_vm(w);
}

void ScriptMap::close_purse() {
    text_.second.open = false;
    out_.text().close(text_.second.content, placement(text_.second));
}

}  // namespace evermore
