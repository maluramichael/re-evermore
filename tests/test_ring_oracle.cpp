// Ringmenü (engine/menu) gegen die Mesen-Läufe aus secret-of-evermore-re (tools/field/ring_probe.py):
// 1. Geometrie: jede Symbol- und Cursorposition des Laufs oracle aus dem Arbeitsspeicher ihres Bildes (wie
//    tools/field/ring_model.py).
// 2. Zustandsmaschine: die Läufe oracle, run2, run3, run4 mit ihren Eingaben nachgespielt. Verglichen wird in jedem
//    Bild mit offenem Ring der Zustand ($0619, $061B, Liste, gewählter Eintrag, Markierung, Unterring, $0104), dazu
//    jede Zeichnung, jeder Klang und jede Titelzeile. run2 bis run4 haben gesetztes Inventar.
// Das Original verliert nach manchen Titelzeilen ein Videobild. Die Engine baut das nicht nach: ein Schritt gehört
// zu einem Durchgang der Ringschleife des Originals (RingRun::steps), die Bilder dazwischen halten den Zustand.
// Außerhalb des Rings liegende Teile (Öffnen auf Y/X, Zielwahl, Gegenstände) stellt der Test.
#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "e2e_trace.h"
#include "menu/ring.h"
#include "re/filesystem.h"
#include "re/optional.h"
#include "ring_run.h"
#include "scene/pad.h"
#include "support.h"

using namespace evermore;
using namespace evermore::menu;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr int kOracleIconDraws = 2306, kOracleCursorDraws = 252;  // docs/ring-menu.md, Referenzmodell
// Bilder der sechs Sitzungen von Öffnen bis Verlassen: 20158-20204, 20330-20397, 20597-20712, 20726-20793,
// 20915-20982 und 21105-21237.
constexpr int kOracleRingFrames = 47 + 68 + 116 + 68 + 68 + 133;

// Ringliste im Arbeitsspeicher je Art ($8E9920), für den Vergleich.
std::uint16_t list_address(RingKind kind) {
    switch (kind) {
        case RingKind::Status:
            return 0x0810;
        case RingKind::Alchemy:
            return 0x07EC;
        case RingKind::Weapons:
            return 0x07A4;
        case RingKind::Items:
            return 0x07C8;
        case RingKind::DogStatus:
            return 0x0834;
        case RingKind::Armor:
            return 0x0C01;
        case RingKind::Helmets:
            return 0x0C25;
        case RingKind::Gloves:
            return 0x0C49;
        case RingKind::Collars:
            return 0x0C6D;
        case RingKind::Ammo:
            return 0x0C91;
        default:
            return 0;
    }
}

// Eingaben der freien Läufe (ring_probe.py): "Bild:Taste:Dauer".
constexpr const char* kRun2Keys =
    "20158:y:2,20200:down:2,20240:left:2,20270:down:2,20310:left:2,20340:b:2,20380:y:2,20400:b:2,20440:b:2,"
    "20500:y:2,20540:down:2,20580:left:40,20660:down:2,20700:up:2,20750:up:2,20800:down:2,20840:down:2,"
    "20880:right:2,20900:right:2,20930:b:2,20970:down:2,21010:up:2,21050:y:2,21090:y:2,21130:y:2,21170:right:2,"
    "21200:b:2,21300:y:2,21400:y:2,21440:right:2,21465:right:2,21490:right:2,21515:right:2,21545:b:2,21660:y:2,"
    "21760:y:2,21800:x:2,21840:a:2,21880:y:2";
constexpr const char* kRun3Keys =
    "20158:y:2,20200:up:2,20240:left:40,20320:down:2,20360:right:2,20390:right:2,20420:b:2,20460:down:2,"
    "20500:down:2,20540:up:2,20580:b:2,20620:y:2,20660:right:2,20690:b:2,20790:down:2,20830:r:2,20880:y:2,"
    "20970:y:2,21000:right:2,21025:right:2,21050:right:2,21075:right:2,21100:b:2,21180:down:2,21210:right:2,"
    "21240:left:2,21270:y:2,21360:y:2,21390:right:2,21420:b:2,21500:r:2,21580:y:2,21660:y:2,21700:x:2,"
    "21750:y:2,21800:a:2,21820:x:2,21870:y:2";
