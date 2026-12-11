// Vom Ende des ersten Kampfs bis in die nächste Szene durchgespielt (S9): der Ablauf ab dem Einschalten mit den
// Eingaben des Orakels bis in die Siegesszene, dann ohne Mitschnitt weiter über Fluchtkapsel, Flug, Absturz und
// Dschungel, bis der Spieler wieder steuert. Hält dabei eine Skript-VM an, ist der Fall rot: sonst bliebe ein Hänger
// unbemerkt, in dem kein Skript mehr läuft und der Junge nicht reagiert (#3532).
//
// Braucht dieselben Mitschnitte wie tests/test_e2e.cpp, dazu den des Kampfs (fight/s7): er führt die Wegsuche der
// Leerlaufschleife, ohne ihn fallen die Roboter nicht wie im Original.
#include <cstdio>
#include <string>
#include "core/format.h"

#include "check.h"
#include "core/bytes.h"
#include "e2e_run.h"
#include "game/field_stage.h"
#include "scene/pad.h"
#include "script/memory.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::E2eData;
using evermore::test::E2eRun;
using evermore::test::skip;

namespace {

// Der letzte Prüfpunkt, bis zu dem der Lauf die Tasten des Orakels bekommt: ab hier läuft alles von selbst.
constexpr int kLastOracleCheckpoint = 95;
constexpr int kJungleMap = 56;
// Höchstens so viele Bilder ab dort (das Original braucht 4850 bis zur Kontrolle, Prüfpunkt 121).
constexpr int kMaxFrames = 12000;
// Im Dschungel, solange ein Skript läuft, B antippen, alle so viele Bilder zwei lang (das Original drückt alle 148).
constexpr int kTapEvery = 60, kTapFrames = 2;
// So lange muss ohne Skript Ruhe sein, dann zählt es als Kontrolle; danach so lange nach links.
constexpr int kQuietFrames = 120, kWalkFrames = 30;

const ScriptMap* map_of(const E2eRun& run) {
    if (run.scene().kind() != game::SceneKind::Field) return nullptr;
    return static_cast<const game::FieldStage&>(run.scene()).script_map();
}

// Laufende Skripte als "Zeiger/Zustand" in der Reihenfolge der Liste, für die Meldung eines Hängers.
std::string slots(Bytes wram) {
    std::string out;
    for (std::size_t i = script::kList; i + 1 < wram.size() && peek_u16(wram, i) != 0; i += 2) {
        const std::size_t slot = peek_u16(wram, i);
        out += evermore::format(" ${:02X}{:04X}/{}", wram[slot + 2], peek_u16(wram, slot), peek_u16(wram, slot + 3));
    }
    return out;
}

// Spielt, bis auf der Dschungelkarte kein Skript mehr läuft. Leer, wenn das gelingt, sonst der Grund.
std::string play_to_control(E2eRun& run) {
    int quiet = 0;
    for (int i = 0; i < kMaxFrames && run.halt().empty(); ++i) {
        const ScriptMap* map = map_of(run);
        if (!map) return "der Ablauf hat die Karte verlassen";
        const bool jungle = map->map() == kJungleMap;
        // Nur antippen, solange ein Skript läuft: ein B danach wäre schon der erste Angriff des freien Jungen.
        const bool tap = jungle && peek_u16(map->script().mem, script::kList) != 0 && i % kTapEvery < kTapFrames;
        run.step_with(tap ? static_cast<std::uint16_t>(Pad::B) : std::uint16_t{0});
        const ScriptMap* now = map_of(run);
        quiet = now && jungle && peek_u16(now->script().mem, script::kList) == 0 ? quiet + 1 : 0;
        if (quiet >= kQuietFrames) return {};
    }
    if (!run.halt().empty()) return "Skript hält an: " + run.halt();
    const ScriptMap* map = map_of(run);
    if (!map) return "der Ablauf hat die Karte verlassen";
    return evermore::format("nach {} Bildern keine Ruhe auf Karte {}: Karte {}, Skripte{}", kMaxFrames, kJungleMap,
                            map->map(), slots(map->script().mem));
}

}  // namespace

EVERMORE_TEST_DATA(playthrough_from_victory_to_jungle) {
    E2eData d;
    if (!test::load_e2e_data(rom_dir, d)) return;
    if (!d.fight.at(test::kE2eFightStart) || d.field_clock.empty())
        return skip("fight/s7/frames.bin oder field/trace-map70/passes.txt fehlt");
    const game::GameData data(std::move(d.rom), Sram{});
    E2eRun run(data, d.trace, d.fight, d.first_fight, test::title_phase_seam(d.name_wram));
    for (const test::Checkpoint& c : d.cps) {
        if (c.number > kLastOracleCheckpoint) break;
        int target = 0;
        if (!test::run_to_checkpoint(run, d, c, target)) return check(false, c.name + ": erreicht");
    }
    constexpr std::size_t kDefeated = 0x2865;  // Skriptvariable: besiegte Roboter
    const ScriptMap* map = map_of(run);
    check(map && peek_u16(map->script().mem, kDefeated) == 2, "beide Roboter besiegt, die Siegesszene läuft");
    const std::string why = play_to_control(run);
    check(why.empty(), "vom Sieg bis zur Kontrolle im Dschungel" + (why.empty() ? why : ": " + why));
    if (!why.empty()) return;
    const std::uint16_t before = peek_u16(map_of(run)->script().mem, test::kWramBoyX);
    for (int i = 0; i < kWalkFrames; ++i) run.step_with(static_cast<std::uint16_t>(Pad::Left));
    const std::uint16_t after = peek_u16(map_of(run)->script().mem, test::kWramBoyX);
    check(run.halt().empty() && after < before,
          evermore::format("der Junge läuft auf Tastendruck: x {} nach {}", before, after));
    const FieldActors& figures = map_of(run)->actors();
    std::printf("     Zweige ohne Nachbau: %d, zuletzt %s\n", figures.unsupported(),
                figures.last_unsupported().c_str());
}
