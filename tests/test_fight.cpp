// Der erste Kampf auf Karte 70 nach dem Ringmenü (Bild 21239, secret-of-evermore-re docs/combat.md, "Prüfnähte") gegen
// den Mitschnitt je Bild: Angriff, Hieb, Trefferwurf, Schaden, Reaktion, Geschosse und die Gegnerlogik.
//
// Mitschnitt (EVERMORE_FIGHT, sonst <rom-ordner>/../fight/s7), erzeugt im Ordner secret-of-evermore-re mit
//   uv run python tools/field/combat_probe.py <re-evermore>/.local/fight/s7 <re-evermore>/.local/oracle
//     92-ring-seite-bazooka-munition kampf-sieg CMB_FROM=21210 CMB_TO=22400
//     CMB_STATE=21238,21321,21325,21531,21579,21581
//     CMB_DUMP=0000-01FF,0A00-0BFF,0E00-0FFF,2200-29FF,3364-3DE4,3DE5-4E88,4E89-50A6,6387-66FF
//     CMB_EXEC=8FB99B,8FBA2C,8FBA37,8FBA39,8FC021,8FC02E
// (CMB_DUMP wie kRanges). Daraus state_21238_*.bin (Einstieg), frames.bin (WRAM je Bild), rng.txt, snd.txt,
// oracle/trace.csv (Tasten und Zufall) und oracle/hits.csv.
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
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "e2e_trace.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "gfx/png.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "scene/player.h"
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
constexpr int kLastFrame = 22228;  // der Tod des zweiten Roboters; danach Siegesszene (P5)
// Bis hierher reicht allein der Zufall: ab Bild 21761 läuft Roboter 3 die früher geglättete Spur.
constexpr int kLastRandomOnly = 21760;
constexpr std::size_t kSearchBlock = 0x3BC3, kSearchPhase = 0x3BC5, kRngBytes = 8;
constexpr int kSearchRound = 48;  // sechs Steuerblöcke in acht Phasen

// WRAM-Bereiche je Bild in frames.bin (CMB_DUMP des Laufs).
constexpr std::array<std::array<std::size_t, 2>, 8> kRanges = {{{0x0000, 0x01FF},
                                                                {0x0A00, 0x0BFF},
                                                                {0x0E00, 0x0FFF},
                                                                {0x2200, 0x29FF},
                                                                {0x3364, 0x3DE4},
                                                                {0x3DE5, 0x4E88},
                                                                {0x4E89, 0x50A6},
                                                                {0x6387, 0x66FF}}};

constexpr std::uint16_t kBoy = 0x4E89, kRobot2 = 0x3F01, kRobot3 = 0x3F8F;
// Prüfpunkt 78: das Bild, ab dem der Kampf frei läuft, und wie lange der Lauf ohne Nähte spielt (60 s).
constexpr int kFirstFreeFrame = 20155, kPlayFrames = 3000;
constexpr std::uint16_t kAttacking = 7;  // +$78
constexpr std::size_t kAmmo = 0x2345, kEffects = 0x6387, kEffectSize = 0x2C, kRing = 0x0EC4;

// Ein Bild aus frames.bin als Abbild mit den aufgezeichneten Bereichen, der Rest 0.
class Frames {
public:
    bool load(const std::filesystem::path& path) {
        std::vector<std::uint8_t> data;
        if (!evermore::test::read_file(path, data)) return false;
        std::size_t body = 0;
        for (const auto& r : kRanges) body += r[1] - r[0] + 1;
        for (std::size_t at = 0; at + 4 + body <= data.size(); at += 4 + body) {
            std::vector<std::uint8_t> wram(script::kWramSize, 0);
            std::size_t from = at + 4;
            for (const auto& r : kRanges) {
                std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(from), r[1] - r[0] + 1,
                            wram.begin() + static_cast<std::ptrdiff_t>(r[0]));
                from += r[1] - r[0] + 1;
            }
            frames_[static_cast<int>(peek_u32(data, at))] = std::move(wram);
        }
        return !frames_.empty();
    }
    const std::vector<std::uint8_t>* at(int frame) const {
        const auto it = frames_.find(frame);
        return it == frames_.end() ? nullptr : &it->second;
    }

private:
    std::map<int, std::vector<std::uint8_t>> frames_;
};

struct Hit {
    int frame = 0;
    std::uint16_t who = 0;
    int before = 0, after = 0;
    bool operator==(const Hit&) const = default;
};

