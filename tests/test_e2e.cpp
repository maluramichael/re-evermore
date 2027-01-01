// Acceptance over the whole flow: engine/game (Game with Flow, no window, no sound) runs from power-on with exactly
// the inputs of the slice oracle (docs/slice.md). Unlike the scene tests, no scene starts from a Mesen dump: each
// one gets what the one before hands over to it, as in the real game.
//
// Inputs: column held of trace.csv in the oracle folder, so exactly what slice_oracle.lua (list STEPS) held in each
// frame (bits as BTN there: a, b, x, y, l, r, select, start, up, down, left, right), fed in one frame earlier
// (rule in tests/support.h, kTraceInputLead). The buttons go through the key mapping (KeyMap) as in the window.
// Between the checkpoints the test compares INIDISP of every frame with trace.csv (report).
//
// Ring menu: as long as it is open, $0B19 stands still; the buttons then run on per video frame from the last pass.
//
// Timing: the flow does not rebuild lag (docs/plan.md). Where the original has lost ticks before a checkpoint
// (title from the flash on, title/oracle/nmi.txt), the test compares the picture of checkpoint F with its own frame
// F - lost frames; after START the button press counts, not the tick.
//
// Per checkpoint the flow reaches: the rendered picture pixel for pixel against screen.png, plus registers, VRAM,
// CGRAM and OAM against the dumps. Required are all up to kE2eReachedUpTo and map 70 up to kE2eFieldUpTo, as soon
// as it gets the handover of the regularly finished intro. Differences in picture and memory count, except in named
// areas (tests/e2e_compare.cpp: kE2eAllowed, kE2eAllowedPixels). Required checkpoints that are not equal yet are
// listed with the reason in kE2eOpen; an open one that passes the comparison is red until taken out of kE2eOpen. On a
// difference the own picture is in <rom-folder>/../e2e/<checkpoint>.png (other folder: EVERMORE_E2E_OUT), with
// EVERMORE_E2E_DUMP=1 picture, VRAM, CGRAM and OAM of every reached checkpoint (.vram, .cgram, .oam) and the game
// state of the scene (.wram, scene_memory).
//
// Jungle (from 106): required with the recordings of the passes, of the first fight and of the jungle
// (field/trace-s11, fight/s7, fight/jungle-s11 with search.txt). The checkpoints must be fully equal, and the
// figures in each of the kE2eJunglePasses passes. The checkpoints from 124 on are in oracle/s11 (docs/slice.md).
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include "core/format.h"
#include "core/span.h"

#include "check.h"
#include "core/bytes.h"
#include "e2e_compare.h"
#include "e2e_run.h"
#include "e2e_trace.h"
#include "game/game_data.h"
#include "game/scene_carry.h"
#include "gfx/ppu_dump.h"
#include "script/memory.h"
#include "support.h"
#include "world/movement.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::Checkpoint;
using evermore::test::compare;
using evermore::test::dump_memory;
using evermore::test::E2eData;
using evermore::test::E2eRun;
using evermore::test::kWramFigurePhase;
using evermore::test::load_e2e_data;
using evermore::test::Result;
using evermore::test::run_to_checkpoint;
using evermore::test::scene_memory;
using evermore::test::skip;
using evermore::test::title_phase_seam;
using evermore::test::Trace;
using evermore::test::write_bytes;

