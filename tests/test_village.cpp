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
#include "menu/ring_lists.h"
#include "scene/field_ring.h"
#include "scene/numbers.h"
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

enum class Place { Map, Ring };

// A run of the engine from the dump of a checkpoint with the buttons of the recording.
class VillageRun {
public:
    // false with a skip when the recording is missing.
    bool start(const std::string& rom_dir, const char* checkpoint) {
        const auto base =
            test::dump_dir(rom_dir, "EVERMORE_VILLAGE_SHOP", std::filesystem::path("fight") / "village-shop") /
            "oracle";
        all_ = test::list_checkpoints(base);
        const Checkpoint* start = find(all_, checkpoint);
        idle_.load_search(base.parent_path() / "search.txt");
        bool static_frame = false;
        std::string error;
        if (!start || !idle_.search(start->frame + 2) || !test::read_trace(base / "trace.csv", trace_) ||
            !test::read_file(start->dir / "wram.bin", wram_) ||
            !load_oracle_checkpoint(start->dir.wstring(), shown_, static_frame, error)) {
            skip("fight/village-shop is missing (docs/slice/dorf.md)");
            return false;
        }
        clock_ = test::trace_clock(trace_);
        data_ = std::make_unique<game::GameData>(test::load_europe_rom(rom_dir), Sram{});
        run_ = std::make_unique<test::E2eRun>(
            *data_, trace_, no_fight_, no_first_fight_,
            std::make_unique<game::FieldStage>(*data_, *data_->room(wram_[script::kMap]), start->frame, wram_, shown_));
        run_->jungle = &idle_;
        run_->align_to(start->frame, &clock_, test::checkpoint_tick(*start));
        out_dir_ = test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "village";
        std::filesystem::create_directories(out_dir_);
        return true;
    }
    const Checkpoint* checkpoint(const char* name) const { return find(all_, name); }
    // On the map pass by pass, to a checkpoint inside a shop ring frame by frame: no pass begins there.
    bool run_to(const Checkpoint& c, Place place) {
        const int limit = c.frame + kSlack;
        if (place == Place::Map) return run_->run_to_field(c.frame, limit);
        while (!in_ring() && run_->halt().empty() && run_->scene().frame() < limit)
            run_->run_to(run_->scene().frame() + 1);
        if (in_ring()) run_->run_to(run_->menu_frame_at(c.frame));
        return in_ring();
    }
    test::E2eRun& run() { return *run_; }
    // The sounds of a shop ring among those the map has played: open, shut, turned, traded.
    std::vector<int> ring_sounds() const {
        std::vector<int> out;
        for (const SoundCommand& c : static_cast<const game::FieldStage&>(run_->scene()).sounds())
            if (c.cmd == kSoundSfx && (c.p0 == 0x01 || c.p0 == 0x02 || c.p0 == 0x03 || c.p0 == 0x43))
                out.push_back(c.p0);
        return out;
    }

    Bytes wram() const { return wram_; }  // of the first checkpoint
    const std::filesystem::path& out_dir() const { return out_dir_; }

private:
    static constexpr int kSlack = 600;
    bool in_ring() const {
        const auto* stage = run_->scene().kind() == game::SceneKind::Field
                                ? static_cast<const game::FieldStage&>(run_->scene()).script_map()
                                : nullptr;
        return stage && stage->in_ring();
    }

    std::vector<Checkpoint> all_;
    std::vector<std::uint8_t> wram_;
    std::filesystem::path out_dir_;
    test::Trace trace_;
    test::JungleCheck idle_;  // how far the original searches paths in its idle loop: the figures walk by it
    PpuState shown_;
    test::PassClock clock_;
    std::unique_ptr<game::GameData> data_;
    test::FightFrames no_fight_;
    test::FirstFightCheck no_first_fight_;
    std::unique_ptr<test::E2eRun> run_;
};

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

// Colors 1 to 255 without the sprite rows the engine never loaded: closing a ring, the original also loads what earlier
// maps left in its palette buffer ($90CC8C), and no figure uses those rows. The color of the damage numbers is written
// on its own and does not mean that its row was loaded.
int differing_colors(const PpuState& got, const PpuState& want) {
    constexpr std::size_t kObjFirst = 128, kRow = 16;
    int n = differing(got.cgram, want.cgram, 1, kObjFirst);
    for (std::size_t row = kObjFirst; row < got.cgram.size(); row += kRow) {
        bool loaded = false;
        for (std::size_t i = row; i < row + kRow; ++i) loaded |= got.cgram[i] != 0 && i != kNumberColorIndex;
        if (loaded) n += differing(got.cgram, want.cgram, row, row + kRow);
    }
    return n;
}

