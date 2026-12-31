// Death of the boy and dog (docs/slice.md, "Tod"), with and without original recordings.
//
// Recordings (EVERMORE_DEATH, otherwise <rom folder>/../death), made in the secret-of-evermore-re folder with
//   uv run python <re-evermore>/tools/oracle/death_probe.py <re-evermore>/.local/death/<name>
//     <re-evermore>/.local/oracle <checkpoint> <end frame> DTH_...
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
// The engine run applies pokes at the same point (before the figures of the pass following their frame). On map
// 70 the robot's actual shot hits. In the jungle the poke supplies the hit itself because no enemy comes close
// with the oracle inputs. Compare pass by pass using counter $0B19. The
// recording supplies inputs, random values and the pathfinding reach (docs/architecture.md, point 6).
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

#include "os_compat.h"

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
#include "probe_run.h"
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

using test::Poke, test::Recording;
using Run = test::ProbeRun;

constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;
constexpr std::size_t kTick = 0x0B19, kOver = 0x143E, kSongAt = 0x0E4D, kEndFlags = 0x22EA, kRing = 0x05A9;
constexpr std::size_t kHp = 0x2A, kFlags = 0x12, kPending = 0x76, kTalk = 0x68, kX = 0x1A, kY = 0x1C;
constexpr std::size_t kDeathScript = 0x66;
constexpr std::uint16_t kHit = 0x0038;  // +$12: damage pending, show the number and react.
constexpr int kMaxHpBoy = 30, kMaxHpDog = 36, kJungle = 56;

std::uint16_t word(Bytes wram, std::size_t at) {
    return peek_u16(wram, at);
}

const ScriptMap* map_of(const game::Scene& s) {
    if (s.kind() != game::SceneKind::Field) return nullptr;
    return static_cast<const game::FieldStage&>(s).script_map();
}

// ---- Recording and run (probe_run.h) ----

struct Case {
    std::string name, checkpoint;
    int map, entry;
    std::vector<Poke> pokes;
};

// The hit supplied by the pokes themselves: 1 HP, 1 damage, flags.
std::vector<Poke> deadly_hit(int frame, std::uint16_t figure) {
    return {
        {frame, figure + kHp, 1, false}, {frame, figure + kPending, 1, false}, {frame, figure + kFlags, kHit, true}};
}

struct Loaded {
    Recording rec;
    std::unique_ptr<game::GameData> data;
    std::vector<std::uint8_t> wram;
    PpuState base;
};

// Returns false with skip() if the ROM or recording is missing.
bool load_case(const std::string& rom_dir, const Case& c, Loaded& out) {
    auto rom = test::load_europe_rom(rom_dir);
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_DEATH", "death") / c.name;
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / c.checkpoint;
    bool static_frame = false;
    std::string err;
    if (rom.empty() || !out.rec.load(dir) || !load_oracle_checkpoint(cp.wstring(), out.base, static_frame, err) ||
        !test::load_recorded_state(dir, c.entry, out.base) ||
        !test::read_file(dir / evermore::format("state_{}_wram.bin", c.entry), out.wram) ||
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
            // The scene freezes at Game Over. Compare only the figures' positions and poses there.
            for (const std::size_t f : kFields) {
                if (run.over() && f != 0x00 && f != 0x1A && f != 0x1C && f != 0x2A) continue;
                note(evermore::format("{} +${:02X}", who == kBoy ? "Junge" : "Hund", f), run, word(run.wram(), who + f),
                     word(*want, who + f));
            }
        }
        note("$143E", run, word(run.wram(), kOver), word(*want, kOver));
        note("warning count $6E", run, word(run.wram(), 0x6E), word(*want, 0x6E));
        note("warned HP $70", run, word(run.wram(), 0x70), word(*want, 0x70));
        note("Lied", run, word(run.wram(), kSongAt), word(*want, kSongAt));
        note("Flags $22EA", run, run.wram()[kEndFlags], (*want)[kEndFlags]);
    }
    // passes is the required number of passes to compare, and the recording must contain all of them.
    void report(const std::string& what, int passes) const {
        check(passes_ == passes && missing_ == 0,
              evermore::format("{}: compared {} passes (expected {}), {} missing from the dump", what, passes_, passes,
                               missing_));
        int bad = 0, seen = 0;
        for (const auto& [name, t] : fields_) {
            bad += t.bad;
            seen += t.seen;
            if (t.bad) check(false, evermore::format("{}: {} of {} match, {}", name, t.seen - t.bad, t.seen, t.first));
        }
        check(bad == 0 && seen > 0, evermore::format("{}: {} of {} values match the original", what, seen - bad, seen));
    }

private:
    void note(const std::string& name, const Run& run, unsigned got, unsigned want) {
        Tally& t = fields_[name];
        ++t.seen;
        if (got != want && !t.bad++)
            t.first = evermore::format("zuerst Takt {:04X}: {:X} statt {:X}", run.tick(), got, want);
    }
    std::map<std::string, Tally> fields_;
    int passes_ = 0, missing_ = 0;
};

