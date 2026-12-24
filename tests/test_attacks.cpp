// Die Angriffe im Dschungel gegen Mitschnitte des Originals: Pflanze ($8FD6A5), Flieger ($8FD4A5) und Hund ($8FD07F),
// Durchlauf für Durchlauf mit allen Figuren der Kette, den Geschossplätzen, Erfahrung, Geld und den Klängen. Das
// geworfene Geschoss ($90DEBF) ist der Stock, den der Junge im Orakellauf wirft (tests/test_e2e.cpp).
//
// Mitschnitte (EVERMORE_ATTACKS, sonst <rom-ordner>/../attacks), erzeugt im Ordner secret-of-evermore-re mit
//   uv run python <re-evermore>/tools/oracle/death_probe.py <re-evermore>/.local/attacks/<name>
//     <re-evermore>/.local/oracle 123-dschungel-schritte-2 <Endbild> DTH_STATE=27340 DTH_...
//   plant   28700, ohne weitere Angaben: der Junge steht neben der Pflanze, der Hund greift sie an und besiegt sie
//   flyers  28500 DTH_POKE=27345:40C5:1F8,27345:40C7:3C8,27345:40EB:0,27345:3E8D:228,27345:3E8F:398,27345:3EB3:0,
//           27345:4EB3:63,27345:4F61:63
//           zwei Flieger ohne Leine neben den Jungen gesetzt, Junge und Hund mit 99 KP
// Die Pokes macht der Test an derselben Stelle (vor den Figuren des Durchlaufs nach ihrem Bild).
#include <array>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "core/format.h"
#include "re/filesystem.h"

#include "check.h"
#include "core/bytes.h"
#include "game/game_data.h"
#include "gfx/png.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "probe_run.h"
#include "scene/effects.h"
#include "script/memory.h"
#include "script/text_box.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr int kJungle = 56, kEntry = 27340;
constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;
constexpr std::uint16_t kPlant = 0x41C7, kFlyerA = 0x40AB, kFlyerB = 0x3E73;
constexpr std::size_t kChain = 0x3DDF, kNext = 0x5E, kHp = 0x2A, kState = 0x78, kFigureBytes = 0x8E;
// +$84: Sortierschlüssel der Anzeigeliste ($8FC708), gehört der Ausgabe (docs/plan.md, S10).
constexpr std::size_t kSortKey = 0x84;
constexpr std::uint16_t kAttacking = 7;  // +$78
// Erfahrung ($0A49, 32 Bit) und Geld ($0AC6).
constexpr std::array<std::size_t, 3> kRewards = {0x0A49, 0x0A4B, 0x0AC6};

// Was der Mitschnitt zeigen muss, damit er den Angriff belegt: so viele Angriffe beginnen je Angreifer, so oft sinken
// KP, so viele Durchläufe werden verglichen.
struct Case {
    std::string name;
    std::vector<test::Poke> pokes;
    int passes, plant, flyers, dog, hits;
};

std::vector<std::uint16_t> chain(Bytes wram) {
    std::vector<std::uint16_t> out;
    for (std::uint16_t e = peek_u16(wram, kChain); e != 0 && out.size() < 40; e = peek_u16(wram, e + kNext))
        out.push_back(e);
    return out;
}

struct Tally {
    int bad = 0, seen = 0;
    std::uint16_t tick = 0;  // erste Abweichung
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
        note("Zeichenkette", run, chain(got) == chain(*want) ? 0 : 1, 0);
        for (const std::uint16_t e : chain(*want))
            for (std::size_t f = 0; f < kFigureBytes; f += 2)
                if (f != kSortKey)
                    note(evermore::format("Figur ${:04X} +${:02X}", e, f), run, peek_u16(got, e + f),
                         peek_u16(*want, e + f));
        for (std::size_t slot = effect_list::kFirst; slot < effect_list::kEnd; slot += effect_list::kSize)
            note("Geschossplatz belegt", run, peek_u16(got, slot + 0x10), peek_u16(*want, slot + 0x10));
        for (const std::size_t at : kRewards)
            note(evermore::format("${:04X}", at), run, peek_u16(got, at), peek_u16(*want, at));
        events(*want);
    }
    // Angriffe und Treffer, wie sie im Mitschnitt stehen.
    void events(const std::vector<std::uint8_t>& want) {
        for (const std::uint16_t e : {kPlant, kFlyerA, kFlyerB, kDog, kBoy}) {
            const std::uint16_t state = peek_u16(want, e + kState), hp = peek_u16(want, e + kHp);
            if (seen_.count(e) != 0) {
                if (e != kBoy && state == kAttacking && seen_[e].first != kAttacking) ++attacks_[e];
                if (hp < seen_[e].second) ++hits_;
            }
            seen_[e] = {state, hp};
        }
    }
    void report(const Case& c) {
        check(passes_ == c.passes && missing_ == 0,
              evermore::format("{}: {} Durchläufe verglichen (erwartet {}), {} ohne Abzug", c.name, passes_, c.passes,
                               missing_));
        const int flyers = attacks_[kFlyerA] + attacks_[kFlyerB];
        check(attacks_[kPlant] == c.plant && flyers == c.flyers && attacks_[kDog] == c.dog && hits_ == c.hits,
              evermore::format("{}: Angriffe Pflanze {}, Flieger {}, Hund {}, Treffer {} (erwartet {}, {}, {}, {})",
                               c.name, attacks_[kPlant], flyers, attacks_[kDog], hits_, c.plant, c.flyers, c.dog,
                               c.hits));
        int bad = 0, values = 0, shown = 0;
        // Die abweichenden Felder in der Reihenfolge, in der sie zuerst abweichen.
        std::multimap<std::uint16_t, std::string> differ;
        for (const auto& kv : fields_) {
            const auto& name = kv.first;
            const auto& t = kv.second;
            bad += t.bad;
            values += t.seen;
            if (t.bad)
                differ.emplace(t.tick,
                               evermore::format("{}: {} von {} gleich, {}", name, t.seen - t.bad, t.seen, t.first));
        }
        for (const auto& kv : differ) {
            const auto& tick = kv.first;
            const auto& text = kv.second;
            if (++shown <= 20) check(false, text);
        }
        check(bad == 0 && values > 0,
              evermore::format("{}: {} von {} Werten gleich dem Original", c.name, values - bad, values));
    }

