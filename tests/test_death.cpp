// Tod von Junge und Hund (docs/slice.md, "Tod") gegen Mitschnitte des Originals und ohne sie.
//
// Mitschnitte (EVERMORE_DEATH, sonst <rom-ordner>/../death), erzeugt im Ordner secret-of-evermore-re mit
//   uv run python <re-evermore>/tools/oracle/death_probe.py <re-evermore>/.local/death/<name>
//     <re-evermore>/.local/oracle <Prüfpunkt> <Endbild> DTH_...
//   boy         92-ring-seite-bazooka-munition 23000 DTH_REPLAY=21421 DTH_POKE=21400:4EB3:1,21520:4EB3:1
//               DTH_KEYS=22200-22201:b DTH_STATE=21300,21900,22100 DTH_SHOT=21900-21900/1,22100-22100/1
//   jungle-boy  121-dschungel-kontrolle 29100 DTH_REPLAY=27250 DTH_POKE=27260:4EB3:1,27260:4EFF:1
//               DTH_OR=27260:4E9B:38 "DTH_KEYS=27850-27851:b;28800-28801:start"
//               DTH_STATE=27250,27720,27780,29040,29090 DTH_SHOT=27720-27720/1,27780-27780/1,29090-29090/1
//   jungle-dog  121-dschungel-kontrolle 28200 DTH_REPLAY=27238 DTH_POKE=27260:4F61:1,27260:4FAD:1
//               DTH_OR=27260:4F49:38 "DTH_KEYS=27400-27440:left;27460-27600:up;27700-27850:down;27900-27960:right"
//               DTH_STATE=27250,27400,27780,28200
//   jungle-both 121-dschungel-kontrolle 28200 DTH_REPLAY=27238
//               DTH_POKE=27260:4F61:1,27260:4FAD:1,27450:4EB3:1,27450:4EFF:1 DTH_OR=27260:4F49:38,27450:4E9B:38
//               DTH_STATE=27250,27920,27980 DTH_SHOT=27920-27920/1,27980-27980/1
//
// Die Pokes stehen im Lauf der Engine an derselben Stelle (vor den Figuren des Durchlaufs nach ihrem Bild). Auf Karte
// 70 trifft dann der echte Schuss eines Roboters; im Dschungel macht der Poke den Treffer selbst, weil dort mit den
// Eingaben des Orakels kein Gegner herankommt. Verglichen wird Durchlauf für Durchlauf über den Zähler $0B19; aus dem
// Mitschnitt kommen Tasten, Zufall und die Weite der Wegsuche (docs/architecture.md, Punkt 6).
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

#include <windows.h>

#include "check.h"
#include "core/bytes.h"
#include "e2e_trace.h"
#include "fight_frames.h"
#include "game/field_stage.h"
#include "game/flow.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"
#include "game_support.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "scene/game_over.h"
#include "scene/game_over_snes.h"
#include "scene/pad.h"
#include "scene/player.h"
#include "script/memory.h"
#include "script/vm.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;
constexpr std::size_t kTick = 0x0B19, kOver = 0x143E, kSongAt = 0x0E4D, kEndFlags = 0x22EA, kRing = 0x05A9;
constexpr std::size_t kHp = 0x2A, kFlags = 0x12, kPending = 0x76, kTalk = 0x68, kX = 0x1A, kY = 0x1C;
constexpr std::size_t kDeathScript = 0x66;
constexpr std::uint16_t kHit = 0x0038;  // +$12: Schaden steht an, Zahl zeigen, Reaktion
constexpr int kMaxHpBoy = 30, kMaxHpDog = 36, kJungle = 56;

std::uint16_t word(Bytes wram, std::size_t at) {
    return peek_u16(wram, at);
}

const ScriptMap* map_of(const game::Scene& s) {
    if (s.kind() != game::SceneKind::Field) return nullptr;
    return static_cast<const game::FieldStage&>(s).script_map();
}

// ---- Mitschnitt -------------------------------------------------------------------------------------------------

struct Recording {
    std::filesystem::path dir;
    test::Trace trace;
    test::FightFrames frames;
    std::map<int, std::uint16_t> tick_of;        // Bild -> $0B19 am Ende
    std::map<std::uint16_t, int> first, last;    // Takt -> erstes und letztes Bild
    std::map<std::uint16_t, std::uint64_t> rng;  // Takt -> Zufall vor den Figuren
    std::map<int, std::array<std::uint16_t, 256>> cgram;

    bool load(const std::filesystem::path& from) {
        dir = from;
        constexpr std::array<test::FightFrames::Range, 1> kExtra = {{{0x1400, 0x147F}}};
        if (!test::read_trace(dir / "trace.csv", trace) || !frames.load(dir / "frames.bin", kExtra)) return false;
        std::ifstream in(dir / "trace.csv");
        std::string line;
        std::getline(in, line);  // Kopf, der Takt steht in der letzten Spalte
        while (std::getline(in, line)) {
            const int frame = std::stoi(line);
            const auto tick = static_cast<std::uint16_t>(std::stoul(line.substr(line.rfind(',') + 1)));
            tick_of[frame] = tick;
            first.try_emplace(tick, frame);
            last[tick] = frame;
        }
        std::ifstream figures(dir / "figures.txt");
        for (int frame = 0; std::getline(figures, line);) {
            std::istringstream s(line);
            std::string tick, words;
            s >> frame >> tick >> words;
            rng[static_cast<std::uint16_t>(std::stoul(tick, nullptr, 16))] = std::stoull(words, nullptr, 16);
        }
        std::vector<std::uint8_t> data;
        if (test::read_file(dir / "cgram.bin", data))
            for (std::size_t at = 0; at + 4 + 512 <= data.size(); at += 4 + 512)
                for (std::size_t i = 0; i < 256; ++i)
                    cgram[static_cast<int>(peek_u32(data, at))][i] = peek_u16(data, at + 4 + 2 * i);
        return !tick_of.empty() && !rng.empty() && !cgram.empty();
    }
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

struct Poke {
    int frame;  // am Ende dieses Bilds im Original
    std::size_t at;
    std::uint16_t value;
    bool combine;  // verodern
};

struct Case {
    std::string name, checkpoint;
    int map, entry;
    std::vector<Poke> pokes;
};

// Der Treffer, den die Pokes selbst machen: 1 KP, 1 Schaden, Flags.
std::vector<Poke> deadly_hit(int frame, std::uint16_t figure) {
    return {
        {frame, figure + kHp, 1, false}, {frame, figure + kPending, 1, false}, {frame, figure + kFlags, kHit, true}};
}

// ---- Lauf der Engine neben dem Mitschnitt ------------------------------------------------------------------------

class Run {
public:
    Run(const game::GameData& data, const Recording& rec, const Case& c, std::span<const std::uint8_t> wram,
        const PpuState& base)
        : rec_(rec),
          pokes_(c.pokes),
          stage_(std::make_unique<game::FieldStage>(data, *data.room(c.map), c.entry, wram, base)) {
        stage_->set_pass_seam([this](script::Vm& vm) { before_figures(vm); },
                              [this](std::span<const std::uint8_t> w, int done) {
                                  const auto it = rec_.last.find(word(w, kTick));
                                  const auto* want = it == rec_.last.end() ? nullptr : rec_.frames.at(it->second);
                                  return want ? test::search_on(*want, w, done) : done < test::kSearchRound;
                              });
    }
    bool playable() const { return stage_->actors() != nullptr; }
    game::FieldStage& stage() { return *stage_; }
    std::unique_ptr<game::FieldStage> release() { return std::move(stage_); }
    Bytes wram() const { return stage_->wram(); }
    std::uint16_t tick() const { return word(wram(), kTick); }
    const GameOver* over() const { return stage_->script_map()->game_over(); }
    // Die Tasten des Bilds, in dem der Durchlauf des nächsten Takts im Original begann.
    std::uint16_t keys() const {
        const auto it = rec_.first.find(static_cast<std::uint16_t>(tick() + 1));
        if (it == rec_.first.end()) return 0;
        const auto held = rec_.trace.held.find(it->second);
        return held == rec_.trace.held.end() ? 0 : held->second;
    }
    void step(std::uint16_t buttons) { stage_->step(buttons); }
    // Das WRAM des Originals am Ende des Durchlaufs mit dem Takt der Engine.
    const std::vector<std::uint8_t>* want() const {
        const auto it = rec_.last.find(tick());
        return it == rec_.last.end() ? nullptr : rec_.frames.at(it->second);
    }

private:
    void before_figures(script::Vm& vm) {
        const std::uint16_t now = vm.r16(kTick);
        if (const auto it = rec_.rng.find(now); it != rec_.rng.end()) test::set_trace_rng(vm, it->second);
        const auto started = rec_.first.find(now);
        if (started == rec_.first.end()) return;
        std::erase_if(pokes_, [&](const Poke& p) {
            if (started->second <= p.frame) return false;
            const auto at = static_cast<std::uint32_t>(p.at);
            vm.w16(at, p.combine ? static_cast<std::uint16_t>(vm.r16(at) | p.value) : p.value);
            return true;
        });
    }

