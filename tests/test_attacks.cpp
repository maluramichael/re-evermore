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
//
// The tar skull ($8FD6BF) comes from the bug mazes instead: EVERMORE_BUGMUCK, else <rom folder>/../fight/bugmuck, with
// the commands of docs/slice/kaefernest.md. There the slots of the segments ($58AF, sprite/segments.h) and the sprites
// on screen are compared as well, and the picture where the recording has one (shot_<frame>.rgb).
// From there comes the cast of Flash too (run-flash): the keys of the ring frame by frame, then the cast with the slots
// of the effect scripts and the colors.
// The spells of map 24, Acid Rain, Storm and Flash, come from EVERMORE_THRAXX, else <rom folder>/../fight/thraxx
// (docs/slice/thraxx.md). The scripts of these fights never stop, so the run goes on from their slots.
// EVERMORE_ATTACKS_SHOTS=<folder> saves the engine's picture of every pass.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "core/bytes.h"
#include "game/game_data.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "picture_file.h"
#include "probe_run.h"
#include "scene/actors.h"
#include "scene/effects.h"
#include "script/memory.h"
#include "script/text_box.h"
#include "sprite/segments.h"
#include "support.h"
#include "world/path.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr int kJungle = 56, kEntry = 27340;
constexpr int kTarPits = 103, kTarPitsEntry = 65649;
constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;
constexpr int kFlashEntry = 68901;
constexpr int kThraxxMap = 24;
struct Frames {
    int entry, last;
};
constexpr Frames kThraxxFight = {77569, 85948}, kVictory = {85955, 87840};
constexpr Frames kRain = {79855, 80240}, kStorm = {90870, 91120}, kSpellFlash = {92300, 92560};
constexpr std::uint16_t kPlant = 0x41C7, kFlyerA = 0x40AB, kFlyerB = 0x3E73, kTarSkull = 0x3DE5;
constexpr std::uint16_t kFlashedSkull = 0x41C7, kThraxx = 0x3F01, kColeoptera = 0x3F01;
constexpr std::uint16_t kLeftArm = actors::kNpcFirst, kRightArm = kLeftArm + actors::kNpcSize;
constexpr std::size_t kChain = 0x3DDF, kNext = 0x5E, kHp = 0x2A, kState = 0x78, kFigureBytes = 0x8E;
// +$84: Sortierschlüssel der Anzeigeliste ($8FC708), gehört der Ausgabe (docs/plan.md, S10).
constexpr std::size_t kSortKey = 0x84;
constexpr std::uint16_t kAttacking = 7;  // +$78
// Erfahrung ($0A49, 32 Bit) und Geld ($0AC6).
constexpr std::array<std::size_t, 3> kRewards = {0x0A49, 0x0A4B, 0x0AC6};
// The two rows of the message window (BG3 row $14) in the picture, 256 pixels wide.
constexpr int kTextFrom = 160 * 256, kTextPixels = 16 * 256;
constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::size_t kEffectSlots = 0x3364, kEffectSlotsEnd = 0x3914;  // both lists of scene/effect_script

// Where a recording lies and the state it starts from.
struct Source {
    std::filesystem::path recording, checkpoint;
    int map, entry;
    bool own_state;  // the recording has the state of the entry frame, else it is the one of the checkpoint
    std::vector<test::FightFrames::Range> extra;  // DTH_EXTRA, compared word by word too
    // The tiles of a sprite lie in the slot that was not used for the longest time. With a ring in the recording that
    // depends on the entry the ring stood on before the checkpoint, which the engine cannot know: then the numbers of
    // the tiles are left out, the pictures show that the right ones are in the slots.
    bool same_tile_slots = true;
    int last = 0;  // the frame to stop at, 0: the end of the recording
    // Colors and picture are compared after this frame: at the entry the original may have some on the way to the PPU
    // that its WRAM does not show.
    int first_picture = 0;
    std::set<int> apart;  // last frames of passes that are not compared, the case says why
};

struct Attacker {
    std::string name;
    std::vector<std::uint16_t> figures;
    int attacks;
};

// Was der Mitschnitt zeigen muss, damit er den Angriff belegt: so viele Angriffe beginnen je Angreifer, so oft sinken
// KP, so viele Durchläufe werden verglichen.
struct Case {
    std::string name;
    std::vector<test::Poke> pokes;
    int passes;
    std::vector<Attacker> attackers;
    int hits;
};