private:
    void note(const std::string& name, const test::ProbeRun& run, unsigned got, unsigned want) {
        Tally& t = fields_[name];
        ++t.seen;
        if (got != want && !t.bad++) {
            t.tick = run.tick();
            t.first = evermore::format("zuerst Takt {:04X}: {:X} statt {:X}", run.tick(), got, want);
        }
    }
    std::map<std::string, Tally> fields_;
    std::map<std::uint16_t, std::pair<std::uint16_t, std::uint16_t>> seen_;  // Figur -> +$78, KP
    std::map<std::uint16_t, int> attacks_;
    int passes_ = 0, missing_ = 0, hits_ = 0;
};

// Klänge $04 des Mitschnitts nach dem Einstieg bis Bild last, in ihrer Reihenfolge.
std::vector<int> recorded_sounds(const re::fs::path& path, int last) {
    std::vector<int> out;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string pc, cmd, p0;
        s >> frame >> pc >> cmd >> p0;
        if (frame > kEntry && frame <= last && cmd == "04")
            out.push_back(static_cast<int>(std::stoul(p0, nullptr, 16)));
    }
    return out;
}

void run_case(const std::string& rom_dir, const Case& c) {
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("keine Europa-ROM unter " + rom_dir);
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_ATTACKS", "attacks") / c.name;
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "123-dschungel-schritte-2";
    test::Recording rec;
    PpuState base;
    bool static_frame = false;
    std::string err;
    std::vector<std::uint8_t> wram;
    if (!rec.load(dir) || !load_oracle_checkpoint(cp.wstring(), base, static_frame, err) ||
        !test::load_recorded_state(dir, kEntry, base) ||
        !test::read_file(dir / evermore::format("state_{}_wram.bin", kEntry), wram) || wram.size() != script::kWramSize)
        return skip("Angriffs-Mitschnitt fehlt unter " + dir.string() + " (Kopf von tests/test_attacks.cpp)");
    if (rec.search.empty()) return check(false, "search.txt fehlt unter " + dir.string());
    const game::GameData data(std::move(rom), Sram{});
    test::ProbeRun run(data, rec, kJungle, kEntry, c.pokes, wram, base);
    if (!run.playable()) return check(false, "Spiel auf Karte 56 ab Bild 27340");
    Compare compare;
    std::vector<int> sounds;
    std::size_t heard = run.stage().sounds().size();
    const std::uint16_t end = rec.tick_of.rbegin()->second;
    // Der letzte Durchlauf des Mitschnitts kann unvollständig sein.
    while (run.tick() + 1 < end) {
        run.step(run.keys());
        const evermore::span<const SoundCommand> all = run.stage().sounds();
        for (; heard < all.size(); ++heard)
            if (all[heard].cmd == 0x04) sounds.push_back(all[heard].p0);
        compare.add(run);
        if (!run.stage().report().halt.empty()) break;
    }
    check(run.stage().report().halt.empty(), "keine Skript-VM hält an: " + run.stage().report().halt);
    for (const std::string& gap : run.stage().actors()->gaps()) check(false, "nicht nachgebaut: " + gap);
    compare.report(c);
    const auto last = rec.last.find(run.tick());
    const std::vector<int> want = recorded_sounds(dir / "snd.txt", last == rec.last.end() ? kEntry : last->second);
    check(!sounds.empty() && sounds == want,
          evermore::format("{}: {} Klänge wie snd.txt ({} im Original)", c.name, sounds.size(), want.size()));
}

}  // namespace