    const Recording& rec_;
    std::vector<Poke> pokes_;
    std::unique_ptr<game::FieldStage> stage_;
};

struct Loaded {
    Recording rec;
    std::unique_ptr<game::GameData> data;
    std::vector<std::uint8_t> wram;
    PpuState base;
};

// false mit skip(), wenn ROM oder Mitschnitt fehlt.
bool load_case(const std::string& rom_dir, const Case& c, Loaded& out) {
    auto rom = test::load_europe_rom(rom_dir);
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_DEATH", "death") / c.name;
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / c.checkpoint;
    bool static_frame = false;
    std::string err;
    if (rom.empty() || !out.rec.load(dir) || !load_oracle_checkpoint(cp.wstring(), out.base, static_frame, err) ||
        !load_state(dir, c.entry, out.base) ||
        !test::read_file(dir / std::format("state_{}_wram.bin", c.entry), out.wram) ||
        out.wram.size() != script::kWramSize) {
        skip("Todes-Mitschnitt fehlt unter " + dir.string() + " (Kopf von tests/test_death.cpp)");
        return false;
    }
    out.data = std::make_unique<game::GameData>(std::move(rom), Sram{});
    return true;
}

struct Tally {
    int bad = 0, seen = 0;
    std::string first;
};

// Junge und Hund und die Zustände des Todes, Durchlauf für Durchlauf.
class Compare {
public:
    void add(const Run& run) {
        const auto* want = run.want();
        if (!want) {
            ++missing_;
            return;
        }
        ++passes_;
        constexpr std::array<std::size_t, 9> kFields = {0x00, 0x10, 0x12, 0x1A, 0x1C, 0x2A, 0x68, 0x76, 0x78};
        for (const std::uint16_t who : {kBoy, kDog}) {
            // Beim Game Over steht die Szene; ihre Figuren vergleicht der Fall nur in Lage und Pose.
            for (const std::size_t f : kFields) {
                if (run.over() && f != 0x00 && f != 0x1A && f != 0x1C && f != 0x2A) continue;
                note(std::format("{} +${:02X}", who == kBoy ? "Junge" : "Hund", f), run, word(run.wram(), who + f),
                     word(*want, who + f));
            }
        }
        note("$143E", run, word(run.wram(), kOver), word(*want, kOver));
        note("Lied", run, word(run.wram(), kSongAt), word(*want, kSongAt));
        note("Flags $22EA", run, run.wram()[kEndFlags], (*want)[kEndFlags]);
    }
    // passes: so viele Durchläufe müssen verglichen sein, und keiner darf im Mitschnitt fehlen.
    void report(const std::string& what, int passes) const {
        check(
            passes_ == passes && missing_ == 0,
            std::format("{}: {} Durchläufe verglichen (erwartet {}), {} ohne Abzug", what, passes_, passes, missing_));
        int bad = 0, seen = 0;
        for (const auto& [name, t] : fields_) {
            bad += t.bad;
            seen += t.seen;
            if (t.bad) check(false, std::format("{}: {} von {} gleich, {}", name, t.seen - t.bad, t.seen, t.first));
        }
        check(bad == 0 && seen > 0, std::format("{}: {} von {} Werten gleich dem Original", what, seen - bad, seen));
    }

private:
    void note(const std::string& name, const Run& run, unsigned got, unsigned want) {
        Tally& t = fields_[name];
        ++t.seen;
        if (got != want && !t.bad++)
            t.first = std::format("zuerst Takt {:04X}: {:X} statt {:X}", run.tick(), got, want);
    }
    std::map<std::string, Tally> fields_;
    int passes_ = 0, missing_ = 0;
};

// Sprites, die anders sind. Versteckte (y 224) dürfen in Größe und neuntem x-Bit abweichen: die Bits stammen von
// früheren Bildern.
int oam_differs(const PpuState& got, const PpuState& want) {
    int differ = 0;
    for (std::size_t i = 0; i < 128; ++i) {
        const bool low = !std::equal(got.oam.begin() + 4 * i, got.oam.begin() + 4 * i + 4, want.oam.begin() + 4 * i);
        const int bits = (got.oam[512 + i / 4] ^ want.oam[512 + i / 4]) >> (2 * (i % 4)) & 3;
        differ += low || (bits != 0 && want.oam[4 * i + 1] != 0xE0);
    }
    return differ;
}

// Bild gleich dem Original: Pixel, OAM und CGRAM im Bild frame des Mitschnitts.
void compare_picture(const std::filesystem::path& dir, int frame, const PpuState& got) {
    PpuState want = got;
    std::vector<std::uint8_t> rgb;
    if (!load_state(dir, frame, want) || !test::read_file(dir / std::format("shot_{}.rgb", frame), rgb))
        return check(false, std::format("state_{0} und shot_{0} liegen unter {1}", frame, dir.string()));
    const Image image = render(got);
    int pixels = 0, colors = 0;
    const int oam = oam_differs(got, want);
    for (std::size_t i = 0; i < image.pixels.size() && 3 * i + 2 < rgb.size(); ++i) {
        const std::uint32_t expected = 0xFF000000u | rgb[3 * i] << 16 | rgb[3 * i + 1] << 8 | rgb[3 * i + 2];
        pixels += image.pixels[i] != expected;
    }
    for (std::size_t i = 0; i < want.cgram.size(); ++i) colors += got.cgram[i] != want.cgram[i];
    check(pixels == 0 && oam == 0 && colors == 0,
          std::format("Bild {}: {} Pixel anders, {} Sprites, CGRAM {} Farben", frame, pixels, oam, colors));
}

// Das Bild ohne Sprites: Karte, Farben und HUD. Wo der Hund nach dem Neuversuch gerade läuft, entscheidet der Zufall.
void compare_background(const std::filesystem::path& dir, int frame, const PpuState& got) {
    PpuState mine = got, want = got;
    if (!load_state(dir, frame, want)) return check(false, std::format("state_{} fehlt", frame));
    for (PpuState* s : {&mine, &want}) s->regs.tm &= 0x0F, s->regs.ts &= 0x0F;
    const Image a = render(mine), b = render(want);
    int pixels = 0, colors = 0;
    for (std::size_t i = 0; i < a.pixels.size(); ++i) pixels += a.pixels[i] != b.pixels[i];
    for (std::size_t i = 0; i < want.cgram.size(); ++i) colors += got.cgram[i] != want.cgram[i];
    check(pixels == 0 && colors == 0,
          std::format("Bild {} ohne Sprites: {} Pixel anders, CGRAM {} Farben", frame, pixels, colors));
}

// Farben 8-255 ohne Wiederholungen hintereinander: die Stufen der Blenden, ohne die verlorenen Bilder des Originals.
using Stage = std::array<std::uint16_t, 248>;
void add_stage(std::vector<Stage>& stages, const std::array<std::uint16_t, 256>& cgram) {
    Stage s;
    std::copy(cgram.begin() + 8, cgram.end(), s.begin());
    if (stages.empty() || stages.back() != s) stages.push_back(s);
}

struct GameOverSeen {
    std::map<GameOver::Phase, int> ticks;  // Durchläufe je Phase
    std::vector<Stage> stages;
    std::vector<SoundCommand> sounds;
};

// Lauf bis zum Warten auf den Knopf; vergleicht unterwegs Werte und die Bilder in pictures.
bool run_to_wait(Run& run, const Recording& rec, Compare& compare, const std::vector<int>& pictures,
                 GameOverSeen& seen) {
    std::size_t sounds_before = 0, picture = 0;
    for (int i = 0; i < 2000; ++i) {
        const std::uint16_t before = run.tick();
        const bool was_over = run.over() != nullptr;
        if (!was_over) sounds_before = run.stage().sounds().size();
        const bool was_dim = was_over && run.over()->phase == GameOver::Phase::Dim;
        run.step(run.keys());
        const GameOver* over = run.over();
        // Nach dem letzten Blendschritt legt $8EE22C die Figuren und lädt das Lied; das Original steht am Ende dieses
        // Takts mitten darin, die Engine macht es in einem Bild.
        if (!(was_dim && over->phase == GameOver::Phase::Text)) compare.add(run);
        if (!over) continue;
        seen.ticks[over->phase] += static_cast<std::uint16_t>(run.tick() - before);
        // Ab dem ersten Blendschritt (compare_game_over überspringt im Original das Bild davor).
        if (was_over) add_stage(seen.stages, run.stage().ppu().cgram);
        if (picture < pictures.size() && run.tick() >= rec.tick_of.at(pictures[picture]))
            compare_picture(rec.dir, pictures[picture++], run.stage().ppu());
        if (over->phase == GameOver::Phase::Wait && picture == pictures.size()) {
            const auto all = run.stage().sounds();
            seen.sounds.assign(all.begin() + static_cast<std::ptrdiff_t>(sounds_before), all.end());
            return true;
        }
    }
    return false;
}

// Die Stufen der Blenden und die Lautstärke wie im Mitschnitt zwischen Tod und Warten.
void compare_game_over(const Recording& rec, int death_frame, int wait_frame, const GameOverSeen& seen) {
    std::vector<Stage> want;
    for (auto it = rec.cgram.lower_bound(death_frame); it != rec.cgram.end() && it->first <= wait_frame; ++it)
        add_stage(want, it->second);
    // Jede Stufe der Engine in der Reihenfolge des Originals. Dort braucht ein Blendschritt zwei Bilder und die Farbe
    // der Schadenszahl (190) kommt im zweiten: Zwischenstufen, die sich nur darin von der nächsten unterscheiden,
    // darf die Engine auslassen. Die erste Stufe des Originals ist das Bild vor der Blende.
    constexpr std::size_t kNumber = 190 - 8;
    std::size_t same = 0, at = 1, between = 0;
    for (; same < seen.stages.size(); ++same, ++at) {
        for (; at < want.size() && want[at] != seen.stages[same]; ++at, ++between) {
            Stage but_number = want[at];
            but_number[kNumber] = seen.stages[same][kNumber];
            if (but_number != seen.stages[same]) break;
        }
        if (at >= want.size() || want[at] != seen.stages[same]) break;
    }
    check(same == seen.stages.size() && at == want.size() && same > 60,
          std::format("Blenden: {} Stufen gleich dem Original, {} Zwischenstufen nur mit anderer Zahlfarbe ({} von {})",
                      same, between, at, want.size()));

    // Kommandos $28 (Lautstärke), $1A und $1C bis zum Lied; das letzte $28 trägt den Zähler der Kommandos.
    std::vector<std::array<int, 3>> mine, theirs;
    for (const SoundCommand& c : seen.sounds)
        if (c.cmd == 0x28 || c.cmd == 0x1A || c.cmd == 0x1C) mine.push_back({c.cmd, c.p1 == 0x1C ? 0 : c.p0, c.p1});
    std::ifstream in(rec.dir / "snd.txt");
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string pc, cmd, p0, p1;
        s >> frame >> pc >> cmd >> p0 >> p1;
        const int c = std::stoi(cmd, nullptr, 16);
        if (frame < death_frame || frame > wait_frame || (c != 0x28 && c != 0x1A && c != 0x1C)) continue;
        const int hi = std::stoi(p1, nullptr, 16);
        theirs.push_back({c, hi == 0x1C ? 0 : std::stoi(p0, nullptr, 16), hi});
    }
    check(mine == theirs,
          std::format("Musik blendet aus wie im Original: {} Kommandos, dort {}", mine.size(), theirs.size()));
}

