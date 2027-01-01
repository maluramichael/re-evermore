// Der erste Kampf auf Karte 70 nach dem Ringmenü (Bild 21239, secret-of-evermore-re docs/combat.md, "Prüfnähte") gegen
// den Mitschnitt je Bild: Angriff, Hieb, Trefferwurf, Schaden, Reaktion, Geschosse und die Gegnerlogik.
//
// Mitschnitt (EVERMORE_FIGHT, sonst <rom-ordner>/../fight/s7), erzeugt im Ordner secret-of-evermore-re mit
//   uv run python tools/field/combat_probe.py <re-evermore>/.local/fight/s7 <re-evermore>/.local/oracle
//     92-ring-seite-bazooka-munition kampf-sieg CMB_FROM=21210 CMB_TO=22400
//     CMB_STATE=21238,21321,21325,21531,21579,21581
//     CMB_DUMP=0000-01FF,0A00-0BFF,0E00-0FFF,2200-29FF,3364-3DE4,3DE5-4E88,4E89-50A6,6387-66FF
//     CMB_EXEC=8FB99B,8FBA2C,8FBA37,8FBA39,8FC021,8FC02E
// (CMB_DUMP wie die Bereiche in tests/fight_frames.h). Daraus state_21238_*.bin (Einstieg), frames.bin (WRAM je Bild),
// rng.txt, snd.txt, oracle/trace.csv (Tasten und Zufall) und oracle/hits.csv.
//
// Die Bilder der Schadenszahlen und der Lauf ab Prüfpunkt 73 (auch für tests/e2e_fight.cpp) liegen daneben in fight/p5:
//   uv run python tools/field/combat_probe.py <re-evermore>/.local/fight/p5 <re-evermore>/.local/oracle
//     73-erste-spielbare-karte-ruhe kampf-sieg CMB_FROM=19233 CMB_TO=22400 CMB_STATE=21238,21535,21600,21965
//     CMB_DUMP=(wie oben),1460-146F
//
// Die Roboter denken, laufen und schießen in der Engine selbst. Aus dem Mitschnitt kommt nur, was am Original an der
// freien Rechenzeit hängt (docs/architecture.md, Punkt 6):
// - der Zufall: vor jedem Durchlauf die vier Wörter des Originals (PassSeam);
// - wie weit die Leerlaufschleife mit der Wegsuche kommt (FieldActors::idle_search): sie sucht, bis ihr Zeiger
//   $3BC3/$3BC5 und der Zufall stehen wie im Original am Ende des Bildes. Ohne diese zweite Naht sucht die Engine je
//   Durchlauf eine feste Runde; fight_robots_with_random_only zeigt, ab wann das zu sehen ist (Bild 21759: dieselbe
//   Spur, die Engine glättet sie ein Bild früher).
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "core/bytes.h"
#include "e2e_trace.h"
#include "fight_frames.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "gfx/ppu_dump.h"
#include "probe_run.h"
#include "scene/actors.h"
#include "scene/effects.h"
#include "scene/fight.h"
#include "scene/player.h"
#include "scene/steering.h"
#include "script/memory.h"
#include "script/vm.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr int kStartMap = 70;
// Einstieg am Ende von Bild 21238. Die Spezifikation nennt 21219, doch bis 21238 schließt noch das Ringmenü ohne
// Takt und schreibt dabei die Paletten der Roboter (+$0C) und VRAM/OAM zurück; das gehört zu S8.
constexpr int kStateFrame = 21238, kFirstPass = 21239;
// Der zweite Roboter stirbt bei 22228, verschwindet bei 22258 aus der Kette, und bis hier zählt jedes Bild: bei 22290
// lädt das Original das Siegeslied und verliert Bilder (den Rest vergleicht tests/test_e2e.cpp).
constexpr int kLastFrame = 22289;
// Bis hierher reicht allein der Zufall: ab Bild 21761 läuft Roboter 3 die früher geglättete Spur.
constexpr int kLastRandomOnly = 21760;

