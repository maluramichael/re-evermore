// Scene flow, input, developer keys and snapshots (engine/game, engine/debug). All invisible: the window is a test
// window with visible = false, keys arrive as window messages at exactly this window (HANDBUCH.md section 22), the
// flow runs without real time and without sound.
#include "os_compat.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "debug/debug_keys.h"
#include "debug/debug_text.h"
#include "debug/overlay.h"
#include "game/checkpoint.h"
#include "game/clock.h"
#include "game/devstate.h"
#include "game/field_stage.h"
#include "game/flow.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/input.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"
#include "game/replay.h"
#include "game_support.h"
#include "gfx/ppu.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "options.h"
#include "platform/win32_util.h"
#include "platform/window.h"
#include "post_keys.h"
#include "re/file.h"
#include "rom/rom_check.h"
#include "save/sram.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::FakeKeys;
using evermore::test::game_data;
using evermore::test::same_ppu;
using evermore::test::skip;
using evermore::test::tap;

namespace {

// START in the title as test channel -keys: pressed in step, as long as in the Mesen runs (tests/support.h).
std::string start_keys(int step) {
    return evermore::format("{}:Enter:{}", step, evermore::test::kStartHeldSteps);
}

// The flow against the slice run, without lag (docs/plan.md): two places where the original needs one frame more
// than the flow. After START (step kSliceStartStep) the first sound command ($28 F0) in the port recording comes in
// frame 2155, in the flow in 2154; the brightness however fades out frame by frame as in the original
// (tests/test_e2e.cpp, timing BOOT). Before the name entry the original shows two black frames (trace.csv: INIDISP
// $8F in 2171 and 2172, BG mode 4 from 2173), the flow one.
constexpr int kSliceStartSoundLag = 1;
constexpr int kSliceNameEntryLag = 1;

constexpr std::uint16_t bits(Pad p) {
    return static_cast<std::uint16_t>(p);
}

Window hidden_window() {
    WindowOptions o;
    o.visible = false;
    o.client_w = kSnesWidth;
    o.client_h = kSnesHeight;
    return Window(o);
}

void run_until(Game& game, const debug::KeyDown& keys, int frame, int limit = 6000) {
    for (int i = 0; i < limit && game.flow().scene().frame() < frame; ++i) game.update(keys, 1);
}

}  // namespace

namespace {
// Scene without picture, only with sound commands (for SoundForward).
class SoundScene final : public Scene {
public:
    std::vector<game::SoundCommand> list;
    SceneKind kind() const override { return SceneKind::Intro; }
    const char* name() const override { return "SOUND"; }
    int frame() const override { return 0; }
    void step(std::uint16_t) override {}
    const PpuState& ppu() const override { return ppu_; }
    SceneInfo info() const override { return {}; }
    int song() const override { return 0; }
    evermore::span<const game::SoundCommand> sounds() const override { return list; }
    SceneExit exit() const override { return SceneExit::None; }
    std::unique_ptr<Scene> clone() const override { return std::make_unique<SoundScene>(*this); }

private:
    PpuState ppu_;
};
}  // namespace

EVERMORE_TEST(game_sound_forward) {
    SoundScene s;
    std::vector<int> sent;
    const auto send = [&sent](const game::SoundCommand& c) { sent.push_back(c.cmd); };
    SoundForward f;
    s.list = {{1, 0x30}, {1, 0x04}};
    f.sync(s, false, send);
    check(sent == std::vector<int>{0x30, 0x04}, "new scene in the game tick: all commands");
    s.list.push_back({2, 0x28});
    f.sync(s, false, send);
    check(sent.size() == 3 && sent.back() == 0x28, "after that only the new ones");
    s.list = {{1, 0x30}, {1, 0x04}, {2, 0x28}, {3, 0x1A}};  // loaded state at the same address
    f.sync(s, true, send);
    check(sent.size() == 3, "after loading or replaying the existing ones count as sent");
    s.list.push_back({4, 0x1C});
    f.sync(s, false, send);
    check(sent.size() == 4 && sent.back() == 0x1C, "and then it goes on with the new ones");
}

EVERMORE_TEST(game_logic_steps) {
    check(logic_steps(false, false, false, 1, 1) == 1, "running: as many frames as due");
    check(logic_steps(false, false, false, 1, 0) == 0, "running, nothing due: no frame");
    check(logic_steps(true, false, false, 1, 3) == 0, "pause: no frame");
    check(logic_steps(true, true, false, 1, 0) == 1, "pause with period: exactly one frame, even without a due tick");
    check(logic_steps(false, false, true, 1, 2) == 2 * kFastForward, "Tab: kFastForward times");
    check(logic_steps(true, false, true, 1, 2) == 0, "pause beats fast forward");
    // speed steps (+ and -): speed times; Tab at least kFastForward, faster stays faster.
    for (const int speed : debug::kSpeeds)
        check(logic_steps(false, false, false, speed, 3) == 3 * speed, "step " + std::to_string(speed) + "x");
    check(logic_steps(false, false, true, 2, 1) == kFastForward, "step 2x with Tab: kFastForward");
    check(logic_steps(false, false, true, 16, 1) == 16, "step 16x with Tab: 16");
    check(logic_steps(true, false, false, 16, 3) == 0 && logic_steps(true, true, false, 16, 0) == 1,
          "pause and single frame work with step 16x too");
    check(debug::faster(1) == 2 && debug::faster(8) == 16 && debug::faster(16) == 16, "+ goes 1, 2, ... 16 and stays");
    check(debug::slower(16) == 8 && debug::slower(2) == 1 && debug::slower(1) == 1, "- goes back to 1 and stays");
}

