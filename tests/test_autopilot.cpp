// Der Autopilot spielt den Slice in einem Lauf vom Einschalten an, nur mit Controller-Tasten (engine/autopilot,
// tests/playthrough/*.route, docs/durchspielen.md). Rot, wenn er nicht ankommt, eine Skript-VM anhält oder die Engine
// einen Zweig ohne Nachbau meldet. EVERMORE_PLAY_SHOTS: Ordner für die Bilder der Wegmarken (sonst .local/bin/
// autopilot), EVERMORE_PLAY_TO: nur die ersten so vielen Abschnitte.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "autopilot/autopilot.h"
#include "autopilot/route.h"
#include "autopilot/showcase.h"
#include "check.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game_support.h"
#include "gfx/png.h"
#include "platform/win32_util.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

std::filesystem::path route_folder() {
    return std::filesystem::path(__FILE__).parent_path() / "playthrough";
}

std::filesystem::path picture_folder() {
    if (const std::wstring v = environment_variable(L"EVERMORE_PLAY_SHOTS"); !v.empty()) return v;
    return std::filesystem::path(test::exe_dir()) / L"autopilot";
}

autopilot::Options options(std::vector<std::string>& pictures) {
    autopilot::Options o;
    o.route = route_folder();
    o.god_mode = true;
    const std::wstring to = environment_variable(L"EVERMORE_PLAY_TO");
    o.last_section = to.empty() ? 0 : static_cast<int>(std::wcstol(to.c_str(), nullptr, 10));
    const std::filesystem::path folder = picture_folder();
    std::filesystem::create_directories(folder);
    o.picture = [folder, &pictures](const std::string& name, const Image& img) {
        if (save_png(img, (folder / (name + ".png")).wstring())) pictures.push_back(name);
    };
    o.log = [](const std::string& line) { std::printf("     %s\n", line.c_str()); };
    return o;
}

}  // namespace

EVERMORE_TEST(autopilot_route_lines) {
    std::string error;
    const auto good = autopilot::parse_section(
        "t", "# Kommentar\nwalk 520 215 y limit=900\npress b until song 61  # Text\nexpect word 2865 2\n", error);
    check(good && good->goals.size() == 3, "drei Ziele aus vier Zeilen: " + error);
    if (!good || good->goals.size() != 3) return;
    const autopilot::Goal& walk = good->goals[0];
    check(walk.x == 520 && walk.y == 215 && !walk.x_first && walk.limit == 900, "walk mit Achse und Zeitgrenze");
    check(good->goals[1].condition.value == 61 && good->goals[1].limit == autopilot::kDefaultLimit,
          "press mit Bedingung, ohne limit die Vorgabe");
    check(good->goals[2].condition.address == 0x2865, "word mit Adresse hexadezimal");
    const auto exit = autopilot::parse_section("t", "walk 776 90 until map 92 limit=900\n", error);
    check(exit && exit->goals.size() == 1 && exit->goals[0].until && exit->goals[0].condition.value == 92,
          "walk mit until: die Bedingung beendet das Laufen: " + error);
    for (const char* bad :
         {"teleport 1 2", "walk 1", "press b song 61", "wait word 2865", "fight", "fight until", "ring alchemy",
          "walk 1 2 limit=0", "limit=5", "walk 1 2 until", "walk 1 2 z", "walk 1 2 y map 92"})
        check(!autopilot::parse_section("t", bad, error), std::string("abgelehnt: ") + bad);
    const auto gaps = autopilot::parse_section("t", "# warum\ngap Steuerung nach Typ ($8FCB75)\n", error);
    check(gaps && gaps->goals.empty() && gaps->known_gaps == std::vector<std::string>{"Steuerung nach Typ ($8FCB75)"},
          "gap ist eine bekannte Lücke mit wortgleicher Meldung, kein Ziel");
    error.clear();
    const auto route = autopilot::load_route(route_folder(), error);
    check(route && route->size() >= 6, "die Route des Slice ist lesbar: " + error);
}

// Gegenprobe: ein Ziel, das nie eintritt, macht den Lauf rot und endet an seiner Zeitgrenze.
EVERMORE_TEST_DATA(autopilot_gives_up_at_the_frame_limit) {
    const auto data = test::game_data(rom_dir);
    if (!data) return skip("keine Europa-ROM unter " + rom_dir);
    const std::filesystem::path folder = std::filesystem::path(test::exe_dir()) / L"autopilot-gegenprobe";
    std::filesystem::create_directories(folder);
    {
        FILE* f = nullptr;
        if (_wfopen_s(&f, (folder / L"01_nie.route").c_str(), L"wb") != 0 || !f)
            return check(false, "Route der Gegenprobe schreiben");
        std::fputs("wait map 126 limit=300\n", f);
        std::fclose(f);
    }
    autopilot::Options o;
    o.route = folder;
    const autopilot::Result r = autopilot::play(*data, o);
    check(!r.arrived() && r.frames == 300 && r.failure.find("300") != std::string::npos,
          std::format("nicht angekommen nach {} Bildern: {}", r.frames, r.failure));
    check(!r.state.empty(), "mit Angaben zur Stelle");
}