namespace {

// The flow reaches checkpoints up to and including this number today: logo, title, name entry and the whole
// intro up to "Now what?" (72, the script of map 70 ends). Grows with every step; beyond it there are only reports.
constexpr int kE2eReachedUpTo = 72;

// First playable map after the intro up to and including this number (74: the boy at the container, 75-78: its
// script until the fight begins, 79-92: ring menu with pages and target choice): required once map 70 gets the
// handover of the regularly finished intro (FieldStage::handed_over); if the fallback of the flow is there
// (Flow::after_intro), report only.
constexpr int kE2eFieldUpTo = 92;
// Without the recording of the passes (field/trace-map70) buttons go by frame number: required only up to the script.
constexpr int kE2eFieldUpToWithoutClock = 74;

// The button trigger of the container (B at (518, 217), script $0AA4 from the button list, movement.md) is detected
// in the same frame in which the original starts its script (recording ops.txt: frame 19276 with $9CC913, the script
// runs from the next pass on).
constexpr int kE2eContainerFrame = 19275;
constexpr std::uint16_t kE2eContainerScript = 0x0AA4;

// At these checkpoints the picture must be equal, also while they are in kE2eOpen for VRAM, CGRAM or OAM:
// the handover to the map scene with the text display (72: "Now what?" still shown, 73: closed after the first NMI
// of the map scene), the map until the fight begins (74-78) and the ring menu (79-92).
constexpr int kE2ePixelsFrom = 72, kE2ePixelsTo = 92;

// The first fight, the victory scene and the escape pod up to the flight: picture required, at 93 and 94 also the HP
// and the charge row byte for byte. The rest of memory is only reported. What differs at 93 to 97 cannot be seen
// (#3400): every sprite entry shows the same characters as in the original, they lie from $E100 and $F180 on in
// other slots (hence at most one OAM byte with another tile number); the characters of the title card from $B0A2 are
// unchanged those of 92; plus four columns in row 3 of the BG tilemaps. Required only with the recording of the
// fight (fight/s7, tests/test_fight.cpp): it holds the path search of the idle loop.
// 102 to 104 are the flight of the escape pod, 105 the black picture after it (required only with the clock up to
// the jungle, field/trace-slice); at 102 to 104 registers, VRAM, CGRAM and OAM must be equal too.
constexpr std::array<int, 9> kE2eFightPixels = {93, 94, 95, 96, 97, 98, 99, 100, 101};
constexpr int kE2eFlightFrom = 102, kE2eFlightTo = 104, kE2eBlackAfterFlight = 105;
constexpr int kE2eHudRowsUpTo = 94;  // from 95 on the HUD is off

// The jungle after the crash: picture, registers, VRAM, CGRAM and OAM. 124 and 125 the sniffing dog (L, R), 126 to
// 128 the way to the exit, from 129 the map of the raptors until before their ambush.
constexpr int kE2eJungleFrom = 106, kE2eJungleTo = 133;
constexpr int kE2eMapRecordsAt = 123;
// Per pass (e2e_jungle.h): so many passes are compared, and none differs.
constexpr int kE2eJunglePasses = 3855;
constexpr int kE2eJungleRefPasses = 3855;    // of these, those with an own picture
constexpr int kE2eJungleTimerPasses = 3854;  // all after the one pass before the seam that sets $0E9A
constexpr int kE2eJungleShotPasses = 58;     // how long the stick flies (frames 26502 to 26559)
constexpr int kE2eExitPasses = 325;          // in the exit test from checkpoint 128 on

// Required checkpoints that are not equal in the flow yet, per range (numbers, inclusive) with what differs
// and the cause, as far as known.
struct OpenCheckpoints {
    int first, last;
    std::string_view why;
};
// NOLINTNEXTLINE(readability-identifier-naming): a constant, just not constexpr
const std::array<OpenCheckpoints, 0> kE2eOpen = {};  // constexpr: cl 14.16 cannot do the empty list

const OpenCheckpoints* open_entry(int number) {
    const auto it = std::find_if(kE2eOpen.begin(), kE2eOpen.end(),
                                 [number](const OpenCheckpoints& o) { return number >= o.first && number <= o.last; });
    return it == kE2eOpen.end() ? nullptr : &*it;
}

// Name of the dog ($2234) as at checkpoint 20 of the original.
void check_dog_name(const E2eRun& run, evermore::span<const std::uint8_t> want) {
    constexpr std::size_t kDogName = 0x2234, kBytes = 8;  // "The Dog" with 0
    const SceneCarry* carry = run.name_carry();
    check(carry && carry->memory.size() > kDogName + kBytes &&
              std::equal(want.begin() + kDogName, want.begin() + kDogName + kBytes, carry->memory.begin() + kDogName),
          "name of the dog from $2234 as in the original");
}

// Frame counter of the figure loop $0F38 when leaving name entry: the title of the original loses ticks, the
// flow does not (docs/plan.md); every tick of the title moves the frame counter one step on ($8FAF7B, cycle over
// $8F:B041). In the flow it is therefore exactly as many steps ahead as it computed more ticks ($0B19), and
// differs nowhere else: with the original's frame counter the whole intro runs from this handover tick for tick
// like the recording. The offset changes the step sizes ((operand + $0F38) >> 2) and so when figures arrive; in
// the original it depends on the player input (when START comes), so the test seam evens it out (title_phase_seam).
// The handover before the seam is checked.
void check_title_phase(const E2eRun& run, evermore::span<const std::uint8_t> want, Bytes rom) {
    const SceneCarry* carry = run.name_carry();
    if (!carry || carry->memory.size() < script::kWramSize) return check(false, "handover of the name entry");
    const auto ticks = [](evermore::span<const std::uint8_t> m) { return peek_u32(m, script::kTick); };
    const std::uint32_t extra = ticks(carry->memory) - ticks(want);
    const MovementTables tables = read_movement_tables(rom);
    std::uint8_t phase = want[kWramFigurePhase];
    for (std::uint32_t i = 0; i < extra % 4; ++i) phase = next_phase(tables, phase);
    check(carry->memory[kWramFigurePhase] == phase,
          evermore::format(
              "frame counter $0F38 of the handover {} = original {} moved on by {} more computed title ticks",
              carry->memory[kWramFigurePhase], want[kWramFigurePhase], extra));
}

// What a checkpoint means: required (red on any difference except in kE2eOpen) or only a report.
bool required(const Checkpoint& c, const E2eRun& run) {
    const int field_up_to = run.has_field_clock() ? kE2eFieldUpTo : kE2eFieldUpToWithoutClock;
    return c.number <= kE2eReachedUpTo || (c.number <= field_up_to && run.intro_handed_over());
}

bool fight_picture_required(const Checkpoint& c, const E2eRun& run) {
    const bool listed =
        std::find(kE2eFightPixels.begin(), kE2eFightPixels.end(), c.number) != kE2eFightPixels.end() ||
        (c.number >= kE2eFlightFrom && c.number <= kE2eBlackAfterFlight && run.field_clock_covers(c.frame));
    return listed && run.has_fight() && run.has_field_clock() && run.intro_handed_over();
}

bool jungle_required(const Checkpoint& c, const E2eRun& run) {
    return c.number >= kE2eJungleFrom && c.number <= kE2eJungleTo && run.has_fight() && run.has_jungle() &&
           run.intro_handed_over() && run.field_clock_covers(c.frame);
}

void judge(const Checkpoint& c, const E2eRun& run, int target, const Result& r, const std::string& scene_name) {
    const bool same = r.bad_pixels == 0;
    const std::string label =
        evermore::format("{:02}-{} (frame {}{})", c.number, c.name, c.frame,
                         target == c.frame ? std::string() : evermore::format(", own frame in the tick {}", target));
    const std::string pixels =
        same ? std::string("equal")
             : evermore::format("{} pixels differ in x {}-{}, y {}-{}{}", r.bad_pixels, r.x0, r.x1, r.y0, r.y1,
                                r.counted_pixels == r.bad_pixels ? std::string()
                                                                 : evermore::format(" (counted {})", r.counted_pixels));
    const std::string text =
        label + " in " + scene_name + ": " + pixels + (r.memory.text.empty() ? "" : ";" + r.memory.text);
    const bool passes = r.counted_pixels == 0 && !r.memory.counted;
    const bool jungle = jungle_required(c, run);
    if (jungle && !open_entry(c.number)) return check(passes, text + (passes ? ", required" : ""));
    if (!jungle && !required(c, run)) {
        if (!passes) std::printf("     nicht Pflicht: %s\n", text.c_str());
        if (fight_picture_required(c, run)) check(r.counted_pixels == 0, label + ": picture pixel-equal, required");
        if (fight_picture_required(c, run) && c.number >= kE2eFlightFrom && c.number <= kE2eFlightTo)
            check(!r.memory.counted, label + ": registers, VRAM, CGRAM and OAM equal, required");
        if (fight_picture_required(c, run) && c.number <= kE2eHudRowsUpTo)
            check(r.hud_bytes == 0,
                  evermore::format("{}: HP and charge row byte-equal ({} differ)", label, r.hud_bytes));
        return;
    }
    if (c.number >= kE2ePixelsFrom && c.number <= kE2ePixelsTo)
        check(r.counted_pixels == 0, label + ": picture pixel-equal, required");
    if (const OpenCheckpoints* o = open_entry(c.number)) {
        check(!passes,
              text + (passes ? " (equal now: take out of kE2eOpen)" : evermore::format(" (open: {})", o->why)));
        return;
    }
    check(passes, text);
}

struct Tally {
    int exact = 0, reached = 0;
};

// The steering without control block reads map records in bank $7F (trail.cpp, follow_trail): what the loader of
// the original puts there is there.
void check_map_records(const Checkpoint& c, const Scene& s) {
    constexpr std::size_t kFrom = 0x13C11, kTo = 0x13C1F;  // $7F:3C11 to $7F:3C1E
    std::vector<std::uint8_t> want;
    const evermore::span<const std::uint8_t> got = scene_memory(s);
    check(evermore::test::read_file(c.dir / "wram.bin", want) && want.size() >= kTo && got.size() >= kTo &&
              std::equal(want.begin() + kFrom, want.begin() + kTo, got.begin() + kFrom),
          c.name + ": map records from $7F:3C11 as in the original");
}

void visit(E2eRun& run, const E2eData& d, const Checkpoint& c, const std::filesystem::path& out_dir, Tally& tally) {
    int target = 0;
    const bool reached = run_to_checkpoint(run, d, c, target);
    const Scene& s = run.scene();
    if (!reached || s.frame() != target) {
        std::printf("     %02d-%s: nicht erreicht, Ablauf steht in %s bei Bild %d\n", c.number, c.name.c_str(),
                    s.name(), s.frame());
        check(!required(c, run) && !fight_picture_required(c, run) && !jungle_required(c, run), c.name + ": reached");
        return;
    }
    ++tally.reached;
    if (c.number == evermore::test::kSongLoadCheckpoint && !d.intro_clock.knows_song_loads())
        return skip(c.name + ": liegt in einem Liedwechsel, ops.txt neben passes.txt fehlt");
    const Result r = compare(run.picture(), c, out_dir);
    if (dump_memory())
        write_bytes(out_dir / (c.dir.filename().string() + ".wram"), evermore::as_bytes(scene_memory(s)));
    tally.exact += r.bad_pixels == 0;
    judge(c, run, target, r, s.name());
    if (c.number == kE2eMapRecordsAt && jungle_required(c, run)) check_map_records(c, s);
}

// Map 70 tick for tick (only with the recording of the passes).
void check_field_clock(const E2eRun& run) {
    check(run.field_ticks() > 0 && run.field_bad() == 0,
          evermore::format("map 70 tick for tick: figure and camera in {} of {} passes as in trace.csv{}",
                           run.field_ticks() - run.field_bad(), run.field_ticks(),
                           run.field_bad() ? "; first " + run.field_first() : ""));
    check(run.trigger_frame() == kE2eContainerFrame && run.trigger_script() == kE2eContainerScript,
          evermore::format(
              "button trigger of the container detected in frame {} with script ${:04X} (oracle: {}, ${:04X})",
              run.trigger_frame(), run.trigger_script(), kE2eContainerFrame, kE2eContainerScript));
}

// Jungle tick for tick.
void check_jungle_clock(const E2eRun& run, const evermore::test::JungleCheck& jungle, bool complete) {
    if (!jungle.loaded()) return;
    const int same = jungle.passes() - jungle.bad();
    const std::string text = evermore::format("jungle tick for tick: {} of {} passes as in passes.txt{}", same,
                                              jungle.passes(), jungle.bad() ? "; first " + jungle.first() : "");
    if (!complete) skip("Dschungel je Durchlauf nicht Pflicht: Prüfpunkte oder field/trace-s11 bis 133 fehlen");
    if (!complete || !run.has_fight() || !run.has_jungle() || !run.intro_handed_over()) {
        std::printf("     nicht Pflicht: %s\n", text.c_str());
        return;
    }
    check(jungle.passes() == kE2eJunglePasses && jungle.bad() == 0, text);
    check(jungle.ref_passes() == kE2eJungleRefPasses && jungle.ref_bad() == 0,
          evermore::format("holder of the boy (+$3E) in {} of {} passes as in frames.bin{}",
                           jungle.ref_passes() - jungle.ref_bad(), jungle.ref_passes(),
                           jungle.ref_bad() ? "; first " + jungle.ref_first() : ""));
    check(jungle.shot_passes() == kE2eJungleShotPasses && jungle.shot_bad() == 0,
          evermore::format("thrown stick ($90DEBF): effect list in {} of {} passes as in frames.bin{}",
                           jungle.shot_passes() - jungle.shot_bad(), jungle.shot_passes(),
                           jungle.shot_bad() ? "; first " + jungle.shot_first() : ""));
    check(jungle.block_passes() == kE2eJungleRefPasses && jungle.block_bad() == 0,
          evermore::format("whole figure blocks of the chain in {} passes as in frames.bin, {} fields differ{}",
                           jungle.block_passes(), jungle.block_bad(), jungle.block_report()));
    check(
        jungle.timer_passes() == kE2eJungleTimerPasses && jungle.timer_bad() == 0,
        evermore::format("timer $0E9A compared in {} passes from the test seam on, {} differ{}", jungle.timer_passes(),
                         jungle.timer_bad(), jungle.timer_bad() ? "; first " + jungle.timer_first() : ""));
}

}  // namespace

