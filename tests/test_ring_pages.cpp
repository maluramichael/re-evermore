// Statusseiten und Zielwahl des Ringmenüs: was kein Prüfpunkt des Orakels zeigt (das Orakel öffnet die Seiten, blättert
// mit R und verlässt sie; tests/test_e2e.cpp), also die Tasten der Seiten und der Zielwahl nach dem Code, dazu die
// Werte der Seite Player Status ($8F8388, $8F855D) gegen das WRAM von Prüfpunkt 80.
#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "menu/ring_rom.h"
#include "scene/actors.h"
#include "scene/field_target.h"
#include "scene/page.h"
#include "scene/party.h"
#include "script/memory.h"
#include "support.h"
#include "text/font.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

struct PageData {
    std::vector<std::uint8_t> rom;
    std::vector<std::uint8_t> wram = std::vector<std::uint8_t>(script::kWramSize, 0);
};

bool load(const std::string& rom_dir, PageData& d) {
    d.rom = test::load_europe_rom(rom_dir);
    if (d.rom.empty()) skip("Europa-ROM nicht lesbar");
    return !d.rom.empty();
}

// Ein neuer Druck der Taste: vorher losgelassen, dann gehalten.
PageStep press(Page& page, const PageContext& c, Pad key) {
    PadLatch latch;
    latch.update(0);
    latch.update(static_cast<std::uint16_t>(key));
    PadLatch released;
    page.input(c, released);  // ein Bild ohne Taste setzt die Wiederholung zurück
    return page.input(c, latch);
}

}  // namespace

EVERMORE_TEST_DATA(ring_window_prefs_change_pattern_and_style) {
    PageData d;
    if (!load(rom_dir, d)) return;
    const menu::RingRom tables(d.rom);
    const Font font = read_font(d.rom, 0);
    const PageContext c{d.rom, tables, font, d.wram};
    write_u16(d.wram, 0x0B15, 0x1F64);
    write_u16(d.wram, 0x0B17, 0x14);
    const auto page = make_window_prefs_page();
    page->build(c);
    check(page->screen().preview.has_value() && page->screen().windows.size() == 2, "Vorschau und zwei Fenster");
    press(*page, c, Pad::Left);
    check(peek_u16(d.wram, 0x0B15) == 0x1FE4, "links vom ersten Muster kommt das letzte");
    press(*page, c, Pad::Right);
    press(*page, c, Pad::Down);
    check(peek_u16(d.wram, 0x0B15) == 0x1F64 && peek_u16(d.wram, 0x0B17) == 0, "rechts und unten laufen im Kreis");
    press(*page, c, Pad::Up);
    check(peek_u16(d.wram, 0x0B17) == 0x14 && press(*page, c, Pad::Start).event == PageEvent::Leave,
          "oben zurück, Start verlässt");
}

EVERMORE_TEST_DATA(ring_control_prefs_toggle_buttons) {
    PageData d;
    if (!load(rom_dir, d)) return;
    const menu::RingRom tables(d.rom);
    const Font font = read_font(d.rom, 0);
    const PageContext c{d.rom, tables, font, d.wram};
    const auto page = make_control_prefs_page();
    page->build(c);
    check(press(*page, c, Pad::Up).event == PageEvent::Changed, "eine Richtung wechselt die Belegung");
    check(peek_u16(d.wram, 0x0B21) == 2 && peek_u16(d.wram, 0x0B25) == 0x0080 && peek_u16(d.wram, 0x0B23) == 0x8000,
          "Belegung 2: Angriff A, Rennen B");
    press(*page, c, Pad::Left);
    check(peek_u16(d.wram, 0x0B21) == 0 && peek_u16(d.wram, 0x0B25) == 0x8000, "und zurück auf Belegung 1");
    check(press(*page, c, Pad::Y).event == PageEvent::Leave, "Y verlässt");
}

