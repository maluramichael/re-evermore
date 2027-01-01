// Renderer against Mesen2: every PPU dump below <rom folder>/../ppu-dumps/<series>/<picture>/ (or EVERMORE_PPU_DUMPS)
// is drawn with render() and compared pixel by pixel with Mesen's output buffer (screen.bin). On a difference
// render.png and mesen.png are in the dump folder.
//
// Make the dumps again (Mesen runs invisibly through soe.mesen.run, one instance per machine):
//   cd secret-of-evermore-re; MESEN=<re-evermore>/.local/tools/mesen/Mesen.exe
//   uv run python tools/mesen/ppu/renderer_dump_run.py <re-evermore>/.local/ppu-dumps/attract 150,300,...,4500 none
// (fourth parameter: register variants as in ppu-dumps/poke.txt; Lua script renderer_dump.lua beside it)
// Series (as of 2026-12-06, 119 dumps):
// attract  power-on without input, every 150 frames up to 4500 (logos, demo on maps 97, 24, 10, 25, 26 with
//          OBJ, HUD on BG3, sub screen addition at the boss, credits texts, fades, blanking)
// mash     every 100 frames up to 6000, meant with START/A/B, but ran without a controller on port 1 (inputs
//          had no effect):
//          a second sample of the same demo, other moments, plus maps 16 and 84
// poke     frames 3001 to 3029 of the demo with set registers: mosaic, mode 0, 2, 3, 4 (offset per tile,
//          direct colour), windows with all logics, clip/prevent, fixed colour, all OBSEL sizes, tilemap sizes,
//          brightness, mode 7 (rotation, mirroring, edge, EXTBG), overscan, OBJ priority rotation, mode 1 without
//          BG3 priority and with 8x8 tiles. List (frame:register=value in hex, registers from $2100):
//   3001:06=33;3002:06=00,05=00;3003:05=F0;3004:05=02;3005:05=32;3006:05=03;3007:05=03,30=03;3008:30=02,05=04;
//   3009:05=39,23=A3,24=0E,25=B2,26=30,27=C0,28=60,29=A0,2A=E4,2B=09,2E=17,2F=11,30=52,31=43;
//   3010:30=92,31=A3,23=32,26=20,27=10,28=40,29=E0,25=E2,2E=03,2F=03,2A=00,2B=0C;3011:2E=00,2F=00,30=C2,31=82;
//   3012:30=32,31=7F;3013:30=00,31=5F,32=E8,32=2F;3014:30=02,31=02,32=E0,01=23;3015:01=63;3016:01=A3;3017:01=C3;
//   3018:01=E3;3019:01=03,07=03,08=05;3020:07=02,08=06;3021:07=00,08=04,00=05;
//   3022:05=07,1A=00,1B=B5,1B=00,1C=4B,1C=FF,1D=B5,1D=00,1E=B5,1E=00,1F=80,1F=00,20=70,20=00,0D=10,0D=00,0E=20,0E=00;
//   3023:1A=C3,1B=B5,1B=00,1C=4B,1C=FF,1D=B5,1D=00,1E=B5,1E=00,1F=80,1F=00,20=70,20=00,0D=10,0D=00,0E=20,0E=00;
//   3024:1A=80,33=40,1B=00,1B=01,1C=00,1C=00,1D=00,1D=00,1E=00,1E=01,1F=00,1F=00,20=00,20=00,0D=00,0D=00,0E=00,0E=00;
//   3025:05=39,33=04,1A=00;3026:33=00,02=10,03=80;3027:02=00,03=00,05=31;3028:05=09;3029:05=39
// (without line breaks as the fourth parameter to renderer_dump_run.py; the dumps were made before the switch
// ramPowerOnState=AllZeros, a new run can be off by one frame)
// The call sets --snes.disableFrameSkipping=true as a precaution; measured on 21 moving frames (600 to 620)
// screen.bin is, even without the switch, the picture to VRAM and registers of the same end (all pixel-equal).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "check.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "gfx/room_draw.h"
#include "gfx/room_ppu.h"
#include "picture_file.h"
#include "support.h"
#include "world/room.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

std::filesystem::path dumps_root(const std::string& rom_dir) {
    return evermore::test::dump_dir(rom_dir, "EVERMORE_PPU_DUMPS", "ppu-dumps");
}

