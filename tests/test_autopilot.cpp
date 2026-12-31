// Der Autopilot spielt den Slice in einem Lauf vom Einschalten an, nur mit Controller-Tasten (engine/autopilot,
// tests/playthrough/*.route, docs/durchspielen.md). Rot, wenn er nicht ankommt, eine Skript-VM anhält oder die Engine
// einen Zweig ohne Nachbau meldet. EVERMORE_PLAY_SHOTS: Ordner für die Bilder der Wegmarken (sonst .local/bin/
// autopilot), EVERMORE_PLAY_TO: nur die ersten so vielen Abschnitte.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "core/format.h"

#include "autopilot/autopilot.h"
#include "autopilot/pathfind.h"
#include "autopilot/record.h"
#include "autopilot/route.h"
#include "autopilot/showcase.h"
#include "check.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game_support.h"
#include "os_compat.h"
#include "picture_file.h"
#include "platform/win32_util.h"
#include "text/language.h"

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

EVERMORE_TEST(autopilot_route_refuses_bad_lines) {
    std::string error;
    for (const char* bad : {"teleport 1 2",
                            "walk 1",
                            "press b song 61",
                            "wait word 2865",
                            "fight",
                            "fight until",
                            "ring alchemy",
                            "walk 1 2 limit=0",
                            "limit=5",
                            "walk 1 2 until",
                            "walk 1 2 z",
                            "walk 1 2 y map 92",
                            "only",
                            "only map",
                            "trade",
                            "trade sword",
                            "trade petals 0",
                            "use petals nectar",
                            "talk",
                            "talk 30",
                            "heal petals",
                            "heal petals 0",
                            "heal sword 18",
                            "cross 1 2 3",
                            "cross 1 2 3 x",
                            "avoid",
                            "avoid exits",
                            "fight from 192 164 up",
                            "fight from 192 164 until song 40",
                            "fight from 192 164 b until song 40",
                            "fight from 192 up until song 40"})
        check(!autopilot::parse_section("t", bad, error), std::string("abgelehnt: ") + bad);
}

EVERMORE_TEST(autopilot_route_heal_avoid_cross) {
    std::string error;
    const auto careful = autopilot::parse_section(
        "t", "heal petals 18\navoid triggers\ntrade petals 5\ncross 352 744 352 790 limit=6000\n", error);
    check(careful && careful->goals.size() == 4 && careful->goals[0].verb == autopilot::Verb::Heal &&
              careful->goals[0].count == 18 && careful->goals[1].verb == autopilot::Verb::Avoid &&
              careful->goals[2].count == 5 && careful->goals[3].verb == autopilot::Verb::Cross &&
              careful->goals[3].edge == autopilot::Point{352, 744} && careful->goals[3].y == 790 &&
              careful->goals[3].limit == 6000,
          "heal below so many hit points, trade several, cross from the edge to the other side: " + error);
}

EVERMORE_TEST(autopilot_route_fight_from) {
    std::string error;
    const auto s = autopilot::parse_section("t", "fight from 192 164 up until song 40\nfight until song 26\n", error);
    check(s && s->goals.size() == 2, "both kinds of fight: " + error);
    if (!s || s->goals.size() != 2) return;
    const autopilot::Goal& boss = s->goals[0];
    check(boss.stand && boss.x == 192 && boss.y == 164 && boss.button == Pad::Up && boss.condition.value == 40,
          "fight from: place, direction and condition");
    check(!s->goals[1].stand && s->goals[1].condition.value == 26, "fight without from goes after the enemies");
}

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
    const auto branch = autopilot::parse_section("t", "only map 81\nfight until no-enemies\n", error);
    check(branch && branch->goals.size() == 2 && branch->goals[0].verb == autopilot::Verb::Only &&
              branch->goals[1].condition.kind == autopilot::Condition::Kind::NoEnemies,
          "only verzweigt, no-enemies ist eine Bedingung: " + error);
    const auto choice = autopilot::parse_section("t", "press b until choice\n", error);
    check(choice && choice->goals[0].condition.kind == autopilot::Condition::Kind::Choice,
          "choice is a condition: " + error);
    const auto items = autopilot::parse_section("t", "trade petals\nuse nectar\ntalk 3\n", error);
    check(items && items->goals.size() == 3 && items->goals[2].figure == 3 &&
              items->goals[0].verb == autopilot::Verb::Trade && items->goals[0].value == 0 &&
              items->goals[1].verb == autopilot::Verb::Use && items->goals[1].value == 1,
          "trade and use name an item of the inventory, talk a figure: " + error);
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
          evermore::format("nicht angekommen nach {} Bildern: {}", r.frames, r.failure));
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
#ifdef _WIN32
        const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        RECT r{};
        GetWindowRect(window, &r);
        check((style & WS_EX_NOACTIVATE) != 0 && (style & WS_EX_TOPMOST) == 0, "ohne Fokus, nicht dauerhaft oben");
        check(!IsWindowVisible(window) && GetForegroundWindow() != window, "im Test versteckt");
        check(r.left == 40 && r.top == 50 && r.right - r.left == 640 && r.bottom - r.top == 560,
              "Außenmaß genau auf der Kachel");
