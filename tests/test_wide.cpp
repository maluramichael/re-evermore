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
#include "gfx/ppu_render.h"
#include "gfx/wide_layout.h"
#include "picture_file.h"
#include "scene/actors.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/wide_hud.h"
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

// #3981: der Weg der Kamera durch die Station. Je Pixel Kamera darf sich die Bildbreite höchstens um einen ändern;
// gibt die Zahl der Sprünge zurück.
int width_jumps(const FieldSnes& snes) {
    int jumps = 0;
    for (const int y : {111, 128}) {
        for (int x = 368; x < 433; ++x) {
            const WideRoom a = snes.room_around(x, y), b = snes.room_around(x + 1, y);
            jumps += std::abs(a.left + a.right - b.left - b.right) > 1;
        }
    }
    return jumps;
}

std::filesystem::path snescall_root(const std::string& rom_dir) {
    auto root = evermore::test::dump_dir(rom_dir, "EVERMORE_SNESCALL", "snescall");
    std::error_code ec;
    if (!std::filesystem::exists(root, ec))
        root = std::filesystem::absolute(rom_dir, ec).parent_path().parent_path().parent_path() /
               "secret-of-evermore-re" / "assets" / "dumps" / "snescall";
    return root;
}

constexpr std::uint32_t kBoyBar = 0xff0000ff, kDogBar = 0xff00ff00, kText = 0xffeeeeee;
constexpr int kTestBarWidth = 88, kLeftMargin = 9;

struct HudCase {
    int width = 0;
    int size = 1;
    int box_width = 0;
    int left_border = 0;
};

void check_hud_position(const Image& full, const Image& plain, const HudCase& mode, int inset) {
    const int center = (mode.width - kSnesWidth) / 2;
    Image wide(mode.width, kSnesHeight);
    for (int x = 0; x < kSnesWidth; ++x) wide.at(center + x, kSnesHeight - 1) = full.at(x, kSnesHeight - 1);
    move_wide_hud({full, plain, {center - mode.left_border, center, mode.left_border}}, inset, mode.size, wide);

    const int travel = std::min(center, mode.width / 2 - kLeftMargin - mode.box_width);
    const int left_start = mode.left_border + kLeftMargin + ((travel - mode.left_border) * inset + 50) / 100;
    const int right_start = kLeftMargin + (travel * inset + 50) / 100;
    bool matches = true;
    for (int x = 0; x < wide.width; ++x) {
        const int reflected = mode.width - 1 - x;
        std::uint32_t expected = plain.at(0, 0);
        if (x >= left_start && x < left_start + mode.box_width) expected = kBoyBar;
        if (reflected >= right_start && reflected < right_start + mode.box_width) expected = kDogBar;
        matches &= wide.at(x, kSnesHeight - 1) == expected;
    }
    check(matches && left_start + mode.box_width <= mode.width / 2,
          "HUD bounds and position at width " + std::to_string(mode.width) + ", size " + std::to_string(mode.size) +
              ", inset " + std::to_string(inset));
}

}  // namespace

EVERMORE_TEST(wide_hud_positions_both_bars_at_every_supported_size) {
    const Image plain(kSnesWidth, kSnesHeight);
    Image full = plain;
    for (int x = kLeftMargin; x < kLeftMargin + kTestBarWidth; ++x) {
        full.at(x, kSnesHeight - 1) = kBoyBar;
        full.at(kSnesWidth - 1 - x, kSnesHeight - 1) = kDogBar;
    }
    constexpr HudCase kModes[] = {{kWide16By9, 1, kTestBarWidth},
                                  {kWide16By9, 4, 178},
                                  {796, 1, kTestBarWidth},
                                  {796, 4, 352},
                                  {kWide16By9, 1, kTestBarWidth, 50}};
    for (const HudCase& mode : kModes)
        for (const int inset : {kHudEdges, 50, kHudCenter}) check_hud_position(full, plain, mode, inset);

    Image overlapped = full;
    Image wide(kWide16By9, kSnesHeight);
    for (int x = 32; x < 224; ++x) {
        overlapped.at(x, kHudTopRow) = kText;
        wide.at(71 + x, kHudTopRow) = kText;
    }
    const Image original = wide;
    move_wide_hud({overlapped, plain, {71, 71}}, 50, 4, wide);
    check(wide.pixels == original.pixels, "a text window crossing the HUD rows leaves the frame intact");
}

