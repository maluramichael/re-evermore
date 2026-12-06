#include "game/game.h"

#include <utility>

#include "core/log.h"
#include "game/clock.h"
#include "game/devstate.h"
#include "gfx/ppu_render.h"

namespace evermore::game {
namespace {
// Höchstens so viele Logikbilder spielt das Laden eines Platzes aus einer Datei nach (zehn Minuten Spiel mit 50 Hz):
// das Nachspielen läuft im Spieltakt und darf das Fenster nur kurz anhalten (gemessen: 3000 Kartenbilder in 14 ms,
// tests/test_game.cpp; die Titelszene mit Skript-VM ist teurer, dauert aber nur gut 2700 Bilder).
constexpr std::size_t kMaxReplaySteps = 30000;
}  // namespace

Game::Game(const GameData& data, std::unique_ptr<Scene> first, GameSetup setup)
    : flow_(data, std::move(first)), setup_(std::move(setup)) {
    sync_song();
    sync_sounds(true);
}

void Game::update(const debug::KeyDown& keys, int due) {
    const debug::DebugActions a = debug_input_.update(keys, debug_);
    fast_ = a.fast;
    // Laden und Neustart zeigen genau den geladenen Stand: in diesem Durchlauf kein Logikbild mehr.
    bool jumped = false;
    if (a.save) save_slot();
    if (a.load) {
        load_slot();
        jumped = true;
    }
    if (a.restart) {
        flow_.restart_scene();
        message_ = std::string("RESTART ") + flow_.scene().name();
        jumped = true;
    }
    if (jumped) sync_sounds(true);
    const int steps = jumped ? 0 : logic_steps(debug_.paused, a.step, a.fast, due);
    for (int i = 0; i < steps; ++i) {
        if (before_step_) before_step_(flow_.scene().frame());
        flow_.step(setup_.keys.buttons(keys));
        sync_sounds(false);
    }
    sync_song();
}

void Game::save_slot() {
    const int slot = debug_.slot;
    slots_[static_cast<std::size_t>(slot - 1)] = flow_.save();
    message_ = "SAVED SLOT " + std::to_string(slot);
    if (setup_.devstate_dir.empty()) return;
    const auto file = devstate_file(setup_.devstate_dir, slot);
    if (!save_devstate(file, setup_.start, flow_.inputs())) {
        log_line("Platz " + std::to_string(slot) + ": " + file.string() + " nicht schreibbar");
        message_ += " (NO FILE)";
    }
}

void Game::load_slot() {
    const int slot = debug_.slot;
    auto& mem = slots_[static_cast<std::size_t>(slot - 1)];
    if (mem) {
        flow_.load(*mem);
        message_ = "LOADED SLOT " + std::to_string(slot);
        return;
    }
    // Nicht im Speicher: Datei eines früheren Laufs, nachgespielt ab demselben Start.
    std::string start;
    std::vector<std::uint16_t> inputs;
    if (setup_.devstate_dir.empty() || !load_devstate(devstate_file(setup_.devstate_dir, slot), start, inputs)) {
        message_ = "SLOT " + std::to_string(slot) + " EMPTY";
        return;
    }
    if (inputs.size() > kMaxReplaySteps) {
        // Nachspielen läuft im Spieltakt; was länger dauern würde, lädt hier nicht (das Fenster hinge).
        message_ = "SLOT " + std::to_string(slot) + " TOO LONG TO REPLAY (" + std::to_string(inputs.size()) + ")";
        return;
    }
    if (start != setup_.start) {
        message_ = "SLOT " + std::to_string(slot) + " IS FOR START " + start;
        return;
    }
    flow_.replay(inputs);
    mem = flow_.save();
    message_ = "LOADED SLOT " + std::to_string(slot) + " FROM FILE";
}

void Game::sync_song() {
    const int want = flow_.scene().song();
    if (want != song_) {
        song_ = want;
        if (setup_.play_song) setup_.play_song(want);
    }
    if (setup_.on_frame) setup_.on_frame(flow_.scene().frame());
}

void SoundForward::sync(const Scene& s, bool jumped, const std::function<void(const SoundCommand&)>& send) {
    const auto sounds = s.sounds();
    if (jumped || &s != scene_) {
        scene_ = &s;
        sent_ = jumped ? sounds.size() : 0;
    }
    for (; sent_ < sounds.size(); ++sent_)
        if (send) send(sounds[sent_]);
}

void Game::sync_sounds(bool jumped) {
    sounds_.sync(flow_.scene(), jumped, setup_.send_sound);
}

debug::OverlayInfo Game::overlay_info() const {
    const Scene& s = flow_.scene();
    const SceneInfo si = s.info();
    debug::OverlayInfo o;
    o.frame = s.frame();
    o.ticks = static_cast<long long>(flow_.ticks());
    o.scene = s.name();
    o.map = si.map;
    o.has_camera = si.has_camera;
    o.camera_x = si.camera_x;
    o.camera_y = si.camera_y;
    o.fps = fps_;
    o.logic_rate = logic_rate_;
    o.logic_hz = setup_.logic_hz;
    o.paused = debug_.paused;
    o.fast = fast_;
    o.hidden_layers = debug_.hidden_layers;
    o.slot = debug_.slot;
    o.message = message_;
    return o;
}

Image Game::picture() const {
    Image img = render(flow_.scene().ppu(), debug_.hidden_layers);
    if (debug_.overlay) debug::draw_overlay(img, overlay_info());
    return img;
}

}  // namespace evermore::game