// The exit of the jungle and the map of the raptors (129 to 133) on their own: entry from the dump of checkpoint
// 128 (the boy below the exit), then tick for tick with buttons, random numbers and path search of the recording. So
// it checks the way on map 92 without the run before it too.
EVERMORE_TEST_DATA(e2e_jungle_exit_matches_oracle) {
    static constexpr int kEntry = 128;
    E2eData d;
    if (!load_e2e_data(rom_dir, d)) return;
    const auto entry = std::find_if(d.cps.begin(), d.cps.end(), [](const Checkpoint& c) { return c.number == kEntry; });
    std::vector<std::uint8_t> wram;
    PpuState base;
    bool static_frame = false;
    std::string error;
    if (entry == d.cps.end() || !evermore::test::read_file(entry->dir / "wram.bin", wram) ||
        !load_oracle_checkpoint(entry->dir.wstring(), base, static_frame, error) || d.field_clock.empty())
        return skip("Prüfpunkt 128 oder field/trace-s11 fehlt (docs/slice.md)");
    const GameData data(std::move(d.rom), Sram{});
    const int map = wram[script::kMap];
    auto stage = std::make_unique<FieldStage>(data, *data.room(map), entry->frame, wram, base);
    if (!stage->actors()) return check(false, "checkpoint 128 is a playable map");
    E2eRun run(data, d.trace, d.fight, d.first_fight, std::move(stage));
    run.jungle = &d.jungle;
    if (!run.has_jungle()) return skip("fight/jungle-s11 fehlt (docs/slice.md)");
    run.align_to(entry->frame, &d.field_clock, evermore::test::checkpoint_tick(*entry));
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "exit";
    std::filesystem::create_directories(out_dir);
    int compared = 0;
    for (auto c = entry + 1; c != d.cps.end() && c->number <= kE2eJungleTo; ++c, ++compared) {
        int target = 0;
        if (!run_to_checkpoint(run, d, *c, target)) return check(false, c->name + ": reached");
        const Result r = compare(run.picture(), *c, out_dir);
        check(r.counted_pixels == 0 && !r.memory.counted,
              evermore::format("{:02}-{} from checkpoint 128: {} pixels differ;{}", c->number, c->name,
                               r.counted_pixels, r.memory.text));
    }
    check(compared == kE2eJungleTo - kEntry, evermore::format("{} checkpoints after 128 compared", compared));
    check(run.halt().empty(), "no script VM halts: " + run.halt());
    check(d.jungle.passes() == kE2eExitPasses && d.jungle.bad() == 0,
          evermore::format("{} passes (required {}), of these {} differ; first {}", d.jungle.passes(), kE2eExitPasses,
                           d.jungle.bad(), d.jungle.first()));
}

