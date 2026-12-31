// Name entry from a script (NAME_INPUT $7F, handler $8CE57B): "What's his name?" in the village. The game disables
// the display, builds the menu backdrop ($8CBB0A) and name entry windows ($8D8000, as for the boy at the title,
// scene/name_entry), fades in and runs the input loop ($8D824F) until the name is set. It returns as from the save
// menu ($8EE08B through $8F87D4), with brightness 0 and fade set to 15 ($0106, $0B83).
//
// The oracle recording is missing (save point and dog section of docs/slice.md). Timing and visuals follow name
// entry from the load menu (kSpritesAfterMenu), and the return follows the save menu.
#include <algorithm>
#include <string>

#include "scene/hud.h"
#include "scene/script_map.h"
#include "script/memory.h"
#include "script/text_box.h"

namespace evermore {
namespace {

// Table at $8CE5FE: name buffer address (word) and bank (byte) per operand (0, 3).
constexpr std::uint32_t kBufferTable = 0x8CE5FE;
constexpr std::size_t kNameBytes = script::kDogName - script::kBoyName;

}  // namespace

void ScriptMap::open_name_input(std::uint16_t operand) {
    if (!page_out_ || (operand != 0 && operand != 3))
        return vm_.fail("$7F: Namenseingabe ohne Menübild oder mit Operand " + std::to_string(operand));
    const std::uint16_t buffer = rom_snes_u16(rom_, kBufferTable + operand);
    const std::uint8_t* at = vm_.mem.data() + buffer;
    // $8CE5B8: the dog's name starts with the default at $C5:0712 (empty).
    if (buffer == script::kDogName) std::fill_n(vm_.mem.data() + buffer, kNameBytes, std::uint8_t{0});
    const std::vector<std::uint8_t> name(at, std::find(at, at + kNameBytes, std::uint8_t{0}));
    const auto who = buffer == script::kDogName ? NameEntryScene::Who::Dog : NameEntryScene::Who::Boy;
    colors_before_page_ = out_.obj_colors();
    naming_.emplace(page_out_->menu(), shown_, frame_, who, NameEntryScene::From::Field, name);
    naming_buffer_ = buffer;
    vm_.suspend();
}

void ScriptMap::name_input_frame() {
    // NOLINTBEGIN(bugprone-unchecked-optional-access): only called with naming_ set.
    NameEntryScene& scene = *naming_;
    scene.step(buttons_);
    shown_ = scene.state();
    if (scene.sound() != 0) play_sound(static_cast<std::uint16_t>(scene.sound()));
    if (!scene.done()) return;
    std::uint8_t* at = vm_.mem.data() + naming_buffer_;
    std::fill_n(at, kNameBytes, std::uint8_t{0});
    std::copy_n(scene.name().begin(), std::min(scene.name().size(), kNameBytes - 1), at);
    // $8EE08B through $8F87D4 as after the save menu: rebuild map, window system and HUD.
    out_.return_from_menu(*field_, scene.state(), vm_.r16(script::kWindowStyleOption));
    out_.queue_colors(
        {ObjColorUpload{ObjPaletteSnes::kFirstColor, {colors_before_page_.begin(), colors_before_page_.end()}}});
    for (const Field::Hud& box : {boy_hud(vm_.mem), dog_hud(vm_.mem)})
        if (box.on) out_.put_hud_box(box);
    script::reset_text_windows(vm_);  // $8CAED7
    vm_.mem[script::kBrightness] = 0;
    vm_.w16(script::kFadeRequest, script::kFadeInRequest);
    naming_.reset();
    continue_pass();
    // NOLINTEND(bugprone-unchecked-optional-access)
}

}  // namespace evermore
