// Bewegung der Spielerfigur (world/movement, scene/player) gegen eigene Mesen-Mitschnitte: secret-of-evermore-re
// tools/field/movement_capture.py fährt ab dem Spielstand des Orakels bei 72-erste-spielbare-karte festgelegte
// Eingaben (gerade, schräg, an Wände, in Ecken, die Kamera bis zum Kartenrand) und legt je Bild WRAM-Ausschnitte,
// OAM und Sprite-VRAM ab (<orakel>/movement/<lauf>/frames.bin, Format im Kopf von tools/mesen/movement_capture.lua).
// Die Engine steigt aus dem WRAM desselben Zustands ein und muss mit denselben Tasten Bild für Bild gleich sein:
// Figurenblöcke (Lage, Richtung, Zellwort, Animationsstand), Bildtakt $0F38, Kamera und das Bild der Figuren (OAM,
// Sprite-VRAM). Ohne Mitschnitte gilt der Fall als übersprungen. Dazu Fälle ohne Spieldaten für die Rechnung.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "game/checkpoint.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "scene/field.h"
#include "scene/player.h"
#include "scene/player_snes.h"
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
    // Senkrecht an die Kante: Ausweichen um die Ecke (Schritt schräg, +$12 Bit 1).
    m = boy_at(57, 60, g);
    move(m, 2, 0, ctx);
    check(m.y == 58, "nach oben frei");
    Mover n = boy_at(80, 70, g);
    for (int i = 0; i < 20; ++i) move(n, 1, 0, ctx);
    check(n.y >= 48 || n.x != 80, "unter der Zellkante ausgewichen oder angestoßen");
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
    auto v = c.step(r, std::span(&in_zone, 1));
    check(v[0] == 368 && v[1] == 128, "Figur in der Totzone: Kamera steht");
    const std::array<std::uint16_t, 2> up{496, 231};
    v = c.step(r, std::span(&up, 1));
    check(v[1] == 127, "oben 104 Pixel Abstand: Kamera folgt (231 - 104)");
    const std::array<std::uint16_t, 2> far{496, 0};
    v = c.step(r, std::span(&far, 1));
    check(v[1] == 119, "höchstens 8 Pixel je Bild");
    for (int i = 0; i < 40; ++i) v = c.step(r, std::span(&far, 1));
    check(v[1] == 0, "Kartenrand oben");
}

// --- Mitschnitte -------------------------------------------------------------------------------------------------