constexpr std::uint16_t kBoy = 0x4E89, kRobot2 = 0x3F01, kRobot3 = 0x3F8F;
// Prüfpunkt 78: das Bild, ab dem der Kampf frei läuft, und wie lange der Lauf ohne Nähte spielt (60 s).
constexpr int kFirstFreeFrame = 20155, kPlayFrames = 3000;
constexpr std::uint16_t kAttacking = 7;  // +$78
constexpr std::size_t kAmmo = 0x2345, kEffects = 0x6387, kEffectSize = 0x2C, kRing = 0x0EC4;
constexpr std::size_t kDefeated = 0x2865;  // Skriptvariable: besiegte Roboter

struct Hit {
    int frame = 0;
    std::uint16_t who = 0;
    int before = 0, after = 0;
    bool operator==(const Hit& o) const {
        return frame == o.frame && who == o.who && before == o.before && after == o.after;
    }
    bool operator!=(const Hit& o) const { return !(*this == o); }
};

std::vector<Hit> load_hits(const std::filesystem::path& path) {
    std::vector<Hit> out;
    std::ifstream in(path);
    std::string line;
    evermore::test::read_line(in, line);  // Kopf
    while (evermore::test::read_line(in, line)) {
        std::istringstream s(line);
        std::array<std::string, 5> cell;
        for (std::string& c : cell) std::getline(s, c, ',');
        const Hit h{std::stoi(cell[0]), static_cast<std::uint16_t>(std::stoul(cell[2], nullptr, 16)),
                    std::stoi(cell[3]), std::stoi(cell[4])};
        if (h.frame <= kLastFrame) out.push_back(h);
    }
    return out;
}

// Klangkommandos $04 des Mitschnitts: Animationen und "Ladung voll" ($18).
std::vector<std::pair<int, int>> load_sounds(const std::filesystem::path& path) {
    std::vector<std::pair<int, int>> out;
    std::ifstream in(path);
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string pc, cmd, p0;
        s >> frame >> pc >> cmd >> p0;
        if (frame < kFirstPass || frame > kLastFrame || cmd != "04") continue;
        out.emplace_back(frame, static_cast<int>(std::stoul(p0, nullptr, 16)));
    }
    return out;
}

struct FightData {
    test::FightFrames frames;
    test::Trace trace;
    PpuState regs;  // Register des Prüfpunkts 78: derselbe Schirm wie im Kampf
    std::filesystem::path dir;
};

// Zustand am Ende eines Bildes, ab dem ein Lauf weiterspielt.
struct Entry {
    std::vector<std::uint8_t> wram;
    PpuState base;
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

bool load_entry(const FightData& d, int frame, Entry& e) {
    e.base = d.regs;
    return test::read_file(d.dir / ("state_" + std::to_string(frame) + "_wram.bin"), e.wram) &&
           e.wram.size() == script::kWramSize && load_state(d.dir, frame, e.base);
}

// false mit skip(), wenn etwas fehlt.
bool load_fight(const std::string& rom_dir, FightData& d) {
    d.dir = test::dump_dir(rom_dir, "EVERMORE_FIGHT", std::filesystem::path("fight") / "s7");
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "78-kampf-beginn";
    bool static_frame = false;
    std::string err;
    if (!d.frames.load(d.dir / "frames.bin") || !test::read_trace(d.dir / "oracle" / "trace.csv", d.trace) ||
        !load_oracle_checkpoint(cp.wstring(), d.regs, static_frame, err)) {
        skip("Kampf-Mitschnitt fehlt unter " + d.dir.string() + " (Kopf von tests/test_fight.cpp)");
        return false;
    }
    return true;
}

// Abweichungen eines Felds über die Bilder: wie viele und die erste.
struct Tally {
    int bad = 0, seen = 0;
    std::string first;
    void add(int frame, unsigned got, unsigned want) {
        ++seen;
        if (got == want) return;
        if (!bad++) first = evermore::format("zuerst Bild {}: {:X} statt {:X}", frame, got, want);
    }
    std::string text(const std::string& what) const {
        return evermore::format("{}: {} von {} gleich{}", what, seen - bad, seen, bad ? ", " + first : "");
    }
};

class FightRun {
public:
    // frame: Bild, an dessen Ende entry steht. search: auch die Wegsuche so weit wie im Original.
    FightRun(const game::GameData& data, const FightData& d, int frame, const Entry& entry, bool search = true)
        : d_(d), stage_(data, *data.room(kStartMap), frame, entry.wram, entry.base) {
        // Zufall wie im Original vor den Figuren.
        stage_.set_pass_seam([this](script::Vm& vm) {
            if (const test::Trace::Row* row = d_.trace.row(now_ - 1)) test::set_trace_rng(vm, row->rng);
        });
        if (search && stage_.actors())
            stage_.actors()->idle_search = [this](evermore::span<const std::uint8_t> wram, int done) {
                return searches(wram, done);
            };
    }
    bool playable() const { return stage_.actors() != nullptr; }
    int frame() const { return stage_.frame(); }
    void step() {
        now_ = stage_.frame() + 1;
        const auto it = d_.trace.held.find(now_);
        stage_.step(it == d_.trace.held.end() ? 0 : it->second);
    }
    Bytes wram() const { return stage_.wram(); }
    const PpuState& ppu() const { return stage_.ppu(); }
    evermore::span<const SoundCommand> sounds() const { return stage_.sounds(); }
    const FieldActors& actors() const { return *stage_.actors(); }

private:
    // Weiter, bis der Zeiger der Suche und der Zufall stehen wie am Ende dieses Bildes (tests/fight_frames.h).
    bool searches(evermore::span<const std::uint8_t> wram, int done) const {
        const auto* want = d_.frames.at(now_);
        return want ? test::search_on(*want, wram, done) : done < test::kSearchRound;
    }

