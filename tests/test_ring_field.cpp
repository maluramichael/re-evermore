// Ringmenü auf dem Feld (scene/field_ring, scene/ring_snes) gegen den Lauf "oracle" aus secret-of-evermore-re
// (tools/field/ring_probe.py): Karte 70 ab dem Abzug am Ende von Bild 20156, die Tasten aus trace.csv, die erste
// Sitzung (Statusring, Bild 20158 bis 20204). Ein Schritt der Engine gehört zu einem Durchgang der Ringschleife des
// Originals; nach der Titelzeile verliert es ein Videobild, das die Engine nicht nachbaut. Verglichen werden je
// Durchgang das Bild, die OAM (der Schatten $7EAC42 des vorigen Durchgangs), Radius und Winkel, der stehende Zähler
// $0B19, dazu CGRAM und VRAM an Bild 20182 und die Klänge. Das Schließen mit Y hat an dieser Stelle keinen Abzug:
// dort zählt, dass Farben, Fenster, Gegner und Zähler zurückkommen, in den Bildern aus docs/ring-menu.md.
//
// Dazu: Y während einer Meldung ($8CC906, $8CC920), die gemerkte Ringart (+$90) und die Reihenfolge der beiden
// Anforderungen ($8EE4D9).
//
// Prüfnaht wie im Ablauftest: vor den Figuren der Zufall des Originals aus trace.csv. Die Roboter führt die Engine
// selbst.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "core/bytes.h"
#include "e2e_trace.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "ring_run.h"
#include "scene/actors.h"
#include "scene/charge_glow.h"
#include "scene/field_ring.h"
#include "scene/formula.h"
#include "scene/party_cheats.h"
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
constexpr std::size_t kRobot = 0x3F01, kAttributes = 0x0C, kPalette = 0x74;
// Meldungen: Warteschlange $0DFD, Ende $0B31, Restdauer $0B2B; Text 3004 ist eine Meldung der Skripte.
constexpr std::size_t kMessageQueue = 0x0DFD, kMessageTail = 0x0B31, kMessageTimer = 0x0B2B;
constexpr std::uint16_t kMessageText = 3004, kHeld = 0x8000;
// BG3-Zeilen 19 bis 22 (Meldung mit Rand) und ihre Kacheln.
constexpr std::size_t kMessageRows = 0x1000 + 64 * 19, kMessageRowsEnd = 0x1000 + 64 * 23;
constexpr std::size_t kWindowTiles = 0x1800, kWindowTilesEnd = 0x1800 + 30 * 2 * 16;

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

