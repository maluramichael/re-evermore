// Finds on the ground (B in front of the spot) against recordings of the original, pass by pass: the shared scripts
// $93A44C (ingredients, the boy bends down) and $93A482 (gourds), which the button triggers of the maps call. Compared
// are all figures of the chain, the script variables with the inventory, the sounds and whole pictures with the
// message.
//
// Recordings (EVERMORE_FINDS, else <rom folder>/../finds), made in the folder of secret-of-evermore-re with
//   uv run python <re-evermore>/tools/oracle/death_probe.py <re-evermore>/.local/finds/<name>
//     <re-evermore>/.local/oracle <checkpoint> <end> DTH_REPLAY=0 DTH_KEYS=...
//     DTH_STATE=<entry>,<pictures> DTH_SHOT=<entry>-<end>/10
// Checkpoint, end, keys and pictures of each case are in docs/slice/fundstellen.md.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "core/bytes.h"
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

constexpr std::size_t kNext = actors::w(ActorWord::Next);
// +$84: sort key of the display list ($8FC708), belongs to the output.
constexpr std::size_t kSortKey = 0x84;
// Script variables from $2258 with the ingredients ($22FF to $2315), and the spots already searched.
constexpr std::size_t kVariables = script::kVarsA, kVariablesEnd = kVariables + 0x300;
constexpr std::size_t kRoots = 0x2302, kOil = 0x2303, kPetal = 0x2315;

struct Case {
    std::string name, checkpoint;
    int map, entry, passes;
    std::size_t item;  // inventory count
    int before, after;
    std::vector<int> pictures;
    std::vector<test::Poke> pokes;
};

std::vector<std::uint16_t> chain(Bytes wram) {
    std::vector<std::uint16_t> out;
    for (std::uint16_t e = peek_u16(wram, actors::kChain); e != 0 && out.size() < 40; e = peek_u16(wram, e + kNext))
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
        note("figure chain", run, chain(got) == chain(*want) ? 0 : 1, 0);
        for (const std::uint16_t e : chain(*want))
            for (std::size_t f = 0; f < actors::kNpcSize; f += 2)
                if (f != kSortKey)
                    note(evermore::format("figure ${:04X} +${:02X}", e, f), run, peek_u16(got, e + f),
                         peek_u16(*want, e + f));
        for (std::size_t at = kVariables; at < kVariablesEnd; ++at)
            note(evermore::format("${:04X}", at), run, got[at], (*want)[at]);
    }
    void report(const Case& c) const {
        check(passes_ == c.passes && missing_ == 0,
              evermore::format("{}: {} passes compared (expected {}), {} without a dump", c.name, passes_, c.passes,
                               missing_));
        int shown = 0;
        for (const auto& [name, d] : differences_)
            if (++shown <= 20) check(false, evermore::format("{}: {} passes differ, {}", name, d.count, d.first));
        check(differences_.empty() && values_ > 0,
              evermore::format("{}: {} values, {} fields differ", c.name, values_, differences_.size()));
    }

private:
    void note(const std::string& name, const test::ProbeRun& run, unsigned got, unsigned want) {
        ++values_;
        if (got == want) return;
        Difference& d = differences_[name];
        if (!d.count++) d.first = evermore::format("first at tick {:04X}: {:X} instead of {:X}", run.tick(), got, want);
    }
    std::map<std::string, Difference> differences_;
    int passes_ = 0, missing_ = 0, values_ = 0;
};

// Sound effects ($04) of the recording after frame entry up to frame last, in their order.
std::vector<int> recorded_sounds(const std::filesystem::path& path, int entry, int last) {
    std::vector<int> out;
    std::ifstream in(path);
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string pc, cmd, p0;
        s >> frame >> pc >> cmd >> p0;
        if (frame > entry && frame <= last && cmd == "04") out.push_back(std::stoi(p0, nullptr, 16));
    }
    return out;
}

