// Script commands that make, move, hurt and free figures (scene/actors), on a small map without the game.
#include <cstdint>
#include <string>
#include <vector>

#include "check.h"
#include "mini_rom.h"
#include "scene/actors.h"
#include "script/memory.h"
#include "script/vm.h"
#include "sprite/actor_word.h"

using namespace evermore;
using namespace evermore::script;
using evermore::test::check;
using evermore::test::MiniRom;

namespace {
using actors::w;
// Mini-Karte 4x4 Zellen, alle auf einem Stempel mit Kollisionswort $0010 (Ebene $10), und ein Figurentyp bei $8E:1000:
// +$05 Zustand $0020 (sofort sichtbar), +$0F = 1, +$32 = Animationseintrag $0100 ($C4:0100: Zeiger $1234, Bank $C9).
struct FigureWorld {
    MiniRom rom;
    std::vector<std::uint16_t> cells = std::vector<std::uint16_t>(16, 32);
    std::vector<Stamp> stamps{Stamp{0, 0, 0x0010}};
    FigureWorld() {
        rom.put(0x8EC000 + 0x05, {0x20, 0x00});
        rom.put(0x8EC000 + 0x0F, {0x01, 0x00});
        rom.put(0x8EC000 + 0x32, {0x00, 0x01});
        rom.put(0xC40100, {0x34, 0x12, 0xC9, 0x00});
        rom.put(0xC442D2 + 4, {0x00, 0x02});          // SET_SPRITE-Aktion 4 -> Eintrag $0200
        rom.put(0xC40200, {0x78, 0x56, 0xCA, 0x00});  // Zeiger $5678, Bank $CA
    }
    // Engine mit der Mini-Karte, Listen wie nach dem Kartenlader ($8FB1DA).
    void attach(ActorEngine& engine, Vm& vm) {
        engine.grid = [this] { return CollisionGrid{4, 4, cells, stamps, 32}; };
        engine.reset_map(vm);
    }
};
}  // namespace

EVERMORE_TEST(script_figure_create) {
    FigureWorld world;
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    const std::uint16_t f = engine.create(vm, 0xC000, 24, 40);
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check(f == actors::kNpcFirst && vm.r16(actors::kFree) == actors::kNpcFirst + actors::kNpcSize,
          "erster freier Block");
    check(
        vm.r16(actors::kChain) == f && vm.r16(f + w(ActorWord::Next)) == actors::kDog && vm.r16(actors::kWaiting) == 0,
        "vorn in der Zeichenkette, die wartende Liste bleibt leer");
    check(vm.r16(f + w(ActorWord::Stats)) == 0xC000 && vm.r16(f + w(ActorWord::X)) == 24 &&
              vm.r16(f + w(ActorWord::Y)) == 40,
          "Typ und Lage");
    check(vm.r16(f + w(ActorWord::Level)) == 0x10 && vm.r16(f + w(ActorWord::CellAttr)) == 0x0010,
          "Ebene aus der Zelle");
    check(vm.r16(f + w(ActorWord::CellPos)) == 0x0201 && vm.r16(f + w(ActorWord::Cell)) == 18, "Zelle (1, 2)");
    check(vm.r16(f + w(ActorWord::State)) == 0x0120, "Zustand: $0200 | Typ $0020, dann Bits 8/9 getauscht");
    check(vm.r16(f + 0x00u) == 0x1234 && vm.mem[f + 2] == 0xC9 && vm.mem[f + 5] == 1, "Animationsskript gestartet");
    check(vm.r16(f + w(ActorWord::Attributes)) == 8 && vm.r16(f + w(ActorWord::Palette)) == 0x0808,
          "ohne eigene Palette");
    check(vm.r16(actors::kLastNpc) == f && engine.take_uploads().empty(), "$0341, keine Palette verlangt");
}