#else
        (void)window;  // Fensterstile und Außenmaß prüft nur der Windows-Lauf
#endif
    };
    const autopilot::Result r = autopilot::showcase(*data, o, watch);
    check(seen && r.arrived() && r.frames > 2000, evermore::format("erster Abschnitt gezeigt: {} Bilder", r.frames));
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

EVERMORE_TEST(recorded_picture_fills_16_by_9) {
    const Image wide = autopilot::record_picture(Image(kWide16By9, kSnesHeight, 0xFF808080u), "S1");
    check(wide.width == kWide16By9 && wide.height == kSnesHeight, "Videobild 398x224");
    check(wide.at(0, 100) == 0xFF808080u && wide.at(kWide16By9 - 1, 100) == 0xFF808080u, "Breitbild ohne Rand");
    check(wide.at(kWide16By9 - 1, 0) != 0xFF808080u, "Einblendung oben rechts");
    const Image narrow = autopilot::record_picture(Image(kSnesWidth, kSnesHeight, 0xFF808080u), "S1");
    check(narrow.at(71, 100) == 0xFF808080u && narrow.at(71 + kSnesWidth - 1, 100) == 0xFF808080u,
          "schmales Bild mittig, unverzerrt");
    check(narrow.at(70, 100) == 0xFF404040u && narrow.at(71 + kSnesWidth, 100) == 0xFF404040u,
          "daneben der abgedunkelte unscharfe Rand");
}

// Aufnahme des ersten Abschnitts (Einschalten bis Titel): ein Video mit Bild und Ton, keine Reste daneben.
EVERMORE_TEST_DATA(autopilot_records_a_video) {
    const auto data = test::game_data(rom_dir);
    if (!data) return skip("keine Europa-ROM unter " + rom_dir);
    autopilot::Options o;
    o.route = route_folder();
    o.god_mode = true;
    o.last_section = 1;
    const std::filesystem::path file = std::filesystem::path(test::exe_dir()) / L"record-test.mp4";
    const autopilot::Result r = autopilot::record(*data, o, file, {kWide16By9, WideHud::Edges, 1});
    if (r.failure.find("does not start") != std::string::npos) return skip("ffmpeg fehlt im Suchpfad");
    check(r.arrived(), "die Aufnahme kommt an: " + r.failure);
    check(std::ifstream(file, std::ios::binary | std::ios::ate).tellg() > 10000, "das Video liegt da");
    std::error_code ec;
    check(!std::filesystem::exists(file.wstring() + L".audio.s16le") &&
              !std::filesystem::exists(file.wstring() + L".video.mkv"),
          "Zwischendateien sind weg");
    std::filesystem::remove(file, ec);
}

// Deutsch, zwei Bilder später gestartet: Targeting öffnet im Ringmenü nicht, weil kein Gegner im Bild steht (#3884).
EVERMORE_TEST_DATA(autopilot_waits_for_a_target_in_the_ring) {
    const auto data = test::game_data(rom_dir);
    if (!data) return skip("keine Europa-ROM unter " + rom_dir);
    const auto languages = find_text_languages(data->rom(), rom_dir);
    const std::filesystem::path folder = std::filesystem::path(test::exe_dir()) / L"autopilot-spaeter";
    std::filesystem::create_directories(folder);
    for (const auto& file : std::filesystem::directory_iterator(route_folder())) {
        std::ifstream in(file.path(), std::ios::binary);
        std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        const std::string name = file.path().filename().string();
        if (name == "01_start.route") text.replace(text.find("step 2"), 6, "step 2\nwait frames 2");
        std::ofstream(folder / file.path().filename(), std::ios::binary) << text;
    }
    autopilot::Options o;
    o.route = folder;
    o.god_mode = true;
    o.last_section = 5;
    select_text_language(languages, "german");
    const autopilot::Result r = autopilot::play(*data, o);
    select_text_language(languages, "");
    if (languages.empty()) return skip("keine deutsche ROM neben der europäischen");
    check(r.arrived(), "bis zum Ende des ersten Kampfs: " + r.failure);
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
    check(r.gaps.empty(), evermore::format("kein neuer Zweig ohne Nachbau auf dem Weg ({} gemeldet)", r.gaps.size()));
    check(r.stale.empty(), "jede bekannte Lücke der Route kommt noch vor");
    // The fight against Thraxx costs more hit points than the items of the way give back.
    for (const auto& [section, helps] : r.helped)
        check(section == "13_thraxx",
              evermore::format("{}: played without help, god mode helped {} times", section, helps));
    if (o.last_section != 0) skip("EVERMORE_PLAY_TO: Schnappschuss am Ziel nur beim ganzen Lauf geprüft");
}

