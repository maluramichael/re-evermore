// Bewegung der Spielerfigur (world/movement, scene/player) gegen eigene Mesen-Mitschnitte: secret-of-evermore-re
// tools/field/movement_capture.py fährt ab dem Spielstand des Orakels bei 72-erste-spielbare-karte festgelegte
// Eingaben (gerade, schräg, an Wände, in Ecken, die Kamera bis zum Kartenrand) und legt je Bild WRAM-Ausschnitte,
// OAM und Sprite-VRAM ab (<orakel>/movement/<lauf>/frames.bin, Format im Kopf von tools/mesen/movement_capture.lua).
// Die Engine steigt aus dem WRAM desselben Zustands ein und muss mit denselben Tasten Bild für Bild gleich sein:
// Figurenblöcke (Lage, Richtung, Zellwort, Animationsstand), Bildtakt $0F38, Kamera und das Bild der Figuren (OAM,
// Sprite-VRAM). Ohne Mitschnitte gilt der Fall als übersprungen. Dazu Fälle ohne Spieldaten für die Rechnung.
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>
#include "core/format.h"
#include "core/span.h"

#include "check.h"
#include "core/bytes.h"
#include "game/checkpoint.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "gfx/ppu_dump.h"
#include "scene/field.h"
#include "scene/figure_ram.h"
#include "scene/player.h"
#include "scene/player_snes.h"
#include "script/memory.h"
#include "support.h"
#include "world/movement.h"
#include "world/room.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

// --- Fälle ohne Spieldaten ---------------------------------------------------------------------------------------

// Tabellen wie in der Europa-ROM, soweit die Fälle sie brauchen: Bildtakt, Richtungen, Sperrform "ganz zu" (F) mit
// den Werten aus $90:96FE/$90:97C4.
MovementTables test_tables() {
    MovementTables t;
    t.phase_next = {3, 2, 0, 1};
    t.facing_of_pad = {8, 4, 12, 4, 8, 6, 10, 8, 0, 2, 14, 0, 8, 4, 12, 8};
    t.shape_from[15] = {4, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 4};
    t.shape_to[15] = {0x1A, 0x1D, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E,
                      0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1D, 0x1A};
    return t;
}

// Karte w x h mit zwei Stempeln: 0 frei (Ebene 1), 1 ganz zu.
struct TestMap {
    int w = 8, h = 8;
    std::vector<std::uint16_t> cells;
    std::vector<Stamp> stamps{{0, 0, 0x0010}, {0, 0, 0x001F}};
    TestMap() : cells(static_cast<std::size_t>(w * h), static_cast<std::uint16_t>(w * h * 2)) {}
    void solid(int col, int row) {
        // NOLINTNEXTLINE(bugprone-misplaced-widening-cast): Testkarte 8x8.
        cells[static_cast<std::size_t>(row * w + col)] = static_cast<std::uint16_t>(w * h * 2 + 8);
    }
    CollisionGrid grid() const { return {w, h, cells, stamps, w * h * 2}; }
};

Mover boy_at(int x, int y, const CollisionGrid& g) {
    Mover m;
    m.kind = MoverKind::Boy;
    m.level = 0x10;
    m.max_step = 5;
    place(m, x, y, 0x10, g);
    return m;
}

}  // namespace

EVERMORE_TEST(movement_step_order) {
    // Operand 6 mit dem Bildtakt 3, 1, 2, 0: abwechselnd 2 und 1 Pixel (1,5 Pixel je Bild beim Gehen).
    check(step_order(6, 3).distance == 2 && step_order(6, 1).distance == 1, "Gehen: (6 + Takt) / 4");
    check(step_order(6, 2).distance == 2 && step_order(6, 0).distance == 1, "Gehen: Takt 2 und 0");
    const StepOrder back = step_order(-6, 2);
    check(back.backwards && back.distance == 2, "negativer Operand: rückwärts, (2 - 6 ... ) wie $908690");
    const MovementTables t = test_tables();
    std::uint8_t p = 3;
    std::string seq;
    for (int i = 0; i < 4; ++i) seq += static_cast<char>('0' + (p = next_phase(t, p)));
    check(seq == "1203", "Bildtakt läuft 3 -> 1 -> 2 -> 0 -> 3");
}