    const FightData& d_;
    game::FieldStage stage_;
    int now_ = 0;
};

struct Field {
    const char* name;
    std::size_t offset;
};
// Je Figur: Treffer (HP, anstehender Schaden, Flags, Ladung, Sperre je Angreifer), Körper (Zustand, Lage, Blick,
// Animation) und die Gegnerlogik (Ziel, Zustand, Zeit; beim Jungen bleiben sie 0 bzw. das Ziel).
constexpr std::array<Field, 17> kFields = {{{"HP", 0x2A},
                                            {"Schaden +$76", 0x76},
                                            {"Trefferflags +$12", 0x12},
                                            {"Ladung", 0x2E},
                                            {"Angreifer +$36", 0x36},
                                            {"Sperre +$38", 0x38},
                                            {"Zustand +$10", 0x10},
                                            {"+$14", 0x14},
                                            {"Tempo +$16", 0x16},
                                            {"x", 0x1A},
                                            {"y", 0x1C},
                                            {"Blick", 0x22},
                                            {"Ziel +$24", 0x24},
                                            {"Animationszeiger", 0x00},
                                            {"Schleifenmarke", 0x03},
                                            {"Gegnerlogik +$78", 0x78},
                                            {"Zeit +$7A", 0x7A}}};

struct Tallies {
    std::map<std::string, Tally> fields;
    void add(const std::string& name, int frame, unsigned got, unsigned want) { fields[name].add(frame, got, want); }
    void report() const {
        for (const auto& [name, tally] : fields) check(tally.bad == 0, tally.text(name));
    }
};

void compare_figures(Tallies& t, int frame, Bytes got, const std::vector<std::uint8_t>& want) {
    for (const std::uint16_t who : {kBoy, kRobot2, kRobot3}) {
        const std::string name = who == kBoy ? "Junge" : who == kRobot2 ? "Roboter 2" : "Roboter 3";
        for (const Field& f : kFields)
            t.add(name + " " + f.name, frame, peek_u16(got, who + f.offset), peek_u16(want, who + f.offset));
    }
    for (std::size_t i = 0; i < 3; ++i) t.add("Munition $2345", frame, got[kAmmo + i], want[kAmmo + i]);
}

// Die acht Plätze der Geschosse, +$10 bis +$2B, und der Ring.
void compare_effects(Tallies& t, int frame, Bytes got, const std::vector<std::uint8_t>& want) {
    t.add("Geschossring $0EC4", frame, peek_u16(got, kRing), peek_u16(want, kRing));
    for (std::size_t slot = 0; slot < 8; ++slot) {
        const std::size_t at = kEffects + slot * kEffectSize;
        for (std::size_t off = 0x10; off < kEffectSize; off += 2)
            t.add(evermore::format("Geschossplätze +${:02X}", off), frame, peek_u16(got, at + off),
                  peek_u16(want, at + off));
    }
}

bool in_chain(Bytes wram, std::uint16_t figure) {
    constexpr std::size_t kChain = 0x3DDF, kNext = 0x5E;
    std::uint16_t e = peek_u16(wram, kChain);
    for (int n = 0; e != 0 && n < 40; ++n, e = peek_u16(wram, e + kNext))
        if (e == figure) return true;
    return false;
}

void compare_hits(std::vector<Hit>& hits, int frame, Bytes got, std::array<int, 3>& hp) {
    constexpr std::array<std::uint16_t, 3> kWho = {kBoy, kRobot2, kRobot3};
    for (std::size_t i = 0; i < kWho.size(); ++i) {
        const int now = peek_u16(got, kWho[i] + 0x2Au);
        if (now != hp[i]) hits.push_back({frame, kWho[i], hp[i], now});
        hp[i] = now;
    }
}

// Ein Bild gegen den Abzug: OAM, Sprite-Zeichen $C000-$FFFF, die HP- und die Ladezeile (BG3, Zeilen 25 und 26) und
// die Farbe der Zahlen (190) und der Gruppe (224-255, Blinken beim Laden). Die übrigen OBJ-Zeilen schließt der Einstieg
// nicht ein: das Ringmenü gibt den Robotern ihre Farben erst nach Bild 21238 zurück (CGRAM-Warteschlange).
void compare_screen(int frame, const PpuState& got, const std::filesystem::path& dir) {
    PpuState want;
    if (!load_state(dir, frame, want)) return skip(evermore::format("state_{} fehlt unter {}", frame, dir.string()));
    constexpr std::size_t kHudRows = 0x1000 + 25 * 64, kHudBytes = 2 * 64;
    int oam = 0, vram = 0, hud = 0, colors = 0;
    for (std::size_t i = 0; i < want.oam.size(); ++i) oam += got.oam[i] != want.oam[i];
    for (std::size_t i = 0xC000; i < want.vram.size(); ++i) vram += got.vram[i] != want.vram[i];
    for (std::size_t i = kHudRows; i < kHudRows + kHudBytes; ++i) hud += got.vram[i] != want.vram[i];
    colors += got.cgram[190] != want.cgram[190];
    for (std::size_t i = 224; i < want.cgram.size(); ++i) colors += got.cgram[i] != want.cgram[i];
    check(oam == 0 && vram == 0 && hud == 0 && colors == 0,
          evermore::format("Bild {}: OAM {} Byte anders, Sprite-Zeichen {}, HUD-Zeilen {}, Farben {}", frame, oam, vram,
                           hud, colors));
}

}  // namespace