constexpr const char* kRun4Keys =
    "20158:y:2,20200:left:2,20230:b:2,20330:down:2,20355:right:2,20380:left:2,20405:up:2,20440:y:2,20540:y:2,"
    "20575:right:2,20600:b:2,20690:r:2,20790:r:2,20890:y:2,20990:y:2,21025:left:2,21050:left:2,21075:left:2,"
    "21105:b:2,21200:right:2,21230:down:2,21260:left:2,21290:up:2,21320:y:2,21420:y:2,21455:right:2,21485:b:2,"
    "21570:up:2,21600:select:2,21640:y:2";

std::map<int, std::uint16_t> scripted_keys(const std::string& script) {
    const std::map<std::string, Pad> names = {{"a", Pad::A},         {"b", Pad::B},          {"x", Pad::X},
                                              {"y", Pad::Y},         {"l", Pad::L},          {"r", Pad::R},
                                              {"up", Pad::Up},       {"down", Pad::Down},    {"left", Pad::Left},
                                              {"right", Pad::Right}, {"select", Pad::Select}};
    std::map<int, std::uint16_t> held;
    for (std::size_t at = 0; at < script.size();) {
        const std::size_t end = std::min(script.find(',', at), script.size());
        const std::string item = script.substr(at, end - at);
        const std::size_t a = item.find(':'), b = item.rfind(':');
        const int frame = std::stoi(item.substr(0, a)), length = std::stoi(item.substr(b + 1));
        const auto bit = static_cast<std::uint16_t>(names.at(item.substr(a + 1, b - a - 1)));
        for (int f = frame; f < frame + length; ++f) held[f] = static_cast<std::uint16_t>(held[f] | bit);
        at = end + 1;
    }
    return held;
}

RingKeys ring_keys(std::uint16_t latched) {
    constexpr std::uint16_t kNamed = Pad::Left | Pad::Right | Pad::Down | Pad::Up | Pad::B | Pad::Y | Pad::X;
    return {pressed(latched, Pad::Left), pressed(latched, Pad::Right), pressed(latched, Pad::Down),
            pressed(latched, Pad::Up),   pressed(latched, Pad::B),     pressed(latched, Pad::Y),
            pressed(latched, Pad::X),    (latched & ~kNamed) != 0};
}

std::uint16_t pad_mask(const RingKeys& k) {
    std::uint16_t m = 0;
    const std::pair<bool, Pad> pairs[] = {{k.left, Pad::Left}, {k.right, Pad::Right}, {k.down, Pad::Down},
                                          {k.up, Pad::Up},     {k.confirm, Pad::B},   {k.back, Pad::Y},
                                          {k.partner, Pad::X}};
    for (const auto& kv : pairs) {
        const auto& on = kv.first;
        const auto& key = kv.second;
        if (on) m = static_cast<std::uint16_t>(m | static_cast<std::uint16_t>(key));
    }
    if (k.rest) m = static_cast<std::uint16_t>(m | Pad::A | Pad::L | Pad::R | Pad::Start | Pad::Select);
    return m;
}

RingActors actors_of(test::RingRun& run, int frame) {
    const auto figure = [&](std::uint16_t block) {
        const auto at = [&](unsigned off) { return run.word(frame, wrap16(block + static_cast<int>(off))); };
        return RingFigure{{at(0x1A), at(0x1C)}, (at(0x10) & 0x1021) == 0};
    };
    return {figure(0x4E89), figure(0x4F37)};
}

class Replay {
public:
    Replay(const RingRom& rom, test::RingRun& run, std::string name)
        : rom_(rom), run_(run), name_(std::move(name)), ring_(rom) {}