EVERMORE_TEST(game_frame_clock) {
    // Real clock, but only limits that hold on a loaded machine: after 300 ms of waiting at 60 Hz at least 4 ticks
    // are due, at most kMaxCatchUp are handed out; the backlog is dropped afterwards.
    FrameClock clock(kDefaultLogicHz);
    check(clock.due() == 0, "right after creating: nothing due");
    check(clock.ms_to_next() <= 1000.0 / kDefaultLogicHz + 1, "next tick at most one tick away");
    Sleep(300);
    check(clock.due() == kMaxCatchUp, "after 300 ms: exactly kMaxCatchUp ticks (catch-up limit)");
    check(clock.due() == 0, "backlog dropped: nothing due afterwards");
    FrameClock pal(kPalLogicHz);
    Sleep(70);
    const int n = pal.due();
    check(n >= 3 && n <= kMaxCatchUp, "50 Hz: 3 or more ticks after 70 ms, is " + std::to_string(n));
}

EVERMORE_TEST(game_key_map) {
    check(key_code("Up") == VK_UP && key_code("enter") == VK_RETURN && key_code("k") == 'K' && key_code("F3") == VK_F3,
          "key names: Up, enter, k, F3");
    check(key_code("Hyper") < 0 && key_code("F25") < 0, "unknown names: -1");
    check(pad_from_name("Start") == Pad::Start && !pad_from_name("turbo"), "pad names of the ini");
    KeyMap m = KeyMap::defaults();
    FakeKeys k;
    k.down[VK_RETURN] = k.down[VK_UP] = k.down['S'] = k.down['W'] = true;
    check(m.buttons(k.query()) == (Pad::Start | Pad::Up | Pad::B | Pad::X),
          "default: Enter START, up arrow, S = B, W = X");
    std::string err;
    check(m.bind(Pad::B, "Space, X", err) && m.keys(Pad::B) == std::vector<int>{VK_SPACE, 'X'}, "change binding");
    check(!m.bind(Pad::A, "Nope", err) && !err.empty() && m.keys(Pad::A) == std::vector<int>{'D'},
          "unknown name: error, binding stays");
    for (const int vk : {static_cast<int>('P'), VK_TAB, VK_OEM_PERIOD, VK_F1, VK_F5, VK_F9, VK_F10, VK_ESCAPE,
                         VK_DELETE, VK_OEM_PLUS, VK_OEM_MINUS, VK_ADD, VK_SUBTRACT, static_cast<int>('1')}) {
        FakeKeys only;
        only.down[static_cast<std::size_t>(vk)] = true;
        check(KeyMap::defaults().buttons(only.query()) == 0, "developer key " + std::to_string(vk) + " without pad");
    }
}

EVERMORE_TEST(game_key_script_through_window) {
    // Test channel -keys: messages to the hidden window, read through Window::key_down like real keys.
    std::string err;
    auto script = KeyScript::parse("5:Enter:2,6:Right", err);
    check(script.has_value() && err.empty(), "-keys \"5:Enter:2,6:Right\" read");
    check(!KeyScript::parse("5:Turbo", err) && !err.empty(), "an unknown key is an error");
    check(!KeyScript::parse("x:Enter", err), "the frame number must be a number");
    if (!script) return;
    Window w = hidden_window();
    const KeyMap m = KeyMap::defaults();
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    std::vector<std::uint16_t> seen;
    for (int frame = 4; frame <= 8; ++frame) {
        script->send(evermore::test::post_to(w), frame);
        seen.push_back(m.buttons(keys));
    }
    check(seen == std::vector<std::uint16_t>{0, bits(Pad::Start), Pad::Start | Pad::Right, 0, 0},
          "Enter in frames 5 and 6, Right in frame 6, released after that");
    check(script->done() && !IsWindowVisible(w.hwnd()), "all sent, window invisible");
    // The keyboard sends F10 as a system key (WM_SYSKEYDOWN); the test channel does the same, the window sets the key
    // and does not pass it to DefWindowProc (there F10 would open the menu bar and stop the loop).
    auto f10 = KeyScript::parse("10:F10:2", err);
    if (!f10) return check(false, "-keys 10:F10:2 read: " + err);
    f10->send(evermore::test::post_to(w), 10);
    const bool down = w.key_down(VK_F10);
    f10->send(evermore::test::post_to(w), 12);
    check(down && !w.key_down(VK_F10), "F10 over the test channel: down in frame 10, up again from frame 12");
    check(key_code("plus") == VK_OEM_PLUS && key_code("minus") == VK_OEM_MINUS && key_code("F10") == VK_F10,
          "key names plus, minus and F10");
}

EVERMORE_TEST(game_debug_keys) {
    debug::DebugInput in;
    debug::DebugState st;
    FakeKeys k;
    auto press = [&](int vk) {
        k.down[static_cast<std::size_t>(vk)] = true;
        return in.update(k.query(), st);
    };
    press(VK_F1);
    check(st.overlay, "F1 turns the overlay on");
    in.update(k.query(), st);
    check(st.overlay, "held it does not turn it off again");
    k.down[VK_F1] = false;
    in.update(k.query(), st);
    press('P');
    check(st.paused, "P: pause");
    press(VK_F2);
    press(VK_F6);
    check(st.hidden_layers == (debug::kLayerBg1 | debug::kLayerObj), "F2 hides BG1, F6 the figures");
    press('7');
    check(st.slot == 7, "7 selects slot 7");
    const auto a = press(VK_OEM_PERIOD);
    check(a.step && !a.save, "period: one frame further");
    check(press(VK_TAB).fast, "Tab held: fast forward");
    check(!press(VK_MENU).fast, "Tab with Alt (Alt+Tab): no fast forward");
}