namespace {

// The dog's name buffer ($7E:2234) as in the original, up to the end of the name.
void check_name(const E2eRun& run, const Checkpoint& c) {
    constexpr std::size_t kDogName = 0x2234;
    std::vector<std::uint8_t> want;
    const auto got = evermore::test::scene_memory(run.scene());
    if (!evermore::test::read_file(c.dir / "wram.bin", want) || want.size() < got.size() || got.empty()) return;
    const auto name = evermore::span(want).subspan(kDogName);
    const auto length = static_cast<std::size_t>(std::find(name.begin(), name.end(), 0) - name.begin());
    check(length > 0 &&
              std::equal(name.begin(), name.begin() + static_cast<std::ptrdiff_t>(length) + 1, got.begin() + kDogName),
          evermore::format("{}: the dog is named as in the original ({} characters)", c.name, length));
}

// On in the village (map 81): the question about saving, the save menu and the written slot, inputs and
// passes from fight/village.
void village_and_save(E2eRun& run, E2eData& d, const GameData& data, const std::string& rom_dir,
                      const std::filesystem::path& out_dir) {
    constexpr int kSlack = 600, kLastAsked = 152, kSavedAt = 142, kBack = 143, kNamed = 147;
    const auto village =
        evermore::test::dump_dir(rom_dir, "EVERMORE_VILLAGE", std::filesystem::path("fight") / "village");
    const std::vector<Checkpoint> asked = evermore::test::list_checkpoints(village / "oracle");
    d.field_clock = evermore::test::PassClock::from_passes(
        evermore::test::dump_dir(rom_dir, "EVERMORE_VILLAGE_TRACE", std::filesystem::path("field") / "trace-village") /
        "passes.txt");
    if (asked.empty() || d.field_clock.empty() || !read_trace(village / "oracle" / "trace.csv", d.trace))
        return skip("fight/village oder field/trace-village fehlt (docs/slice.md)");
    // The villagers walk on searched paths: without the rounds of the idle loop they do not match from 144 on.
    d.jungle.load_search(village / "search.txt");
    for (const Checkpoint& c : asked) {
        if (c.number > kLastAsked) break;
        const bool reached = run.run_to_field(c.frame, c.frame + kSlack);
        std::printf("     %s: Bild %d, Original %d\n", c.name.c_str(), run.scene().frame(), c.frame);
        if (!reached) {
            check(false, c.name + ": reached; " + run.halt());
            break;
        }
        const Result r = compare(run.picture(), c, out_dir);
        // Back on the map only the controls. Open: the dog stands differently (there is no random recording for
        // map 81), and the original then has colours in four sprite rows that nobody uses here.
        if (c.number == kBack) {
            const auto m = evermore::test::scene_memory(run.scene());
            check(!m.empty() && m[0x2F28] == 0 && m[0x2F29] == 0, "after saving the player has control again");
            continue;
        }
        check(r.counted_pixels == 0,
              evermore::format("{:02}-{}: {} pixels differ;{}", c.number, c.name, r.counted_pixels, r.memory.text));
        if (c.number == kNamed) check_name(run, c);  // from here on the dog's name is in no picture any more
        if (c.number != kSavedAt) continue;
        // Sound option, last slot and slot 1 with checksum as in the SRAM of the original.
        std::vector<std::uint8_t> want;
        const std::size_t end = kSlotOffset[1];
        if (!evermore::test::read_file(c.dir / "sram.bin", want) || want.size() < end) continue;
        Sram start;
        start.set_sound_option(1);  // the start sets stereo if no slot is valid ($808B87)
        check(data.sram().bytes == start.bytes, "the state at the start stays as it was");
        const auto& got = data.card().bytes;
        std::size_t bad = 0, first = 0;
        for (std::size_t i = 1; i < end; ++i)
            if (got[i] != want[i] && bad++ == 0) first = i;
        check(bad == 0,
              evermore::format("save as the SRAM of the original: {} bytes differ, first at ${:03X}", bad, first));
    }
    check(run.halt().empty(), "no script VM halts: " + run.halt());
}

}  // namespace