EVERMORE_TEST(movement_walls_and_slide) {
    TestMap map;
    map.solid(4, 2);  // Zelle (4, 2): x 64-79, y 32-47
    const CollisionGrid g = map.grid();
    const MovementTables t = test_tables();
    const MoveContext ctx{g, t, {14, 7, 120, 120}, {}};
    // Von links gegen die Zelle: der Fuß ist 15 Pixel breit (x - 7 bis x + 7), Halt bei x = 56.
    Mover m = boy_at(50, 44, g);
    for (int i = 0; i < 10; ++i) move(m, 2, 4, ctx);
    check(m.x == 56 && m.y == 44, "rechts gegen die Wand: Halt bei x 56, war " + std::to_string(m.x));
    check((m.flags & 1) != 0, "angestoßen (+$12 Bit 0)");
    // Schräg gegen dieselbe Wand: der Fuß reicht 3 Pixel über und unter die Lage; an der Wand geht es nur senkrecht
    // weiter (+$12 Bit 1).
    m = boy_at(54, 38, g);
    move(m, 2, 6, ctx);
    move(m, 2, 6, ctx);
    check(m.x == 56 && m.y == 42 && (m.flags & 2) != 0, "schräg: an der Wand entlang nach unten");
    // Waagerecht an der unteren Ecke vorbei: bei y 50 reicht der Fuß (y - 3) noch in Zeile 2. Ab x 62 sperrt die
    // Zelle; nach oben (62, 48) ist zu, nach unten (62, 52) frei: ausgewichen (+$12 Bit 1).
    m = boy_at(58, 50, g);
    move(m, 2, 4, ctx);
    check(m.x == 60 && m.y == 50 && m.flags == 0, "rechts bis x 60 frei");
    move(m, 2, 4, ctx);
    check(m.x == 62 && m.y == 52 && m.flags == 2, "an der Ecke nach unten ausgewichen");
    // Senkrecht von unten mitten gegen die Zelle: kein Ausweg (beide Seiten und schräg zu), Halt bei y 51, angestoßen.
    Mover n = boy_at(80, 60, g);
    for (int i = 0; i < 20; ++i) move(n, 1, 0, ctx);
    check(n.x == 80 && n.y == 51 && (n.flags & 1) != 0, "von unten gegen die Zelle: Halt bei y 51");
    // Kartengrenzen ($0F4A-$0F50).
    Mover e = boy_at(16, 20, g);
    for (int i = 0; i < 5; ++i) move(e, 2, 12, ctx);
    check(e.x == 14, "linke Grenze bei x_min, war " + std::to_string(e.x));
}

EVERMORE_TEST(movement_cell_rules) {
    const MovementTables t = test_tables();
    std::uint16_t level = 0x10;
    check(level_allows(0x1010, level) && level == 0x10, "gleiche Ebene");
    check(!level_allows(0x1020, level), "andere Ebene sperrt");
    level = 0x10;
    check(level_allows(0x3024, level) && level == 0x60, "Treppe (Bit 13) stellt um: Ebene des Ziels mit Bit 6");
    check(cell_block(0x101F, 0x10, MoverKind::Boy, t) == 0xF, "Nibble F sperrt");
    check(cell_block(0x0317, 0x10, MoverKind::Monster, t) == 0xF, "Bits 8-11 = 3 sperren nur Gegner");
    check(cell_block(0x0317, 0x10, MoverKind::Boy, t) == 0x7, "für den Jungen gilt das Nibble");
    check(cell_block(0x0710, 0x10, MoverKind::Dog, t) == 0xF, "Bits 8-11 = 7 sperren Junge und Hund");
}