void check_phases(const GameOverSeen& seen, int text_ticks) {
    const auto of = [&seen](GameOver::Phase p) {
        const auto it = seen.ticks.find(p);
        return it == seen.ticks.end() ? 0 : it->second;
    };
    // Gezählt wird unter der Phase nach dem Bild: Dim hat den beginnenden Durchlauf und 31 Blendschritte, der letzte
    // zählt zum Text.
    check(of(GameOver::Phase::Dim) == 32 && of(GameOver::Phase::Hide) + of(GameOver::Phase::Wait) >= 32,
          std::format("32 Durchläufe Blende der Karte ({}), 32 der Gruppe", of(GameOver::Phase::Dim)));
    check(of(GameOver::Phase::Text) - 1 == text_ticks,
          std::format("der Text steht nach {} Durchläufen wie im Original ({})", of(GameOver::Phase::Text) - 1,
                      text_ticks));
}

// Knopf, dunkel, und wohin es geht.
void finish(Run& run, GameOver::End end, game::SceneExit exit) {
    for (int i = 0; i < 100 && run.over()->phase != GameOver::Phase::Done; ++i)
        run.step(i % 20 < 2 ? static_cast<std::uint16_t>(Pad::B) : std::uint16_t{0});
    check(run.over()->phase == GameOver::Phase::Done && run.over()->end == end && run.stage().exit() == exit,
          std::string("B beendet das Game Over: ") +
              (end == GameOver::End::NewGame ? "Namenseingabe und neues Spiel" : "Neustart"));
}