// The frame without sprites covers the map, colors and HUD. The dog's position after retry depends on random draws.
void compare_background(const std::filesystem::path& dir, int frame, const PpuState& got) {
    PpuState mine = got, want = got;
    if (!test::load_recorded_state(dir, frame, want)) return check(false, evermore::format("missing state_{}", frame));
    for (PpuState* s : {&mine, &want}) s->regs.tm &= 0x0F, s->regs.ts &= 0x0F;
    const Image a = render(mine), b = render(want);
    int pixels = 0, colors = 0;
    for (std::size_t i = 0; i < a.pixels.size(); ++i) pixels += a.pixels[i] != b.pixels[i];
    for (std::size_t i = 0; i < want.cgram.size(); ++i) colors += got.cgram[i] != want.cgram[i];
    check(pixels == 0 && colors == 0,
          evermore::format("frame {} without sprites: {} differing pixels, {} CGRAM colors", frame, pixels, colors));
}

// Colors 8-255 without consecutive duplicates give the fade steps without the original's lost frames.
using Stage = std::array<std::uint16_t, 248>;
void add_stage(std::vector<Stage>& stages, const std::array<std::uint16_t, 256>& cgram) {
    Stage s;
    std::copy(cgram.begin() + 8, cgram.end(), s.begin());
    if (stages.empty() || stages.back() != s) stages.push_back(s);
}

constexpr int kWarningSound = 0x3D;
using PassSound = std::array<int, 3>;  // pass ($0B19), command, parameter

struct GameOverSeen {
    std::map<GameOver::Phase, int> ticks;  // Passes per phase.
    std::vector<Stage> stages;
    std::vector<SoundCommand> sounds;
    std::vector<PassSound> effects;  // before the game over
    std::size_t heard = 0;           // sounds of the stage already in effects
};

// The effects the engine sent since the last call, with the pass that is over now.
void add_effects(const Run& run, GameOverSeen& seen) {
    const evermore::span<const SoundCommand> all = run.stage().sounds();
    for (; seen.heard < all.size(); ++seen.heard) {
        const SoundCommand& s = all[seen.heard];
        if (s.cmd == kSoundSfx || s.cmd == kSoundSfxParams) seen.effects.push_back({run.tick(), s.cmd, s.p0});
    }
}

// Run until it waits for the button, comparing values and the frames in pictures along the way.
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
        // After the last fade step, $8EE22C places the figures and loads the song. The original is partway through it
        // at the end of that tick, while the engine completes it in one frame.
        if (!(was_dim && over->phase == GameOver::Phase::Text)) compare.add(run);
        if (!over) {
            add_effects(run, seen);
            continue;
        }
        seen.ticks[over->phase] += static_cast<std::uint16_t>(run.tick() - before);
        // Start at the first fade step (compare_game_over skips the preceding original frame).
        if (was_over) add_stage(seen.stages, run.stage().ppu().cgram);
        if (picture < pictures.size() && run.tick() >= rec.tick_of.at(pictures[picture]))
            test::compare_picture(rec.dir, pictures[picture++], run.stage().ppu());
        if (over->phase == GameOver::Phase::Wait && picture == pictures.size()) {
            const auto all = run.stage().sounds();
            seen.sounds.assign(all.begin() + static_cast<std::ptrdiff_t>(sounds_before), all.end());
            return true;
        }
    }
    return false;
}

void compare_fades(const Recording& rec, int death_frame, int wait_frame, const GameOverSeen& seen) {
    std::vector<Stage> want;
    for (auto it = rec.cgram.lower_bound(death_frame); it != rec.cgram.end() && it->first <= wait_frame; ++it)
        add_stage(want, it->second);
    // Every engine step occurs in the original's order. The original takes two frames per fade step and updates the
    // damage number color (190) in the second. The engine can omit intermediate steps that differ from the next
    // step only in that color. The original's first step is the frame before the fade.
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
          evermore::format(
              "fades: {} steps match the original, {} intermediate steps differ only in damage number color ({} of {})",
              same, between, at, want.size()));
}

// Commands $28 (volume), $1A and $1C up to the song. The last $28 carries the command counter.
void compare_fade_sounds(const Recording& rec, int death_frame, int wait_frame, const GameOverSeen& seen) {
    std::vector<std::array<int, 3>> mine, theirs;
    for (const SoundCommand& c : seen.sounds)
        if (c.cmd == 0x28 || c.cmd == 0x1A || c.cmd == 0x1C) mine.push_back({c.cmd, c.p1 == 0x1C ? 0 : c.p0, c.p1});
    std::ifstream in(rec.dir / "snd.txt");
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string pc, cmd, p0, p1;
        s >> frame >> pc >> cmd >> p0 >> p1;
        const int c = std::stoi(cmd, nullptr, 16);
        if (frame < death_frame || frame > wait_frame || (c != 0x28 && c != 0x1A && c != 0x1C)) continue;
        const int hi = std::stoi(p1, nullptr, 16);
        theirs.push_back({c, hi == 0x1C ? 0 : std::stoi(p0, nullptr, 16), hi});
    }
    check(mine == theirs, evermore::format("music fades like the original: {} commands, {} in the original",
                                           mine.size(), theirs.size()));
}

