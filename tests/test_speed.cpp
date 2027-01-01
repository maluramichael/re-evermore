// Schneller Einstieg zum Iterieren (engine/game/headless.h, engine/game/startup.h): -goto liefert denselben Zustand wie
// normales Durchspielen, -load denselben wie F9 nach F5, der Ton setzt erst an der Zielstelle ein, -keys @datei liest
// dieselbe Liste wie die Kommandozeile. Alles im Hintergrundmodus ohne Ton, Dateien nur in eigenen Ordnern neben dem
// Testprogramm.
#include "os_compat.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/background.h"
#include "core/sha1.h"
#include "game/devstate.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/headless.h"
#include "game/input.h"
#include "game/menu_stages.h"
#include "game/session.h"
#include "game/startup.h"
#include "game_support.h"
#include "platform/window.h"
#include "post_keys.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::FakeKeys;
using evermore::test::same_ppu;
using evermore::test::tap;

namespace {

// START im Titel wie im Slice-Orakel, dann ein Buchstabe und Enter: von der Namenseingabe in den Vorspann.
constexpr char kKeys[] = "2152:Enter:2,2300:Up,2310:S,2320:Enter";
constexpr int kTarget = 4000;  // mitten im Vorspann

// Eigener Ordner neben dem Testprogramm. Mit .local und .git darin liegen die Plätze einer Sitzung dort
// (game/devstate.h, devstate_dir) und nie bei denen des Entwicklers.
std::filesystem::path own_root(const std::string& name) {
    const auto dir = std::filesystem::path(evermore::test::exe_dir()) /
                     ("test-" + name + "-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir / ".local", ec);
    std::filesystem::create_directories(dir / ".git", ec);
    return dir;
}

SessionOptions session_options(const std::string& rom_dir, const std::filesystem::path& root) {
    set_background_mode(true);  // kein Ton, keine evermore.ini
    SessionOptions o;
    o.rom = evermore::test::load_europe_rom(rom_dir);
    o.rom_file = evermore::test::rom_file(rom_dir);
    o.exe_dir = root;
    return o;
}

// Normales Durchspielen: ein Logikbild je Durchlauf, Tasten über den Testkanal an ein Fenster.
std::unique_ptr<Game> played(const GameData& data, int frame) {
    auto game = std::make_unique<Game>(data, std::make_unique<BootStage>(data), GameSetup{});
    std::string error;
    auto script = KeyScript::parse(kKeys, error);
    WindowOptions wo;
    wo.visible = false;
    Window window(wo);
    game->set_before_step([&](int f) { script->send(evermore::test::post_to(window), f); });
    const debug::KeyDown keys = [&window](int vk) { return window.key_down(vk); };
    for (int i = 0; i < 20000 && game->flow().scene().frame() < frame; ++i) game->update(keys, 1);
    game->set_before_step({});
    return game;
}

bool same_state(const Flow& a, const Flow& b) {
    return a.scene().kind() == b.scene().kind() && a.scene().frame() == b.scene().frame() && a.inputs() == b.inputs() &&
           same_ppu(a.scene().ppu(), b.scene().ppu());
}

void check_mismatched_load(SessionOptions options, const std::filesystem::path& file) {
    DevState saved;
    check(load_devstate(file, saved), "read the slot header and inputs");
    ++saved.meta.frame;
    check(save_devstate(file, saved), "write a different end frame");
    options.load = file.wstring();
    std::string error;
    const bool refused = !Session::create(std::move(options), error);
    check(refused && error.find("REPLAY MISMATCH") != std::string::npos, "rejected legacy file: " + error);
}

}  // namespace

EVERMORE_TEST_DATA(speed_goto_like_playing) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    const auto normal = played(*data, kTarget);
    check(normal->flow().scene().kind() == SceneKind::Intro, "Vergleichslauf steht im Vorspann");
    const auto root = own_root("goto");
    for (const bool skip_intro : {false, true}) {  // der Launcher gibt -skipintro on mit
        SessionOptions o = session_options(rom_dir, root);
        o.keys = kKeys;
        o.goto_frame = kTarget;
        o.speed = 16;  // darf das Ziel nicht überschießen
        o.skip_intro = skip_intro;
        std::string error;
        const auto session = Session::create(std::move(o), error);
        if (!session) return check(false, "Sitzung mit -goto: " + error);
        check(same_state(session->game().flow(), normal->flow()),
              std::string("-goto: derselbe Stand wie durchgespielt, -skipintro ") + (skip_intro ? "on" : "off") +
                  ", Bild " + std::to_string(session->game().flow().scene().frame()));
    }
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
}