EVERMORE_TEST(game_overlay_draws_into_picture) {
    check(debug::glyph_bits('A') != debug::glyph_bits('B') && debug::glyph_bits('a') == debug::glyph_bits('A'),
          "font: characters differ, small as capital");
    debug::OverlayInfo info;
    info.frame = 2173;
    info.scene = "NAME ENTRY";
    info.map = 49;
    info.has_camera = true;
    info.camera_x = 120;
    info.camera_y = 8;
    info.logic_hz = 60;
    const auto lines = debug::overlay_lines(info);
    check(lines.size() >= 5 && lines[0].find("2173") != std::string::npos && lines[1] == "SCENE NAME ENTRY" &&
              lines[3] == "CAM 120,8",
          "lines: frame, scene, camera");
    Image img(256, 224, 0xFF808080u);
    debug::draw_overlay(img, info);
    int white = 0;
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 60; ++x) white += img.at(x, y) == 0xFFFFFFFFu;
    check(white > 50 && img.at(255, 223) == 0xFF808080u, "text top left, the rest of the picture unchanged");
}

EVERMORE_TEST(game_devstate_file_roundtrip) {
    const std::filesystem::path dir = std::filesystem::path(evermore::test::exe_dir()) / "test-devstates";
    const std::vector<std::uint16_t> inputs = {0, 0, 0, bits(Pad::Start), bits(Pad::Start), 0, Pad::Up | Pad::B, 0};
    const auto file = devstate_file(dir, 3);
    DevState saved;
    saved.start = "checkpoint 23-x";
    saved.rom = "0123456789abcdef0123456789abcdef01234567";
    saved.meta = {"NAME ENTRY", 49, 2287, 50, "2026-12-06 14:03:12"};
    saved.inputs = inputs;
    check(save_devstate(file, saved), "slot written as a file");
    DevState back;
    check(load_devstate(file, back) && back.version == 3 && back.start == "checkpoint 23-x" && back.inputs == inputs &&
              back.ticks == inputs.size() && back.rom == saved.rom,
          "read back: version 3, start, ROM and inputs equal");
    DevState big = saved;
    big.inputs.assign(kMaxDevStateInputs + 1, 0);
    check(!save_devstate(file, big) && load_devstate(file, back) && back.ticks == inputs.size(),
          "above the limit: not written, the old file stays");
    check(back.meta.scene == "NAME ENTRY" && back.meta.map == 49 && back.meta.frame == 2287 &&
              back.meta.logic_hz == 50 && back.meta.saved == "2026-12-06 14:03:12",
          "metadata: scene with spaces, map, frame, tick, time");
    DevState head;
    check(load_devstate_header(file, head) && head.inputs.empty() && head.ticks == inputs.size() &&
              head.meta.scene == "NAME ENTRY",
          "header only: metadata and number of inputs, without the inputs");
    check(!load_devstate(devstate_file(dir, 9), back), "missing file: false");
    check(remove_devstate(dir, 3) && !std::filesystem::exists(file), "slot deleted");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_devstate_versions_and_broken) {
    const std::filesystem::path dir = std::filesystem::path(evermore::test::exe_dir()) / "test-devstates-broken";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto file = devstate_file(dir, 3);
    // Version 1 (before the metadata) stays readable, fields unknown.
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "re-evermore devstate 1\nstart boot\ninputs 4\n3 0\n1 1000\n";
    }
    DevState v1;
    check(load_devstate(file, v1) && v1.version == 1 && v1.start == "boot" &&
              v1.inputs == std::vector<std::uint16_t>{0, 0, 0, 0x1000} && v1.meta.scene.empty() &&
              v1.meta.logic_hz == 0 && v1.rom == kEuropeRomSha1,
          "version 1 read: start and inputs, metadata empty, ROM the Europe edition");
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "re-evermore devstate 2\nstart boot\nscene FIELD\ninputs 1\n1 0\n";
    }
    DevState v2;
    check(load_devstate(file, v2) && v2.version == 2 && v2.meta.scene == "FIELD" && v2.rom == kEuropeRomSha1,
          "version 2 without rom: Europe edition (until then the only one the engine took)");
    // Broken slots: wrong tag, runs too long (also ones that overflowed size_t), garbage, bits above 16.
    const std::string broken[] = {
        "kein devstate\nstart boot\ninputs 1\n1 0\n",
        "re-evermore devstate 1\nstart boot\ninputs 3\n2 0\n2 0\n",
        "re-evermore devstate 1\nstart boot\ninputs 3\n18446744073709551615 0\n",
        "re-evermore devstate 1\nstart boot\ninputs 2\n1 0\nxyz\n",
        "re-evermore devstate 1\nstart boot\ninputs 1\n1 1ffff\n",
        "re-evermore devstate 1\nstart boot\ninputs 99999999\n",
        "re-evermore devstate 1\nstart boot\nscene FIELD\ninputs 1\n1 0\n",  // metadata only from version 2 on
        "re-evermore devstate 2\nstart boot\nmap neun\ninputs 1\n1 0\n",
        "re-evermore devstate 2\nstart boot\nfarbe blau\ninputs 1\n1 0\n",
        "re-evermore devstate 2\nscene FIELD\ninputs 1\n1 0\n",          // without start
        "re-evermore devstate 4\nstart boot\ninputs 1\n1 0\n",           // unknown version
        "re-evermore devstate 2\nstart boot\nrom abc\ninputs 1\n1 0\n",  // rom only from version 3 on
        "re-evermore devstate 1\nstart boot\ninputs 2\n0 0\n2 0\n",      // run of length 0
        "re-evermore devstate 3\nstart boot\ninputs 1\n1 0\n1 0\n",      // more lines than inputs
        "re-evermore devstate 3\nstart boot\nscene " + std::string(600, 'x') + "\ninputs 1\n1 0\n",  // line too long
    };
    for (std::size_t k = 0; k < std::size(broken); ++k) {
        {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << broken[k];
        }
        DevState back;
        back.start = "unverändert";
        back.inputs = {1};
        check(!load_devstate(file, back) && back.start == "unverändert" && back.inputs == std::vector<std::uint16_t>{1},
              "broken slot " + std::to_string(k + 1) + " rejected, output unchanged");
    }
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_devstate_limit_and_load_time) {
    const std::filesystem::path dir = std::filesystem::path(evermore::test::exe_dir()) / "test-devstates-limit";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto file = devstate_file(dir, 1);
    // The limit when reading is that of replaying: a slot with exactly that many inputs is valid.
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "re-evermore devstate 2\nstart boot\ninputs " << kMaxDevStateInputs << "\n"
            << kMaxDevStateInputs << " 0\n";
    }
    DevState limit;
    check(load_devstate(file, limit) && limit.ticks == kMaxDevStateInputs, "slot at the limit readable");
    // Worst case for reading: every input its own run (2 million lines). Loading reads the file at once in the game
    // tick; the duration is in the log (basis: below 50 ms reading stays in one piece).
    DevState worst;
    worst.start = "boot";
    worst.inputs.resize(kMaxDevStateInputs);
    for (std::size_t i = 0; i < worst.inputs.size(); ++i)
        worst.inputs[i] = static_cast<std::uint16_t>(i & 1 ? 0x10 : 0);
    check(save_devstate(file, worst), "2 million runs written");
    DevState back;
    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = load_devstate(file, back);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("     Lesen: 2 Mio Läufe (%llu Byte) in %.0f ms\n", re::file_size(file.u8string()), ms);
    check(ok && back.inputs == worst.inputs, "2 million runs read and equal");
    // In the game tick in portions (game/game.h): here 100000 lines each, the same result.
    DevStateReader reader;
    int portions = 0;
    auto status = reader.open(file) ? DevStateReader::Status::Reading : DevStateReader::Status::Broken;
    bool rising = true;
    for (int last = -1; portions < 100 && status == DevStateReader::Status::Reading; ++portions) {
        int n = 0;
        status = reader.advance([&n] { return ++n >= 100000; });
        rising = rising && reader.percent() > last;
        last = reader.percent();
    }
    check(status == DevStateReader::Status::Done && portions == 20 && rising && reader.take().inputs == worst.inputs,
          "read in 20 portions, same as in one piece (" + std::to_string(portions) + ")");
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST(game_options_switches) {
    check(!parse_options({}).room && parse_options({}).logic_hz == 60, "defaults: power-on without -room, 60 Hz");
    const Options o = parse_options({L"-rom", L"x.sfc", L"-hz", L"50", L"-start", L"name-junge", L"-sram", L"a.srm",
                                     L"-keys", L"2153:Enter", L"-room", L"49"});
    check(o.error.empty() && o.logic_hz == 50 && o.start == "name-junge" && o.sram == L"a.srm" &&
              o.keys == "2153:Enter" && o.room == 49,
          "-hz 50 -start -sram -keys -room read");
    check(!parse_options({L"-rom", L"x.sfc", L"-hz", L"55"}).error.empty(), "-hz only 50 or 60");
    check(!parse_options({L"-start", L"x"}).error.empty(), "-start without -rom is an error");
    check(!parse_options({L"-keys", L"1:Enter"}).error.empty() && !parse_options({L"-sram", L"a.srm"}).error.empty(),
          "-keys and -sram without -rom are errors");
    check(!parse_options({L"-quit", L"nan"}).error.empty() && !parse_options({L"-quit", L"-1"}).error.empty(),
          "-quit nan and -quit -1 rejected");
}