// Fade steps and volume as recorded between death and the wait for input.
void compare_game_over(const Recording& rec, int death_frame, int wait_frame, const GameOverSeen& seen) {
    compare_fades(rec, death_frame, wait_frame, seen);
    compare_fade_sounds(rec, death_frame, wait_frame, seen);
}

// The effects of the recording (commands $30 and $04) after the frame entry and before death_frame, with their passes.
std::vector<PassSound> recorded_effects(const Recording& rec, int entry, int death_frame) {
    std::vector<PassSound> theirs;
    std::ifstream in(rec.dir / "snd.txt");
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string pc, cmd, p0;
        s >> frame >> pc >> cmd >> p0;
        if (frame <= entry || frame >= death_frame || (cmd != "04" && cmd != "30")) continue;
        theirs.push_back({rec.tick_of.at(frame), std::stoi(cmd, nullptr, 16), std::stoi(p0, nullptr, 16)});
    }
    return theirs;
}

// The warning at low HP ($8F8A55) has to be heard warnings times.
void compare_effects(const std::vector<PassSound>& mine, const std::vector<PassSound>& theirs, int warnings) {
    const auto heard = std::count_if(mine.begin(), mine.end(),
                                     [](const PassSound& s) { return s[1] == kSoundSfx && s[2] == kWarningSound; });
    check(mine == theirs && heard == warnings,
          evermore::format("sounds before the game over: {}, original {}, {} of them warnings (expected {})",
                           mine.size(), theirs.size(), heard, warnings));
}

void check_phases(const GameOverSeen& seen, int text_ticks) {
    const auto of = [&seen](GameOver::Phase p) {
        const auto it = seen.ticks.find(p);
        return it == seen.ticks.end() ? 0 : it->second;
    };
    // Count under the phase after each frame. Dim includes the opening pass and 31 fade steps; the last
    // step counts toward the text.
    check(of(GameOver::Phase::Dim) == 32 && of(GameOver::Phase::Hide) + of(GameOver::Phase::Wait) >= 32,
          evermore::format("32 passes of map fade ({}), 32 of party fade", of(GameOver::Phase::Dim)));
    check(of(GameOver::Phase::Text) - 1 == text_ticks,
          evermore::format("text appears after {} passes as in the original ({})", of(GameOver::Phase::Text) - 1,
                           text_ticks));
}

// Button, black screen and destination.
void finish(Run& run, GameOver::End end, game::SceneExit exit) {
    for (int i = 0; i < 100 && run.over()->phase != GameOver::Phase::Done; ++i)
        run.step(i % 20 < 2 ? static_cast<std::uint16_t>(Pad::B) : std::uint16_t{0});
    check(run.over()->phase == GameOver::Phase::Done && run.over()->end == end && run.stage().exit() == exit,
          std::string("B ends Game Over: ") + (end == GameOver::End::NewGame ? "name entry and new game" : "restart"));
}

// Compare OAM, sprite tiles, HUD rows and party colors with the dump.
void compare_figures_picture(const std::filesystem::path& dir, int frame, const PpuState& got) {
    PpuState want = got;
    if (!test::load_recorded_state(dir, frame, want)) return check(false, evermore::format("missing state_{}", frame));
    constexpr std::size_t kHudRows = 0x1000 + 25 * 64, kHudBytes = 2 * 64;
    int vram = 0, hud = 0, colors = 0;
    const int oam = test::oam_differs(got, want);
    for (std::size_t i = 0xC000; i < want.vram.size(); ++i) vram += got.vram[i] != want.vram[i];
    for (std::size_t i = kHudRows; i < kHudRows + kHudBytes; ++i) hud += got.vram[i] != want.vram[i];
    for (std::size_t i = 224; i < want.cgram.size(); ++i) colors += got.cgram[i] != want.cgram[i];
    check(oam == 0 && vram == 0 && hud == 0 && colors == 0,
          evermore::format("frame {}: {} differing sprites, {} sprite tiles, {} HUD rows, {} colors", frame, oam, vram,
                           hud, colors));
}

void report_gaps(const game::SceneReport& r) {
    std::string gaps;
    for (const std::string& g : r.gaps) gaps += " [" + g + "]";
    check(r.halt.empty(), "no halt: " + r.halt);
    std::printf("     Zweige ohne Nachbau:%s\n", gaps.empty() ? " keine" : gaps.c_str());
    check(gaps.find("$9084") == std::string::npos && gaps.find("$91BA16") == std::string::npos &&
              gaps.find("Hund ohne") == std::string::npos,
          "every death path is implemented");
}

// ---- Without a recording: from the prologue to the first playable map ----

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
    check(p.carry != nullptr, "the prologue ends on map 70");
    return p.carry != nullptr;
}

// A lethal hit against a figure, as in the recording pokes.
void strike(script::Vm& vm, std::uint16_t figure) {
    vm.w16(figure + kHp, 1);
    vm.w16(figure + kPending, 1);
    vm.w16(figure + kFlags, static_cast<std::uint16_t>(vm.r16(figure + kFlags) | kHit));
}