namespace {

// Satz je Bild (tools/mesen/movement_capture.lua): Kopf 16 Byte, WRAM $0000-$2FFF, $3DDF-$50FF, $7D51-$AE61, OAM,
// VRAM $C000-$FFFF.
constexpr std::size_t kHead = 16, kLow = 0x3000, kActorsFrom = 0x3DDF, kActorsTo = 0x5100;
constexpr std::size_t kSpriteFrom = 0x7D51, kSpriteTo = 0xAE62, kOam = 544, kSpriteVram = 0x4000;
constexpr std::size_t kRecord =
    kHead + kLow + (kActorsTo - kActorsFrom) + (kSpriteTo - kSpriteFrom) + kOam + kSpriteVram;
constexpr int kFirstMap = 70;
constexpr std::uint16_t kBoyAddress = 0x4E89;
constexpr std::size_t kSlotSize = 0x8E;
// +$84 schreibt die Anzeigeliste ($8FC708: Sortierschlüssel oder 0); er gehört zur SNES-Ausgabe und steckt im OAM.
constexpr std::size_t kSortKey = 0x84;
constexpr std::size_t kSpriteVramBase = 0xC000;
constexpr int kOracleButtonFrame = 93;

struct Frame {
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(kRecord);
    std::uint32_t rel() const { return read_u32(4); }
    std::uint16_t pad() const { return read_u16(bytes, 14); }
    std::uint32_t read_u32(std::size_t at) const {
        return read_u16(bytes, at) | static_cast<std::uint32_t>(read_u16(bytes, at + 2)) << 16;
    }
    std::uint16_t wram16(std::size_t addr) const {
        if (addr + 1 < kLow) return read_u16(bytes, kHead + addr);
        return read_u16(bytes, kHead + kLow + (addr - kActorsFrom));
    }
    std::span<const std::uint8_t> block(std::uint16_t addr) const {
        return std::span(bytes).subspan(kHead + kLow + (addr - kActorsFrom), ActorBlock::kSize);
    }
    std::span<const std::uint8_t> oam() const {
        return std::span(bytes).subspan(kHead + kLow + (kActorsTo - kActorsFrom) + (kSpriteTo - kSpriteFrom), kOam);
    }
    std::span<const std::uint8_t> sprite_vram() const {
        return std::span(bytes).subspan(kRecord - kSpriteVram, kSpriteVram);
    }
};

struct RunScore {
    int frames = 0, equal = 0, first_bad = -1;
    int oam_equal = 0, vram_equal = 0, unsupported = 0;
    std::string first_detail;
    int event_frame = -1;  // erstes Ereignis, das ein Skript startet; danach führt das Skript, der Lauf endet
    FieldEvent event;
};

std::string first_byte_diff(std::span<const std::uint8_t> mine, std::span<const std::uint8_t> theirs,
                            std::size_t base) {
    for (std::size_t i = 0; i < mine.size() && i < theirs.size(); ++i)
        if (mine[i] != theirs[i]) {
            char buf[64];
            std::snprintf(buf, sizeof buf, " bei $%04zX: %02X statt %02X", base + i, mine[i], theirs[i]);
            return buf;
        }
    return "";
}

std::string hex_field(std::size_t at, int mine, int theirs) {
    char buf[80];
    std::snprintf(buf, sizeof buf, "+$%02zX: %02X statt %02X", at, mine, theirs);
    return buf;
}

// Ein Lauf: Einstieg aus init_wram.bin, dann Bild für Bild mit den Tasten des Mitschnitts.
RunScore replay_run(const std::filesystem::path& dir, std::span<const std::uint8_t> rom, const Room& room) {
    RunScore s;
    std::vector<std::uint8_t> wram;
    if (!evermore::test::read_file(dir / "init_wram.bin", wram) || wram.size() != 0x20000) return s;
    Field field(room);
    field.restore_from_wram(wram);
    const CollisionGrid grid{room.width, room.height, field.cells, room.stamps, field.record_base()};
    FieldActors actors(rom);
    actors.restore_from_wram(wram);
    // PPU-Seite der Figuren wie beim Spielstand: OAM und VRAM des Prüfpunkts, an dem der Lauf beginnt.
    std::ifstream cp_name(dir / "checkpoint.txt");
    std::string cp;
    std::getline(cp_name, cp);
    std::vector<std::uint8_t> vram, oam;
    const auto cp_dir = dir.parent_path().parent_path() / cp;
    if (!evermore::test::read_file(cp_dir / "vram.bin", vram) || !evermore::test::read_file(cp_dir / "oam.bin", oam))
        return s;
    PlayerSnes snes(rom);
    snes.restore(wram, vram, oam);
    std::ifstream in(dir / "frames.bin", std::ios::binary);
    Frame f;
    while (in.read(reinterpret_cast<char*>(f.bytes.data()), static_cast<std::streamsize>(kRecord))) {
        snes.begin_frame();
        actors.tick(f.pad(), grid);
        const int changes = field.tick_animation();
        snes.compose(actors, actors.view(), Field::kAnimChangesPerTick - changes);
        const auto started = std::find_if(actors.events().begin(), actors.events().end(),
                                          [](const FieldEvent& e) { return e.kind != FieldEvent::Kind::Ring; });
        if (started != actors.events().end()) {
            s.event_frame = static_cast<int>(f.rel());
            s.event = *started;
            break;
        }
        ++s.frames;
        const std::string d_oam = first_byte_diff(snes.sprites().oam, f.oam(), 0);
        const std::string d_vram =
            first_byte_diff(std::span(snes.sprites().vram).subspan(kSpriteVramBase), f.sprite_vram(), kSpriteVramBase);
        s.oam_equal += d_oam.empty();
        s.vram_equal += d_vram.empty();
        std::string diff;
        if (!d_oam.empty()) diff = "OAM" + d_oam;
        if (!d_vram.empty()) diff += " Sprite-VRAM" + d_vram;
        if (actors.phase() != f.wram16(0x0F38)) diff += " Bildtakt";
        if (actors.camera_x() != f.wram16(0x59) || actors.camera_y() != f.wram16(0x5B))
            diff += " Kamera " + std::to_string(actors.camera_x()) + "," + std::to_string(actors.camera_y()) +
                    " statt " + std::to_string(f.wram16(0x59)) + "," + std::to_string(f.wram16(0x5B));
        for (const auto& e : actors.entities()) {
            // Plätze vor $4E89 (Gegner, Nebenfiguren) sind $8E Byte lang; dahinter beginnt der nächste Platz.
            const std::size_t size = e.address < kBoyAddress ? kSlotSize : ActorBlock::kSize;
            const auto theirs = f.block(e.address);
            for (std::size_t i = 0; i < size && diff.size() < 200; ++i)
                if (e.block.bytes[i] != theirs[i] && i != kSortKey && i != kSortKey + 1) {
                    char who[16];
                    std::snprintf(who, sizeof who, " $%04X", e.address);
                    diff += who + hex_field(i, e.block.bytes[i], theirs[i]);
                }
        }
        if (diff.empty()) {
            ++s.equal;
        } else if (s.first_bad < 0) {
            s.first_bad = static_cast<int>(f.rel());
            s.first_detail = diff;
        }
    }
    s.unsupported = actors.unsupported();
    return s;
}

}  // namespace