std::vector<Hit> load_hits(const std::filesystem::path& path) {
    std::vector<Hit> out;
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);  // Kopf
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::array<std::string, 5> cell;
        for (std::string& c : cell) std::getline(s, c, ',');
        const Hit h{std::stoi(cell[0]), static_cast<std::uint16_t>(std::stoul(cell[2], nullptr, 16)),
                    std::stoi(cell[3]), std::stoi(cell[4])};
        if (h.frame <= kLastFrame) out.push_back(h);
    }
    return out;
}

// Klangkommandos $04 der Animationen im Mitschnitt, ohne "Ladung voll" ($18, kommt mit P7).
std::vector<std::pair<int, int>> load_sounds(const std::filesystem::path& path) {
    std::vector<std::pair<int, int>> out;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string pc, cmd, p0;
        s >> frame >> pc >> cmd >> p0;
        if (frame < kFirstPass || frame > kLastFrame || cmd != "04" || p0 == "18") continue;
        out.emplace_back(frame, static_cast<int>(std::stoul(p0, nullptr, 16)));
    }
    return out;
}

struct FightData {
    Frames frames;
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
        if (!bad++) first = std::format("zuerst Bild {}: {:X} statt {:X}", frame, got, want);
    }
    std::string text(const std::string& what) const {
        return std::format("{}: {} von {} gleich{}", what, seen - bad, seen, bad ? ", " + first : "");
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
            stage_.actors()->idle_search = [this](std::span<const std::uint8_t> wram, int done) {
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
    std::span<const SoundCommand> sounds() const { return stage_.sounds(); }
    const FieldActors& actors() const { return *stage_.actors(); }

private:
    // Weiter, bis der Zeiger der Suche und der Zufall stehen wie am Ende dieses Bildes. Trifft der Zufall in zwei
    // Runden nicht, genügt der Zeiger.
    bool searches(std::span<const std::uint8_t> wram, int done) const {
        const auto* want = d_.frames.at(now_);
        if (!want) return done < kSearchRound;
        const bool cursor = peek_u16(wram, kSearchBlock) == peek_u16(*want, kSearchBlock) &&
                            peek_u16(wram, kSearchPhase) == peek_u16(*want, kSearchPhase);
        const bool dice = std::equal(want->begin() + script::kRng, want->begin() + script::kRng + kRngBytes,
                                     wram.begin() + script::kRng);
        if (cursor && (dice || done >= 2 * kSearchRound)) return false;
        return done < 3 * kSearchRound;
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
            t.add(std::format("Geschossplätze +${:02X}", off), frame, peek_u16(got, at + off),
                  peek_u16(want, at + off));
    }
}

void compare_hits(std::vector<Hit>& hits, int frame, Bytes got, std::array<int, 3>& hp) {
    constexpr std::array<std::uint16_t, 3> kWho = {kBoy, kRobot2, kRobot3};
    for (std::size_t i = 0; i < kWho.size(); ++i) {
        const int now = peek_u16(got, kWho[i] + 0x2Au);
        if (now != hp[i]) hits.push_back({frame, kWho[i], hp[i], now});
        hp[i] = now;
    }
}

// Sprites eines Bilds gegen den Abzug: OAM und die Sprite-Zeichen $C000-$FFFF.
void compare_sprites(int frame, const PpuState& got, const std::filesystem::path& dir, bool required) {
    PpuState want;
    if (!load_state(dir, frame, want)) return check(false, std::format("state_{} fehlt", frame));
    int oam = 0, vram = 0;
    for (std::size_t i = 0; i < want.oam.size(); ++i) oam += got.oam[i] != want.oam[i];
    for (std::size_t i = 0xC000; i < want.vram.size(); ++i) vram += got.vram[i] != want.vram[i];
    const std::string text =
        std::format("Bild {}: OAM {} Byte anders, Sprite-Zeichen {} Byte anders", frame, oam, vram);
    if (required)
        check(oam == 0 && vram == 0, text);
    else
        std::printf("     %s\n", text.c_str());
}

// Ein Prüfpunkt des Slice-Orakels im Kampf: Bild und Speicher, als Bericht, und das eigene Bild als PNG.
void report_checkpoint(const std::string& rom_dir, const char* name, const PpuState& got) {
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / name;
    Image want;
    PpuState dump;
    bool static_frame = false;
    std::string err;
    if (!load_png((cp / "screen.png").wstring(), want, err) ||
        !load_oracle_checkpoint(cp.wstring(), dump, static_frame, err))
        return;
    const Image img = render(got);
    int pixels = 0, vram = 0, cgram = 0, oam = 0;
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x) pixels += img.at(x, y) != want.at(x, y);
    for (std::size_t i = 0; i < dump.vram.size(); ++i) vram += got.vram[i] != dump.vram[i];
    for (std::size_t i = 0; i < dump.cgram.size(); ++i) cgram += got.cgram[i] != dump.cgram[i];
    for (std::size_t i = 0; i < dump.oam.size(); ++i) oam += got.oam[i] != dump.oam[i];
    std::printf("     %s: %d Pixel, VRAM %d, CGRAM %d, OAM %d anders\n", name, pixels, vram, cgram, oam);
    const auto out = std::filesystem::path(rom_dir).parent_path() / "fight" / "bilder";
    std::error_code ec;
    std::filesystem::create_directories(out, ec);
    save_png(img, (out / (std::string(name) + ".png")).wstring());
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
    Tallies tallies;
    std::vector<Hit> hits;
    std::array<int, 3> hp = {30, 30, 30};
    while (run.frame() < kLastFrame) {
        run.step();
        const int f = run.frame();
        const auto* want = d.frames.at(f);
        if (!want) return check(false, std::format("Bild {} fehlt in frames.bin", f));
        compare_figures(tallies, f, run.wram(), *want);
        compare_effects(tallies, f, run.wram(), *want);
        compare_hits(hits, f, run.wram(), hp);
        // Roboterschüsse vor der ersten Schadenszahl: danach belegen die Zahlen (P6) Sprite-Plätze.
        if (f == 21321 || f == 21325) compare_sprites(f, run.ppu(), d.dir, true);
        if (f == 21581) report_checkpoint(rom_dir, "93-kampf-roboter-1-besiegt", run.ppu());
        if (f == kLastFrame) report_checkpoint(rom_dir, "94-kampf-roboter-2-besiegt", run.ppu());
    }
    tallies.report();
    const std::vector<Hit> want = load_hits(d.dir / "oracle" / "hits.csv");
    check(!want.empty() && hits == want, std::format("Treffer wie hits.csv: {} von {}", hits.size(), want.size()));
    std::vector<std::pair<int, int>> sounds;
    for (const SoundCommand& s : run.sounds())
        if (s.cmd == kSoundSfx && s.p0 != 0x18) sounds.emplace_back(s.frame, s.p0);
    std::string heard;
    for (const auto& [f, p] : sounds) heard += std::format(" {}:{:02X}", f, p);
    check(sounds == load_sounds(d.dir / "snd.txt"), "Klänge der Animationen mit Bild wie snd.txt:" + heard);
    std::printf("     Zweige ohne Nachbau: %d, zuletzt %s\n", run.actors().unsupported(),
                run.actors().last_unsupported().c_str());
}

