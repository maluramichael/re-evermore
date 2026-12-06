// Teile des Ablauftests (tests/test_e2e.cpp), die ohne Spieldaten prüfbar sind: die Übergabe zwischen den Szenen, die
// Figurenkette und die Uhr der Karte.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "check.h"
#include "game/field_stage.h"
#include "game/scene_carry.h"
#include "sprite/actor.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;

// Übergabe ohne Spieldaten (game/scene_carry.h): der Name landet im Puffer des Jungen bzw. Hundes mit 0 dahinter, der
// Rest bleibt; ohne Übergabe bleibt es bei keiner. Bank $7F und Streaming-Puffer gehen getrennt weiter und lassen sich
// verlustfrei in ein WRAM-Abbild schreiben und zurücklesen (FieldStage::after_script).
EVERMORE_TEST(e2e_scene_carry) {
    auto in = std::make_shared<SceneCarry>();
    in->memory.assign(0x20000, 0xAA);
    const std::vector<std::uint8_t> boy = {'B', 'o', 'y'};
    const auto named = carry_with_name(in, false, boy);
    const auto& m = named->memory;
    check(m[0x2210] == 'B' && m[0x2211] == 'o' && m[0x2212] == 'y' && m[0x2213] == 0 && m[0x2214] == 0xAA &&
              m[0x220F] == 0xAA && m[0x2234] == 0xAA,
          "Name des Jungen ab $2210 mit 0 dahinter, Nachbarn unverändert");
    const std::vector<std::uint8_t> long_name(40, 'x');
    const auto dog = carry_with_name(in, true, long_name);
    check(dog->memory[0x2234] == 'x' && dog->memory[0x2234 + 0x23] == 0 && dog->memory[0x2234 + 0x24] == 0xAA,
          "zu langer Name des Hundes ab $2234 auf den Puffer gekürzt");
    check(in->memory[0x2210] == 0xAA, "die Übergabe davor bleibt unverändert");
    check(carry_with_name(nullptr, false, boy) == nullptr, "ohne Übergabe keine");
    FieldCarry field;
    field.bank7f.assign(0x10000, 0x5C);
    field.row_buffer[1][3] = 0x1234;
    field.col_buffer[0][31] = 0xBEEF;
    std::vector<std::uint8_t> w(0x20000, 0xAA);
    carry_to_wram(field, w);
    check(w[0x10000] == 0x5C && w[0x1FFFF] == 0x5C && w[0x09BA + 6] == 0x34 && w[0x09BA + 7] == 0x12 &&
              w[0x08FA + 62] == 0xEF && w[0x08FA + 63] == 0xBE && w[0x2210] == 0xAA,
          "Bank $7F, Zeilen- und Spaltenpuffer ($09BA, $08FA) an ihren Stellen, sonst nichts");
    const FieldCarry back = carry_from_wram(w);
    check(back.bank7f == field.bank7f && back.row_buffer == field.row_buffer && back.col_buffer == field.col_buffer,
          "carry_from_wram liest zurück, was carry_to_wram schreibt");
}

// Übergabe im Spieltakt wirft nicht (sprite/actor.h): eine Figurenkette im Kreis oder außerhalb des WRAM erkennt
// actor_chain_valid, bevor die Kartenszene den Stand wie einen Abzug liest.
EVERMORE_TEST(e2e_actor_chain_valid) {
    std::vector<std::uint8_t> w(0x20000, 0);
    check(actor_chain_valid(w), "leere Kette");
    const auto put = [&w](std::size_t at, std::uint16_t v) {
        w[at] = static_cast<std::uint8_t>(v);
        w[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    constexpr std::size_t kHead = 0x3DDF, kNext = 0x5E;
    put(kHead, 0x4E89);
    put(0x4E89 + kNext, 0x4F37);
    check(actor_chain_valid(w), "Junge und Hund");
    put(0x4F37 + kNext, 0x4E89);
    check(!actor_chain_valid(w), "Kette im Kreis");
    put(0x4F37 + kNext, 0xFFF0);
    put(0xFFF0 + kNext, 0);
    check(actor_chain_valid(w), "Figur am Ende von Bank $7E liegt noch im WRAM");
    check(!actor_chain_valid(std::vector<std::uint8_t>(0x100, 0)), "zu kurzer Speicher");
}

// Uhr der Karte (tests/support.h, PassClock::frame_of): Bild, in dem ein Durchlauf begonnen hat; verlorene Takte sind
// Lücken zwischen den Bildern, vor und nach dem Mitschnitt zählt jedes Bild einen Durchlauf.
EVERMORE_TEST(e2e_pass_clock_frame_of) {
    evermore::test::PassClock c;
    c.add(10, 100);
    c.add(11, 101);
    c.add(14, 102);  // drei Bilder ohne Durchlauf
    c.add(15, 103);
    check(c.frame_of(101) == 11 && c.frame_of(102) == 14 && c.frame_of(103) == 15, "Durchläufe im Mitschnitt");
    check(c.frame_of(99) == 9 && c.frame_of(98) == 8, "davor jedes Bild ein Durchlauf");
    check(c.frame_of(105) == 17, "dahinter jedes Bild ein Durchlauf");
    check(!evermore::test::PassClock{}.frame_of(100).has_value(), "leere Uhr: kein Bild");
    evermore::test::PassClock::At at;
    check(c.at(13, at) && at.tick == 101 && at.frames_after == 2, "Bild 13 liegt im Durchlauf, der in Bild 11 begann");
}
