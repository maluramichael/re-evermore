// Abnahme über den ganzen Ablauf: engine/game (Game mit Flow, ohne Fenster, ohne Ton) läuft ab dem Einschalten mit
// genau den Eingaben des Slice-Orakels (docs/slice.md). Anders als die Szenentests startet keine Szene aus einem
// Mesen-Abzug: jede bekommt, was die vorige ihr übergibt, wie im echten Spiel.
//
// Eingaben: Spalte held aus trace.csv im Orakel-Ordner, also genau das, was slice_oracle.lua (Liste STEPS) in jedem
// Bild gehalten hat (Bits wie BTN dort: a, b, x, y, l, r, select, start, up, down, left, right), ein Bild früher
// eingespeist (Regel in tests/support.h, kTraceInputLead). Die Tasten laufen über die Tastenbelegung (KeyMap) wie im
// Fenster. Zwischen den Prüfpunkten vergleicht der Test INIDISP jedes Bilds mit trace.csv (Bericht).
//
// Ringmenü: solange es offen ist, steht $0B19; die Tasten laufen dann je Videobild ab dem letzten Durchlauf weiter.
//
// Takt: Der Ablauf baut keine Ruckler nach (docs/plan.md). Wo das Original bis zu einem Prüfpunkt Takte verloren hat
// (Titel ab dem Blitz, title/oracle/nmi.txt), vergleicht der Test das Bild des Prüfpunkts F mit dem eigenen Bild
// F - verlorene Bilder; nach START zählt der Tastendruck, nicht der Takt.
//
// Je Prüfpunkt, den der Ablauf erreicht: das gerenderte Bild pixelgenau gegen screen.png, dazu Register, VRAM, CGRAM
// und OAM gegen die Abzüge. Pflicht ist alles bis kE2eReachedUpTo und Karte 70 bis kE2eFieldUpTo, sobald sie die
// Übergabe des regulär beendeten Vorspanns bekommt. Abweichungen in Bild und Speicher zählen außer in benannten
// Bereichen (tests/e2e_compare.cpp: kE2eAllowed, kE2eAllowedPixels). Pflicht-Prüfpunkte, die noch nicht gleich sind,
// stehen mit Grund in kE2eOpen; ein offener, der den Vergleich besteht, ist rot, bis er aus kE2eOpen genommen wird. Bei
// Abweichung liegt das eigene Bild als <rom-ordner>/../e2e/<prüfpunkt>.png (anderer Ordner: EVERMORE_E2E_OUT), mit
// EVERMORE_E2E_DUMP=1 Bild, VRAM, CGRAM und OAM jedes erreichten Prüfpunkts (.vram, .cgram, .oam) und der Spielzustand
// der Szene (.wram, scene_memory).
//
// Dschungel (ab 106): Pflicht mit den Mitschnitten der Durchläufe, des ersten Kampfs und des Dschungels
// (field/trace-s11, fight/s7, fight/jungle-s11 samt search.txt). Die Prüfpunkte müssen ganz gleich sein, und die
// Figuren in jedem der kE2eJunglePasses Durchläufe. Die Prüfpunkte ab 124 liegen in oracle/s11 (docs/slice.md).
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

// Prüfpunkte bis einschließlich dieser Nummer erreicht der Ablauf heute: Logo, Titel, Namenseingabe und der ganze
// Vorspann bis "Now what?" (72, das Skript von Karte 70 endet). Wächst mit jedem Schritt; dahinter wird nur berichtet.
constexpr int kE2eReachedUpTo = 72;

// Erste spielbare Karte nach dem Vorspann bis einschließlich dieser Nummer (74: der Junge beim Behälter, 75-78: dessen
// Skript bis zum Beginn des Kampfs, 79-92: Ringmenü mit Seiten und Zielwahl): Pflicht, sobald Karte 70 die Übergabe
// des regulär beendeten Vorspanns bekommt (FieldStage::handed_over); steht dort der Rückfall des Ablaufs
// (Flow::after_intro), nur Bericht.
constexpr int kE2eFieldUpTo = 92;
// Ohne den Mitschnitt der Durchläufe (field/trace-map70) laufen Tasten nach Bildnummer: Pflicht nur bis vor dem Skript.
constexpr int kE2eFieldUpToWithoutClock = 74;

