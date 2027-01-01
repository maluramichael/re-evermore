#include "scene/intro.h"

#include <algorithm>
#include <utility>

#include "scene/hud.h"
#include "scene/party.h"
#include "script/main_loop.h"

namespace evermore {

using script::u16;

namespace {
constexpr std::uint16_t kJustLoadedFlag = 0x4B0;
constexpr std::uint32_t kStartScriptPacked = 0x0061D4;  // $93:E1D4: New game script in slot $28FC
}  // namespace

std::vector<std::uint8_t> IntroScene::start_memory(bool save_present) {
    std::vector<std::uint8_t> mem(script::kWramSize, 0);
    constexpr std::uint16_t kTitleCameraX = 0x200, kTitleCameraSpeed = 0x10;
    const auto put = [&mem](std::uint16_t a, std::uint16_t v) {
        mem[a] = static_cast<std::uint8_t>(v);
        mem[a + 1u] = static_cast<std::uint8_t>(v >> 8);
    };
    if (!save_present) mem[script::kVarsA + (0x492 >> 3)] |= 1u << (0x492 & 7);
    for (const std::uint16_t a : {script::kCamX, script::kScrollX, script::kCamTargetX}) put(a, kTitleCameraX);
    put(script::kCamSpeed, kTitleCameraSpeed);
    return mem;
}

IntroScene::IntroScene(Bytes rom, RoomLookup rooms, evermore::span<const std::uint8_t> memory, const PpuState& before,
                       int load_frame, const FieldCarry* carry, const SaveSlot* slot)
    : ScriptMap(rom, std::move(rooms), memory, MapSnes(rom), load_frame - 1),
      demo_(!slot && script::demo_running(vm_)) {
    first_pass_frame_ = load_frame + 1;
    first_pass_tick_ = vm_.r32(script::kTick) + 1;
    // Bank $7F and streaming buffers (title leftovers) from carry, otherwise from memory (dump).
    FieldCarry first = carry ? *carry : carry_from_wram(vm_.mem);
    keep_previous_grid(first.bank7f);
    // New game ($808CC1): Variables and slot list, figure lists ($8FB15D), boy and dog ($8F803C).
    script::new_game(vm_);
    vm_.set_op(0xAB, [this](script::Vm&) {  // $8CECB2: soft reset, the end of the demo ($93:D452)
        restarts_ = true;
        return false;
    });
    actors_.reset_new(vm_);
    new_party(vm_, actors_);
    if (slot) {
        restore_slot(*slot, vm_.mem);
        restore_party_progress(vm_, actors_);
        // A new game keeps three title flags ($808CC1). Loading clears $22EA-$22EB to 0 in the oracle (checkpoint 22
        // dump from fight/load), which makes the script for map 81 take a different branch.
        vm_.mem[0x22EA] = vm_.mem[0x22EB] = 0;
        // After a load, flag $4B0 (bit 0, $237F) counts as set. Map scripts then put the figures at the map's load
        // point instead of the map transition position (script $95E71B, recording fight/load/ops.txt).
        vm_.mem[script::kVarsA + (kJustLoadedFlag >> 3)] |= 1u << (kJustLoadedFlag & 7);
        // The title enabled the HUD ($8F86E6, $0B29 = 1 in the oracle before and after the load menu). The loader draws
        // it.
        init_hud_boxes(vm_.mem);
        reset_hud(vm_.mem);
        slot_map_ = vm_.mem[script::kMap];
    }
    // The loader calls the HUD ($8F8979). If enabled, $8F87D4 draws the boxes and waits a frame after each
    // (recording frames 2645 and 2646). The $23FF area in rows 24-27 is then in the mirror (MapSnes::new_game),
    // with the boxes only in VRAM until the first pass turns the HUD off again ($83) and reuploads the area.
    if (hud_pass(vm_.mem) == HudDraw::Draw)
        first_pass_frame_ += static_cast<int>(boy_hud(vm_.mem).on) + static_cast<int>(dog_hud(vm_.mem).on);
    // VRAM, OBJ colors and BG3 as left by name entry.
    out_.new_game(before);
    const int first_map = slot ? slot_map_ : kFirstMap;
    load_map(first_map, std::move(first), before.vram);
    if (slot) loader_hud();
    vm_.w16(script::kMainLoads, u16(vm_.r16(script::kMainLoads) + 1));  // $8EE4D6 after the loader
    // The new game script takes the first free slot ($28FC), followed by the map script. The title script's slot
    // ($294B, asleep at $93:E753) stays occupied and is removed from the list (checkpoint 20 dump and first pass
    // in the recording).
    if (!slot) vm_.spawn(kStartScriptPacked);
    vm_.start_map(first_map);
    out_.apply_loader_output();
    compose();
}

void IntroScene::keep_previous_grid(evermore::span<const std::uint8_t> bank7f) {
    // Previous map's collision buffer at $7F:0000 with dimensions $08EE/$08F0: Grid (word per cell = byte offset
    // of the stamp record), followed by 8-byte records with the collision word at +4 (field_snes, load_bank7f).
    // Any record at intervals of 8 starting at the grid end's remainder suffices here so every offset hits a record.
    constexpr std::size_t kBank = 0x10000, kRecord = 8, kCollision = 4;
    if (bank7f.size() != kBank) return;
    GridBefore& g = grid_before_;
    g.width = vm_.r16(script::kMapCells);
    g.height = vm_.r16(script::kMapCells + 2u);
    const auto word = [&](std::size_t a) {
        return static_cast<std::uint16_t>(bank7f[a & 0xFFFF] | bank7f[(a + 1) & 0xFFFF] << 8);
    };
    const auto cells = static_cast<std::size_t>(g.width) * static_cast<std::size_t>(g.height);
    if (cells * 2 > kBank) return;
    g.cells.resize(cells);
    for (std::size_t i = 0; i < cells; ++i) g.cells[i] = word(2 * i);
    g.base = static_cast<int>((cells * 2) % kRecord);
    g.stamps.resize(kBank / kRecord);
    for (std::size_t k = 0; k < g.stamps.size(); ++k)
        g.stamps[k].collision = word(static_cast<std::size_t>(g.base) + kRecord * k + kCollision);
}

bool IntroScene::done() const {
    constexpr std::uint16_t kRetryByte = script::kVarsA + (0x499 >> 3);
    const bool retry = (vm_.mem[kRetryByte] & (1u << (0x499 & 7))) != 0;
    const int end = slot_map_ >= 0 ? slot_map_ : retry ? kRetryMap : 70;
    return map() == end && vm_.r16(script::kList) == 0 && !vm_.suspended();
}

}  // namespace evermore