EVERMORE_TEST_DATA(speed_jump_is_silent) {
    // Während des Sprungs geht nichts an den Ton; danach genau einmal der Neubeginn mit dem Lied der Stelle.
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    evermore::test::SoundLog sound;
    GameSetup setup;
    setup.muted = true;
    setup.sound = &sound;
    Game game(*data, std::make_unique<BootStage>(*data), setup);
    std::string error;
    HeadlessRun run(game, KeyScript::parse(kKeys, error));
    check(run.play_to(kTarget), "Ziel erreicht");
    check(sound.resets == 0 && sound.songs.empty() && sound.steps == 0 && sound.commands.empty(),
          "stumm: weder Neubeginn noch Lied noch Schritt noch Kommando");
    game.unmute();
    check(sound.resets == 1 && sound.songs == std::vector<int>{game.flow().scene().song()} && sound.songs[0] > 0 &&
              sound.steps == 0 && sound.commands.empty(),
          "danach das Lied der Stelle " + std::to_string(game.flow().scene().song()) + ", alte Kommandos nicht");
}

EVERMORE_TEST_DATA(speed_load_like_f10) {
    const auto root = own_root("load");
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    GameSetup setup;
    setup.devstate_dir = devstate_dir(root);
    setup.start = "room 49";
    setup.rom = sha1_hex(data->rom().data(), data->rom().size());
    Game game(*data, std::make_unique<FieldStage>(*data->room(kPrologueMap), FieldStage::Start{}), setup);
    FakeKeys k;
    k.down[VK_RIGHT] = k.down[VK_DOWN] = true;
    for (int i = 0; i < 40; ++i) game.update(k.query(), 1);
    k.down[VK_RIGHT] = k.down[VK_DOWN] = false;
    tap(game, k, '3');
    tap(game, k, VK_F5);
    for (int i = 0; i < 20; ++i) game.update(k.query(), 1);
    tap(game, k, VK_F9);
    // Platznummer und Datei, jeweils ohne -room: der Start kommt aus dem Platz.
    for (const std::wstring& what : {std::wstring(L"3"), devstate_file(setup.devstate_dir, 3).wstring()}) {
        SessionOptions o = session_options(rom_dir, root);
        o.load = what;
        std::string error;
        const auto session = Session::create(std::move(o), error);
        if (!session) return check(false, "Sitzung mit -load: " + error);
        check(same_state(session->game().flow(), game.flow()),
              "-load " + std::string(what.size() == 1 ? "3" : "<datei>") + ": derselbe Stand wie F9 nach F5");
        if (what.size() == 1)
            check(session->game().slots().at(3).memory.has_value() && session->game().debug_state().slot == 3,
                  "Platz 3 liegt im Speicher und ist gewählt");
    }
    std::string error;
    SessionOptions o = session_options(rom_dir, root);
    o.load = L"7";
    bool refused = !Session::create(std::move(o), error);
    check(refused && error.find("-load") == 0, "leerer Platz: " + error);
    o = session_options(rom_dir, root);
    o.load = L"3";
    o.room = 16;
    refused = !Session::create(std::move(o), error);
    check(refused && error.find("room 49") != std::string::npos, "anderer Start, Meldung nennt den nötigen: " + error);
    o = session_options(rom_dir, root);
    o.load = L"3";
    o.goto_frame = 0;  // liegt vor dem geladenen Stand
    refused = !Session::create(std::move(o), error);
    check(refused && error.find("-goto") == 0, "-goto vor dem Stand: " + error);
    check_mismatched_load(session_options(rom_dir, root), devstate_file(setup.devstate_dir, 3));
    std::ofstream(root / "fremd.txt", std::ios::binary)
        << "re-evermore devstate 3\nstart checkpoint ..\\..\\x\nrom " << setup.rom << "\ninputs 0\n";
    o = session_options(rom_dir, root);
    o.load = (root / "fremd.txt").wstring();
    refused = !Session::create(std::move(o), error);
    check(refused && error.find("plain checkpoint") != std::string::npos, "Pfad statt Prüfpunkt: " + error);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
}

