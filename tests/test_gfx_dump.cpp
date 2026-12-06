// Renderer gegen Mesen2: jeder PPU-Abzug unter <rom-ordner>/../ppu-dumps/<reihe>/<bild>/ (oder EVERMORE_PPU_DUMPS)
// wird mit render() gezeichnet und Pixel für Pixel mit Mesens Ausgabepuffer (screen.bin) verglichen. Bei einer
// Abweichung liegen render.png und mesen.png im Abzugsordner.
//
// Abzüge neu erzeugen (Mesen läuft unsichtbar, eine Instanz je Rechner; Ordner f<bild> vorher anlegen):
//   cd secret-of-evermore-re
//   MESEN=<re-evermore>/.local/tools/mesen/Mesen.exe SOE_OUT=<re-evermore>/.local/ppu-dumps/attract/
//   SOE_FRAMES=150,300,...,4500 SOE_INPUT=none  uv run python -m soe.mesen tools/mesen/ppu/renderer_dump.lua 590
// Reihen (Stand 06.12.2026, 119 Abzüge):
//   attract  Einschalten ohne Eingabe, alle 150 Bilder bis 4500 (Logos, Demo auf den Karten 97, 24, 10, 25, 26 mit
//            OBJ, HUD auf BG3, Nebenbild-Addition beim Boss, Abspann-Texte, Blenden, Austastung)
//   mash     wie map_hijack.lua mit START/A/B, alle 100 Bilder bis 6000 (dieselbe Demo, andere Momente, Karten 16, 84)
//   poke     Bild 3001 bis 3029 der Demo mit gesetzten Registern (SOE_POKES, Liste in ppu-dumps/poke.txt): Mosaik,
//            Mode 0, 2, 3, 4 (Offset pro Kachel, Direktfarbe), Fenster mit allen Logiken, Clip/Verhindern, feste
//            Farbe, alle OBSEL-Größen, Tilemap-Größen, Helligkeit, Mode 7 (Drehung, Spiegeln, Rand, EXTBG),
//            Overscan, OBJ-Prioritätsdrehung, Mode 1 ohne BG3-Priorität und mit 8x8-Kacheln
// Mesen braucht in settings.json "Snes":{"DisableFrameSkipping":true}, sonst zeichnet es im Testlauf nicht jedes
// Bild und screen.bin gehört zu einem älteren Bild als VRAM und Register.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "check.h"
#include "gfx/png.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"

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