EVERMORE_TEST(wide_layout_keeps_the_view_in_the_middle_and_clamps_at_the_map_edge) {
    // 16:9 bei Höhe 224: 398 Pixel breit, 71 Pixel je Seite.
    check(wide_layout(kWant, 100, 1000) == WideLayout{71, 71}, "mittig: je Seite 71");
    check(wide_layout(kWant, 0, 1000) == WideLayout{0, 71, 71, 0}, "left edge: a black border on the left");
    check(wide_layout(kWant, 744, 1000) == WideLayout{71, 0, 0, 71}, "right edge: a black border on the right");
    check(wide_layout(kWant, 30, 1000) == WideLayout{30, 71, 41, 0}, "only the missing columns are black");
    check(wide_layout(kWant, 0, 300) == WideLayout{0, 44, 44, 0}, "a narrow room only needs 44 pixels to balance");
    check(wide_layout(kWant, 0, 256).width() == 256, "Karte genau 256 breit");
    check(wide_layout(kWant, -20, 216).width() == 256,
          "Raum schmaler als das Sichtfeld (Kamera links der Karte): nichts dazu");
    check(wide_layout(kWant, -20, 400) == WideLayout{0, 71, 71, 0}, "the camera can be left of the map");
    check(wide_layout(523, 0, 256) == WideLayout{}, "odd widths still leave rooms with no extra map at 256 pixels");
    check(wide_layout(256, 100, 1000) == WideLayout{0, 0}, "ohne Breitbild nichts dazu");
    check(wide_layout(100, 100, 1000) == WideLayout{0, 0}, "schmaler als das Original: nichts");
    // Fenster mit dem Faktor des Spiels: 1920x1080 bei Faktor 5 sind 384 Pixel, 3840x2160 bei Faktor 9 (nicht 10) 426.
    check(wide_layout(1920 / 5, 200, 2000).width() == 384 && wide_layout(3840 / 9, 200, 2000).width() == 426,
          "Breite aus Fenster und Faktor");
}