EVERMORE_TEST_DATA(ring_weapon_skill_rows_and_classes) {
    PageData d;
    if (!load(rom_dir, d)) return;
    const menu::RingRom tables(d.rom);
    const Font font = read_font(d.rom, 0);
    const PageContext c{d.rom, tables, font, d.wram};
    write_u16(d.wram, 0x22DA, 0x0006);  // zwei Schwerter
    write_u16(d.wram, 0x0ABA, 0x0004);  // das zweite angelegt
    const auto page = make_weapon_skill_page();
    page->build(c);
    const auto glyphs = [&page](PageSlot slot) {
        for (const PageWindow& w : page->screen().windows)
            if (w.slot == slot) return w.text.glyphs.size();
        return std::size_t{0};
    };
    check(page->screen().frames[1].selected && !page->screen().frames[0].selected, "gewählt ist die angelegte Waffe");
    check(glyphs(PageSlot::Second) > 0 && glyphs(PageSlot::Third) > 0 && glyphs(PageSlot::Fourth) == 0 &&
              glyphs(PageSlot::Sixth) > 0,
          "Zeilen nur für Waffen im Besitz, dazu die Beschreibung");
    const PageStep down = press(*page, c, Pad::Down);
    check(down.event == PageEvent::Changed && down.sound == 0x03 && page->screen().frames[2].selected &&
              glyphs(PageSlot::Sixth) == 0,
          "unten wählt die nächste Zeile mit Klang $03, ohne Besitz ohne Beschreibung");
    check(press(*page, c, Pad::R).event == PageEvent::Rebuild, "R blättert zu den Äxten");
    page->build(c);
    check(glyphs(PageSlot::Second) == 0 && page->screen().frames[0].selected, "keine Äxte: leere Zeilen");
}

namespace {

// Figur an (x, y) mit Lebenspunkten, als nächste der Kette.
void put_figure(std::vector<std::uint8_t>& wram, std::uint16_t figure, int x, int y, std::uint16_t next) {
    write_u16(wram, figure + actors::w(ActorWord::X), static_cast<std::uint16_t>(x));
    write_u16(wram, figure + actors::w(ActorWord::Y), static_cast<std::uint16_t>(y));
    write_u16(wram, figure + actors::w(ActorWord::Hp), 10);
    write_u16(wram, figure + actors::w(ActorWord::Next), next);
}

}  // namespace

EVERMORE_TEST_DATA(ring_targeting_walks_the_figures) {
    PageData d;
    if (!load(rom_dir, d)) return;
    constexpr std::uint16_t kFirst = 0x3F01, kSecond = 0x3F8F, kOutside = 0x401D;
    write_u16(d.wram, actors::kChain, kFirst);
    put_figure(d.wram, kFirst, 100, 100, kOutside);
    put_figure(d.wram, kOutside, 600, 100, kSecond);
    put_figure(d.wram, kSecond, 120, 80, 0);
    FieldTarget target(d.rom);
    check(target.start(d.wram) && target.target() == kFirst, "ohne letztes Ziel der erste Kandidat");
    const auto key = [&](Pad pad) {
        target.step(d.wram, 0);
        return target.step(d.wram, static_cast<std::uint16_t>(pad));
    };
    check(key(Pad::Right).changed && target.target() == kSecond, "rechts: nächster, die Figur außerhalb fehlt");
    check(key(Pad::Down).changed && target.target() == kFirst, "im Kreis");
    check(key(Pad::Left).changed && target.target() == kSecond, "links: voriger");
    check(key(Pad::Y).result == FieldTarget::Result::Cancelled, "Y zurück");
    check(key(Pad::B).result == FieldTarget::Result::Chosen && peek_u16(d.wram, 0x05AF) == kSecond &&
              peek_u16(d.wram, 0x1451) == kSecond,
          "B merkt und wählt das Ziel");
    FieldTarget again(d.rom);
    check(again.start(d.wram) && again.target() == kSecond, "das letzte Ziel zuerst");
}

EVERMORE_TEST_DATA(ring_status_values_match_recording) {
    PageData d;
    if (!load(rom_dir, d)) return;
    const auto cp = test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "80-ring-seite-player-status";
    std::vector<std::uint8_t> want;
    if (!test::read_file(cp / "wram.bin", want) || want.size() < script::kWramSize)
        return skip("WRAM von Prüfpunkt 80 fehlt");
    std::vector<std::uint8_t> got = want;
    for (const std::size_t at : {0x0A35, 0x0A3F, 0x0A41, 0x0A43, 0x0A45, 0x0A47, 0x146A}) write_u16(got, at, 0);
    refresh_party_values(got, combat::CombatRom(d.rom), combat::PartyMember::Boy);
    for (const std::size_t at : {0x0A35, 0x0A3F, 0x0A41, 0x0A43, 0x0A45, 0x0A47, 0x146A})
        check(peek_u16(got, at) == peek_u16(want, at),
              std::format("${:04X} = {} wie das Original ({})", at, peek_u16(got, at), peek_u16(want, at)));
}
