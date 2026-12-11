// Breitbild (#3726, scene/wide_view, gfx/wide_layout): die Rechnung der Breite ohne Spieldaten; mit den Abzügen der
// Karten (snescall): die Mitte ist genau das Bild des Originals, die Seiten zeigen die Karte; mit den Prüfpunkten des
// Slice: Bilder mit Figuren und HUD zum Ansehen.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "e2e_run.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "gfx/png.h"
#include "gfx/ppu_render.h"
#include "gfx/wide_layout.h"
#include "scene/actors.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/wide_view.h"
#include "support.h"
#include "world/room.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr int kWant = 398;  // 16:9 bei Höhe 224

// Eine Karte aus dem Abzug des Laders, wie test_field sie aufbaut: Feld, Ausgabe und das Bild des Originals.
struct MapDump {
    std::unique_ptr<Room> room;
    std::unique_ptr<Field> field;
    std::unique_ptr<FieldSnes> out;
    PpuState state;
};

std::optional<MapDump> load_dump(const std::filesystem::path& dir, const std::vector<std::uint8_t>& rom, int map) {
    std::vector<std::uint8_t> wram, vram, cgram;
    if (!evermore::test::read_file(dir / "wram.bin", wram) || !evermore::test::read_file(dir / "vram.bin", vram) ||
        !evermore::test::read_file(dir / "cgram.bin", cgram) || wram.size() < 0x20000 || vram.size() != 0x10000 ||
        cgram.size() != 512)
        return std::nullopt;
    MapDump d;
    d.state.vram = vram;
    for (std::size_t i = 0; i < 256; ++i)
        d.state.cgram[i] = static_cast<std::uint16_t>(cgram[2 * i] | cgram[2 * i + 1] << 8);
    d.room = std::make_unique<Room>(read_room(rom, map));
    d.field = std::make_unique<Field>(*d.room);
    d.field->restore_from_wram(wram);
    d.field->restore_palette_from_wram(wram);
    d.out = std::make_unique<FieldSnes>(*d.field);
    d.out->restore_from_wram(*d.field, wram);
    d.out->fill(*d.field);
    d.out->write(*d.field, d.state);
    d.state.regs.inidisp = 0x0F;
    return d;
}

bool center_equals(const Image& wide, const Image& original, int center_x) {
    for (int y = 0; y < original.height; ++y)
        for (int x = 0; x < original.width; ++x)
            if (wide.at(center_x + x, y) != original.at(x, y)) return false;
    return true;
}

// Nahtprobe: ein Streifen, der um shift neben dem Bild liegt, ist dasselbe Bild verschoben (nur Karte, ohne HUD und
// Figuren), auch dort, wo die Tilemap des Originals nur 17 Zellen trägt. Gibt die Zahl abweichender Pixel zurück.
int seam_errors(const MapDump& d, int shift) {
    PpuState bg = d.state;
    bg.regs.tm = static_cast<std::uint8_t>(bg.regs.tm & ~0x14);
    bg.regs.ts = static_cast<std::uint8_t>(bg.regs.ts & ~0x14);
    const Image base = render(bg);
    PpuState strip = d.state;
    d.out->write_strip(*d.field, strip, shift);
    strip.regs.tm = static_cast<std::uint8_t>(strip.regs.tm & ~0x10);
    strip.regs.ts = static_cast<std::uint8_t>(strip.regs.ts & ~0x10);
    const Image moved = render(strip);
    int bad = 0;
    for (int y = 0; y < base.height; ++y)
        for (int x = std::max(0, -shift); x < std::min(base.width, base.width - shift); ++x)
            bad += moved.at(x, y) != base.at(x + shift, y);
    return bad;
}

std::filesystem::path snescall_root(const std::string& rom_dir) {
    auto root = evermore::test::dump_dir(rom_dir, "EVERMORE_SNESCALL", "snescall");
    std::error_code ec;
    if (!std::filesystem::exists(root, ec))
        root = std::filesystem::absolute(rom_dir, ec).parent_path().parent_path().parent_path() /
               "secret-of-evermore-re" / "assets" / "dumps" / "snescall";
    return root;
}

}  // namespace

