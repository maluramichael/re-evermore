// Scripted map loader (scene/script_map.h): the changes $908E95 makes to game state, and the map transition
// $8CDF5A.
#include <algorithm>
#include <string>
#include <utility>

#include "core/bytes.h"
#include "scene/effect_script.h"
#include "scene/hud.h"
#include "scene/party.h"
#include "scene/script_map.h"
#include "script/main_loop.h"
#include "script/ops.h"
#include "script/text_box.h"

namespace evermore {

using script::kPaletteBuffer;
using script::u16;
using script::Vm;

namespace {

// Writes to game state by loader $908E95, grouped by purpose.
// Map size in cells ($08EE/$08F0), map and actor bounds, and parallax offsets set to 0.
void write_map_extent(Vm& vm, const Room& room) {
    vm.w16(script::kMapCells, static_cast<std::uint16_t>(room.width));
    vm.w16(script::kMapCells + 2u, static_cast<std::uint16_t>(room.height));
    script::set_map_bounds(
        vm, {0, 0, static_cast<std::uint16_t>(room.width * 16), static_cast<std::uint16_t>(room.height * 16)});
    // $908FDA: actors stay 14 pixels from the left and right map edges and 7 from the top and bottom.
    constexpr std::uint16_t kMarginX = 0x0E, kMarginY = 0x07;
    vm.w16(script::kMoveBounds, kMarginX);
    vm.w16(script::kMoveBounds + 2u, kMarginY);
    vm.w16(script::kMoveBounds + 4u, u16(room.width * 16 - kMarginX));
    vm.w16(script::kMoveBounds + 6u, u16(room.height * 16 - kMarginY));
    for (const std::uint16_t a :
         {script::kParallaxSubX, script::kParallaxSubY, script::kParallaxAddX, script::kParallaxAddY})
        vm.w16(a, 0);  // $908FFB
}

// Trigger lists and their offset (bytes 0 and 1 of the room blob).
void write_map_triggers(Vm& vm, const Room& room) {
    vm.w16(script::kTriggerOffsetX, room.header[0]);
    vm.w16(script::kTriggerOffsetY, room.header[1]);
    vm.w16(script::kStepTriggerBytes, u16(room.step_triggers.bytes));
    write_u24(vm.mem, script::kStepTriggerList, room.step_triggers.address);
    vm.w16(script::kButtonTriggerBytes, u16(room.button_triggers.bytes));
    write_u24(vm.mem, script::kButtonTriggerList, room.button_triggers.address);
}

// Map defaults: follow camera (target $FFFF) with its dead zone ($908ECB), and the next actor's defaults.
void write_map_defaults(Vm& vm) {
    vm.w16(script::kCamTargetX, 0xFFFF);
    vm.w16(script::kCamTargetY, 0xFFFF);
    vm.w16(script::kCamSpeed, 0x0080);
    for (std::uint16_t i = 0; i < 4; ++i) vm.w16(u16(script::kCamNear + 2 * i), script::kCamNearDefault[i]);
    // $908EEE-$908EFE: at height $23C5 or above, bodies draw in front of everything (sprite/actor_snes.cpp).
    // Without this value every floating actor had priority 3. Also clear $23C1 (actors in front), $23C3 and $23BF
    // to 0.
    vm.w16(0x23C5, 0x2000);
    for (const int a : {0x23C1, 0x23C3, 0x23BF}) vm.w16(u16(a), 0);
    vm.w16(actors::kSpawnLevel, 0xFFFF);  // $908F24: use the map again for the next actor's level and field +$40
    vm.w16(actors::kSpawnField40, 0xFFFF);
    vm.w16(script::kFamiliesSkipped, 0);  // $909083
    vm.w16(script::kFamiliesLoaded, 0);
    for (std::uint16_t n = 1; n < actors::kNpcSlots; ++n)  // $908F2C: clear second scripts for NPCs 2-5
        vm.w16(u16(actors::kNpcScriptB + 2 * n), 0xFFFF);
}

// Parallax ($22FA/$22FB, Field::Parallax): the loader sets 0, then runs the initializer for the scroll type (header
// byte 8, table $908E77: $909A86, $909AAF, $909B40, $909B5D) before the first pass. Scripts can change it later.
// false means the scroll type has no implementation.
bool write_parallax_start(Vm& vm, const Room& room) {
    constexpr std::array<std::uint8_t, 4> kParallaxStart = {0x10, 0x10, 0x14, 0x0C};
    const int mode = room.header[8];
    if (mode >= static_cast<int>(kParallaxStart.size())) return false;
    vm.mem[script::kParallaxX] = kParallaxStart[static_cast<std::size_t>(mode)];
    vm.mem[script::kParallaxY] = kParallaxStart[static_cast<std::size_t>(mode)];
    vm.w16(script::kCamFraction, 0);  // $0F3A: 0 after every load in the recording
    return true;
}

}  // namespace

void ScriptMap::load_map(int map, FieldCarry carry, evermore::span<const std::uint8_t> vram_before) {
    room_ = rooms_(map);
    if (!room_) return vm_.fail("Karte " + std::to_string(map) + " nicht geladen");
    field_.emplace(*room_);
    // The loader fills only the map's palette family rows in the palette buffer. Other rows there keep their old
    // contents (checkpoint 32 dump still has row 7 from the title), while CGRAM colors do not.
    for (std::size_t i = 16 * (1 + std::min(room_->families.size(), kRoomBgFamilies)); i < ObjPaletteSnes::kFirstColor;
         ++i)
        field_->palette[i] = vm_.r16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(i));
    out_.load_map(*field_, std::move(carry), vram_before);
    // The loader places the grid and map sets at $7F:0000. Steering without a block reads them there ($8F9BC6).
    const FieldCarry carried = out_.map().carry();  // Copy so begin and end come from the same object
    std::copy(carried.bank7f.begin(), carried.bank7f.end(), vm_.mem.begin() + 0x10000);
    vm_.w16(script::kMap, static_cast<std::uint16_t>(map));
    write_map_extent(vm_, *room_);
    for (unsigned i = 0; i < 4; ++i) {
        vm_.mem[script::kMapLayers + i] = room_->header[4 + i];
        out_.layers[i] = room_->header[4 + i];  // The loader also writes them to the registers ($90901E)
    }
    write_map_triggers(vm_, *room_);
    write_map_defaults(vm_);
    vm_.mem[script::kBrightness] = script::kForcedBlank | script::kFullBrightness;  // Loader runs during forced blank
    const bool parallax_ready = write_parallax_start(vm_, *room_);
    script::clear_map_variables(vm_);
    script::reset_text_windows(vm_);
    side_draws_.clear();
    clear_effect_scripts(vm_.mem);  // $908E9C
    vm_.w16(kParticlePasses, 0);    // $908EA7
    actors_.reset_map(vm_);
    vm_.w16(actors::kActiveLimit, 6);  // $908EB8
    vm_.w16(actors::kNpcLimit, 21);    // $908EE7
    request_gear_again(vm_);           // $908F3E
    // $90CBCD (from $908F64): clear OBJ palette flags. The SNES output populates CGRAM ($90CBCD), loads palettes
    // ($90D043) and builds sprite tables ($808E99 from $9092A5) before it next writes actors or colors
    // (MapSnes::apply_loader_output). It reads the buffer now, before the party palettes.
    actors_.reset_palettes(vm_);
    request_loader_output();
    load_party_palettes(vm_, actors_);  // $90CC1F from $9092A9 at the end of the loader
    // Report unsupported scrolling after the loader has committed the destination's palettes.
    if (!parallax_ready) vm_.fail("Scrollart ohne Nachbau");
}