// Der Knopfauslöser des Behälters (B bei (518, 217), Skript $0AA4 aus der Knopfliste, movement.md) wird im selben Bild
// erkannt, in dem das Original sein Skript startet (Mitschnitt ops.txt: Bild 19276 mit $9CC913, das Skript läuft ab
// dem nächsten Durchlauf).
constexpr int kE2eContainerFrame = 19275;
constexpr std::uint16_t kE2eContainerScript = 0x0AA4;

// An diesen Prüfpunkten muss das Bild gleich sein, auch solange sie wegen VRAM, CGRAM oder OAM in kE2eOpen stehen:
// die Übergabe an die Kartenszene samt Textanzeige (72: "Now what?" noch im Bild, 73: nach dem ersten NMI der
// Kartenszene zu), die Karte bis zum Beginn des Kampfs (74-78) und das Ringmenü (79-92).
constexpr int kE2ePixelsFrom = 72, kE2ePixelsTo = 92;

// Der erste Kampf, die Siegesszene und die Fluchtkapsel bis zum Flug: Bild Pflicht, an 93 und 94 dazu die HP- und die
// Ladezeile Byte für Byte. Der übrige Speicher wird nur berichtet. Was an 93 bis 97 abweicht, ist nicht zu sehen
// (#3400): jeder Sprite-Eintrag zeigt dieselben Zeichen wie im Original, sie liegen ab $E100 und $F180 in anderen
// Plätzen (daher höchstens ein OAM-Byte mit anderer Kachelnummer); die Zeichen der Titelkarte ab $B0A2 sind
// unverändert die von 92; dazu vier Spalten in Zeile 3 der BG-Tilemaps. Pflicht nur mit dem Mitschnitt des Kampfs
// (fight/s7, tests/test_fight.cpp): er führt die Wegsuche der Leerlaufschleife.
// 102 bis 104 sind der Flug der Fluchtkapsel, 105 das schwarze Bild danach (Pflicht nur mit der Uhr bis in den
// Dschungel, field/trace-slice); an 102 bis 104 müssen auch Register, VRAM, CGRAM und OAM gleich sein.
constexpr std::array<int, 9> kE2eFightPixels = {93, 94, 95, 96, 97, 98, 99, 100, 101};
constexpr int kE2eFlightFrom = 102, kE2eFlightTo = 104, kE2eBlackAfterFlight = 105;
constexpr int kE2eHudRowsUpTo = 94;  // ab 95 ist das HUD aus

// Der Dschungel nach dem Absturz: Bild, Register, VRAM, CGRAM und OAM. 124 und 125 der witternde Hund (L, R), 126 bis
// 128 der Weg zum Ausgang, ab 129 die Karte der Raptoren bis vor ihren Hinterhalt.
constexpr int kE2eJungleFrom = 106, kE2eJungleTo = 133;
constexpr int kE2eMapRecordsAt = 123;
// Je Durchlauf (e2e_jungle.h): so viele Durchläufe werden verglichen, und keiner weicht ab.
constexpr int kE2eJunglePasses = 3855;
constexpr int kE2eJungleRefPasses = 3855;    // davon die mit eigenem Bild
constexpr int kE2eJungleTimerPasses = 3854;  // all after the one pass before the seam that sets $0E9A
constexpr int kE2eJungleShotPasses = 58;     // so lange fliegt der Stock (Bilder 26502 bis 26559)
constexpr int kE2eExitPasses = 325;          // im Ausgangstest ab Prüfpunkt 128

// Pflicht-Prüfpunkte, die im Ablauf noch nicht gleich sind, je Bereich (Nummern, einschließlich) mit dem, was abweicht,
// und der Ursache, soweit bekannt.
struct OpenCheckpoints {
    int first, last;
    std::string_view why;
};
// NOLINTNEXTLINE(readability-identifier-naming): Konstante, nur nicht constexpr
const std::array<OpenCheckpoints, 0> kE2eOpen = {};  // constexpr: cl 14.16 kann die leere Liste nicht

const OpenCheckpoints* open_entry(int number) {
    const auto it = std::find_if(kE2eOpen.begin(), kE2eOpen.end(),
                                 [number](const OpenCheckpoints& o) { return number >= o.first && number <= o.last; });
    return it == kE2eOpen.end() ? nullptr : &*it;
}