namespace {

// Commands of the title scene to the sound against the port recording of the same run (START in step
// kSliceStartStep), in the timing of the original: the flow does not rebuild lag (docs/plan.md), a command of a
// tick therefore comes exactly as many frames earlier as the original had lost up to this tick. Those are counted
// up to START by nmi.txt of the title oracle (frame F, tick t: F - t grows with every lost tick; commands of a tick
// carry the frame before the one that shows it); after that the button press counts with kSliceStartSoundLag.
void check_title_sounds(const std::string& rom_dir, const std::vector<SoundCommand>& title_sounds) {
    const auto ports = evermore::test::load_port_commands(rom_dir + "/../apu/slice/ports.txt", 380, 2173);
    if (ports.empty()) return skip("kein Port-Mitschnitt unter " + rom_dir + "/../apu/slice");
    const auto clock =
        evermore::test::PassClock::from_nmi(evermore::test::load_nmi(rom_dir + "/../title/oracle/nmi.txt"));
    if (clock.empty()) return skip("kein nmi.txt unter " + rom_dir + "/../title/oracle");
    const auto lost_before = [&](int frame) {  // frames lost up to the tick whose commands frame `frame` carries
        if (frame > evermore::test::kSliceStartStep) return kSliceStartSoundLag;  // START and fade-out: by button
        return clock.lost(frame + 1);
    };
    bool same = title_sounds.size() == ports.size();
    std::string text;
    for (std::size_t i = 0; i < title_sounds.size(); ++i) {
        const SoundCommand& c = title_sounds[i];
        text += evermore::format(" {}:{:02X}", c.frame, c.cmd);
        if (i >= ports.size()) continue;
        const SoundCommand& p = ports[i];
        same = same && c.cmd == p.cmd && c.p0 == p.p0 && c.p1 == p.p1 && c.frame == p.frame - lost_before(p.frame);
    }
    check(same, std::to_string(title_sounds.size()) + " sound commands of the title scene as in the recording (" +
                    std::to_string(ports.size()) + "), frames earlier by the lost ticks, fade-out $28 F0..10 " +
                    "in the recording in frames 2155-2169:" + text);
}

}  // namespace