    void play(const std::map<int, std::uint16_t>& held) {
        PadLatch latch;
        for (int f = run_.first_frame(); f <= run_.last_frame(); ++f) {
            const auto it = held.find(f);
            latch.update(it == held.end() ? std::uint16_t{0} : it->second);
            frame_ = f;
            // Das Schließen schreibt +$90 erst nach dem Titelfenster, das über das Bildende laufen kann.
            if (closed_) compare_remembered();
            closed_ = false;
            const RingInventory inventory = read_ring_inventory(rom_, run_.wram(f));
            if (run_.opens(f)) {
                latch.take(Pad::Y | Pad::X);  // die Spielerroutine hat die Taste verbraucht
                const auto owner = run_.word(f, 0x05A7) == 0x4F37 ? RingOwner::Dog : RingOwner::Boy;
                record(ring_.open(owner, actors_of(run_, f), inventory), inventory);
                ++sessions;
            } else if (run_.steps(f)) {
                step(latch, inventory);
            }
            if (ring_.active()) compare_state(latch);
        }
    }

    int sessions = 0, states = 0, icons = 0, cursors = 0, mismatches = 0;
    std::vector<std::pair<int, int>> sounds;
    std::vector<test::RingText> texts;

private:
    void step(PadLatch& latch, const RingInventory& inventory) {
        const test::RingPass* pass = run_.pass(frame_);
        if (ring_.suspended()) {
            // Stellvertreter für Zielwahl, Gegenstand und Formel: sie enden, wenn der Ring wieder zeichnet.
            if (!pass || pass->icons.empty()) return;
            latch.take(Pad::Y | Pad::B);
            return record(ring_.resume(), inventory);
        }
        const bool was_active = ring_.active();
        const RingStep out = ring_.step(ring_keys(latch.latched()), inventory);
        latch.take(pad_mask(out.consumed));
        record(out, inventory);
        closed_ = was_active && !ring_.active();
    }

    void record(const RingStep& out, const RingInventory& inventory) {
        if (out.sound != 0) sounds.emplace_back(frame_, out.sound);
        if (out.title) {
            const RingTitle title = ring_.title(inventory);
            texts.push_back({frame_, std::string(title.name)});
            // " *100": Leerzeichen und Malzeichen setzt das Original einzeln, die Zahl als Text
            if (!title.after_name.empty()) texts.push_back({frame_, title.after_name.substr(2)});
            if (!title.right.empty()) texts.push_back({frame_, title.right});
        }
        const test::RingPass* pass = run_.pass(frame_);
        if (out.drawn) compare_draw(out, pass);
        expect(out.drawn || !pass || pass->icons.empty(), "das Original zeichnet, die Engine nicht");
    }

    void compare_draw(const RingStep& out, const test::RingPass* pass) {
        if (!pass) return expect(false, "die Engine zeichnet, das Original nicht");
        const RingPoint camera{run_.word(frame_, 0x59), run_.word(frame_, 0x5B)};
        expect(out.cursor == pass->cursor.has_value(), "Cursor ja/nein");
        if (out.cursor && pass->cursor) {
            ++cursors;
            expect(ring_screen_point(ring_.cursor_point(), camera) == *pass->cursor, "Cursorposition");
        }
        std::size_t shown = 0;
        for (int i = 0; i < ring_.list().count; ++i) {
            if (ring_.marked() == i && !ring_blink_visible(run_.word(frame_, 0x0100))) continue;
            ++shown;
            const auto it = pass->icons.find(i);
            if (it == pass->icons.end()) {
                expect(false, "Symbol " + std::to_string(i) + " fehlt im Original");
                continue;
            }
            ++icons;
            expect(ring_screen_point(ring_.icon_point(i), camera) == it->second, "Symbol " + std::to_string(i));
        }
        expect(shown == pass->icons.size(), "Zahl der Symbole");
    }

