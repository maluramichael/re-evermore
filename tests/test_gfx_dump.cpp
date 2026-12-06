// Renderer gegen Mesen2: jeder PPU-Abzug unter <rom-ordner>/../ppu-dumps/<reihe>/<bild>/ (oder EVERMORE_PPU_DUMPS)
// wird mit render() gezeichnet und Pixel für Pixel mit Mesens Ausgabepuffer (screen.bin) verglichen. Bei einer
// Abweichung liegen render.png und mesen.png im Abzugsordner.
//
// Abzüge neu erzeugen (Mesen läuft unsichtbar über soe.mesen.run, eine Instanz je Rechner):
//   cd secret-of-evermore-re; MESEN=<re-evermore>/.local/tools/mesen/Mesen.exe
//   uv run python tools/mesen/ppu/renderer_dump_run.py <re-evermore>/.local/ppu-dumps/attract 150,300,...,4500 none
//   (vierter Parameter: Register-Varianten wie in ppu-dumps/poke.txt; Lua-Skript renderer_dump.lua daneben)
// Reihen (Stand 06.12.2026, 119 Abzüge):
//   attract  Einschalten ohne Eingabe, alle 150 Bilder bis 4500 (Logos, Demo auf den Karten 97, 24, 10, 25, 26 mit
//            OBJ, HUD auf BG3, Nebenbild-Addition beim Boss, Abspann-Texte, Blenden, Austastung)
//   mash     alle 100 Bilder bis 6000, gedacht mit START/A/B, lief aber ohne Controller an Port 1 (Eingaben wirkungslos):
//            eine zweite Stichprobe derselben Demo, andere Momente, dazu die Karten 16 und 84
//   poke     Bild 3001 bis 3029 der Demo mit gesetzten Registern: Mosaik, Mode 0, 2, 3, 4 (Offset pro Kachel,
//            Direktfarbe), Fenster mit allen Logiken, Clip/Verhindern, feste Farbe, alle OBSEL-Größen, Tilemap-Größen,
//            Helligkeit, Mode 7 (Drehung, Spiegeln, Rand, EXTBG), Overscan, OBJ-Prioritätsdrehung, Mode 1 ohne
//            BG3-Priorität und mit 8x8-Kacheln. Liste (Bild:Register=Wert in Hex, Register ab $2100):
//   3001:06=33;3002:06=00,05=00;3003:05=F0;3004:05=02;3005:05=32;3006:05=03;3007:05=03,30=03;3008:30=02,05=04;
//   3009:05=39,23=A3,24=0E,25=B2,26=30,27=C0,28=60,29=A0,2A=E4,2B=09,2E=17,2F=11,30=52,31=43;
//   3010:30=92,31=A3,23=32,26=20,27=10,28=40,29=E0,25=E2,2E=03,2F=03,2A=00,2B=0C;3011:2E=00,2F=00,30=C2,31=82;
//   3012:30=32,31=7F;3013:30=00,31=5F,32=E8,32=2F;3014:30=02,31=02,32=E0,01=23;3015:01=63;3016:01=A3;3017:01=C3;
//   3018:01=E3;3019:01=03,07=03,08=05;3020:07=02,08=06;3021:07=00,08=04,00=05;
//   3022:05=07,1A=00,1B=B5,1B=00,1C=4B,1C=FF,1D=B5,1D=00,1E=B5,1E=00,1F=80,1F=00,20=70,20=00,0D=10,0D=00,0E=20,0E=00;
//   3023:1A=C3,1B=B5,1B=00,1C=4B,1C=FF,1D=B5,1D=00,1E=B5,1E=00,1F=80,1F=00,20=70,20=00,0D=10,0D=00,0E=20,0E=00;
//   3024:1A=80,33=40,1B=00,1B=01,1C=00,1C=00,1D=00,1D=00,1E=00,1E=01,1F=00,1F=00,20=00,20=00,0D=00,0D=00,0E=00,0E=00;
//   3025:05=39,33=04,1A=00;3026:33=00,02=10,03=80;3027:02=00,03=00,05=31;3028:05=09;3029:05=39
//   (ohne Zeilenumbrüche als vierten Parameter an renderer_dump_run.py; die Abzüge entstanden vor dem Schalter
//   ramPowerOnState=AllZeros, ein neuer Lauf kann um ein Bild versetzt liegen)
// Der Aufruf setzt --snes.disableFrameSkipping=true als Vorsicht; gemessen auf 21 bewegten Bildern (600 bis 620)
// ist screen.bin auch ohne den Schalter das Bild zu VRAM und Registern desselben Endes (alle pixelgleich).
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "check.h"
#include "gfx/png.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "gfx/room_draw.h"
#include "gfx/room_ppu.h"
#include "rom/rom_check.h"
#include "world/room.h"

