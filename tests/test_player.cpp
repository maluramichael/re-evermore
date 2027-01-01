// Figurenschleife mit Spielerfigur (scene/player) ohne Spieldaten: eine künstliche ROM mit den Tabellen des
// Bewegungscodes, zwei Animationsskripten (stehen, gehen) und einer Knopfauslöser-Liste, dazu ein WRAM mit dem Jungen
// und einer Nebenfigur. Geprüft werden die Wege, die die Mitschnitte auf Karte 70 nicht oder nur einmal nehmen:
// Figuren gegen Figuren ($8FB41E), Ansprechen ($8FAB9E), Knopfauslöser ($8FAC35) und die Bewegungsopcodes über
// AnimHost. Die Werte der Tabellen stammen aus der Europa-ROM (docs/movement.md in secret-of-evermore-re).
#include <algorithm>
#include <cstdint>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "core/format.h"
#include "core/item_tables.h"
#include "scene/hud.h"
#include "scene/party.h"
#include "scene/player.h"
#include "script/vm.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "support.h"
#include "world/movement.h"
#include "world/room.h"

using namespace evermore;
using evermore::test::check;

namespace {

constexpr std::size_t kRomSize = 0x300000;
constexpr std::uint32_t kStandScript = 0xC81000, kWalkScript = 0xC81010, kTestScript = 0xC81020;
constexpr std::uint32_t kSoundScript = 0xC81030, kBrokenScript = 0xC81040;
constexpr std::uint16_t kSoundCommand = 0x0042;
constexpr std::uint16_t kStandEntry = 0x2000, kWalkEntry = 0x2004;  // Aktionstabelle in Bank $C4
constexpr std::uint32_t kButtonList = 0xE70000;
constexpr std::uint16_t kButtonScript = 0x1234;
constexpr std::uint16_t kBoy = 0x4E89, kNpc = 0x3DE5;
constexpr std::uint16_t kBoyRecord = 0x0A26, kNpcRecord = 0x0A70;
constexpr int kMapCells = 32;

void put(std::vector<std::uint8_t>& rom, std::uint32_t snes, std::initializer_list<std::uint8_t> bytes) {
    std::copy(bytes.begin(), bytes.end(), rom.begin() + static_cast<std::ptrdiff_t>(hirom_to_file(snes)));
}
void put16(std::vector<std::uint8_t>& rom, std::uint32_t snes, std::uint16_t v) {
    write_u16(rom, hirom_to_file(snes), v);
}

std::vector<std::uint8_t> fake_rom() {
    std::vector<std::uint8_t> rom(kRomSize, 0);
    put(rom, 0x8FB041, {3, 2, 0, 1});
    put(rom, 0x8FCB93, {8, 4, 12, 4, 8, 6, 10, 8, 0, 2, 14, 0, 8, 4, 12, 8});
    // Sperrformen: alle Nibbles zeigen auf eine leere Tabelle, F auf die Werte von $90:96FE/$90:97C4.
    constexpr std::uint16_t kEmpty = 0xA000, kSolidFrom = 0xA020, kSolidTo = 0xA040;
    for (std::uint32_t n = 0; n < 16; ++n) {
        put16(rom, 0x9097DA + 2 * n, n == 15 ? kSolidFrom : kEmpty);
        put16(rom, 0x9097FA + 2 * n, n == 15 ? kSolidTo : kEmpty);
    }
    put(rom, 0x900000 | kSolidFrom, {4, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 4});
    put(rom, 0x900000 | kSolidTo, {0x1A, 0x1D, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E,
                                   0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1E, 0x1D, 0x1A});
    const std::uint16_t front_dx[8] = {0xFFF0, 4, 4, 4, 0xFFF0, 0xFFDC, 0xFFDC, 0xFFDC};
    const std::uint16_t front_dy[8] = {0xFFDC, 0xFFF0, 0xFFF0, 0xFFF0, 4, 0xFFF0, 0xFFF0, 0xFFF0};
    const std::uint16_t four_way[8] = {0, 4, 4, 4, 8, 12, 12, 12};
    for (std::uint32_t i = 0; i < 8; ++i) {
        put16(rom, 0x8FAC14 + 2 * i, front_dx[i]);
        put16(rom, 0x8FAC24 + 2 * i, front_dy[i]);
        put16(rom, 0x90815B + 2 * i, four_way[i]);
    }
    // Stehen: $C1 (stoppen, letzter Opcode), dann zurück zur Marke. Gehen: 8 Bilder lang Schritt 6 ($C2 06).
    put(rom, kStandScript, {0xC1, 0x2D});
    put(rom, kWalkScript, {0x08, 0xC2, 0x06, 0x2D});
    put(rom, kTestScript, {0x41, 0xC2, 0xFA});
    // Klang 0 ($2E), dann stoppen bzw. ein Opcode ohne Nachbau.
    put(rom, kSoundScript, {0x2E, 0x00, 0xC1});
    put(rom, kBrokenScript, {0x2E, 0x00, 0xFF});
    put16(rom, 0x8C8700, kSoundCommand);
    put16(rom, 0xC40000 | kStandEntry, static_cast<std::uint16_t>(kStandScript & 0xFFFF));
    put(rom, (0xC40000 | kStandEntry) + 2, {0xC8, 0x00});
    put16(rom, 0xC40000 | kWalkEntry, static_cast<std::uint16_t>(kWalkScript & 0xFFFF));
    put(rom, (0xC40000 | kWalkEntry) + 2, {0xC8, 0x00});
    // Knopfauslöser: Zelle (6, 5), {y0, x0, y1, x1, Skript}.
    put(rom, kButtonList, {5, 6, 6, 7});
    put16(rom, kButtonList + 4, kButtonScript);
    return rom;
}

void set16(std::vector<std::uint8_t>& w, std::size_t at, std::uint16_t v) {
    write_u16(w, at, v);
}

// Figurenblock mit Stehskript, Ebene 1, ohne Steuerblöcke.
void put_actor(std::vector<std::uint8_t>& w, std::uint16_t at, int x, int y, std::uint16_t record, std::uint16_t state,
               std::uint16_t next) {
    set16(w, at + 0x00, static_cast<std::uint16_t>(kStandScript & 0xFFFF));
    w[at + 0x02] = 0xC8;
    set16(w, at + 0x03, static_cast<std::uint16_t>(kStandScript & 0xFFFF));
    w[at + 0x05] = 1;
    set16(w, at + 0x10, state);
    set16(w, at + 0x18, 0x10);
    set16(w, at + 0x1A, static_cast<std::uint16_t>(x));
    set16(w, at + 0x1C, static_cast<std::uint16_t>(y));
    set16(w, at + 0x22, 4);
    set16(w, at + 0x2A, 30);
    set16(w, at + 0x2E, 0x400);
    set16(w, at + 0x3A, static_cast<std::uint16_t>(((y >> 4) * kMapCells + (x >> 4)) * 2));
    set16(w, at + 0x3C, 0x0010);
    set16(w, at + 0x5E, next);
    set16(w, at + 0x60, record);
    set16(w, at + 0x6A, 0xFFFF);
    set16(w, at + 0x6C, 0xFFFF);
    if (at >= kBoy) set16(w, at + 0x98, 0xFFFF);
}

std::vector<std::uint8_t> fake_wram(int boy_x, int boy_y, int npc_x, int npc_y, bool talkable = false) {
    std::vector<std::uint8_t> w(0x20000, 0);
    set16(w, 0x3DDF, kNpc);
    put_actor(w, kNpc, npc_x, npc_y, kNpcRecord, 0x0120, kBoy);  // Bit 5: hält ihr Stehskript
    if (talkable) set16(w, kNpc + 0x68, 0x0040);
    put_actor(w, kBoy, boy_x, boy_y, kBoyRecord, 0x0104, 0);
    set16(w, kBoyRecord + 0x03, 4);  // Typ 4: Spielerfigur
    set16(w, kBoyRecord + 0x0D, 8);
    set16(w, kBoyRecord + 0x32, kStandEntry);
    set16(w, kBoyRecord + 0x34, kWalkEntry);
    set16(w, kNpcRecord + 0x03, 2);
    set16(w, kNpcRecord + 0x0D, 8);
    set16(w, kNpcRecord + 0x32, kStandEntry);
    set16(w, 0x0F44, kBoy);
    set16(w, 0x0B25, 0x8000);  // B greift an bzw. spricht an
    set16(w, 0x0B23, 0x0080);  // A rennt
    set16(w, 0x23BF, 1);       // Angriff gesperrt
    set16(w, 0x0F4E, 0x200);
    set16(w, 0x0F50, 0x200);
    set16(w, 0x1069, 6);
    set16(w, 0x106B, static_cast<std::uint16_t>(kButtonList & 0xFFFF));
    w[0x106D] = static_cast<std::uint8_t>(kButtonList >> 16);
    set16(w, 0x242B, 0xFFFF);
    set16(w, 0x242F, 0x80);
    set16(w, 0x23ED, 0x200);
    set16(w, 0x23EF, 0x200);
    set16(w, 0x08F6, 0x100);
    set16(w, 0x08F8, 0x120);
    return w;
}

// 32 x 32 freie Zellen der Ebene 1, Zelle (6, 5) mit Knopfauslöser (Bit 15).
struct TestMap {
    std::vector<std::uint16_t> cells;
    std::vector<Stamp> stamps{{0, 0, 0x0010}, {0, 0, 0x8010}};
    TestMap() : cells(kMapCells * kMapCells, kMapCells * kMapCells * 2) {
        cells[5 * kMapCells + 6] = kMapCells * kMapCells * 2 + 8;
    }
    CollisionGrid grid() const { return {kMapCells, kMapCells, cells, stamps, kMapCells * kMapCells * 2}; }
};

constexpr std::uint16_t kRight = 0x0100, kUp = 0x0800, kB = 0x8000;
constexpr auto kBoyState = kBoy + static_cast<unsigned>(ActorWord::State);
constexpr auto kBoyFlags = kBoy + static_cast<unsigned>(ActorWord::Flags);
constexpr std::uint16_t kActionLock = 0x0040;
constexpr int kAttackLimit = 256;

void equip_test_weapon(script::Vm& vm, ActorEngine& engine, std::uint16_t weapon) {
    vm.w16(0x23BF, 0);
    vm.w16(0x2441, weapon);
    vm.w16(0x0A50, 1);
    vm.mem[0x2345] = 10;
    equip_party(vm, engine);
}

void finish_attack(FieldActors& actors, script::Vm& vm, const CollisionGrid& grid) {
    for (int tick = 0; tick < kAttackLimit && (vm.r16(kBoyState) & kActionLock); ++tick) actors.tick(vm.mem, 0, grid);
}

bool has_event(const FieldActors& a, FieldEvent::Kind kind, std::uint16_t script) {
    return std::any_of(a.events().begin(), a.events().end(),
                       [&](const FieldEvent& e) { return e.kind == kind && e.script == script; });
}

}  // namespace

