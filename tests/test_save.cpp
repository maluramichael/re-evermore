// Spielstände (engine/save/sram): Prüfsumme und Plätze gegen vom Spiel geschriebene Stände, und ein von uns
// geschriebener Stand, den das Spiel in Mesen lädt.
//
// Abzüge (nur lokal, nie im Repo), erzeugt mit secret-of-evermore-re soe/save.py:
//   .local/save/emu1/sram.bin   make-save --state <Orakel-Stand Karte 70> --slot 1: das Spiel schreibt Platz 1 mit
//                               seiner eigenen Routine $8DAF89 (Ort "Probe")
//   .local/save/ours.srm        schreibt dieser Test: Platz 1 aus emu1 mit neuen Namen nach Platz 2
//   .local/save/ours_load/      run-sram --sram ours.srm --input 2153:start,2154:start,2320:b,2321:b,2420:b,2421:b
//                               --dump 3000 --last 3000: Titel START, im Lademenü steht der Cursor auf dem zuletzt
//                               benutzten Platz 3, B, "Load this game?" Yes mit B; Bild 3000 ist schon auf der Karte
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.h"
#include "save/sram.h"

using evermore::test::check;
using namespace evermore;

namespace {

std::vector<std::uint8_t> bytes_of(const std::string& s) {
    return std::vector<std::uint8_t>(s.begin(), s.end());
}

std::vector<std::uint8_t> slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), {});
}

std::vector<std::uint8_t> c_string(const std::vector<std::uint8_t>& mem, std::size_t at) {
    std::vector<std::uint8_t> out;
    while (at < mem.size() && mem[at]) out.push_back(mem[at++]);
    return out;
}

// Unser Stand: Platz 1 des Emulator-Stands mit anderen Namen nach Platz 2 (der Titel zeigt ihn als dritten).
Sram our_save(const Sram& emu) {
    SaveSlot s = emu.slot(1);
    s.set_boy(bytes_of("Rex"));
    s.set_dog(bytes_of("Fido"));
    s.set_location(bytes_of("Engine"));
    Sram out;
    out.set_sound_option(emu.sound_option());
    out.put_slot(2, s);
    out.set_last_slot(2);
    return out;
}

}  // namespace

EVERMORE_TEST(save_checksum_and_slots) {
    const std::vector<std::uint8_t> zeros(kSlotData, 0);
    check(save_checksum(zeros) == 0xC5BF, "Prüfsumme eines leeren Platzes ist $C5BF");
    Sram sram;
    for (int k = 0; k < kSaveSlots; ++k)
        check(!sram.slot_valid(k), "leere SRAM: Platz " + std::to_string(k) + " ungültig");
    SaveSlot s;
    s.set_boy(bytes_of("Boy"));
    s.set_dog(bytes_of("The Dog"));
    sram.put_slot(3, s);
    check(sram.slot_valid(3) && !sram.slot_valid(2), "geschriebener Platz gültig, Nachbar nicht");
    check(sram.slot(3).boy() == bytes_of("Boy") && sram.slot(3).dog() == bytes_of("The Dog"), "Namen zurückgelesen");
    check(sram.bytes[0x0995 + 2 + 0x24] == 'B', "Junge bei Platz 3 + 0x026");
    sram.bytes[0x0995 + 100] ^= 1;
    check(!sram.slot_valid(3), "ein gekipptes Bit macht den Platz ungültig");
    bool threw = false;
    try {
        s.set_boy(std::vector<std::uint8_t>(0x24, 'x'));
    } catch (const std::length_error&) {
        threw = true;
    }
    check(threw, "zu langer Name wird abgelehnt");
    sram.set_last_slot(3);
    check(sram.bytes[1] == 6 && sram.last_slot() == 3, "zuletzt benutzter Platz als Index * 2");
}

namespace {

// Vom Spiel geschriebener Stand (soe.save make-save); false mit skip(), wenn er fehlt.
bool load_game_save(const std::string& rom_dir, Sram& emu) {
    const std::string path = rom_dir + "/../save/emu1/sram.bin";
    try {
        emu = load_sram(path);
        return true;
    } catch (const std::runtime_error&) {
        evermore::test::skip(path + " fehlt (soe.save make-save)");
        return false;
    }
}

}  // namespace

// Ein vom Spiel geschriebener Stand lädt bei uns.
// Speichern und Laden sind Gegenstücke: was capture_slot aus dem Speicher nimmt, legt restore_slot dorthin zurück
// (Namen bis zur 0, der Rest der Namensfelder bleibt).
EVERMORE_TEST(save_slot_round_trip) {
    struct Range {
        std::size_t at, size;
    };
    const std::array<Range, 11> fields = {{{0x4EB3, 2},
                                           {0x4ECF, 0x18},
                                           {0x0A3F, 0x0D},
                                           {0x4F61, 2},
                                           {0x0A89, 0x0D},
                                           {0x0ABA, 0x65},
                                           {0x2F52, 0xA2},
                                           {0x2258, 0x92},
                                           {0x22FF, 0x5C},
                                           {0x2361, 0x2C},
                                           {0x2513, 0x20}}};
    std::vector<std::uint8_t> before(0x20000, 0), after(0x20000, 0xEE);
    for (const Range& f : fields)
        for (std::size_t i = 0; i < f.size; ++i) before[f.at + i] = static_cast<std::uint8_t>(f.at + 3 * i + 1);
    const std::vector<std::uint8_t> boy = {'R', 'e', 'x', 0}, dog = {'F', 'i', 'd', 'o', 0};
    std::copy(boy.begin(), boy.end(), before.begin() + 0x2210);
    std::copy(dog.begin(), dog.end(), before.begin() + 0x2234);
    SaveSlot slot;
    capture_slot(slot, before, {'H', 'i', 0});
    restore_slot(slot, after);
    for (const Range& f : fields) {
        const auto from = static_cast<std::ptrdiff_t>(f.at);
        check(std::equal(before.begin() + from, before.begin() + from + static_cast<std::ptrdiff_t>(f.size),
                         after.begin() + from),
              "Feld ab $" + std::to_string(f.at) + " kommt zurück");
    }
    check(std::equal(boy.begin(), boy.end(), after.begin() + 0x2210) && after[0x2210 + boy.size()] == 0xEE,
          "Name des Jungen bis zur 0, dahinter bleibt, was da war");
    check(std::equal(dog.begin(), dog.end(), after.begin() + 0x2234), "Name des Hundes");
}