// Cells with bit 13 and nibble 8 to F push the figure on top of its step (jump table $8FAED9). The
// tests with game data did not notice a wrong push of nibble F, so every push is checked here.
EVERMORE_TEST(movement_cells_push_the_figure) {
    struct Push {
        int nibble, dx, dy;
    };
    static constexpr Push kPushes[] = {{0x8, 0, -2},  {0x9, 1, -1}, {0xA, 2, 0},  {0xB, 1, 1},
                                       {0xC, -1, -1}, {0xD, -2, 0}, {0xE, -1, 1}, {0xF, 0, 2}};
    const TestMap map;
    const CollisionGrid g = map.grid();
    const MovementTables t = test_tables();
    const MoveContext ctx{g, t, {14, 7, 120, 120}, {}};
    for (const Push& push : kPushes) {
        Mover m = boy_at(64, 64, g);
        m.cell_attr = static_cast<std::uint16_t>(kAttrRamp | push.nibble);
        move(m, 1, 0, ctx);  // one pixel up
        check(m.x == 64 + push.dx && m.y == 63 + push.dy,
              evermore::format("nibble {:X}: pushed to {}, {} (expected {}, {})", push.nibble, m.x, m.y, 64 + push.dx,
                               63 + push.dy));
    }
}

EVERMORE_TEST(movement_camera_follow) {
    // Fenster wie auf Karte 70: 72 Pixel links/rechts, 104 oben, 56 unten, 8 Pixel je Bild.
    CameraRules r;
    r.left = r.right = 0x48;
    r.top = 0x68;
    r.bottom = 0x38;
    r.max_x = 0x310;
    r.max_y = 0x330;
    r.view_max_x = 0x210;
    r.view_max_y = 0x250;
    r.speed = 0x80;
    CameraFollow c;
    c.x = 368;
    c.y = 128;
    const std::array<std::uint16_t, 2> in_zone{496, 240};
    auto v = c.step(r, evermore::span(&in_zone, 1));
    check(v[0] == 368 && v[1] == 128, "Figur in der Totzone: Kamera steht");
    const std::array<std::uint16_t, 2> up{496, 231};
    v = c.step(r, evermore::span(&up, 1));
    check(v[1] == 127, "oben 104 Pixel Abstand: Kamera folgt (231 - 104)");
    const std::array<std::uint16_t, 2> distant{496, 0};
    v = c.step(r, evermore::span(&distant, 1));
    check(v[1] == 119, "höchstens 8 Pixel je Bild");
    for (int i = 0; i < 40; ++i) v = c.step(r, evermore::span(&distant, 1));
    check(v[1] == 0, "Kartenrand oben");
}

// --- Mitschnitte -------------------------------------------------------------------------------------------------

