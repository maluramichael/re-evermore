// Flight of the escape pod (scene/flight, scene/flight_snes): way, brightness, sound and build of the picture without
// game data, plus position, map and duration against the WRAM of the oracle checkpoints 102 to 104. The pictures
// themselves are checked by tests/test_e2e.cpp. Flight types not rebuilt: the script runs on.
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "core/bytes.h"
#include "e2e_run.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "gfx/ppu_dump.h"
#include "scene/flight.h"
#include "scene/flight_snes.h"
#include "scene/sound_command.h"
#include "script/memory.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::kE2eFlightFirstPass;
using evermore::test::kE2eFlightNmiCount;
using evermore::test::skip;

namespace {

// Arguments of command $99 in the victory script: from cell (0, 0) to (52, 28), heading $4000.
constexpr FlightPath kPodPath{0x00, 0x00, 0x34, 0x1C, 0x4000};
constexpr int kPasses = 512;  // passes until the end of the way, from frame counter $5B52
// Sound commands of the flight loop in the original (Mesen recording of the ports, frames 24328 to 24845): 1024
// commands, per pass $28 and $2C, FNV-1a over command and both parameter bytes. Recording (log.txt, frames.txt, VRAM
// and WRAM) with scripts in <rom folder>/../field/flight; to record again, in the folder secret-of-evermore-re
// uv run python <rom folder>/../field/flight/run_trace.py flight_trace.lua <target>.
constexpr std::uint32_t kSoundHash = 0x1ED424AD;

void add_command(std::uint32_t& hash, std::uint8_t command, std::uint16_t param) {
    for (const int byte : {static_cast<int>(command), param & 0xFF, param >> 8})
        hash = (hash ^ static_cast<std::uint32_t>(byte)) * 0x01000193u;
}

// One pass with the frame counter of the original (it counts one per frame from the build on).
std::optional<FlightSounds> pass(Flight& f, int n) {
    return f.step(static_cast<std::uint16_t>(kE2eFlightNmiCount + n));
}

}  // namespace

EVERMORE_TEST(flight_path_sound_and_picture_without_data) {
    const std::vector<std::uint8_t> rom(0x300000, 0);
    FlightData data;
    data.divisor.fill(1);
    data.tiles.assign(0x4000, 0x11);
    data.tilemap.assign(0x4000, 0x22);
    data.ground_chars.assign(0x2000, 0x33);
    data.obj_chars_6000.assign(0x200, 0x44);
    data.obj_chars_6800.assign(0x800, 0x55);
    data.obj_chars_6c00.assign(0x800, 0x66);
    Flight f(data, rom, kPodPath);

    SpriteSnes sprites(rom);
    PpuState before;
    before.vram[0xA000] = 0x99;  // what the flight does not load stays
    const FlightSnes out(data, before, sprites, 0x25);

    const std::optional<FlightSounds> first = pass(f, 1);
    check(first && first->volume == 0 && first->tone == 0x96 * 4, "first pass: music muted, height 0");
    check(f.x() == 8 && f.y() == 8 && f.brightness() == 0 && f.heading() == 0x3D00, "start: cell (0, 0), picture dark");
    int passes = 1, loudest = 0, brightest = 0, highest = 0;
    while (const std::optional<FlightSounds> s = pass(f, passes + 1)) {
        ++passes;
        loudest = std::max<int>(loudest, s->volume);
        brightest = std::max<int>(brightest, f.brightness());
        highest = std::max(highest, f.height());
        if (passes > kPasses) break;
    }
    check(passes == kPasses, evermore::format("{} passes: the way stands still every second group of four", passes));
    check(loudest == 0xFF && brightest == 0x0E && highest == 0x7C, "music full, brightness at most 14, height $7C");
    check(f.brightness() == 0 && f.progress() == 256, "end: picture dark");
    check(!pass(f, passes + 1), "no pass after the end");

    out.draw(f, sprites);
    sprites.nmi();
    PpuState picture;
    out.compose(f, f.brightness(), sprites, picture);
    check(picture.regs.bgmode == 7 && picture.regs.tm == 0x11 && picture.regs.cgadsub == 0x10,
          "registers of the flight");
    check(picture.vram[0] == 0x22 && picture.vram[1] == 0x11, "Mode 7: map low, characters high in the word");
    check(picture.vram[0x8000] == 0x33 && picture.vram[0xA000] == 0x99, "fixed graphics, the rest stays");
    check(picture.vram[0xC000] == 0x44 && picture.vram[0xD000] == 0x55 && picture.vram[0xD800] == 0x66,
          "fixed sprite characters");
    check(picture.cgram[0xC1] == (0x1A << 5 | 0x1A) && f.colors()[0xC1] == 0, "radar colour only in the output");
}

EVERMORE_TEST(flight_data_error_names_address) {
    std::vector<std::uint8_t> rom(0x300000, 0);
    rom[0x0637DC] = 3;  // LZSS tag, length 0
    std::string error;
    try {
        read_flight_data(rom);
    } catch (const std::runtime_error& e) {
        error = e.what();
    }
    check(error == "Flug: Zeichen mit falscher Länge bei $C637DC", "error with address: " + error);
}