EVERMORE_TEST_DATA(game_skip_intro) {
    // Setting "skip intro": logo and title build-up run without picture up to "Press START", the intro up to map
    // 70. The state is exactly the one the flow reaches without skipping with empty buttons (same logic frames).
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    GameSetup setup;
    setup.skip_intro = true;
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    const Scene& title = game.flow().scene();
    check(title.kind() == SceneKind::Boot && title.frame() == kTitlePressStartFrame,
          "power-on: at the title with Press START at once, is frame " + std::to_string(title.frame()));
    Flow plain(*data, std::make_unique<BootStage>(*data));
    while (plain.scene().frame() < kTitlePressStartFrame) plain.step(0);
    check(same_ppu(title.ppu(), plain.scene().ppu()), "title picture equal to the one without skipping");
    check(game.flow().ticks() == plain.ticks(), "the same logic frames played, only without real time");

    // Intro: START in the title, name, START. The intro is skipped on entry and ends on map 70.
    Window w = hidden_window();
    std::string err;
    auto script = KeyScript::parse(start_keys(evermore::test::kSliceStartStep) + ",2300:Up,2310:S,2320:Enter", err);
    if (!script) return check(false, "-keys read: " + err);
    game.set_before_step([&](int frame) { script->send(evermore::test::post_to(w), frame); });
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    for (int i = 0; i < 4000 && game.flow().scene().kind() != SceneKind::Field; ++i) game.update(keys, 1);
    const Scene& field = game.flow().scene();
    check(field.kind() == SceneKind::Field && field.info().map == kIntroEndMap,
          "on map 70 right after the name entry (intro skipped)");
    check(field.frame() < 20000 && field.frame() > 18000, "frame of the map as after the whole intro (about 18460)");
}

EVERMORE_TEST_DATA(game_esc_skips_film) {
    // Esc skips a running movie also with the setting off and does not open the menu there; in the title after it
    // (Press START) Esc opens the menu again.
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    GameSetup setup;  // skip_intro off
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    FakeKeys keys;
    const debug::KeyDown q = keys.query();
    for (int i = 0; i < 100; ++i) game.update(q, 1);
    check(game.flow().scene().frame() < 200, "without the setting: logo runs in real time");
    evermore::test::tap(game, keys, VK_ESCAPE);
    check(game.flow().scene().frame() == kTitlePressStartFrame, "Esc in the logo: movie skipped");
    check(!game.debug_state().menu, "Esc did not open the menu");
    evermore::test::tap(game, keys, VK_ESCAPE);
    check(game.debug_state().menu, "Esc at the title (no movie any more): menu of the slots");
}