EVERMORE_TEST(player_actor_collision) {
    // Radius 8 + 8: waagerecht sperrt die Nebenfigur ab |dx| < 16. Der Junge geht nach rechts bis x 114 (der letzte
    // Schritt um 2 Pixel sperrt, das Ausweichen schräg auch, ein Pixel geht noch).
    const auto rom = fake_rom();
    FieldActors a(rom);
    auto wram = fake_wram(100, 100, 130, 100, false);
    const TestMap map;
    const CollisionGrid g = map.grid();
    for (int i = 0; i < 40; ++i) a.tick(wram, kRight, g);
    check(read_u16(wram, kBoy + 0x1Au) == 114 && read_u16(wram, kBoy + 0x1Cu) == 100,
          "Junge hält vor der Nebenfigur bei x 114");
    check(a.unsupported() == 0, "keine Zweige ohne Nachbau");
}

EVERMORE_TEST(player_walk_through_walls) {
    constexpr auto kX = static_cast<std::size_t>(ActorWord::X);
    constexpr auto kY = static_cast<std::size_t>(ActorWord::Y);
    constexpr std::uint16_t kLeft = 0x0200, kDown = 0x0400, kExitScript = 0x5678;
    constexpr std::uint32_t kExitList = kButtonList + 6;
    auto rom = fake_rom();
    put(rom, kExitList, {5, 6, 6, 7});
    put16(rom, kExitList + 4, kExitScript);
    TestMap map;
    map.stamps[1].collision = kAttrStep | 0x001F;
    map.stamps.push_back({0, 0, 0x001F});
    constexpr std::size_t kSide = kMapCells, kWallCol = 6, kExitRow = 5;
    constexpr int kRecordBase = 2 * kMapCells * kMapCells;
    for (std::size_t row = 0; row < kSide; ++row)
        map.cells[row * kSide + kWallCol] = row == kExitRow ? kRecordBase + 8 : kRecordBase + 16;
    const CollisionGrid grid = map.grid();
    constexpr bool kTalking = false;
    auto wram = fake_wram(80, 88, 125, 88, kTalking);
    write_u16(wram, script::kStepTriggerBytes, 6);
    write_u24(wram, script::kStepTriggerList, kExitList);
    const auto x = [&] { return read_u16(wram, kBoy + kX); };
    const auto y = [&] { return read_u16(wram, kBoy + kY); };
    FieldActors a(rom);
    bool exit = false;
    const auto walk = [&](std::uint16_t pad, int ticks) {
        for (int i = 0; i < ticks; ++i) {
            a.tick(wram, pad, grid);
            exit = exit || has_event(a, FieldEvent::Kind::Step, kExitScript);
        }
    };
    walk(kRight, 40);
    check(x() < 96 && !exit, "ordinary movement stops before the wall and its exit");
    a.set_walk_through_walls(true);
    walk(kRight, 40);
    check(x() > 137 && exit, "noclip passes through a wall and an NPC, and dispatches the exit trigger");
    for (int i = 0; i < 50 && x() > 100; ++i) walk(kLeft, 1);
    check(x() >= 96 && x() < 112, "noclip walks back into the wall");
    const auto embedded = x();
    a.set_walk_through_walls(false);
    a.resolve_walls(wram, grid);
    check(x() != embedded && y() == 88 && x() == 88, "disabling inside the wall picks the nearest free cell, got " +
                                                         std::to_string(x()) + ", " + std::to_string(y()));
    walk(kRight, 40);
    check(x() < 96, "wall collision comes back");

    a.set_walk_through_walls(true);
    walk(kLeft, 600);
    check(x() == 0, "left edge");
    walk(kUp, 600);
    check(y() == 0, "top edge");
    walk(kRight, 600);
    check(x() == 511, "right edge");
    walk(kDown, 600);
    check(y() == 511, "bottom edge");

    wram = fake_wram(160, 88, 300, 300, kTalking);
    write_u16(wram, kBoy + static_cast<std::size_t>(ActorWord::Next), script::kDogEntity);
    put_actor(wram, script::kDogEntity, 80, 88, kNpcRecord, 0x0104, 0);
    walk(0, 1);
    check(read_u16(wram, script::kDogEntity + kX) == 144, "dog rejoins beside the boy across the wall");
}