// Typsätze unter $2000 liegen in Bank $8E im WRAM-Spiegel (Junge $0A26, Hund $0A70): Felder kommen aus dem Speicher
// der VM, nicht aus der ROM.
EVERMORE_TEST(script_figure_create_wram_record) {
    FigureWorld world;
    constexpr std::uint16_t kRec = 0x1000;
    world.rom.put(0x8E0000 + kRec + 0x0F, {0x55, 0x00});  // dieselbe Adresse in der ROM: darf nicht gelesen werden
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    vm.w16(kRec + 0x05, 0x0020);
    vm.w16(kRec + 0x0F, 0x0007);
    vm.w16(kRec + 0x32, 0x0100);
    const std::uint16_t f = engine.create(vm, kRec, 24, 40);
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check(vm.r16(f + w(ActorWord::Hp)) == 7, "+$2A aus dem WRAM-Satz (+$0F)");
    check(vm.r16(f + w(ActorWord::State)) == 0x0120, "Zustand aus dem WRAM-Satz (+$05)");
    check(vm.r16(f + 0x00u) == 0x1234 && vm.mem[f + 2] == 0xC9, "Animation aus dem WRAM-Satz (+$32)");
}

EVERMORE_TEST(script_set_sprite) {
    FigureWorld world;
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    const std::uint16_t f = engine.create(vm, 0xC000, 24, 40);
    engine.set_sprite(vm, f, 4, 2);
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check((vm.r16(f + w(ActorWord::Flags)) & 0x0300) == 0x0200 && (vm.r16(f + w(ActorWord::State)) & 0x0040),
          "Art 2: +$12 Bit 9");
    check(vm.r16(f + 0x00u) == 0x5678 && vm.mem[f + 2] == 0xCA, "Animationseintrag der Aktion");
    vm.w16(f + 0x00u, 0x1111);
    engine.set_sprite(vm, f, 4, 0);
    check(vm.r16(f + 0x00u) == 0x1111, "läuft das Skript schon, startet es nicht neu");
    engine.set_sprite(vm, f, 4, 3);
    check(!vm.error.empty(), "unbekannte Art hält die VM an");
}

EVERMORE_TEST(script_figure_ops) {
    FigureWorld world;
    // TP_ENT_BYTE $3DE5 nach (3, 5) Kacheln; SET_NPC_SCRIPT NPC 1 und NPC 2 (erstes Wort 0); $2258 = 1; END
    world.rom.put(0x938000, {0x42, 0x84, 0xE5, 0x3D, 0x03, 0x05,  //
                             0x3F, 0xB1, 0x40, 0x00, 0x2B, 0x17,  //
                             0x3F, 0xB2, 0x00, 0x00, 0x99, 0x99,  //
                             0x18, 0x00, 0x00, 0xB1, 0x00});
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    engine.create(vm, 0xC000, 0, 0);
    install_actor_ops(vm, engine);
    vm.w16(0x23DB, 0xFFFF);
    vm.spawn(0);
    vm.tick();
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check(vm.r16(actors::kNpcFirst + w(ActorWord::X)) == 24 && vm.r16(actors::kNpcFirst + w(ActorWord::Y)) == 40,
          "TP_ENT_BYTE: Kacheln mal 8");
    check(vm.r16(0x0EA4) == 0x0040 && vm.r16(0x0EAE) == 0x172B, "SET_NPC_SCRIPT NPC 1");
    check(vm.r16(0x0EA6) == 0 && vm.r16(0x0EB0) == 0xFFFF, "SET_NPC_SCRIPT NPC 2: erstes Wort 0 -> $FFFF");
    check(vm.r16(kVarsA) == 1, "danach geht es hinter beiden Wörtern weiter");
}

