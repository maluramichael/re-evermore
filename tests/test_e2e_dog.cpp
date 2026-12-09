// Seite des Hundes im Ringmenü: R auf der Seite des Jungen (Prüfpunkt 80) blendet aus, zeigt "The Dog's Stats" und
// blendet ein; R noch einmal führt zurück (ring-dog, docs/slice.md, "Ringmenü"). Der Lauf bis Prüfpunkt 80 ist der
// des ganzen Ablaufs, die Tasten danach kommen aus dem Mitschnitt.
#include <cstdio>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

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
constexpr int kBoyPage = 80;  // Prüfpunkt "ring-seite-player-status": hier beginnt der Mitschnitt
}  // namespace

EVERMORE_TEST_DATA(e2e_ring_dog_page_matches_oracle) {
    E2eData d;
    if (!load_e2e_data(rom_dir, d)) return;
    const auto base = evermore::test::dump_dir(rom_dir, "EVERMORE_RING_DOG", std::filesystem::path("ring-dog"));
    const std::vector<Checkpoint> dog = evermore::test::list_checkpoints(base / "oracle");
    Trace later;
    if (dog.empty() || !read_trace(base / "oracle" / "trace.csv", later)) return skip("ring-dog fehlt (docs/slice.md)");
    // Die Tasten nach Prüfpunkt 80 kommen aus dem Mitschnitt, nicht aus dem Lauf des ganzen Slice (der drückt dort Y).
    const int resume_frame = dog.front().frame;
    d.trace.held.erase(d.trace.held.upper_bound(resume_frame), d.trace.held.end());
    for (const auto& [frame, pad] : later.held) d.trace.held[frame] = pad;
    const game::GameData data(std::move(d.rom), Sram{});
    E2eRun run(data, d.trace, d.fight, d.first_fight, evermore::test::title_phase_seam(d.name_wram));
    run.jungle = &d.jungle;
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "ring-dog";
    std::filesystem::create_directories(out_dir);
    for (const Checkpoint& c : d.cps) {
        if (c.number > kBoyPage) break;
        int target = 0;
        if (!run_to_checkpoint(run, d, c, target)) return check(false, c.name + ": erreicht");
    }
    // Danach zählen die Bilder vom Prüfpunkt 80 an: die Seite steht, die Takte ruhen, und die Engine baut die Zeit, die
    // das Original beim Aufbau im Schwarzen rechnet, nicht nach (docs/plan.md). Das erste Bild nach dem Einblenden (83)
    // liegt darin und wird nur gezeigt.
    const int base_frame = run.scene().frame();
    constexpr int kFirstVisible = 83;
    for (const Checkpoint& c : dog) {
        if (c.number <= kBoyPage) continue;
        run.run_to(base_frame + c.frame - dog.front().frame);
        std::printf("     %s: Bild %d, Original %d (%s)\n", c.name.c_str(), run.scene().frame(), c.frame,
                    run.scene().name());
        const evermore::test::Result r = compare(run.picture(), c, out_dir);
        if (c.number == kFirstVisible) continue;
        check(r.counted_pixels == 0,
              std::format("{:02}-{}: {} Pixel anders;{}", c.number, c.name, r.counted_pixels, r.memory.text));
    }
}
