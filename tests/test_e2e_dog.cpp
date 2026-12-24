// Seite des Hundes im Ringmenü: R auf der Seite des Jungen (Prüfpunkt 80) blendet aus, zeigt "The Dog's Stats" und
// blendet ein; R noch einmal führt zurück (ring-dog, docs/slice.md, "Ringmenü"). Der Lauf bis Prüfpunkt 80 ist der
// des ganzen Ablaufs, die Tasten danach kommen aus dem Mitschnitt.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include "core/format.h"
#include "re/filesystem.h"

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
struct Recording {
    const char* folder;
    std::vector<int> only_shown;
    int blink_period = 0;
    re::fs::path out_dir;  // Bilder und Abzüge der Läufe, setzt check_ring_recording
};

// Ein Prüfpunkt nach 80: am Bild des Mitschnitts vergleichen, wenn er nicht nur gezeigt wird.
void compare_after_boy_page(E2eRun& run, const Recording& rec, const Checkpoint& c, int target) {
    run.run_to(target);
    evermore::test::Result r = compare(run.picture(), c, rec.out_dir);
    // Eine blinkende Figur zählt von der Öffnung der Seite an, davor liegt Zeit im Schwarzen, die die Engine nicht
    // nachbaut: gesucht wird das Bild mit der Phase des Originals innerhalb einer Periode.
    for (int k = 1; k < rec.blink_period && r.counted_pixels != 0; ++k) {
        run.run_to(target + k);
        r = compare(run.picture(), c, rec.out_dir);
    }
    std::printf("     %s: Bild %d, Original %d (%s)\n", c.name.c_str(), run.scene().frame(), c.frame,
                run.scene().name());
    if (std::find(rec.only_shown.begin(), rec.only_shown.end(), c.number) != rec.only_shown.end()) return;
    check(r.counted_pixels == 0,
          evermore::format("{:02}-{}: {} Pixel anders;{}", c.number, c.name, r.counted_pixels, r.memory.text));
}

void check_ring_recording(const std::string& rom_dir, Recording rec) {
    E2eData d;
    if (!load_e2e_data(rom_dir, d)) return;
    const auto base = evermore::test::dump_dir(rom_dir, "EVERMORE_RING_REC", re::fs::path(rec.folder));
    const std::vector<Checkpoint> cps = evermore::test::list_checkpoints(base / "oracle");
    Trace later;
    if (cps.empty() || !read_trace(base / "oracle" / "trace.csv", later))
        return skip(std::string(rec.folder) + " fehlt (docs/slice.md)");
    // Die Tasten nach Prüfpunkt 80 kommen aus dem Mitschnitt, nicht aus dem Lauf des ganzen Slice (der drückt dort Y).
    d.trace.held.erase(d.trace.held.upper_bound(cps.front().frame), d.trace.held.end());
    for (const auto& kv : later.held) {
        const auto& frame = kv.first;
        const auto& pad = kv.second;
        d.trace.held[frame] = pad;
    }
    const game::GameData data(std::move(d.rom), Sram{});
    E2eRun run(data, d.trace, d.fight, d.first_fight, evermore::test::title_phase_seam(d.name_wram));
    run.jungle = &d.jungle;
    rec.out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / rec.folder;
    re::fs::create_directories(rec.out_dir);
    for (const Checkpoint& c : d.cps) {
        if (c.number > kBoyPage) break;
        int target = 0;
        if (!run_to_checkpoint(run, d, c, target)) return check(false, c.name + ": erreicht");
    }
    // Danach dieselbe Zuordnung wie für die Tasten: Bild des Mitschnitts zu Bild der Engine (menu_frame_at).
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

// Control Prefs: Select schaltet von Stereo auf Mono und zurück (ring-stereo, $8D9E64).
EVERMORE_TEST_DATA(e2e_ring_stereo_page_matches_oracle) {
    // 81 liegt in der Zeit, die das Original im Schwarzen rechnet, und wird nur gezeigt.
    check_ring_recording(rom_dir, {"ring-stereo", {81}});
}
