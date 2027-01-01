#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "game/field_stage.h"
#include "gfx/ppu_dump.h"
#include "scene/hud.h"
#include "scene/map_snes.h"
#include "script/memory.h"
#include "support.h"

using namespace evermore;
using test::check;

EVERMORE_TEST(hud_charge_thresholds) {
    std::vector<std::uint8_t> ram(script::kWramSize);
    for (const auto figure : {script::kBoyEntity, script::kDogEntity}) {
        const auto update = [&](std::uint16_t charge) {
            write_u16(ram, figure + 0x2Eu, charge);
            return charge_row(ram, figure);
        };
        update(0);
        const auto full = update(0x400);
        check(full && full->kind == ChargeRow::Kind::Percent && full->value == 100, "first full pass shows 100%");
        for (int i = 1; i < 15; ++i) check(!update(0x400), "leave 100% in place");
        const auto solid = update(0x400);
        check(solid && solid->kind == ChargeRow::Kind::Solid, "solid after 15 passes");
        for (const auto charge : {0x401, 0x7FF, 0x800, 0x801, 0xBFF, 0xC00, 0xC01, 0xFFF, 0x1000})
            check(update(static_cast<std::uint16_t>(charge)).has_value(), "redraw at charge " + std::to_string(charge));
    }
}

namespace {

// tools/oracle/charge_watch.lua: controller, charges, timers, both rows and both sets of characters.
using Sample = std::array<std::uint8_t, 170>;

bool matches(MapSnes& out, std::vector<std::uint8_t>& ram, const Sample& now, const Sample& next) {
    write_u16(ram, script::kPlayer, peek_u16(now, 0));
    for (std::size_t i = 0; i < 2; ++i) {
        const auto figure = i == 0 ? script::kBoyEntity : script::kDogEntity;
        const auto charge = peek_u16(now, 2 + 2 * i);
        write_u16(ram, figure + 0x2Eu, charge);
        const auto row = charge_row(ram, figure);
        if (row) out.put_hud_charge(i == 0 ? boy_hud(ram) : dog_hud(ram), *row);
        if (peek_u16(ram, 0xB4D + 2 * i) != peek_u16(now, 6 + 2 * i)) return false;
        // The NMI after this pass makes its row visible one frame later.
        const auto& vram = out.text().vram;
        const auto* const entries = next.data() + 10 + 16 * i;
        if (!std::equal(entries, entries + 16, vram.data() + 0x1688 + 32 * i)) return false;
        const auto* const tiles = next.data() + 42 + 64 * i;
        if (charge > 0x400 && !std::equal(tiles, tiles + 64, vram.data() + 0x3E00 + 64 * i)) return false;
    }
    return true;
}

void replay_charge(Bytes rom, const std::filesystem::path& path, int frames) {
    std::ifstream input(path, std::ios::binary);
    Sample now{}, next{};
    auto read = [&](Sample& sample) { return bool(input.read(reinterpret_cast<char*>(sample.data()), sample.size())); };
    std::vector<std::uint8_t> ram(script::kWramSize);
    write_u16(ram, script::kBoy, script::kBoyEntity);
    write_u16(ram, script::kDog, script::kDogEntity);
    reset_hud(ram);
    MapSnes out(rom);
    const auto name = path.filename().string();
    if (!read(now)) return check(false, name + " missing initial frame");
    for (int f = 1; f < frames; ++f) {
        if (!read(next) || !matches(out, ram, now, next)) return check(false, name + " pass " + std::to_string(f));
        now = next;
    }
    check(input.peek() == std::char_traits<char>::eof(), name + " both rows, characters and counters");
}

}  // namespace

EVERMORE_TEST_DATA(hud_charge_matches_recordings) {
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_CHARGE", "charge");
    if (!test::require_dump(dir, "Charge recordings")) return;
    const auto rom = test::load_europe_rom(rom_dir);
    for (const std::string player : {"boy", "dog"}) {
        replay_charge(rom, dir / (player + "-2-full.bin"), 450);
        replay_charge(rom, dir / (player + "-2-early.bin"), 310);
        replay_charge(rom, dir / (player + "-3-full.bin"), 600);
        replay_charge(rom, dir / (player + "-3-early.bin"), 460);
    }
}