// Der Schuss der Bazooka (21579) und sein Treffer (21581): Einstieg bei 21531, nach der ersten Schadenszahl. Die
// Zahlen (P6) belegen im Original Sprite-Plätze, die der Lauf ab 21238 deshalb später anders vergibt; ab hier stehen
// Figuren und Geschosse wieder in denselben Plätzen wie im Original.
EVERMORE_TEST_DATA(fight_shot_sprites_match) {
    FightData d;
    Entry entry;
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("keine Europa-ROM unter " + rom_dir);
    if (!load_fight(rom_dir, d)) return;
    constexpr int kAfterNumber = 21531;
    if (!load_entry(d, kAfterNumber, entry)) return skip("state_21531_*.bin fehlt unter " + d.dir.string());
    const game::GameData data(std::move(rom), Sram{});
    FightRun run(data, d, kAfterNumber, entry);
    if (!run.playable()) return check(false, "Spiel auf Karte 70 ab Bild 21531");
    while (run.frame() < 21581) {
        run.step();
        if (run.frame() == 21579 || run.frame() == 21581) compare_sprites(run.frame(), run.ppu(), d.dir, true);
    }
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
        if (!want) return check(false, std::format("Bild {} fehlt in frames.bin", run.frame()));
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
          std::format("beide Roboter greifen an: {} und {} Mal, {} Schüsse", attacks[0], attacks[1], shots));
    check(shots > 0 && hp < 30, std::format("der Junge wird getroffen: {} KP", hp));
    std::printf("     Zweige ohne Nachbau: %d, zuletzt %s\n", stage.actors()->unsupported(),
                stage.actors()->last_unsupported().c_str());
}
