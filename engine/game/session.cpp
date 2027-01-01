#include "game/session.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <utility>
#include "core/format.h"

#include "core/background.h"
#include "core/log_line.h"
#include "core/sha1.h"
#include "core/utf8.h"
#include "debug/menu_entries.h"
#include "game/clock.h"
#include "game/devstate.h"
#include "game/headless.h"
#include "game/menu_ui.h"
#include "platform/data_paths.h"
#include "re/menu_standard.h"
#include "re/user_dir.h"
#include "save/sram.h"

namespace evermore::game {
namespace {

// Weitere Sprachen aus den ROMs neben der geladenen. Hintergrundläufe haben kein Menü: dort nur auf -lang hin suchen.
std::vector<TextLanguage> languages_beside(Bytes base, const std::filesystem::path& rom_file, const std::string& lang) {
    if (rom_file.empty() || (background_mode() && lang.empty())) return {};
    return find_text_languages(base, rom_file.parent_path());
}

using Seconds = std::chrono::duration<double>;

// Schluss eines kopflosen Laufs (HANDBUCH.md Abschnitt 29): Bild, Spielzeit und echte Dauer.
void log_headless(const char* what, const Game& game, std::size_t ticks, int logic_hz,
                  std::chrono::steady_clock::time_point begin) {
    const Scene& at = game.flow().scene();
    log_line(evermore::format("{}: {} bei Bild {}, {:.1f} s Spielzeit in {:.2f} s", what, at.name(), at.frame(),
                              static_cast<double>(ticks) / (logic_hz > 0 ? logic_hz : kDefaultLogicHz),
                              Seconds(std::chrono::steady_clock::now() - begin).count()));
}

// Tastenbelegung: unbeaufsichtigte Läufe lesen die ini nicht (HANDBUCH.md Abschnitt 10).
KeyMap key_map(const std::filesystem::path& exe_dir) {
    if (background_mode()) return KeyMap::defaults();
    std::vector<std::string> errors;
    KeyMap m = load_key_map(
        std::filesystem::u8path(re::data_file(kAppId, exe_dir.u8string(), "evermore.ini")).wstring(), errors);
    for (const std::string& e : errors) log_line("evermore.ini: " + e);
    return m;
}

// evermore.ini [sound], unless the start overrides it. Unattended runs read no ini.
Volumes start_volumes(const SessionOptions& o) {
    Volumes stored;
    if (!background_mode()) {
        // The rows of the tab Sound, so the start and the menu read a value the same way.
        re::menu::Menu rows(re::menu::volume_entries("sound", {"master", "music", "sfx"}), {});
        rows.load(debug::ini_store(
            std::filesystem::u8path(re::data_file(kAppId, o.exe_dir.u8string(), "evermore.ini")).wstring()));
        stored = {rows.value("master_volume"), rows.value("music_volume"), rows.value("sfx_volume")};
    }
    return o.volumes.over(stored);
}

// Alles am Ablauf, was nicht an -goto und -load hängt: Takt, Tasten, Plätze und Ton.
GameSetup game_setup(const SessionOptions& o, const GameData& data, GameAudio& audio) {
    GameSetup setup;
    setup.logic_hz = o.logic_hz;
    setup.god_mode = o.god_mode;
    setup.keys = key_map(o.exe_dir);
    setup.devstate_dir = devstate_dir(o.exe_dir);
    // Plätze gehören zur ROM: SHA1 der kopflosen Bytes, wie rom/rom_check ihn bildet.
    setup.rom = sha1_hex(data.rom().data(), data.rom().size());
    setup.sound = &audio;
    return setup;
}

// Anfangswerte der Einstellungen im Menü: was der Start gewählt hat; die Menütaste setzt run() aus dem Spiel.
MenuStart menu_start(const SessionOptions& o) {
    MenuStart start;
    start.widescreen = o.wide;
    start.hud_inset = o.hud_inset;
    start.ui_scale = o.ui_scale;
    start.logic_hz = o.logic_hz;
    start.skip_intro = o.skip_intro;
    start.integer_scale = o.integer_scale;
    start.black_borders = o.black_borders;
    start.developer = o.cheats;
    // Background runs keep the menu shut; a test of the real program may open it.
    start.allow_in_background = std::getenv("EVERMORE_MENU_TEST") != nullptr;
    start.exe_dir = o.exe_dir;
    return start;
}

Sram load_default_save(const std::filesystem::path& exe_dir, std::filesystem::path& write_file) {
    write_file = std::filesystem::u8path(re::data_file(kAppId, exe_dir.u8string(), "evermore.srm"));
    std::error_code ec;
    const bool stored = std::filesystem::exists(write_file, ec);
    const Sram sram = stored ? load_sram(write_file) : Sram{};
    if (!re::dir_writable(write_file.parent_path().u8string()))
        write_file = std::filesystem::u8path(re::data_dir(kAppId, exe_dir.u8string())) / "evermore.srm";
    return sram;
}

Sram load_save(const SessionOptions& options, std::filesystem::path& save_file) {
    save_file = options.sram;
    const bool default_save = save_file.empty() && options.keys.empty() && options.load.empty() &&
                              options.start.empty() && !options.room && options.goto_frame < 0;
    if (default_save) return load_default_save(options.exe_dir, save_file);
    std::error_code ec;
    return !save_file.empty() || std::filesystem::exists(save_file, ec) ? load_sram(save_file) : Sram{};
}

}  // namespace

bool Session::read_keys(const SessionOptions& o, std::string& error) {
    std::string text = o.keys;
    if (!o.keys_file.empty()) {
        const auto list = read_key_list(o.keys_file, error);
        if (!list) return false;
        text = *list;
    }
    if (text.empty()) return true;
    script_ = KeyScript::parse(text, error);
    return script_.has_value();
}

std::unique_ptr<Session> Session::create(SessionOptions o, std::string& error) {
    auto s = std::make_unique<Session>(Key{});
    try {
        if (!s->read_keys(o, error)) return nullptr;
        std::optional<LoadSource> load;
        if (!o.load.empty()) {
            load.emplace();
            if (!find_load(o.load, devstate_dir(o.exe_dir), *load, error)) return nullptr;
            if (o.start.empty() && !o.room && !adopt_start(load->start, o.room, o.start)) {
                error = "-load: " + narrow(load->file.wstring()) + " names no plain checkpoint folder";
                return nullptr;
            }
        }
        // Ohne -sram bekommt nur ein gewöhnlicher Start die eigene Datei: Testläufe mit vorgegebenen Tasten oder
        // Sprüngen spielen immer ohne Spielstand.
        const Sram sram = load_save(o, s->save_file_);
        s->data_ = std::make_unique<GameData>(std::move(o.rom), sram);
        s->languages_ = languages_beside(s->data_->rom(), o.rom_file, o.language);
        select_text_language(s->languages_, o.language);
        std::string start;
        auto first = first_scene(*s->data_, o.rom_file, o.room, o.start, start, error);
        if (!first) return nullptr;
        s->audio_ = std::make_unique<GameAudio>(s->data_->rom(), true, o.logic_hz);
        GameSetup setup = game_setup(o, *s->data_, *s->audio_);
        setup.start = std::move(start);
        // Beim Sprung kein Ton und kein Überspringen: Filme laufen dabei ohnehin ohne Bild, und ein Ziel darin darf
        // nicht übersprungen werden.
        const bool jumps = load.has_value() || o.goto_frame >= 0;
        setup.muted = jumps;
        setup.skip_intro = o.skip_intro && !jumps;
        if (!o.menu_key.empty()) {
            const int vk = key_code(o.menu_key);
            setup.keys.set_menu(vk);
            if (vk < 0) {
                error = "-menukey: unknown key name: " + o.menu_key;
                return nullptr;
            }
        }
        s->logic_hz_ = o.logic_hz;
        s->prepare_menu(o);
        s->speed_ = o.speed;
        s->game_ = std::make_unique<Game>(*s->data_, std::move(first), std::move(setup));
        log_line(std::string("Ablauf: Start ") + s->game_->flow().scene().name() + ", Logik " +
                 std::to_string(o.logic_hz) + " Hz, Ton " + (s->audio_->audible() ? "an" : "aus"));
        if (jumps) {
            if (!s->jump(load, o.goto_frame, error)) return nullptr;
            s->game_->set_skip_intro(o.skip_intro);
            s->game_->unmute();
        }
    } catch (const std::exception& e) {
        error = e.what();
        return nullptr;
    }
    return s;
}

void Session::prepare_menu(const SessionOptions& o) {
    menu_start_ = menu_start(o);
    menu_start_.languages = languages_;
    menu_start_.volumes = start_volumes(o);
    menu_start_.apply_volumes = [audio = audio_.get()](const Volumes& v) { audio->set_volumes(v); };
    audio_->set_volumes(menu_start_.volumes);
}

void Session::keep_saves(bool was_loading) {
    // Das Nachspielen eines Entwicklerplatzes speichert noch einmal, was damals gespeichert wurde: nicht auf die
    // Platte.
    if (was_loading || game_->loading()) {
        written_ = data_->saves();
        return;
    }
    if (data_->saves() == written_ || save_file_.empty()) return;
    written_ = data_->saves();
    try {
        save_sram(save_file_, data_->card());
        log_line("Spielstand geschrieben: " + narrow(save_file_.wstring()));
    } catch (const std::exception& e) {
        log_line(std::string("Spielstand nicht geschrieben: ") + e.what());
    }
}

bool Session::jump(const std::optional<LoadSource>& load, int goto_frame, std::string& error) {
    const auto begin = std::chrono::steady_clock::now();
    if (load) {
        DevState state;
        if (!read_load(*load, game_->slots().rom(), game_->slots().start(), state, error)) return false;
        if (const char* reason = game_->restore_slot(state, load->slot)) {
            error = "-load: " + narrow(load->file.wstring()) + ": " + reason;
            return false;
        }
    }
    if (goto_frame >= 0 && !HeadlessRun(*game_, script_).play_to(goto_frame)) {
        error = "-goto: frame " + std::to_string(goto_frame) +
                " was not reached (before the starting point or too far), see evermore.log";
        return false;
    }
    written_ = data_->saves();  // was beim Nachspielen gespeichert wurde, kommt nicht auf die Platte
    log_headless("Sprung", *game_, game_->flow().ticks(), logic_hz_, begin);
    return true;
}

WideSpec Session::shot_spec() const {
    return {menu_start_.widescreen ? kWide16By9 : 0, menu_start_.hud_inset, menu_start_.ui_scale};
}

bool Session::shoot(evermore::span<const int> frames, const std::function<bool(int frame, const Image&)>& save) {
    const auto begin = std::chrono::steady_clock::now();
    const std::size_t before = game_->flow().ticks();
    HeadlessRun run(*game_, script_);
    for (const int frame : frames)
        if (!run.play_to(frame) || !save(frame, game_->picture(shot_spec()))) return false;
    log_headless("Aufnahme", *game_, game_->flow().ticks() - before, logic_hz_, begin);
    return true;
}

void Session::run(Window& window, double quit_after, bool gamepad) {
    // Erst hier: kopflose Läufe (-goto, -shots) spielen immer ein Logikbild je Durchlauf.
    game_->set_speed(speed_);
    Game::GamepadReader read;
    if (script_)
        game_->set_before_step([this, &window](int frame) {
            script_->send([&window](int vk, bool down) { window.post_key(vk, down); }, frame);
        });
    else if (gamepad && !background_mode())
        read = [&window] { return window.read_gamepad(); };
    FrameClock clock(logic_hz_);
    TickWaiter waiter;
    const auto begin = std::chrono::steady_clock::now();
    auto window_start = begin;
    int presented = 0;
    std::size_t ticks_at_window = game_->flow().ticks();
    const debug::KeyDown keys = [&window](int vk) { return window.key_down(vk); };
    menu_start_.menu_key = game_->menu_key();
    MenuUi menu(*game_, window, menu_start_);
    while (window.pump()) {
        const auto now = std::chrono::steady_clock::now();
        if (quit_after >= 0 && Seconds(now - begin).count() >= quit_after) break;
        const int due = clock.due();
        const bool was_loading = game_->loading();
        menu.update(keys);
        game_->set_spell_target_width(menu.spell_target_width());
        game_->update(menu.filter(keys), due, read);
        keep_saves(was_loading);
        if (due > 0) {
            window.present(game_->picture(menu.wide_spec()), menu.overlay());
            ++presented;
        }
        if (const double span = Seconds(now - window_start).count(); span >= 1.0) {
            // Vorzeichenbehaftet: nach F8 oder F9 kann der Zähler kleiner sein als zu Beginn des Fensters.
            const auto ticks = game_->flow().ticks();
            const auto done = static_cast<long long>(ticks) - static_cast<long long>(ticks_at_window);
            game_->set_rates(presented / span, static_cast<double>(std::max(0LL, done)) / span);
            presented = 0;
            ticks_at_window = ticks;
            window_start = now;
        }
        waiter.wait(clock.ms_to_next());
    }
    const Scene& end = game_->flow().scene();
    log_line(std::string("Ablauf: Ende in ") + end.name() + " bei Bild " + std::to_string(end.frame()) + " nach " +
             std::to_string(game_->flow().ticks()) + " Logikbildern");
}

}  // namespace evermore::game