EVERMORE_TEST(speed_key_list_file_and_adopted_start) {
    const auto root = own_root("keys");
    std::ofstream(root / "k.txt", std::ios::binary) << "\xEF\xBB\xBF" << "10:Enter:2,20:Up\r\n30:S\n\n";
    std::string error;
    const auto list = read_key_list(root / "k.txt", error);
    check(list && KeyScript::parse(*list, error).has_value(), "BOM, Zeilen und Kommas gemischt gelesen: " + error);
    check(list && list->find("10:Enter:2,20:Up") == 0 && list->find("30:S") != std::string::npos, "alle Einträge da");
    check(!read_key_list(root / "fehlt.txt", error) && error.find("fehlt.txt") != std::string::npos,
          "fehlende Datei: Fehler mit Pfad");
    std::ofstream(root / "gross.txt", std::ios::binary) << std::string((1 << 20) + 1, ',');
    check(!read_key_list(root / "gross.txt", error), "über 1 MiB: abgelehnt");
    std::optional<int> room;
    std::string checkpoint;
    adopt_start("room 16", room, checkpoint);
    check(room == 16 && checkpoint.empty(), "room 16 übernommen");
    room.reset();
    adopt_start("checkpoint 72-erste-spielbare-karte", room, checkpoint);
    check(!room && checkpoint == "72-erste-spielbare-karte", "Prüfpunkt übernommen");
    checkpoint.clear();
    adopt_start("boot", room, checkpoint);
    adopt_start("room 999", room, checkpoint);
    check(!room && checkpoint.empty(), "boot und unbekannte Karte: Einschalten");
    for (const char* name : {"..", "..\\..\\x", "a/b", "a\\b", "C:x", "\\\\server\\freigabe", "x.", "x ", ""}) {
        const bool refused = !adopt_start(std::string("checkpoint ") + name, room, checkpoint);
        check(refused && checkpoint.empty() && !room, std::string("Prüfpunkt abgelehnt: \"") + name + "\"");
    }
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
}

// F9 aus dem Speicher (Szene klonen) muss weiterlaufen wie das Original: Michaels Platz 1 (Dorf, Karte 37), falls da.
EVERMORE_TEST_DATA(speed_memory_load_continues_like_the_original) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europa-ROM geladen");
    const auto file = std::filesystem::absolute(rom_dir).parent_path() / "devstates" / "slot1.txt";
    DevState st;
    if (!load_devstate(file, st) || st.start != "boot") return evermore::test::skip("kein Platz 1 vom Start boot");
    Flow a(*data, std::make_unique<BootStage>(*data), IntroSeam{});
    a.replay(st.inputs);
    Flow b(*data, std::make_unique<BootStage>(*data), IntroSeam{});
    b.load(a.save());
    check(same_state(a, b), "geklont: derselbe Stand");
    int diverged = -1;
    for (int i = 0; i < 900 && diverged < 0; ++i) {
        // gehen und die Aktionstaste antippen, abwechselnd nach rechts, unten, links, oben
        std::uint16_t pad = 0;
        const int phase = (i / 120) % 4;
        pad |= phase == 0 ? 0x0100 : phase == 1 ? 0x0400 : phase == 2 ? 0x0200 : 0x0800;
        if (i % 20 < 2) pad |= 0x0080;
        a.step(pad);
        b.step(pad);
        if (!same_ppu(a.scene().ppu(), b.scene().ppu())) diverged = i;
    }
    check(diverged < 0, "nach F9 läuft das Spiel Bild für Bild wie das Original (erste Abweichung: Bild " +
                            std::to_string(diverged) + ")");
}