// Inject a lethal hit against the boy before the figures on the next hits passes.
struct Hitter {
    int hits = 0, dog_hits = 0;
    bool retry = false;  // Set flag $496 and a name, as in the jungle.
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

// The 16 slots of running effects and shots: the game over clears them ($8EE13A).
std::vector<std::uint16_t> effect_slots() {
    std::vector<std::uint16_t> slots;
    for (std::uint16_t slot = 0x3378; slot <= 0x3578; slot += 0x40) slots.push_back(slot);
    for (std::uint16_t slot = 0x35EE; slot <= 0x38B2; slot += 0x76) slots.push_back(slot);
    return slots;
}

void check_slots_cleared(const std::vector<std::uint16_t>& slots, Bytes wram) {
    const auto left =
        std::count_if(slots.begin(), slots.end(), [wram](std::uint16_t slot) { return word(wram, slot) != 0; });
    check(slots.size() == 16 && left == 0,
          evermore::format("the game over clears {} slots of effects and shots, {} left", slots.size(), left));
}

void idle(game::Scene& s, int frames) {
    for (int i = 0; i < frames; ++i) s.step(0);
}

// Check whether the boy responds to Left and Right, then return him to roughly the same position.
bool walks(game::FieldStage& stage) {
    const std::uint16_t x = word(stage.wram(), kBoy + kX);
    for (int i = 0; i < 20; ++i) stage.step(pad(Pad::Right));
    const std::uint16_t right = word(stage.wram(), kBoy + kX);
    for (int i = 0; i < 20; ++i) stage.step(pad(Pad::Left));
    idle(stage, 30);
    return right != x;
}

// On the first death on map 70, the map's death script heals. Return false if the resulting state differs.
void die_once_and_be_healed(game::FieldStage& stage, Hitter& hitter) {
    hitter.hits = 1;
    idle(stage, 200);
    const ScriptMap& map = *stage.script_map();
    check(word(stage.wram(), kBoy + kHp) == kMaxHpBoy && !map.game_over() &&
              (word(stage.wram(), kBoy + kTalk) & 0x0200) == 0,
          evermore::format("first death on map 70: the death script heals to {} HP and is consumed",
                           word(stage.wram(), kBoy + kHp)));
}

// Wait for Game Over to ask for a button, returning false after 2000 frames.
bool wait_for_button(game::FieldStage& stage) {
    for (int i = 0; i < 2000; ++i) {
        const GameOver* over = stage.script_map()->game_over();
        if (over && over->phase == GameOver::Phase::Wait) return true;
        stage.step(0);
    }
    return false;
}

// Run past Game Over until a scene of type kind appears. If tap is set, press that button every 20 frames.
bool flow_to(game::Flow& flow, game::SceneKind kind, int limit, std::uint16_t tap = 0) {
    for (int i = 0; i < limit && flow.scene().kind() != kind; ++i) flow.step(i % 20 < 2 ? tap : 0);
    return flow.scene().kind() == kind;
}

// Compare colors from first up to end with half their value at death and count those checked. Color 190 is
// the damage number.
int half_faded(const std::array<std::uint16_t, 256>& at_death, const PpuState& now, std::size_t first,
               std::size_t end) {
    int checked = 0, wrong = 0;
    for (std::size_t i = first; i < end; ++i) {
        if (i == 190 || i % 16 == 0 || at_death[i] == 0) continue;
        ++checked;
        wrong += now.cgram[i] != dim_color(at_death[i], 128);
    }
    check(wrong == 0, evermore::format("half fade: {} of {} colors ({} to {}) differ", wrong, checked, first, end - 1));
    return checked;
}

// Run Game Over until it waits for a button. Figures and party fade from their own colors rather than black,
// and the Game Over song plays.
bool game_over_runs(game::Flow& flow) {
    std::array<std::uint16_t, 256> at_death{};
    int figures = 0, party = 0;
    for (int i = 0; i < 2000; ++i) {
        const ScriptMap* map = map_of(flow.scene());
        if (!map) return false;
        if (const GameOver* over = map->game_over()) {
            const PpuState& now = flow.scene().ppu();
            if (over->phase == GameOver::Phase::Dim && over->step == 1) at_death = now.cgram;
            // The frame shows the previous step's colors, so step 17 shows a factor of 128.
            if (over->phase == GameOver::Phase::Dim && over->step == 17) figures = half_faded(at_death, now, 129, 224);
            if (over->phase == GameOver::Phase::Hide && over->step == 17) party = half_faded(at_death, now, 225, 256);
            if (over->phase == GameOver::Phase::Wait) {
                check(figures > 0 && party >= 20 && flow.scene().song() == 24,
                      evermore::format("Game Over with {} figure colors, {} party colors, song {}", figures, party,
                                       flow.scene().song()));
                return true;
            }
        }
        flow.step(0);
    }
    return false;
}

// End Game Over with button and hold it until the next scene appears.
bool leave_game_over(game::Flow& flow, std::uint16_t button) {
    for (int i = 0; i < 20; ++i) flow.step(0);
    for (int i = 0; i < 100 && flow.scene().kind() == game::SceneKind::Field; ++i) flow.step(button);
    return flow.scene().kind() != game::SceneKind::Field;
}

// Retry: name entry (the held button is ignored), START, prologue, jungle.
bool retry_into_jungle(game::Flow& flow, std::uint16_t held) {
    if (flow.scene().kind() != game::SceneKind::NameEntry) return false;
    for (int i = 0; i < 200; ++i) flow.step(held);
    const auto* name = dynamic_cast<const game::NameStage*>(&flow.scene());
    check(name && name->scene().name() == std::vector<std::uint8_t>{'B', 'o', 'y'},
          "holding a button throughout neither changes nor confirms the name");
    for (int i = 0; i < 5; ++i) flow.step(0);
    if (!flow_to(flow, game::SceneKind::Intro, 300, pad(Pad::Start))) return false;
    flow.skip_film();
    const ScriptMap* map = map_of(flow.scene());
    if (!map || map->map() != kJungle) return false;
    const Bytes wram = map->script().mem;
    check(word(wram, kBoy + kHp) == kMaxHpBoy && word(wram, kDog + kHp) == kMaxHpDog && word(wram, kOver) == 0 &&
              (word(wram, kBoy + kTalk) & 0x0200) != 0 && word(wram, kBoy + kDeathScript) != 0,
          evermore::format("jungle: boy at {} HP with death script, dog at {} HP", word(wram, kBoy + kHp),
                           word(wram, kDog + kHp)));
    return true;
}

}  // namespace

