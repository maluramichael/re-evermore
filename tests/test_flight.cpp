// Flug der Fluchtkapsel (scene/flight, scene/flight_snes): Weg, Helligkeit, Ton und Aufbau des Bilds ohne
// Spieldaten, dazu Lage, Karte und Dauer gegen den WRAM der Orakel-Prüfpunkte 102 bis 104. Die Bilder selbst prüft
// tests/test_e2e.cpp.
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "core/format.h"
#include "re/filesystem.h"

#include "check.h"
#include "core/bytes.h"
#include "e2e_run.h"
#include "re/optional.h"
#include "scene/flight.h"
#include "scene/flight_snes.h"
#include "scene/sound_command.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::kE2eFlightFirstPass;
using evermore::test::kE2eFlightNmiCount;
using evermore::test::skip;

namespace {

// Argumente des Befehls $99 im Siegesskript: von Feld (0, 0) nach (52, 28), Kurs $4000.
constexpr FlightPath kPodPath{0x00, 0x00, 0x34, 0x1C, 0x4000};
constexpr int kPasses = 512;  // Durchläufe bis zum Ende des Wegs, ab Bildzähler $5B52
// Tonbefehle der Flugschleife im Original (Mesen-Mitschnitt der Ports, Bilder 24328 bis 24845): 1024 Kommandos, je
// Durchlauf $28 und $2C, FNV-1a über Kommando und beide Parameterbytes. Mitschnitt (log.txt, frames.txt, VRAM und
// WRAM) samt Skripten in <rom-ordner>/../field/flight; neu aufnehmen im Ordner secret-of-evermore-re mit
// uv run python <rom-ordner>/../field/flight/run_trace.py flight_trace.lua <ziel>.
constexpr std::uint32_t kSoundHash = 0x1ED424AD;

void add_command(std::uint32_t& hash, std::uint8_t command, std::uint16_t param) {
    for (const int byte : {static_cast<int>(command), param & 0xFF, param >> 8})
        hash = (hash ^ static_cast<std::uint32_t>(byte)) * 0x01000193u;
}

// Ein Durchlauf mit dem Bildzähler des Originals (er zählt ab dem Aufbau eins je Bild).
re::optional<FlightSounds> pass(Flight& f, int n) {
    return f.step(static_cast<std::uint16_t>(kE2eFlightNmiCount + n));
}

}  // namespace

EVERMORE_TEST(flight_path_sound_and_picture_without_data) {
    const std::vector<std::uint8_t> rom(0x300000, 0);
    FlightData data;
    data.divisor.fill(1);
    data.tiles.assign(0x4000, 0x11);
    data.tilemap.assign(0x4000, 0x22);
    data.ground_chars.assign(0x2000, 0x33);
    data.obj_chars_6000.assign(0x200, 0x44);
    data.obj_chars_6800.assign(0x800, 0x55);
    data.obj_chars_6c00.assign(0x800, 0x66);
    Flight f(data, rom, kPodPath, kE2eFlightNmiCount);

    SpriteSnes sprites(rom);
    PpuState before;
    before.vram[0xA000] = 0x99;  // was der Flug nicht lädt, bleibt
    const FlightSnes out(data, before, sprites);

    const re::optional<FlightSounds> first = pass(f, 1);
    check(first && first->volume == 0 && first->tone == 0x96 * 4, "erster Durchlauf: Musik stumm, Höhe 0");
    check(f.x() == 8 && f.y() == 8 && f.brightness() == 0 && f.heading() == 0x3D00, "Anfang: Feld (0, 0), Bild dunkel");
    int passes = 1, loudest = 0, brightest = 0, highest = 0;
    while (const re::optional<FlightSounds> s = pass(f, passes + 1)) {
        ++passes;
        loudest = std::max<int>(loudest, s->volume);
        brightest = std::max<int>(brightest, f.brightness());
        highest = std::max(highest, f.height());
        if (passes > kPasses) break;
    }
    check(passes == kPasses, evermore::format("{} Durchläufe: der Weg steht jedes zweite Viererpäckchen", passes));
    check(loudest == 0xFF && brightest == 0x0E && highest == 0x7C, "Musik voll, Helligkeit höchstens 14, Höhe $7C");
    check(f.brightness() == 0 && f.progress() == 256, "Ende: Bild dunkel");
    check(!pass(f, passes + 1), "nach dem Ende kein Durchlauf mehr");

    out.draw(f, sprites);
    sprites.nmi();
    PpuState picture;
    out.compose(f, f.brightness(), sprites, picture);
    check(picture.regs.bgmode == 7 && picture.regs.tm == 0x11 && picture.regs.cgadsub == 0x10, "Register des Flugs");
    check(picture.vram[0] == 0x22 && picture.vram[1] == 0x11, "Mode 7: Karte unten, Zeichen oben im Wort");
    check(picture.vram[0x8000] == 0x33 && picture.vram[0xA000] == 0x99, "feste Grafik, Rest bleibt");
    check(picture.vram[0xC000] == 0x44 && picture.vram[0xD000] == 0x55 && picture.vram[0xD800] == 0x66,
          "feste Sprite-Zeichen");
}

EVERMORE_TEST_DATA(flight_state_matches_oracle) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    const FlightData data = read_flight_data(rom);
    Flight f(data, rom, kPodPath, kE2eFlightNmiCount);
    int done = 0;
    std::uint32_t hash = 0x811C9DC5u;
    const auto advance = [&] {
        const re::optional<FlightSounds> s = pass(f, done + 1);
        if (!s) return false;
        ++done;
        add_command(hash, kSoundVolume, s->volume);
        add_command(hash, kSoundNoop, s->tone);
        return true;
    };
    for (const char* name : {"102-flug-einblenden", "103-flug", "104-flug-mitte"}) {
        std::vector<std::uint8_t> w;
        if (!evermore::test::read_file(oracle / name / "wram.bin", w) || w.size() < 0x20000)
            return skip("WRAM von " + std::string(name) + " fehlt unter " + oracle.string());
        // Das WRAM steht am Ende von Bild F, nach dem Durchlauf dieses Bilds.
        const int frame = name[2] == '2' ? 24337 : name[2] == '3' ? 24417 : 24618;
        while (done < frame - kE2eFlightFirstPass + 1 && advance()) {
        }
        const auto word = [&w](std::size_t at) { return static_cast<int>(peek_u16(w, at)); };
        const FlightView& v = f.view();
        check(f.progress() == word(0x0E74) - 0x100 && f.x() == word(0x14AE) && f.y() == word(0x14B0) &&
                  f.heading() == word(0x14B2) && f.height() == word(0x14BC),
              evermore::format("{}: Weg, Lage, Kurs und Höhe wie $0E74, $14AE-$14BC", name));
        check(static_cast<std::uint16_t>(v.a) == word(0x149A) && static_cast<std::uint16_t>(v.b) == word(0x149C) &&
                  v.center_x == word(0x14A2) && v.center_y == word(0x14A4) && v.scroll_x == word(0x010E) &&
                  v.scroll_y == word(0x0110) && f.brightness() == w[0x0106],
              evermore::format("{}: Matrix, Drehpunkt, Ausschnitt und Helligkeit wie im WRAM", name));
    }
    while (done <= kPasses && advance()) {
    }
    check(done == kPasses,
          evermore::format("Ende nach {} Durchläufen (Original: Abbruch im 513. in Bild 24841)", done));
    check(hash == kSoundHash,
          evermore::format("Tonbefehle $28 und $2C aller Durchläufe wie im Original ({:08X})", hash));
}