// The ambush of the raptors up to the defeat: entry from the dump of checkpoint 133, buttons, random numbers, path
// search and passes from fight/ambush and field/trace-ambush (docs/slice.md, "Der Hinterhalt").
EVERMORE_TEST_DATA(e2e_ambush_matches_oracle) {
    static constexpr int kEntry = 133, kSlack = 600, kLoading = 137, kPasses = 13082;
    E2eData d;
    if (!load_e2e_data(rom_dir, d)) return;
    const auto probe = evermore::test::dump_dir(rom_dir, "EVERMORE_AMBUSH", std::filesystem::path("fight") / "ambush");
    const auto passes =
        evermore::test::dump_dir(rom_dir, "EVERMORE_AMBUSH_TRACE", std::filesystem::path("field") / "trace-ambush") /
        "passes.txt";
    const auto entry = std::find_if(d.cps.begin(), d.cps.end(), [](const Checkpoint& c) { return c.number == kEntry; });
    const std::vector<Checkpoint> fight = evermore::test::list_checkpoints(probe / "oracle");
    std::vector<std::uint8_t> wram;
    PpuState base;
    bool static_frame = false;
    std::string error;
    d.jungle = {};
    if (entry == d.cps.end() || !evermore::test::read_file(entry->dir / "wram.bin", wram) ||
        !load_oracle_checkpoint(entry->dir.wstring(), base, static_frame, error) || fight.empty() ||
        !read_trace(probe / "oracle" / "trace.csv", d.trace) || !d.jungle.load(passes) ||
        !d.jungle.load_frames(probe / "frames.bin"))
        return skip("Prüfpunkt 133, fight/ambush oder field/trace-ambush fehlt (docs/slice.md)");
    d.jungle.load_rng(probe / "rng.txt");
    d.jungle.load_search(probe / "search.txt");
    d.field_clock = evermore::test::PassClock::from_passes(passes);
    const GameData data(std::move(d.rom), Sram{});
    const int map = wram[script::kMap];
    auto stage = std::make_unique<FieldStage>(data, *data.room(map), entry->frame, wram, base);
    E2eRun run(data, d.trace, d.fight, d.first_fight, std::move(stage));
    run.jungle = &d.jungle;
    run.align_to(entry->frame, &d.field_clock, evermore::test::checkpoint_tick(*entry));
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "ambush";
    std::filesystem::create_directories(out_dir);
    for (const Checkpoint& c : fight) {
        // Compared per pass: a script command that waits one frame may lie one frame behind the original's
        // picture.
        const bool reached = run.run_to_field(c.frame, c.frame + kSlack);
        std::printf("     %s: Bild %d, Original %d\n", c.name.c_str(), run.scene().frame(), c.frame);
        if (!reached) {
            check(false, c.name + ": reached; " + run.halt());
            break;
        }
        const Result r = compare(run.picture(), c, out_dir);
        // The last one is in the middle of loading map 81 (black picture): registers and CGRAM are being rebuilt there.
        check(r.counted_pixels == 0 && (!r.memory.counted || c.number == kLoading),
              evermore::format("{:02}-{}: {} pixels differ;{}", c.number, c.name, r.counted_pixels, r.memory.text));
    }
    check(run.halt().empty(), "no script VM halts: " + run.halt());
    check(d.jungle.passes() == kPasses && d.jungle.bad() == 0,
          evermore::format("{} passes (required {}), of these {} differ; first {}", d.jungle.passes(), kPasses,
                           d.jungle.bad(), d.jungle.first()));
    check(d.jungle.block_passes() > 0 && d.jungle.warning_bad() == 0,
          evermore::format("low HP warning ($6E, $70) in {} passes as in frames.bin, {} differ{}",
                           d.jungle.block_passes(), d.jungle.warning_bad(),
                           d.jungle.warning_bad() ? d.jungle.block_report() : ""));

    village_and_save(run, d, data, rom_dir, out_dir);
}