// Bildtakt $0F38 ($8FAF7B): genau ein Schritt je Durchlauf der Figurenschleife über $8F:B041 (0 -> 3 -> 1 -> 2 -> 0).
// Darauf baut die Prüfnaht des Ablaufs (game/flow.h, IntroSeam): der Titel steht um so viele Schritte weiter, wie er
// mehr Takte gerechnet hat als das Original (tests/test_e2e.cpp, check_title_phase).
EVERMORE_TEST(player_phase_one_step_per_pass) {
    const auto rom = fake_rom();
    FieldActors a(rom);
    auto wram = fake_wram(100, 100, 300, 300, false);
    const TestMap map;
    const CollisionGrid g = map.grid();
    constexpr std::size_t kPhase = 0x0F38;
    wram[kPhase] = 0;
    std::vector<int> seen;
    for (int i = 0; i < 8; ++i) {
        a.pass(wram, g);
        seen.push_back(wram[kPhase]);
    }
    check(seen == std::vector<int>{3, 1, 2, 0, 3, 1, 2, 0}, "ein Schritt je Durchlauf, Zyklus der Länge 4");
}

// HUD $8F8979: an und nicht gezeichnet -> zeichnen (einmal); fehlt der Hund ($2261 Bit 0), steht der Kasten des
// Jungen in der Mitte (Spalte 11, $0B29 = $0B wie in Prüfpunkt 70); aus -> Fläche leeren (einmal).
EVERMORE_TEST(hud_pass_layout) {
    std::vector<std::uint8_t> w(0x20000, 0);
    init_hud_boxes(w);
    write_u16(w, 0x0F40, 0x4E89);
    write_u16(w, 0x0F42, 0x4F37);
    check(hud_pass(w) == HudDraw::None, "HUD aus, nie gezeichnet: nichts");
    w[0x0B29] = 1;
    check(hud_pass(w) == HudDraw::Draw && hud_pass(w) == HudDraw::None, "an: einmal zeichnen");
    check(boy_hud(w).on && boy_hud(w).col == 3 && boy_hud(w).row == 25 && dog_hud(w).col == 19, "Seiten 3 und 19");
    w[0x2261] = 1;  // Hund ausgeblendet
    check(hud_pass(w) == HudDraw::Draw && w[0x0B29] == 0x0B && boy_hud(w).col == 11 && !dog_hud(w).on,
          "ohne Hund neu zeichnen, Junge in der Mitte, $0B29 = $0B");
    w[0x2261] = 0;
    check(hud_pass(w) == HudDraw::Draw && w[0x0B29] == 0x03 && boy_hud(w).col == 3, "Hund zurück: wieder an die Seite");
    w[0x0B29] &= 0xFE;
    check(hud_pass(w) == HudDraw::Clear && hud_pass(w) == HudDraw::None, "aus: einmal leeren");
}

