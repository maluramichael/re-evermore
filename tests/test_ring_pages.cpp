// Statusseiten und Zielwahl des Ringmenüs: was kein Prüfpunkt des Orakels zeigt (das Orakel öffnet die Seiten, blättert
// mit R und verlässt sie; tests/test_e2e.cpp), also die Tasten der Seiten und der Zielwahl nach dem Code, dazu die
// Werte der Seite Player Status ($8F8388, $8F855D) gegen das WRAM von Prüfpunkt 80.
#include <algorithm>
#include <array>
#include <filesystem>
#include <vector>
#include "core/format.h"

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

// "Alchemy Setup" ($63): was die Route nicht zeigt (sie kennt nur Flash): Blättern und volle Ringplätze.
EVERMORE_TEST_DATA(alchemy_setup_scrolls_and_fills_slots) {
    PageData d;
    if (!load(rom_dir, d)) return;
    const menu::RingRom tables(d.rom);
    const Font font = read_font(d.rom, 0);
    const PageContext c{d.rom, tables, font, d.wram};
    for (std::uint32_t formula = 0; formula < 0x46; formula += 2) {  // alle als gelernt melden
        const std::uint16_t at = peek_u16(d.rom, hirom_to_file(0xC502A1 + formula));
        write_u16(d.wram, at, peek_u16(d.wram, at) | peek_u16(d.rom, hirom_to_file(0xC502E7 + formula)));
    }
    const auto slots = evermore::span(d.wram).subspan(0x0AD2, 9);
    std::fill(slots.begin(), slots.end(), std::uint8_t{0xFF});
    const auto page = make_alchemy_page();
    page->build(c);
    const auto cursor_y = [&] {
        std::vector<SpriteDraw> out;
        page->draw(c, out);
        return out.front().y;
    };
    press(*page, c, Pad::B);
    check(slots[8] == 0 && cursor_y() == 44, "B legt die erste Formel in den letzten Platz");
    press(*page, c, Pad::B);
    check(slots[8] == 0xFF, "noch einmal B nimmt sie heraus");
    check(press(*page, c, Pad::Up).event == PageEvent::None, "über der ersten Zeile geht es nicht weiter");
    for (int i = 0; i < 9; ++i) {
        press(*page, c, Pad::B);
        press(*page, c, Pad::Down);
    }
    const std::vector<std::uint8_t> full(slots.begin(), slots.end());
    check(std::count(full.begin(), full.end(), 0xFF) == 0 && cursor_y() == 44 + 13 * 9, "neun Plätze, zehn Zeilen");
    press(*page, c, Pad::B);
    check(std::equal(full.begin(), full.end(), slots.begin()), "ist alles voll, ändert B nichts");
    for (int i = 0; i < 40; ++i) press(*page, c, Pad::Down);
    check(cursor_y() == 44 + 13 * 9 && press(*page, c, Pad::Down).event == PageEvent::None, "die Liste hat ein Ende");
    check(press(*page, c, Pad::Y).event == PageEvent::Leave, "Y verlässt");

    // The cheat tab can leave holes: with everything known the page still removes and refills.
    std::fill(slots.begin(), slots.end(), std::uint8_t{0xFF});
    slots[0] = 0x00;
    slots[5] = 0x02;
    page->build(c);
    press(*page, c, Pad::B);
    check(std::count(slots.begin(), slots.end(), 0x00) == 0 && slots[5] == 0x02, "B takes a formula out");
    press(*page, c, Pad::B);
    check(slots[8] == 0x00 && std::count(slots.begin(), slots.end(), 0x02) == 1, "B puts it back once");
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
    check(target.start(d.wram, FieldTarget::kFightMode, 0) && target.target() == kFirst,
          "ohne letztes Ziel der erste Kandidat");
    const auto key = [&](Pad pad) {
        target.step(d.wram, 0);
        return target.step(d.wram, static_cast<std::uint16_t>(pad));
    };
    check(key(Pad::Right).changed && target.target() == kSecond, "rechts: nächster, die Figur außerhalb fehlt");
    check(key(Pad::Down).changed && target.target() == kFirst, "im Kreis");
    check(key(Pad::Left).changed && target.target() == kSecond, "links: voriger");
    check(key(Pad::Y).result == FieldTarget::Result::Cancelled, "Y zurück");
    check(key(Pad::B).result == FieldTarget::Result::Chosen && peek_u16(d.wram, 0x05AF) == kSecond,
          "B merkt und wählt das Ziel");
    target.remember_for_fight(d.wram);
    check(peek_u16(d.wram, 0x1451) == kSecond, "Ziel des Kampfes");
    FieldTarget again(d.rom);
    check(again.start(d.wram, FieldTarget::kFightMode, peek_u16(d.wram, FieldTarget::kLastTarget)) &&
              again.target() == kSecond,
          "das letzte Ziel zuerst");
}

