// The village against the recordings of docs/slice/dorf.md: the map starts from the dump of a checkpoint, the recorded
// buttons play on, and the display is compared at the checkpoints after it. Recording: .local/fight/village-shop/oracle
// (EVERMORE_VILLAGE_SHOP) with search.txt beside it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include "core/format.h"
#include "core/span.h"

#include "check.h"
#include "e2e_compare.h"
#include "e2e_run.h"
#include "e2e_trace.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "gfx/ppu_dump.h"
#include "script/memory.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::Checkpoint;
using evermore::test::skip;

namespace {

// BG3 as bytes of the VRAM: rows 0 to 27 of the tilemap, and the tiles of the purse window (8x2 at word $1880).
constexpr std::size_t kTilemap = 0x1000, kTilemapEnd = 0x1700, kPurseTiles = 0x3100, kPurseTilesEnd = 0x3200;

template <class Got, class Want>
int differing(const Got& got, const Want& want, std::size_t from, std::size_t to) {
    int n = 0;
    for (std::size_t i = from; i < to; ++i) n += got[i] != want[i] ? 1 : 0;
    return n;
}

const Checkpoint* find(const std::vector<Checkpoint>& all, const std::string& name) {
    const auto it = std::find_if(all.begin(), all.end(), [&name](const Checkpoint& c) { return c.name == name; });
    return it == all.end() ? nullptr : &*it;
}

// The purse of the inn: open with 30 talons, open with 20 after paying, closed.
void compare_purse(const test::E2eRun& run, const Checkpoint& c, const std::filesystem::path& out_dir) {
    PpuState want;
    bool static_frame = false;
    std::string error;
    std::vector<std::uint8_t> wram;
    if (!load_oracle_checkpoint(c.dir.wstring(), want, static_frame, error) ||
        !test::read_file(c.dir / "wram.bin", wram))
        return check(false, c.name + ": dump not readable " + error);
    const PpuState& got = run.picture();
    const int map = differing(got.vram, want.vram, kTilemap, kTilemapEnd);
    const int tiles = differing(got.vram, want.vram, kPurseTiles, kPurseTilesEnd);
    const int colors = differing(got.cgram, want.cgram, 1, 4);
    const auto memory = test::scene_memory(run.scene());
    const std::uint32_t money = peek_u24(memory, script::kMoney), original = peek_u24(wram, script::kMoney);
    const test::Result picture = test::compare(got, c, out_dir);
    std::printf("     %s: tilemap %d, purse tiles %d, text colors %d, picture %d differ; money %u (original %u)\n",
                c.name.c_str(), map, tiles, colors, picture.bad_pixels, money, original);
    check(map == 0 && tiles == 0 && colors == 0, c.name + ": BG3 as in the recording");
    check(picture.counted_pixels == 0, c.name + ": picture as in the recording");
    check(money == original, c.name + ": money as in the recording");
}

}  // namespace

EVERMORE_TEST_DATA(village_inn_purse_matches_oracle) {
    constexpr int kSlack = 600;
    const auto base =
        test::dump_dir(rom_dir, "EVERMORE_VILLAGE_SHOP", std::filesystem::path("fight") / "village-shop") / "oracle";
    const std::vector<Checkpoint> all = test::list_checkpoints(base);
    const Checkpoint* start = find(all, "inn");
    test::Trace trace;
    test::JungleCheck idle;  // how far the original searches paths in its idle loop: the figures walk by it
    idle.load_search(base.parent_path() / "search.txt");
    std::vector<std::uint8_t> wram;
    PpuState shown;
    bool static_frame = false;
    std::string error;
    if (!start || !idle.search(start->frame + 2) || !test::read_trace(base / "trace.csv", trace) ||
        !test::read_file(start->dir / "wram.bin", wram) ||
        !load_oracle_checkpoint(start->dir.wstring(), shown, static_frame, error))
        return skip("fight/village-shop is missing (docs/slice/dorf.md)");
    const test::PassClock clock = test::trace_clock(trace);
    const game::GameData data(test::load_europe_rom(rom_dir), Sram{});
    const test::FightFrames no_fight;
    test::FirstFightCheck no_first_fight;
    test::E2eRun run(
        data, trace, no_fight, no_first_fight,
        std::make_unique<game::FieldStage>(data, *data.room(wram[script::kMap]), start->frame, wram, shown));
    run.jungle = &idle;
    run.align_to(start->frame, &clock, test::checkpoint_tick(*start));
    const auto out_dir = test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "village";
    std::filesystem::create_directories(out_dir);
    for (const char* name : {"inn-welcome", "inn-purse-open", "inn-purse-paid", "inn-purse-closed"}) {
        const Checkpoint* c = find(all, name);
        if (!c || !run.run_to_field(c->frame, c->frame + kSlack))
            return check(false, std::string(name) + ": reached; " + run.halt());
        compare_purse(run, *c, out_dir);
    }
    check(run.halt().empty(), "no script stops: " + run.halt());
}