// $9B and $9C take one hold off a figure; only $9B frees it when none is left.
EVERMORE_TEST(script_drop_hold) {
    FigureWorld world;
    world.rom.put(0x938000, {0x9C, 0x84, 0xE5, 0x3D, 0x00});
    world.rom.put(0x938100, {0x9B, 0x84, 0xE5, 0x3D, 0x00});
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    const std::uint16_t f = engine.create(vm, 0xC000, 24, 40);
    install_actor_ops(vm, engine);
    vm.w16(f + w(ActorWord::Refs), 2);
    const std::uint16_t free = vm.r16(actors::kFree);
    for (const std::uint16_t left : {std::uint16_t{1}, std::uint16_t{0}}) {
        vm.spawn(0);
        vm.tick();
        check(vm.error.empty(), "no error: " + vm.error);
        check(vm.r16(f + w(ActorWord::Refs)) == left, "one hold less");
        check(vm.r16(actors::kChain) == f && vm.r16(actors::kFree) == free, "the figure stays");
    }
    vm.w16(f + w(ActorWord::Refs), 1);
    vm.spawn(0x100);
    vm.tick();
    check(vm.error.empty() && vm.r16(actors::kChain) != f && vm.r16(actors::kWaiting) == 0,
          "$9B frees it with the last hold");
}

// $92: damage waits on the figure for its next pass. $23D5: no reaction, $23D7: the defence counts.
EVERMORE_TEST(script_damage) {
    FigureWorld world;
    constexpr std::uint16_t kRec = 0x1000, kNoReaction = 0x23D5, kCountDefense = 0x23D7;
    world.rom.put(0x938000, {0x92, 0x84, 0xE5, 0x3D, 0x84, 0xD0, 0x07, 0x00});  // 2000 HP to $3DE5
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    vm.w16(kRec + 0x05, 0x0020);
    vm.w16(kRec + 0x0F, 50);
    vm.w16(kRec + 0x1B, 40);  // defence
    vm.w16(kRec + 0x32, 0x0100);
    const std::uint16_t f = engine.create(vm, kRec, 24, 40);
    install_actor_ops(vm, engine);
    const auto field = [&](ActorWord word) { return vm.r16(f + w(word)); };
    const auto run = [&] {
        vm.w16(f + w(ActorWord::Flags), 0);
        vm.w16(f + w(ActorWord::Field76), 5);
        vm.spawn(0);
        vm.tick();
        check(vm.error.empty(), "no error: " + vm.error);
    };
    run();
    check(field(ActorWord::Field76) == 2005 && field(ActorWord::Flags) == 0x0038,
          "added to what is pending, without a limit, with number and reaction, no pass of delay");
    check(field(ActorWord::Hp) == 50, "HP fall in the next pass");

    vm.w16(kNoReaction, 1);
    vm.w16(kCountDefense, 1);
    run();
    check(field(ActorWord::Field76) == 2005 && field(ActorWord::Flags) == 0x0018, "$23D5: no reaction, full damage");
    check(vm.r16(kNoReaction) == 0 && vm.r16(kCountDefense) == 1, "$23D5 is used up, $23D7 not");

    run();  // 2000 - 40 / 4 = 1990, a roll between three and five quarters of it
    const int rolled = field(ActorWord::Field76) - 5;
    check(rolled >= 1990 * 3 / 4 && rolled <= 1990 * 5 / 4 && rolled != 2000, "$23D7: rolled against the defence");
    check(vm.r16(kCountDefense) == 0 && field(ActorWord::Flags) == 0x0038, "$23D7 is used up");

    vm.w16(kNoReaction, 1);
    vm.w16(kCountDefense, 1);
    vm.w16(f + w(ActorWord::State), field(ActorWord::State) | 0x1000);
    run();
    check(field(ActorWord::Field76) == 5 && field(ActorWord::Flags) == 0, "+$10 bit 12: no damage from scripts");
    vm.w16(f + w(ActorWord::State), field(ActorWord::State) & 0xEFFF);
    vm.w16(f + w(ActorWord::Hp), 0);
    run();
    check(field(ActorWord::Field76) == 5 && field(ActorWord::Flags) == 0, "nothing for a figure without HP");
    check(vm.r16(kNoReaction) == 0 && vm.r16(kCountDefense) == 1, "$23D5 is used up all the same, $23D7 not");
}