EVERMORE_TEST_DATA(fight_matches_recording) {
    FightData d;
    Entry entry;
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("keine Europa-ROM unter " + rom_dir);
    if (!load_fight(rom_dir, d)) return;
    if (!load_entry(d, kStateFrame, entry)) return skip("state_21238_*.bin fehlt unter " + d.dir.string());
    const game::GameData data(std::move(rom), Sram{});
    FightRun run(data, d, kStateFrame, entry);
    if (!run.playable()) return check(false, "Spiel auf Karte 70 ab Bild 21238");
    const auto numbers = d.dir.parent_path() / "p5";  // Abzüge der Zahlenbilder, Lauf ab Prüfpunkt 73
    Tallies tallies;
    std::vector<Hit> hits;
    std::array<int, 3> hp = {30, 30, 30};
    while (run.frame() < kLastFrame) {
        run.step();
        const int f = run.frame();
        const auto* want = d.frames.at(f);
        if (!want) return check(false, evermore::format("Bild {} fehlt in frames.bin", f));
        compare_figures(tallies, f, run.wram(), *want);
        compare_effects(tallies, f, run.wram(), *want);
        compare_hits(hits, f, run.wram(), hp);
        // Roboterschüsse (21321, 21325), Schuss und Treffer der Bazooka (21579, 21581); dazu die Zahlen in ihrem
        // Ende (21535), die große des Todesschusses (21600) und die eines Schlags (21965).
        if (f == 21321 || f == 21325 || f == 21579 || f == 21581) compare_screen(f, run.ppu(), d.dir);
        if (f == 21535 || f == 21600 || f == 21965) compare_screen(f, run.ppu(), numbers);
        if (f == 22229) check(peek_u16(run.wram(), kDefeated) == 2, "$2865 = 2 nach dem zweiten Tod");
        if (f == 22258) check(!in_chain(run.wram(), kRobot3), "Slot 3 bei 22258 aus der Kette");
    }
    tallies.report();
    const std::vector<Hit> want = load_hits(d.dir / "oracle" / "hits.csv");
    check(!want.empty() && hits == want, evermore::format("Treffer wie hits.csv: {} von {}", hits.size(), want.size()));
    std::vector<std::pair<int, int>> sounds;
    for (const SoundCommand& s : run.sounds())
        if (s.cmd == kSoundSfx) sounds.emplace_back(s.frame, s.p0);
    std::string heard;
    for (const auto& [f, p] : sounds) heard += evermore::format(" {}:{:02X}", f, p);
    check(sounds == load_sounds(d.dir / "snd.txt"), "Klänge mit Bild wie snd.txt:" + heard);
    std::printf("     Zweige ohne Nachbau: %d, zuletzt %s\n", run.actors().unsupported(),
                run.actors().last_unsupported().c_str());
}