// Windows, colors, sprites and the whole picture; the dump of the original in wram. false: the dump is not readable.
bool compare_display(const test::E2eRun& run, const Checkpoint& c, const std::filesystem::path& out_dir,
                     std::vector<std::uint8_t>& wram) {
    constexpr std::size_t kWindowTiles = 0x1800, kWindowTilesEnd = 0x3E00;
    PpuState want;
    bool static_frame = false;
    std::string error;
    if (!load_oracle_checkpoint(c.dir.wstring(), want, static_frame, error) ||
        !test::read_file(c.dir / "wram.bin", wram)) {
        check(false, c.name + ": dump not readable " + error);
        return false;
    }
    const PpuState& got = run.picture();
    const int map = differing(got.vram, want.vram, kTilemap, kTilemapEnd);
    const int tiles = differing(got.vram, want.vram, kWindowTiles, kWindowTilesEnd);
    const int colors = differing_colors(got, want);
    const int oam = differing(got.oam, want.oam, 0, got.oam.size());
    const test::Result picture = test::compare(got, c, out_dir);
    std::printf("     %s: tilemap %d, window tiles %d, colors %d, OAM %d, picture %d (%d,%d to %d,%d) differ\n",
                c.name.c_str(), map, tiles, colors, oam, picture.bad_pixels, picture.x0, picture.y0, picture.x1,
                picture.y1);
    check(map == 0 && tiles == 0 && colors == 0, c.name + ": windows and colors as in the recording");
    check(picture.counted_pixels == 0 && oam == 0, c.name + ": picture and sprites as in the recording");
    return true;
}

constexpr std::size_t kPetals = menu::kItemCounts, kNectar = kPetals + 1;

// A shop ring: the display with its prices, and what the trade leaves in the memory.
void compare_shop(const test::E2eRun& run, const Checkpoint& c, const std::filesystem::path& out_dir, bool sell) {
    std::vector<std::uint8_t> wram;
    if (!compare_display(run, c, out_dir, wram)) return;
    const auto memory = test::scene_memory(run.scene());
    const std::uint32_t money = peek_u24(memory, script::kMoney), original = peek_u24(wram, script::kMoney);
    std::printf("     money %u (original %u), Petals %d (original %d), Nectar %d (original %d)\n", money, original,
                memory[kPetals], wram[kPetals], memory[kNectar], wram[kNectar]);
    check(money == original && memory[kPetals] == wram[kPetals] && memory[kNectar] == wram[kNectar] &&
              FieldRing::shop_result(memory, sell) == FieldRing::shop_result(wram, sell),
          c.name + ": money, Petals, Nectar and result as in the recording");
}

// Using the Petal: the display, the bag, the boy and the effect at work on him.
void compare_item(const test::E2eRun& run, const Checkpoint& c, const std::filesystem::path& out_dir) {
    struct Word {
        const char* what;
        std::size_t at;
    };
    constexpr Word kWords[] = {{"HP of the boy", 0x4EB3},      {"his state", 0x4E99},         {"his flags", 0x4E9D},
                               {"effect script", 0x3378},      {"passes to wait", 0x337A},    {"amount", 0x338E},
                               {"palette of the row", 0x127E}, {"palette of the boy", 0x1286}};
    std::vector<std::uint8_t> wram;
    if (!compare_display(run, c, out_dir, wram)) return;
    const auto memory = test::scene_memory(run.scene());
    check(memory[kPetals] == wram[kPetals], c.name + ": Petals as in the recording");
    for (const Word& w : kWords) {
        const int got = peek_u16(memory, w.at), original = peek_u16(wram, w.at);
        check(got == original, evermore::format("{}: {} {:04X} (original {:04X})", c.name, w.what, got, original));
    }
}

}  // namespace

EVERMORE_TEST_DATA(village_inn_purse_matches_oracle) {
    VillageRun village;
    if (!village.start(rom_dir, "inn")) return;
    for (const char* name : {"inn-welcome", "inn-purse-open", "inn-purse-paid", "inn-purse-closed"}) {
        const Checkpoint* c = village.checkpoint(name);
        if (!c || !village.run_to(*c, Place::Map))
            return check(false, std::string(name) + ": reached; " + village.run().halt());
        compare_purse(village.run(), *c, village.out_dir());
    }
    check(village.run().halt().empty(), "no script stops: " + village.run().halt());
}