EVERMORE_TEST_DATA(game_flow_logo_to_intro) {
    // Whole flow invisible: START over the test channel to the hidden window, then in the name entry one character
    // (up, B) and START, on into the intro (map 49, scene/intro.h).
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    Window w = hidden_window();
    std::vector<std::pair<int, int>> songs;  // frame, song
    evermore::test::SoundLog sound;
    GameSetup setup;
    Game* game_ptr = nullptr;
    sound.on_song = [&](int song) { songs.emplace_back(game_ptr ? game_ptr->flow().scene().frame() : 1, song); };
    setup.sound = &sound;
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    game_ptr = &game;
    std::string err;
    // START as in the slice oracle (port recording apu/slice and trace.csv are this run).
    auto script = KeyScript::parse(start_keys(evermore::test::kSliceStartStep) + ",2300:Up,2310:S,2320:Enter", err);
    if (!script) return check(false, "-keys read: " + err);
    game.set_before_step([&](int frame) { script->send(evermore::test::post_to(w), frame); });
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    int name_first = 0;
    for (int i = 0; i < 4000 && game.flow().scene().kind() != SceneKind::Intro; ++i) {
        game.update(keys, 1);
        if (!name_first && game.flow().scene().kind() == SceneKind::NameEntry) name_first = game.flow().scene().frame();
    }
    check(name_first == 2173 - kSliceNameEntryLag,
          "name entry in the oracle's timing (there from frame 2173), is " + std::to_string(name_first));
    const Scene& intro = game.flow().scene();
    const int intro_first = intro.frame();
    check(intro.kind() == SceneKind::Intro && intro.info().map == kPrologueMap,
          "then the intro on map 49, from frame " + std::to_string(intro_first));
    // Loader 28 frames (as in the oracle 2619 to 2646), loading the song 86 frames, then SET_BRIGHTNESS sets the
    // camera.
    run_until(game, keys, intro_first + 200);
    check(game.flow().scene().info().camera_x == kPrologueCameraX &&
              game.flow().scene().info().camera_y == kPrologueCameraY,
          "camera from the script at (120, 8)");
    // The intro ends regularly (IntroScene::done): map 70 gets its handover (FieldStage::after_script), not the
    // fallback of the flow, and the player controls the boy.
    for (int i = 0; i < 20000 && game.flow().scene().kind() == SceneKind::Intro; ++i) game.update(keys, 1);
    const auto* field = dynamic_cast<const FieldStage*>(&game.flow().scene());
    check(field && field->info().map == kIntroEndMap && field->handed_over() && field->actors(),
          "after the intro map 70 with its handover and player figure, from frame " +
              std::to_string(game.flow().scene().frame()));
    // Fading out the title turns the music off (in the port recording $1A in frame 2169, song off from 2171), the
    // name entry starts its song itself (trace.csv: song 22 from 2187); both in the oracle's timing.
    const std::vector<std::pair<int, int>> want = {
        {1, 0}, {422, 1}, {2171 - kSliceStartSoundLag, 0}, {2187 - kSliceNameEntryLag, 22}};
    check(
        songs.size() >= 5 && std::vector(songs.begin(), songs.begin() + 4) == want && songs[4].second == 29,
        "songs: silent, title from 422, off after the fade-out, name entry, then song 29 in the intro:" + [&] {
            std::string t;
            for (const auto& [f, song] : songs) t += " " + std::to_string(song) + "@" + std::to_string(f);
            return t;
        }());
    check(!IsWindowVisible(w.hwnd()), "the window stayed invisible");
    while (!sound.commands.empty() && sound.commands.back().frame >= 2173) sound.commands.pop_back();  // up to the name
    check_title_sounds(rom_dir, sound.commands);
}

EVERMORE_TEST_DATA(game_flow_load_menu_new_game) {
    // With a valid save START leads into the load menu; three times up to "New Game", B: name entry.
    Sram sram;
    try {
        sram = load_sram(evermore::test::rom_file(rom_dir, "../save/menu_a.srm"));
    } catch (const std::runtime_error&) {
        return skip(rom_dir + "/../save/menu_a.srm fehlt");
    }
    const auto data = game_data(rom_dir, sram);
    if (!data) return check(false, "Europe ROM loaded");
    check(data->any_save(), "menu_a.srm has valid slots");
    Flow flow(*data, std::make_unique<BootStage>(*data));
    std::vector<SceneKind> kinds = {flow.scene().kind()};
    for (int i = 0; i < 3000 && flow.scene().frame() < 2400; ++i) {
        const int f = flow.scene().frame();
        std::uint16_t b = 0;
        if (f >= evermore::test::kSceneRunStartStep &&
            f < evermore::test::kSceneRunStartStep + evermore::test::kStartHeldSteps)
            b = static_cast<std::uint16_t>(Pad::Start);
        if (f == 2300 || f == 2310 || f == 2320) b = static_cast<std::uint16_t>(Pad::Up);
        if (f == 2330) b = static_cast<std::uint16_t>(Pad::B);
        flow.step(b);
        if (flow.scene().kind() != kinds.back()) kinds.push_back(flow.scene().kind());
    }
    check(kinds == std::vector<SceneKind>{SceneKind::Boot, SceneKind::LoadSelect, SceneKind::NameEntry},
          "title, load menu, name entry");
}

EVERMORE_TEST_DATA(game_pause_step_and_snapshot) {
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    Game game(*data, std::make_unique<BootStage>(*data), GameSetup{});
    FakeKeys k;
    run_until(game, k.query(), 600);
    const int at = game.flow().scene().frame();
    tap(game, k, 'P');
    for (int i = 0; i < 5; ++i) game.update(k.query(), 1);
    check(game.flow().scene().frame() == at && game.debug_state().paused, "pause: frame number stands still");
    tap(game, k, VK_OEM_PERIOD);
    check(game.flow().scene().frame() == at + 1, "period: exactly one frame further");
    tap(game, k, 'P');
    game.update(k.query(), 1);
    check(game.flow().scene().frame() == at + 2, "on after the pause");

    // Snapshot into slot 3 (title with camera move: every frame changes registers and tilemaps).
    tap(game, k, '3');
    tap(game, k, VK_F5);
    const PpuState saved = game.flow().scene().ppu();
    const int saved_frame = game.flow().scene().frame();
    run_until(game, k.query(), saved_frame + 50);
    check(!same_ppu(game.flow().scene().ppu(), saved), "50 frames later the PpuState is another one");
    tap(game, k, VK_F9);
    check(game.flow().scene().frame() == saved_frame && same_ppu(game.flow().scene().ppu(), saved),
          "F9: PpuState byte-equal to the moment of saving (frame " + std::to_string(saved_frame) + ")");
    check(game.message() == "LOADED SLOT 3", "message: " + game.message());
    tap(game, k, '4');
    tap(game, k, VK_F9);
    check(game.message() == "SLOT 4 EMPTY" && game.flow().scene().frame() == saved_frame,
          "an empty slot loads nothing");
    tap(game, k, VK_F8);
    check(game.flow().scene().frame() == 1 && game.flow().ticks() == 0, "F8: scene from the start (logo from frame 1)");

    // Hiding layers only works in the picture, not in the PpuState.
    run_until(game, k.query(), 1300);
    const PpuState before = game.flow().scene().ppu();
    const Image all = game.picture();
    tap(game, k, VK_F2);
    tap(game, k, VK_F3);
    const Image hidden = game.picture();
    check(same_ppu(before, game.flow().scene().ppu()) && hidden.pixels != all.pixels,
          "F2/F3: picture without BG1/BG2, PpuState unchanged");
}