// Nur der Zufall aus dem Mitschnitt, die Wegsuche läuft wie im Spiel: Gegnerlogik, Lage, Blick und Ziel beider Roboter
// stimmen, bis die fertige Spur früher dasteht als im Original.
EVERMORE_TEST_DATA(fight_robots_with_random_only) {
    FightData d;
    Entry entry;
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("keine Europa-ROM unter " + rom_dir);
    if (!load_fight(rom_dir, d)) return;
    if (!load_entry(d, kStateFrame, entry)) return skip("state_21238_*.bin fehlt unter " + d.dir.string());
    const game::GameData data(std::move(rom), Sram{});
    FightRun run(data, d, kStateFrame, entry, false);
    if (!run.playable()) return check(false, "Spiel auf Karte 70 ab Bild 21238");
    Tallies tallies;
    while (run.frame() < kLastRandomOnly) {
        run.step();
        const auto* want = d.frames.at(run.frame());
        if (!want) return check(false, evermore::format("Bild {} fehlt in frames.bin", run.frame()));
        compare_figures(tallies, run.frame(), run.wram(), *want);
    }
    tallies.report();
}

// Ohne jede Naht, wie das Spiel selbst läuft: ab Prüfpunkt 78 (das Kampfskript ist zu Ende) laufen beide Roboter los,
// kommen in eine Linie mit dem Jungen, schießen und treffen ihn irgendwann.
EVERMORE_TEST_DATA(fight_robots_attack_in_play) {
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("keine Europa-ROM unter " + rom_dir);
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "78-kampf-beginn";
    std::vector<std::uint8_t> wram;
    PpuState base;
    bool static_frame = false;
    std::string err;
    if (!test::read_file(cp / "wram.bin", wram) || wram.size() != script::kWramSize ||
        !load_oracle_checkpoint(cp.wstring(), base, static_frame, err))
        return skip("Prüfpunkt 78 fehlt");
    const game::GameData data(std::move(rom), Sram{});
    game::FieldStage stage(data, *data.room(kStartMap), kFirstFreeFrame, wram, base);
    if (!stage.actors()) return check(false, "Spiel auf Karte 70 ab Prüfpunkt 78");
    constexpr std::array<std::uint16_t, 2> kRobots = {kRobot2, kRobot3};
    std::array<int, 2> attacks{}, walked{};
    std::array<std::uint16_t, 2> was{};
    int shots = 0;
    std::uint16_t ring = peek_u16(wram, kRing);
    for (int i = 0; i < kPlayFrames; ++i) {
        stage.step(0);
        const Bytes m = stage.wram();
        for (std::size_t r = 0; r < kRobots.size(); ++r) {
            const std::uint16_t now = peek_u16(m, kRobots[r] + 0x78u);
            attacks[r] += now == kAttacking && was[r] != kAttacking;
            was[r] = now;
            walked[r] += peek_u16(m, kRobots[r] + 0x1Au) != peek_u16(wram, kRobots[r] + 0x1Au);
        }
        shots += peek_u16(m, kRing) != ring;
        ring = peek_u16(m, kRing);
    }
    const int hp = peek_u16(stage.wram(), kBoy + 0x2Au);
    check(walked[0] > 0 && walked[1] > 0, "beide Roboter laufen");
    check(attacks[0] > 0 && attacks[1] > 0,
          evermore::format("beide Roboter greifen an: {} und {} Mal, {} Schüsse", attacks[0], attacks[1], shots));
    check(shots > 0 && hp < 30, evermore::format("der Junge wird getroffen: {} KP", hp));
    std::printf("     Zweige ohne Nachbau: %d, zuletzt %s\n", stage.actors()->unsupported(),
                stage.actors()->last_unsupported().c_str());
}