// $8F8A55: five sounds, 18 passes apart, then silence until the HP change; nothing above 50 HP or a quarter.
EVERMORE_TEST(hud_warns_at_low_hp) {
    static constexpr std::size_t kHpOfBoy = script::kBoyEntity + 0x2A, kStats = 0x0A26, kMaxHp = kStats + 0x0F;
    std::vector<std::uint8_t> w(0x20000, 0);
    write_u16(w, 0x0F40, script::kBoyEntity);
    write_u16(w, script::kBoyEntity + 0x60, kStats);
    const auto sounds = [&w](int hp, int max_hp) {
        write_u16(w, kHpOfBoy, wrap16(hp));
        write_u16(w, kMaxHp, wrap16(max_hp));
        std::vector<int> passes;
        for (int pass = 1; pass <= 200; ++pass)
            if (low_hp_warning(w)) passes.push_back(pass);
        return passes;
    };
    const std::vector<int> five = {18, 36, 54, 72, 90};
    check(sounds(8, 30).empty() && sounds(51, 400).empty(), "8 of 30 HP and 51 of 400 HP: no warning");
    check(sounds(7, 30) == five, "7 of 30 HP: five sounds, 18 passes apart, then silence");
    check(sounds(7, 30).empty() && sounds(6, 30) == five, "again only after the HP changed");
    check(sounds(50, 200) == five, "50 of 200 HP: warning");
}