// The item shop on map 81: talking to the shopkeeper runs the script that fills the shop list ($88, $89). The list and
// its prices are compared with the dump of the checkpoint at which the original shows the buy ring.
EVERMORE_TEST_DATA(village_shop_list_matches_oracle) {
    VillageRun village;
    if (!village.start(rom_dir, "shop")) return;
    const Checkpoint* ring = village.checkpoint("shop-buy-ring");
    std::vector<std::uint8_t> original;
    if (!ring || !test::read_file(ring->dir / "wram.bin", original)) return skip("checkpoint shop-buy-ring is missing");
    check(village.run_to(*ring, Place::Ring), "the ring opens; " + village.run().halt());
    const auto memory = test::scene_memory(village.run().scene());
    // What the two commands write: the items with their $FF, one price word for each and the kind bits. The bytes
    // behind the $FF belong to the ring the original has opened by then.
    constexpr int kItems = 4;
    const int bytes = differing(memory, original, script::kShopItems, script::kShopItems + kItems + 1) +
                      differing(memory, original, script::kShopPrices, script::kShopPrices + 2 * kItems);
    const std::uint32_t kinds = peek_u16(memory, script::kShopKinds);
    const std::uint32_t original_kinds = peek_u16(original, script::kShopKinds);
    std::printf("     shop list: %d of %d bytes differ from checkpoint %s, kinds %04X (original %04X); %s\n", bytes,
                3 * kItems + 1, ring->name.c_str(), kinds, original_kinds, village.run().halt().c_str());
    check(original[script::kShopItems + kItems] == 0xFF, "the original list has four items");
    check(peek_u16(village.wram(), script::kShopPrices) == 0, "the run starts without a list");
    check(bytes == 0 && kinds == original_kinds, "shop list, prices and kinds as in the recording");
}

// Buying in that shop: the ring open, turned, the entry marked, one Petal bought, a second one refused, the ring that
// the script opens again after the refusal, and closed with Y.
EVERMORE_TEST_DATA(village_shop_buying_matches_oracle) {
    struct Stop {
        const char* name;
        Place place;
    };
    constexpr Stop kStops[] = {{"shop-buy-ring", Place::Ring},   {"shop-buy-ring-turned", Place::Ring},
                               {"shop-buy-marked", Place::Ring}, {"shop-bought", Place::Ring},
                               {"shop-too-poor", Place::Map},    {"shop-buy-ring-again", Place::Ring},
                               {"shop-buy-closed", Place::Map}};
    VillageRun village;
    if (!village.start(rom_dir, "shop")) return;
    for (const Stop& stop : kStops) {
        const Checkpoint* c = village.checkpoint(stop.name);
        if (!c || !village.run_to(*c, stop.place))
            return check(false, std::string(stop.name) + ": reached; " + village.run().halt());
        compare_shop(village.run(), *c, village.out_dir(), false);
    }
    // docs/slice/laden.md, "Sounds": run A
    check(village.ring_sounds() == std::vector<int>{0x01, 0x03, 0x03, 0x43, 0x01, 0x02},
          "sounds: open, turned twice, bought, open again, shut");
    check(village.run().halt().empty(), "no script stops: " + village.run().halt());
}

// Selling in that shop after talking again: the sell ring open, turned to the Nectar, the Nectar sold (the list built
// anew with only the Petals), closed with Y and the shop left.
EVERMORE_TEST_DATA(village_shop_selling_matches_oracle) {
    struct Stop {
        const char* name;
        Place place;
    };
    constexpr Stop kStops[] = {{"shop-sell-ring", Place::Ring},
                               {"shop-sell-ring-turned", Place::Ring},
                               {"shop-sold", Place::Ring},
                               {"shop-sell-closed", Place::Map}};
    VillageRun village;
    if (!village.start(rom_dir, "shop-buy-closed")) return;  // search.txt has no pass at shop-question-sell
    for (const Stop& stop : kStops) {
        const Checkpoint* c = village.checkpoint(stop.name);
        if (!c || !village.run_to(*c, stop.place))
            return check(false, std::string(stop.name) + ": reached; " + village.run().halt());
        compare_shop(village.run(), *c, village.out_dir(), true);
    }
    // docs/slice/laden.md, "Sounds": run A. The first $03 is the pointer of the choice moving to "Sell items."
    check(village.ring_sounds() == std::vector<int>{0x03, 0x01, 0x03, 0x43, 0x02}, "sounds: open, turned, sold, shut");
    const Checkpoint* left = village.checkpoint("shop-left");
    check(left && village.run_to(*left, Place::Map), "the boy leaves the shop; " + village.run().halt());
    check(village.run().halt().empty(), "no script stops: " + village.run().halt());
}

// Using the Petal in the jungle south of the village: the ring on the weapons, on the items, the boy as target, the
// effect at work, and his hit points afterwards.
EVERMORE_TEST_DATA(village_healing_item_matches_oracle) {
    struct Stop {
        const char* name;
        Place place;
    };
    constexpr Stop kStops[] = {{"item-ring-weapon", Place::Ring},
                               {"item-ring", Place::Ring},
                               {"item-target", Place::Ring},
                               {"item-effect", Place::Map},
                               {"item-used", Place::Map}};
    VillageRun village;
    if (!village.start(rom_dir, "jungle-hit")) return;
    for (const Stop& stop : kStops) {
        const Checkpoint* c = village.checkpoint(stop.name);
        if (!c || !village.run_to(*c, stop.place))
            return check(false, std::string(stop.name) + ": reached; " + village.run().halt());
        compare_item(village.run(), *c, village.out_dir());
    }
    check(village.run().halt().empty(), "no script stops: " + village.run().halt());
}
