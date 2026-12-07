// Karten-Extraktion (codec/, world/room) und Zeichnen (gfx/room_draw). Synthetische Fälle ohne ROM, dazu mit der
// Europa-ROM alle 127 Karten und ein Pixelvergleich von Karte 16 mit dem Bild aus secret-of-evermore-re
// (soe/room.py), das dort byte-genau gegen den Mesen2-Dump des Spiels geprüft ist (Raster, Stempel, Paletten,
// Zeichen).
#include <string>
#include <vector>

#include "check.h"
#include "codec/codecs.h"
#include "core/sha1.h"
#include "gfx/image.h"
#include "gfx/room_draw.h"
#include "support.h"
#include "world/room.h"

using namespace evermore;
using evermore::test::check;

namespace {

// Bits MSB zuerst zu Bytes packen.
std::vector<std::uint8_t> pack(const std::string& bits) {
    std::vector<std::uint8_t> out((bits.size() + 7) / 8, 0);
    for (size_t i = 0; i < bits.size(); ++i)
        if (bits[i] == '1') out[i / 8] |= static_cast<std::uint8_t>(0x80 >> (i % 8));
    return out;
}

std::string bin(unsigned v, int n) {
    std::string s;
    for (int i = n - 1; i >= 0; --i) s += ((v >> i) & 1) ? '1' : '0';
    return s;
}

std::string rgb_sha1(const Image& img) {
    std::vector<std::uint8_t> rgb;
    rgb.reserve(img.pixels.size() * 3);
    for (std::uint32_t p : img.pixels) {
        rgb.push_back(static_cast<std::uint8_t>(p >> 16));
        rgb.push_back(static_cast<std::uint8_t>(p >> 8));
        rgb.push_back(static_cast<std::uint8_t>(p));
    }
    return sha1_hex(rgb.data(), rgb.size());
}

}  // namespace

EVERMORE_TEST(codec_lzss_synthetic) {
    // "ABC" als drei Literale.
    std::vector<std::uint8_t> s = {0x03, 3, 0};
    for (std::uint8_t b : pack("1" + bin('A', 8) + "1" + bin('B', 8) + "1" + bin('C', 8))) s.push_back(b);
    const auto out = lzss_decompress(s, 0);
    check(std::string(out.begin(), out.end()) == "ABC", "LZSS: drei Literale");
    // Literal 'A', dann Rückverweis auf Ringposition 0 mit Länge 3: "AAAA" (Selbstbezug im Ring).
    std::vector<std::uint8_t> r = {0x03, 4, 0};
    for (std::uint8_t b : pack("1" + bin('A', 8) + "0" + bin((1u << 4) | 1u, 16))) r.push_back(b);
    const auto out2 = lzss_decompress(r, 0);
    check(std::string(out2.begin(), out2.end()) == "AAAA", "LZSS: Rückverweis mit Selbstbezug");
    bool threw = false;
    try {
        lzss_decompress(std::vector<std::uint8_t>{0x07, 0, 0}, 0);
    } catch (const std::exception&) {
        threw = true;
    }
    check(threw, "LZSS: falscher Opcode wird abgelehnt");
}

EVERMORE_TEST(codec_tile_synthetic) {
    // Unkomprimiert: ein Wort, Rest wird mit dem letzten Wort aufgefüllt.
    const std::vector<std::uint8_t> raw = {0x00, 0x34, 0x12};
    const auto t = tile_decompress(raw, 0);
    bool all = t.size() == 128;
    for (size_t i = 0; all && i < 128; i += 2) all = t[i] == 0x34 && t[i + 1] == 0x12;
    check(all, "Kachel unkomprimiert: Wort bis 128 Byte wiederholt");
    // Komprimiert: Nibble-Strom ab +1 (64 Nibbles mit Modus 3 = 0xFFFF, 32 Byte), Hauptstrom ab +33 mit acht
    // Anzeigebytes 0xFF (jedes Bit 1 = ein Wort aus einem Modus).
    std::vector<std::uint8_t> c = {static_cast<std::uint8_t>(0x80 | 33)};
    for (int i = 0; i < 32; ++i) c.push_back(0x33);
    for (int i = 0; i < 8; ++i) c.push_back(0xFF);
    const auto t2 = tile_decompress(c, 0);
    bool ff = true;
    for (std::uint8_t b : t2) ff = ff && b == 0xFF;
    check(ff, "Kachel komprimiert: Modus 3 ergibt 0xFFFF");
}

