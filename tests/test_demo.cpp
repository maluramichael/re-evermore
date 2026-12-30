// The demo of the title (no START) against the recording of the original, pass by pass: map, camera, boy and brightness
// from trace.csv, and the pictures of its checkpoints. The run comes from power-on like in the game; only the random
// numbers are those of the recording, because the original stirs them in its idle loop (docs/architecture.md, principle
// 6), and villagers, enemies and the dog follow them.
//
// Recording (EVERMORE_DEMO, else <rom folder>/../demo): docs/slice/eingaben.md, section Demo.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/format.h"
#include "e2e_compare.h"
#include "e2e_trace.h"
#include "game/flow.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/menu_stages.h"
#include "game_support.h"
#include "save/sram.h"
#include "scene/intro.h"
#include "scene/pad.h"
#include "script/memory.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;

namespace {

constexpr int kFirstDemoFrame = 2770;  // first frame of map 24 that is not switched off
constexpr int kLastDemoFrame = 6128;   // black after the last page; then the volume goes down and the console resets
constexpr int kFirstCheckpoint = 17, kLastCheckpoint = 27;
// From the fade of the title to its return the picture of the original is black for at most 156 frames, before map 24
// (trace.csv, frames 2615 to 2770; 98 before the logo, 124 before the title).
constexpr int kLongestBlack = 156;

struct Recording {
    test::Trace trace;
    test::PassClock clock;
    std::vector<std::uint8_t> start_wram;  // of the first checkpoint
    std::vector<test::Checkpoint> checkpoints;

    bool load(const std::filesystem::path& dir) {
        if (!test::read_trace(dir / "trace.csv", trace) || trace.rows.size() <= kLastDemoFrame) return false;
        trace.rows.resize(kLastDemoFrame + 1);  // the console resets after it and counts its passes from 0 again
        clock = test::trace_clock(trace);
        for (test::Checkpoint& c : test::list_checkpoints(dir))
            if (c.number >= kFirstCheckpoint && c.number <= kLastCheckpoint) checkpoints.push_back(std::move(c));
        return checkpoints.size() == kLastCheckpoint - kFirstCheckpoint + 1 &&
               test::read_file(checkpoints.front().dir / "wram.bin", start_wram) &&
               start_wram.size() == script::kWramSize;
    }
};

class DemoRun {
public:
    DemoRun(const game::GameData& data, const game::BootStage& title, const Recording& recording)
        : recording_(recording),
          carry_(title.carry()),
          scene_(std::make_unique<IntroScene>(
              data.rom(), [&data](int map) { return data.room(map); }, carry_->memory, title.ppu(), title.frame(),
              &carry_->field)) {
        scene_->before_figures = [this](script::Vm& vm) { feed(vm); };
    }
    const IntroScene& scene() const { return *scene_; }
    std::uint32_t tick() const { return scene_->script().r32(script::kTick); }
    void step() { scene_->step(); }

private:
    // What the original carries over from the title or turns in its idle loop.
    void feed(script::Vm& vm) const {
        const std::uint32_t tick = vm.r32(script::kTick);
        // A pass draws nothing before its figures, also when it loads a map first.
        const test::Trace::Row* row = recording_.trace.row(recording_.clock.frame_of(tick).value_or(0) - 1);
        if (row && row->rng != 0) test::set_trace_rng(vm, row->rng);
        // The timer of the figures ($8FDBDE) has run since the console was switched on, the engine starts it here.
        if (tick == peek_u32(recording_.start_wram, script::kTick) + 1)
            for (const int word : {0x0E9A, 0x0E98, 0x107E})
                vm.w16(script::u16(word), peek_u16(recording_.start_wram, static_cast<std::size_t>(word)));
    }