EVERMORE_TEST(save_open_bus_bytes_stay_out_of_party_wram) {
    constexpr std::size_t kBonusBytes = 0x0E;
    static constexpr std::uint8_t kOpenBus = 0x4F;
    constexpr std::array<std::size_t, 2> kSlotOffsets = {0x0A1, 0x0E2};
    constexpr std::array<std::size_t, 2> kWramOffsets = {0x4F29, 0x4FD7};
    std::vector<std::uint8_t> before(0x20000, 0);
    std::vector<std::uint8_t> after(0x20000, 0);
    std::uint8_t marker = 0x10;
    for (const auto offset : kWramOffsets)
        for (std::size_t i = 0; i < kBonusBytes; ++i) before[offset + i] = marker++;

    SaveSlot slot;
    capture_slot(slot, before, {'I', 'n', 'n', 0});
    Sram sram;
    sram.put_slot(0, slot);
    check(sram.slot_valid(0), "open bus bytes are covered by the slot checksum");
    const SaveSlot saved = sram.slot(0);
    for (const auto offset : kSlotOffsets) {
        const auto first = saved.data.begin() + static_cast<std::ptrdiff_t>(offset - 2);
        check(std::all_of(first, first + kBonusBytes, [](std::uint8_t byte) { return byte == kOpenBus; }),
              "both party blocks store fourteen $4F bytes, even with active bonuses");
    }

    restore_slot(saved, after);
    for (const auto offset : kWramOffsets) {
        const auto first = after.begin() + static_cast<std::ptrdiff_t>(offset);
        check(std::all_of(first, first + kBonusBytes, [](std::uint8_t byte) { return byte == 0; }),
              "a fresh load leaves the party bonuses, last damage and revive flag at zero");
    }

    auto active = before;
    restore_slot(saved, active);
    for (const auto offset : kWramOffsets) {
        const auto first = before.begin() + static_cast<std::ptrdiff_t>(offset);
        check(std::equal(first, first + kBonusBytes, active.begin() + static_cast<std::ptrdiff_t>(offset)),
              "the slot leaves the active party modifiers alone");
    }
}

EVERMORE_TEST_DATA(save_from_game_loads) {
    Sram emu;
    if (!load_game_save(rom_dir, emu)) return;
    check(emu.slot_valid(1), "Spiel-Stand: Platz 1 gültig, unsere Prüfsumme gleich der des Spiels");
    check(!emu.slot_valid(0) && !emu.slot_valid(2) && !emu.slot_valid(3), "Spiel-Stand: andere Plätze leer");
    const SaveSlot s = emu.slot(1);
    check(s.boy() == bytes_of("Boy") && s.dog() == bytes_of("The Dog") && s.location() == bytes_of("Probe"),
          "Spiel-Stand: Namen und Ort");
    check(emu.last_slot() == 1, "Spiel-Stand: zuletzt benutzter Platz 1");
}

// Ein von uns geschriebener Stand lädt im Spiel: der Test schreibt ours.srm, der Mesen-Lauf (soe.save run-sram)
// legt ours_load/ an.
EVERMORE_TEST_DATA(save_ours_loads_in_game) {
    Sram emu;
    if (!load_game_save(rom_dir, emu)) return;
    const std::string dir = rom_dir + "/../save/";
    const Sram ours = our_save(emu);
    save_sram(dir + "ours.srm", ours);
    check(load_sram(dir + "ours.srm").bytes == ours.bytes && ours.slot_valid(2), "unser Stand: Datei geschrieben");
    const std::string load_dir = dir + "ours_load/";
    const auto wram = slurp(load_dir + "f03000_wram.bin");
    const auto sram_seen = slurp(load_dir + "f03000_sram.bin");
    if (wram.size() != 0x20000 || sram_seen.size() != kSramSize)
        return evermore::test::skip(load_dir + " fehlt (soe.save run-sram mit ours.srm)");
    check(std::equal(ours.bytes.begin(), ours.bytes.end(), sram_seen.begin()),
          "Spiel lud genau unseren Stand (SRAM im Abzug gleich ours.srm)");
    check(c_string(wram, 0x2210) == bytes_of("Rex") && c_string(wram, 0x2234) == bytes_of("Fido"),
          "Spiel hat unseren Platz 3 geladen: $7E:2210 = Rex, $7E:2234 = Fido");
}