// $8FDAAD mit DP $4E = $FFFF (kein Steuerblock frei): $3C12,X ist $7F:3C11. Dort stehen hier die Werte von Karte 56
// (kein fertiger Weg); in Bank $7E läge an derselben Stelle "geradewegs" ($0200).
EVERMORE_TEST(fight_steering_without_block_reads_bank_7f) {
    constexpr std::uint16_t kFigure = 0x40AB, kSteered = 0x0800;
    std::vector<std::uint8_t> wram(0x20000, 0);
    write_u16(wram, 0x3C11, 0x0200);
    write_u16(wram, 0x13C11, 0x4800);
    wram[kFigure + 0x0E] = 1;  // Wartezähler der Animation: in diesem Takt kein Würfeln
    FigureRef figure(wram, kFigure);
    figure.set(ActorWord::MaxStep, 5);
    ControlBlocks(wram).steer(figure, 0xFFFF);
    check((figure.get(ActorWord::State) & kSteered) == 0, "kein fertiger Weg: +$10 Bit 11 wieder aus");
    check(figure.get(ActorWord::MaxStep) == 0, "geradeaus ohne Wurf: Schritt 0");
}

// Das geworfene Geschoss der Fluggegner im Dschungel ($90:D9E1, Takt $90DEBF): es fliegt gerade, steigt mit 24 und
// verliert je Takt eins, und verschwindet, wenn die Höhe unter den Boden fiele (nach 24k - k(k+1)/2 < 0, k = 48).
EVERMORE_TEST_DATA(fight_thrown_projectile_falls) {
    const std::vector<std::uint8_t> rom_bytes = test::load_europe_rom(rom_dir);
    if (rom_bytes.empty()) return skip("keine Europa-ROM unter " + rom_dir);
    script::Vm vm{Bytes(rom_bytes)};
    const SpriteRom rom(rom_bytes);
    const combat::CombatRom tables(rom_bytes);
    constexpr std::uint16_t kOwner = 0x3DE5, kRecord = 0xD9E1, kFacingRight = 4, kStart = 0x200;
    vm.w16(kOwner + static_cast<std::size_t>(ActorWord::X), kStart);
    vm.w16(kOwner + static_cast<std::size_t>(ActorWord::Y), kStart);
    ActorBlock owner;
    owner.set(ActorWord::X, kStart);
    owner.set(ActorWord::Y, kStart);
    owner.set(ActorWord::Facing, kFacingRight);
    clear_effect_list(vm.mem);
    Fight fight(vm.mem, rom, &tables);
    std::string unsupported;
    launch_projectile(vm.mem, rom, tables, fight, kOwner, owner, AnimLaunch{kRecord, 0, 0, 0}, unsupported);
    check(unsupported.empty(), "der Satz ist nachgebaut: " + unsupported);
    constexpr std::size_t kSlot = effect_list::kFirst, kSlotOwner = 0x10, kSlotX = 0x14, kSlotHeight = 0x18;
    int ticks = 0, peak = 0;
    std::uint16_t x = 0;
    std::vector<SpriteDraw> draws;
    while (vm.r16(kSlot + kSlotOwner) != 0 && ticks < 200) {
        x = vm.r16(kSlot + kSlotX);
        EffectTick tick{draws};
        tick_effects(vm.mem, rom, fight, tick);
        unsupported += tick.error + tick.unsupported;
        peak = std::max<int>(peak, vm.r16(kSlot + kSlotHeight));
        ++ticks;
    }
    check(unsupported.empty() && ticks == 48 && peak == 276,
          evermore::format("48 Takte, Scheitel 276: {} Takte, Scheitel {} {}", ticks, peak, unsupported));
    check((x >> 4) == kStart + 47 * 4, evermore::format("je Takt vier Pixel nach rechts: bei {}", x >> 4));
}

