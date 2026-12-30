// Das interne Menü in Fensterauflösung (#3769): Schrift, Reiter und Zeichnen ohne Fenster; Bilder zum Ansehen.
#include <algorithm>
#include <filesystem>
#include <string>

#include "check.h"
#include "debug/menu_entries.h"
#include "debug/slot_menu.h"
#include "os_compat.h"
#include "picture_file.h"
#include "support.h"
#include "ui/internal_menu.h"

using namespace evermore;
using evermore::test::check;

namespace {

debug::SlotMenuView sample_saves() {
    debug::SlotMenuView v;
    for (std::size_t i = 0; i < v.rows.size(); ++i)
        v.rows[i] = {std::to_string(i + 1) + (i % 3 == 0 ? " FIELD  Map 70  2:31" : " EMPTY"), i % 3 == 0, true};
    v.selected = 4;
    v.details = {"FIELD, map 70", "frame 18460", "saved 12:04"};
    v.message = "SAVED SLOT 4";
    return v;
}

}  // namespace

EVERMORE_TEST(ui_menu_text_draws_smooth_text_with_alpha) {
    const re::SystemFont small = ui::menu_font(15), big = ui::menu_font(30);
    check(small.width("Graphics") > 20 && big.width("Graphics") > small.width("Graphics") * 3 / 2,
          "die Breite wächst mit der Höhe");
    Image img(200, 60, 0x00000000u);
    ui::draw_text(img, small, {4, 4}, {"Graphics", 0xFFFFFFFFu});
    int covered = 0, partial = 0;
    for (const std::uint32_t p : img.pixels) {
        covered += (p >> 24) != 0;
        partial += (p >> 24) != 0 && (p >> 24) != 255;
    }
    check(covered > 40 && partial > 5, "Text gezeichnet, Ränder geglättet (" + std::to_string(covered) + " Pixel, " +
                                           std::to_string(partial) + " halb)");
    check(img.at(0, 0) == 0x00000000u && img.at(199, 59) == 0x00000000u, "außerhalb des Textes bleibt es durchsichtig");
}

EVERMORE_TEST(ui_menu_text_keeps_umlauts_inside_the_measured_box) {
    const re::SystemFont text = ui::menu_font(24);
    const std::string_view word = "Grün Öl";
    const int width = text.width(word);
    check(width > 0 && text.width("ü") > 0 && text.width("ü") < width, "an umlaut counts as one glyph");
    Image img(width + 40, 100, 0x00000000u);
    ui::draw_text(img, text, {10, 20}, {word, 0xFFFFFFFFu});
    int covered = 0, outside = 0;
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x) {
            if ((img.at(x, y) >> 24) == 0) continue;
            ++covered;
            outside += x < 10 || x > 10 + width + 2 || y < 16 || y > 20 + 36;
        }
    check(covered > 40 && outside == 0, "drawn inside width and height (" + std::to_string(outside) + " outside)");
}

EVERMORE_TEST(ui_internal_menu_steps_through_tabs_and_paints_each_one) {
    re::menu::Hooks hooks;
    hooks.label = [](std::string_view id) { return debug::menu_label(id); };
    hooks.key_name = [](int vk) { return std::string(vk == 0x79 ? "F10" : "?"); };
    ui::InternalMenu menu(debug::menu_entries(), hooks);
    menu.settings().set_developer(true);
    menu.settings().open();
    check(menu.on_saves() && menu.tab_count() >= 3, "beginnt bei den Spielständen, mehr als zwei Reiter");
    const int count = menu.tab_count();
    for (int i = 0; i < count; ++i) menu.step_tab(+1);
    check(menu.on_saves(), "einmal rundum: wieder die Spielstände");
    menu.step_tab(-1);
    check(menu.tab() == count - 1, "rückwärts von den Spielständen: der letzte Reiter");
    const auto out_dir = evermore::test::dump_dir(rom_dir, "EVERMORE_E2E_OUT", "e2e") / "menu";
    std::filesystem::create_directories(out_dir);
    for (int i = 0; i < count; ++i) {
        menu.step_tab(+1);
        const Image img = menu.paint(1280, 720, 1, sample_saves());
        int opaque = 0;
        for (const std::uint32_t p : img.pixels) opaque += (p >> 24) >= 0xF0;
        check(opaque > 100000, "Reiter " + std::to_string(menu.tab()) + ": Fenster gezeichnet");
        save_png(img, (out_dir / ("tab-" + std::to_string(menu.tab()) + ".png")).wstring());
    }
    menu.settings().close();
    check(menu.paint(1280, 720, 1, sample_saves()).pixels[0] == 0x00000000u, "geschlossen: nichts");
}

