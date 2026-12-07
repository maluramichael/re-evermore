// Ringmenü auf dem Feld (scene/field_ring, scene/ring_snes) gegen den Lauf "oracle" aus secret-of-evermore-re
// (tools/field/ring_probe.py): Karte 70 ab dem Abzug am Ende von Bild 20156, die Tasten aus trace.csv, die erste
// Sitzung (Statusring, Bild 20158 bis 20204). Ein Schritt der Engine gehört zu einem Durchgang der Ringschleife des
// Originals; nach der Titelzeile verliert es ein Videobild, das die Engine nicht nachbaut. Verglichen werden je
// Durchgang das Bild, die OAM (der Schatten $7EAC42 des vorigen Durchgangs), Radius und Winkel, der stehende Zähler
// $0B19, dazu CGRAM und VRAM an Bild 20182 und die Klänge. Das Schließen mit Y hat an dieser Stelle keinen Abzug:
// dort zählt, dass Farben, Fenster, Gegner und Zähler zurückkommen, in den Bildern aus docs/ring-menu.md.
//
// Prüfnaht wie tests/test_fight.cpp: die Gegnerlogik fehlt, die Roboter bekommen im Durchlauf 20157 ihre Blöcke aus
// dem Mitschnitt.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "e2e_trace.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "ring_run.h"
#include "script/memory.h"
#include "script/vm.h"
#include "support.h"

using namespace evermore;
using evermore::game::FieldStage;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr int kMap = 70;
constexpr int kStart = 20156;          // Abzug state_20156, Y kommt im nächsten Bild
constexpr int kRequest = 20157;        // Durchlauf, in dem Y den Ring anfordert
constexpr int kOpen = 20158;           // $8EA0B3
constexpr int kLastRingFrame = 20204;  // B bei 20205 verlässt den Ring für eine Seite
constexpr int kDumpFrame = 20182;      // state_20182: Fensterrahmen, Cursor, Name noch im Puffer
constexpr std::size_t kShadow = 0xAC42;
constexpr std::size_t kRadius = 0x0619, kAngle = 0x061B, kRingFigure = 0x143C;
constexpr std::array<std::size_t, 3> kRobots = {0x3E73, 0x3F01, 0x3F8F};
constexpr std::size_t kBlock = 0x8E, kAttributes = 0x0C;

struct RingData {
    test::RingRun run;
    test::Trace trace;
    std::vector<std::uint8_t> wram;
    PpuState base;
    std::filesystem::path dir;
};

bool load_state(const std::filesystem::path& dir, int frame, PpuState& s) {
    const std::string stem = "state_" + std::to_string(frame) + "_";
    std::vector<std::uint8_t> vram, cgram, oam;
    if (!test::read_file(dir / (stem + "vram.bin"), vram) || !test::read_file(dir / (stem + "cgram.bin"), cgram) ||
        !test::read_file(dir / (stem + "oam.bin"), oam) || vram.size() != s.vram.size() || cgram.size() != 512 ||
        oam.size() != s.oam.size())
        return false;
    s.vram = vram;
    for (std::size_t i = 0; i < s.cgram.size(); ++i) s.cgram[i] = peek_u16(cgram, 2 * i);
    std::copy(oam.begin(), oam.end(), s.oam.begin());
    return true;
}

bool load(const std::string& rom_dir, RingData& d) {
    d.dir = test::ring_runs_dir(rom_dir) / "oracle";
    if (!test::require_dump(d.dir / "frames.bin", "Ringlauf")) return false;
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "78-kampf-beginn";
    bool static_frame = false;
    std::string err;
    const bool ok = d.run.load(d.dir) && test::read_trace(d.dir / "oracle" / "trace.csv", d.trace) &&
                    load_oracle_checkpoint(cp.wstring(), d.base, static_frame, err) &&
                    test::read_file(d.dir / ("state_" + std::to_string(kStart) + "_wram.bin"), d.wram) &&
                    d.wram.size() == script::kWramSize && load_state(d.dir, kStart, d.base);
    if (!ok) skip("Ringlauf oder Prüfpunkt 78 nicht lesbar: " + d.dir.string());
    return ok;
}