    const Recording& recording_;
    std::shared_ptr<const game::SceneCarry> carry_;
    std::unique_ptr<IntroScene> scene_;
};

struct Differences {
    std::map<std::string, std::pair<int, std::string>> fields;
    int values = 0;
    void note(const char* name, int frame, int got, int want) {
        ++values;
        if (got == want) return;
        auto& [count, first] = fields[name];
        if (!count++) first = evermore::format("first in frame {}: {} instead of {}", frame, got, want);
    }
};

// The state after the last frame of a pass against the last line of the recording with it.
void compare_pass(const DemoRun& run, int frame, const test::Trace::Row& want, Differences& d) {
    const script::Vm& vm = run.scene().script();
    d.note("camera x", frame, vm.r16(script::kScrollX), want.cam_x);
    d.note("camera y", frame, vm.r16(script::kScrollY), want.cam_y);
    d.note("boy x", frame, vm.r16(script::kBoyEntity + 0x1Au), want.boy_x);
    d.note("boy y", frame, vm.r16(script::kBoyEntity + 0x1Cu), want.boy_y);
    d.note("brightness", frame, run.scene().ppu().regs.inidisp, want.inidisp);
}

test::Result compare_to(const PpuState& ppu, test::Checkpoint c) {
    c.number = 0;  // the exceptions of compare belong to the numbers of another recording
    return test::compare(ppu, c, std::filesystem::path(test::exe_dir()) / "demo");
}

void compare_picture(const DemoRun& run, const test::Checkpoint& c) {
    const test::Result r = compare_to(run.scene().ppu(), c);
    // The figures' timer is only set after the first one (feed): until then other random numbers pick other places for
    // the characters of the sprites, the picture is the same.
    const bool memory_equal = !r.memory.counted || c.number == kFirstCheckpoint;
    check(r.bad_pixels == 0 && memory_equal,
          evermore::format("{}-{}: {} pixels differ ({}, {} to {}, {}){}", c.number, c.name, r.bad_pixels, r.x0, r.y0,
                           r.x1, r.y1, r.memory.text));
}

}  // namespace

EVERMORE_TEST_DATA(game_flow_demo_matches_recording) {
    const auto dir = test::dump_dir(rom_dir, "EVERMORE_DEMO", "demo");
    if (!test::require_dump(dir / "trace.csv", "recording of the demo")) return;
    Recording recording;
    if (!recording.load(dir)) return check(false, "the recording of the demo is not complete: " + dir.string());
    const auto data = test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");

    game::BootStage title(*data);
    for (int i = 0; i < 3000 && title.exit() == game::SceneExit::None; ++i) title.step(0);
    check(title.exit() == game::SceneExit::Demo, "the title without START leads to the demo");
    DemoRun run(*data, title, recording);

    // Pass by pass; the console needs more frames where it loads, so a checkpoint belongs to the pass that began last,
    // as many frames after it.
    Differences differences;
    std::size_t next = 0;
    int passes = 0, in_pass = 0;
    const std::uint32_t last = recording.trace.rows.back().pass;
    for (int i = 0; i < 6000 && run.tick() < last && !run.scene().restarts(); ++i) {
        const std::uint32_t before = run.tick();
        run.step();
        if (!run.scene().script().error.empty()) break;
        in_pass = run.tick() == before ? in_pass + 1 : 0;
        test::PassClock::At at;
        if (next < recording.checkpoints.size() && recording.clock.at(recording.checkpoints[next].frame, at) &&
            at.tick == run.tick() && at.frames_after == in_pass)
            compare_picture(run, recording.checkpoints[next++]);
        if (run.tick() == before) continue;
        ++passes;
        const auto frame = recording.clock.frame_of(run.tick());
        const auto* row = frame ? recording.trace.row(*frame) : nullptr;
        if (!row) return check(false, "pass " + std::to_string(run.tick()) + " is not in the recording");
        if (*frame > kFirstDemoFrame) compare_pass(run, *frame, *row, differences);
    }
    check(run.scene().script().error.empty(), "no script stops: " + run.scene().script().error);
    for (const std::string& gap : run.scene().actors().gaps()) check(false, "not built: " + gap);
    for (const auto& [name, d] : differences.fields)
        check(false, evermore::format("{}: {} passes differ, {}", name, d.first, d.second));
    check(next == recording.checkpoints.size(),
          evermore::format("{} of {} checkpoints compared", next, recording.checkpoints.size()));
    check(run.tick() == last, evermore::format("{} passes, {} values compared, up to pass {} of {}", passes,
                                               differences.values, run.tick(), last));
}