Source jungle(const std::string& rom_dir, const std::string& name) {
    return {test::dump_dir(rom_dir, "EVERMORE_ATTACKS", "attacks") / name,
            test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "123-dschungel-schritte-2",
            kJungle,
            kEntry,
            true,
            {}};
}

Source tar_pits(const std::string& rom_dir) {
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_BUGMUCK", std::filesystem::path("fight") / "bugmuck");
    return {dir / "run-fight",
            dir / "oracle" / "189-tar-pits",
            kTarPits,
            kTarPitsEntry,
            false,
            {{segments::kSlotFirst, segments::kSlotEnd - 1u}, {segments::kSlotEnd, 0x6186}}};
}

Source flash(const std::string& rom_dir) {
    Source from = tar_pits(rom_dir);
    from.recording = from.recording.parent_path() / "run-flash";
    from.checkpoint = from.checkpoint.parent_path() / "194-flash-before";
    from.entry = kFlashEntry;
    from.same_tile_slots = false;
    return from;
}

// A part of a fight on map 24.
Source map_24(const std::string& rom_dir, const char* run, const char* checkpoint, Frames frames) {
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_THRAXX", std::filesystem::path("fight") / "thraxx");
    Source from{dir / run, dir / "oracle" / checkpoint, kThraxxMap, frames.entry, true, {}};
    from.last = frames.last;
    from.first_picture = frames.entry + 1;
    return from;
}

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

// oam.bin (DTH_OAM): the sprites at the end of every frame.
std::map<int, std::vector<std::uint8_t>> recorded_sprites(const std::filesystem::path& path) {
    constexpr std::size_t kOam = 0x220;
    std::map<int, std::vector<std::uint8_t>> out;
    std::vector<std::uint8_t> data;
    if (!test::read_file(path, data)) return out;
    for (std::size_t at = 0; at + 4 + kOam <= data.size(); at += 4 + kOam) {
        const auto first = data.begin() + static_cast<std::ptrdiff_t>(at + 4);
        out[static_cast<int>(peek_u32(data, at))] = {first, first + kOam};
    }
    return out;
}