EVERMORE_TEST_DATA(game_field_snapshot_replay) {
    // Map scene directly (like -room): scroll, save, scroll on, load; plus replaying from the inputs (way of the slot
    // files) to the same state.
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    const Room& room = *data->room(kPrologueMap);
    Game game(*data, std::make_unique<FieldStage>(room, FieldStage::Start{}), GameSetup{});
    FakeKeys k;
    k.down[VK_RIGHT] = k.down[VK_DOWN] = true;
    for (int i = 0; i < 30; ++i) game.update(k.query(), 1);
    k.down[VK_RIGHT] = k.down[VK_DOWN] = false;
    tap(game, k, VK_F5);
    const PpuState saved = game.flow().scene().ppu();
    const auto inputs = game.flow().inputs();
    const int max_y = std::max(0, room.height * 16 - kSnesHeight);
    check(game.flow().scene().info().camera_x == 60 && game.flow().scene().info().camera_y == std::min(60, max_y),
          "30 frames right and down: camera (60, 60), clamped to the map at the bottom");
    k.down['S'] = k.down[VK_RIGHT] = true;  // faster with B
    for (int i = 0; i < 20; ++i) game.update(k.query(), 1);
    k.down['S'] = k.down[VK_RIGHT] = false;
    check(!same_ppu(game.flow().scene().ppu(), saved), "scrolled further: another PpuState");
    tap(game, k, VK_F9);
    check(same_ppu(game.flow().scene().ppu(), saved), "loaded: PpuState byte-equal");
    Flow replayed(*data, std::make_unique<FieldStage>(room, FieldStage::Start{}));
    replayed.replay(inputs);
    check(same_ppu(replayed.scene().ppu(), saved), "replayed from the inputs: the same PpuState");
    // Spread over several passes (loading from files, game/replay.h): portions of three frames, same target.
    Flow chunked(*data, replayed.origin().clone());
    Replay r(inputs);
    int portions = 0;
    for (int guard = 0; guard < 1000 && !r.done(); ++guard, ++portions) {
        int n = 0;
        r.advance([&chunked](std::uint16_t b) { chunked.step(b); }, [&n] { return ++n >= 3; });
    }
    check(portions == static_cast<int>((inputs.size() + 2) / 3) && same_ppu(chunked.scene().ppu(), saved) &&
              chunked.ticks() == inputs.size(),
          "replayed in portions of three frames: same PpuState after " + std::to_string(portions) + " portions");
    // Time needed to replay (basis of the time budget when loading from files, GameSetup::replay_budget_ms).
    const auto t0 = std::chrono::steady_clock::now();
    replayed.replay(std::vector<std::uint16_t>(3000, 0));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("     Nachspielen: 3000 Kartenbilder in %.0f ms\n", ms);
}

EVERMORE_TEST_DATA(game_start_from_checkpoint) {
    const auto root = oracle_root(evermore::test::rom_file(rom_dir));
    const auto field_dir = find_checkpoint(root, "vorspann-podunk-einblenden");
    const auto title_dir = find_checkpoint(root, "titel-schwenk-mitte");
    const auto name_dir = find_checkpoint(root, "name-junge");
    if (field_dir.empty() || title_dir.empty() || name_dir.empty())
        return skip("Prüfpunkte 09, 19 und 23 des Orakels fehlen unter " + root.string());
    auto data = game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    std::string err;
    auto field = scene_from_checkpoint(*data, field_dir, err);
    if (!field) return check(false, "map scene from the checkpoint: " + err);
    check(field->kind() == SceneKind::Field && field->frame() == 3407 && field->info().map == kPrologueMap,
          "23-vorspann-podunk-einblenden: map scene, map 49, frame 3407");
    check(field->info().camera_x == 120 && field->info().camera_y == 8 && field->song() == 29,
          "camera (120, 8) and song 29 from WRAM");
    PpuState want;
    bool static_frame = false;
    if (!load_oracle_checkpoint(field_dir.wstring(), want, static_frame, err))
        return check(false, "dump 23 loaded: " + err);
    const PpuState& got = field->ppu();
    bool cg = true;
    for (std::size_t i = 16; i < 128; ++i) cg = cg && got.cgram[i] == want.cgram[i];
    check(cg && got.regs.bgmode == want.regs.bgmode && got.regs.inidisp == want.regs.inidisp &&
              std::equal(got.vram.begin() + 0x4000, got.vram.begin() + 0xC000, want.vram.begin() + 0x4000),
          "first frame: characters, CGRAM 16-127 and registers as in the dump");
    auto title = scene_from_checkpoint(*data, title_dir, err);
    if (!title) return check(false, "title from the checkpoint: " + err);
    check(title->kind() == SceneKind::Boot && title->frame() == 1281, "09-titel-schwenk-mitte: title in frame 1281");
    PpuState want_title;
    if (!load_oracle_checkpoint(title_dir.wstring(), want_title, static_frame, err))
        return check(false, "dump 09 loaded: " + err);
    check(title->ppu().cgram == want_title.cgram && title->ppu().vram == want_title.vram,
          "title: VRAM and CGRAM equal to the dump");
    auto name = scene_from_checkpoint(*data, name_dir, err);
    check(name && name->kind() == SceneKind::NameEntry && name->frame() == 2287,
          "19-name-junge: name entry in frame 2287 (flow replayed with the oracle's START)");
    check(find_checkpoint(root, "gibt-es-nicht").empty(), "unknown checkpoint: not found");
}