// Name des Hundes ($2234) wie an Prüfpunkt 20 des Originals.
void check_dog_name(const E2eRun& run, evermore::span<const std::uint8_t> want) {
    constexpr std::size_t kDogName = 0x2234, kBytes = 8;  // "The Dog" mit 0
    const SceneCarry* carry = run.name_carry();
    check(carry && carry->memory.size() > kDogName + kBytes &&
              std::equal(want.begin() + kDogName, want.begin() + kDogName + kBytes, carry->memory.begin() + kDogName),
          "Name des Hundes ab $2234 wie im Original");
}

// Bildtakt der Figurenschleife $0F38 beim Verlassen der Namenseingabe: Der Titel des Originals verliert Takte, der
// Ablauf nicht (docs/plan.md); jeder Takt des Titels stellt den Bildtakt einen Schritt weiter ($8FAF7B, Zyklus über
// $8F:B041). Im Ablauf steht er darum genau so viele Schritte weiter, wie er mehr Takte gerechnet hat ($0B19), und
// sonst nirgends anders: mit dem Bildtakt des Originals läuft der ganze Vorspann aus dieser Übergabe Takt für Takt wie
// der Mitschnitt. Der Versatz ändert die Schrittweiten ((Operand + $0F38) >> 2) und damit, wann Figuren ankommen; er
// hängt im Original an der Spielereingabe (wann START kommt), darum gleicht ihn die Prüfnaht an (title_phase_seam).
// Geprüft wird die Übergabe vor der Naht.
void check_title_phase(const E2eRun& run, evermore::span<const std::uint8_t> want, Bytes rom) {
    const SceneCarry* carry = run.name_carry();
    if (!carry || carry->memory.size() < script::kWramSize) return check(false, "Übergabe der Namenseingabe");
    const auto ticks = [](evermore::span<const std::uint8_t> m) { return peek_u32(m, script::kTick); };
    const std::uint32_t extra = ticks(carry->memory) - ticks(want);
    const MovementTables tables = read_movement_tables(rom);
    std::uint8_t phase = want[kWramFigurePhase];
    for (std::uint32_t i = 0; i < extra % 4; ++i) phase = next_phase(tables, phase);
    check(carry->memory[kWramFigurePhase] == phase,
          evermore::format("Bildtakt $0F38 der Übergabe {} = Original {} um {} mehr gerechnete Takte des Titels weiter",
                           carry->memory[kWramFigurePhase], want[kWramFigurePhase], extra));
}

// Was ein Prüfpunkt bedeutet: Pflicht (rot bei jeder Abweichung außer in kE2eOpen) oder nur Bericht.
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
        evermore::format("{:02}-{} (Bild {}{})", c.number, c.name, c.frame,
                         target == c.frame ? std::string() : evermore::format(", im Takt eigenes Bild {}", target));
    const std::string pixels =
        same ? std::string("gleich")
             : evermore::format("{} Pixel anders in x {}-{}, y {}-{}{}", r.bad_pixels, r.x0, r.x1, r.y0, r.y1,
                                r.counted_pixels == r.bad_pixels ? std::string()
                                                                 : evermore::format(" (gezählt {})", r.counted_pixels));
    const std::string text =
        label + " in " + scene_name + ": " + pixels + (r.memory.text.empty() ? "" : ";" + r.memory.text);
    const bool passes = r.counted_pixels == 0 && !r.memory.counted;
    const bool jungle = jungle_required(c, run);
    if (jungle && !open_entry(c.number)) return check(passes, text + (passes ? ", Pflicht" : ""));
    if (!jungle && !required(c, run)) {
        if (!passes) std::printf("     nicht Pflicht: %s\n", text.c_str());
        if (fight_picture_required(c, run)) check(r.counted_pixels == 0, label + ": Bild pixelgleich, Pflicht");
        if (fight_picture_required(c, run) && c.number >= kE2eFlightFrom && c.number <= kE2eFlightTo)
            check(!r.memory.counted, label + ": Register, VRAM, CGRAM und OAM gleich, Pflicht");
        if (fight_picture_required(c, run) && c.number <= kE2eHudRowsUpTo)
            check(r.hud_bytes == 0,
                  evermore::format("{}: HP- und Ladezeile byte-gleich ({} anders)", label, r.hud_bytes));
        return;
    }
    if (c.number >= kE2ePixelsFrom && c.number <= kE2ePixelsTo)
        check(r.counted_pixels == 0, label + ": Bild pixelgleich, Pflicht");
    if (const OpenCheckpoints* o = open_entry(c.number)) {
        check(!passes,
              text + (passes ? " (jetzt gleich: aus kE2eOpen nehmen)" : evermore::format(" (offen: {})", o->why)));
        return;
    }
    check(passes, text);
}