EVERMORE_TEST(player_talk_and_button) {
    const auto rom = fake_rom();
    const TestMap map;
    const CollisionGrid g = map.grid();
    // Ansprechen: Figur mit +$68 Bit 6 im Feld vor dem Jungen (rechts: x + 4 bis + 36, y - 16 bis + 16).
    FieldActors talk(rom);
    auto talk_wram = fake_wram(114, 100, 130, 100, true);
    talk.tick(talk_wram, kB, g);
    check(
        talk.events().size() == 1 && talk.events()[0].kind == FieldEvent::Kind::Talk && talk.events()[0].script == kNpc,
        "B vor der ansprechbaren Figur: Gespräch");
    // Knopfauslöser: Zelle darüber mit Bit 15, Punkt 16 Pixel vor dem Jungen in der Liste.
    FieldActors button(rom);
    auto button_wram = fake_wram(100, 100, 300, 300, false);
    button.tick(button_wram, kUp, g);  // Richtung oben
    button.tick(button_wram, 0, g);    // loslassen
    button.tick(button_wram, kB, g);
    check(has_event(button, FieldEvent::Kind::Button, kButtonScript), "B unter der Zelle mit Bit 15: Auslöser $1234");
    button.tick(button_wram, kB, g);
    check(button.events().empty(), "gehaltenes B löst nicht erneut aus ($0104 abgeholt)");
}