// ---- Without a recording ----

EVERMORE_TEST_DATA(death_takes_the_control_and_the_game_goes_on) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    // Two otherwise identical runs: one with no input, one with all inputs available to the player.
    auto quiet = p.field(), busy = p.field();
    if (!quiet || !busy) return check(false, "map 70 after the prologue");
    Hitter hit_quiet, hit_busy;
    hit_quiet.arm(*quiet);
    hit_busy.arm(*busy);
    idle(*quiet, 60);
    idle(*busy, 60);
    check(walks(*quiet) && walks(*busy), "the boy moves on input beforehand");
    die_once_and_be_healed(*quiet, hit_quiet);
    die_once_and_be_healed(*busy, hit_busy);
    check(walks(*quiet) && walks(*busy), "he can move again afterward");

    hit_quiet.hits = hit_busy.hits = 1;
    constexpr std::array<Pad, 11> kKeys = {Pad::Up, Pad::Down, Pad::Left, Pad::Right,  Pad::L, Pad::R,
                                           Pad::B,  Pad::Y,    Pad::X,    Pad::Select, Pad::A};
    int differ = 0, rings = 0, frames = 0;
    bool waiting = false;
    for (; frames < 2000 && !waiting; ++frames) {
        const GameOver* over = busy->script_map()->game_over();
        // Use only directions and shoulder buttons during text: other buttons end pauses in the original.
        const bool text = over && over->phase >= GameOver::Phase::Text;
        std::uint16_t keys = pad(kKeys[static_cast<std::size_t>(frames / 3) % (text ? 6 : kKeys.size())]);
        if (!over && word(busy->wram(), kBoy + kHp) != 0) keys = 0;  // Until the hit lands.
        quiet->step(0);
        busy->step(keys);
        for (const std::size_t at : {std::size_t{0x00}, kX, kY, kHp, std::size_t{0x10}})
            differ += word(quiet->wram(), kBoy + at) != word(busy->wram(), kBoy + at);
        rings += busy->script_map()->in_ring();
        over = busy->script_map()->game_over();
        waiting = over && over->phase == GameOver::Phase::Wait;
    }
    check(waiting, evermore::format("Game Over waits for a button after {} frames", frames));
    check(differ == 0 && rings == 0,
          format("controls have no effect after death: {} differences, {} frames in the ring menu", differ, rings));
    check(busy->exit() == game::SceneExit::None && quiet->script_map()->song() == 24, "song 24, still on the map");
    report_gaps(busy->report());

    // B, black screen, restart: logo, title, START, name entry.
    for (int i = 0; i < 100 && busy->exit() == game::SceneExit::None; ++i)
        busy->step(i % 20 < 2 ? pad(Pad::B) : std::uint16_t{0});
    check(busy->exit() == game::SceneExit::Title, "B ends it with a restart");
    busy->set_pass_seam({});
    game::Flow flow(*p.data, std::move(busy));
    check(flow_to(flow, game::SceneKind::Boot, 5), "logo and title afterward");
    int to_song = 0;
    for (; to_song < 1000 && flow.scene().song() != 1; ++to_song) flow.step(0);
    check(to_song >= 347 && to_song <= 353,
          evermore::format("title song begins {} frames after restart (original 350)", to_song));
    for (int i = 0; i < 3000 && flow.scene().frame() < game::kTitlePressStartFrame; ++i) flow.step(0);
    check(flow_to(flow, game::SceneKind::NameEntry, 400, pad(Pad::Start)), "START at the title opens name entry");

    // A button during the logo after restart skips to the title.
    game::BootStage logo(*p.data, true);
    int skipped = 0;
    for (; skipped < 1000 && logo.song() != 1; ++skipped) logo.step(skipped == 60 ? pad(Pad::B) : std::uint16_t{0});
    check(skipped > 60 && skipped < 160, evermore::format("logo button skips to the title in {} frames", skipped));
}