// Karte 70 ab dem Abzug; die Roboter bekommen im Durchlauf der Anforderung ihre Blöcke aus dem Mitschnitt.
class Run {
public:
    Run(const game::GameData& data, RingData& d) : d_(d), stage_(data, *data.room(kMap), kStart, d.wram, d.base) {
        stage_.set_pass_seam({}, [this](script::Vm& vm) {
            if (now_ != kRequest) return;
            const std::vector<std::uint8_t>& after = d_.run.wram(kRequest);
            for (const std::size_t r : kRobots)
                std::copy_n(after.begin() + static_cast<std::ptrdiff_t>(r), kBlock,
                            vm.mem.begin() + static_cast<std::ptrdiff_t>(r));
        });
    }
    bool playable() const { return stage_.script_map() != nullptr; }
    // Schritt, der zum Bild oracle_frame des Originals gehört.
    void step(int oracle_frame, std::uint16_t held) {
        now_ = oracle_frame;
        stage_.step(held);
    }
    int engine_frame() const { return stage_.frame(); }
    const PpuState& ppu() const { return stage_.ppu(); }
    const ScriptMap& map() const { return *stage_.script_map(); }
    std::uint32_t tick() const { return peek_u32(stage_.wram(), script::kTick); }
    std::uint16_t word(std::size_t at) const { return peek_u16(stage_.wram(), at); }
    std::vector<std::pair<int, int>> sounds;  // (Bild des Originals, Klang)
    void take_sounds() {
        for (const SoundCommand& c : stage_.sounds())
            if (c.frame == stage_.frame() && c.cmd == kSoundSfx) sounds.emplace_back(now_, c.p0);
    }

private:
    RingData& d_;
    int now_ = kStart;
    FieldStage stage_;
};

int different_pixels(const Image& got, const std::vector<std::uint8_t>& rgb) {
    int bad = 0;
    for (int y = 0; y < got.height; ++y)
        for (int x = 0; x < got.width; ++x) {
            const std::size_t at = 3 * static_cast<std::size_t>(y * got.width + x);
            if (at + 2 >= rgb.size()) return -1;
            const std::uint32_t want = (std::uint32_t{rgb[at]} << 16) | (std::uint32_t{rgb[at + 1]} << 8) | rgb[at + 2];
            bad += (got.at(x, y) & 0xFFFFFF) != want;
        }
    return bad;
}

struct Tally {
    int pictures = 0, bad_pictures = 0, oam = 0, bad_oam = 0, states = 0, bad_states = 0;
    std::string first;
    void note(bool ok, int& bad, const std::string& what) {
        if (ok) return;
        ++bad;
        if (first.empty()) first = what;
    }
};

void compare_pass(Tally& t, RingData& d, const Run& run, int f) {
    std::vector<std::uint8_t> shot;
    if (test::read_file(d.dir / ("shot_" + std::to_string(f) + ".rgb"), shot)) {
        ++t.pictures;
        const int bad = different_pixels(render(run.ppu()), shot);
        t.note(bad == 0, t.bad_pictures, std::format("Bild {}: {} Pixel anders", f, bad));
    }
    // Was der vorige Durchgang in den Schatten geschrieben hat, steht jetzt in der OAM.
    if (f > kOpen) {
        ++t.oam;
        const std::vector<std::uint8_t>& want = d.run.wram(f - 1);
        const auto at = static_cast<std::ptrdiff_t>(kShadow);
        t.note(std::equal(run.ppu().oam.begin(), run.ppu().oam.end(), want.begin() + at), t.bad_oam,
               std::format("Bild {}: OAM", f));
    }
    if (f > kLastRingFrame) return;
    ++t.states;
    const menu::Ring& ring = run.map().ring().menu();
    t.note(ring.active() && ring.radius() == d.run.word(f, kRadius) && ring.angle() == d.run.word(f, kAngle) &&
               run.word(kRingFigure) == d.run.word(f, kRingFigure),
           t.bad_states, std::format("Bild {}: Radius, Winkel oder $143C", f));
}

// CGRAM und die vom Ring beschriebenen VRAM-Teile an Bild 20182: BG3-Tilemap, Fensterkacheln, Sprite-Zeichen.
void compare_dump(const RingData& d, const PpuState& got) {
    PpuState want = d.base;
    if (!load_state(d.dir, kDumpFrame, want)) return skip("state_20182 fehlt");
    check(got.cgram == want.cgram, "Bild 20182: CGRAM wie das Original (abgedunkelt, Symbole, graue Gegner)");
    const auto same = [&](std::size_t from, std::size_t to) {
        return std::equal(got.vram.begin() + static_cast<std::ptrdiff_t>(from),
                          got.vram.begin() + static_cast<std::ptrdiff_t>(to),
                          want.vram.begin() + static_cast<std::ptrdiff_t>(from));
    };
    check(same(0x1000, 0x1700), "Bild 20182: BG3-Tilemap mit Titelfenster und Zierrahmen");
    check(same(0x1800, 0x1B80), "Bild 20182: Kacheln des Titelfensters");
    check(same(0xC000, 0x10000), "Bild 20182: Sprite-Zeichen (Cursor und Symbole über den Platzlader)");
}

}  // namespace