// Das C-Flag aus $8FCD1D geht in den Zufall der Ruheanimation ($8FCE40): je Weg ein Fall, die Wartezeit läuft in
// diesem Bild ab ($1466 = 1). Erwartet wird $1468 aus zwei Würfen, dem ersten mit C = 1 ($8FB23E).
EVERMORE_TEST(player_idle_pick_takes_carry) {
    const auto rom = fake_rom();
    const TestMap map;
    const CollisionGrid g = map.grid();
    struct Way {
        const char* what;
        bool charging, press;
        std::uint16_t charge_max, facing, triggers;
        int x, y;
        bool carry;
    };
    const Way ways[] = {
        {"nur stehen", false, false, 0x400, 4, 6, 200, 200, false},
        {"laden, Höchstwert erreicht ($8FCD46)", true, false, 0x400, 4, 6, 200, 200, true},
        {"laden, unter dem Höchstwert", true, false, 0x500, 4, 6, 200, 200, false},
        {"B gesperrt, Blick nach oben ($8FC30E)", false, true, 0x400, 0, 6, 200, 200, true},
        {"B gesperrt, Blick nach rechts", false, true, 0x400, 4, 6, 200, 200, false},
        {"Knopfzelle ohne Auslöser ($8FACFD)", false, true, 0x400, 0, 0, 100, 100, true},
        {"Knopfzelle mit Auslöser ($8CD2FD)", false, true, 0x400, 0, 6, 100, 100, false},
    };
    for (const Way& way : ways) {
        FieldActors a(rom);
        auto wram = fake_wram(way.x, way.y, 300, 300, false);
        set16(wram, 0x1462, kStandEntry);
        set16(wram, 0x1464, kStandEntry);
        set16(wram, 0x1466, 1);
        for (std::uint16_t i = 0; i < 4; ++i)
            set16(wram, 0x0133u + 2u * i, static_cast<std::uint16_t>(0x1234 + 0x4321 * i));
        set16(wram, 0x0A52, way.charge_max);
        set16(wram, 0x0A54, 10);
        set16(wram, kBoy + 0x22u, way.facing);
        set16(wram, kBoy + 0x62u, static_cast<std::uint16_t>((way.y >> 4) << 8 | (way.x >> 4)));  // Zelle der Figur
        set16(wram, 0x1069, way.triggers);
        if (way.charging) {
            set16(wram, kBoy + 0x12u, 0x0800);
            set16(wram, 0x0EC8, kB);  // B schon gehalten, kein neuer Druck
        }
        const auto pick = [&](bool carry) {
            auto copy = wram;
            bool c = true;
            script::random_step(copy, c);
            c = carry;
            return static_cast<std::uint16_t>((script::random_step(copy, c) | 0xFFF0) + 1);
        };
        const std::uint16_t want = pick(way.carry), other = pick(!way.carry);
        a.tick(wram, way.charging || way.press ? kB : 0, g);
        check(want != other && read_u16(wram, 0x1468) == want, way.what);
    }
}