class Compare {
public:
    Compare(const Case& c, const Source& from)
        : case_(c), from_(from), sprites_(recorded_sprites(from.recording / "oam.bin")) {}
    void add(const test::ProbeRun& run, const test::Recording& rec) {
        const auto* want = run.want();
        if (!want) {
            ++missing_;
            return;
        }
        if (from_.apart.count(run.frame()) != 0) return events(*want);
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
        for (std::size_t at = kEffectSlots; at < kEffectSlotsEnd; at += 2)
            note(evermore::format("effect script ${:04X}", at), run, peek_u16(got, at), peek_u16(*want, at));
        for (const std::size_t at : kRewards)
            note(evermore::format("${:04X}", at), run, peek_u16(got, at), peek_u16(*want, at));
        if (!from_.extra.empty())
            for (std::size_t at = segments::kSlotFirst; at < segments::kSlotEnd; at += 2)
                note(evermore::format("slot ${:04X}", at), run, peek_u16(got, at), peek_u16(*want, at));
        if (!sprites_.empty()) note("sprites that differ", run, sprites_that_differ(run), 0);
        if (run.frame() > from_.first_picture) add_pixels(run, rec.first.at(run.tick()));
        if (const char* folder = std::getenv("EVERMORE_ATTACKS_SHOTS"))
            save_png(render(run.stage().ppu()),
                     (std::filesystem::path(folder) / evermore::format("{}.png", run.frame())).wstring());
        events(*want);
    }
    // A pass has a frame more when a message opens or closes, in the engine too: its first step is the first frame of
    // the pass, the second step the next one. The engine has no lost frames, there the first one counts. After a ring
    // the picture is the one of the last frame.
    void add_pixels(const test::ProbeRun& run, int first) {
        step_ = run.tick() == tick_ ? step_ + 1 : 0;
        tick_ = run.tick();
        Image picture = render(run.stage().ppu());
        // The original still sets the text in the frame a message opens: its rows count from the next frame on.
        const bool text_half_set = step_ != 0;
        if (text_half_set) std::fill_n(picture.pixels.begin() + kTextFrom, kTextPixels, kBlack);
        int fewest = -1;
        for (const int frame : {std::min(first + step_, run.frame()), run.frame()}) {
            std::vector<std::uint8_t> shot;
            if (!test::read_file(from_.recording / evermore::format("shot_{}.rgb", frame), shot)) continue;
            if (text_half_set) std::fill_n(shot.begin() + 3 * kTextFrom, 3 * kTextPixels, std::uint8_t{0});
            const int differ = test::pixels_that_differ(picture, shot);
            if (fewest < 0 || differ < fewest) fewest = differ;
        }
        if (fewest >= 0) note("pixels that differ", run, static_cast<unsigned>(fewest), 0);
    }
    // The colors in a frame of the pass. In a pass that took the original two frames, the second one already has the
    // colors of the next pass.
    void add_colors(const test::ProbeRun& run, const test::Recording& rec) {
        unsigned fewest = 256;
        for (int frame = rec.first.at(run.tick()); frame <= run.frame(); ++frame) {
            const auto it = rec.cgram.find(frame);
            if (it != rec.cgram.end()) fewest = std::min(fewest, colors_that_differ(run.stage().ppu(), it->second));
        }
        if (run.frame() > from_.first_picture) note("colors that differ", run, fewest, 0);
    }
    // Angriffe und Treffer, wie sie im Mitschnitt stehen.
    void events(const std::vector<std::uint8_t>& want) {
        std::vector<std::uint16_t> figures = {kBoy, kDog};
        for (const Attacker& a : case_.attackers)
            for (const std::uint16_t e : a.figures)
                if (e != kDog) figures.push_back(e);
        for (const std::uint16_t e : figures) {
            const std::uint16_t state = peek_u16(want, e + kState), hp = peek_u16(want, e + kHp);
            if (seen_.count(e) != 0) {
                if (e != kBoy && state == kAttacking && seen_[e].first != kAttacking) ++attacks_[e];
                if (hp < seen_[e].second) ++hits_;
            }
            seen_[e] = {state, hp};
        }
    }
    void report() {
        const Case& c = case_;
        check(passes_ == c.passes && missing_ == 0,
              evermore::format("{}: {} Durchläufe verglichen (erwartet {}), {} ohne Abzug", c.name, passes_, c.passes,
                               missing_));
        for (const Attacker& a : c.attackers) {
            int attacks = 0;
            for (const std::uint16_t e : a.figures) attacks += attacks_[e];
            check(attacks == a.attacks,
                  evermore::format("{}: {} attacks of {} (expected {})", c.name, attacks, a.name, a.attacks));
        }
        check(hits_ == c.hits, evermore::format("{}: {} hits (expected {})", c.name, hits_, c.hits));
        int bad = 0, values = 0, shown = 0;
        // Die abweichenden Felder in der Reihenfolge, in der sie zuerst abweichen.
        std::multimap<std::uint16_t, std::string> differ;
        for (const auto& [name, t] : fields_) {
            bad += t.bad;
            values += t.seen;
            if (t.bad)
                differ.emplace(t.tick,
                               evermore::format("{}: {} von {} gleich, {}", name, t.seen - t.bad, t.seen, t.first));
        }
        for (const auto& [tick, text] : differ)
            if (++shown <= 20) check(false, text);
        check(bad == 0 && values > 0,
              evermore::format("{}: {} von {} Werten gleich dem Original", c.name, values - bad, values));
    }

private:
    static void copy_tiles(const PpuState& from, PpuState& to) {
        for (std::size_t at = 0; at < 4 * 128; at += 4) {
            to.oam[at + 2] = from.oam[at + 2];
            to.oam[at + 3] = static_cast<std::uint8_t>((to.oam[at + 3] & 0xFE) | (from.oam[at + 3] & 1));
        }
    }
    // Colors of the map and of the palettes that a sprite on screen uses. A ring loads the others back from a buffer
    // of the original that the engine does not have (scene/ring_snes.h).
    static unsigned colors_that_differ(const PpuState& got, const std::array<std::uint16_t, 256>& want) {
        constexpr std::size_t kObj = 128, kHidden = 0xE0;
        std::array<bool, 8> used{};
        for (std::size_t at = 0; at < 4 * 128; at += 4)
            if (got.oam[at + 1] != kHidden) used[(got.oam[at + 3] >> 1) & 7] = true;
        unsigned differ = 0;
        for (std::size_t i = 0; i < want.size(); ++i)
            if (i < kObj || used[(i - kObj) / 16]) differ += got.cgram[i] != want[i];
        return differ;
    }
    // At the end of the pass, or one frame later where the original did not finish in time (when the boy gets a level).
    unsigned sprites_that_differ(const test::ProbeRun& run) const {
        unsigned fewest = 128;
        for (const int frame : {run.frame(), run.frame() + 1}) {
            const auto it = sprites_.find(frame);
            if (it == sprites_.end()) continue;
            PpuState want = run.stage().ppu();
            std::copy(it->second.begin(), it->second.end(), want.oam.begin());
            if (!from_.same_tile_slots) copy_tiles(run.stage().ppu(), want);
            fewest = std::min(fewest, static_cast<unsigned>(test::oam_differs(run.stage().ppu(), want)));
        }
        return fewest;
    }
    void note(const std::string& name, const test::ProbeRun& run, unsigned got, unsigned want) {
        Tally& t = fields_[name];
        ++t.seen;
        if (got != want && !t.bad++) {
            t.tick = run.tick();
            t.first = evermore::format("zuerst Takt {:04X}: {:X} statt {:X}", run.tick(), got, want);
        }
    }
    const Case& case_;
    const Source& from_;
    std::map<int, std::vector<std::uint8_t>> sprites_;  // frame -> OAM, where the recording has it
    std::map<std::string, Tally> fields_;
    std::map<std::uint16_t, std::pair<std::uint16_t, std::uint16_t>> seen_;  // Figur -> +$78, KP
    std::map<std::uint16_t, int> attacks_;
    int passes_ = 0, missing_ = 0, hits_ = 0;
    int step_ = 0;  // of the pass tick_
    std::uint16_t tick_ = 0;
};

