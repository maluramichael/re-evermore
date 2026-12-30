#pragma once
// Text display of a scene with scripts, the state with meaning: its windows and whether they are open. How this becomes
// tilemap, tiles and colors on BG3 is the SNES output (scene/text_screen_snes). The intro fills both and passes them on
// to the map scene (game/scene.h, SceneCarry).
#include <cstdint>
#include <functional>

#include "scene/pad.h"
#include "script/text_box.h"
#include "text/window.h"

namespace evermore {

// One window. Its position, tiles and frame kind stay in its record in the memory of the VM and are read there
// (window_placement, ScriptMap::framed_window): scripts, ring menu and game over write the record directly.
struct ScriptWindow {
    std::uint16_t record = script::kTextWindows;
    TextWindow content;  // writing position, gaps, flags, size, placed glyphs
    bool open = false;   // main window: between MSGBOX ($47) and CLEAR_TEXT ($55)
};

struct TextScreen {
    ScriptWindow main;
    // The purse beside a dialogue, open between the script commands $9F ($8CE9B1) and $A1 ($8CEA60), and beside a shop
    // ring, there with the record $03DD.
    ScriptWindow second{script::kSecondTextWindow, {}, false};
};

// A framed window rolls shut.
struct WindowClosing {
    int rows;  // the height that still stands
    std::function<void()> then;
};

// A choice in the text window ($8CAB84): the chosen line; a round per frame with a key repeat of its own.
struct ChoiceInput {
    int line = 0;
    KeyRepeat repeat{0xDF00};
};

}  // namespace evermore