// The item shop on map 81: talking to the shopkeeper runs the script that fills the shop list ($88, $89). The list and
// its prices are compared with the dump of the checkpoint at which the original shows the buy ring.
EVERMORE_TEST_DATA(village_shop_list_matches_oracle) {
    constexpr int kSlack = 600;
    const auto base =
        test::dump_dir(rom_dir, "EVERMORE_VILLAGE_SHOP", std::filesystem::path("fight") / "village-shop") / "oracle";
    const std::vector<Checkpoint> all = test::list_checkpoints(base);
    const Checkpoint* start = find(all, "shop");
    const Checkpoint* ring = find(all, "shop-buy-ring");
    test::Trace trace;
    test::JungleCheck idle;
    idle.load_search(base.parent_path() / "search.txt");
    std::vector<std::uint8_t> wram, original;
    PpuState shown;
    bool static_frame = false;
    std::string error;
    if (!start || !ring || !test::read_trace(base / "trace.csv", trace) ||
        !test::read_file(start->dir / "wram.bin", wram) || !test::read_file(ring->dir / "wram.bin", original) ||
        !load_oracle_checkpoint(start->dir.wstring(), shown, static_frame, error))
        return skip("fight/village-shop is missing (docs/slice/dorf.md)");
    const test::PassClock clock = test::trace_clock(trace);
    const game::GameData data(test::load_europe_rom(rom_dir), Sram{});
    const test::FightFrames no_fight;
    test::FirstFightCheck no_first_fight;
    test::E2eRun run(
        data, trace, no_fight, no_first_fight,
        std::make_unique<game::FieldStage>(data, *data.room(wram[script::kMap]), start->frame, wram, shown));
    run.jungle = &idle;
    run.align_to(start->frame, &clock, test::checkpoint_tick(*start));
    // The ring itself is not built yet: the script stops behind the list, so the run does not reach the checkpoint.
    run.run_to_field(ring->frame, ring->frame + kSlack);
    const auto memory = test::scene_memory(run.scene());
    // What the two commands write: the items with their $FF, one price word for each and the kind bits. The bytes
    // behind the $FF belong to the ring the original has opened by then.
    constexpr int kItems = 4;
    const int bytes = differing(memory, original, script::kShopItems, script::kShopItems + kItems + 1) +
                      differing(memory, original, script::kShopPrices, script::kShopPrices + 2 * kItems);
    const std::uint32_t kinds = peek_u16(memory, script::kShopKinds);
    const std::uint32_t original_kinds = peek_u16(original, script::kShopKinds);
    std::printf("     shop list: %d of %d bytes differ from checkpoint %s, kinds %04X (original %04X); %s\n", bytes,
                3 * kItems + 1, ring->name.c_str(), kinds, original_kinds, run.halt().c_str());
    check(original[script::kShopItems + kItems] == 0xFF, "the original list has four items");
    check(peek_u16(wram, script::kShopPrices) == 0, "the run starts without a list");
    check(bytes == 0 && kinds == original_kinds, "shop list, prices and kinds as in the recording");
}