EVERMORE_TEST(room_slot_chr) {
    check(slot_chr(0) == 0 && slot_chr(1) == 2 && slot_chr(7) == 14, "Slots 0 bis 7 in der ersten Zeichenzeile");
    check(slot_chr(8) == 0x20 && slot_chr(255) == 0x3EE, "Slot 8 in der dritten Zeile, Slot 255 bei 0x3EE");
}

EVERMORE_TEST_DATA(room_16_matches_reference) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    check(!rom.empty(), "Europa-ROM geladen");
    if (rom.empty()) return;
    const Room r = read_room(rom, 16);
    check(r.width == 24 && r.height == 15, "Karte 16: 24x15 Zellen");
    check(r.families.size() == 7 && r.families[0] == 74 && r.families[6] == 80, "Karte 16: Familien 74 bis 80");
    check(r.graphics.size() == 53 && r.stamps.size() == 128, "Karte 16: 53 Grafikslots (51 + 2 animiert), 128 Stempel");
    const Image img = draw_room(r);
    check(img.width == 384 && img.height == 240, "Karte 16 als Bild 384x240");
    // SHA1 der RGB-Pixel des Python-Bilds (soe/room.py render, gegen Mesen2-Dump geprüft).
    check(rgb_sha1(img) == "998724ebd9602cf602fa0bae3225da03d26bb4ea", "Karte 16 pixelgleich zum Referenzbild");
}

EVERMORE_TEST_DATA(room_70_trigger_lists) {
    // Auslöserlisten von Karte 70, wie der Lader sie im Orakel nach $1064-$106D legt (WRAM von Prüfpunkt 72):
    // Trittliste 30 Byte bei $A7:EB41, Knopfliste 18 Byte bei $A7:EB61.
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const Room r = read_room(rom, 70);
    check(r.step_triggers.bytes == 30 && r.step_triggers.address == 0xA7EB41, "Trittauslöser 30 Byte bei $A7EB41");
    check(r.button_triggers.bytes == 18 && r.button_triggers.address == 0xA7EB61, "Knopfauslöser 18 Byte bei $A7EB61");
}

EVERMORE_TEST_DATA(room_56_grass_counter) {
    // Karte 56 hat schneidbares Gras: der Rastercodec startet mit der Zahl der Grasquellen (fc4). Raster,
    // Stempel, Paletten und Zeichen des Python-Decoders sind dort gegen den Mesen2-Dump geprüft.
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const Room r = read_room(rom, 56);
    check(r.width == 83 && r.height == 91 && r.stamps.size() == 1352, "Karte 56: 83x91 Zellen, 1352 Stempel");
    check(rgb_sha1(draw_room(r)) == "5a031987d3832409f4552826fc4d12216be3ec02",
          "Karte 56 pixelgleich zum Referenzbild");
}

EVERMORE_TEST_DATA(room_all_decode) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    int ok = 0;
    for (int i = 0; i < kRoomCount; ++i) {
        try {
            const Room r = read_room(rom, i);
            // NOLINTNEXTLINE(bugprone-misplaced-widening-cast): Kartenmaße sind Bytes.
            bool valid = r.grid.size() == static_cast<size_t>(r.width * r.height) && !r.stamps.empty();
            for (int c = 0; valid && c < r.width * r.height; ++c) r.stamp_at(c);
            ok += valid ? 1 : 0;
            if (!valid) check(false, "Karte " + std::to_string(i) + " unvollständig");
        } catch (const std::exception& e) {
            check(false, "Karte " + std::to_string(i) + ": " + e.what());
        }
    }
    check(ok == kRoomCount, "alle 127 Karten dekodiert (" + std::to_string(ok) + ")");
    evermore::test::progress("rooms_decoded", ok, kRoomCount);
}