EVERMORE_TEST_DATA(death_with_retry_flag_starts_again_in_the_jungle) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    auto stage = p.field();
    if (!stage) return check(false, "map 70 after the prologue");
    Hitter hitter;
    hitter.arm(*stage);
    idle(*stage, 60);
    die_once_and_be_healed(*stage, hitter);
    hitter.retry = true;
    hitter.hits = 1;
    const std::vector<std::uint16_t> slots = effect_slots();
    stage->set_pass_seam([hit = hitter.seam(), &slots](script::Vm& vm) {
        hit(vm);
        if (vm.mem[kEndFlags] & 0x40)
            for (const std::uint16_t slot : slots) vm.w16(slot, 1);
    });
    check(wait_for_button(*stage), "Game Over");
    check_slots_cleared(slots, stage->wram());
    for (int i = 0; i < 100 && stage->exit() == game::SceneExit::None; ++i)
        stage->step(i % 20 < 2 ? pad(Pad::B) : std::uint16_t{0});
    check(stage->exit() == game::SceneExit::Retry, "with flag $496: name entry and a new game");
    stage->set_pass_seam({});
    game::Flow flow(*p.data, std::move(stage));
    check(flow_to(flow, game::SceneKind::NameEntry, 5), "name entry");
    const auto* name = dynamic_cast<const game::NameStage*>(&flow.scene());
    check(name && name->scene().name() == std::vector<std::uint8_t>{'B', 'o', 'y'}, "the name is already present");
    for (int i = 0; i < 150; ++i) flow.step(0);
    check(flow_to(flow, game::SceneKind::Intro, 300, pad(Pad::Start)), "START: new game");
    check(flow_to(flow, game::SceneKind::Field, 4000), "the start script leads to the jungle");
    const ScriptMap* map = map_of(flow.scene());
    if (!map) return check(false, "playable map");
    const Bytes wram = map->script().mem;
    check(map->map() == kJungle && word(wram, kBoy + kHp) == kMaxHpBoy && word(wram, kDog + kHp) == kMaxHpDog &&
              word(wram, kOver) == 0,
          evermore::format("map {} with {} and {} HP", map->map(), word(wram, kBoy + kHp), word(wram, kDog + kHp)));
    const std::uint16_t x = word(wram, kBoy + kX);
    for (int i = 0; i < 20; ++i) flow.step(pad(Pad::Left));
    check(word(map_of(flow.scene())->script().mem, kBoy + kX) < x, "the boy can move");
    check(flow.report().halt.empty(), "no halt: " + flow.report().halt);
}

EVERMORE_TEST_DATA(death_again_after_a_retry) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    auto stage = p.field();
    if (!stage) return check(false, "map 70 after the prologue");
    Hitter hitter;
    hitter.arm(*stage);
    game::Flow flow(*p.data, std::move(stage));
    flow.set_map_seam(hitter.seam());
    for (int i = 0; i < 60; ++i) flow.step(0);
    hitter.hits = 1;
    for (int i = 0; i < 200; ++i) flow.step(0);
    hitter.retry = true;
    hitter.hits = 1;
    check(game_over_runs(flow), "Game Over on map 70");
    check(leave_game_over(flow, pad(Pad::Start)), "START ends it");
    check(retry_into_jungle(flow, pad(Pad::Start)), "retry");

    // In the jungle the dog dies first, then the boy. The death script there sets flag $496 itself.
    hitter.retry = false;
    for (int i = 0; i < 100; ++i) flow.step(0);
    hitter.dog_hits = 1;
    for (int i = 0; i < 200; ++i) flow.step(0);
    const ScriptMap* map = map_of(flow.scene());
    check(map && word(map->script().mem, kDog + kHp) == 0 && !map->game_over(), "the dog is down");
    hitter.hits = 1;
    check(game_over_runs(flow), "second Game Over");
    check(leave_game_over(flow, pad(Pad::B)), "B ends it");
    check(retry_into_jungle(flow, pad(Pad::B)), "second retry, the dog is back");
    map = map_of(flow.scene());
    if (!map) return;
    const std::uint16_t x = word(map->script().mem, kBoy + kX);
    const std::uint16_t dog_x = word(map->script().mem, kDog + kX), dog_y = word(map->script().mem, kDog + kY);
    for (int i = 0; i < 60; ++i) flow.step(pad(Pad::Left));
    for (int i = 0; i < 60; ++i) flow.step(0);
    map = map_of(flow.scene());
    if (!map) return check(false, "still on the map");
    check(word(map->script().mem, kBoy + kX) < x, "the boy can move");
    check(word(map->script().mem, kDog + kX) != dog_x || word(map->script().mem, kDog + kY) != dog_y,
          evermore::format("the dog moves too: from {}/{} to {}/{}", dog_x, dog_y, word(map->script().mem, kDog + kX),
                           word(map->script().mem, kDog + kY)));
    check(flow.report().halt.empty(), "no halt: " + flow.report().halt);
}