struct Tally {
    int exact = 0, reached = 0;
};

// Die Lenkung ohne Steuerblock liest Kartensätze in Bank $7F (trail.cpp, follow_trail): dort steht, was der Lader des
// Originals hinlegt.
void check_map_records(const Checkpoint& c, const Scene& s) {
    constexpr std::size_t kFrom = 0x13C11, kTo = 0x13C1F;  // $7F:3C11 bis $7F:3C1E
    std::vector<std::uint8_t> want;
    const evermore::span<const std::uint8_t> got = scene_memory(s);
    check(evermore::test::read_file(c.dir / "wram.bin", want) && want.size() >= kTo && got.size() >= kTo &&
              std::equal(want.begin() + kFrom, want.begin() + kTo, got.begin() + kFrom),
          c.name + ": Kartensätze ab $7F:3C11 wie im Original");
}

void visit(E2eRun& run, const E2eData& d, const Checkpoint& c, const std::filesystem::path& out_dir, Tally& tally) {
    int target = 0;
    const bool reached = run_to_checkpoint(run, d, c, target);
    const Scene& s = run.scene();
    if (!reached || s.frame() != target) {
        std::printf("     %02d-%s: nicht erreicht, Ablauf steht in %s bei Bild %d\n", c.number, c.name.c_str(),
                    s.name(), s.frame());
        check(!required(c, run) && !fight_picture_required(c, run) && !jungle_required(c, run), c.name + ": erreicht");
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

// Karte 70 Takt für Takt (nur mit dem Mitschnitt der Durchläufe).
void check_field_clock(const E2eRun& run) {
    check(run.field_ticks() > 0 && run.field_bad() == 0,
          evermore::format("Karte 70 Takt für Takt: Figur und Kamera in {} von {} Durchläufen wie trace.csv{}",
                           run.field_ticks() - run.field_bad(), run.field_ticks(),
                           run.field_bad() ? "; zuerst " + run.field_first() : ""));
    check(run.trigger_frame() == kE2eContainerFrame && run.trigger_script() == kE2eContainerScript,
          evermore::format("Knopfauslöser des Behälters in Bild {} mit Skript ${:04X} erkannt (Orakel: {}, ${:04X})",
                           run.trigger_frame(), run.trigger_script(), kE2eContainerFrame, kE2eContainerScript));
}

// Dschungel Takt für Takt.
void check_jungle_clock(const E2eRun& run, const evermore::test::JungleCheck& jungle, bool complete) {
    if (!jungle.loaded()) return;
    const int same = jungle.passes() - jungle.bad();
    const std::string text = evermore::format("Dschungel Takt für Takt: {} von {} Durchläufen wie passes.txt{}", same,
                                              jungle.passes(), jungle.bad() ? "; zuerst " + jungle.first() : "");
    if (!complete) skip("Dschungel je Durchlauf nicht Pflicht: Prüfpunkte oder field/trace-s11 bis 133 fehlen");
    if (!complete || !run.has_fight() || !run.has_jungle() || !run.intro_handed_over()) {
        std::printf("     nicht Pflicht: %s\n", text.c_str());
        return;
    }
    check(jungle.passes() == kE2eJunglePasses && jungle.bad() == 0, text);
    check(jungle.ref_passes() == kE2eJungleRefPasses && jungle.ref_bad() == 0,
          evermore::format("Halter des Jungen (+$3E) in {} von {} Durchläufen wie frames.bin{}",
                           jungle.ref_passes() - jungle.ref_bad(), jungle.ref_passes(),
                           jungle.ref_bad() ? "; zuerst " + jungle.ref_first() : ""));
    check(jungle.shot_passes() == kE2eJungleShotPasses && jungle.shot_bad() == 0,
          evermore::format("Geworfener Stock ($90DEBF): Effektliste in {} von {} Durchläufen wie frames.bin{}",
                           jungle.shot_passes() - jungle.shot_bad(), jungle.shot_passes(),
                           jungle.shot_bad() ? "; zuerst " + jungle.shot_first() : ""));
    check(jungle.block_passes() == kE2eJungleRefPasses && jungle.block_bad() == 0,
          evermore::format("Ganze Figurenblöcke der Kette in {} Durchläufen wie frames.bin, {} Felder anders{}",
                           jungle.block_passes(), jungle.block_bad(), jungle.block_report()));
    check(jungle.timer_passes() == kE2eJungleTimerPasses && jungle.timer_bad() == 0,
          evermore::format("Zeitgeber $0E9A in {} Durchläufen ab der Prüfnaht verglichen, {} anders{}",
                           jungle.timer_passes(), jungle.timer_bad(),
                           jungle.timer_bad() ? "; zuerst " + jungle.timer_first() : ""));
}

}  // namespace

// Der Ausgang des Dschungels und die Karte der Raptoren (129 bis 133) für sich: Einstieg aus dem Abzug von Prüfpunkt
// 128 (der Junge unter dem Ausgang), dann Takt für Takt mit Tasten, Zufall und Wegsuche des Mitschnitts. So prüft er
// den Weg auf Karte 92 auch ohne den Lauf davor.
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
    if (!stage->actors()) return check(false, "Prüfpunkt 128 ist eine spielbare Karte");
    E2eRun run(data, d.trace, d.fight, d.first_fight, std::move(stage));
    run.jungle = &d.jungle;
    if (!run.has_jungle()) return skip("fight/jungle-s11 fehlt (docs/slice.md)");
    run.align_to(entry->frame, &d.field_clock, evermore::test::checkpoint_tick(*entry));
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "exit";
    std::filesystem::create_directories(out_dir);
    int compared = 0;
    for (auto c = entry + 1; c != d.cps.end() && c->number <= kE2eJungleTo; ++c, ++compared) {
        int target = 0;
        if (!run_to_checkpoint(run, d, *c, target)) return check(false, c->name + ": erreicht");
        const Result r = compare(run.picture(), *c, out_dir);
        check(r.counted_pixels == 0 && !r.memory.counted,
              evermore::format("{:02}-{} ab Prüfpunkt 128: {} Pixel anders;{}", c->number, c->name, r.counted_pixels,
                               r.memory.text));
    }
    check(compared == kE2eJungleTo - kEntry, evermore::format("{} Prüfpunkte nach 128 verglichen", compared));
    check(run.halt().empty(), "keine Skript-VM hält an: " + run.halt());
    check(d.jungle.passes() == kE2eExitPasses && d.jungle.bad() == 0,
          evermore::format("{} Durchläufe (verlangt {}), davon {} anders; zuerst {}", d.jungle.passes(), kE2eExitPasses,
                           d.jungle.bad(), d.jungle.first()));
}