// OAM, Sprite-Zeichen, HUD-Zeilen und die Farben der Gruppe gegen den Abzug.
void compare_figures_picture(const std::filesystem::path& dir, int frame, const PpuState& got) {
    PpuState want = got;
    if (!load_state(dir, frame, want)) return check(false, std::format("state_{} fehlt", frame));
    constexpr std::size_t kHudRows = 0x1000 + 25 * 64, kHudBytes = 2 * 64;
    int vram = 0, hud = 0, colors = 0;
    const int oam = oam_differs(got, want);
    for (std::size_t i = 0xC000; i < want.vram.size(); ++i) vram += got.vram[i] != want.vram[i];
    for (std::size_t i = kHudRows; i < kHudRows + kHudBytes; ++i) hud += got.vram[i] != want.vram[i];
    for (std::size_t i = 224; i < want.cgram.size(); ++i) colors += got.cgram[i] != want.cgram[i];
    check(oam == 0 && vram == 0 && hud == 0 && colors == 0,
          std::format("Bild {}: {} Sprites anders, Sprite-Zeichen {}, HUD-Zeilen {}, Farben {}", frame, oam, vram, hud,
                      colors));
}

void report_gaps(const game::SceneReport& r) {
    std::string gaps;
    for (const std::string& g : r.gaps) gaps += " [" + g + "]";
    check(r.halt.empty(), "kein Halt: " + r.halt);
    std::printf("     Zweige ohne Nachbau:%s\n", gaps.empty() ? " keine" : gaps.c_str());
    check(gaps.find("$9084") == std::string::npos && gaps.find("$91BA16") == std::string::npos &&
              gaps.find("Hund ohne") == std::string::npos,
          "kein Zweig des Todes fehlt");
}

// ---- Ohne Mitschnitt: vom Anfang des Vorspanns bis zur ersten spielbaren Karte ----------------------------------

struct Playable {
    std::unique_ptr<game::GameData> data;
    std::shared_ptr<const game::SceneCarry> carry;
    PpuState ppu;
    int frame = 0;
    std::unique_ptr<game::FieldStage> field() const {
        return game::FieldStage::after_script(*data, *data->room(game::kIntroEndMap), frame, *carry, ppu);
    }
};

bool play_intro(const std::string& rom_dir, Playable& p) {
    auto rom = test::load_europe_rom(rom_dir);
    if (rom.empty()) {
        skip("keine Europa-ROM unter " + rom_dir);
        return false;
    }
    p.data = std::make_unique<game::GameData>(std::move(rom), Sram{});
    game::IntroStage intro(*p.data, IntroScene::kOracleLoadFrame + 1, 0, PpuState{});
    for (int i = 0; i < 20000 && intro.exit() == game::SceneExit::None; ++i) intro.step(0);
    p.carry = intro.carry();
    p.ppu = intro.ppu();
    p.frame = intro.next_first_frame();
    check(p.carry != nullptr, "der Vorspann endet auf Karte 70");
    return p.carry != nullptr;
}

// Ein tödlicher Treffer gegen eine Figur, wie die Pokes der Mitschnitte.
void strike(script::Vm& vm, std::uint16_t figure) {
    vm.w16(figure + kHp, 1);
    vm.w16(figure + kPending, 1);
    vm.w16(figure + kFlags, static_cast<std::uint16_t>(vm.r16(figure + kFlags) | kHit));
}

// Naht der Tests: vor den Figuren der nächsten hits Durchläufe ein tödlicher Treffer gegen den Jungen.
struct Hitter {
    int hits = 0, dog_hits = 0;
    bool retry = false;  // dazu Flag $496 und ein Name, wie im Dschungel
    PassSeam seam() {
        return [this](script::Vm& vm) {
            if (dog_hits > 0) {
                --dog_hits;
                strike(vm, kDog);
            }
            if (hits <= 0) return;
            --hits;
            strike(vm, kBoy);
            if (!retry) return;
            vm.mem[kEndFlags] |= 0x40;
            const char name[] = "Boy";
            std::copy_n(name, sizeof name, vm.mem.begin() + script::kBoyName);
        };
    }
    void arm(game::FieldStage& stage) { stage.set_pass_seam(seam()); }
};

constexpr std::uint16_t pad(Pad p) {
    return static_cast<std::uint16_t>(p);
}

void idle(game::Scene& s, int frames) {
    for (int i = 0; i < frames; ++i) s.step(0);
}

// Läuft der Junge auf links/rechts? Hin und zurück, damit die Lage danach etwa dieselbe ist.
bool walks(game::FieldStage& stage) {
    const std::uint16_t x = word(stage.wram(), kBoy + kX);
    for (int i = 0; i < 20; ++i) stage.step(pad(Pad::Right));
    const std::uint16_t right = word(stage.wram(), kBoy + kX);
    for (int i = 0; i < 20; ++i) stage.step(pad(Pad::Left));
    idle(stage, 30);
    return right != x;
}

// Der erste Tod auf Karte 70: das Todesskript der Karte heilt. false, wenn danach nicht alles wie erwartet ist.
void die_once_and_be_healed(game::FieldStage& stage, Hitter& hitter) {
    hitter.hits = 1;
    idle(stage, 200);
    const ScriptMap& map = *stage.script_map();
    check(word(stage.wram(), kBoy + kHp) == kMaxHpBoy && !map.game_over() &&
              (word(stage.wram(), kBoy + kTalk) & 0x0200) == 0,
          std::format("erster Tod auf Karte 70: das Todesskript heilt auf {} KP und ist verbraucht",
                      word(stage.wram(), kBoy + kHp)));
}

// Bis das Game Over auf den Knopf wartet; false nach 2000 Bildern.
bool wait_for_button(game::FieldStage& stage) {
    for (int i = 0; i < 2000; ++i) {
        const GameOver* over = stage.script_map()->game_over();
        if (over && over->phase == GameOver::Phase::Wait) return true;
        stage.step(0);
    }
    return false;
}

// Nach dem Game Over durch den Ablauf, bis eine Szene der Art kind steht; mit tap alle 20 Bilder diese Taste.
bool flow_to(game::Flow& flow, game::SceneKind kind, int limit, std::uint16_t tap = 0) {
    for (int i = 0; i < limit && flow.scene().kind() != kind; ++i) flow.step(i % 20 < 2 ? tap : 0);
    return flow.scene().kind() == kind;
}