// $8C8AB7, $8C8B39: Flash can take several enemies at once.
EVERMORE_TEST_DATA(ring_targeting_takes_the_three_nearest) {
    PageData d;
    if (!load(rom_dir, d)) return;
    constexpr std::uint16_t kSeveral = (FieldTarget::kFightMode & ~0x0002u) | 0x2000;
    constexpr std::array<std::uint16_t, 4> kFigures = {0x3F01, 0x3F8F, 0x401D, 0x40AB};
    write_u16(d.wram, actors::kBoy + actors::w(ActorWord::X), 100);
    write_u16(d.wram, actors::kBoy + actors::w(ActorWord::Y), 100);
    write_u16(d.wram, actors::kChain, kFigures[0]);
    put_figure(d.wram, kFigures[0], 180, 100, kFigures[1]);
    put_figure(d.wram, kFigures[1], 120, 100, kFigures[2]);
    put_figure(d.wram, kFigures[2], 100, 140, kFigures[3]);
    put_figure(d.wram, kFigures[3], 100, 70, 0);
    FieldTarget target(d.rom);
    const auto key = [&](Pad pad) {
        target.step(d.wram, 0);
        return target.step(d.wram, static_cast<std::uint16_t>(pad));
    };
    using Targets = std::vector<std::uint16_t>;
    const Targets nearest = {kFigures[1], kFigures[3], kFigures[2]};
    check(target.start(d.wram, kSeveral, 0) && target.targets() == Targets{kFigures[0]}, "starts with one");
    check(key(Pad::Left).changed && target.targets() == nearest, "left of the first: the three nearest, nearest first");
    check(target.draws(d.wram).size() == 3, "an arrow over each");
    const std::vector<std::uint8_t> title = target.title(d.wram);
    check(std::string(title.begin(), title.end() - 1) == "Multiple", "the title says so");
    check(key(Pad::Left).changed && target.targets() == Targets{kFigures[3]}, "left again: the last one");
    check(key(Pad::Right).changed && target.targets() == nearest, "right of the last: all again");
    check(key(Pad::Right).changed && target.targets() == Targets{kFigures[0]}, "right again: the first one");
    key(Pad::Left);
    check(key(Pad::B).result == FieldTarget::Result::Chosen && peek_u16(d.wram, FieldTarget::kLastTarget) == 0,
          "several targets are not remembered");
    write_u16(d.wram, kFigures[0] + actors::w(ActorWord::Next), 0);
    FieldTarget single(d.rom);
    check(single.start(d.wram, kSeveral, 0), "one enemy left");
    single.step(d.wram, 0);
    single.step(d.wram, static_cast<std::uint16_t>(Pad::Right));
    check(single.targets() == Targets{kFigures[0]}, "it stays the target");
}