EVERMORE_TEST(wide_layout_keeps_the_view_in_the_middle_and_clamps_at_the_map_edge) {
    // 16:9 bei Höhe 224: 398 Pixel breit, 71 Pixel je Seite.
    check(wide_layout(kWant, 100, 1000) == WideLayout{71, 71}, "mittig: je Seite 71");
    check(wide_layout(kWant, 0, 1000) == WideLayout{0, 142}, "am linken Kartenrand: alles nach rechts");
    check(wide_layout(kWant, 744, 1000) == WideLayout{142, 0}, "am rechten Kartenrand: alles nach links");
    check(wide_layout(kWant, 30, 1000) == WideLayout{30, 112}, "30 Pixel links, der Rest rechts");
    check(wide_layout(kWant, 0, 300) == WideLayout{0, 44}, "Karte schmaler als gewünscht: Bild so breit wie die Karte");
    check(wide_layout(kWant, 0, 256).width() == 256, "Karte genau 256 breit");
    check(wide_layout(kWant, -20, 216).width() == 256,
          "Raum schmaler als das Sichtfeld (Kamera links der Karte): nichts dazu");
    check(wide_layout(kWant, -20, 400) == WideLayout{0, 142}, "Kamera links der Karte: nichts links, der Rest rechts");
    check(wide_layout(256, 100, 1000) == WideLayout{0, 0}, "ohne Breitbild nichts dazu");
    check(wide_layout(100, 100, 1000) == WideLayout{0, 0}, "schmaler als das Original: nichts");
    // Fenster mit dem Faktor des Spiels: 1920x1080 bei Faktor 5 sind 384 Pixel, 3840x2160 bei Faktor 9 (nicht 10) 426.
    check(wide_layout(1920 / 5, 200, 2000).width() == 384 && wide_layout(3840 / 9, 200, 2000).width() == 426,
          "Breite aus Fenster und Faktor");
}

EVERMORE_TEST_DATA(wide_view_center_is_the_original_picture_and_sides_show_the_map) {
    const auto root = snescall_root(rom_dir);
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "wide";
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    int done = 0;
    for (const int map : {70, 81, 56, 24, 10, 60}) {
        char name[16];
        std::snprintf(name, sizeof(name), "map_%04d", map);
        const auto dump = load_dump(root / name, rom, map);
        if (!dump) continue;
        const std::string label = "Karte " + std::to_string(map) + ": ";
        const WideLayout layout = wide_layout_within(
            kWant, dump->out->room_around(static_cast<std::int16_t>(dump->field->camera_x()), dump->field->layer_y[0]));
        if (map == 81)
            check(layout.width() < kWant, label + "Innenräume nebeneinander: der Nachbar bleibt außen (Breite " +
                                              std::to_string(layout.width()) + ")");
        const Image wide = render_wide({dump->state, *dump->out, *dump->field, layout});
        check(wide.width == layout.width() && center_equals(wide, render(dump->state), layout.center_x()),
              label + "Breite " + std::to_string(wide.width) + ", die Mitte ist das Bild des Originals");
        for (const int shift : {16, -16, 64, -64, 100}) {
            const int bad = seam_errors(*dump, shift);
            check(bad == 0, label + "Streifen " + std::to_string(shift) + " ist das Bild verschoben (" +
                                std::to_string(bad) + " Pixel anders)");
        }
        save_png(wide, (out_dir / (std::string(name) + ".png")).wstring());
        ++done;
    }
    if (done == 0) skip("keine Abzüge unter " + root.string());
}

// Textfenster offen (Prüfpunkt 108): das HUD steht am Rand, das Fenster oben bleibt, wie es ist.
static bool hud_moved_with_text_open(const Image& centered, const Image& edged) {
    int hud_diff = 0, window_diff = 0;
    for (int i = 0; i < centered.width * centered.height; ++i) {
        const bool in_hud_rows = i / centered.width >= kHudTopRow;
        if (centered.pixels[static_cast<std::size_t>(i)] != edged.pixels[static_cast<std::size_t>(i)])
            (in_hud_rows ? hud_diff : window_diff)++;
    }
    return hud_diff > 500 && window_diff == 0;
}

// Wartende Figuren (#3844) mit Pose in den Streifen eines width Pixel breiten Bildes, auch nie eingeblendete.
static int parked_in_strips(evermore::span<const std::uint8_t> wram, evermore::span<const std::uint8_t> rom,
                            int width) {
    const int cam_x = wram[0x59] | wram[0x5A] << 8, cam_y = wram[0x5B] | wram[0x5C] << 8;
    const int side = (width - kSnesWidth) / 2;
    int found = 0;
    for (const Actor& a : parked_actors(wram, SpriteRom(rom))) {
        const int x = static_cast<std::int16_t>(a.x - cam_x), y = static_cast<std::int16_t>(a.y - cam_y);
        const bool beside = (x >= -side && x < 0) || (x >= kSnesWidth && x < kSnesWidth + side);
        if (a.body != 0 && beside && y >= 0 && y < kSnesHeight) ++found;
    }
    return found;
}