EVERMORE_TEST_DATA(hud_charge_field) {
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "121-dschungel-kontrolle";
    if (!test::require_dump(cp, "Checkpoint 121")) return;
    std::vector<std::uint8_t> ram;
    PpuState base;
    bool fixed = false;
    std::string err;
    if (!load_oracle_checkpoint(cp.wstring(), base, fixed, err) || !test::read_file(cp / "wram.bin", ram) ||
        ram.size() != script::kWramSize)
        return check(false, "checkpoint 121 " + err);
    const game::GameData data(test::load_europe_rom(rom_dir), Sram{});
    ram[0xAE0] = ram[0xB08] = 3;
    write_u16(ram, 0xA52, 0xC00);
    write_u16(ram, 0xA9C, 0xC00);
    write_u16(ram, 0xB0B, 6);
    write_u16(ram, 0xB0F, 6);
    game::FieldStage stage(data, *data.room(56), 27236, ram, base);
    if (!stage.script_map()) return check(false, "control in the jungle");
    constexpr std::uint16_t kAttack = 0x8000, kRing = 0x4000;
    for (int f = 1; f <= 400; ++f) stage.step(f > 25 ? kAttack : 0);
    const auto memory = stage.wram();
    const auto& vram = stage.ppu().vram;
    check(peek_u16(memory, 0x4EB7) == 0xAC8 && peek_u16(memory, 0x4F65) == 0xC00 && peek_u16(vram, 0x1688) == 0x6FE3 &&
              peek_u16(vram, 0x16A8) == 0x6FE7,
          "held attack and partner at frame 400");
    const auto before = vram;
    game::FieldStage restored(data, *data.room(56), stage.frame(), memory, stage.ppu());
    if (!restored.script_map()) return check(false, "restore a playable field");
    restored.step(kAttack);
    const auto same_bars = [&](const game::FieldStage& field) {
        const auto& shown = field.ppu().vram;
        return std::equal(before.begin() + 0x3E00, before.begin() + 0x3E80, shown.begin() + 0x3E00) &&
               std::equal(before.begin() + 0x1688, before.begin() + 0x16B8, shown.begin() + 0x1688);
    };
    check(same_bars(restored), "restore both charge bars from a field checkpoint");
    auto next = stage.teleported(38, 184, 456, {memory.begin(), memory.end()});
    if (!next || !next->script_map()) return check(false, "map change");
    for (int i = 0; i < 80; ++i) next->step(kAttack);
    const auto& changed = next->ppu().vram;
    check(next->script_map()->map() == 38 && peek_u16(changed, 0x1688) == 0x2BFF &&
              peek_u16(changed, 0x16A8) == 0x6FE7 && peek_u16(next->wram(), 0x4F65) > 0x400 &&
              !std::equal(before.begin() + 0x3E40, before.begin() + 0x3E80, changed.begin() + 0x3E40),
          "map change clears the old bar and the partner charges again");
    stage.step(kAttack | kRing);
    for (int i = 0; i < 68; ++i) stage.step(kAttack);
    check(stage.script_map()->in_ring() && same_bars(stage), "ring holds the charge bars");
    stage.step(kAttack | kRing);
    for (int i = 0; i < 60; ++i) stage.step(kAttack);
    const auto& after = stage.ppu().vram;
    check(!stage.script_map()->in_ring() && peek_u16(after, 0x1688) == 0x6FE3 &&
              !std::equal(before.begin() + 0x3E00, before.begin() + 0x3E40, after.begin() + 0x3E00),
          "charging resumes after closing the ring");
}

EVERMORE_TEST(hud_charge_last_tier) {
    const auto start = hud_charge_tiles(0xC01);
    check(peek_u16(start, 0) == 0x8000 && peek_u16(start, 16) == 0xFF00, "only the leading tile clips the outer rim");
    const auto full = hud_charge_tiles(0x1000);
    check(peek_u16(full, 0) == 0xFF00 && peek_u16(full, 60) == 0xFFFF && peek_u16(full, 62) == 0xFF00,
          "last tier reaches the edge and changes the interior color");
}