namespace {

// Map 89 from the west: the figure with character record $BDB2 (control type 2) in the recording of
// docs/slice/treibsand.md. The run starts at checkpoint 188 on map 91 and walks over.
constexpr int kEastState = 61126, kEastLast = 61800, kQuicksandPath = 89;
constexpr std::uint16_t kStandingFigure = 0x45A9, kStandingRecord = 0xBDB2, kHeldByScript = 0x0020;
constexpr std::uint16_t kSortKey = 0x84;  // sort key of the display list, belongs to the output (docs/plan.md, S10)

struct Standing {
    Tallies words;
    int passes = 0, animated = 0;  // passes compared, changes of its animation in the original
};

constexpr std::uint16_t kStandingState = kStandingFigure + static_cast<std::uint16_t>(ActorWord::State);

bool stands_there(Bytes wram) {
    return peek_u16(wram, kStandingFigure + static_cast<std::size_t>(ActorWord::Stats)) == kStandingRecord;
}

// Takes the hold bit off the figure as soon as it stands there.
std::vector<test::Poke> release_figure(const test::Recording& rec) {
    for (int f = kEastState; f <= kEastLast; ++f) {
        const auto* m = rec.frames.at(f);
        if (m && stands_there(*m))
            return {
                {f, kStandingState, static_cast<std::uint16_t>(peek_u16(*m, kStandingState) & ~kHeldByScript), false}};
    }
    return {};
}

// The block of the figure after every pass on map 89, as recorded or with the figure released.
Standing compare_standing(const game::GameData& data, const test::Recording& rec, const Entry& entry, bool free) {
    Standing out;
    test::ProbeRun run(data, rec, peek_u16(entry.wram, script::kMap), kEastState,
                       free ? release_figure(rec) : std::vector<test::Poke>{}, entry.wram, entry.base);
    if (!run.playable()) {
        check(false, "playable from checkpoint 188");
        return out;
    }
    std::uint16_t script = 0;
    while (run.tick() != rec.tick_of.at(kEastLast) && run.stage().report().halt.empty()) {
        run.step(run.keys());
        const auto* want = run.want();
        if (peek_u16(run.wram(), script::kMap) != kQuicksandPath || !want || !stands_there(*want)) continue;
        // The poke takes effect in the second pass on the map.
        if (free && out.passes == 0 && (peek_u16(run.wram(), kStandingState) & kHeldByScript)) continue;
        ++out.passes;
        out.animated += peek_u16(*want, kStandingFigure) != script;
        script = peek_u16(*want, kStandingFigure);
        for (std::uint16_t f = 0; f < actors::kNpcSize; f += 2) {
            if (f == kSortKey) continue;
            const std::uint16_t at = kStandingFigure + f;
            const bool held = free && at == kStandingState;
            out.words.add(evermore::format("figure +${:02X}", f), rec.last.at(run.tick()), peek_u16(run.wram(), at),
                          held ? peek_u16(*want, at) & ~kHeldByScript : peek_u16(*want, at));
        }
    }
    check(run.stage().report().halt.empty(), "no script stops: " + run.stage().report().halt);
    for (const std::string& gap : run.stage().actors()->gaps()) check(false, "not built: " + gap);
    return out;
}

}  // namespace

