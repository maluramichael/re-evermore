// Was Siegesskript, Fluchtkapsel und Dschungel neu brauchen, ohne Spieldaten: Skriptbefehle $17, $5D, $81 und $99,
// die Kamera auf der gesteuerten Figur, die Animationsbefehle $3B und $40 und die Tasten des
// Knopfwartens ($0104). Den Ablauf selbst prüft tests/test_playthrough.cpp mit den Daten.
#include <cstdint>
#include <initializer_list>
#include <vector>

#include "check.h"
#include "scene/pad.h"
#include "script/host.h"
#include "script/main_loop.h"
#include "script/memory.h"
#include "script/ops.h"
#include "script/text_box.h"
#include "script/vm.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"

using namespace evermore;
using namespace evermore::script;
using evermore::test::check;

namespace {

std::vector<std::uint8_t> rom_with(std::uint32_t snes, std::initializer_list<std::uint8_t> code) {
    std::vector<std::uint8_t> rom(0x300000, 0);
    std::uint32_t at = snes & 0x3FFFFF;
    for (const std::uint8_t b : code) rom[at++] = b;
    return rom;
}

struct Recorder : ScriptHost {
    std::vector<std::array<int, 3>> objects;
    int flights = 0;
    void set_object(int index, std::uint16_t target, bool immediate) override {
        objects.push_back({index, target, immediate ? 1 : 0});
    }
    void mode7_flight() override { ++flights; }
};

}  // namespace

EVERMORE_TEST(escape_script_ops) {
    // SET_WORD_FAST $2258 + 4 = $0001; UNLOAD_OBJ_IF Objekt 5, Flag 0 (steht) und 1 (steht nicht); HIDE_TEXT;
    // MODE7_MAP 4, 1, 2, 3, 5, $40; END.
    auto rom = rom_with(0x938000, {0x17, 0x04, 0x00, 0x01, 0x00,  //
                                   0x5D, 0xB5, 0x20, 0x00,        //
                                   0x5D, 0xB5, 0x21, 0x00,        //
                                   0x81,                          //
                                   0x99, 0xB4, 0xB1, 0xB2, 0xB3, 0xB5, 0x82, 0x40, 0x00});
    for (unsigned bit = 0; bit < 8; ++bit)  // $80:A87E: Bitmasken, die $5D liest
        rom[(kBitMask & 0x3FFFFF) + bit] = static_cast<std::uint8_t>(1u << bit);
    Vm vm(rom);
    Recorder host;
    install_common_ops(vm, host);
    // Die Flags $20 und $21 sind Bit 0 und 1 von $2258 + 4, dem Wort, das SET_WORD_FAST gerade geschrieben hat.
    vm.mem[kBrightness] = 0x0F;
    vm.spawn(0);
    vm.tick();
    check(vm.error.empty(), "kein Halt: " + vm.error);
    check(vm.r16(kVarsA + 4) == 1, "$17 schreibt das Wort");
    check(host.objects.size() == 2 && host.objects[0] == std::array<int, 3>{5, 0x7F, 0} &&
              host.objects[1] == std::array<int, 3>{5, 0, 0},
          "$5D: Ziel $7F mit Flag, sonst 0, bei sichtbarem Bild nicht sofort");
    check((vm.r16(kMessageTimer) & 0x8000) != 0, "$81 hält die Meldungen an");
    check(host.flights == 1 && vm.r16(0x0E72) == 4 && vm.mem[0x0E76] == 1 && vm.mem[0x0E79] == 5 &&
              vm.r16(0x0E7A) == 0x4000,
          "$99 legt die Argumente ab und ruft den Flug");
}

EVERMORE_TEST(escape_camera_on_figure) {
    const std::vector<std::uint8_t> rom(0x1000, 0);
    Vm vm(rom);
    set_map_bounds(vm, {0, 0, 1024, 1280});
    vm.w16(kCamTargetX, 0xFFFF);
    vm.w16(kCamTargetY, 0xFFFF);
    vm.w16(kPlayer, kBoyEntity);
    vm.w16(kBoyEntity + kEntityX, 536);
    vm.w16(kBoyEntity + kEntityY, 1176);
    place_camera(vm);
    check(vm.r16(kScrollX) == 408 && vm.r16(kScrollY) == 1056, "$9094B0: die Figur in der Mitte");
    vm.w16(kBoyEntity + kEntityX, 40);
    vm.w16(kBoyEntity + kEntityY, 1270);
    place_camera(vm);
    check(vm.r16(kScrollX) == 0 && vm.r16(kScrollY) == 1280 - 224, "am Rand begrenzt");
}

EVERMORE_TEST(escape_anim_jump_and_sound_params) {
    // $40 $1234, $3B nach $8010, dort Warten 1 als letzter Opcode.
    auto rom = rom_with(0xC08000, {0x40, 0x34, 0x12, 0x3B, 0x10, 0x80});
    rom[(0xC08010 & 0x3FFFFF)] = 0x81;
    struct Host : AnimHost {
        std::vector<std::uint16_t> params;
        void step(ActorBlock&, std::int8_t) override {}
        void stop(ActorBlock&) override {}
        std::uint16_t random(bool) override { return 0; }
        bool sound_params(std::uint16_t value) override {
            params.push_back(value);
            return true;
        }
    } host;
    const SpriteRom reader(rom);
    ActorBlock b;
    b.start_script(0xC08000);
    const AnimTick t = anim_tick(reader, b, kBoyEntity, &host);
    check(t.complete && host.params == std::vector<std::uint16_t>{0x1234}, "$40 gibt das Wort als Klangparameter");
    check(static_cast<std::uint16_t>(b.script()) == 0x8011, "$3B springt, der Takt endet am Ziel");
}

EVERMORE_TEST(escape_anim_leap) {
    // $45 $0030, dann Warten 1 als letzter Opcode. Ohne ihn fror der springende Raptor auf Karte 92 ein.
    const auto rom = rom_with(0xC08000, {0x45, 0x30, 0x00, 0x81});
    const SpriteRom reader(rom);
    ActorBlock low;
    low.start_script(0xC08000);
    check(anim_tick(reader, low, kBoyEntity).complete && low.get(ActorWord::Height2) == 0x30, "$45: Absprung");
    ActorBlock high;
    high.start_script(0xC08000);
    high.set(ActorWord::Height, 0x640);
    check(anim_tick(reader, high, kBoyEntity).complete && high.get(ActorWord::Height2) == 0, "$45: Decke $0640");
}

EVERMORE_TEST(escape_button_wait_takes_only_new_presses) {
    std::vector<std::uint8_t> wram(kWramSize, 0);
    const auto b = static_cast<std::uint16_t>(Pad::B);
    const auto nmi = [&wram](std::uint16_t held) { store_pad_latch(wram, read_pad_latch(wram, held)); };
    nmi(b);
    check(take_buttons(wram, b) == b, "eine gedrückte Taste liegt nach dem NMI an");
    nmi(b);
    check(take_buttons(wram, b) == 0, "gehalten zählt sie nicht noch einmal");
    nmi(0);
    nmi(b);
    nmi(b);  // zweite Abfrage im selben Bild (Figurenschleife, Ringmenü) ändert nichts
    check(take_buttons(wram, b) == b, "losgelassen und neu gedrückt zählt sie");
}