// Klänge $04 des Mitschnitts nach dem Einstieg bis Bild last, in ihrer Reihenfolge.
std::vector<int> recorded_sounds(const std::filesystem::path& path, int entry, int last) {
    std::vector<int> out;
    std::ifstream in(path);
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string pc, cmd, p0;
        s >> frame >> pc >> cmd >> p0;
        if (frame > entry && frame <= last && cmd == "04") out.push_back(static_cast<int>(std::stoul(p0, nullptr, 16)));
    }
    return out;
}

// The state the run starts from.
bool load_entry(const Source& from, std::vector<std::uint8_t>& wram, PpuState& base) {
    bool static_frame = false;
    std::string err;
    if (!load_oracle_checkpoint(from.checkpoint.wstring(), base, static_frame, err)) return false;
    if (from.own_state && !test::load_recorded_state(from.recording, from.entry, base)) return false;
    const auto file = from.own_state ? from.recording / evermore::format("state_{}_wram.bin", from.entry)
                                     : from.checkpoint / "wram.bin";
    return test::read_file(file, wram) && wram.size() == script::kWramSize;
}

// One pass with the keys of the recording, together with the ring if it opens one: the pass counter stands still there,
// so its keys come frame by frame. False when the ring outlasts the recording.
bool step_pass(test::ProbeRun& run, test::Recording& rec) {
    int ring_frame = 0;
    for (;;) {
        const std::uint16_t before = run.tick();
        const bool in_ring = run.stage().script_map()->in_ring();
        if (in_ring && ring_frame == 0) ring_frame = rec.first.at(before);
        run.step(in_ring ? rec.trace.held[++ring_frame] : run.keys());
        if (in_ring && run.tick() == before) {
            if (rec.trace.row(ring_frame) == nullptr) return false;
            continue;
        }
        if (!run.stage().script_map()->in_ring()) return true;  // else the original goes on in this pass afterwards
    }
}