// Farben ab first bis vor end halb ausgeblendet gegenüber dem Bild beim Tod; zählt die geprüften. Farbe 190 trägt die
// Schadenszahl.
int half_faded(const std::array<std::uint16_t, 256>& at_death, const PpuState& now, std::size_t first,
               std::size_t end) {
    int checked = 0, wrong = 0;
    for (std::size_t i = first; i < end; ++i) {
        if (i == 190 || i % 16 == 0 || at_death[i] == 0) continue;
        ++checked;
        wrong += now.cgram[i] != dim_color(at_death[i], 128);
    }
    check(wrong == 0, std::format("halbe Blende: {} von {} Farben ({} bis {}) falsch", wrong, checked, first, end - 1));
    return checked;
}

// Das Game Over im Ablauf bis zum Warten auf den Knopf: Figuren und Gruppe blenden aus ihren Farben, nicht aus
// Schwarz, und das Lied des Game Over läuft.
bool game_over_runs(game::Flow& flow) {
    std::array<std::uint16_t, 256> at_death{};
    int figures = 0, party = 0;
    for (int i = 0; i < 2000; ++i) {
        const ScriptMap* map = map_of(flow.scene());
        if (!map) return false;
        if (const GameOver* over = map->game_over()) {
            const PpuState& now = flow.scene().ppu();
            if (over->phase == GameOver::Phase::Dim && over->step == 1) at_death = now.cgram;
            // Das Bild zeigt die Farben des vorigen Schritts: bei Schritt 17 den Anteil 128.
            if (over->phase == GameOver::Phase::Dim && over->step == 17) figures = half_faded(at_death, now, 129, 224);
            if (over->phase == GameOver::Phase::Hide && over->step == 17) party = half_faded(at_death, now, 225, 256);
            if (over->phase == GameOver::Phase::Wait) {
                check(figures > 0 && party >= 20 && flow.scene().song() == 24,
                      std::format("Game Over mit {} Figurenfarben, {} Farben der Gruppe, Lied {}", figures, party,
                                  flow.scene().song()));
                return true;
            }
        }
        flow.step(0);
    }
    return false;
}

// Das Game Over mit button beenden; die Taste bleibt gedrückt, bis die nächste Szene steht.
bool leave_game_over(game::Flow& flow, std::uint16_t button) {
    for (int i = 0; i < 20; ++i) flow.step(0);
    for (int i = 0; i < 100 && flow.scene().kind() == game::SceneKind::Field; ++i) flow.step(button);
    return flow.scene().kind() != game::SceneKind::Field;
}

// Neuversuch: Namenseingabe (die noch gehaltene Taste wirkt nicht), START, Vorspann, Dschungel.
bool retry_into_jungle(game::Flow& flow, std::uint16_t held) {
    if (flow.scene().kind() != game::SceneKind::NameEntry) return false;
    for (int i = 0; i < 200; ++i) flow.step(held);
    const auto* name = dynamic_cast<const game::NameStage*>(&flow.scene());
    check(name && name->scene().name() == std::vector<std::uint8_t>{'B', 'o', 'y'},
          "eine durchgehend gehaltene Taste ändert und bestätigt den Namen nicht");
    for (int i = 0; i < 5; ++i) flow.step(0);
    if (!flow_to(flow, game::SceneKind::Intro, 300, pad(Pad::Start))) return false;
    flow.skip_film();
    const ScriptMap* map = map_of(flow.scene());
    if (!map || map->map() != kJungle) return false;
    const Bytes wram = map->script().mem;
    check(word(wram, kBoy + kHp) == kMaxHpBoy && word(wram, kDog + kHp) == kMaxHpDog && word(wram, kOver) == 0 &&
              (word(wram, kBoy + kTalk) & 0x0200) != 0 && word(wram, kBoy + kDeathScript) != 0,
          std::format("Dschungel: Junge {} KP mit Todesskript, Hund {} KP", word(wram, kBoy + kHp),
                      word(wram, kDog + kHp)));
    return true;
}

}  // namespace

// ---- Ohne Mitschnitt --------------------------------------------------------------------------------------------

EVERMORE_TEST_DATA(death_takes_the_control_and_the_game_goes_on) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    // Zwei gleiche Läufe: einer ohne Eingabe, einer mit allem, was der Spieler drücken kann.
    auto quiet = p.field(), busy = p.field();
    if (!quiet || !busy) return check(false, "Karte 70 nach dem Vorspann");
    Hitter hit_quiet, hit_busy;
    hit_quiet.arm(*quiet);
    hit_busy.arm(*busy);
    idle(*quiet, 60);
    idle(*busy, 60);
    check(walks(*quiet) && walks(*busy), "vorher läuft der Junge auf Tastendruck");
    die_once_and_be_healed(*quiet, hit_quiet);
    die_once_and_be_healed(*busy, hit_busy);
    check(walks(*quiet) && walks(*busy), "danach läuft er wieder");

    hit_quiet.hits = hit_busy.hits = 1;
    constexpr std::array<Pad, 11> kKeys = {Pad::Up, Pad::Down, Pad::Left, Pad::Right,  Pad::L, Pad::R,
                                           Pad::B,  Pad::Y,    Pad::X,    Pad::Select, Pad::A};
    int differ = 0, rings = 0, frames = 0;
    bool waiting = false;
    for (; frames < 2000 && !waiting; ++frames) {
        const GameOver* over = busy->script_map()->game_over();
        // Knöpfe beenden Pausen im Text (wie im Original): im Text nur noch Richtungen und Schultertasten.
        const bool text = over && over->phase >= GameOver::Phase::Text;
        std::uint16_t keys = pad(kKeys[static_cast<std::size_t>(frames / 3) % (text ? 6 : kKeys.size())]);
        if (!over && word(busy->wram(), kBoy + kHp) != 0) keys = 0;  // bis der Treffer sitzt
        quiet->step(0);
        busy->step(keys);
        for (const std::size_t at : {std::size_t{0x00}, kX, kY, kHp, std::size_t{0x10}})
            differ += word(quiet->wram(), kBoy + at) != word(busy->wram(), kBoy + at);
        rings += busy->script_map()->in_ring();
        over = busy->script_map()->game_over();
        waiting = over && over->phase == GameOver::Phase::Wait;
    }
    check(waiting, std::format("nach {} Bildern wartet das Game Over auf einen Knopf", frames));
    check(differ == 0 && rings == 0,
          std::format("nach dem Tod steuert keine Taste mehr: {} Abweichungen, {} Bilder im Ringmenü", differ, rings));
    check(busy->exit() == game::SceneExit::None && quiet->script_map()->song() == 24, "Lied 24, noch auf der Karte");
    report_gaps(busy->report());

    // B, dunkel, Neustart: Logo, Titel, START, Namenseingabe.
    for (int i = 0; i < 100 && busy->exit() == game::SceneExit::None; ++i)
        busy->step(i % 20 < 2 ? pad(Pad::B) : std::uint16_t{0});
    check(busy->exit() == game::SceneExit::Title, "B beendet es mit einem Neustart");
    busy->set_pass_seam({});
    game::Flow flow(*p.data, std::move(busy));
    check(flow_to(flow, game::SceneKind::Boot, 5), "danach Logo und Titel");
    int to_song = 0;
    for (; to_song < 1000 && flow.scene().song() != 1; ++to_song) flow.step(0);
    check(to_song >= 347 && to_song <= 353,
          std::format("das Titellied beginnt {} Bilder nach dem Neustart (Original 350)", to_song));
    for (int i = 0; i < 3000 && flow.scene().frame() < game::kTitlePressStartFrame; ++i) flow.step(0);
    check(flow_to(flow, game::SceneKind::NameEntry, 400, pad(Pad::Start)), "START im Titel: Namenseingabe");

    // Im Logo nach dem Neustart überspringt ein Knopf zum Titel.
    game::BootStage logo(*p.data, true);
    int skipped = 0;
    for (; skipped < 1000 && logo.song() != 1; ++skipped) logo.step(skipped == 60 ? pad(Pad::B) : std::uint16_t{0});
    check(skipped > 60 && skipped < 160, std::format("mit Knopf im Logo schon nach {} Bildern", skipped));
}