EVERMORE_TEST_DATA(death_again_after_a_restart) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    auto stage = p.field();
    if (!stage) return check(false, "map 70 after the prologue");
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
              evermore::format("round {}: the first death heals", round));
        hitter.hits = 1;
        check(game_over_runs(flow), evermore::format("round {}: Game Over", round));
        check(leave_game_over(flow, pad(Pad::B)) && flow.scene().kind() == game::SceneKind::Boot, "restart");
        // The held button does not skip the logo.
        int to_song = 0;
        for (; to_song < 1000 && flow.scene().song() != 1; ++to_song) flow.step(pad(Pad::B));
        check(to_song >= 340 && to_song <= 353,
              evermore::format("with a held button, the title song still starts after {} frames", to_song));
        if (round == 2) break;
        flow.step(0);
        flow.skip_film();
        check(flow_to(flow, game::SceneKind::NameEntry, 400, pad(Pad::Start)), "START at the title");
        for (int i = 0; i < 300; ++i) flow.step(0);
        // The cursor is on "Ok". One step right selects "A".
        for (const Pad key : {Pad::Right, Pad::B}) {
            for (int i = 0; i < 3; ++i) flow.step(pad(key));
            for (int i = 0; i < 10; ++i) flow.step(0);
        }
        check(flow_to(flow, game::SceneKind::Intro, 300, pad(Pad::Start)), "new game");
        flow.skip_film();
        map = map_of(flow.scene());
        if (!map) return check(false, "back on the map");
        check(map->map() == game::kIntroEndMap && word(map->script().mem, kDog + kHp) == kMaxHpDog &&
                  word(map->script().mem, kBoy + kHp) == kMaxHpBoy && word(map->script().mem, kOver) == 0,
              evermore::format("map {} with full HP", map->map()));
    }
    check(flow.report().halt.empty(), "no halt: " + flow.report().halt);
}

// Take the same route through Game as evermore.exe, with its default "Skip intro" setting and audio.
EVERMORE_TEST_DATA(death_through_the_game_with_skip_intro) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    for (const bool retry : {false, true}) {
        auto stage = p.field();
        if (!stage) return check(false, "map 70 after the prologue");
        Hitter hitter;  // Must outlive game.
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
        // Press vk every 20 frames until a scene of type kind appears.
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
            check(tap_to('S', game::SceneKind::Boot, 1000), "Game Over, B: restart");
            check(game.flow().scene().frame() >= game::kTitlePressStartFrame && !sound.songs.empty() &&
                      sound.songs.back() == 1,
                  "skips to Press START and plays the title song");
            continue;
        }
        check(tap_to('S', game::SceneKind::NameEntry, 1000), "Game Over, B: name entry");
        run(150);
        check(tap_to(VK_RETURN, game::SceneKind::Field, 600), "START: the new game starts directly on a map");
        const ScriptMap* map = map_of(game.flow().scene());
        if (!map) return check(false, "playable map");
        const std::uint16_t x = word(map->script().mem, kBoy + kX);
        keys.down[VK_LEFT] = true;
        run(30);
        map = map_of(game.flow().scene());
        check(map && map->map() == kJungle && word(map->script().mem, kBoy + kX) < x, "the boy can move in the jungle");
    }
}

EVERMORE_TEST_DATA(death_god_mode_spares) {
    Playable p;
    if (!play_intro(rom_dir, p)) return;
    auto stage = p.field();
    if (!stage) return check(false, "map 70 after the prologue");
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
          evermore::format("god mode: {} HP, spared {} times, no deaths", word(stage->wram(), kBoy + kHp),
                           stage->report().spared));
}

// ---- Comparison with recordings ----

EVERMORE_TEST_DATA(death_dog_matches_recording) {
    const Case c{"jungle-dog", "121-dschungel-kontrolle", kJungle, 27250, deadly_hit(27260, kDog)};
    Loaded l;
    if (!load_case(rom_dir, c, l)) return;
    Run run(*l.data, l.rec, c.map, c.entry, c.pokes, l.wram, l.base);
    if (!run.playable()) return check(false, "gameplay in the jungle");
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
    check(word(run.wram(), kDog + kHp) == 0 && !run.over(), "the dog remains dead and the game continues");
    report_gaps(run.stage().report());
}

