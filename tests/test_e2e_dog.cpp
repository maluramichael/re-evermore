// Seite des Hundes im Ringmenü: R auf der Seite des Jungen (Prüfpunkt 80) blendet aus, zeigt "The Dog's Stats" und
// blendet ein; R noch einmal führt zurück (ring-dog, docs/slice.md, "Ringmenü"). Der Lauf bis Prüfpunkt 80 ist der
// des ganzen Ablaufs, die Tasten danach kommen aus dem Mitschnitt.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <format>
#include <initializer_list>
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
constexpr int kBoyPage = 80;  // Prüfpunkt "ring-seite-player-status": hier beginnt jeder Mitschnitt

// Ein Mitschnitt ab Prüfpunkt 80 (Ordner folder unter .local): der Ablauf läuft bis dahin ganz, die Tasten danach
// kommen aus dem Mitschnitt, verglichen wird je Prüfpunkt, außer den Nummern in only_shown (liegen in der Zeit, die das
// Original beim Aufbau im Schwarzen rechnet, docs/plan.md).
void check_ring_recording(const std::string& rom_dir, const char* folder, std::initializer_list<int> only_shown,
                          int blink_period = 0) {
    E2eData d;
    if (!load_e2e_data(rom_dir, d)) return;
    const auto base = evermore::test::dump_dir(rom_dir, "EVERMORE_RING_REC", std::filesystem::path(folder));
    const std::vector<Checkpoint> rec = evermore::test::list_checkpoints(base / "oracle");
    Trace later;
    if (rec.empty() || !read_trace(base / "oracle" / "trace.csv", later))
        return skip(std::string(folder) + " fehlt (docs/slice.md)");
    // Die Tasten nach Prüfpunkt 80 kommen aus dem Mitschnitt, nicht aus dem Lauf des ganzen Slice (der drückt dort Y).
    d.trace.held.erase(d.trace.held.upper_bound(rec.front().frame), d.trace.held.end());
    for (const auto& [frame, pad] : later.held) d.trace.held[frame] = pad;
    const game::GameData data(std::move(d.rom), Sram{});
    E2eRun run(data, d.trace, d.fight, d.first_fight, evermore::test::title_phase_seam(d.name_wram));
    run.jungle = &d.jungle;
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / folder;
    std::filesystem::create_directories(out_dir);
    for (const Checkpoint& c : d.cps) {
        if (c.number > kBoyPage) break;
        int target = 0;
        if (!run_to_checkpoint(run, d, c, target)) return check(false, c.name + ": erreicht");
    }
    // Danach zählen die Bilder vom Prüfpunkt 80 an: die Seite steht, die Takte ruhen.
    const int base_frame = run.scene().frame();
    for (const Checkpoint& c : rec) {
        if (c.number <= kBoyPage) continue;
        const int target = base_frame + c.frame - rec.front().frame;
        run.run_to(target);
        evermore::test::Result r = compare(run.picture(), c, out_dir);
        // Eine blinkende Figur zählt von der Öffnung der Seite an, davor liegt Zeit im Schwarzen, die die Engine nicht
        // nachbaut: gesucht wird das Bild mit der Phase des Originals innerhalb einer Periode.
        for (int k = 1; k < blink_period && r.counted_pixels != 0; ++k) {
            run.run_to(target + k);
            r = compare(run.picture(), c, out_dir);
        }
        std::printf("     %s: Bild %d, Original %d (%s)\n", c.name.c_str(), run.scene().frame(), c.frame,
                    run.scene().name());
        if (std::ranges::find(only_shown, c.number) != only_shown.end()) continue;
        check(r.counted_pixels == 0,
              std::format("{:02}-{}: {} Pixel anders;{}", c.number, c.name, r.counted_pixels, r.memory.text));
    }
}
}  // namespace

EVERMORE_TEST_DATA(e2e_ring_dog_page_matches_oracle) {
    check_ring_recording(rom_dir, "ring-dog", {83});
}

EVERMORE_TEST_DATA(e2e_ring_action_page_matches_oracle) {
    check_ring_recording(rom_dir, "ring-action", {81}, 16);
}