EVERMORE_TEST_DATA(e2e_flow_matches_oracle) {
    E2eData d;
    if (!load_e2e_data(rom_dir, d)) return;
    const GameData data(std::move(d.rom), Sram{});
    E2eRun run(data, d.trace, d.fight, d.first_fight, title_phase_seam(d.name_wram));
    run.jungle = &d.jungle;
    // EVERMORE_E2E_OUT: own folder when several work trees run against the same dumps at the same time.
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e");
    Tally tally;
    for (const Checkpoint& c : d.cps) visit(run, d, c, out_dir, tally);
    run.report();
    check(run.halt().empty(), "no script VM halts: " + run.halt());
    check_title_phase(run, d.name_wram, data.rom());
    check_dog_name(run, d.name_wram);
    check(run.intro_handed_over(), "map 70 gets the handover of the intro (map, figures, text display)");
    if (d.cps.back().number < kE2eJungleTo)
        skip(evermore::format("Prüfpunkte {} bis {} fehlen (secret-of-evermore-re soe.slice, docs/slice.md)",
                              d.cps.back().number + 1, kE2eJungleTo));
    std::printf("     erreicht: %d von %zu Prüfpunkten\n", tally.reached, d.cps.size());
    if (d.field_clock.empty())
        return skip(
            "field/trace-map70/passes.txt fehlt: Karte 70 nicht Takt für Takt geprüft (secret-of-evermore-re "
            "tools/field/intro_trace.py, docs/slice.md)");
    check_field_clock(run);
    check_jungle_clock(run, d.jungle,
                       d.cps.back().number >= kE2eJungleTo && run.field_clock_covers(d.cps.back().frame));
    if (d.first_fight.loaded()) d.first_fight.report();
    evermore::test::progress("e2e_checkpoints_pixel_exact", tally.exact, static_cast<long long>(d.cps.size()));
}