EVERMORE_TEST_DATA(death_boy_in_jungle_matches_recording) {
    const Case c{"jungle-boy", "121-dschungel-kontrolle", kJungle, 27250, deadly_hit(27260, kBoy)};
    Loaded l;
    if (!load_case(rom_dir, c, l)) return;
    Run run(*l.data, l.rec, c.map, c.entry, c.pokes, l.wram, l.base);
    if (!run.playable()) return check(false, "gameplay in the jungle");
    Compare compare;
    GameOverSeen seen;
    check(run_to_wait(run, l.rec, compare, {27720, 27780}, seen), "Game Over reaches the wait for a button");
    if (!run.over()) return;
    compare.report("der Junge stirbt, der Hund lebt", 435);
    compare_game_over(l.rec, 27339, 27849, seen);
    check_phases(seen, 261);
    report_gaps(run.stage().report());
    finish(run, GameOver::End::NewGame, game::SceneExit::Retry);

    // Continue as in the recording: enter "Boy", press START and begin the jungle again.
    auto stage = run.release();
    stage->set_pass_seam({});
    game::Flow flow(*l.data, std::move(stage));
    check(flow_to(flow, game::SceneKind::NameEntry, 5), "name entry");
    for (int i = 0; i < 150; ++i) flow.step(0);
    check(flow_to(flow, game::SceneKind::Intro, 300, pad(Pad::Start)), "START: new game");
    check(flow_to(flow, game::SceneKind::Field, 4000), "reaches player control in the jungle");
    std::vector<std::uint8_t> want;
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !test::read_file(l.rec.dir / "state_29040_wram.bin", want)) return check(false, "state 29040");
    const Bytes got = map->script().mem;
    // Position after walking in (dump 29040 is still in the middle of it), HP and names from the dump.
    const auto* arrived = l.rec.frames.at(29090);
    if (!arrived) return check(false, "frame 29090 in the recording");
    for (const std::size_t at : {kBoy + kX, kBoy + kY, kBoy + kHp, kDog + kHp, std::size_t{script::kDogName},
                                 std::size_t{script::kDogName + 2}, std::size_t{script::kBoyName}}) {
        const bool position = at == kBoy + kX || at == kBoy + kY;
        const std::uint16_t expected = word(position ? *arrived : want, at);
        check(word(got, at) == expected,
              evermore::format("new game ${:04X}: {:X}, original {:X}", at, word(got, at), expected));
    }
    // The new game matches the original: death script attached to the figure again, palette buffer, colors and frame.
    // $22EA/$22EB: the new game cleared flags $493-$495 set by $8EE3CB. $499 remains set.
    for (const std::size_t at : {kBoy + kDeathScript, kBoy + kTalk, kDog + kTalk, kEndFlags})
        check(word(got, at) == word(want, at),
              evermore::format("new game ${:04X}: {:X}, original {:X}", at, word(got, at), word(want, at)));
    for (int i = 0; i < 40; ++i) flow.step(0);
    map = map_of(flow.scene());
    std::vector<std::uint8_t> there;
    if (!map || !test::read_file(l.rec.dir / "state_29090_wram.bin", there)) return check(false, "state 29090");
    int buffer = 0;
    for (std::size_t i = 16; i < 256; ++i)
        buffer +=
            word(map->script().mem, script::kPaletteBuffer + 2 * i) != word(there, script::kPaletteBuffer + 2 * i);
    check(buffer == 0, evermore::format("palette buffer after retry: {} colors differ from the original", buffer));
    compare_background(l.rec.dir, 29090, flow.scene().ppu());
    check(flow.report().halt.empty(), "no halt: " + flow.report().halt);
}

EVERMORE_TEST_DATA(death_both_matches_recording) {
    Case c{"jungle-both", "121-dschungel-kontrolle", kJungle, 27250, deadly_hit(27260, kDog)};
    for (const Poke& poke : deadly_hit(27450, kBoy)) c.pokes.push_back(poke);
    Loaded l;
    if (!load_case(rom_dir, c, l)) return;
    Run run(*l.data, l.rec, c.map, c.entry, c.pokes, l.wram, l.base);
    if (!run.playable()) return check(false, "gameplay in the jungle");
    Compare compare;
    GameOverSeen seen;
    check(run_to_wait(run, l.rec, compare, {27920, 27980}, seen), "Game Over reaches the wait for a button");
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
    Run run(*l.data, l.rec, c.map, c.entry, c.pokes, l.wram, l.base);
    if (!run.playable()) return check(false, "gameplay on map 70");
    Compare compare;
    GameOverSeen seen;
    // The first shot (21421) is lethal and the death script heals. The next shot (21537) ends the game.
    for (int i = 0; i < 400 && run.tick() < l.rec.tick_of.at(21430); ++i) {
        run.step(run.keys());
        compare.add(run);
        add_effects(run, seen);
    }
    check(run.tick() >= l.rec.tick_of.at(21430), "the clock reaches frame 21430 within 400 frames");
    check(word(run.wram(), kBoy + kHp) == kMaxHpBoy && !run.over(), "after the first death, combat continues at 30 HP");
    check(run_to_wait(run, l.rec, compare, {21900, 22100}, seen), "Game Over reaches the wait for a button");
    if (!run.over()) return;
    compare_effects(seen.effects, recorded_effects(l.rec, c.entry, 21538), 2);
    compare.report("der Junge stirbt im ersten Kampf", 705);
    compare_game_over(l.rec, 21538, 22199, seen);
    check_phases(seen, 261);
    report_gaps(run.stage().report());
    finish(run, GameOver::End::Title, game::SceneExit::Title);
}

// The boy falls while the last enemy dies or while the victory script runs. Game Over starts on the next
// pass ($8EE41F), including during text and scripts, so the game cannot stall at 0 HP. The recording covers
// only the fight, so this part has no original comparison.
EVERMORE_TEST_DATA(death_with_the_last_enemy_does_not_hang) {
    const Case c{"boy", "78-kampf-beginn", game::kIntroEndMap, 21300, {}};
    Loaded l;
    if (!load_case(rom_dir, c, l)) return;
    static constexpr int kHeal = 5, kRobots = 20;  // Passes: first death (healed), both robots.
    // Second hit just after the robots and at several points in the victory scene through to the jungle.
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
              evermore::format("hit on pass {}: fell at frame {}, Game Over from {}, ended after {}", second, fallen,
                               over, frames));
        check(stage.report().halt.empty(), "no halt: " + stage.report().halt);
    }
}