void run_case(const std::string& rom_dir, const Case& c) {
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_FINDS", "finds") / c.name;
    const auto oracle = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    // Checkpoints from 124 on can sit in <oracle>/s11, a run that continues from 123 (e2e_run.cpp).
    auto cp = oracle / c.checkpoint;
    if (!std::filesystem::exists(cp)) cp = oracle / "s11" / c.checkpoint;
    test::Recording rec;
    PpuState base;
    bool static_frame = false;
    std::string err;
    std::vector<std::uint8_t> wram;
    if (!rec.load(dir) || !load_oracle_checkpoint(cp.wstring(), base, static_frame, err) ||
        !test::load_recorded_state(dir, c.entry, base) ||
        !test::read_file(dir / evermore::format("state_{}_wram.bin", c.entry), wram) ||
        wram.size() != script::kWramSize)
        return skip("recording missing in " + dir.string() + " (docs/slice/fundstellen.md)");
    if (rec.search.empty()) return check(false, "search.txt missing in " + dir.string());
    const game::GameData data(std::move(rom), Sram{});
    test::ProbeRun run(data, rec, c.map, c.entry, c.pokes, wram, base);
    if (!run.playable()) return check(false, "the map is playable from the recorded frame");
    Compare compare;
    std::vector<int> sounds;
    std::size_t heard = run.stage().sounds().size(), picture = 0;
    int before = -1;
    const std::uint16_t end = rec.tick_of.rbegin()->second;
    // The last pass of the recording can be incomplete.
    while (static_cast<std::uint16_t>(run.tick() + 1) < end) {
        run.step(run.keys());
        const evermore::span<const SoundCommand> all = run.stage().sounds();
        for (; heard < all.size(); ++heard)
            if (all[heard].cmd == 0x04) sounds.push_back(all[heard].p0);
        compare.add(run);
        if (picture < c.pictures.size() && run.tick() >= rec.tick_of.at(c.pictures[picture])) {
            // The count just before the find: the first picture shows the boy in front of the spot.
            if (picture == 0) before = run.wram()[c.item];
            test::compare_picture(dir, c.pictures[picture++], run.stage().ppu());
        }
        if (!run.stage().report().halt.empty()) break;
    }
    check(run.stage().report().halt.empty(), "no script VM halts: " + run.stage().report().halt);
    for (const std::string& gap : run.stage().actors()->gaps()) check(false, "not rebuilt: " + gap);
    compare.report(c);
    check(picture == c.pictures.size(), "all pictures compared");
    check(before == c.before && run.wram()[c.item] == c.after,
          evermore::format("{}: count {} before and {} after (expected {} and {})", c.name, before, run.wram()[c.item],
                           c.before, c.after));
    const auto last = rec.last.find(run.tick());
    const auto want = recorded_sounds(dir / "snd.txt", c.entry, last == rec.last.end() ? c.entry : last->second);
    check(!sounds.empty() && sounds == want,
          evermore::format("{}: {} sounds as in snd.txt ({} there)", c.name, sounds.size(), want.size()));
}

constexpr const char* kJungle = "123-dschungel-schritte-2";

}  // namespace

EVERMORE_TEST_DATA(finds_ingredient_matches_recording) {
    run_case(rom_dir, {"ingredient", kJungle, 56, 27330, 519, kRoots, 0, 1, {27380, 27420, 27460, 27500, 27540}, {}});
}

EVERMORE_TEST_DATA(finds_gourd_matches_recording) {
    run_case(rom_dir, {"gourd", kJungle, 56, 27330, 569, kPetal, 0, 1, {27420, 27460, 27500, 27580, 27700}, {}});
}

// 99 roots already: the message says so and the spot stays full.
EVERMORE_TEST_DATA(finds_full_inventory_matches_recording) {
    run_case(
        rom_dir,
        {"full", kJungle, 56, 27330, 518, kRoots, 99, 99, {27420, 27460, 27500, 27540}, {{27340, kRoots, 99, false}}});
}

// Map 92; B a second time at the empty spot is an attack.
EVERMORE_TEST_DATA(finds_on_the_raptor_map_match_recording) {
    run_case(
        rom_dir,
        {"raptor", "132-raptor-kontrolle", 92, 28954, 745, kOil, 0, 1, {29204, 29284, 29324, 29484, 29524, 29564}, {}});
}