EVERMORE_TEST_DATA(movement_matches_capture) {
    const auto root = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "movement";
    if (!evermore::test::require_dump(root, "Bewegungsmitschnitte (tools/field/movement_capture.py)")) return;
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const Room room = read_room(rom, kFirstMap);
    int runs = 0, frames = 0, equal = 0;
    std::error_code ec;
    std::vector<std::filesystem::path> dirs;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec))
        if (it->is_directory() && std::filesystem::exists(it->path() / "frames.bin")) dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    for (const auto& dir : dirs) {
        const RunScore s = replay_run(dir, rom, room);
        if (s.frames == 0) continue;
        ++runs;
        frames += s.frames;
        equal += s.equal;
        const std::string name = dir.filename().string();
        std::printf(
            "  movement %s: %d von %d Bildern ganz gleich (Figuren, Kamera, Takt, OAM %d, Sprite-VRAM %d)%s%s\n",
            name.c_str(), s.equal, s.frames, s.oam_equal, s.vram_equal,
            s.first_bad >= 0 ? ", erste Abweichung in Bild " : "",
            s.first_bad >= 0 ? (std::to_string(s.first_bad) + ":" + s.first_detail).c_str() : "");
        if (s.event_frame >= 0)
            std::printf("  movement %s: Ereignis in Bild %d (Art %d, Skript $%04X), ab da führt das Skript\n",
                        name.c_str(), s.event_frame, static_cast<int>(s.event.kind), s.event.script);
        check(s.equal == s.frames, "Lauf " + name + ": alle Bilder gleich");
        check(s.unsupported == 0,
              "Lauf " + name + ": keine Zweige ohne Nachbau (" + std::to_string(s.unsupported) + ")");
        if (name == "oracle") {
            // Orakel: B am Behälter rechts der Plattform in Bild 93 (19275); das Bazooka-Skript beginnt im Bild danach.
            check(s.event_frame == kOracleButtonFrame && s.event.kind == FieldEvent::Kind::Button,
                  "Orakel: Knopfauslöser am Behälter in Bild " + std::to_string(kOracleButtonFrame));
        }
    }
    if (runs == 0) return skip("keine Mitschnitte unter " + root.string());
    evermore::test::progress("movement_frames", equal, frames);
}

// Szenenablauf: FieldStage aus dem Prüfpunkt 72 (game/checkpoint wie -start) schaltet auf die Spielerfigur und
// spielt die Tasten des Orakels bis vor den Knopfauslöser; Lage des Jungen, Kamera und OAM des Bildes wie im
// Mitschnitt.
EVERMORE_TEST_DATA(movement_field_stage_plays) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    const auto run = oracle / "movement" / "oracle";
    const auto cp = game::find_checkpoint(oracle, "erste-spielbare-karte");
    if (!evermore::test::require_dump(run / "frames.bin", "Mitschnitt movement/oracle")) return;
    if (cp.empty()) return skip("Prüfpunkt 72-erste-spielbare-karte fehlt unter " + oracle.string());
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    game::GameData data(std::move(rom), Sram{});
    std::string err;
    const auto scene = game::scene_from_checkpoint(data, cp, err);
    if (!scene) return check(false, "Kartenszene aus dem Prüfpunkt: " + err);
    auto* stage = dynamic_cast<game::FieldStage*>(scene.get());
    check(stage && stage->actors(), "72: Kartenszene mit Spielerfigur");
    if (!stage || !stage->actors()) return;
    std::ifstream in(run / "frames.bin", std::ios::binary);
    Frame f;
    int frames = 0, equal = 0, first_bad = -1;
    while (in.read(reinterpret_cast<char*>(f.bytes.data()), static_cast<std::streamsize>(kRecord)) &&
           static_cast<int>(f.rel()) < kOracleButtonFrame) {
        stage->step(f.pad());
        const ActorBlock* boy = stage->actors()->find(kBoyAddress);
        const bool same = boy && boy->x() == f.wram16(kBoyAddress + 0x1A) && boy->y() == f.wram16(kBoyAddress + 0x1C) &&
                          stage->info().camera_x == f.wram16(0x59) && stage->info().camera_y == f.wram16(0x5B) &&
                          std::equal(stage->ppu().oam.begin(), stage->ppu().oam.end(), f.oam().begin());
        ++frames;
        equal += same;
        if (!same && first_bad < 0) first_bad = static_cast<int>(f.rel());
    }
    std::printf("  movement Szene: %d von %d Bildern gleich (Junge, Kamera, OAM)\n", equal, frames);
    check(frames > 0 && equal == frames,
          "FieldStage mit Spielerfigur wie der Mitschnitt, erste Abweichung in Bild " + std::to_string(first_bad));
}