std::vector<std::filesystem::path> find_dumps(const std::filesystem::path& root) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_regular_file() && it->path().filename() == "regs.txt") out.push_back(it->path().parent_path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

EVERMORE_TEST_DATA(gfx_render_matches_mesen_dumps) {
    const auto root = dumps_root(rom_dir);
    const auto dumps = find_dumps(root);
    if (dumps.empty()) return skip("keine PPU-Abzüge unter " + root.string());
    // Dumps that write registers within the picture cannot be redrawn by render() without per-line registers: they
    // count in the progress as not proven pixel-equal instead of silently dropping out.
    int exact = 0, compared = 0, mid_frame = 0;
    for (const auto& dir : dumps) {
        const std::string name = dir.parent_path().filename().string() + "/" + dir.filename().string();
        PpuState s;
        std::string err;
        if (!load_ppu_dump(dir.wstring(), s, err)) {
            check(false, name + ": " + err);
            continue;
        }
        if (const int line = dump_mid_frame_writes((dir / "writes.txt").wstring())) {
            std::printf("     nicht verglichen: %s schreibt Register in Scanline %d (zeilenweise Änderungen)\n",
                        name.c_str(), line);
            ++mid_frame;
            continue;
        }
        Image want;
        if (!load_mesen_screen((dir / "screen.bin").wstring(), (s.regs.setini & 4) != 0, want, err)) {
            check(false, name + ": " + err);
            continue;
        }
        const Image got = render(s);
        ++compared;
        int bad = 0, first_x = -1, first_y = -1;
        if (got.width != want.width || got.height != want.height) {
            bad = -1;
        } else {
            for (int y = 0; y < got.height; ++y)
                for (int x = 0; x < got.width; ++x)
                    if (got.at(x, y) != want.at(x, y)) {
                        if (!bad++) first_x = x, first_y = y;
                    }
        }
        if (bad == 0) {
            ++exact;
            check(true, name + ": pixel-equal to Mesen");
        } else {
            save_png(got, (dir / "render.png").wstring());
            save_png(want, (dir / "mesen.png").wstring());
            char where[64];
            std::snprintf(where, sizeof(where), " (erstes bei %d,%d)", first_x, first_y);
            check(false, name + ": " + std::to_string(bad) + " pixels differ" + where);
        }
    }
    check(compared > 0, "at least one dump compared (" + std::to_string(compared) + ")");
    evermore::test::progress("ppu_dumps_pixel_exact", exact, compared + mid_frame);
}

// Renderer against the slice oracle (docs/slice.md): every checkpoint below <rom folder>/../oracle/ with registers
// from state.json, compared with screen.png (read via WIC). Checkpoints with per-line changes are named and count
// in the progress as not proven.
EVERMORE_TEST_DATA(gfx_render_matches_oracle) {
    const auto root = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::filesystem::path> dirs;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec))
        if (it->is_directory() && std::filesystem::exists(it->path() / "state.json")) dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    if (dirs.empty()) return skip("keine Orakel-Prüfpunkte unter " + root.string());
    int exact = 0, compared = 0, not_static = 0;
    for (const auto& dir : dirs) {
        const std::string name = dir.filename().string();
        PpuState s;
        bool static_frame = false;
        std::string err;
        if (!load_oracle_checkpoint(dir.wstring(), s, static_frame, err)) {
            check(false, name + ": " + err);
            continue;
        }
        if (!static_frame) {
            std::printf("     nicht verglichen: %s wechselt im Bild (HDMA oder Schreibzugriffe)\n", name.c_str());
            ++not_static;
            continue;
        }
        Image want;
        if (!load_png((dir / "screen.png").wstring(), want, err)) {
            check(false, name + ": screen.png " + err);
            continue;
        }
        const Image got = render(s);
        ++compared;
        int bad = got.width == want.width && got.height == want.height ? 0 : -1;
        for (std::size_t i = 0; bad >= 0 && i < got.pixels.size(); ++i) bad += got.pixels[i] != want.pixels[i] ? 1 : 0;
        if (bad == 0) {
            ++exact;
            check(true, name + ": pixel-equal to the oracle");
        } else {
            save_png(got, (dir / "render.png").wstring());
            check(false, name + ": " + std::to_string(bad) + " pixels differ (render.png in the folder)");
        }
    }
    check(compared > 0, "at least one checkpoint compared (" + std::to_string(compared) + ")");
    evermore::test::progress("oracle_pixel_exact", exact, compared + not_static);
}