// Karte 70 ab dem Abzug.
class Run {
public:
    Run(const game::GameData& data, RingData& d) : d_(d), stage_(data, *data.room(kMap), kStart, d.wram, d.base) {
        stage_.set_pass_seam([this](script::Vm& vm) {
            if (const test::Trace::Row* row = d_.trace.row(now_ - 1); row && row->rng != 0)
                test::set_trace_rng(vm, row->rng);
            if (now_ != kRequest || message_ == 0) return;
            vm.w16(kMessageQueue, message_);
            vm.w16(kMessageTail, 3);
        });
    }
    // Stellt im Durchlauf der Anforderung eine Meldung in die Warteschlange.
    void queue_message(std::uint16_t text) { message_ = text; }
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
    std::uint16_t message_ = 0;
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
        t.note(bad == 0, t.bad_pictures, evermore::format("Bild {}: {} Pixel anders", f, bad));
    }
    // Was der vorige Durchgang in den Schatten geschrieben hat, steht jetzt in der OAM.
    if (f > kOpen) {
        ++t.oam;
        const std::vector<std::uint8_t>& want = d.run.wram(f - 1);
        const auto at = static_cast<std::ptrdiff_t>(kShadow);
        t.note(std::equal(run.ppu().oam.begin(), run.ppu().oam.end(), want.begin() + at), t.bad_oam,
               evermore::format("Bild {}: OAM", f));
    }
    if (f > kLastRingFrame) return;
    ++t.states;
    const menu::Ring& ring = run.map().ring()->menu();
    t.note(ring.active() && ring.radius() == d.run.word(f, kRadius) && ring.angle() == d.run.word(f, kAngle) &&
               run.word(kRingFigure) == d.run.word(f, kRingFigure),
           t.bad_states, evermore::format("Bild {}: Radius, Winkel oder $143C", f));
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
        check(run.tick() == standing, evermore::format("Bild {}: $0B19 steht", f));
        if (f >= kOpen) compare_pass(t, d, run, f);
        if (f == kDumpFrame) compare_dump(d, run.ppu());
    }
    check(t.pictures >= 40 && t.bad_pictures == 0,
          evermore::format("{} Bilder der Ringsitzung pixelgleich, {} anders {}", t.pictures, t.bad_pictures, t.first));
    check(t.oam >= 40 && t.bad_oam == 0, evermore::format("OAM in {} Durchgängen, {} anders", t.oam, t.bad_oam));
    check(t.states >= 40 && t.bad_states == 0,
          evermore::format("Zustand in {} Durchgängen, {} anders", t.states, t.bad_states));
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
            robot_row = peek_u16(d.run.wram(kRequest), kRobot + kAttributes);
        }
    }
    check(!run.map().ring()->menu().active() && run.tick() == standing && run.word(kRingFigure) == 0,
          "21 Bilder nach Y ist der Ring zu, noch ohne Durchlauf");
    check(
        run.word(kRobot + kAttributes) == (peek_u16(d.run.wram(kRequest), kRobot + kPalette) & 0x0E) && robot_row != 8,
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

namespace {

std::vector<std::uint8_t> part(const std::vector<std::uint8_t>& v, std::size_t from, std::size_t to) {
    return {v.begin() + static_cast<std::ptrdiff_t>(from), v.begin() + static_cast<std::ptrdiff_t>(to)};
}

bool blank_rows(const PpuState& s) {
    for (std::size_t at = kMessageRows; at < kMessageRowsEnd; at += 2)
        if (peek_u16(s.vram, at) != 0x03FF) return false;
    return true;
}

}  // namespace

EVERMORE_TEST_DATA(ring_on_the_field_holds_messages) {
    auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(std::move(bytes), Sram{});
    Run run(data, d);
    if (!run.playable()) return check(false, "Karte 70 aus dem Abzug ist spielbar");
    run.queue_message(kMessageText);
    constexpr int kAsk = 20162, kBack = 20200, kClosed = kBack + 22;
    constexpr auto kY = static_cast<std::uint16_t>(Pad::Y);
    for (int f = kRequest; f <= kAsk; ++f) run.step(f, f == kAsk ? kY : std::uint16_t{0});
    const PpuState before = run.ppu();
    const std::uint16_t timer = run.word(kMessageTimer);
    const std::uint32_t standing = run.tick();
    check(timer > 0 && timer < kHeld && !blank_rows(before), "die Meldung steht, als Y kommt");
    run.step(kAsk + 1, 0);
    check(!run.map().ring()->menu().active() && run.map().in_ring() && run.tick() == standing,
          "ein Bild Warten, solange die Meldung zugeht");
    run.step(kAsk + 2, 0);
    check(run.map().ring()->menu().active() && run.word(kMessageTimer) == (timer | kHeld),
          "dann öffnet der Ring, die Meldung ist angehalten (Bit 15)");
    run.step(kAsk + 3, 0);
    check(blank_rows(run.ppu()), "die Meldung ist aus dem Bild");
    for (int f = kAsk + 4; f < kClosed; ++f) run.step(f, f == kBack ? kY : std::uint16_t{0});
    check(!run.map().ring()->menu().active() && run.tick() == standing, "der Ring ist zu");
    run.step(kClosed, 0);
    check(run.word(kMessageTimer) < kHeld && run.word(kMessageTimer) > 0, "die Meldung läuft weiter");
    run.step(kClosed + 1, 0);
    check(part(run.ppu().vram, kMessageRows, kMessageRowsEnd) == part(before.vram, kMessageRows, kMessageRowsEnd),
          "ihr Fenster steht wieder in der Tilemap");
    check(part(run.ppu().vram, kWindowTiles, kWindowTilesEnd) == part(before.vram, kWindowTiles, kWindowTilesEnd),
          "mit ihren Kacheln statt der Titelzeile");
}

EVERMORE_TEST_DATA(ring_on_the_field_remembers_its_ring) {
    auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    RingData d;
    if (!load(rom_dir, d)) return;
    // +$90 des Jungen: Platz 2 im Stapel (Waffenring), wie nach einem früheren Schließen.
    write_u16(d.wram, 0x4E89 + 0x90, 4);
    const game::GameData data(std::move(bytes), Sram{});
    Run run(data, d);
    if (!run.playable()) return check(false, "Karte 70 aus dem Abzug ist spielbar");
    run.step(kRequest, static_cast<std::uint16_t>(Pad::Y));
    run.step(kOpen, 0);
    check(run.map().ring()->menu().active() && run.map().ring()->menu().kind() == menu::RingKind::Weapons,
          "der Ring öffnet mit der gemerkten Ringart");
}

namespace {

// Helligkeiten ohne Wiederholungen: wie lange das Original im Schwarzen rechnet und wo ihm beim Einblenden ein Bild
// fehlt, baut die Engine nicht nach, die Stufen und ihre Reihenfolge schon.
void note_brightness(std::vector<int>& steps, int value) {
    if (steps.empty() || steps.back() != value) steps.push_back(value);
}

// Abweichungen zweier Folgen als Text; leer, wenn gleich.
template <typename Sequence>
std::string differences(const Sequence& got, const Sequence& want) {
    std::string out;
    int bad = 0;
    for (std::size_t i = 0; i < got.size() && i < want.size(); ++i) {
        if (got[i] == want[i]) continue;
        if (++bad <= 6) out += evermore::format(" ${:04X}={:X}/{:X}", i, got[i], want[i]);
    }
    return bad ? evermore::format("{} anders:{}", bad, out) : std::string();
}

void compare_state(const RingData& d, int frame, const PpuState& got, const std::string& what) {
    PpuState want = d.base;
    if (!load_state(d.dir, frame, want)) return skip("state_" + std::to_string(frame) + " fehlt");
    const auto report = [&](const char* memory, const std::string& diff) {
        check(diff.empty(), evermore::format("{}: {} wie state_{} {}", what, memory, frame, diff));
    };
    report("VRAM", differences(got.vram, want.vram));
    report("CGRAM", differences(got.cgram, want.cgram));
    report("OAM", differences(got.oam, want.oam));
}

}  // namespace

// Erste Seite (Player Status) und Rückweg: B in Bild 20205, Y in Bild 20269. Die Engine braucht im Schwarzen weniger
// Bilder als das Original; verglichen wird das Feld nach gleich vielen Durchläufen (state_20318). Die stehenden
// Seiten selbst prüft der Ablauftest (Prüfpunkte 80 bis 90).
EVERMORE_TEST_DATA(ring_page_and_way_back_match_recording) {
    auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(std::move(bytes), Sram{});
    Run run(data, d);
    if (!run.playable()) return check(false, "Karte 70 aus dem Abzug ist spielbar");
    constexpr int kPageKey = 20205, kLeaveKey = 20269, kFieldAgain = 20318;
    constexpr std::uint32_t kPassesAgain = 16;  // Durchläufe von 20302 bis 20318, ohne den verlorenen
    std::uint32_t standing = 0;
    std::vector<int> engine, original;
    int f = kRequest;
    for (; f <= kFieldAgain; ++f) {
        if (f > kOpen && f < kPageKey && !d.run.steps(f)) continue;
        // Nach der Rückkehr keine Tasten mehr: die Engine ist früher zurück als das Original, dessen nächstes Y
        // beim Einblenden verloren geht ($8EA091).
        run.step(f, f <= kLeaveKey + 1 ? d.trace.held[f] : std::uint16_t{0});
        if (f == kRequest) standing = run.tick();
        if (f >= kPageKey) note_brightness(engine, run.ppu().regs.inidisp);
        if (f > kLeaveKey && run.tick() >= standing + kPassesAgain) break;
    }
    check(run.tick() == standing + kPassesAgain, evermore::format("zurück auf dem Feld bis Bild {}", f));
    compare_state(d, kFieldAgain, run.ppu(), "zurück auf dem Feld");
    for (int frame = kPageKey; frame <= kFieldAgain; ++frame)
        if (const test::Trace::Row* row = d.trace.row(frame)) note_brightness(original, row->inidisp);
    check(engine == original,
          evermore::format("Blenden in {} Stufen wie das Original ({})", engine.size(), original.size()));
}

EVERMORE_TEST(ring_requests_are_taken_one_at_a_time) {
    std::vector<std::uint8_t> wram(script::kWramSize, 0);
    wram[script::kBrightness] = 0x0F;
    FieldRing::request(wram, 0x4F37);
    FieldRing::request(wram, 0x4E89);
    check(FieldRing::take_request(wram) == menu::RingOwner::Boy && FieldRing::requested(wram),
          "erst der Junge, die Anforderung des Hundes bleibt");
    check(FieldRing::take_request(wram) == menu::RingOwner::Dog && !FieldRing::requested(wram), "dann der Hund");
    FieldRing::request(wram, 0x4E89);
    wram[script::kBrightness] = 0x07;
    check(!FieldRing::take_request(wram) && !FieldRing::requested(wram), "im Dunkeln ist die Taste verloren");
}

namespace {

// The buy or sell ring of a shop without a map: the shop list and the money in an empty memory, one step per video
// frame.
struct ShopRing {
    struct Offer {
        std::uint16_t kinds, price;
        std::uint8_t item;
    };
    static constexpr std::uint16_t kKeeper = actors::kNpcFirst;
    std::vector<std::uint8_t> wram = std::vector<std::uint8_t>(script::kWramSize);
    int sounds = 0;  // sounds $43 of a purchase or sale
    bool sell = false;
    FieldRing ring;

    ShopRing(const menu::RingRom& tables, Bytes rom, const Offer& offer, std::uint32_t money) : ring(tables, rom) {
        wram[script::kShopItems] = offer.item;
        wram[script::kShopItems + 1] = 0xFF;
        write_u16(wram, script::kShopPrices, offer.price);
        write_u16(wram, script::kShopKinds, offer.kinds);
        write_u24(wram, script::kMoney, money);
        write_u16(wram, kKeeper + 0x1A, 100);
        write_u16(wram, kKeeper + 0x1C, 80);
    }
    void open(bool selling = false) {
        sell = selling;
        ring.open_shop(wram, kKeeper, sell);
        for (int i = 0; i < 30; ++i) step(0);  // flies in, then writes the title
    }
    void tap(Pad key) {
        step(static_cast<std::uint16_t>(key));
        for (int i = 0; i < 3; ++i) step(0);
    }
    void buy() {
        tap(Pad::B);
        tap(Pad::B);
    }
    bool is_open() const { return ring.active(); }
    const menu::Ring& menu() const { return ring.menu(); }
    std::uint32_t money() const { return peek_u24(wram, script::kMoney); }
    int result() const { return FieldRing::shop_result(wram, sell); }
    void step(std::uint16_t held) { sounds += ring.step(wram, held).sound == 0x43; }
};

constexpr std::uint16_t kItemShop = 2, kGearShop = 4, kIngredientShop = 8;

void check_purchase(const menu::RingRom& tables, Bytes rom) {
    ShopRing shop(tables, rom, {kItemShop, 15, 0}, 0x10005);
    const std::uint8_t& petals = shop.wram[menu::kItemCounts];
    shop.open();
    check(shop.is_open() && shop.menu().center().x == 100 && shop.menu().center().y == 80 - 13 &&
              peek_u16(shop.wram, kRingFigure) == ShopRing::kKeeper,
          "the ring stands around the shopkeeper, the camera follows");
    shop.tap(Pad::X);
    shop.tap(Pad::Down);
    shop.tap(Pad::B);
    check(shop.is_open() && shop.menu().marked() == 0 && shop.money() == 0x10005 && petals == 0,
          "the first B only marks");
    shop.tap(Pad::Y);
    check(shop.is_open() && !shop.menu().marked(), "Y takes the mark back");
    shop.buy();
    check(shop.money() == 0x0FFF6 && petals == 1 && shop.sounds == 1, "two B buy one: 24 bits of money, sound $43");
    check(shop.is_open() && !shop.menu().marked(), "the ring stays open, the next purchase takes two B again");
    shop.tap(Pad::Y);
    for (int i = 0; i < 25; ++i) shop.tap(Pad::A);
    check(!shop.is_open() && shop.result() == 0, "closed with Y: 0, also after a purchase");
}

struct Refusal {
    const char* what;
    std::uint16_t kinds;
    std::uint8_t item, owned;
    std::uint32_t money;
    std::size_t count_at;
    int bought, result;  // pieces after the first try, value of the expression
};

void check_refusals(const menu::RingRom& tables, Bytes rom) {
    constexpr std::uint16_t kPrice = 100;
    const Refusal cases[] = {
        {"one talon too few", kItemShop, 0, 0, 99, menu::kItemCounts, 0, 2},
        {"exactly enough", kItemShop, 0, 0, 100, menu::kItemCounts, 1, 0},
        {"the sixth item", kItemShop, 0, 5, 500, menu::kItemCounts, 1, 0},
        {"a seventh item", kItemShop, 0, 6, 500, menu::kItemCounts, 0, 1},
        {"no money and no room", kItemShop, 0, 6, 99, menu::kItemCounts, 0, 2},
        {"the second gear", kGearShop, 4, 1, 500, menu::kGearCounts + 1, 1, 0},
        {"a seventh piece of gear", kGearShop, 4, 6, 500, menu::kGearCounts + 1, 0, 1},
        {"94 of an ingredient", kIngredientShop, 1, 94, 500, menu::kIngredients + 1, 5, 0},
        {"95 of an ingredient", kIngredientShop, 1, 95, 500, menu::kIngredients + 1, 0, 1},
    };
    for (const Refusal& c : cases) {
        ShopRing shop(tables, rom, {c.kinds, kPrice, c.item}, c.money);
        shop.wram[c.count_at] = c.owned;
        write_u16(shop.wram, 0x05A9, 0x8030);  // an earlier refusal; bit 15 is left by a normal ring
        shop.open();
        shop.buy();
        const std::uint32_t left = c.money - (c.bought != 0 ? kPrice : 0u);
        check(shop.wram[c.count_at] == c.owned + c.bought && shop.money() == left && shop.sounds == (c.bought != 0),
              evermore::format("{}: {} bought, money {}", c.what, c.bought, shop.money()));
        check(shop.is_open() == (c.result == 0) && shop.result() == c.result,
              evermore::format("{}: value {}", c.what, shop.result()));
    }
}

// docs/slice/laden.md, "Selling": one piece per second B, the list built anew after the last one of a kind, the ring
// closed after the last piece of all.
void check_sale(const menu::RingRom& tables, Bytes rom) {
    ShopRing shop(tables, rom, {kItemShop, 15, 0}, 5);
    std::uint8_t* items = &shop.wram[menu::kItemCounts];
    items[0] = 2;  // Petals, the shop sells them for 15
    items[1] = 1;  // Nectar, it does not
    shop.open(true);
    check(shop.is_open() && shop.menu().kind() == menu::RingKind::SellItems && shop.menu().list().count == 2,
          "the sell ring lists what the player owns");
    shop.tap(Pad::B);
    check(shop.money() == 5 && items[0] == 2, "the first B only marks");
    shop.tap(Pad::B);
    check(shop.money() == 12 && items[0] == 1 && shop.sounds == 1, "the second B sells one for half the price");
    check(shop.is_open() && shop.menu().list().count == 2, "a piece left: the list stays");
    check(shop.menu().list().selected == 0, "still on the Petals");
    shop.buy();
    check(items[0] == 0 && shop.money() == 19 && shop.sounds == 2, "the last Petal sold");
    check(shop.is_open() && shop.menu().list().count == 1 && shop.menu().list().selected == 0,
          "the list is built anew without them, on its first place");
    for (int i = 0; i < 10; ++i) shop.step(0);  // until the reloaded ring takes keys again
    shop.buy();
    const std::uint32_t nectar = tables.item_price(1);
    check(items[1] == 0 && shop.money() == 19 + nectar && shop.sounds == 3,
          evermore::format("the Nectar sold for {} from the table", nectar));
    check(!shop.is_open() && shop.result() == 1, "nothing left: the ring closes at once, value 1");

    ShopRing empty(tables, rom, {kItemShop, 15, 0}, 5);
    empty.open(true);
    check(!empty.is_open() && empty.result() == 2, "nothing to sell: no ring, value 2");
    ShopRing mixed(tables, rom, {kItemShop | kGearShop, 15, 0}, 5);
    mixed.wram[menu::kItemCounts] = 1;
    mixed.open(true);
    check(!mixed.is_open() && mixed.result() == 0, "a list of two kinds has no sell ring");
}

// A worn piece of gear is sold only when there is a spare one (run B with a worn Grass Vest).
void check_worn_gear(const menu::RingRom& tables, Bytes rom) {
    constexpr std::uint16_t kVest = 2;
    ShopRing shop(tables, rom, {kGearShop, 120, kVest}, 0);
    std::uint8_t& vests = shop.wram[menu::kGearCounts];
    vests = 2;
    write_u16(shop.wram, menu::kGearAddress[0], tables.gear_record(kVest));
    shop.open(true);
    check(shop.is_open() && shop.menu().kind() == menu::RingKind::SellGear, "a gear shop buys gear");
    shop.buy();
    check(vests == 1 && shop.money() == 60 && shop.is_open(), "the spare vest sold for half of 120");
    shop.buy();
    check(vests == 1 && shop.money() == 60 && shop.sounds == 1, "the worn one is kept");
    check(!shop.is_open() && shop.result() == 3, "and the ring closes at once, value 3");
}

}  // namespace

EVERMORE_TEST_DATA(ring_of_a_shop_buys_from_the_player) {
    const auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("Europa-ROM nicht lesbar");
    const menu::RingRom tables(rom);
    check_sale(tables, rom);
    check_worn_gear(tables, rom);
}

EVERMORE_TEST_DATA(ring_of_a_shop_sells_to_the_player) {
    const auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("Europa-ROM nicht lesbar");
    const menu::RingRom tables(rom);
    check_purchase(tables, rom);
    check_refusals(tables, rom);
    ShopRing mixed(tables, rom, {kItemShop | kGearShop, 15, 0}, 100);
    mixed.open();
    check(!mixed.is_open() && mixed.result() == 0, "a list of two kinds has no ring");
}

namespace {

// docs/slice/ringmenue.md, "Using an item": the boy opens the ring on map 70, turns it to the only item in the bag
// and uses it.
struct ItemRun {
    struct Hp {
        std::uint16_t boy, dog;
    };
    static constexpr std::size_t kBoyMax = 0x0A35, kDogMax = 0x0A7F, kHp = 0x2A;
    static constexpr std::uint16_t kFirstScript = 0x3378;  // script word of the first effect slot
    std::unique_ptr<Run> run;
    int now = kStart;
    std::uint16_t item = 0;

    ItemRun(const game::GameData& data, RingData& d, std::uint16_t what, Hp before) : item(what) {
        for (std::size_t i = 0; i < 9; ++i) d.wram[menu::kItemCounts + i] = 0;
        d.wram[menu::kItemCounts + what] = 2;
        write_u16(d.wram, kBoyMax, 200);
        write_u16(d.wram, kDogMax, 60);
        write_u16(d.wram, actors::kBoy + kHp, before.boy);
        write_u16(d.wram, actors::kDog + kHp, before.dog);
        // The dog of the recording is off the screen: beside the boy.
        for (const std::size_t at : {std::size_t{0x1A}, std::size_t{0x1C}, std::size_t{0x18}, std::size_t{0x3A},
                                     std::size_t{0x3C}, std::size_t{0x62}})
            write_u16(d.wram, actors::kDog + at, peek_u16(d.wram, actors::kBoy + at));
        run = std::make_unique<Run>(data, d);
    }
    void step(std::uint16_t held) { run->step(++now, held); }
    void tap(Pad key) {
        step(static_cast<std::uint16_t>(key));
        for (int i = 0; i < 3; ++i) step(0);
    }
    const FieldRing& ring() const { return *run->map().ring(); }
    int byte(std::size_t at) const { return run->word(at) & 0xFF; }
    int count() const { return byte(menu::kItemCounts + item); }
    int hp(std::uint16_t figure) const { return run->word(figure + kHp); }
    bool running() const { return run->word(kFirstScript) != 0; }
    std::string gap() const { return run->map().actors().last_unsupported(); }
    // The ring on the items (or formulas); false if it never comes to them.
    bool open(menu::RingKind kind = menu::RingKind::Items) {
        tap(Pad::Y);
        for (int i = 0; i < 30; ++i) step(0);
        for (int turns = 0; turns < 5 && ring().menu().kind() != kind; ++turns) {
            tap(Pad::Down);
            for (int i = 0; i < 40; ++i) step(0);
        }
        return ring().active() && ring().menu().kind() == kind;
    }
    // B on the item, B on the target. Returns the number of passes until the effect is over.
    int use() {
        tap(Pad::B);
        tap(Pad::B);
        int passes = 0;
        for (; running() && passes < 1000; ++passes) step(0);
        return passes;
    }
};

struct Healing {
    const char* what;
    std::uint16_t item, before, after;
};

}  // namespace

EVERMORE_TEST_DATA(ring_item_heals_the_boy) {
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(test::load_europe_rom(rom_dir), Sram{});
    constexpr Healing kCases[] = {{"Petals", 0, 100, 140},
                                  {"Petals near the most", 0, 191, 200},
                                  {"Nectar", 1, 50, 170},
                                  {"Honey", 2, 1, 200},
                                  {"Essence", 5, 100, 100}};
    for (const Healing& c : kCases) {
        ItemRun r(data, d, c.item, {c.before, 30});
        check(r.open(), std::string(c.what) + ": ring on the items");
        r.tap(Pad::B);
        check(r.ring().menu().suspended() && r.count() == 2, std::string(c.what) + ": the target is chosen first");
        r.tap(Pad::Y);
        check(r.ring().active() && !r.ring().menu().suspended() && r.count() == 2, "Y goes back into the ring");
        for (int i = 0; i < 40; ++i) r.step(0);  // it flies in again
        const int passes = r.use();
        check(!r.ring().active() && r.count() == 1, std::string(c.what) + ": ring closed, one piece less");
        check(passes > 60 && passes < 400 && r.hp(actors::kBoy) == c.after,
              evermore::format("{}: {} to {} HP after {} passes", c.what, c.before, r.hp(actors::kBoy), passes));
        check(r.gap().empty(), "no gap: " + r.gap());
    }
}

EVERMORE_TEST_DATA(ring_item_wakes_the_dog) {
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(test::load_europe_rom(rom_dir), Sram{});
    ItemRun down(data, d, 3, {100, 0});
    check(down.open(), "ring on the items");
    down.tap(Pad::B);
    const auto dog = [&down](std::uint16_t at) { return down.run->word(actors::kDog + at); };
    check(down.ring().menu().suspended(),
          evermore::format("target: the dog at {}, {}, state {:04X}", dog(0x1A), dog(0x1C), dog(0x10)));
    const int passes = down.use();
    check(down.count() == 1 && down.hp(actors::kDog) == 60 && passes < 400,
          evermore::format("Dog Biscuit: {} HP after {} passes", down.hp(actors::kDog), passes));
    check(down.gap().empty(), "no gap: " + down.gap());

    ItemRun well(data, d, 3, {100, 20});
    check(well.open(), "ring on the items");
    well.tap(Pad::B);
    check(well.ring().active() && !well.ring().menu().suspended() && well.count() == 2,
          "a dog on its feet needs no Biscuit: no target, the ring goes on");
}

EVERMORE_TEST_DATA(ring_item_without_an_effect_is_a_gap) {
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(test::load_europe_rom(rom_dir), Sram{});
    for (const std::uint16_t item : {std::uint16_t{4}, std::uint16_t{6}, std::uint16_t{7}}) {
        ItemRun r(data, d, item, {100, 30});
        check(r.open(), "ring on the items");
        r.tap(Pad::B);
        check(r.count() == 2 && r.ring().active() && !r.ring().menu().suspended() && !r.gap().empty(),
              evermore::format("item {}: kept, the ring goes on, reported: {}", item, r.gap()));
    }
}

// $0B4B holds the glow of a charge while an effect works on the palette of the figure ($8F950B).
EVERMORE_TEST_DATA(charge_glow_waits_for_an_effect) {
    RingData d;
    if (!load(rom_dir, d)) return;
    const std::vector<std::uint8_t> image = test::load_europe_rom(rom_dir);
    write_u16(d.wram, kChargeFullTimer, 5);
    write_u16(d.wram, kChargeGlowPaused, 1);
    charge_glow(d.wram, SpriteRom(image));
    check(peek_u16(d.wram, kChargeFullTimer) == 5, "paused: the flash stands");
    write_u16(d.wram, kChargeGlowPaused, 0);
    charge_glow(d.wram, SpriteRom(image));
    check(peek_u16(d.wram, kChargeFullTimer) == 4, "free: it goes on");
}

namespace {

// docs/slice/ringmenue.md, "Casting a formula".
constexpr std::uint16_t kWax = 0, kOil = 4, kFlash = 0x1E;
constexpr std::size_t kFirstSpellScript = 0x3578;  // script word of the first slot of the second list

struct Pouch {
    std::uint8_t wax, oil;
};

void teach(RingData& d, std::uint16_t formula, Pouch pouch) {
    for (std::size_t i = 0; i < menu::kFormulaSlotCount; ++i) d.wram[menu::kFormulaSlots + i] = 0xFF;
    d.wram[menu::kFormulaSlots] = static_cast<std::uint8_t>(formula);
    d.wram[menu::kIngredients + kWax] = pouch.wax;
    d.wram[menu::kIngredients + kOil] = pouch.oil;
}

std::string pouch_of(const ItemRun& r) {
    return evermore::format("{} Wax, {} Oil", r.byte(menu::kIngredients + kWax), r.byte(menu::kIngredients + kOil));
}

}  // namespace

EVERMORE_TEST_DATA(ring_formula_flash_uses_its_ingredients) {
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(test::load_europe_rom(rom_dir), Sram{});
    teach(d, kFlash, {2, 5});
    write_u16(d.wram, kFormulaPractice + kFlash, 95);
    ItemRun r(data, d, 0, {200, 30});
    check(r.open(menu::RingKind::Alchemy), "ring on the formulas");
    r.tap(Pad::B);
    check(r.ring().menu().suspended() && pouch_of(r) == "2 Wax, 5 Oil", "the target first: " + pouch_of(r));
    r.tap(Pad::Y);
    check(r.ring().active() && !r.ring().menu().suspended() && pouch_of(r) == "2 Wax, 5 Oil", "Y goes back");
    for (int i = 0; i < 40; ++i) r.step(0);
    r.tap(Pad::B);
    const std::uint16_t target = r.run->map().pointed_at();
    const int before = target != 0 ? r.hp(target) : 0;
    r.tap(Pad::B);
    check(!r.ring().active() && pouch_of(r) == "1 Wax, 3 Oil", "ring closed, one Wax and two Oil: " + pouch_of(r));
    check(r.byte(kIngredientsUsed + kWax) - d.wram[kIngredientsUsed + kWax] == 1 &&
              r.byte(kIngredientsUsed + kOil) - d.wram[kIngredientsUsed + kOil] == 2,
          "and counted as used");
    check(r.run->word(kFormulaLevels + kFlash) == 1 && r.run->word(kFormulaPractice + kFlash) == 0,
          "95 and 10 percent are the next level");
    int passes = 0;
    for (; r.run->word(kFirstSpellScript) != 0 && passes < 1000; ++passes) r.step(0);
    for (int i = 0; i < 30; ++i) r.step(0);
    check(target != 0 && passes > 60 && passes < 400 && r.hp(target) < before,
          evermore::format("{} to {} HP after {} passes", before, r.hp(target), passes));
    check(r.gap().empty(), "no gap: " + r.gap());
}

EVERMORE_TEST_DATA(ring_formula_flash_chosen_by_the_cheat) {
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(test::load_europe_rom(rom_dir), Sram{});
    for (std::size_t i = 0; i < menu::kFormulaSlotCount; ++i) d.wram[menu::kFormulaSlots + i] = 0xFF;
    set_alchemy_place(data.ring_tables(), d.wram, 0, kFlash / 2 + 1);
    ItemRun r(data, d, 0, {200, 30});
    check(r.open(menu::RingKind::Alchemy), "ring on the formulas");
    r.tap(Pad::B);
    r.tap(Pad::B);
    const std::uint16_t target = r.run->map().pointed_at();
    const int before = target != 0 ? r.hp(target) : 0;
    r.tap(Pad::B);
    for (int passes = 0; r.run->word(kFirstSpellScript) != 0 && passes < 1000; ++passes) r.step(0);
    for (int i = 0; i < 30; ++i) r.step(0);
    check(target != 0 && r.hp(target) < before, evermore::format("{} to {} HP", before, r.hp(target)));
    check(r.gap().empty(), "no gap: " + r.gap());
}

EVERMORE_TEST_DATA(ring_formula_that_cannot_be_cast) {
    RingData d;
    if (!load(rom_dir, d)) return;
    const game::GameData data(test::load_europe_rom(rom_dir), Sram{});
    teach(d, kFlash, {1, 1});
    ItemRun poor(data, d, 0, {200, 30});
    check(poor.open(menu::RingKind::Alchemy), "ring on the formulas");
    poor.tap(Pad::B);
    check(poor.ring().active() && !poor.ring().menu().suspended() && pouch_of(poor) == "1 Wax, 1 Oil" &&
              poor.gap().empty(),
          "one Oil too few: nothing happens, the ring goes on, " + pouch_of(poor));

    constexpr std::uint16_t kAcidRain = 0;
    teach(d, kAcidRain, {50, 50});
    for (std::size_t i = 0; i < 22; ++i) d.wram[menu::kIngredients + i] = 50;
    ItemRun other(data, d, 0, {200, 30});
    check(other.open(menu::RingKind::Alchemy), "ring on the formulas");
    other.tap(Pad::B);
    check(other.ring().active() && !other.ring().menu().suspended() && !other.gap().empty() &&
              pouch_of(other) == "50 Wax, 50 Oil",
          "another formula: kept, the ring goes on, reported: " + other.gap());
}