EVERMORE_TEST(ui_menu_paints_a_4k_window_in_well_under_a_frame) {
    re::menu::Hooks hooks;
    hooks.label = [](std::string_view id) { return debug::menu_label(id); };
    ui::InternalMenu menu(debug::menu_entries(), hooks);
    menu.settings().open();
    // The limit of 100 ms is for the release build. The debug heap of the leak build slows drawing down several times,
    // and under the address sanitizer the limit only catches a hang.
#if defined(__SANITIZE_ADDRESS__)
    constexpr double kLimitMs = 5000.0;
#elif defined(_DEBUG)
    constexpr double kLimitMs = 400.0;
#else
    constexpr double kLimitMs = 100.0;
#endif
    // CPU time and the best of a few runs: other builds on the machine take the core away and empty its caches, a
    // wall clock failed on that (100 to 395 ms). Drawing that really got slower is over the limit in every run.
    constexpr int kRuns = 5;
    double best = 0;
    for (int run = 0; run < kRuns && (run == 0 || best >= kLimitMs); ++run) {
        const double begin = thread_cpu_ms();
        const Image img = menu.paint(3840, 2160, ui::menu_unit(2160, 1), sample_saves());
        const double ms = thread_cpu_ms() - begin;
        check(img.width == 3840, "4K gezeichnet");
        best = run == 0 ? ms : std::min(best, ms);
    }
    check(best < kLimitMs, "4K in " + std::to_string(best) + " ms CPU time (limit " +
                               std::to_string(static_cast<int>(kLimitMs)) + " ms, only drawn on a change)");
}

EVERMORE_TEST(ui_menu_unit_follows_the_window_height_and_the_ui_scale) {
    check(ui::menu_unit(720, 1) == 1 && ui::menu_unit(1080, 1) == 1 && ui::menu_unit(1440, 1) == 1 &&
              ui::menu_unit(2160, 1) == 2 && ui::menu_unit(1080, 2) == 2 && ui::menu_unit(2160, 4) == 8,
          "Einheit 1 bis 1440p, 2 bei 4K, mal der Maßstab");
}

EVERMORE_TEST(ui_menu_renderer_row_is_locked_and_named_in_every_label_table) {
    check(debug::renderer_choice("Direct3D 9") == 0 && debug::renderer_choice("GDI") == 1 &&
              debug::renderer_choice("SDL2") == 2 && debug::renderer_choice("none") == 3,
          "Namen des Fensters zu Werten der Zeile");
    re::menu::Hooks hooks;
    hooks.label = [](std::string_view id) { return debug::menu_label(id); };
    ui::InternalMenu menu(debug::menu_entries(), hooks);
    constexpr bool kLocked = false;
    menu.settings().set_enabled("renderer", kLocked);
    menu.settings().open();
    for (const char* id : {"renderer", "direct3d9", "gdi", "sdl2", "no_renderer"})
        check(debug::menu_label(id) != id, std::string("Beschriftung: ") + id);
    menu.step_tab(+1);  // Spiel
    menu.step_tab(+1);  // Grafik
    for (int i = 0; i < 30; ++i) {
        menu.nav(i % 2 ? re::menu::Nav::Down : re::menu::Nav::Up);
        const auto rows = menu.settings().rows();
        check(std::string(rows[static_cast<std::size_t>(menu.settings().row())]->id) != "renderer",
              "die Anzeigezeile wird nie gewählt");
    }
    menu.settings().set("renderer", 1);
    menu.settings().select(1, 0);
    check(!menu.settings().select(1, static_cast<int>(menu.settings().rows().size()) - 1) &&
              menu.settings().value("renderer") == 1,
          "die Maus wählt die Anzeigezeile nicht");
    const Image img = menu.paint(1280, 720, 1, sample_saves());
    check(img.width == 1280, "Reiter Grafik mit gesperrter Zeile gezeichnet");
}