namespace {

// Satz je Bild (tools/mesen/movement_capture.lua, "MV02"): Kopf 16 Byte, WRAM $0000-$2FFF, $3DDF-$50FF,
// $7D51-$AE61, OAM, VRAM $C000-$FFFF, VRAM $0000-$0FFF (Tilemaps BG1/BG2), CGRAM, Scrollwerte BG1/BG2.
constexpr std::size_t kHead = 16, kLow = 0x3000, kActorsFrom = 0x3DDF, kActorsTo = 0x5100;
constexpr std::size_t kSpriteFrom = 0x7D51, kSpriteTo = 0xAE62, kOam = 544, kSpriteVram = 0x4000;
constexpr std::size_t kTilemaps = 0x1000, kCgram = 512, kScroll = 8;
constexpr std::size_t kOamAt = kHead + kLow + (kActorsTo - kActorsFrom) + (kSpriteTo - kSpriteFrom);
constexpr std::size_t kSpriteVramAt = kOamAt + kOam, kTilemapsAt = kSpriteVramAt + kSpriteVram;
constexpr std::size_t kCgramAt = kTilemapsAt + kTilemaps, kScrollAt = kCgramAt + kCgram;
constexpr std::size_t kRecord = kScrollAt + kScroll;
constexpr std::uint8_t kMagic[4] = {'M', 'V', '0', '2'};
constexpr std::uint16_t kBoyAddress = 0x4E89;
constexpr std::size_t kSlotSize = 0x8E;
// +$84 schreibt die Anzeigeliste ($8FC708: Sortierschlüssel oder 0); er gehört zur SNES-Ausgabe und steckt im OAM.
constexpr std::size_t kSortKey = 0x84;
constexpr std::size_t kSpriteVramBase = 0xC000, kBg2Tilemap = 0x0800;
constexpr int kOracleButtonFrame = 93;
constexpr int kDogFreeRun = 568;
// Sichtbares Fenster der 32x32-Tilemaps in 16x16-Zellen (wie tests/test_field.cpp): was außerhalb steht, hängt vom
// Weg der Kamera ab.
constexpr int kWindowCols = 17, kWindowRows = 15, kRing = 32;
constexpr std::size_t kFirstObjColor = 128, kFirstMapColor = 16;

struct Frame {
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(kRecord);
    bool valid() const { return std::equal(std::begin(kMagic), std::end(kMagic), bytes.begin()); }
    std::uint32_t rel() const { return read_u16(bytes, 4) | static_cast<std::uint32_t>(read_u16(bytes, 6)) << 16; }
    std::uint16_t pad() const { return read_u16(bytes, 14); }
    std::uint8_t wram8(std::size_t addr) const { return bytes[kHead + addr]; }  // nur $0000-$2FFF
    std::uint16_t wram16(std::size_t addr) const {
        if (addr + 1 < kLow) return read_u16(bytes, kHead + addr);
        return read_u16(bytes, kHead + kLow + (addr - kActorsFrom));
    }
    evermore::span<const std::uint8_t> block(std::uint16_t addr) const {
        return evermore::span(bytes).subspan(kHead + kLow + (addr - kActorsFrom), ActorBlock::kSize);
    }
    evermore::span<const std::uint8_t> at(std::size_t offset, std::size_t n) const {
        return evermore::span(bytes).subspan(offset, n);
    }
    std::uint16_t scroll(int i) const { return read_u16(bytes, kScrollAt + 2 * static_cast<std::size_t>(i)); }
};

std::string first_byte_diff(evermore::span<const std::uint8_t> mine, evermore::span<const std::uint8_t> theirs,
                            std::size_t base) {
    for (std::size_t i = 0; i < mine.size() && i < theirs.size(); ++i)
        if (mine[i] != theirs[i]) {
            char buf[64];
            std::snprintf(buf, sizeof buf, " bei $%04zX: %02X statt %02X", base + i, mine[i], theirs[i]);
            return buf;
        }
    return "";
}

// Figurenblöcke: alle Byte außer dem Sortierschlüssel; Plätze vor $4E89 (Gegner, Nebenfiguren) sind $8E Byte lang,
// dahinter beginnt der nächste Platz.
std::string block_diff(evermore::span<const std::uint8_t> wram, const Frame& f) {
    std::string diff;
    int n = 0;
    for (std::uint16_t e = read_u16(wram, 0x3DDF); e != 0 && n < 256; e = read_u16(wram, e + 0x5Eu), ++n) {
        const std::size_t size = e < kBoyAddress ? kSlotSize : ActorBlock::kSize;
        const auto theirs = f.block(e);
        for (std::size_t i = 0; i < size && diff.size() < 200; ++i) {
            const std::uint8_t ours = wram[e + i];
            if (ours == theirs[i] || i == kSortKey || i == kSortKey + 1) continue;
            char buf[48];
            std::snprintf(buf, sizeof buf, " $%04X+$%02zX: %02X statt %02X", e, i, ours, theirs[i]);
            diff += buf;
        }
    }
    return diff;
}

// BG1/BG2: Scrollwerte und die Tilemap im sichtbaren Fenster. Beides zeigt den Stand vom Bildanfang (die PPU übernimmt
// Schatten und Nachladen im NMI), das Fenster liegt deshalb an den Scrollwerten des Mitschnitts, nicht an der Kamera.
std::string background_diff(const PpuState& s, const Frame& f) {
    std::string diff;
    if (s.regs.hofs[0] != f.scroll(0) || s.regs.vofs[0] != f.scroll(1) || s.regs.hofs[1] != f.scroll(2) ||
        s.regs.vofs[1] != f.scroll(3))
        diff += " Scroll BG1/BG2";
    const auto maps = f.at(kTilemapsAt, kTilemaps);
    for (std::size_t layer = 0; layer < 2 && diff.empty(); ++layer)
        for (int r = 0; r < kWindowRows; ++r)
            for (int c = 0; c < kWindowCols; ++c) {
                const int col = (f.scroll(2 * static_cast<int>(layer)) / 16 + c) % kRing;
                const int row = ((f.scroll(2 * static_cast<int>(layer) + 1) + 1) / 16 + r) % kRing;
                const std::size_t at = layer * kBg2Tilemap + static_cast<std::size_t>(row * kRing + col) * 2;
                if (s.vram[at] == maps[at] && s.vram[at + 1] == maps[at + 1]) continue;
                char buf[64];
                std::snprintf(buf, sizeof buf, " Tilemap BG%zu bei Zelle %d,%d", layer + 1, col, row);
                return diff + buf;
            }
    return diff;
}

struct RunScore {
    int frames = 0, equal = 0, oam = 0, vram = 0, background = 0, cgram = 0, first_bad = -1, unsupported = 0;
    std::string first_detail;
    int event_frame = -1;  // erstes Ereignis, das ein Skript startet; danach führt das Skript, der Lauf endet
    FieldEvent event;
};

// Ein Bild der Szene gegen den Mitschnitt; zählt die Teilvergleiche in s, gibt die Abweichungen als Text zurück.
std::string frame_diff(const game::FieldStage& stage, const Frame& f, RunScore& s) {
    const PpuState& p = stage.ppu();
    const auto wram = stage.wram();
    const std::string d_oam = first_byte_diff(p.oam, f.at(kOamAt, kOam), 0);
    const std::string d_vram = first_byte_diff(evermore::span(p.vram).subspan(kSpriteVramBase, kSpriteVram),
                                               f.at(kSpriteVramAt, kSpriteVram), kSpriteVramBase);
    const std::string d_bg = background_diff(p, f);
    std::vector<std::uint8_t> cg(kCgram);
    for (std::size_t i = 0; i < 256; ++i) write_u16(cg, 2 * i, p.cgram[i]);
    const std::string d_cg =
        first_byte_diff(evermore::span(cg).subspan(2 * kFirstMapColor),
                        f.at(kCgramAt + 2 * kFirstMapColor, kCgram - 2 * kFirstMapColor), 2 * kFirstMapColor);
    s.oam += d_oam.empty();
    s.vram += d_vram.empty();
    s.background += d_bg.empty();
    s.cgram += d_cg.empty();
    std::string diff = block_diff(wram, f);
    if (wram[0x0F38] != f.wram8(0x0F38)) diff += " Bildtakt";
    const std::uint16_t cam_x = FieldActors::camera_x(wram), cam_y = FieldActors::camera_y(wram);
    if (cam_x != f.wram16(0x59) || cam_y != f.wram16(0x5B))
        diff += " Kamera " + std::to_string(cam_x) + "," + std::to_string(cam_y) + " statt " +
                std::to_string(f.wram16(0x59)) + "," + std::to_string(f.wram16(0x5B));
    if (!d_oam.empty()) diff += " OAM" + d_oam;
    if (!d_vram.empty()) diff += " Sprite-VRAM" + d_vram;
    if (!d_cg.empty()) diff += " CGRAM" + d_cg;
    return diff + d_bg;
}

// Ein Lauf durch den Szenenablauf: FieldStage aus init_wram.bin und den PPU-Abzügen des Prüfpunkts (wie -start),
// dann Bild für Bild mit den Tasten des Mitschnitts.
RunScore replay_run(const std::filesystem::path& dir, game::GameData& data) {
    RunScore s;
    std::vector<std::uint8_t> wram;
    std::ifstream cp_name(dir / "checkpoint.txt");
    std::string cp;
    evermore::test::read_line(cp_name, cp);
    PpuState base;
    bool static_frame = false;
    std::string err;
    const auto cp_dir = dir.parent_path().parent_path() / cp;
    if (!evermore::test::read_file(dir / "init_wram.bin", wram) || wram.size() != 0x20000 ||
        !load_oracle_checkpoint(cp_dir.wstring(), base, static_frame, err))
        return s;
    const int map = wram[0x0ADB];
    data.load_room(map);
    game::FieldStage stage(data, *data.room(map), 0, wram, base);
    if (!stage.actors()) return s;
    std::ifstream in(dir / "frames.bin", std::ios::binary);
    Frame f;
    while (in.read(reinterpret_cast<char*>(f.bytes.data()), static_cast<std::streamsize>(kRecord)) && f.valid()) {
        stage.step(f.pad());
        const FieldActors& actors = *stage.actors();
        const auto started = std::find_if(actors.events().begin(), actors.events().end(),
                                          [](const FieldEvent& e) { return e.kind != FieldEvent::Kind::Ring; });
        if (started != actors.events().end()) {
            s.event_frame = static_cast<int>(f.rel());
            s.event = *started;
            break;
        }
        ++s.frames;
        const std::string diff = frame_diff(stage, f, s);
        if (diff.empty()) {
            ++s.equal;
        } else if (s.first_bad < 0) {
            s.first_bad = static_cast<int>(f.rel());
            s.first_detail = diff;
        }
    }
    s.unsupported = stage.actors()->unsupported();
    return s;
}

// Felder, die der Hundelauf vergleicht: von Junge und Hund Lage, Richtung und Zustand +$78, dazu der Schnüffelpunkt
// $1455-$145E (Lage, Ebene, gesetzt, Zelle).
std::array<int, 13> party_state(const std::function<std::uint16_t(std::size_t)>& word) {
    std::array<int, 13> out{};
    std::size_t i = 0;
    for (const std::size_t who : {std::size_t{kBoyAddress}, std::size_t{0x4F37}})
        for (const std::size_t field : {0x1A, 0x1C, 0x22, 0x78}) out[i++] = word(who + field);
    for (std::size_t at = figure_ram::kSniffX; at <= figure_ram::kSniffCell; at += 2) out[i++] = word(at);
    return out;
}

// Was die Naht dem Original abnimmt: der Stand am Ende des Bilds davor.
struct DogSeed {
    std::vector<std::uint8_t> wram;    // Zufall, Junge und Hund
    std::vector<std::uint8_t> blocks;  // Steuerblöcke ab $3BC0, je Bild
};
constexpr std::size_t kBlocksFrom = 0x3BC0, kBlocksBytes = 0x21F, kDogAddress = 0x4F37;

// Ein Lauf ab dem WRAM des Mitschnitts. each_pass false: nur der Zufall kommt vom Original, sonst läuft die Engine für
// sich. true: dazu vor jedem Durchlauf Junge, Hund und Steuerblöcke, geprüft ist dann jeder Schritt einzeln. Gibt die
// Zahl der gleichen Durchläufe vor der ersten Abweichung, in passes alle verglichenen.
int replay_dog(const std::filesystem::path& dir, game::GameData& data, bool each_pass, int& passes,
               std::string& first) {
    std::vector<std::uint8_t> wram, all_blocks;
    std::ifstream cp_name(dir / "checkpoint.txt");
    std::string cp, err;
    evermore::test::read_line(cp_name, cp);
    PpuState base;
    bool static_frame = false;
    passes = 0;
    if (!evermore::test::read_file(dir / "init_wram.bin", wram) || wram.size() != 0x20000 ||
        !evermore::test::read_file(dir / "blocks.bin", all_blocks) ||
        !load_oracle_checkpoint((dir.parent_path().parent_path() / cp).wstring(), base, static_frame, err))
        return 0;
    const int map = wram[0x0ADB];
    data.load_room(map);
    game::FieldStage stage(data, *data.room(map), 0, wram, base);
    if (!stage.actors()) return 0;
    DogSeed seed{wram, {wram.begin() + kBlocksFrom, wram.begin() + kBlocksFrom + kBlocksBytes}};
    stage.set_pass_seam([&seed, each_pass](script::Vm& vm) {
        const auto copy = [&](std::size_t at, std::size_t n) {
            std::copy_n(seed.wram.begin() + at, n, vm.mem.begin() + at);
        };
        copy(script::kRng, 8);
        if (!each_pass) return;
        copy(kBoyAddress, ActorBlock::kSize);
        copy(kDogAddress, ActorBlock::kSize);
        std::copy(seed.blocks.begin(), seed.blocks.end(), vm.mem.begin() + kBlocksFrom);
    });
    std::ifstream in(dir / "frames.bin", std::ios::binary);
    Frame f;
    std::uint16_t tick = read_u16(wram, script::kTick);
    int equal = 0;
    for (std::size_t n = 0; in.read(reinterpret_cast<char*>(f.bytes.data()), kRecord) && f.valid(); ++n) {
        if (f.wram16(script::kTick) != tick) {
            tick = f.wram16(script::kTick);
            stage.step(f.pad());
            const auto mine = stage.wram();
            const auto got = party_state([&mine](std::size_t a) { return read_u16(mine, a); });
            const auto want = party_state([&f](std::size_t a) { return f.wram16(a); });
            if (got == want && equal == passes) ++equal;
            if (got != want && first.empty())
                first = evermore::format(
                    "; zuerst Bild {}: Hund {}/{} Richtung {} Zustand {} statt {}/{} {} {}, Punkt {}/{} statt {}/{}",
                    f.rel(), got[4], got[5], got[6], got[7], want[4], want[5], want[6], want[7], got[8], got[9],
                    want[8], want[9]);
            ++passes;
        }
        for (std::size_t i = 0; i < 8; ++i) seed.wram[script::kRng + i] = f.wram8(script::kRng + i);
        for (const std::uint16_t who : {kBoyAddress, std::uint16_t{kDogAddress}})
            std::copy_n(f.block(who).begin(), ActorBlock::kSize, seed.wram.begin() + who);
        if ((n + 1) * kBlocksBytes <= all_blocks.size())
            std::copy_n(all_blocks.begin() + n * kBlocksBytes, kBlocksBytes, seed.blocks.begin());
    }
    return equal;
}

}  // namespace

