// Namenseingabe aus einem Skript (NAME_INPUT $7F, Handler $8CE57B): "What's his name?" im Dorf. Das Spiel schaltet das
// Bild ab, baut das Menübild ($8CBB0A) und die Fenster der Namenseingabe ($8D8000, wie beim Jungen im Titel,
// scene/name_entry), blendet ein und läuft in der Eingabeschleife ($8D824F), bis der Name steht. Danach der Rückweg
// wie aus dem Speichermenü ($8EE08B bis $8F87D4), Helligkeit 0 und Blende auf 15 ($0106, $0B83).
//
// Nicht gegen das Orakel geprüft (die Aufnahme fehlt, docs/slice.md "Speicherpunkt und Hund"): Takt und Bild folgen
// der Namenseingabe aus dem Lademenü (kSpritesAfterMenu), die Rückkehr der des Speichermenüs.
#include <algorithm>
#include <string>

#include "scene/hud.h"
#include "scene/script_map.h"
#include "script/memory.h"
#include "script/text_box.h"

namespace evermore {
namespace {

// Tabelle ab $8CE5FE: je Operand (0, 3) Adresse des Namenspuffers (Wort) und Bank (Byte).
constexpr std::uint32_t kBufferTable = 0x8CE5FE;
constexpr std::size_t kNameBytes = script::kDogName - script::kBoyName;

}  // namespace

void ScriptMap::open_name_input(std::uint16_t operand) {
    if (!page_out_ || (operand != 0 && operand != 3))
        return vm_.fail("$7F: Namenseingabe ohne Menübild oder mit Operand " + std::to_string(operand));
    const std::uint16_t buffer = rom_snes_u16(rom_, kBufferTable + operand);
    const std::uint8_t* at = vm_.mem.data() + buffer;
    // $8CE5B8: der Hundename beginnt mit der Vorgabe $C5:0712 (leer).
    if (buffer == script::kDogName) std::fill_n(vm_.mem.data() + buffer, kNameBytes, std::uint8_t{0});
    const std::vector<std::uint8_t> name(at, std::find(at, at + kNameBytes, std::uint8_t{0}));
    const auto who = buffer == script::kDogName ? NameEntryScene::Who::Dog : NameEntryScene::Who::Boy;
    colors_before_page_ = out_.obj_colors();
    naming_.emplace(page_out_->menu(), shown_, frame_, who, NameEntryScene::From::Field, name);
    naming_buffer_ = buffer;
    vm_.suspend();
}

void ScriptMap::name_input_frame() {
    // NOLINTBEGIN(bugprone-unchecked-optional-access): nur mit naming_ gerufen.
    NameEntryScene& scene = *naming_;
    scene.step(buttons_);
    shown_ = scene.state();
    if (scene.sound() != 0) play_sound(static_cast<std::uint16_t>(scene.sound()));
    if (!scene.done()) return;
    std::uint8_t* at = vm_.mem.data() + naming_buffer_;
    std::fill_n(at, kNameBytes, std::uint8_t{0});
    std::copy_n(scene.name().begin(), std::min(scene.name().size(), kNameBytes - 1), at);
    // $8EE08B bis $8F87D4 wie nach dem Speichermenü: Karte, Fenstersystem und HUD neu.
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