// Nahkampf (fight ohne Bazooka): im Hinterhalt der Raptoren weicht der Junge aus, schlägt bei voller Leiste und
// überlebt. Ohne Hilfe, god_mode greift dort nicht.
EVERMORE_TEST_DATA(autopilot_melee_beats_the_raptors) {
    const auto data = test::game_data(rom_dir);
    if (!data) return skip("keine Europa-ROM unter " + rom_dir);
    const std::filesystem::path folder = std::filesystem::path(test::exe_dir()) / L"autopilot-raptoren";
    std::filesystem::create_directories(folder);
    for (const auto& file : std::filesystem::directory_iterator(route_folder()))
        if (const std::string name = file.path().filename().string(); name < "08")
            std::filesystem::copy_file(file.path(), folder / file.path().filename(),
                                       std::filesystem::copy_options::overwrite_existing);
    std::ofstream(folder / "08_kampf.route", std::ios::binary)
        << "step 12\nwalk 232 200 y until frames 200 limit=600\npress b until frames 600 limit=700\n"
           "fight until frames 12000 limit=12100\nexpect map 92\n";
    autopilot::Options o;
    o.route = folder;
    o.god_mode = true;
    const autopilot::Result r = autopilot::play(*data, o);
    check(r.arrived(), "der Junge steht am Ende noch im Dschungel: " + r.failure);
}

namespace {

// Erfundene Karte: 200 x 200 Pixel, eine Wand bei x = 100 von y = 0 bis 150 mit Lücke darunter.
bool wall_map_free(int x, int y) {
    return x < 96 || x >= 104 || y >= 150;
}

}  // namespace

EVERMORE_TEST(autopilot_pathfinding_goes_around_a_wall) {
    const autopilot::Area area{0, 0, 200, 200};
    const auto path = autopilot::find_path(wall_map_free, {20, 20}, {180, 20}, {8, area});
    check(path.has_value(), "ein Weg um die Wand existiert");
    if (!path) return;
    check(path->back() == autopilot::Point{180, 20}, "der Weg endet genau auf dem Ziel");
    check(path->size() <= 4, "wenige Ecken statt einer Treppe: " + std::to_string(path->size()));
    autopilot::Point at{20, 20};
    bool axes = true, clear = true;
    for (const autopilot::Point p : *path) {
        axes = axes && (p.x == at.x || p.y == at.y);
        for (int t = 0; t <= 20; ++t)
            clear = clear && wall_map_free(at.x + (p.x - at.x) * t / 20, at.y + (p.y - at.y) * t / 20);
        at = p;
    }
    check(axes, "jede Teilstrecke läuft auf einer Achse");
    check(clear, "keine Teilstrecke trifft die Wand");
    check(!autopilot::find_path([](int x, int) { return x < 96 || x >= 104; }, {20, 20}, {180, 20}, {8, area}),
          "ganz zugemauert: kein Weg");
    // A door one pixel wide at x = 53, off the lattice of 8 that starts at 20.
    const auto door = [](int x, int y) { return y >= 100 || (x == 53 && y >= 84); };
    const auto inside = autopilot::find_path(door, {20, 120}, {53, 84}, {8, area});
    check(inside && inside->back() == autopilot::Point{53, 84} && inside->size() >= 2 &&
              (*inside)[inside->size() - 2].x == 53,
          "a door narrower than the lattice is entered in its line");
    const auto here = autopilot::find_path(wall_map_free, {20, 20}, {20, 20}, {8, area});
    check(here && here->empty(), "schon am Ziel: leerer Weg");
}

EVERMORE_TEST(autopilot_route_goto_and_points) {
    std::string error;
    const auto s =
        autopilot::parse_section("t", "point huette 300 120\ngoto huette limit=900\ngoto 10 20 until map 5\n", error);
    check(s && s->goals.size() == 2, "point ist keine Zeile des Laufs: " + error);
    if (!s || s->goals.size() != 2) return;
    check(s->goals[0].verb == autopilot::Verb::Goto && s->goals[0].x == 300 && s->goals[0].y == 120 &&
              s->goals[0].limit == 900,
          "goto mit Wegpunkt");
    check(s->goals[1].x == 10 && s->goals[1].until && s->goals[1].condition.value == 5, "goto mit Zahlen und until");
    const auto exits = autopilot::parse_section("t", "goto exit 2 until map 92\ngoto object 0\n", error);
    check(exits && exits->goals.size() == 2 && exits->goals[0].trigger == 2 && !exits->goals[0].object &&
              exits->goals[1].trigger == 0 && exits->goals[1].object,
          "goto exit und goto object nennen einen Auslöser der Karte: " + error);
    for (const char* bad : {"goto", "goto nirgends", "goto 1", "point a 1", "goto 1 2 map 5", "goto exit",
                            "goto exit x", "goto object -1", "goto figure 30"})
        check(!autopilot::parse_section("t", bad, error), std::string("abgelehnt: ") + bad);
}