// Das Schaufenster, nur versteckt: Fenster ohne Fokus auf der Kachel, nicht dauerhaft oben, kein Hintergrundmodus
// nötig, jeder Schritt gezeichnet. Ohne Zeitgrenze in Sekunden: unter Last wird das Zeichnen langsam, die Route
// begrenzt den Lauf in Bildern.
EVERMORE_TEST_DATA(autopilot_showcase_hidden) {
    const auto data = test::game_data(rom_dir);
    if (!data) return skip("keine Europa-ROM unter " + rom_dir);
    autopilot::Options o;
    o.route = route_folder();
    o.last_section = 1;
    autopilot::ShowcaseOptions watch;
    watch.visible = false;
    watch.speed = autopilot::kMaxShowcaseSpeed;
    watch.window = Rect{40, 50, 640, 560};
    watch.linger = 0;
    bool seen = false;
    watch.opened = [&seen](HWND window) {
        seen = true;
        const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        RECT r{};
        GetWindowRect(window, &r);
        check((style & WS_EX_NOACTIVATE) != 0 && (style & WS_EX_TOPMOST) == 0, "ohne Fokus, nicht dauerhaft oben");
        check(!IsWindowVisible(window) && GetForegroundWindow() != window, "im Test versteckt");
        check(r.left == 40 && r.top == 50 && r.right - r.left == 640 && r.bottom - r.top == 560,
              "Außenmaß genau auf der Kachel");
    };
    const autopilot::Result r = autopilot::showcase(*data, o, watch);
    check(seen && r.arrived() && r.frames > 2000, std::format("erster Abschnitt gezeigt: {} Bilder", r.frames));
    check(autopilot::step_caption(7, 2) == "Schritt S7, Hilfen: 2" && autopilot::end_caption(r) == "fertig, Hilfen: 0",
          "Einblendung: Schritt und Hilfen, am Ende fertig");
    autopilot::ShowcaseOptions end;
    check(autopilot::lingering(end, 9.9) && !autopilot::lingering(end, 10.1), "Schlussbild rund 10 s, dann Ende");
    end.hold = true;
    check(autopilot::lingering(end, 3600), "-showcase-hold: offen bis zum Schließen");
    end.visible = false;
    check(!autopilot::lingering(end, 10.1), "versteckt hält nichts offen");
    autopilot::ShowcaseOptions film;
    check(autopilot::showcase_frame_seconds(60, film, false) == 1.0 / 60 &&
              autopilot::showcase_frame_seconds(60, film, true) == 1.0 / (60 * autopilot::kShowcaseFilmSpeed),
          "Filme im Zeitraffer, das Spiel im Originaltempo");
    using autopilot::showcase_speed_step;
    int speed = 1;
    std::string steps;
    for (int i = 0; i < 9; ++i, speed = showcase_speed_step(speed, 1)) steps += autopilot::speed_caption(speed) + " ";
    check(steps == "1x 2x 4x 8x 16x 32x 64x 128x max " && showcase_speed_step(speed, 1) == speed,
          "+ verdoppelt bis 128x, dann max: " + steps);
    check(showcase_speed_step(speed, -1) == 128 && showcase_speed_step(1, -1) == 1, "- halbiert, nie unter 1x");
    using autopilot::showcase_present_gap;
    check(showcase_present_gap(0.001) == 0.007 && showcase_present_gap(0.012) == 0.024 &&
              showcase_present_gap(1.0) == 0.25,
          "Pause nach dem Zeichnen: doppelte Zeichendauer, 7 ms bis 0,25 s");
    film.speed = autopilot::kShowcaseUnlocked;
    check(autopilot::showcase_frame_seconds(60, film, false) == 0.0, "max: ohne Warten");
    film.speed = 1;
    film.sound = true;
    check(autopilot::showcase_frame_seconds(60, film, true) == 1.0 / 60, "mit Ton kein Zeitraffer im Film");
}

EVERMORE_TEST_DATA(autopilot_plays_the_slice) {
    const auto data = test::game_data(rom_dir);
    if (!data) return skip("keine Europa-ROM unter " + rom_dir);
    std::vector<std::string> pictures;
    autopilot::Options o = options(pictures);
    // Ein Schnappschuss (Slots, F5/F10) am Ziel: die Karte spielt ihre Eingaben samt der Kartenwechsel nach.
    bool snapshot_equal = false;
    o.finished = [&snapshot_equal](const game::Game& game, const autopilot::Result&) {
        const game::Scene& now = game.flow().scene();
        if (now.kind() == game::SceneKind::Field)
            std::printf("     Schnappschuss: %zu Bilder nachgespielt\n",
                        static_cast<const game::FieldStage&>(now).replay_length());
        const auto copy = now.clone();
        snapshot_equal = copy->info().map == now.info().map && copy->frame() == now.frame() &&
                         copy->ppu().vram == now.ppu().vram && copy->ppu().cgram == now.ppu().cgram &&
                         copy->ppu().oam == now.ppu().oam;
    };
    const autopilot::Result r = autopilot::play(*data, o);
    if (o.last_section == 0) check(snapshot_equal, "ein Schnappschuss am Ziel zeigt dasselbe Bild");
    std::printf("     %lld Bilder in %.1f s, god_mode hat %d Mal den Tod verhindert, %zu Bilder in %s\n", r.frames,
                r.seconds, r.spared, pictures.size(), picture_folder().string().c_str());
    for (const std::string& gap : r.gaps) std::printf("     ohne Nachbau: %s\n", gap.c_str());
    for (const std::string& gap : r.known) std::printf("     bekannte Lücke: %s\n", gap.c_str());
    for (const std::string& gap : r.stale) std::printf("     nicht mehr gemeldet: %s\n", gap.c_str());
    check(r.arrived(), "der Autopilot kommt an" + (r.arrived() ? std::string() : ": " + r.failure + "\n" + r.state));
    check(r.gaps.empty(), std::format("kein neuer Zweig ohne Nachbau auf dem Weg ({} gemeldet)", r.gaps.size()));
    check(r.stale.empty(), "jede bekannte Lücke der Route kommt noch vor");
    check(r.spared == 0, std::format("ohne Hilfe durchgekommen, god_mode griff {} Mal ein", r.spared));
    if (o.last_section != 0) skip("EVERMORE_PLAY_TO: Schnappschuss am Ziel nur beim ganzen Lauf geprüft");
}