// Map state from our own extraction (gfx/room_ppu) against the demo dumps: both drawn with only BG1 and BG2,
// without colour math and at full brightness. Only animated tiles and palettes may differ (the demo runs, the
// extraction shows frame 0 of every animation). The map position is the scroll value plus a multiple of 512 (the
// tilemap wraps); the best position is checked.
EVERMORE_TEST_DATA(gfx_room_state_matches_mesen) {
    const auto root = dumps_root(rom_dir) / "attract";
    if (!evermore::test::require_dump(root, "Demo-Abzüge")) return;
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europe ROM loaded");
    int compared = 0;
    for (const auto& dir : find_dumps(root)) {
        PpuState s;
        std::string err;
        if (!load_ppu_dump(dir.wstring(), s, err) || (s.regs.inidisp & 0x80)) continue;
        if (s.regs.hofs[0] != s.regs.hofs[1] || s.regs.vofs[0] != s.regs.vofs[1]) continue;  // parallax
        std::vector<std::uint8_t> info;
        if (!evermore::test::read_file(dir / "info.txt", info)) continue;
        const std::string text(info.begin(), info.end());
        const std::size_t m = text.substr(0, text.find('\n')).find("map=");
        const int map = m == std::string::npos ? -1 : std::atoi(text.c_str() + m + 4);
        if (map <= 0 || map >= kRoomCount || map == 97) continue;  // 97: intro with its own graphics
        const Room room = read_room(rom, map);
        auto plain = [](PpuState& p) {
            p.regs.tm = 0x03;
            p.regs.ts = 0;
            p.regs.cgadsub = 0;
            p.regs.inidisp = 0x0F;
        };
        plain(s);
        const Image want = render(s);
        // best[0] with the palettes of the extraction, best[1] with those of the dump (without palette animation).
        double best[2] = {0, 0};
        for (int pal = 0; pal < 2; ++pal)
            for (int kx = 0; kx < 4; ++kx)
                for (int ky = 0; ky < 4; ++ky) {
                    PpuState mine =
                        room_view_state(room, s.regs.hofs[0] + 512 * kx, ((s.regs.vofs[0] + 1) & 0x3FF) + 512 * ky);
                    plain(mine);
                    if (pal) std::copy(s.cgram.begin(), s.cgram.begin() + 128, mine.cgram.begin());
                    const Image got = render(mine);
                    int same = 0;
                    for (std::size_t i = 0; i < got.pixels.size(); ++i) same += got.pixels[i] == want.pixels[i] ? 1 : 0;
                    best[pal] = std::max(best[pal], 100.0 * same / static_cast<double>(got.pixels.size()));
                }
        ++compared;
        char msg[200];
        std::snprintf(msg, sizeof(msg), "%s Karte %d: %.2f %% der Pixel gleich, mit den Paletten des Abzugs %.2f %%",
                      dir.filename().string().c_str(), map, best[0], best[1]);
        // Map 24 in the fight: Thraxx itself lies as tiles on BG1/BG2 (f3000, f3150) and does not come from the map
        // data but from the fight; there only the arena around it counts.
        check(best[1] >= (map == 24 ? 90.0 : 99.0), msg);
    }
    if (!compared) return skip("keine passenden Kartenabzüge unter " + root.string());
}

// Whole map through the PPU (draw_room_ppu, basis of -shot) against the old software drawing (draw_room): equal up
// to the pixels where BG2 with tile priority lies in front of BG1 without it (the PPU draws that right, draw_room
// always puts BG1 on top).
EVERMORE_TEST_DATA(gfx_room_ppu_matches_draw_room) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europe ROM loaded");
    for (int map : {16, 24, 1, 60, 56}) {
        const Room room = read_room(rom, map);
        const Image a = draw_room_ppu(room), b = draw_room(room);
        int other = 0;
        for (std::size_t i = 0; i < a.pixels.size(); ++i) other += a.pixels[i] != b.pixels[i] ? 1 : 0;
        check(a.width == b.width && a.height == b.height, "map " + std::to_string(map) + ": same size");
        std::printf("     Karte %d: %d von %zu Pixeln anders\n", map, other, a.pixels.size());
        check(map == 24 ? other > 0 : other == 0, "map " + std::to_string(map) + ": differences only on map 24");
    }
    // Map 24 at (56, 8) is the window of the demo dumps f3300 (there room_view_state is pixel-equal to Mesen):
    // if a difference lies in it, draw_room draws it wrong and the PPU right.
    const Room arena = read_room(rom, 24);
    const Image ppu = render(room_view_state(arena, 56, 8)), old = draw_room_view(arena, 56, 8, 256, 224);
    int inside = 0;
    for (std::size_t i = 0; i < ppu.pixels.size(); ++i) inside += ppu.pixels[i] != old.pixels[i] ? 1 : 0;
    check(inside > 0, "map 24: " + std::to_string(inside) +
                          " pixels in the window confirmed by Mesen are drawn right only by the PPU (BG2 priority)");
}