namespace {

// Der Namenspuffer des Hundes ($7E:2234) wie im Original, bis zum Ende des Namens.
void check_name(const E2eRun& run, const Checkpoint& c) {
    constexpr std::size_t kDogName = 0x2234;
    std::vector<std::uint8_t> want;
    const auto got = evermore::test::scene_memory(run.scene());
    if (!evermore::test::read_file(c.dir / "wram.bin", want) || want.size() < got.size() || got.empty()) return;
    const auto name = evermore::span(want).subspan(kDogName);
    const auto length = static_cast<std::size_t>(std::find(name.begin(), name.end(), 0) - name.begin());
    check(length > 0 &&
              std::equal(name.begin(), name.begin() + static_cast<std::ptrdiff_t>(length) + 1, got.begin() + kDogName),
          evermore::format("{}: der Hund heißt wie im Original ({} Zeichen)", c.name, length));
}

// Weiter im Dorf (Karte 81): die Frage zum Speichern, das Speichermenü und der geschriebene Platz, Eingaben und
// Durchläufe aus fight/village.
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
    // Die Dorfbewohner laufen auf gesuchten Wegen: ohne die Runden der Leerlaufschleife stimmen sie ab 144 nicht.
    d.jungle.load_search(village / "search.txt");
    for (const Checkpoint& c : asked) {
        if (c.number > kLastAsked) break;
        const bool reached = run.run_to_field(c.frame, c.frame + kSlack);
        std::printf("     %s: Bild %d, Original %d\n", c.name.c_str(), run.scene().frame(), c.frame);
        if (!reached) {
            check(false, c.name + ": erreicht; " + run.halt());
            break;
        }
        const Result r = compare(run.picture(), c, out_dir);
        // Zurück auf der Karte nur die Steuerung. Offen: der Hund steht anders (für Karte 81 gibt es keinen
        // Zufallsmitschnitt), und das Original hat danach Farben in vier Sprite-Zeilen, die hier niemand benutzt.
        if (c.number == kBack) {
            const auto m = evermore::test::scene_memory(run.scene());
            check(!m.empty() && m[0x2F28] == 0 && m[0x2F29] == 0, "nach dem Speichern steuert der Spieler wieder");
            continue;
        }
        check(r.counted_pixels == 0,
              evermore::format("{:02}-{}: {} Pixel anders;{}", c.number, c.name, r.counted_pixels, r.memory.text));
        if (c.number == kNamed) check_name(run, c);  // ab hier steht der Name des Hundes in keinem Bild mehr
        if (c.number != kSavedAt) continue;
        // Klangoption, letzter Platz und Platz 1 samt Prüfsumme wie die SRAM des Originals.
        std::vector<std::uint8_t> want;
        const std::size_t end = kSlotOffset[1];
        if (!evermore::test::read_file(c.dir / "sram.bin", want) || want.size() < end) continue;
        Sram start;
        start.set_sound_option(1);  // der Start setzt Stereo, wenn kein Platz gültig ist ($808B87)
        check(data.sram().bytes == start.bytes, "der Stand beim Start bleibt, wie er war");
        const auto& got = data.card().bytes;
        std::size_t bad = 0, first = 0;
        for (std::size_t i = 1; i < end; ++i)
            if (got[i] != want[i] && bad++ == 0) first = i;
        check(bad == 0, evermore::format("Spielstand wie die SRAM des Originals: {} Byte anders, zuerst bei ${:03X}",
                                         bad, first));
    }
    check(run.halt().empty(), "keine Skript-VM hält an: " + run.halt());
}

}  // namespace