    void compare_state(const PadLatch& latch) {
        ++states;
        const auto word = [&](std::uint16_t at) { return run_.word(frame_, at); };
        const std::uint16_t list = list_address(ring_.kind());
        expect(word(0x95) == list, "Liste $95");
        expect(word(0x619) == ring_.radius(), "Radius $0619");
        expect(word(0x61B) == ring_.angle(), "Winkel $061B");
        expect(word(list) == ring_.list().count, "Zahl der Einträge");
        expect(word(wrap16(list + 2)) == ring_.list().selected, "gewählter Eintrag");
        for (int i = 0; i < ring_.list().count; ++i)
            expect(word(wrap16(list + 4 + 2 * i)) == ring_.list().ids[static_cast<std::size_t>(i)], "Eintrags-ID");
        const re::optional<int> marked = ring_.marked();
        expect(word(0x0BFB) == (marked ? *marked : 0xFFFF), "Markierung $0BFB");
        expect(word(0x034B) == ring_.depth(), "Unterring $034B");
        // Bit 1 nimmt die Titelroutine auf der Bazooka heraus
        expect((word(0x05AB) | kRingTwoStep) == (ring_.flags() | kRingTwoStep), "Flags $05AB");
        expect(word(0x0615) == ring_.center().x && word(0x0617) == ring_.center().y, "Mitte");
        if (!ring_.suspended()) expect(word(0x0104) == latch.latched(), "Tasten $0104");
    }

    void compare_remembered() {
        const std::uint16_t block = ring_.owner() == RingOwner::Dog ? 0x4F37 : 0x4E89;
        expect(run_.word(frame_, wrap16(block + 0x90)) == 2 * ring_.remembered(ring_.owner()), "gemerkter Ring +$90");
    }

    void expect(bool ok, const std::string& what) {
        if (ok) return;
        if (mismatches++ < 12) std::printf("     %s Bild %d: %s\n", name_.c_str(), frame_, what.c_str());
    }

    const RingRom& rom_;
    test::RingRun& run_;
    std::string name_;
    Ring ring_;
    int frame_ = 0;
    bool closed_ = false;
};

void compare_log(const std::string& name, const Replay& replay, const test::RingRun& run) {
    std::size_t same = 0;
    while (same < replay.sounds.size() && same < run.sounds.size() && replay.sounds[same] == run.sounds[same]) ++same;
    check(same == run.sounds.size() && replay.sounds.size() == run.sounds.size(),
          name + ": " + std::to_string(run.sounds.size()) + " Klänge mit Bild und Nummer, gleich bis " +
              std::to_string(same));
    // Ein Durchgang zählt ab seiner ersten Zeichnung, die Titelzeile schreibt das Original davor: ihr Text steht im
    // selben Bild oder, wenn das Schreiben über das Bildende läuft, im Bild davor.
    std::size_t text = 0;
    const auto in_time = [&](std::size_t i) {
        const int early = run.texts[i].frame - replay.texts[i].frame;
        return early == 0 || early == -1;
    };
    while (text < replay.texts.size() && text < run.texts.size() && replay.texts[text].text == run.texts[text].text &&
           in_time(text))
        ++text;
    check(text == run.texts.size() && replay.texts.size() == run.texts.size(),
          name + ": " + std::to_string(run.texts.size()) + " Texte der Titelzeile, gleich bis " + std::to_string(text));
}

bool load_run(test::RingRun& run, const re::fs::path& dir) {
    if (!test::require_dump(dir / "frames.bin", "Ringlauf")) return false;
    if (run.load(dir)) return true;
    skip("Ringlauf nicht lesbar: " + dir.string());
    return false;
}

// Sollzahlen der freien Läufe: gemessen an den Abzügen, damit ein verkürzter Lauf nicht als bestanden gilt.
struct SetRun {
    const char* name;
    const char* keys;
    int sessions, states, icons, cursors;
    std::size_t sounds, texts;
};
constexpr SetRun kSetRuns[] = {{"run2", kRun2Keys, 4, 751, 2201, 534, 14, 19},
                               {"run3", kRun3Keys, 5, 1182, 5663, 796, 21, 25},
                               {"run4", kRun4Keys, 4, 308, 1806, 209, 10, 10}};