namespace {

struct Recorder : AnimHost {
    int stops = 0, steps = 0, last = 0;
    void step(ActorBlock&, std::int8_t operand) override {
        ++steps;
        // NOLINTNEXTLINE(bugprone-signed-char-misuse): der Operand ist vorzeichenbehaftet.
        last = operand;
    }
    void stop(ActorBlock&) override { ++stops; }
    std::uint16_t random(bool) override { return 0; }
};

}  // namespace

EVERMORE_TEST(player_anim_motion) {
    // $41 und $42 gehen an den Handler; ohne Handler meldet der Takt sie in outside.
    const auto rom = fake_rom();
    const SpriteRom reader(rom);
    ActorBlock b;
    b.start_script(kTestScript);
    Recorder r;
    const AnimTick t = anim_tick(reader, b, kBoy, &r);
    check(t.complete && t.outside.empty() && r.stops == 1 && r.steps == 1 && r.last == -6,
          "Handler: einmal stoppen, einmal Schritt -6");
    ActorBlock c;
    c.start_script(kTestScript);
    const AnimTick u = anim_tick(reader, c, kBoy);
    check(u.complete && u.outside == "41 42 ", "ohne Handler: $41 und $42 in outside");
}

EVERMORE_TEST(player_anim_effects) {
    // $2E wirkt nur mit einem ganzen Takt und bleibt außerhalb des Durchlaufs stehen, bis ihn jemand abholt.
    const auto rom = fake_rom();
    const TestMap map;
    const CollisionGrid g = map.grid();
    FieldActors a(rom);
    auto wram = fake_wram(100, 100, 300, 300, false);
    const auto play = [&](std::uint32_t script) {
        ActorBlock b;
        std::copy_n(wram.begin() + kNpc, ActorBlock::kSize, b.bytes.begin());
        b.start_script(script);
        std::copy_n(b.bytes.begin(), ActorBlock::kSize, wram.begin() + kNpc);
        a.animate(wram, g, kNpc);
    };
    play(kBrokenScript);
    check(a.take_sounds().empty() && a.unsupported() == 1, "verworfener Takt: kein Klang");
    play(kSoundScript);
    play(kSoundScript);
    check(a.take_sounds() == std::vector<AnimSound>{{kSoundCommand}, {kSoundCommand}}, "zwei Klänge außerhalb");
    check(a.take_sounds().empty(), "abgeholt ist abgeholt");
}

EVERMORE_TEST(report_player_recovers_from_unknown_attack_opcode) {
    constexpr std::uint16_t kAttackEntry = 0x2008;
    auto rom = fake_rom();
    put16(rom, 0xC40000 | kAttackEntry, wrap16(static_cast<int>(kBrokenScript)));
    put16(rom, (0xC40000 | kAttackEntry) + 2, static_cast<std::uint16_t>(kBrokenScript >> 16));
    put(rom, kBrokenScript, {0xA1, 0x2E, 0x00, 0xFF});
    FieldActors actors(rom);
    auto wram = fake_wram(100, 100, 300, 300);
    set16(wram, 0x23BF, 0);
    set16(wram, kBoyRecord + 0x3A, kAttackEntry);
    const TestMap map;
    const auto grid = map.grid();

    actors.tick(wram, kB, grid);
    check((read_u16(wram, kBoyState) & kActionLock) != 0, "attack starts and holds input");
    set16(wram, kBoy + static_cast<unsigned>(ActorWord::ScriptCall), script::kSlotBase);
    set16(wram, kBoy + static_cast<unsigned>(ActorWord::ScriptArg), 2);
    for (int tick = 0; tick < 16; ++tick) actors.tick(wram, kRight, grid);

    check((read_u16(wram, kBoyState) & kActionLock) == 0, "the failed animation releases input");
    check(read_u16(wram, kBoy + static_cast<unsigned>(ActorWord::X)) > 100, "right moves the boy again");
    check(actors.unsupported() == 1 && actors.last_unsupported().find("$7F") != std::string::npos,
          "the unknown opcode is reported");
    check(actors.take_sounds().empty(), "the failed tick leaves no queued sound");
    check(read_u16(wram, script::kSlotBase + script::kSlotEvents) == 2, "waiting script receives the release event");
}