namespace {

bool black(const PpuState& p) {
    return (p.regs.inidisp & 0x80) || (p.regs.inidisp & 0x0F) == 0;
}

// The flow in the demo, frames steps after the first picture of a map.
std::unique_ptr<game::Flow> flow_in_demo(const game::GameData& data, int map, int frames) {
    auto flow = std::make_unique<game::Flow>(data, std::make_unique<game::BootStage>(data));
    const auto there = [&s = *flow, map] {
        return s.scene().kind() == game::SceneKind::Demo && s.scene().info().map == map && !black(s.scene().ppu());
    };
    for (int i = 0; i < 9000 && !there(); ++i) flow->step(0);
    for (int i = 0; i < frames; ++i) flow->step(0);
    return flow;
}

// Every button but START in turn, each held for four frames.
std::uint16_t other_button(int i) {
    constexpr Pad kButtons[] = {Pad::A,      Pad::B,  Pad::X,    Pad::Y,    Pad::L,    Pad::R,
                                Pad::Select, Pad::Up, Pad::Down, Pad::Left, Pad::Right};
    return i % 20 < 4 ? static_cast<std::uint16_t>(kButtons[i / 20 % 11]) : std::uint16_t{0};
}

// What the flow shows from the title on: scenes, maps of the demo and songs with their frame, and the longest black.
struct Seen {
    std::string text;
    int longest_black = 0;
    bool title_again = false;
    game::SceneKind kind = game::SceneKind::Boot;
    int map = -1, song = -1, dark = 0;
    bool waited = false, restarted = false;  // black counts from the waiting title on
};

void look(Seen& seen, const game::Scene& s, int i) {
    if (s.kind() != seen.kind) {
        seen.kind = s.kind();
        seen.map = seen.song = -1;
        seen.text += evermore::format(" {}@{}", s.name(), i);
        seen.restarted = seen.kind == game::SceneKind::Boot;
    }
    if (seen.kind == game::SceneKind::Demo && s.info().map != seen.map) {
        seen.map = s.info().map;
        seen.text += evermore::format(" map {}@{}", seen.map, i);
    }
    if (s.song() != seen.song && s.song() != 0) {
        seen.song = s.song();
        seen.text += evermore::format(" song {}@{}", seen.song, i);
    }
    seen.waited = seen.waited || s.frame() > game::kTitlePressStartFrame;
    seen.dark = black(s.ppu()) && seen.waited ? seen.dark + 1 : 0;
    seen.longest_black = std::max(seen.longest_black, seen.dark);
    seen.title_again = seen.restarted && s.frame() >= game::kTitlePressStartFrame;
}

}  // namespace

EVERMORE_TEST_DATA(game_flow_title_without_start_plays_demo) {
    const auto data = test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    // The second run taps all buttons but START in turn during the demo: the same scenes in the same frames.
    std::vector<std::string> runs;
    for (const bool tapped : {false, true}) {
        game::Flow flow(*data, std::make_unique<game::BootStage>(*data));
        Seen seen;
        for (int i = 0; i < 9000 && !seen.title_again; ++i) {
            const bool press = tapped && flow.scene().kind() == game::SceneKind::Demo;
            flow.step(press ? other_button(i) : std::uint16_t{0});
            look(seen, flow.scene(), i);
        }
        check(seen.title_again, "the title stands again:" + seen.text);
        check(seen.longest_black <= kLongestBlack,
              evermore::format("never black longer than the original: {} of {} frames", seen.longest_black,
                               kLongestBlack));
        runs.push_back(seen.text);
    }
    check(runs[0] == runs[1], "buttons other than START change nothing:" + runs[1]);
}