EVERMORE_TEST_DATA(attacks_of_plant_and_dog_match_recording) {
    run_case(rom_dir, {"plant", {}, 1359, 2, 0, 3, 4});
}

EVERMORE_TEST_DATA(attacks_of_flyers_match_recording) {
    const auto at = [](std::size_t address, std::uint16_t value) { return test::Poke{27345, address, value, false}; };
    run_case(rom_dir, {"flyers",
                       {at(0x40C5, 0x1F8), at(0x40C7, 0x3C8), at(0x40EB, 0), at(0x3E8D, 0x228), at(0x3E8F, 0x398),
                        at(0x3EB3, 0), at(0x4EB3, 99), at(0x4F61, 99)},
                       1159,
                       2,
                       4,
                       5,
                       8});
}

// The dog defeats the plant of the first recording with its practice ($0B07) one hit short of a level: $8F9787 raises
// the charge limit and the message comes up at the bottom of the screen, is on screen for 120 passes and goes again.
// The recording has no level, so this is only compared with the code ($8F97A9, tests/test_built_message.cpp).
// EVERMORE_ATTACKS_PNG=<file> saves the picture with the message.
EVERMORE_TEST_DATA(attacks_dog_level_shows_message) {
    constexpr std::size_t kDogPractice = script::kDogPractice, kDogChargeCap = 0x0A9C, kTimer = script::kMessageTimer;
    constexpr std::size_t kWindowState = script::kTextWindows + script::kTextState;
    // BG3 rows of the window (row $14, two high) in VRAM, like tests/test_ring_field.cpp.
    static constexpr std::size_t kRows = 0x1000 + 64 * 20, kRowsEnd = kRows + 128;
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_ATTACKS", "attacks") / "plant";
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "123-dschungel-schritte-2";
    test::Recording rec;
    PpuState base;
    bool static_frame = false;
    std::string err;
    std::vector<std::uint8_t> wram;
    if (!rec.load(dir) || !load_oracle_checkpoint(cp.wstring(), base, static_frame, err) ||
        !test::load_recorded_state(dir, kEntry, base) ||
        !test::read_file(dir / evermore::format("state_{}_wram.bin", kEntry), wram) || wram.size() != script::kWramSize)
        return skip("recording missing in " + dir.string() + " (top of tests/test_attacks.cpp)");
    write_u16(wram, kDogPractice, 0x01FE);
    const game::GameData data(std::move(rom), Sram{});
    test::ProbeRun run(data, rec, kJungle, kEntry, {}, wram, base);
    if (!run.playable()) return check(false, "map 56 playable from frame 27340");
    // Entries of the 30 columns of the window that are not the empty tile (its number, $8CB1AC).
    const auto used = [&run] {
        int n = 0;
        for (std::size_t at = kRows + 2; at < kRowsEnd; at += 2)
            n += (peek_u16(run.stage().ppu().vram, at) & 0x03FF) != 0x03FF;
        return n;
    };
    int shown = 0;
    std::string text;
    const int before = used();
    bool visible = false, gone = false;
    while (run.tick() + 1 < rec.tick_of.rbegin()->second && !gone) {
        run.step(run.keys());
        const Bytes m = run.wram();
        if (peek_u16(m, kTimer) != 0 && (peek_u16(m, kWindowState) & 2) != 0) {
            if (shown == 0)
                for (std::size_t at = peek_u16(m, script::kMessageQueue); m[at] != 0; ++at)
                    text += static_cast<char>(m[at]);
            visible |= used() > 0;
            const char* png = std::getenv("EVERMORE_ATTACKS_PNG");
            if (png && ++shown == 60)
                save_png(render(run.stage().ppu()), re::fs::path(png).wstring());
            else if (!png)
                ++shown;
        } else {
            gone = shown > 0;
        }
    }
    check(peek_u16(run.wram(), kDogPractice) == 0x0200 && peek_u16(run.wram(), kDogChargeCap) == 0x0800,
          evermore::format("practice {:04X}, charge limit {:04X}", peek_u16(run.wram(), kDogPractice),
                           peek_u16(run.wram(), kDogChargeCap)));
    check(text == "Dog attack now level 2" && visible, "message on screen: \"" + text + "\"");
    // The tilemap of the closed window reaches the VRAM with one of the next frames.
    int upload = 0;
    for (; used() > 0 && upload < 5; ++upload) run.step(run.keys());
    check(before == 0 && gone && used() == 0 && upload <= 2,
          evermore::format("gone after {} passes, cleared {} later", shown, upload));
    check(shown >= 118 && shown <= 121, evermore::format("120 passes on screen: {}", shown));
    for (const std::string& gap : run.stage().actors()->gaps()) check(false, "not rebuilt: " + gap);
}