namespace {

constexpr auto kBoyFacing = kBoy + static_cast<unsigned>(ActorWord::Facing);
constexpr auto kBoyCharge = kBoy + static_cast<unsigned>(ActorWord::Charge);

struct WeaponAttack {
    std::uint16_t weapon;
    std::uint16_t facing;
    std::uint16_t charge;
};

int check_weapon_attack(Bytes rom, const CollisionGrid& grid, const WeaponAttack& attack) {
    ActorEngine engine(rom);
    script::Vm vm(rom);
    vm.mem = fake_wram(200, 200, 300, 300);
    vm.w16(0x3DDF, kBoy);
    equip_test_weapon(vm, engine, attack.weapon);
    vm.w16(kBoyFacing, attack.facing);
    vm.w16(kBoyCharge, attack.charge);
    auto& actors = engine.figure_pass();

    const auto context =
        evermore::format("weapon ${:02X}, facing {}, charge ${:03X}", attack.weapon, attack.facing, attack.charge);
    const bool release_charge = attack.charge > 0x400;
    if (release_charge) {
        vm.w16(kBoyFlags, 0x0800);
        vm.w16(0x0EC8, kB);
    }
    actors.tick(vm.mem, release_charge ? 0 : kB, grid);
    check((vm.r16(kBoyState) & kActionLock) != 0, context + " starts the attack");
    finish_attack(actors, vm, grid);
    check((vm.r16(kBoyState) & kActionLock) == 0, context + " releases control");

    int field_trigger_cases = 0;
    for (const auto& gap : actors.gaps()) {
        const bool field_trigger = gap == "Animation mit fremder Wirkung: 5B ";
        check(field_trigger, context + ": " + gap);
        if (field_trigger) ++field_trigger_cases;
    }
    return field_trigger_cases;
}

void check_spiders_claw_target(std::vector<std::uint8_t>& rom) {
    // Both an attack target and a strikeable button trigger in front of the boy.
    put(rom, kButtonList, {5, 6, 6, 7});
    put16(rom, kButtonList + 4, kButtonScript);
    TestMap target_map;
    target_map.stamps[1].collision = 0x8910;
    const auto target_grid = target_map.grid();
    ActorEngine engine(rom);
    script::Vm vm(rom);
    vm.mem = fake_wram(100, 100, 100, 74);
    vm.w16(kBoy + static_cast<unsigned>(ActorWord::CellPos), 0x0606);
    vm.w16(kNpc + static_cast<unsigned>(ActorWord::State), 0x0101);
    vm.w16(kNpcRecord + 0x0D, 24);
    vm.w16(kBoyFacing, 0);
    constexpr std::uint16_t kSpidersClaw = 0x0A;
    equip_test_weapon(vm, engine, kSpidersClaw);
    auto& actors = engine.figure_pass();
    actors.tick(vm.mem, kB, target_grid);
    check(has_event(actors, FieldEvent::Kind::Button, kButtonScript), "the strikeable cell still starts its script");
    finish_attack(actors, vm, target_grid);
    check(vm.r16(kNpc + static_cast<unsigned>(ActorWord::Timer)) == kBoy, "the axe reaches the target hit roll");
    check((vm.r16(kBoyState) & kActionLock) == 0, "the axe releases control after the hit attempt");
}

}  // namespace

EVERMORE_TEST_DATA(player_weapon_attacks_release_control) {
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return evermore::test::skip("Europe ROM unavailable");
    constexpr std::uint16_t kCharges[] = {0, 0x400, 0x800, 0xC00};
    const TestMap map;
    const auto grid = map.grid();
    int field_trigger_cases = 0;
    for (std::uint16_t weapon = 2; weapon <= kBazooka; weapon += 2)
        for (std::uint16_t facing = 0; facing < 16; facing += 4)
            for (const std::uint16_t charge : kCharges)
                field_trigger_cases += check_weapon_attack(rom, grid, {weapon, facing, charge});
    check(field_trigger_cases == 128, "the field trigger is reported in 128 attack variants");
    check_spiders_claw_target(rom);
}