EVERMORE_TEST_DATA(death_with_retry_flag_starts_again_in_the_jungle) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    auto stage = p.field();
    if (!stage) return check(false, "Karte 70 nach dem Vorspann");
    Hitter hitter;
    hitter.arm(*stage);
    idle(*stage, 60);
    die_once_and_be_healed(*stage, hitter);
    hitter.retry = true;
    hitter.hits = 1;
    check(wait_for_button(*stage), "Game Over");
    for (int i = 0; i < 100 && stage->exit() == game::SceneExit::None; ++i)
        stage->step(i % 20 < 2 ? pad(Pad::B) : std::uint16_t{0});
    check(stage->exit() == game::SceneExit::Retry, "mit Flag $496: Namenseingabe und neues Spiel");
    stage->set_pass_seam({});
    game::Flow flow(*p.data, std::move(stage));
    check(flow_to(flow, game::SceneKind::NameEntry, 5), "Namenseingabe");
    const auto* name = dynamic_cast<const game::NameStage*>(&flow.scene());
    check(name && name->scene().name() == std::vector<std::uint8_t>{'B', 'o', 'y'}, "der Name steht schon da");
    for (int i = 0; i < 150; ++i) flow.step(0);
    check(flow_to(flow, game::SceneKind::Intro, 300, pad(Pad::Start)), "START: neues Spiel");
    check(flow_to(flow, game::SceneKind::Field, 4000), "das Startskript führt in den Dschungel");
    const ScriptMap* map = map_of(flow.scene());
    if (!map) return check(false, "spielbare Karte");
    const Bytes wram = map->script().mem;
    check(map->map() == kJungle && word(wram, kBoy + kHp) == kMaxHpBoy && word(wram, kDog + kHp) == kMaxHpDog &&
              word(wram, kOver) == 0,
          std::format("Karte {} mit {} und {} KP", map->map(), word(wram, kBoy + kHp), word(wram, kDog + kHp)));
    const std::uint16_t x = word(wram, kBoy + kX);
    for (int i = 0; i < 20; ++i) flow.step(pad(Pad::Left));
    check(word(map_of(flow.scene())->script().mem, kBoy + kX) < x, "und der Junge läuft");
    check(flow.report().halt.empty(), "kein Halt: " + flow.report().halt);
}

EVERMORE_TEST_DATA(death_again_after_a_retry) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    auto stage = p.field();
    if (!stage) return check(false, "Karte 70 nach dem Vorspann");
    Hitter hitter;
    hitter.arm(*stage);
    game::Flow flow(*p.data, std::move(stage));
    flow.set_map_seam(hitter.seam());
    for (int i = 0; i < 60; ++i) flow.step(0);
    hitter.hits = 1;
    for (int i = 0; i < 200; ++i) flow.step(0);
    hitter.retry = true;
    hitter.hits = 1;
    check(game_over_runs(flow), "Game Over auf Karte 70");
    check(leave_game_over(flow, pad(Pad::Start)), "START beendet es");
    check(retry_into_jungle(flow, pad(Pad::Start)), "Neuversuch");

    // Im Dschungel erst der Hund, dann der Junge: das Todesskript dort setzt Flag $496 selbst.
    hitter.retry = false;
    for (int i = 0; i < 100; ++i) flow.step(0);
    hitter.dog_hits = 1;
    for (int i = 0; i < 200; ++i) flow.step(0);
    const ScriptMap* map = map_of(flow.scene());
    check(map && word(map->script().mem, kDog + kHp) == 0 && !map->game_over(), "der Hund liegt");
    hitter.hits = 1;
    check(game_over_runs(flow), "zweites Game Over");
    check(leave_game_over(flow, pad(Pad::B)), "B beendet es");
    check(retry_into_jungle(flow, pad(Pad::B)), "zweiter Neuversuch, der Hund ist wieder da");
    map = map_of(flow.scene());
    if (!map) return;
    const std::uint16_t x = word(map->script().mem, kBoy + kX);
    const std::uint16_t dog_x = word(map->script().mem, kDog + kX), dog_y = word(map->script().mem, kDog + kY);
    for (int i = 0; i < 60; ++i) flow.step(pad(Pad::Left));
    for (int i = 0; i < 60; ++i) flow.step(0);
    map = map_of(flow.scene());
    if (!map) return check(false, "noch auf der Karte");
    check(word(map->script().mem, kBoy + kX) < x, "und der Junge läuft");
    check(word(map->script().mem, kDog + kX) != dog_x || word(map->script().mem, kDog + kY) != dog_y,
          std::format("der Hund läuft auch: von {}/{} nach {}/{}", dog_x, dog_y, word(map->script().mem, kDog + kX),
                      word(map->script().mem, kDog + kY)));
    check(flow.report().halt.empty(), "kein Halt: " + flow.report().halt);
}

EVERMORE_TEST_DATA(death_again_after_a_restart) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    auto stage = p.field();
    if (!stage) return check(false, "Karte 70 nach dem Vorspann");
    Hitter hitter;
    hitter.arm(*stage);
    game::Flow flow(*p.data, std::move(stage));
    flow.set_map_seam(hitter.seam());
    for (int round = 1; round <= 2; ++round) {
        for (int i = 0; i < 60; ++i) flow.step(0);
        hitter.hits = 1;
        for (int i = 0; i < 200; ++i) flow.step(0);
        const ScriptMap* map = map_of(flow.scene());
        check(map && word(map->script().mem, kBoy + kHp) == kMaxHpBoy && !map->game_over(),
              std::format("Runde {}: der erste Tod heilt", round));
        hitter.hits = 1;
        check(game_over_runs(flow), std::format("Runde {}: Game Over", round));
        check(leave_game_over(flow, pad(Pad::B)) && flow.scene().kind() == game::SceneKind::Boot, "Neustart");
        // Die gehaltene Taste überspringt das Logo nicht.
        int to_song = 0;
        for (; to_song < 1000 && flow.scene().song() != 1; ++to_song) flow.step(pad(Pad::B));
        check(to_song >= 340 && to_song <= 353,
              std::format("mit gehaltener Taste kommt das Titellied trotzdem erst nach {} Bildern", to_song));
        if (round == 2) break;
        flow.step(0);
        flow.skip_film();
        check(flow_to(flow, game::SceneKind::NameEntry, 400, pad(Pad::Start)), "START im Titel");
        for (int i = 0; i < 300; ++i) flow.step(0);
        // Der Cursor steht auf "Ok": einmal rechts ist "A".
        for (const Pad key : {Pad::Right, Pad::B}) {
            for (int i = 0; i < 3; ++i) flow.step(pad(key));
            for (int i = 0; i < 10; ++i) flow.step(0);
        }
        check(flow_to(flow, game::SceneKind::Intro, 300, pad(Pad::Start)), "neues Spiel");
        flow.skip_film();
        map = map_of(flow.scene());
        if (!map) return check(false, "wieder auf der Karte");
        check(map->map() == game::kIntroEndMap && word(map->script().mem, kDog + kHp) == kMaxHpDog &&
                  word(map->script().mem, kBoy + kHp) == kMaxHpBoy && word(map->script().mem, kOver) == 0,
              std::format("Karte {} mit vollen KP", map->map()));
    }
    check(flow.report().halt.empty(), "kein Halt: " + flow.report().halt);
}