void run_case(const std::string& rom_dir, const Case& c, const Source& from) {
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("keine Europa-ROM unter " + rom_dir);
    const std::filesystem::path& dir = from.recording;
    test::Recording rec;
    PpuState base;
    std::vector<std::uint8_t> wram;
    if (!rec.load(dir, from.extra) || !load_entry(from, wram, base))
        return skip("Angriffs-Mitschnitt fehlt unter " + dir.string() + " (Kopf von tests/test_attacks.cpp)");
    if (rec.search.empty()) return check(false, "search.txt fehlt unter " + dir.string());
    const game::GameData data(std::move(rom), Sram{});
    test::ProbeRun run(data, rec, from.map, from.entry, c.pokes, wram, base);
    if (!run.playable()) return check(false, evermore::format("map {} playable from frame {}", from.map, from.entry));
    Compare compare(c, from);
    std::vector<int> sounds;
    std::size_t heard = run.stage().sounds().size();
    const std::uint16_t end = from.last != 0 ? rec.tick_of.at(from.last) : rec.tick_of.rbegin()->second;
    // Der letzte Durchlauf des Mitschnitts kann unvollständig sein.
    while (run.tick() + 1 < end) {
        if (!step_pass(run, rec)) return check(false, c.name + ": the ring never closes");
        const evermore::span<const SoundCommand> all = run.stage().sounds();
        for (; heard < all.size(); ++heard)
            if (all[heard].cmd == 0x04) sounds.push_back(all[heard].p0);
        compare.add(run, rec);
        compare.add_colors(run, rec);
        if (!run.stage().report().halt.empty()) break;
    }
    check(run.stage().report().halt.empty(), "keine Skript-VM hält an: " + run.stage().report().halt);
    for (const std::string& gap : run.stage().actors()->gaps()) check(false, "nicht nachgebaut: " + gap);
    compare.report();
    const auto last = rec.last.find(run.tick());
    const std::vector<int> want =
        recorded_sounds(dir / "snd.txt", from.entry, last == rec.last.end() ? from.entry : last->second);
    check(!sounds.empty() && sounds == want,
          evermore::format("{}: {} Klänge wie snd.txt ({} im Original)", c.name, sounds.size(), want.size()));
}

}  // namespace

EVERMORE_TEST_DATA(attacks_of_plant_and_dog_match_recording) {
    run_case(rom_dir, {"plant", {}, 1359, {{"plant", {kPlant}, 2}, {"dog", {kDog}, 3}}, 4}, jungle(rom_dir, "plant"));
}

EVERMORE_TEST_DATA(attacks_of_flyers_match_recording) {
    const auto at = [](std::size_t address, std::uint16_t value) { return test::Poke{27345, address, value, false}; };
    run_case(rom_dir,
             {"flyers",
              {at(0x40C5, 0x1F8), at(0x40C7, 0x3C8), at(0x40EB, 0), at(0x3E8D, 0x228), at(0x3E8F, 0x398), at(0x3EB3, 0),
               at(0x4EB3, 99), at(0x4F61, 99)},
              1159,
              {{"plant", {kPlant}, 2}, {"flyers", {kFlyerA, kFlyerB}, 4}, {"dog", {kDog}, 5}},
              8},
             jungle(rom_dir, "flyers"));
}

// $80ADEF, with the cases where one axis is exactly twice as long as the other.
EVERMORE_TEST(attacks_turn_to_eight_directions) {
    struct Turn {
        int dx, dy, facing;
    };
    const std::vector<Turn> turns = {{0, 0, 4},     {0, 9, 8},     {0, -9, 0},   {9, 0, 4},      {-9, 0, 12},
                                     {10, 10, 6},   {-10, 10, 10}, {10, -10, 2}, {-10, -10, 14}, {10, 20, 6},
                                     {10, 21, 8},   {20, 10, 4},   {19, 10, 6},  {-20, 10, 12},  {10, -20, 0},
                                     {10, -19, 2},  {20, -10, 2},  {21, -10, 4}, {-20, -10, 14}, {-21, -10, 12},
                                     {-10, -20, 0}, {-10, -19, 14}};
    for (const Turn& t : turns) {
        const int got = compass(static_cast<std::uint16_t>(t.dx), static_cast<std::uint16_t>(t.dy));
        check(got == t.facing, evermore::format("({}, {}): direction {} (expected {})", t.dx, t.dy, got, t.facing));
    }
}

// The whole fight with the tar skull of docs/slice/kaefernest.md, from the frame it comes into view to its death.
EVERMORE_TEST_DATA(attacks_of_tar_skull_match_recording) {
    run_case(rom_dir, {"tar skull", {}, 1534, {{"tar skull", {kTarSkull}, 4}}, 13}, tar_pits(rom_dir));
}

// Flash on a tar skull (docs/slice/ringmenue.md, "Casting a formula"): the ring, the target, the ball, the damage and
// the flicker.
EVERMORE_TEST_DATA(attacks_flash_cast_matches_recording) {
    run_case(rom_dir, {"Flash", {}, 402, {{"tar skull", {kFlashedSkull}, 0}}, 1}, flash(rom_dir));
}