// Der Hinterhalt der Raptoren bis zur Niederlage: Einstieg aus dem Abzug von Prüfpunkt 133, Tasten, Zufall, Wegsuche
// und Durchläufe aus fight/ambush und field/trace-ambush (docs/slice.md, "Der Hinterhalt").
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
        // Verglichen wird je Durchlauf: ein Skriptbefehl, der ein Bild wartet, darf das Bild hinter dem Original
        // liegen.
        const bool reached = run.run_to_field(c.frame, c.frame + kSlack);
        std::printf("     %s: Bild %d, Original %d\n", c.name.c_str(), run.scene().frame(), c.frame);
        if (!reached) {
            check(false, c.name + ": erreicht; " + run.halt());
            break;
        }
        const Result r = compare(run.picture(), c, out_dir);
        // Der letzte liegt mitten im Laden der Karte 81 (schwarzes Bild): Register und CGRAM sind dort im Umbau.
        check(r.counted_pixels == 0 && (!r.memory.counted || c.number == kLoading),
              evermore::format("{:02}-{}: {} Pixel anders;{}", c.number, c.name, r.counted_pixels, r.memory.text));
    }
    check(run.halt().empty(), "keine Skript-VM hält an: " + run.halt());
    check(d.jungle.passes() == kPasses && d.jungle.bad() == 0,
          evermore::format("{} Durchläufe (verlangt {}), davon {} anders; zuerst {}", d.jungle.passes(), kPasses,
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
    // EVERMORE_E2E_OUT: eigener Ordner, wenn mehrere Arbeitsbäume gleichzeitig gegen dieselben Abzüge laufen.
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e");
    Tally tally;
    for (const Checkpoint& c : d.cps) visit(run, d, c, out_dir, tally);
    run.report();
    check(run.halt().empty(), "keine Skript-VM hält an: " + run.halt());
    check_title_phase(run, d.name_wram, data.rom());
    check_dog_name(run, d.name_wram);
    check(run.intro_handed_over(), "Karte 70 bekommt die Übergabe des Vorspanns (Karte, Figuren, Textanzeige)");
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