// Derselbe Weg über Game, wie evermore.exe ihn geht: mit "Intro überspringen" (dort die Vorgabe) und Ton.
EVERMORE_TEST_DATA(death_through_the_game_with_skip_intro) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    for (const bool retry : {false, true}) {
        auto stage = p.field();
        if (!stage) return check(false, "Karte 70 nach dem Vorspann");
        Hitter hitter;  // muss länger leben als game
        hitter.arm(*stage);
        test::SoundLog sound;
        game::GameSetup setup;
        setup.skip_intro = true;
        setup.sound = &sound;
        game::Game game(*p.data, std::move(stage), setup);
        test::FakeKeys keys;
        const auto run = [&](int frames) {
            for (int i = 0; i < frames; ++i) game.update(keys.query(), 1);
        };
        // vk alle 20 Bilder, bis eine Szene der Art kind steht.
        const auto tap_to = [&](int vk, game::SceneKind kind, int limit) {
            for (int i = 0; i < limit && game.flow().scene().kind() != kind; ++i) {
                keys.down[static_cast<std::size_t>(vk)] = i % 20 < 2;
                run(1);
            }
            keys.down[static_cast<std::size_t>(vk)] = false;
            return game.flow().scene().kind() == kind;
        };
        run(60);
        hitter.hits = 1;
        run(200);
        hitter.retry = retry;
        hitter.hits = 1;
        run(100);
        if (!retry) {
            check(tap_to('S', game::SceneKind::Boot, 1000), "Game Over, B: Neustart");
            check(game.flow().scene().frame() >= game::kTitlePressStartFrame && !sound.songs.empty() &&
                      sound.songs.back() == 1,
                  "übersprungen bis Press START, das Titellied läuft");
            continue;
        }
        check(tap_to('S', game::SceneKind::NameEntry, 1000), "Game Over, B: Namenseingabe");
        run(150);
        check(tap_to(VK_RETURN, game::SceneKind::Field, 600), "START: das neue Spiel steht gleich auf einer Karte");
        const ScriptMap* map = map_of(game.flow().scene());
        if (!map) return check(false, "spielbare Karte");
        const std::uint16_t x = word(map->script().mem, kBoy + kX);
        keys.down[VK_LEFT] = true;
        run(30);
        map = map_of(game.flow().scene());
        check(map && map->map() == kJungle && word(map->script().mem, kBoy + kX) < x, "im Dschungel läuft der Junge");
    }
}

EVERMORE_TEST_DATA(death_god_mode_spares) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    auto stage = p.field();
    if (!stage) return check(false, "Karte 70 nach dem Vorspann");
    stage->set_god_mode(true);
    Hitter hitter;
    hitter.arm(*stage);
    idle(*stage, 60);
    for (int hit = 0; hit < 2; ++hit) {
        hitter.hits = 1;
        idle(*stage, 200);
    }
    check(word(stage->wram(), kBoy + kHp) == 1 && !stage->script_map()->game_over() &&
              (word(stage->wram(), kBoy + kTalk) & 0x0200) != 0 && stage->report().spared == 2,
          std::format("god mode: {} KP, {} Mal verschont, niemand stirbt", word(stage->wram(), kBoy + kHp),
                      stage->report().spared));
}

// ---- Gegen die Mitschnitte --------------------------------------------------------------------------------------

EVERMORE_TEST_DATA(death_dog_matches_recording) {
    const Case c{"jungle-dog", "121-dschungel-kontrolle", kJungle, 27250, deadly_hit(27260, kDog)};
    Loaded l;
    if (!load_case(rom_dir, c, l)) return;
    Run run(*l.data, l.rec, c, l.wram, l.base);
    if (!run.playable()) return check(false, "Spiel im Dschungel");
    Compare compare;
    std::size_t picture = 0;
    constexpr std::array<int, 2> kPictures = {27400, 27780};
    for (int i = 0; i < 1500 && run.tick() < l.rec.tick_of.at(28199); ++i) {
        run.step(run.keys());
        compare.add(run);
        if (picture < kPictures.size() && run.tick() >= l.rec.tick_of.at(kPictures[picture])) {
            compare_figures_picture(l.rec.dir, kPictures[picture], run.stage().ppu());
            ++picture;
        }
    }
    compare.report("der Hund stirbt, liegt und kommt dem Jungen nach", 949);
    check(word(run.wram(), kDog + kHp) == 0 && !run.over(), "der Hund bleibt tot, das Spiel läuft");
    report_gaps(run.stage().report());
}

