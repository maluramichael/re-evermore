// The dog's page in the ring menu: R on the boy's page (checkpoint 80) fades out, shows "The Dog's Stats" and
// fades in; R once more leads back (ring-dog, docs/slice.md, "Ringmenü"). The run up to checkpoint 80 is that
// of the whole flow, the buttons after it come from the recording.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "e2e_compare.h"
#include "e2e_run.h"
#include "e2e_trace.h"
#include "game/game_data.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::Checkpoint;
using evermore::test::compare;
using evermore::test::E2eData;
using evermore::test::E2eRun;
using evermore::test::read_trace;
using evermore::test::run_to_checkpoint;
using evermore::test::skip;
using evermore::test::Trace;

namespace {
constexpr int kBoyPage = 80;  // checkpoint "ring-seite-player-status": every recording starts here

// A recording from checkpoint 80 on (folder `folder` below .local): the flow runs fully up to there, the buttons
// after it come from the recording, compared per checkpoint, except the numbers in only_shown (they lie in the time
// the original computes in black while building up, docs/plan.md).
struct Recording {
    const char* folder;
    std::vector<int> only_shown;
    int blink_period = 0;
    std::filesystem::path out_dir;  // pictures and dumps of the runs, set by check_ring_recording
};

// A checkpoint after 80: compare at the picture of the recording if it is not only shown.
void compare_after_boy_page(E2eRun& run, const Recording& rec, const Checkpoint& c, int target) {
    run.run_to(target);
    evermore::test::Result r = compare(run.picture(), c, rec.out_dir);
    // A blinking figure counts from the opening of the page, before it lies time in black that the engine does not
    // rebuild: the frame with the phase of the original is searched within one period.
    for (int k = 1; k < rec.blink_period && r.counted_pixels != 0; ++k) {
        run.run_to(target + k);
        r = compare(run.picture(), c, rec.out_dir);
    }
    std::printf("     %s: Bild %d, Original %d (%s)\n", c.name.c_str(), run.scene().frame(), c.frame,
                run.scene().name());
    if (std::find(rec.only_shown.begin(), rec.only_shown.end(), c.number) != rec.only_shown.end()) return;
    check(r.counted_pixels == 0,
          evermore::format("{:02}-{}: {} pixels differ;{}", c.number, c.name, r.counted_pixels, r.memory.text));
}

void check_ring_recording(const std::string& rom_dir, Recording rec) {
    E2eData d;
    if (!load_e2e_data(rom_dir, d)) return;
    const auto base = evermore::test::dump_dir(rom_dir, "EVERMORE_RING_REC", std::filesystem::path(rec.folder));
    const std::vector<Checkpoint> cps = evermore::test::list_checkpoints(base / "oracle");
    Trace later;
    if (cps.empty() || !read_trace(base / "oracle" / "trace.csv", later))
        return skip(std::string(rec.folder) + " fehlt (docs/slice.md)");
    // The buttons after checkpoint 80 come from the recording, not from the run of the whole slice (that presses Y
    // there).
    d.trace.held.erase(d.trace.held.upper_bound(cps.front().frame), d.trace.held.end());
    for (const auto& [frame, pad] : later.held) d.trace.held[frame] = pad;
    const game::GameData data(std::move(d.rom), Sram{});
    E2eRun run(data, d.trace, d.fight, d.first_fight, evermore::test::title_phase_seam(d.name_wram));
    run.jungle = &d.jungle;
    rec.out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / rec.folder;
    std::filesystem::create_directories(rec.out_dir);
    for (const Checkpoint& c : d.cps) {
        if (c.number > kBoyPage) break;
        int target = 0;
        if (!run_to_checkpoint(run, d, c, target)) return check(false, c.name + ": reached");
    }
    // Then the same mapping as for the buttons: frame of the recording to frame of the engine (menu_frame_at).
    for (const Checkpoint& c : cps)
        if (c.number > kBoyPage) compare_after_boy_page(run, rec, c, run.menu_frame_at(c.frame));
}
}  // namespace

EVERMORE_TEST_DATA(e2e_ring_dog_page_matches_oracle) {
    check_ring_recording(rom_dir, {"ring-dog", {83}});
}

EVERMORE_TEST_DATA(e2e_ring_action_page_matches_oracle) {
    check_ring_recording(rom_dir, {"ring-action", {81}, 16});
}

// Control Prefs: Select switches from stereo to mono and back (ring-stereo, $8D9E64).
EVERMORE_TEST_DATA(e2e_ring_stereo_page_matches_oracle) {
    // 81 lies in the time the original computes in black, and is only shown.
    check_ring_recording(rom_dir, {"ring-stereo", {81}});
}