using namespace evermore;
using evermore::test::check;

namespace {

std::filesystem::path dumps_root(const std::string& rom_dir) {
    char buf[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableA("EVERMORE_PPU_DUMPS", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return std::filesystem::path(buf);
    return std::filesystem::path(rom_dir).parent_path() / "ppu-dumps";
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
    if (dumps.empty()) {
        std::printf("     übersprungen: keine PPU-Abzüge unter %s\n", root.string().c_str());
        return;
    }
    int exact = 0, compared = 0;
    for (const auto& dir : dumps) {
        const std::string name = dir.parent_path().filename().string() + "/" + dir.filename().string();
        PpuState s;
        std::string err;
        if (!load_ppu_dump(dir.wstring(), s, err)) {
            check(false, name + ": " + err);
            continue;
        }
        if (const int line = dump_mid_frame_writes((dir / "writes.txt").wstring())) {
            std::printf("     übersprungen: %s schreibt Register in Scanline %d (zeilenweise Änderungen)\n", name.c_str(), line);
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
            check(true, name + ": pixelgleich zu Mesen");
        } else {
            save_png(got, (dir / "render.png").wstring());
            save_png(want, (dir / "mesen.png").wstring());
            char where[64];
            std::snprintf(where, sizeof(where), " (erstes bei %d,%d)", first_x, first_y);
            check(false, name + ": " + std::to_string(bad) + " Pixel anders" + where);
        }
    }
    check(compared > 0, "mindestens ein Abzug verglichen (" + std::to_string(compared) + ")");
    evermore::test::progress("ppu_dumps_pixel_exact", exact, compared);
}

// Renderer gegen das Slice-Orakel (docs/slice.md): jeder Prüfpunkt unter <rom-ordner>/../oracle/ mit
// Register aus state.json, verglichen mit screen.png (über WIC gelesen). Prüfpunkte mit zeilenweisen Änderungen
// werden übersprungen und genannt.
EVERMORE_TEST_DATA(gfx_render_matches_oracle) {
    const auto root = std::filesystem::path(rom_dir).parent_path() / "oracle";
    std::vector<std::filesystem::path> dirs;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec))
        if (it->is_directory() && std::filesystem::exists(it->path() / "state.json")) dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    if (dirs.empty()) {
        std::printf("     übersprungen: keine Orakel-Prüfpunkte unter %s\n", root.string().c_str());
        return;
    }
    int exact = 0, compared = 0;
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
            std::printf("     übersprungen: %s wechselt im Bild (HDMA oder Schreibzugriffe)\n", name.c_str());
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
            check(true, name + ": pixelgleich zum Orakel");
        } else {
            save_png(got, (dir / "render.png").wstring());
            check(false, name + ": " + std::to_string(bad) + " Pixel anders (render.png im Ordner)");
        }
    }
    evermore::test::progress("oracle_pixel_exact", exact, compared);
}