EVERMORE_TEST(wide_view_keeps_dialogue_at_its_original_offset_from_the_center) {
    constexpr std::uint8_t kDialogueLayer = 0x04;
    constexpr int kDialogueTile = 1, kDialogueMap = 0x1000;
    PpuState ppu;
    ppu.regs.inidisp = 0x0F;
    ppu.regs.bgmode = 1;
    ppu.regs.bgsc[2] = 0x08;
    ppu.regs.tm = kDialogueLayer;
    ppu.cgram[0] = 0x7C00;
    ppu.cgram[1] = 0x7FFF;
    for (int row = 0; row < 8; ++row) ppu.vram[kDialogueTile * 16 + row * 2] = 0xFF;
    for (int col = 1; col <= 22; ++col) ppu.vram[kDialogueMap + 2 * (32 + col)] = kDialogueTile;
    check(render(ppu).pixels != render(ppu, kDialogueLayer).pixels, "the fixture has a visible dialogue layer");

    struct View {
        int camera_x, map_width, requested_width, picture_width, border_left, border_right;
        const char* name;
    };
    const View views[] = {{0, 1000, kWant, kWant, 71, 0, "left edge"},
                          {744, 1000, kWant, kWant, 0, 71, "right edge"},
                          {0, 300, kWant, 344, 44, 0, "narrow room"},
                          {104, 496, 523, 523, 29, 0, "ultrawide ambush geometry"}};
    const Room room;
    const Field field(room);
    const FieldSnes snes(field);
    for (const View& view : views) {
        const WideLayout layout = wide_layout(view.requested_width, view.camera_x, view.map_width);
        const int center_x = (view.picture_width - kSnesWidth) / 2;
        for (const std::uint8_t hidden : {std::uint8_t{0}, kDialogueLayer}) {
            const Image original = render(ppu, hidden);
            Image expected(view.picture_width, kSnesHeight);
            for (int y = 0; y < expected.height; ++y) {
                for (int x = view.border_left; x < expected.width - view.border_right; ++x)
                    expected.at(x, y) = original.at(0, y);
                for (int x = 0; x < original.width; ++x) expected.at(center_x + x, y) = original.at(x, y);
            }
            const Image wide = render_wide({ppu, snes, field, layout, hidden});
            check(wide.pixels == expected.pixels, std::string(view.name) + (hidden ? ": closed" : ": dialogue open"));
        }
    }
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
        if (map == 70) check(width_jumps(*dump->out) == 0, label + "die Breite springt beim Scrollen nicht (#3981)");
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

// Figurenblock: nächste in der Kette und Lage.
constexpr std::size_t kNext = 0x5E, kX = 0x1A, kY = 0x1C;

// #3979: ein nie aufgewachter Flieger fehlt (Steuerart $0C im Werteblock, die Mücken); war er einmal wach (Körper
// gesetzt), bleibt er stehen (#3844). Geprüft am ersten solchen der Warteliste.
static bool sleeping_flyer_hidden(evermore::span<const std::uint8_t> wram, evermore::span<const std::uint8_t> rom) {
    constexpr std::size_t kBody = 0x06, kStats = 0x60;
    std::vector<std::uint8_t> m(wram.begin(), wram.end());
    const auto word = [&](std::size_t at) { return peek_u16(m, at); };
    for (std::size_t e = word(actors::kWaiting); e != 0; e = word(e + kNext)) {
        const std::size_t type = hirom_to_file(0x8E0000u | static_cast<std::uint16_t>(word(e + kStats) + 3));
        if (word(e + kStats) < 0x2000 || rom[type] != kEnemyFlyer || word(e + kBody) != 0) continue;
        const auto drawn = [&] {
            for (const Actor& a : parked_actors(m, SpriteRom(rom)))
                if (a.x == word(e + kX) && a.y == word(e + kY)) return true;
            return false;
        };
        if (drawn()) return false;
        m[e + kBody] = 1;
        return drawn();
    }
    return false;
}

// #3980: lower-row differences are confined to the original HUD boxes and their new positions at the map edges.
static bool only_hud_moved(WideLayout layout, const Image& centered, const Image& edged, bool boy_alone) {
    constexpr int kBoxWidth = 96, kMargin = 9;
    const int left = layout.left_border + kMargin, right = centered.width - layout.right_border - kMargin;
    for (int y = kHudTopRow; y < centered.height; ++y)
        for (int x = 0; x < centered.width; ++x) {
            if (centered.at(x, y) == edged.at(x, y)) continue;
            const int o = x - layout.center_x();
            const bool box = boy_alone ? o >= 73 && o <= 167 : (o >= 9 && o <= 103) || (o >= 152 && o <= 247);
            const bool edge = (x >= left && x < left + kBoxWidth) || (x >= right - kBoxWidth && x < right);
            if (!box && !edge) return false;
        }
    return true;
}

static WideLayout field_layout(const game::Scene& scene) {
    const auto* field = dynamic_cast<const game::FieldStage*>(&scene);
    const ScriptMap* map = field ? field->script_map() : nullptr;
    return map ? map->wide_layout(kWant) : WideLayout{};
}

// Eine aktive Figur von außerhalb des Bildes, unten an den Rand links gesetzt: das Original hat sie nicht in seinen
// Sprites, die Nachzeichnung schon (so liegen beide auch sonst auseinander: Zeichenbudget, Schadenszahlen). Sie darf
// nicht mit dem HUD an den Rand wandern. Ohne die Hintergründe, damit kein Laub sie verdeckt; der Stand wird
// zurückgesetzt.
static bool figure_at_bottom_stays(const game::FieldStage& stage) {
    constexpr std::size_t kCamX = 0x59, kCamY = 0x5B;
    constexpr bool kBoyAlone = false;
    constexpr std::uint8_t kBackgrounds = 0x03;
    const evermore::span<const std::uint8_t> mem = stage.wram();
    auto* m = const_cast<std::uint8_t*>(mem.data());  // NOLINT(cppcoreguidelines-pro-type-const-cast)
    std::size_t e = peek_u16(mem, actors::kChain);
    while (e != 0 && static_cast<std::uint16_t>(peek_u16(mem, e + kX) - peek_u16(mem, kCamX) + 64) < 384)
        e = peek_u16(mem, e + kNext);
    if (e == 0) return false;
    const std::uint16_t old_x = peek_u16(mem, e + kX), old_y = peek_u16(mem, e + kY);
    const auto put = [&](std::size_t at, int v) {
        m[at] = static_cast<std::uint8_t>(v);
        m[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    put(e + kX, peek_u16(mem, kCamX) + 2);
    put(e + kY, peek_u16(mem, kCamY) + 218);
    const std::optional<Image> mid = stage.wide_picture({kWant, kHudCenter, 1}, kBackgrounds);
    const std::optional<Image> side = stage.wide_picture({kWant, kHudEdges, 1}, kBackgrounds);
    put(e + kX, old_x);
    put(e + kY, old_y);
    return mid && side && only_hud_moved(field_layout(stage), *mid, *side, kBoyAlone) &&
           !std::equal(mid->pixels.begin(), mid->pixels.end(), side->pixels.begin());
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
        const std::optional<Image> mid = run.scene().wide_picture({kWant, kHudCenter, 1}, 0);
        const std::optional<Image> side = run.scene().wide_picture({kWant, kHudEdges, 1}, 0);
        if (mid && side && c.number != 104)
            check(only_hud_moved(field_layout(run.scene()), *mid, *side, c.number < 100),
                  c.name + ": nur das HUD wandert an den Rand");
        if (c.number != 73 && c.number != 77 && c.number != 79 && c.number != 104 && c.number != 107 &&
            c.number != 108 && c.number != 123)
            continue;
        const std::string stem = (out_dir / (std::to_string(c.number) + "-" + c.name)).string();
        const std::optional<Image> centered = run.scene().wide_picture({kWant, kHudCenter, 1}, 0);
        const std::optional<Image> edged = run.scene().wide_picture({kWant, kHudEdges, 1}, 0);
        const std::optional<Image> big = run.scene().wide_picture({kWant, kHudEdges, 2}, 0);
        check(centered.has_value() && edged.has_value() && big.has_value(), c.name + ": Breitbild möglich");
        if (!centered || !edged || !big) continue;
        if (c.number == 104) check(flight_widens_seamlessly(run.scene().ppu(), *centered), "104: Flug breit ohne Naht");
        if (c.number == 107) {
            const auto& stage = dynamic_cast<const game::FieldStage&>(run.scene());
            check(sleeping_flyer_hidden(stage.wram(), data.rom()), "107: schlafender Flieger fehlt, geweckter bleibt");
            check(figure_at_bottom_stays(stage), "107: Figur unten bleibt, sie wandert nicht an den Rand");
        }
        if (c.number == 108) check(hud_moved_with_text_open(*centered, *edged), "108: HUD am Rand trotz Textfenster");
        save_png(*big, std::filesystem::path(stem + "-hud-rand-2x.png").wstring());
        save_png(*centered, std::filesystem::path(stem + ".png").wstring());
        save_png(*edged, std::filesystem::path(stem + "-hud-rand.png").wstring());
        if (c.number >= 123) break;
    }
}