EVERMORE_TEST_DATA(ring_targeting_widescreen_keeps_waiting_figures_out_and_limits_the_group) {
    PageData d;
    if (!load(rom_dir, d)) return;
    constexpr WideLayout kWide{180, 90};
    constexpr std::uint16_t kCameraX = 0x0059;
    constexpr std::uint16_t kSeveral = 0x0010, kNearest = kSeveral | 0x2000, kSingle = kSeveral | 2;
    constexpr auto kFigureAt = [](unsigned i) {
        return static_cast<std::uint16_t>(actors::kNpcFirst + i * actors::kNpcSize);
    };
    constexpr std::uint16_t kLeft = kFigureAt(0), kRight = kFigureAt(1), kCenter = kFigureAt(2),
                            kWaiting = kFigureAt(10);
    write_u16(d.wram, kCameraX, 200);
    write_u16(d.wram, actors::kBoy + actors::w(ActorWord::X), 320);
    write_u16(d.wram, actors::kChain, kLeft);
    write_u16(d.wram, actors::kWaiting, kWaiting);
    put_figure(d.wram, kLeft, 26, 96, kRight);
    put_figure(d.wram, kRight, 500, 96, kCenter);
    put_figure(d.wram, kCenter, 100 + 200, 96, kFigureAt(3));
    for (unsigned i = 3; i < 9; ++i)
        put_figure(d.wram, kFigureAt(i), 160 + 200, 96 + static_cast<int>(i), kFigureAt(i + 1));
    put_figure(d.wram, kFigureAt(9), 320, 96, 0);
    put_figure(d.wram, kWaiting, 490, 96, 0);
    write_u16(d.wram, kWaiting + actors::w(ActorWord::State), 0x0200);

    FieldTarget target(d.rom);
    const auto key = [&](Pad pad, WideLayout layout) {
        target.step(d.wram, 0, layout);
        return target.step(d.wram, static_cast<std::uint16_t>(pad), layout);
    };
    check(target.start(d.wram, kSeveral, kLeft) && target.target() == kCenter,
          "default rejects the enemy outside the original view");
    key(Pad::Left, {});
    check(target.targets().size() == 8 && target.targets().front() == kCenter,
          "default multiple still takes the first eight in view");

    check(target.start(d.wram, kSingle, kLeft, kWide) && target.target() == kLeft, "single target on the left");
    key(Pad::Right, kWide);
    check(target.target() == kRight, "single target on the right");
    write_u16(d.wram, kRight + actors::w(ActorWord::CellAttr), 0x0800);
    check(target.start(d.wram, kSingle, kRight, kWide) && target.target() == kLeft,
          "an active but hidden enemy outside the original view is skipped");
    write_u16(d.wram, kRight + actors::w(ActorWord::CellAttr), 0);
    key(Pad::Right, kWide);
    key(Pad::B, {});
    check(target.target() == kCenter, "narrowing the view removes the flank target before confirmation");

    using Targets = std::vector<std::uint16_t>;
    check(target.start(d.wram, kSeveral, kLeft, kWide), "wide selection starts");
    key(Pad::Left, kWide);
    check(target.targets() ==
              Targets{kLeft, kRight, kCenter, kFigureAt(3), kFigureAt(4), kFigureAt(5), kFigureAt(6), kFigureAt(7)},
          "wide multiple includes both flanks and caps the group at eight");

    check(target.start(d.wram, kNearest, kWaiting, kWide) && target.target() == kLeft,
          "an otherwise eligible waiting enemy cannot be selected");
    key(Pad::Left, kWide);
    check(target.targets() == Targets{kFigureAt(9), kCenter, kFigureAt(3)},
          "Flash ranks the full view: includes the ninth-index enemy, rejects a wrapped distance and the waiting list");
    check(peek_u16(d.wram, actors::kWaiting) == kWaiting, "selection leaves the waiting list alone");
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
              evermore::format("${:04X} = {} wie das Original ({})", at, peek_u16(got, at), peek_u16(want, at)));
}