// The two calls of $99 other than the escape pod, with the scripts of the ROM: map 54 (type 21) changes to map
// 58 afterwards, map 58 (type 22) to map 57. They are started in the jungle (checkpoint 121), the flight needs
// nothing of the map.
EVERMORE_TEST_DATA(flight_kinds_without_rebuild_go_on) {
    struct Call {
        std::uint32_t script;
        int kind, next_map;
    };
    constexpr std::array<Call, 2> kCalls = {{{0x98D20B, 21, 58}, {0x98CB9E, 22, 57}}};
    constexpr int kMaxFrames = 120;
    std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europe ROM loaded");
    const auto dir = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "121-dschungel-kontrolle";
    std::vector<std::uint8_t> wram;
    PpuState base;
    bool static_frame = false;
    std::string error;
    if (!evermore::test::read_file(dir / "wram.bin", wram) ||
        !load_oracle_checkpoint(dir.wstring(), base, static_frame, error))
        return skip("Prüfpunkt 121 fehlt unter " + dir.string());
    const game::GameData data(std::move(rom), Sram{});
    for (const Call& call : kCalls) {
        game::FieldStage stage(data, *data.room(wram[script::kMap]), 1, wram, base);
        bool started = false;
        stage.set_pass_seam([&](script::Vm& vm) {
            if (!started) vm.spawn(((call.script >> 16) - 0x93) << 15 | (call.script & 0x7FFF));
            started = true;
        });
        const ScriptMap& map = *stage.script_map();
        int frames = 0;
        bool lit = false;  // between flight and new map the picture stays dark
        const auto reported = [&stage, &call] {
            const std::vector<std::string> gaps = stage.report().gaps;
            const std::string want = evermore::format("Flug der Art {} ohne Nachbau ($80BC00)", call.kind);
            return std::find(gaps.begin(), gaps.end(), want) != gaps.end();
        };
        for (; frames < kMaxFrames && map.map() != call.next_map && stage.report().halt.empty(); ++frames) {
            const bool dark = reported();
            stage.step(0);
            lit = lit || (dark && !(stage.ppu().regs.inidisp & 0x80));
        }
        check(map.map() == call.next_map && stage.report().halt.empty(),
              evermore::format("type {}: script changes after {} frames to map {} (required {}) {}", call.kind, frames,
                               map.map(), call.next_map, stage.report().halt));
        check(reported() && !map.flying() && !lit, "the flight is reported as a gap, the picture stays dark");
    }
}

EVERMORE_TEST_DATA(flight_state_matches_oracle) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europe ROM loaded");
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    const FlightData data = read_flight_data(rom);
    Flight f(data, rom, kPodPath);
    int done = 0;
    std::uint32_t hash = 0x811C9DC5u;
    const auto advance = [&] {
        const std::optional<FlightSounds> s = pass(f, done + 1);
        if (!s) return false;
        ++done;
        add_command(hash, kSoundVolume, s->volume);
        add_command(hash, kSoundNoop, s->tone);
        return true;
    };
    for (const char* name : {"102-flug-einblenden", "103-flug", "104-flug-mitte"}) {
        std::vector<std::uint8_t> w;
        if (!evermore::test::read_file(oracle / name / "wram.bin", w) || w.size() < 0x20000)
            return skip("WRAM von " + std::string(name) + " fehlt unter " + oracle.string());
        // The WRAM stands at the end of frame F, after this frame's pass.
        const int frame = name[2] == '2' ? 24337 : name[2] == '3' ? 24417 : 24618;
        while (done < frame - kE2eFlightFirstPass + 1 && advance()) {
        }
        const auto word = [&w](std::size_t at) { return static_cast<int>(peek_u16(w, at)); };
        const FlightView& v = f.view();
        check(f.progress() == word(0x0E74) - 0x100 && f.x() == word(0x14AE) && f.y() == word(0x14B0) &&
                  f.heading() == word(0x14B2) && f.height() == word(0x14BC),
              evermore::format("{}: way, position, heading and height as $0E74, $14AE-$14BC", name));
        check(static_cast<std::uint16_t>(v.a) == word(0x149A) && static_cast<std::uint16_t>(v.b) == word(0x149C) &&
                  v.center_x == word(0x14A2) && v.center_y == word(0x14A4) && v.scroll_x == word(0x010E) &&
                  v.scroll_y == word(0x0110) && f.brightness() == w[0x0106],
              evermore::format("{}: matrix, pivot, window and brightness as in WRAM", name));
    }
    while (done <= kPasses && advance()) {
    }
    check(done == kPasses, evermore::format("end after {} passes (original: stop in the 513th in frame 24841)", done));
    check(hash == kSoundHash,
          evermore::format("sound commands $28 and $2C of all passes as in the original ({:08X})", hash));
}