// Die Seiten neben der Mitte (ab Spalte center_x) sind die um 256 versetzte Ebene ohne den Jet.
static bool flight_sides_match(const PpuState& ground, const Image& wide, int center_x) {
    const Image left = render(ground, 0, -kSnesWidth), right = render(ground, 0, kSnesWidth);
    for (int y = 0; y < kSnesHeight; ++y) {
        for (int x = 0; x < center_x; ++x)
            if (wide.at(x, y) != left.at(kSnesWidth - center_x + x, y)) return false;
        for (int x = center_x + kSnesWidth; x < wide.width; ++x)
            if (wide.at(x, y) != right.at(x - center_x - kSnesWidth, y)) return false;
    }
    return true;
}

// Flug (#3843): die Mitte ist das Bild des Originals, und die Spalten ab 128 sind dieselben wie die eines um 128
// versetzten Streifens (ohne den Jet), also schließen die Seiten nahtlos an.
static bool flight_widens_seamlessly(const PpuState& ppu, const Image& wide) {
    const Image original = render(ppu);
    const int center_x = (wide.width - kSnesWidth) / 2;
    PpuState ground = ppu;
    ground.regs.tm = ground.regs.ts = 0x01;
    const Image here = render(ground), shifted = render(ground, 0, 128);
    for (int y = 0; y < kSnesHeight; ++y) {
        for (int x = 0; x < kSnesWidth; ++x)
            if (wide.at(center_x + x, y) != original.at(x, y)) return false;
        for (int x = 0; x < 128; ++x)
            if (shifted.at(x, y) != here.at(x + 128, y)) return false;
    }
    return flight_sides_match(ground, wide, center_x);
}

// Bilder aus dem echten Ablauf (Prüfpunkte des Slice): Breitbild mit Figuren neben der Mitte, HUD in der Mitte und am
// Rand, 16:9.
EVERMORE_TEST_DATA(e2e_wide_pictures_at_slice_checkpoints) {
    evermore::test::E2eData d;
    if (!evermore::test::load_e2e_data(rom_dir, d)) return;
    const game::GameData data(std::move(d.rom), Sram{});
    evermore::test::E2eRun run(data, d.trace, d.fight, d.first_fight, evermore::test::title_phase_seam(d.name_wram));
    run.jungle = &d.jungle;
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "wide";
    std::filesystem::create_directories(out_dir);
    for (const evermore::test::Checkpoint& c : d.cps) {
        int target = 0;
        if (!run_to_checkpoint(run, d, c, target)) return check(false, c.name + ": erreicht");
        if (c.number != 73 && c.number != 77 && c.number != 79 && c.number != 104 && c.number != 107 &&
            c.number != 108 && c.number != 123)
            continue;
        const std::string stem = (out_dir / (std::to_string(c.number) + "-" + c.name)).string();
        const std::optional<Image> centered = run.scene().wide_picture({kWant, WideHud::Center, 1}, 0);
        const std::optional<Image> edged = run.scene().wide_picture({kWant, WideHud::Edges, 1}, 0);
        const std::optional<Image> big = run.scene().wide_picture({kWant, WideHud::Edges, 2}, 0);
        check(centered.has_value() && edged.has_value() && big.has_value(), c.name + ": Breitbild möglich");
        if (!centered || !edged || !big) continue;
        if (c.number == 104) check(flight_widens_seamlessly(run.scene().ppu(), *centered), "104: Flug breit ohne Naht");
        if (c.number == 107) {
            const auto& stage = dynamic_cast<const game::FieldStage&>(run.scene());
            check(parked_in_strips(stage.wram(), data.rom(), centered->width) > 0, "107: wartende Figur im Streifen");
        }
        if (c.number == 108) check(hud_moved_with_text_open(*centered, *edged), "108: HUD am Rand trotz Textfenster");
        save_png(*big, std::filesystem::path(stem + "-hud-rand-2x.png").wstring());
        save_png(*centered, std::filesystem::path(stem + ".png").wstring());
        save_png(*edged, std::filesystem::path(stem + "-hud-rand.png").wstring());
        if (c.number >= 123) break;
    }
}