void replay_scripted(const RingRom& rom, const re::fs::path& root, const SetRun& want) {
    test::RingRun run;
    if (!load_run(run, root / want.name)) return;
    const std::string name = want.name;
    Replay replay(rom, run, name);
    replay.play(scripted_keys(want.keys));
    check(replay.mismatches == 0, name + ": " + std::to_string(replay.mismatches) + " Abweichungen");
    check(replay.sessions == want.sessions && replay.states == want.states,
          name + ": " + std::to_string(replay.sessions) + " Sitzungen, " + std::to_string(replay.states) +
              " Bilder mit offenem Ring");
    check(replay.icons == want.icons && replay.cursors == want.cursors && run.icon_draws == want.icons &&
              run.cursor_draws == want.cursors,
          name + ": jede Zeichnung verglichen, " + std::to_string(replay.icons) + " Symbole und " +
              std::to_string(replay.cursors) + " Cursor");
    check(run.sounds.size() == want.sounds && run.texts.size() == want.texts, name + ": Klänge und Texte im Lauf");
    compare_log(name, replay, run);
}

// Wie ring_model.py: jede Zeichnung des Laufs aus Mitte, Radius, Winkel und Kamera ihres Bildes.
void check_geometry(const RingRom& rom, test::RingRun& run) {
    int icons = 0, cursors = 0, wrong = 0;
    for (int f = run.first_frame(); f <= run.last_frame(); ++f) {
        const test::RingPass* pass = run.pass(f);
        if (!pass || (pass->icons.empty() && !pass->cursor)) continue;
        const std::uint16_t list = run.word(f, 0x95);
        const RingPoint center{run.word(f, 0x615), run.word(f, 0x617)};
        const RingPoint camera{run.word(f, 0x59), run.word(f, 0x5B)};
        const std::uint16_t radius = run.word(f, 0x619), angle = run.word(f, 0x61B);
        for (const auto& kv : pass->icons) {
            const auto& i = kv.first;
            const auto& seen = kv.second;
            const RingPoint p = ring_icon_point(rom.sine(), center, radius, angle, i, run.word(f, list));
            ring_screen_point(p, camera) == seen ? ++icons : ++wrong;
        }
        if (pass->cursor)
            ring_screen_point(ring_cursor_point(center, radius), camera) == *pass->cursor ? ++cursors : ++wrong;
    }
    check(wrong == 0 && icons == kOracleIconDraws && cursors == kOracleCursorDraws,
          "Referenzmodell: " + std::to_string(icons) + " Symbole, " + std::to_string(cursors) + " Cursor, " +
              std::to_string(wrong) + " abweichend");
    test::progress("ring_icon_positions", icons, kOracleIconDraws);
    test::progress("ring_cursor_positions", cursors, kOracleCursorDraws);
}

}  // namespace

EVERMORE_TEST_DATA(ring_oracle_tour) {
    const auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const auto dir = test::ring_runs_dir(rom_dir) / "oracle";
    test::RingRun run;
    if (!load_run(run, dir)) return;
    test::Trace trace;
    if (!test::read_trace(dir / "oracle" / "trace.csv", trace)) return skip("trace.csv des Ringlaufs fehlt");
    const RingRom rom(bytes);
    check_geometry(rom, run);
    Replay replay(rom, run, "oracle");
    replay.play(trace.held);
    check(replay.sessions == 6, "sechs Sitzungen: " + std::to_string(replay.sessions));
    check(replay.states == kOracleRingFrames, "oracle: jedes Bild der Ringphasen verglichen");
    check(replay.mismatches == 0, "oracle: " + std::to_string(replay.states) + " Bilder mit offenem Ring, " +
                                      std::to_string(replay.mismatches) + " Abweichungen");
    check(replay.icons == kOracleIconDraws && replay.cursors == kOracleCursorDraws,
          "Zustandsmaschine zeichnet dieselben " + std::to_string(replay.icons) + " Symbole und " +
              std::to_string(replay.cursors) + " Cursor");
    check(run.sounds.size() == 14, "14 Klänge im Lauf");
    compare_log("oracle", replay, run);
}

EVERMORE_TEST_DATA(ring_set_runs) {
    const auto bytes = test::load_europe_rom(rom_dir);
    if (bytes.empty()) return skip("Europa-ROM nicht lesbar");
    const auto root = test::ring_runs_dir(rom_dir);
    const RingRom rom(bytes);
    for (const SetRun& want : kSetRuns) replay_scripted(rom, root, want);
}