// $93: damage without number and reaction, whatever the state of the figure and the switches of $92 say.
EVERMORE_TEST(script_damage_unseen) {
    FigureWorld world;
    constexpr std::uint16_t kRec = 0x1000, kNoReaction = 0x23D5, kCountDefense = 0x23D7;
    world.rom.put(0x938000, {0x93, 0x84, 0xE5, 0x3D, 0x84, 0x98, 0x3A, 0x00});  // 15000 HP to $3DE5
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    vm.w16(kRec + 0x05, 0x0020);
    vm.w16(kRec + 0x0F, 50);
    vm.w16(kRec + 0x32, 0x0100);
    const std::uint16_t f = engine.create(vm, kRec, 24, 40);
    install_actor_ops(vm, engine);
    const auto field = [&](ActorWord word) { return vm.r16(f + w(word)); };
    const auto run = [&] {
        vm.w16(f + w(ActorWord::Flags), 0);
        vm.w16(f + w(ActorWord::Field76), 5);
        vm.spawn(0);
        vm.tick();
        check(vm.error.empty(), "no error: " + vm.error);
    };
    vm.w16(kNoReaction, 1);
    vm.w16(kCountDefense, 1);
    vm.w16(f + w(ActorWord::State), field(ActorWord::State) | 0x1000);
    run();
    check(field(ActorWord::Field76) == 15005 && field(ActorWord::Flags) == 0x0008, "pending, no number, no reaction");
    check(vm.r16(kNoReaction) == 1 && vm.r16(kCountDefense) == 1, "the switches of $92 stay");
    vm.w16(f + w(ActorWord::Hp), 0);
    run();
    check(field(ActorWord::Field76) == 5 && field(ActorWord::Flags) == 0, "nothing for a figure without HP");
}

// $B9: a push with the collision test, the result is in $23E3.
EVERMORE_TEST(script_push) {
    FigureWorld world;
    world.stamps.push_back(Stamp{0, 0, 0x0020});                                            // another level
    world.cells[2 * 4 + 3] = 40;                                                            // cell (3, 2)
    world.rom.put(0x938000, {0xB9, 0x84, 0xE5, 0x3D, 0x82, 0x04, 0x84, 0xFE, 0xFF, 0x00});  // 4, -2
    world.rom.put(0x938100, {0xB9, 0x84, 0xE5, 0x3D, 0x82, 0x18, 0xB0, 0x00});              // 24, 0
    world.rom.put(0x938200, {0xB9, 0x84, 0xE5, 0x3D, 0xB0, 0xB0, 0x00});                    // 0, 0
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    const std::uint16_t f = engine.create(vm, 0xC000, 24, 40);
    install_actor_ops(vm, engine);
    vm.w16(kMoveBounds + 4u, 64);
    vm.w16(kMoveBounds + 6u, 64);
    const auto field = [&](ActorWord word) { return vm.r16(f + w(word)); };
    const auto run = [&](std::uint32_t script, std::uint16_t result, int x, int y, const std::string& what) {
        vm.w16(0x23E3, 0x5555);
        vm.spawn(script);
        vm.tick();
        check(vm.error.empty(), "no error: " + vm.error);
        check(vm.r16(0x23E3) == result && field(ActorWord::X) == x && field(ActorWord::Y) == y, what);
    };
    constexpr std::uint16_t kNoCollision = 0x0800, kFixed = 0x0008;
    vm.w16(f + w(ActorWord::State), field(ActorWord::State) | kNoCollision);
    run(0, 1, 28, 38, "free: the figure moves");
    check((field(ActorWord::State) & kNoCollision) == 0, "+$10 bit 11 is off, the push asks for collisions");
    run(0x100, 0, 28, 38, "blocked by another level: it stays");
    vm.w16(f + w(ActorWord::State), field(ActorWord::State) | kFixed);
    run(0, 0, 28, 38, "+$10 bit 3: scripts do not move it");
    run(0x200, 1, 28, 38, "no way at all is always free");
}