EVERMORE_TEST_DATA(game_flow_demo_start_leads_to_name_entry) {
    const auto data = test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    // The brightness of every frame from START to the name entry at full brightness.
    const auto press_start = [](game::Flow& flow) {
        std::string seen;
        bool full = false;
        for (int i = 0; i < 400 && !full; ++i) {
            flow.step(i < test::kStartHeldSteps ? static_cast<std::uint16_t>(Pad::Start) : std::uint16_t{0});
            const int now = flow.scene().ppu().regs.inidisp;
            seen += evermore::format(" {}", now);
            full = flow.scene().kind() == game::SceneKind::NameEntry && now == 15;
        }
        return seen;
    };
    game::Flow title(*data, std::make_unique<game::BootStage>(*data));
    while (title.scene().frame() < game::kTitlePressStartFrame + 30) title.step(0);
    const std::string from_title = press_start(title);

    // START 100 frames after full brightness on map 10, like in the recording.
    const auto flow = flow_in_demo(*data, 10, 114);
    const std::string from_demo = press_start(*flow);
    check(from_demo == from_title, "fade out and in as after START on the title:" + from_demo);

    const auto dir = test::dump_dir(rom_dir, "EVERMORE_DEMO_START", "demo-start");
    const auto recorded = test::list_checkpoints(dir);
    if (!recorded.empty() && recorded.back().name == "demo-left") {
        const test::Result r = compare_to(flow->scene().ppu(), recorded.back());
        check(r.bad_pixels == 0,
              evermore::format("name entry like in the recording: {} pixels differ{}", r.bad_pixels, r.memory.text));
    }

    // A name, START: the prologue begins, not the demo again.
    const auto tap = [&flow](Pad b) {
        flow->step(static_cast<std::uint16_t>(b));
        for (int i = 0; i < 9; ++i) flow->step(0);
    };
    for (const Pad b : {Pad::Up, Pad::B, Pad::Start}) tap(b);
    for (int i = 0; i < 400 && flow->scene().kind() == game::SceneKind::NameEntry; ++i) flow->step(0);
    check(flow->scene().kind() == game::SceneKind::Intro, std::string("the prologue follows: ") + flow->scene().name());
    for (int i = 0; i < 1500; ++i) flow->step(0);
    check(flow->scene().kind() == game::SceneKind::Intro && flow->scene().info().map != 24,
          "and goes on, map " + std::to_string(flow->scene().info().map));
}

EVERMORE_TEST_DATA(game_flow_demo_start_with_save_leads_to_load_menu) {
    Sram sram;
    try {
        sram = load_sram(test::rom_file(rom_dir, "../save/menu_a.srm"));
    } catch (const std::runtime_error&) {
        return test::skip(rom_dir + "/../save/menu_a.srm is missing");
    }
    const auto data = test::game_data(rom_dir, sram);
    if (!data) return check(false, "Europe ROM loaded");
    const auto flow = flow_in_demo(*data, 24, 40);
    // A snapshot in the demo goes on like the demo itself.
    const game::Snapshot saved = flow->save();
    for (int i = 0; i < 60; ++i) flow->step(0);
    const PpuState later = flow->scene().ppu();
    flow->load(saved);
    for (int i = 0; i < 60; ++i) flow->step(0);
    check(test::same_ppu(later, flow->scene().ppu()), "a loaded snapshot plays the same demo");
    for (int i = 0; i < 60 && flow->scene().kind() == game::SceneKind::Demo; ++i)
        flow->step(i < test::kStartHeldSteps ? static_cast<std::uint16_t>(Pad::Start) : std::uint16_t{0});
    check(flow->scene().kind() == game::SceneKind::LoadSelect,
          std::string("with a save START leads to the load menu: ") + flow->scene().name());
}

EVERMORE_TEST_DATA(game_flow_demo_skipped_only_by_esc) {
    const auto data = test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    // The setting "skip intro" leaves the demo alone.
    game::GameSetup setup;
    setup.skip_intro = true;
    game::Game game(*data, std::make_unique<game::BootStage>(*data), setup);
    const test::FakeKeys keys;
    const auto kind = [&game] { return game.flow().scene().kind(); };
    for (int i = 0; i < 2000 && kind() != game::SceneKind::Demo; ++i) game.update(keys.query(), 1);
    for (int i = 0; i < 300; ++i) game.update(keys.query(), 1);
    check(kind() == game::SceneKind::Demo && game.flow().scene().info().map == 24, "the demo runs with skip intro");
    // Esc skips it to the logo, as every film.
    game::Flow flow(*data, std::make_unique<game::BootStage>(*data));
    while (flow.scene().kind() != game::SceneKind::Demo) flow.step(0);
    check(flow.film_running(), "the demo counts as a film");
    flow.skip_film();
    check(flow.scene().kind() == game::SceneKind::Boot && flow.scene().info().map == 0, "skipped: the logo");
}
