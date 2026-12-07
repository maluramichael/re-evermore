#include "game/session.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <format>
#include <utility>

#include "core/background.h"
#include "core/log.h"
#include "core/sha1.h"
#include "core/utf8.h"
#include "game/clock.h"
#include "game/devstate.h"
#include "game/headless.h"
#include "save/sram.h"

namespace evermore::game {
namespace {

using Seconds = std::chrono::duration<double>;

// Schluss eines kopflosen Laufs (HANDBUCH.md Abschnitt 29): Bild, Spielzeit und echte Dauer.
void log_headless(const char* what, const Game& game, std::size_t ticks, int logic_hz,
                  std::chrono::steady_clock::time_point begin) {
    const Scene& at = game.flow().scene();
    log_line(std::format("{}: {} bei Bild {}, {:.1f} s Spielzeit in {:.2f} s", what, at.name(), at.frame(),
                         static_cast<double>(ticks) / (logic_hz > 0 ? logic_hz : kDefaultLogicHz),
                         Seconds(std::chrono::steady_clock::now() - begin).count()));
}

// Tastenbelegung: unbeaufsichtigte Läufe lesen die ini nicht (HANDBUCH.md Abschnitt 10).
KeyMap key_map(const std::filesystem::path& exe_dir) {
    if (background_mode()) return KeyMap::defaults();
    std::vector<std::string> errors;
    KeyMap m = load_key_map((exe_dir / "evermore.ini").wstring(), errors);
    for (const std::string& e : errors) log_line("evermore.ini: " + e);
    return m;
}

// Alles am Ablauf, was nicht an -goto und -load hängt: Takt, Tasten, Plätze und Ton.
GameSetup game_setup(const SessionOptions& o, const GameData& data, GameAudio& audio) {
    GameSetup setup;
    setup.logic_hz = o.logic_hz;
    setup.keys = key_map(o.exe_dir);
    setup.devstate_dir = devstate_dir(o.exe_dir);
    // Plätze gehören zur ROM: SHA1 der kopflosen Bytes, wie rom/rom_check ihn bildet.
    setup.rom = sha1_hex(data.rom().data(), data.rom().size());
    setup.play_song = [&audio](int song) { audio.play(song); };
    setup.on_frame = [&audio](int frame) { audio.frame(frame); };
    setup.send_sound = [&audio](const SoundCommand& c) { audio.send(c.frame, c.cmd, c.p0, c.p1); };
    return setup;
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
        const Sram sram = o.sram.empty() ? Sram{} : load_sram(o.sram);
        s->data_ = std::make_unique<GameData>(std::move(o.rom), sram);
        std::string start;
        auto first = first_scene(*s->data_, o.rom_file, o.room, o.start, start, error);
        if (!first) return nullptr;
        s->audio_ = std::make_unique<GameAudio>(s->data_->rom());
        GameSetup setup = game_setup(o, *s->data_, *s->audio_);
        setup.start = std::move(start);
        // Beim Sprung kein Ton und kein Überspringen: Filme laufen dabei ohnehin ohne Bild, und ein Ziel darin darf
        // nicht übersprungen werden.
        const bool jumps = load.has_value() || o.goto_frame >= 0;
        setup.muted = jumps;
        setup.skip_intro = o.skip_intro && !jumps;
        s->logic_hz_ = o.logic_hz;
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

bool Session::jump(const std::optional<LoadSource>& load, int goto_frame, std::string& error) {
    const auto begin = std::chrono::steady_clock::now();
    if (load) {
        std::vector<std::uint16_t> inputs;
        if (!read_load(*load, game_->slots().rom(), game_->slots().start(), inputs, error)) return false;
        game_->restore(inputs, load->slot);
    }
    if (goto_frame >= 0 && !HeadlessRun(*game_, script_).play_to(goto_frame)) {
        error = "-goto: frame " + std::to_string(goto_frame) +
                " was not reached (before the starting point or too far), see evermore.log";
        return false;
    }
    log_headless("Sprung", *game_, game_->flow().ticks(), logic_hz_, begin);
    return true;
}

bool Session::shoot(std::span<const int> frames, const std::function<bool(int frame, const Image&)>& save) {
    const auto begin = std::chrono::steady_clock::now();
    const std::size_t before = game_->flow().ticks();
    HeadlessRun run(*game_, script_);
    for (const int frame : frames)
        if (!run.play_to(frame) || !save(frame, game_->picture())) return false;
    log_headless("Aufnahme", *game_, game_->flow().ticks() - before, logic_hz_, begin);
    return true;
}

void Session::run(Window& window, double quit_after) {
    // Erst hier: kopflose Läufe (-goto, -shots) spielen immer ein Logikbild je Durchlauf.
    game_->set_speed(speed_);
    if (script_) game_->set_before_step([this, hwnd = window.hwnd()](int frame) { script_->send(hwnd, frame); });
    FrameClock clock(logic_hz_);
    TickWaiter waiter;
    const auto begin = std::chrono::steady_clock::now();
    auto window_start = begin;
    int presented = 0;
    std::size_t ticks_at_window = game_->flow().ticks();
    const debug::KeyDown keys = [&window](int vk) { return window.key_down(vk); };
    while (window.pump()) {
        const auto now = std::chrono::steady_clock::now();
        if (quit_after >= 0 && Seconds(now - begin).count() >= quit_after) break;
        const int due = clock.due();
        game_->update(keys, due);
        if (due > 0) {
            window.present(game_->picture());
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