// Alle Läufe durch FieldStage. Verglichen werden je Bild: Figurenblöcke, Bildtakt, Kamera, OAM, Sprite-VRAM,
// CGRAM 16-255, BG1/BG2-Scroll und die Tilemaps im sichtbaren Fenster. BG3 (HUD und Textfenster) nicht: beim
// Einstieg in 72 steht noch "Now what?", das Original schließt das Fenster bis Bild 51, die Engine noch nicht.
EVERMORE_TEST_DATA(movement_matches_capture) {
    const auto root = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "movement";
    if (!evermore::test::require_dump(root, "Bewegungsmitschnitte (tools/field/movement_capture.py)")) return;
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    game::GameData data(std::move(rom), Sram{});
    int runs = 0, frames = 0, equal = 0;
    std::error_code ec;
    std::vector<std::filesystem::path> dirs;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec))
        if (it->is_directory() && std::filesystem::exists(it->path() / "frames.bin")) dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    for (const auto& dir : dirs) {
        const RunScore s = replay_run(dir, data);
        const std::string name = dir.filename().string();
        if (s.frames == 0 && s.event_frame < 0) {
            check(false, "Lauf " + name + ": Mitschnitt im Format MV02 und Prüfpunkt lesbar");
            continue;
        }
        ++runs;
        frames += s.frames;
        equal += s.equal;
        std::printf("  movement %s: %d von %d Bildern ganz gleich (OAM %d, Sprite-VRAM %d, BG1/BG2 %d, CGRAM %d)%s%s\n",
                    name.c_str(), s.equal, s.frames, s.oam, s.vram, s.background, s.cgram,
                    s.first_bad >= 0 ? ", erste Abweichung in Bild " : "",
                    s.first_bad >= 0 ? (std::to_string(s.first_bad) + ":" + s.first_detail).c_str() : "");
        if (s.event_frame >= 0)
            std::printf("  movement %s: Ereignis in Bild %d (Art %d, Skript $%04X), ab da führt das Skript\n",
                        name.c_str(), s.event_frame, static_cast<int>(s.event.kind), s.event.script);
        check(s.equal == s.frames, "Lauf " + name + ": alle Bilder gleich");
        check(s.unsupported == 0,
              "Lauf " + name + ": keine Zweige ohne Nachbau (" + std::to_string(s.unsupported) + ")");
        if (name == "oracle") {
            // B am Behälter rechts der Plattform in Bild 93 (19275); das Bazooka-Skript beginnt im Bild danach.
            check(s.event_frame == kOracleButtonFrame && s.event.kind == FieldEvent::Kind::Button,
                  "Orakel: Knopfauslöser am Behälter in Bild " + std::to_string(kOracleButtonFrame));
        }
    }
    if (runs == 0) return skip("keine Mitschnitte unter " + root.string());
    evermore::test::progress("movement_frames", equal, frames);
}