// Control type 2 ($8FD714) only plays the standing animation. In the recording a script holds the figure ($0020 in
// +$10), and a held one stands before the control type is looked up ($8FCC9A). So a second run takes the bit off: the
// figure then goes through the table $8FCB75 and has to do the same.
EVERMORE_TEST_DATA(fight_standing_enemy_matches_recording) {
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no Europe ROM in " + rom_dir);
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_EAST", std::filesystem::path("fight") / "east" / "run");
    const auto cp = dir.parent_path() / "oracle" / "188-east-back";
    test::Recording rec;
    Entry entry;
    bool static_frame = false;
    std::string err;
    if (!rec.load(dir, {{actors::kSpawnerFirst, 0x6186}}) ||
        !load_oracle_checkpoint(cp.wstring(), entry.base, static_frame, err) ||
        !test::read_file(cp / "wram.bin", entry.wram) || entry.wram.size() != script::kWramSize)
        return skip("recording missing in " + dir.string() + " (docs/slice/treibsand.md)");
    const game::GameData data(std::move(rom), Sram{});
    for (const bool free : {false, true}) {
        const Standing s = compare_standing(data, rec, entry, free);
        s.words.report();
        check(s.passes > 90 && s.animated > 10, evermore::format("{}: {} passes compared, {} animation steps",
                                                                 free ? "free" : "held", s.passes, s.animated));
    }
}

// $919CA6: a spell against the resistance +$1D of the value block. No recording has a spell on the boy.
EVERMORE_TEST_DATA(fight_spell_damage) {
    const auto image = test::load_europe_rom(rom_dir);
    if (image.empty()) return skip("no Europe ROM in " + rom_dir);
    const SpriteRom rom(image);
    const combat::CombatRom tables(image);
    std::vector<std::uint8_t> wram(script::kWramSize);
    constexpr std::uint16_t kRecord = 0x1000, kEnemy = actors::kNpcFirst;  // the record: any place in the RAM
    const auto on = [](std::uint16_t figure, ActorWord word) { return figure + static_cast<std::size_t>(word); };
    write_u16(wram, on(kBoy, ActorWord::Stats), kRecord);
    write_u16(wram, kRecord + 0x1D, 5);
    Fight fight(wram, rom, &tables);
    check(fight.enchant(kBoy, 27) == 22 && peek_u16(wram, on(kBoy, ActorWord::Field76)) == 22,
          "the boy: strength minus resistance, entered as damage");
    check(fight.enchant(kBoy, 3) == 1, "at least 1");
    check(fight.enchant(kBoy, 5000) == 999, "at most 999");
    struct Enemy {
        const char* name;
        std::uint16_t record, damage;
    };
    for (const Enemy& e : {Enemy{"Tar Skull, resistance 0", 0xD4D2, 100}, Enemy{"Maggot, 16 of 64", 0xD6D8, 75},
                           Enemy{"Sphere Bot, 64 of 64", 0xDB78, 1}, Enemy{"Bone Buzzard, weak", 0xD43E, 198}}) {
        write_u16(wram, on(kEnemy, ActorWord::Stats), e.record);
        const std::uint16_t damage = fight.enchant(kEnemy, 100);
        check(damage == e.damage, evermore::format("{}: {} of 100", e.name, damage));
    }
    Fight boosted(wram, rom, &tables, DamageCheat::On);
    write_u16(wram, on(kEnemy, ActorWord::Field76), 0);
    check(boosted.enchant(kEnemy, 100, kBoy) == combat::kMaxDamage &&
              peek_u16(wram, on(kEnemy, ActorWord::Field76)) == combat::kMaxDamage,
          "the boy's alchemy also gets 999 damage");
    check(boosted.enchant(kBoy, 27, kEnemy) == 22, "incoming spell damage is unchanged");
}
