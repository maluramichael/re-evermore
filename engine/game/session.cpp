#include "game/session.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

#include "core/background.h"
#include "core/log.h"
#include "core/sha1.h"
#include "game/checkpoint.h"
#include "game/clock.h"
#include "game/devstate.h"
#include "game/field_stage.h"
#include "game/menu_stages.h"
#include "save/sram.h"

namespace evermore::game {
namespace {

using Seconds = std::chrono::duration<double>;
// Höchstens so viele Logikbilder spielt eine Aufnahme (-shot-at), gut 30 Minuten Spiel mit 60 Hz.
constexpr int kMaxShotSteps = 120000;

std::unique_ptr<Scene> first_scene(GameData& data, const SessionOptions& o, std::string& start, std::string& error) {
    if (!o.start.empty()) {
        const auto root = oracle_root(o.rom_file);
        const auto dir = find_checkpoint(root, o.start);
        if (dir.empty()) {
            error = "-start: checkpoint " + o.start + " not found under " + root.string();
            return nullptr;
        }
        start = "checkpoint " + dir.filename().string();
        return scene_from_checkpoint(data, dir, error);
    }
    if (o.room) {
        data.load_room(*o.room);
        start = "room " + std::to_string(*o.room);
        return std::make_unique<FieldStage>(*data.room(*o.room), FieldStage::Start{});
    }
    start = "boot";
    return std::make_unique<BootStage>(data);
}

// Tastenbelegung: unbeaufsichtigte Läufe lesen die ini nicht (HANDBUCH.md Abschnitt 10).
KeyMap key_map(const std::filesystem::path& exe_dir) {
    if (background_mode()) return KeyMap::defaults();
    std::vector<std::string> errors;
    KeyMap m = load_key_map((exe_dir / "evermore.ini").wstring(), errors);
    for (const std::string& e : errors) log_line("evermore.ini: " + e);
    return m;
}

}  // namespace

std::unique_ptr<Session> Session::create(SessionOptions o, std::string& error) {
    auto s = std::make_unique<Session>(Key{});
    try {
        if (!o.keys.empty()) {
            s->script_ = KeyScript::parse(o.keys, error);
            if (!s->script_) return nullptr;
        }
        const Sram sram = o.sram.empty() ? Sram{} : load_sram(o.sram);
        s->data_ = std::make_unique<GameData>(std::move(o.rom), sram);
        GameSetup setup;
        auto first = first_scene(*s->data_, o, setup.start, error);
        if (!first) return nullptr;
        s->audio_ = std::make_unique<GameAudio>(s->data_->rom());
        setup.logic_hz = o.logic_hz;
        setup.skip_intro = o.skip_intro;
        setup.keys = key_map(o.exe_dir);
        setup.devstate_dir = devstate_dir(o.exe_dir);
        // Plätze gehören zur ROM: SHA1 der kopflosen Bytes, wie rom/rom_check ihn bildet.
        setup.rom = sha1_hex(s->data_->rom().data(), s->data_->rom().size());
        setup.play_song = [audio = s->audio_.get()](int song) { audio->play(song); };
        setup.on_frame = [audio = s->audio_.get()](int frame) { audio->frame(frame); };
        setup.send_sound = [audio = s->audio_.get()](const SoundCommand& c) {
            audio->send(c.frame, c.cmd, c.p0, c.p1);
        };
        s->logic_hz_ = o.logic_hz;
        s->game_ = std::make_unique<Game>(*s->data_, std::move(first), std::move(setup));
        log_line(std::string("Ablauf: Start ") + s->game_->flow().scene().name() + ", Logik " +
                 std::to_string(o.logic_hz) + " Hz, Ton " + (s->audio_->audible() ? "an" : "aus"));
    } catch (const std::exception& e) {
        error = e.what();
        return nullptr;
    }
    return s;
}

std::optional<Image> Session::shoot(Window& window, int frame) {
    if (script_) game_->set_before_step([this, hwnd = window.hwnd()](int f) { script_->send(hwnd, f); });
    const debug::KeyDown keys = [&window](int vk) { return window.key_down(vk); };
    // Ein Logikbild je Durchlauf, damit die Tasten des Testkanals vor ihrem Bild im Fenster ankommen.
    for (int step = 0; step < kMaxShotSteps && window.pump(); ++step) {
        if (game_->flow().scene().frame() >= frame) return game_->picture();
        game_->update(keys, 1);
    }
    const Scene& end = game_->flow().scene();
    log_line("shot: Bild " + std::to_string(frame) + " nicht erreicht, Ende in " + end.name() + " bei Bild " +
             std::to_string(end.frame()));
    return std::nullopt;
}

void Session::run(Window& window, double quit_after) {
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