// Hund als Begleiter im Dschungel (tools/field/dog_capture.py, replay_dog oben): Lage, Richtung und Zustand von Junge
// und Hund je Durchlauf. Für sich läuft die Engine gleich, bis die Wegsuche zum Schnüffelpunkt abweicht (wie oft und
// mit welchem Zufall das Original sie je Bild laufen lässt, hängt an seiner Leerlaufzeit, $8F97C8); Schritt für Schritt
// ist jeder Durchlauf gleich.
EVERMORE_TEST_DATA(movement_dog_follows) {
    const auto root = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "dog";
    if (!evermore::test::require_dump(root, "Hundemitschnitte (tools/field/dog_capture.py)")) return;
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    game::GameData data(std::move(rom), Sram{});
    const auto dir = root / "folgen";
    int passes = 0, steps = 0;
    std::string first, first_step;
    const int free_run = replay_dog(dir, data, false, passes, first);
    check(passes > 1000 && free_run >= kDogFreeRun,
          evermore::format("Hund folgt für sich: {} Durchläufe gleich von {} (Pflicht {}){}", free_run, passes,
                           kDogFreeRun, first));
    replay_dog(dir, data, true, steps, first_step);
    check(steps > 1000 && first_step.empty(), evermore::format("Hund Schritt für Schritt: {} Durchläufe{}", steps,
                                                               first_step.empty() ? " gleich" : first_step));
}

// -start 72: game/checkpoint schaltet auf die Spielerfigur, weil im Abzug kein Ereignisskript läuft.
EVERMORE_TEST_DATA(movement_start_has_player) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    const auto cp = game::find_checkpoint(oracle, "erste-spielbare-karte");
    const auto intro = game::find_checkpoint(oracle, "vorspann-und-jetzt");
    if (cp.empty() || intro.empty()) return skip("Prüfpunkte 71 und 72 fehlen unter " + oracle.string());
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    game::GameData data(std::move(rom), Sram{});
    std::string err;
    const auto scene = game::scene_from_checkpoint(data, cp, err);
    const auto* stage = dynamic_cast<const game::FieldStage*>(scene.get());
    check(stage && stage->actors(), "72: Kartenszene mit Spielerfigur");
    const auto before = game::scene_from_checkpoint(data, intro, err);
    const auto* view = dynamic_cast<const game::FieldStage*>(before.get());
    check(view && !view->actors(), "71 (Skript läuft): Kartenansicht ohne Spielerfigur");
}