// Kartenzustand aus der eigenen Extraktion (gfx/room_ppu) gegen die Demo-Abzüge: beide mit nur BG1 und BG2, ohne
// Farbmathematik und mit voller Helligkeit gezeichnet. Abweichen dürfen nur animierte Kacheln und Paletten (die Demo
// läuft, die Extraktion zeigt Bild 0 jeder Animation). Die Kartenlage ist der Scrollwert plus ein Vielfaches von
// 512 (die Tilemap rollt um); geprüft wird die beste Lage.
EVERMORE_TEST_DATA(gfx_room_state_matches_mesen) {
    const auto root = dumps_root(rom_dir) / "attract";
    std::vector<std::uint8_t> rom;
    const std::string rom_path = rom_dir + "/Secret of Evermore (Europe).sfc";
    load_rom(std::wstring(rom_path.begin(), rom_path.end()), rom);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    int compared = 0;
    for (const auto& dir : find_dumps(root)) {
        PpuState s;
        std::string err;
        if (!load_ppu_dump(dir.wstring(), s, err) || (s.regs.inidisp & 0x80)) continue;
        if (s.regs.hofs[0] != s.regs.hofs[1] || s.regs.vofs[0] != s.regs.vofs[1]) continue;  // Parallaxe
        FILE* f = nullptr;
        if (_wfopen_s(&f, (dir / "info.txt").wstring().c_str(), L"rb") != 0 || !f) continue;
        char line[256] = {};
        const bool got_line = std::fgets(line, sizeof(line), f) != nullptr;
        std::fclose(f);
        const char* m = got_line ? std::strstr(line, "map=") : nullptr;
        const int map = m ? std::atoi(m + 4) : -1;
        if (map <= 0 || map >= kRoomCount || map == 97) continue;  // 97: Vorspann mit eigener Grafik
        const Room room = read_room(rom, map);
        auto plain = [](PpuState& p) {
            p.regs.tm = 0x03;
            p.regs.ts = 0;
            p.regs.cgadsub = 0;
            p.regs.inidisp = 0x0F;
        };
        plain(s);
        const Image want = render(s);
        // best[0] mit den Paletten der Extraktion, best[1] mit den Paletten des Abzugs (ohne Palettenanimation).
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
        // Karte 24 im Kampf: Thraxx selbst liegt als Kacheln auf BG1/BG2 (f3000, f3150) und kommt nicht aus den
        // Kartendaten, sondern aus dem Kampf; dort zählt nur, dass die Arena drumherum stimmt.
        check(best[1] >= (map == 24 ? 90.0 : 99.0), msg);
    }
    if (!compared) std::printf("     übersprungen: keine passenden Kartenabzüge unter %s\n", root.string().c_str());
}

// Ganze Karte über die PPU (draw_room_ppu, Grundlage von -shot) gegen das alte Software-Zeichnen (draw_room): gleich
// bis auf die Pixel, an denen BG2 mit Kachelpriorität vor BG1 ohne liegt (die PPU zeichnet das richtig, draw_room
// legt BG1 immer oben auf).
EVERMORE_TEST_DATA(gfx_room_ppu_matches_draw_room) {
    std::vector<std::uint8_t> rom;
    const std::string rom_path = rom_dir + "/Secret of Evermore (Europe).sfc";
    load_rom(std::wstring(rom_path.begin(), rom_path.end()), rom);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    for (int map : {16, 24, 1, 60, 56}) {
        const Room room = read_room(rom, map);
        const Image a = draw_room_ppu(room), b = draw_room(room);
        int other = 0;
        for (std::size_t i = 0; i < a.pixels.size(); ++i) other += a.pixels[i] != b.pixels[i] ? 1 : 0;
        check(a.width == b.width && a.height == b.height, "Karte " + std::to_string(map) + ": gleiche Größe");
        std::printf("     Karte %d: %d von %zu Pixeln anders\n", map, other, a.pixels.size());
        check(map == 24 ? other > 0 : other == 0, "Karte " + std::to_string(map) + ": Unterschiede nur auf Karte 24");
    }
    // Karte 24 bei (56, 8) ist der Ausschnitt der Demo-Abzüge f3300 (dort ist room_view_state pixelgleich zu Mesen):
    // liegt ein Unterschied darin, zeichnet draw_room ihn falsch und die PPU richtig.
    const Room arena = read_room(rom, 24);
    const Image ppu = render(room_view_state(arena, 56, 8)), old = draw_room_view(arena, 56, 8, 256, 224);
    int inside = 0;
    for (std::size_t i = 0; i < ppu.pixels.size(); ++i) inside += ppu.pixels[i] != old.pixels[i] ? 1 : 0;
    check(inside > 0, "Karte 24: " + std::to_string(inside) +
                          " Pixel im von Mesen bestätigten Ausschnitt zeichnet erst die PPU richtig (BG2-Priorität)");
}