void ScriptMap::request_loader_output() {
    std::vector<std::uint16_t> colors(ObjPaletteSnes::map_load_colors(room_->families.size()));
    for (std::size_t i = 0; i < colors.size(); ++i)
        colors[i] = vm_.r16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(ObjPaletteSnes::kFirstColor + i));
    out_.request_loader_output(std::move(colors));
}

void ScriptMap::change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) {
    // If the destination map is missing, keep the old one, make it visible again and stop the VM without tearing
    // down the map.
    if (!rooms_(map)) {
        vm_.w16(script::kMap, static_cast<std::uint16_t>(room_->index));
        vm_.mem[script::kBrightness] = script::kFullBrightness;
        return vm_.fail("Karte " + std::to_string(map) + " nicht geladen");
    }
    // $8FB33F before loader $908E95. The original loader takes 20-29 frames without a pass. The engine omits those
    // lost cycles.
    actors_.reset_figures(vm_);
    if (!vm_.error.empty()) return;
    const FieldCarry carry = out_.map().carry();
    const std::vector<std::uint8_t> vram = out_.map().vram;
    // Restore map BG colors 0-127 to the palette buffer. The actor engine maintains the OBJ rows there.
    for (std::size_t i = 0; i < ObjPaletteSnes::kFirstColor; ++i)
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): load_map sets field_, checked by change_map.
        vm_.w16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(i), field_->palette[i]);
    out_.drop_map();
    field_.reset();
    load_map(map, carry, vram);
    out_.text().reset_map(out_.before().vram);
    loader_hud();
    actors_.teleport_party(vm_, x, y);  // $8FB3E5 from $8CDF91
    then();
}

void ScriptMap::teleport(int map, std::uint16_t x, std::uint16_t y) {
    vm_.clear_slots();  // the old map's scripts must not run while the screen goes off
    vm_.w16(kGameOverRequest, 0);
    if (rooms_(map)) reset_teleport_party_palettes(vm_, actors_.rom());
    script::change_to_map(vm_, *this, {map, x, y});
}

// $9092B1-$9092B7: the loader clears the HUD's drawn flag and calls $8F8979 to rebuild the boxes. The display is
// off, and the engine omits the frames the original waits here.
void ScriptMap::loader_hud() {
    forget_hud(vm_.mem);
    if (hud_pass(vm_.mem) != HudDraw::Draw) return;
    out_.clear_hud_area();
    for (const Field::Hud& box : {boy_hud(vm_.mem), dog_hud(vm_.mem)})
        if (box.on) out_.put_hud_frame(box);
    redraw_hp(script::kBoyEntity);
    redraw_hp(script::kDogEntity);
    charge_rows();
}

}  // namespace evermore