EVERMORE_TEST_DATA(game_flow_load_confirm) {
    // Load menu with load question over the test channel -keys (S = B, arrows): B on slot 3 ("Engine", map 70), in
    // the load question down to "No" and B: back to the menu; there B again and B on "Yes" in the load question:
    // black, then the map of the save.
    Sram sram;
    try {
        sram = load_sram(evermore::test::rom_file(rom_dir, "../save/menu_a.srm"));
    } catch (const std::runtime_error&) {
        return skip(rom_dir + "/../save/menu_a.srm fehlt");
    }
    const auto data = game_data(rom_dir, sram);
    if (!data) return check(false, "Europe ROM loaded");
    Window w = hidden_window();
    Game game(*data, std::make_unique<BootStage>(*data), GameSetup{});
    std::string err;
    auto script = KeyScript::parse(
        start_keys(evermore::test::kSceneRunStartStep) + ",2300:S,2345:Down,2355:S,2420:S,2470:S", err);
    if (!script) return check(false, "-keys read: " + err);
    game.set_before_step([&](int frame) { script->send(evermore::test::post_to(w), frame); });
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    std::vector<std::string> names;
    std::uint8_t last_before_field = 0;
    for (int i = 0; i < 4000 && game.flow().scene().kind() != SceneKind::Intro; ++i) {
        const std::uint8_t before = game.flow().scene().ppu().regs.inidisp;
        game.update(keys, 1);
        const std::string n = game.flow().scene().name();
        if (names.empty() || names.back() != n) names.push_back(n);
        if (game.flow().scene().kind() == SceneKind::Intro) last_before_field = before;
    }
    const std::vector<std::string> want = {"BOOT", "LOAD MENU", "LOAD CONFIRM", "LOAD MENU", "LOAD CONFIRM", "INTRO"};
    std::string seen;
    for (const auto& n : names) seen += " " + n;
    check(names.size() == want.size() && std::equal(want.begin(), want.end(), names.begin()),
          "title, menu, load question, No: menu, load question, Yes: the loader:" + seen);
    const Scene& loader = game.flow().scene();
    check(loader.kind() == SceneKind::Intro && loader.info().map == 70 && last_before_field == 0x8F,
          "map 70 of the save, the loader begins in the black picture (map " + std::to_string(loader.info().map) + ")");
}

EVERMORE_TEST_DATA(game_flow_name_entry_fades) {
    // Requirement: the transition from the name entry shall fade in and out like the original. Over the test channel
    // -keys with the binding of input.h (Enter = START, S = B): name entry from 2173, one character, Enter.
    // Expected as in the oracle (.local/name/oracle_boy): black up to the fade-in, brightness 1 to 15 frame by frame,
    // after the end 14 to 1 frame by frame, one black frame, only then does the flow change to the intro.
    const auto data = game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    Window w = hidden_window();
    Game game(*data, std::make_unique<BootStage>(*data), GameSetup{});
    std::string err;
    auto script = KeyScript::parse(start_keys(evermore::test::kSceneRunStartStep) + ",2300:Up,2310:S,2320:Enter", err);
    if (!script) return check(false, "-keys read: " + err);
    game.set_before_step([&](int frame) { script->send(evermore::test::post_to(w), frame); });
    const debug::KeyDown keys = [&w](int vk) { return w.key_down(vk); };
    std::vector<std::uint8_t> steps;  // brightness of the name entry, runs of equal values joined
    std::uint8_t last_before_field = 0;
    for (int i = 0; i < 4000 && game.flow().scene().kind() != SceneKind::Intro; ++i) {
        const bool was_name = game.flow().scene().kind() == SceneKind::NameEntry;
        const std::uint8_t before = game.flow().scene().ppu().regs.inidisp;
        game.update(keys, 1);
        const SceneKind now = game.flow().scene().kind();
        const std::uint8_t v = game.flow().scene().ppu().regs.inidisp;
        if (now == SceneKind::NameEntry && (steps.empty() || steps.back() != v)) steps.push_back(v);
        if (was_name && now == SceneKind::Intro) last_before_field = before;
    }
    std::vector<std::uint8_t> want = {0x8F};
    for (int b = 1; b <= 15; ++b) want.push_back(static_cast<std::uint8_t>(b));
    for (int b = 14; b >= 1; --b) want.push_back(static_cast<std::uint8_t>(b));
    want.push_back(0x8F);
    std::string seen;
    for (std::uint8_t v : steps) seen += " " + std::to_string(v);
    check(steps == want, "name entry: black, fade in 1-15, fade out 14-1, black:" + seen);
    check(game.flow().scene().kind() == SceneKind::Intro && last_before_field == 0x8F,
          "change to the intro only in the black picture");
}
