// The spawners of map 91, east of the village, against a recording of the original pass by pass. The run starts in the
// jungle south of the village, so the enter script of map 91 fills the list with $C2 itself. Then the boy defeats a
// flower and the figure of spawner 6, the figure of spawner 1 goes out of sight and is made again. Compared are the
// figure chain, every word of its figures, the lists of waiting and free figures and the whole spawner list.
//
// Recording (EVERMORE_EAST, else <rom folder>/../fight/east/run): docs/slice/treibsand.md, "Recording again".
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "core/format.h"
#include "game/game_data.h"
#include "gfx/ppu_dump.h"
#include "probe_run.h"
#include "scene/actors.h"
#include "script/memory.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr int kEast = 91, kEntry = 59210;
// The map is left in frame 61574; its last pass ends in the exit script.
constexpr int kLast = 61570;
constexpr std::uint16_t kNext = 0x5E, kHp = 0x2A;
constexpr std::uint16_t kSortKey = 0x84;  // sort key of the display list, belongs to the output (docs/plan.md, S10)
constexpr std::uint16_t kListLast = 0x6186;
constexpr std::uint16_t kToMake = 0x0C;
constexpr std::uint16_t kFilledEnd = actors::kSpawnerFirst + 14 * actors::kSpawnerSize;  // map 91 has 14

std::vector<std::uint16_t> chain(Bytes wram, std::uint16_t head) {
    std::vector<std::uint16_t> out;
    for (std::uint16_t e = peek_u16(wram, head); e != 0 && out.size() < 40; e = peek_u16(wram, e + kNext))
        out.push_back(e);
    return out;
}

struct Difference {
    int count = 0;
    std::string first;
};

class Compare {
public:
    void add(const test::ProbeRun& run) {
        const auto* want = run.want();
        if (!want) {
            ++missing_;
            return;
        }
        ++passes_;
        const Bytes got = run.wram();
        for (const std::uint16_t head : {actors::kChain, actors::kWaiting, actors::kFree})
            note(evermore::format("list ${:04X}", head), run, chain(got, head) == chain(*want, head) ? 0 : 1, 0);
        for (const std::uint16_t head : {actors::kChain, actors::kWaiting})
            for (const std::uint16_t e : chain(*want, head))
                for (std::uint16_t f = 0; f < actors::kNpcSize; f += 2)
                    if (f != kSortKey) word(evermore::format("figure ${:04X} +${:02X}", e, f), run, *want, e + f);
        for (std::uint32_t at = actors::kSpawnerFirst; at < kListLast; at += 2)
            word(evermore::format("spawner list ${:04X}", at), run, *want, at);
        for (const std::uint16_t at : {actors::kSpawnerCursor, actors::kSpawnerNext})
            word(evermore::format("${:04X}", at), run, *want, at);
        events(*want);
    }
    void report() const {
        int shown = 0;
        for (const auto& [name, d] : differences_)
            if (++shown <= 20) check(false, evermore::format("{}: {} passes differ, {}", name, d.count, d.first));
        check(differences_.empty() && missing_ == 0 && values_ > 0,
              evermore::format("{} passes, {} values, {} fields differ, {} passes without a dump", passes_, values_,
                               differences_.size(), missing_));
        check(made_ == 14 && returned_ == 10 && defeated_ == 2,
              evermore::format("in the recording: {} figures made, {} back in their spawner, {} defeated", made_,
                               returned_, defeated_));
    }

private:
    // What the recording shows, so that the case cannot pass on a stretch where nothing happens.
    void events(const std::vector<std::uint8_t>& want) {
        std::map<std::uint16_t, std::uint16_t> to_make, hp;
        for (std::uint16_t at = actors::kSpawnerFirst; at < kFilledEnd; at += actors::kSpawnerSize) {
            to_make[at] = peek_u16(want, at + kToMake);
            if (to_make_.count(at) == 0) continue;
            made_ += to_make[at] < to_make_[at];
            returned_ += to_make[at] > to_make_[at];
        }
        for (const std::uint16_t e : chain(want, actors::kChain)) {
            hp[e] = peek_u16(want, e + kHp);
            defeated_ += hp_.count(e) != 0 && hp_[e] != 0 && hp[e] == 0;
        }
        to_make_ = std::move(to_make);
        hp_ = std::move(hp);
    }
    void word(const std::string& name, const test::ProbeRun& run, const std::vector<std::uint8_t>& want,
              std::uint32_t at) {
        note(name, run, peek_u16(run.wram(), at), peek_u16(want, at));
    }
    void note(const std::string& name, const test::ProbeRun& run, unsigned got, unsigned want) {
        ++values_;
        if (got == want) return;
        Difference& d = differences_[name];
        if (!d.count++) d.first = evermore::format("first at tick {:04X}: {:X} instead of {:X}", run.tick(), got, want);
    }
    std::map<std::string, Difference> differences_;
    std::map<std::uint16_t, std::uint16_t> to_make_, hp_;
    int passes_ = 0, missing_ = 0, values_ = 0, made_ = 0, returned_ = 0, defeated_ = 0;
};

}  // namespace

EVERMORE_TEST_DATA(attacks_east_spawners_match_recording) {
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_EAST", std::filesystem::path("fight") / "east" / "run");
    const auto cp = dir.parent_path() / "oracle" / "185-item-used";
    test::Recording rec;
    PpuState base;
    std::vector<std::uint8_t> wram;
    bool static_frame = false;
    std::string err;
    if (!rec.load(dir, {{actors::kSpawnerFirst, kListLast}}) ||
        !load_oracle_checkpoint(cp.wstring(), base, static_frame, err) || !test::read_file(cp / "wram.bin", wram) ||
        wram.size() != script::kWramSize)
        return skip("recording missing in " + dir.string() + " (docs/slice/treibsand.md)");
    const game::GameData data(std::move(rom), Sram{});
    test::ProbeRun run(data, rec, peek_u16(wram, script::kMap), kEntry, {}, wram, base);
    if (!run.playable()) return check(false, "playable from checkpoint 185");
    Compare compare;
    while (run.tick() != rec.tick_of.at(kLast) && run.stage().report().halt.empty()) {
        run.step(run.keys());
        if (peek_u16(run.wram(), script::kMap) == kEast) compare.add(run);
    }
    check(run.stage().report().halt.empty(), "no script stops: " + run.stage().report().halt);
    for (const std::string& gap : run.stage().actors()->gaps()) check(false, "not built: " + gap);
    compare.report();
}
