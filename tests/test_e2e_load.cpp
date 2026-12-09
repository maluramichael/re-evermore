// Spielstand laden: Titel mit dem Platz aus dem Dorf (fight/load, docs/slice.md, "Laden"), START, Lademenü, Ladefrage,
// "Yes", der Lader von Karte 81 und ihr Skript bis zur Steuerung. Lademenü und Ladefrage sind nach Bildern gleich
// (Prüfpunkte 18 bis 21). Danach baut die Engine den Lader nicht nach (er rechnet im Original Bilder lang ohne
// Durchlauf, docs/plan.md): Prüfpunkt 24 (volle Helligkeit) zählt vom ersten sichtbaren Bild und ist pixelgleich, 25
// prüft Lage und Steuerung. Offen: das erste sichtbare Bild und die Mitte der Einblendung (die Engine blendet ein
// Bild früher auf und zeigt die Figuren früher), und die Wege des Hundes und des Mannes danach (Zufall).
#include <cstdio>
#include <filesystem>
#include <format>
#include <span>
#include <string>
#include <vector>

#include "check.h"
#include "e2e_compare.h"
#include "e2e_run.h"
#include "e2e_trace.h"
#include "game/game_data.h"
#include "script/memory.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::Checkpoint;
using evermore::test::compare;
using evermore::test::E2eData;
using evermore::test::E2eRun;
using evermore::test::read_trace;
using evermore::test::run_to_checkpoint;
using evermore::test::scene_memory;
using evermore::test::skip;
using evermore::test::Trace;

namespace {

constexpr int kFirstMenu = 18, kFirstVisible = 22, kMidFade = 23, kControl = 25;
constexpr int kCamX = 0xBF, kCamY = 0xC1;

std::uint16_t word(std::span<const std::uint8_t> m, std::size_t at) {
    return at + 1 < m.size() ? static_cast<std::uint16_t>(m[at] | m[at + 1] << 8) : std::uint16_t{0};
}

// Erstes Bild nach der Zwangsaustastung der Ladefrage, in dem die Karte zu sehen ist.
int first_visible(E2eRun& run, int limit) {
    while (run.scene().frame() < limit &&
           ((run.scene().ppu().regs.inidisp & 0x80) != 0 || run.scene().kind() == game::SceneKind::LoadSelect))
        run.run_to(run.scene().frame() + 1);
    return run.scene().frame();
}

// Prüfpunkt 25: der Junge steht wo im Original, die Kamera auch, und niemand hält ihn mehr an.
void check_control(const E2eRun& run, const Checkpoint& c) {
    std::vector<std::uint8_t> want;
    if (!evermore::test::read_file(c.dir / "wram.bin", want)) return;
    const auto got = scene_memory(run.scene());
    const std::string at = std::format("Junge ({}, {}) Kamera ({}, {}), Original ({}, {}) ({}, {})",
                                       word(got, evermore::test::kWramBoyX), word(got, evermore::test::kWramBoyY),
                                       word(got, kCamX), word(got, kCamY), word(want, evermore::test::kWramBoyX),
                                       word(want, evermore::test::kWramBoyY), word(want, kCamX), word(want, kCamY));
    check(word(got, evermore::test::kWramBoyX) == word(want, evermore::test::kWramBoyX) &&
              word(got, evermore::test::kWramBoyY) == word(want, evermore::test::kWramBoyY) &&
              word(got, kCamX) == word(want, kCamX) && word(got, kCamY) == word(want, kCamY),
          "geladene Lage: " + at);
    check(word(got, script::kList) == 0, "nach dem Kartenskript steuert der Spieler");
}

}  // namespace

EVERMORE_TEST_DATA(e2e_load_matches_oracle) {
    E2eData d;
    if (!load_e2e_data(rom_dir, d)) return;
    const auto base = evermore::test::dump_dir(rom_dir, "EVERMORE_LOAD", std::filesystem::path("fight") / "load");
    const std::vector<Checkpoint> loaded = evermore::test::list_checkpoints(base / "oracle");
    Trace trace;
    if (loaded.empty() || !std::filesystem::exists(base / "village.srm") ||
        !read_trace(base / "oracle" / "trace.csv", trace))
        return skip("fight/load fehlt (docs/slice.md)");
    d.trace = std::move(trace);
    const game::GameData data(std::move(d.rom), load_sram(base / "village.srm"));
    E2eRun run(data, d.trace, d.fight, d.first_fight, game::IntroSeam{});
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "load";
    std::filesystem::create_directories(out_dir);
    int visible_at = -1, visible_oracle = 0;
    for (const Checkpoint& c : loaded) {
        if (c.number < kFirstMenu || c.number == kMidFade) continue;  // Logo und Titel: e2e_flow_matches_oracle
        int target = 0;
        if (c.number < kFirstVisible) {
            if (!run_to_checkpoint(run, d, c, target) || run.scene().frame() != target)
                return check(false, c.name + ": erreicht; " + run.halt());
        } else if (c.number == kFirstVisible) {
            visible_at = first_visible(run, c.frame + 100);
            visible_oracle = c.frame;
            continue;
        } else {
            run.run_to(visible_at + c.frame - visible_oracle);
        }
        std::printf("     %s: Bild %d, Original %d (%s)\n", c.name.c_str(), run.scene().frame(), c.frame,
                    run.scene().name());
        if (c.number == kControl) {
            check_control(run, c);
            continue;
        }
        const evermore::test::Result r = compare(run.picture(), c, out_dir);
        check(r.counted_pixels == 0,
              std::format("{:02}-{}: {} Pixel anders;{}", c.number, c.name, r.counted_pixels, r.memory.text));
    }
    check(run.halt().empty(), "keine Skript-VM hält an: " + run.halt());
}