EVERMORE_TEST_DATA(death_boy_in_jungle_matches_recording) {
    const Case c{"jungle-boy", "121-dschungel-kontrolle", kJungle, 27250, deadly_hit(27260, kBoy)};
    Loaded l;
    if (!load_case(rom_dir, c, l)) return;
    Run run(*l.data, l.rec, c, l.wram, l.base);
    if (!run.playable()) return check(false, "Spiel im Dschungel");
    Compare compare;
    GameOverSeen seen;
    check(run_to_wait(run, l.rec, compare, {27720, 27780}, seen), "Game Over bis zum Warten auf den Knopf");
    if (!run.over()) return;
    compare.report("der Junge stirbt, der Hund lebt", 435);
    compare_game_over(l.rec, 27339, 27849, seen);
    check_phases(seen, 261);
    report_gaps(run.stage().report());
    finish(run, GameOver::End::NewGame, game::SceneExit::Retry);

    // Weiter wie im Mitschnitt: Namenseingabe mit "Boy", START, und der Dschungel von vorn.
    auto stage = run.release();
    stage->set_pass_seam({});
    game::Flow flow(*l.data, std::move(stage));
    check(flow_to(flow, game::SceneKind::NameEntry, 5), "Namenseingabe");
    for (int i = 0; i < 150; ++i) flow.step(0);
    check(flow_to(flow, game::SceneKind::Intro, 300, pad(Pad::Start)), "START: neues Spiel");
    check(flow_to(flow, game::SceneKind::Field, 4000), "bis zur Kontrolle im Dschungel");
    std::vector<std::uint8_t> want;
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !test::read_file(l.rec.dir / "state_29040_wram.bin", want)) return check(false, "Zustand 29040");
    const Bytes got = map->script().mem;
    // Lage nach dem Hineinlaufen (der Abzug 29040 steht noch mitten darin), KP und Namen aus dem Abzug.
    const auto* arrived = l.rec.frames.at(29090);
    if (!arrived) return check(false, "Bild 29090 im Mitschnitt");
    for (const std::size_t at : {kBoy + kX, kBoy + kY, kBoy + kHp, kDog + kHp, std::size_t{script::kDogName},
                                 std::size_t{script::kDogName + 2}, std::size_t{script::kBoyName}}) {
        const bool position = at == kBoy + kX || at == kBoy + kY;
        const std::uint16_t expected = word(position ? *arrived : want, at);
        check(word(got, at) == expected,
              std::format("neues Spiel ${:04X}: {:X}, Original {:X}", at, word(got, at), expected));
    }
    // Das neue Spiel sieht aus wie im Original: Todesskript wieder an der Figur, Palettenpuffer, Farben und Bild.
    // $22EA/$22EB: die Flags $493-$495, die $8EE3CB setzt, hat das neue Spiel wieder gelöscht; $499 steht.
    for (const std::size_t at : {kBoy + kDeathScript, kBoy + kTalk, kDog + kTalk, kEndFlags})
        check(word(got, at) == word(want, at),
              std::format("neues Spiel ${:04X}: {:X}, Original {:X}", at, word(got, at), word(want, at)));
    for (int i = 0; i < 40; ++i) flow.step(0);
    map = map_of(flow.scene());
    std::vector<std::uint8_t> there;
    if (!map || !test::read_file(l.rec.dir / "state_29090_wram.bin", there)) return check(false, "Zustand 29090");
    int buffer = 0;
    for (std::size_t i = 16; i < 256; ++i)
        buffer +=
            word(map->script().mem, script::kPaletteBuffer + 2 * i) != word(there, script::kPaletteBuffer + 2 * i);
    check(buffer == 0, std::format("Palettenpuffer nach dem Neuversuch: {} Farben anders als im Original", buffer));
    compare_background(l.rec.dir, 29090, flow.scene().ppu());
    check(flow.report().halt.empty(), "kein Halt: " + flow.report().halt);
}

EVERMORE_TEST_DATA(death_both_matches_recording) {
    Case c{"jungle-both", "121-dschungel-kontrolle", kJungle, 27250, deadly_hit(27260, kDog)};
    for (const Poke& poke : deadly_hit(27450, kBoy)) c.pokes.push_back(poke);
    Loaded l;
    if (!load_case(rom_dir, c, l)) return;
    Run run(*l.data, l.rec, c, l.wram, l.base);
    if (!run.playable()) return check(false, "Spiel im Dschungel");
    Compare compare;
    GameOverSeen seen;
    check(run_to_wait(run, l.rec, compare, {27920, 27980}, seen), "Game Over bis zum Warten auf den Knopf");
    if (!run.over()) return;
    compare.report("erst der Hund, dann der Junge", 635);
    compare_game_over(l.rec, 27539, 28050, seen);
    check_phases(seen, 261);
    report_gaps(run.stage().report());
}

EVERMORE_TEST_DATA(death_boy_in_first_fight_matches_recording) {
    const Case c{"boy",
                 "78-kampf-beginn",
                 game::kIntroEndMap,
                 21300,
                 {{21400, kBoy + kHp, 1, false}, {21520, kBoy + kHp, 1, false}}};
    Loaded l;
    if (!load_case(rom_dir, c, l)) return;
    Run run(*l.data, l.rec, c, l.wram, l.base);
    if (!run.playable()) return check(false, "Spiel auf Karte 70");
    Compare compare;
    GameOverSeen seen;
    // Der erste Schuss (21421) trifft tödlich, das Todesskript heilt; der nächste (21537) beendet das Spiel.
    for (int i = 0; i < 400 && run.tick() < l.rec.tick_of.at(21430); ++i) {
        run.step(run.keys());
        compare.add(run);
    }
    check(run.tick() >= l.rec.tick_of.at(21430), "der Takt erreicht Bild 21430 in 400 Bildern");
    check(word(run.wram(), kBoy + kHp) == kMaxHpBoy && !run.over(), "nach dem ersten Tod 30 KP und weiter im Kampf");
    check(run_to_wait(run, l.rec, compare, {21900, 22100}, seen), "Game Over bis zum Warten auf den Knopf");
    if (!run.over()) return;
    compare.report("der Junge stirbt im ersten Kampf", 705);
    compare_game_over(l.rec, 21538, 22199, seen);
    check_phases(seen, 261);
    report_gaps(run.stage().report());
    finish(run, GameOver::End::Title, game::SceneExit::Title);
}

// Der Junge fällt, während der letzte Gegner stirbt oder das Siegesskript schon läuft: das Game Over kommt mit dem
// nächsten Durchlauf ($8EE41F), auch aus Texten und Skripten heraus; nichts bleibt mit 0 KP stehen. Ohne Vergleich mit
// dem Original, der Mitschnitt liefert nur den Kampf.
EVERMORE_TEST_DATA(death_with_the_last_enemy_does_not_hang) {
    const Case c{"boy", "78-kampf-beginn", game::kIntroEndMap, 21300, {}};
    Loaded l;
    if (!load_case(rom_dir, c, l)) return;
    constexpr int kHeal = 5, kRobots = 20;  // Durchläufe: erster Tod (geheilt), beide Roboter
    // Zweiter Treffer gleich nach den Robotern und an mehreren Stellen der Siegesszene bis in den Dschungel.
    for (const int second : {kRobots + 2, 100, 400, 900, 1500, 2500}) {
        game::FieldStage stage(*l.data, *l.data->room(c.map), c.entry, l.wram, l.base);
        int pass = 0;
        stage.set_pass_seam([&pass, second](script::Vm& vm) {
            ++pass;
            if (pass == kHeal || pass == second) strike(vm, kBoy);
            if (pass == kRobots)
                for (const std::uint16_t robot : {std::uint16_t{0x3F01}, std::uint16_t{0x3F8F}}) strike(vm, robot);
        });
        int frames = 0, fallen = -1, over = -1;
        for (; frames < 8000 && stage.exit() == game::SceneExit::None; ++frames) {
            stage.step(frames % 40 < 2 ? pad(Pad::B) : std::uint16_t{0});
            if (fallen < 0 && pass >= second && word(stage.wram(), kBoy + kHp) == 0) fallen = frames;
            if (over < 0 && stage.script_map()->game_over()) over = frames;
        }
        check(stage.exit() != game::SceneExit::None && fallen >= 0 && over >= fallen && over - fallen < 200,
              std::format("Treffer im Durchlauf {}: gefallen in Bild {}, Game Over ab {}, zu Ende nach {}", second,
                          fallen, over, frames));
        check(stage.report().halt.empty(), "kein Halt: " + stage.report().halt);
    }
}