EVERMORE_TEST_DATA(ring_on_the_field_matches_recording) {
    auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(std::move(bytes), Sram{});
    Run run(data, d);
    check(run.playable(), "Karte 70 aus dem Abzug ist spielbar");
    if (!run.playable()) return;
    Tally t;
    std::uint32_t standing = 0;
    for (int f = kRequest; f <= kLastRingFrame; ++f) {
        if (f > kOpen && !d.run.steps(f)) continue;  // verlorenes Videobild des Originals
        run.step(f, d.trace.held[f]);
        run.take_sounds();
        if (f == kRequest) standing = run.tick();
        check(run.tick() == standing, std::format("Bild {}: $0B19 steht", f));
        if (f >= kOpen) compare_pass(t, d, run, f);
        if (f == kDumpFrame) compare_dump(d, run.ppu());
    }
    check(t.pictures >= 40 && t.bad_pictures == 0,
          std::format("{} Bilder der Ringsitzung pixelgleich, {} anders {}", t.pictures, t.bad_pictures, t.first));
    check(t.oam >= 40 && t.bad_oam == 0, std::format("OAM in {} Durchgängen, {} anders", t.oam, t.bad_oam));
    check(t.states >= 40 && t.bad_states == 0,
          std::format("Zustand in {} Durchgängen, {} anders", t.states, t.bad_states));
    check(run.sounds == std::vector<std::pair<int, int>>{{kOpen, 0x01}}, "ein Klang $01 beim Öffnen");
}

EVERMORE_TEST_DATA(ring_on_the_field_closes) {
    auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(std::move(bytes), Sram{});
    Run run(data, d);
    if (!run.playable()) return check(false, "Karte 70 aus dem Abzug ist spielbar");
    constexpr int kBack = 20200, kClosed = kBack + 21;  // 21 Bilder Hinausfliegen ($8EB1DA)
    std::uint32_t standing = 0;
    std::uint16_t robot_row = 0;
    for (int f = kRequest; f <= kClosed; ++f) {
        run.step(f, f == kRequest || f == kBack ? static_cast<std::uint16_t>(Pad::Y) : std::uint16_t{0});
        run.take_sounds();
        if (f == kRequest) {
            standing = run.tick();
            robot_row = peek_u16(d.run.wram(kRequest), kRobots[1] + kAttributes);
        }
    }
    check(!run.map().ring().menu().active() && run.tick() == standing && run.word(kRingFigure) == 0,
          "21 Bilder nach Y ist der Ring zu, noch ohne Durchlauf");
    check(run.word(kRobots[1] + kAttributes) == (peek_u16(d.run.wram(kRequest), kRobots[1] + 0x74) & 0x0E) &&
              robot_row != 8,
          "die Gegner tragen wieder ihre eigene Palettenzeile");
    check(run.sounds == std::vector<std::pair<int, int>>{{kOpen, 0x01}, {kBack, 0x02}}, "Klänge $01 und $02");
    run.step(kClosed + 1, 0);
    check(run.tick() == standing + 1, "der nächste Durchlauf läuft");
    // $90D043 lädt die Grundfarben der Karte, die Farbzyklen drehen erst wieder mit den Durchläufen.
    const auto& base = run.map().field().palette;
    check(std::equal(base.begin() + 0x11, base.begin() + 0x80, run.ppu().cgram.begin() + 0x11),
          "Kartenfarben ein Bild nach dem Schließen zurück");
    const std::size_t title_row = 0x1000 + 2 * (2 * 32 + 2);
    check(peek_u16(run.ppu().vram, title_row) != 0x03FF, "das Titelfenster steht in diesem Bild noch");
    run.step(kClosed + 2, 0);
    check(peek_u16(run.ppu().vram, title_row) == 0x03FF, "und ist im Bild danach weg");
}