// The whole fight against Thraxx (docs/slice/thraxx.md), from the first larvae to the last hit on the heart: the ribs
// open four times, larvae hatch, die and give the way free. Not compared are the pass in which the recording gives boy
// and dog 999 HP back, and three passes after a shake of the camera that is one pixel off: its random number takes a
// carry the engine does not have (ScriptMap::finish_pass).
EVERMORE_TEST_DATA(attacks_thraxx_fight_matches_recording) {
    const auto full = [](std::size_t address) { return test::Poke{82403, address, 999, false}; };
    Source from = map_24(rom_dir, "run-fight", "204-thraxx-larvae", kThraxxFight);
    from.apart = {82404, 82937, 84974, 84998};
    run_case(rom_dir,
             {"Thraxx",
              {full(0x0A35), full(0x4EB3), full(0x0A7F), full(0x4F61)},
              8357,
              {{"arms", {kLeftArm, kRightArm}, 40}},
              54},
             from);
}

// The victory: script command $93 ends the larvae, the explosions, the Spider's Claw, the boy is under control again.
// Not compared are a pass after such a shake and two that took the original several frames, where the recording has the
// picture of the last one with the colors of the next pass.
EVERMORE_TEST_DATA(attacks_thraxx_victory_matches_recording) {
    Source from = map_24(rom_dir, "run-victory", "211-thraxx-dead", kVictory);
    from.first_picture = 85963;  // until then the flash of the hit on the heart is only in the original's PPU
    from.apart = {86165, 86200, 87100};
    run_case(rom_dir, {"victory", {}, 1528, {{"Thraxx", {kThraxx}, 0}}, 1}, from);
}

// Thraxx casts Acid Rain on boy and dog (docs/slice/thraxx.md, "Acid Rain"): from shortly before the cast until the
// damage numbers are gone.
EVERMORE_TEST_DATA(attacks_acid_rain_cast_matches_recording) {
    run_case(rom_dir, {"Acid Rain", {}, 383, {{"Thraxx", {kThraxx}, 0}}, 2},
             map_24(rom_dir, "run-fight", "210-thraxx-rain", kRain));
}

// Coleoptera casts Storm on boy and dog (docs/slice/thraxx.md, "Storm"): from shortly before the cast until the message
// and the damage numbers are gone.
EVERMORE_TEST_DATA(attacks_storm_cast_matches_recording) {
    run_case(rom_dir, {"Storm", {}, 243, {{"Coleoptera", {kColeoptera}, 0}}, 2},
             map_24(rom_dir, "run-second", "218-second-spell-28", kStorm));
}

// Coleoptera casts Flash on boy and dog (docs/slice/thraxx.md, "Flash"): a ball for each of them, until the damage
// numbers and both messages are gone.
EVERMORE_TEST_DATA(attacks_spell_flash_cast_matches_recording) {
    run_case(rom_dir, {"spell Flash", {}, 260, {{"Coleoptera", {kColeoptera}, 0}}, 2},
             map_24(rom_dir, "run-second", "219-second-spell-02", kSpellFlash));
}

namespace {

// Entries in the 30 columns of the message window (BG3 row $14, two high, like tests/test_ring_field.cpp) that are
// not the empty tile (its number, $8CB1AC).
int window_entries(const PpuState& ppu) {
    constexpr std::size_t kRows = 0x1000 + 64 * 20;
    int n = 0;
    for (std::size_t at = kRows + 2; at < kRows + 128; at += 2) n += (peek_u16(ppu.vram, at) & 0x03FF) != 0x03FF;
    return n;
}

}  // namespace

// The dog defeats the plant of the first recording with its practice ($0B07) one hit short of a level: $8F9787 raises
// the charge limit and the message comes up at the bottom of the screen, is on screen for 120 passes and goes again.
// The recording has no level, so this is only compared with the code ($8F97A9, tests/test_built_message.cpp).
// EVERMORE_ATTACKS_PNG=<file> saves the picture with the message.
EVERMORE_TEST_DATA(attacks_dog_level_shows_message) {
    constexpr std::size_t kDogPractice = script::kDogPractice, kDogChargeCap = 0x0A9C, kTimer = script::kMessageTimer;
    constexpr std::size_t kWindowState = script::kTextWindows + script::kTextState;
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
    const auto used = [&run] { return window_entries(run.stage().ppu()); };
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
            if (const char* png = std::getenv("EVERMORE_ATTACKS_PNG"); png && ++shown == 60)
                save_png(render(run.stage().ppu()), std::filesystem::path(png).wstring());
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
