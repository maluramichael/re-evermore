#include "game/game.h"

#include <chrono>
#include <utility>

#include "core/log.h"
#include "game/clock.h"
#include "gfx/ppu_render.h"

namespace evermore::game {
namespace {

// So lange ist eine Meldung ohne Einblendung zu sehen, in Sekunden Logik-Takt (gezählt in fälligen Takten, die auch
// in der Pause und im Menü weiterlaufen).
constexpr int kMessageSeconds = 2;

std::string slot_text(int slot) {
    return "SLOT " + std::to_string(slot);
}

}  // namespace

Game::Game(const GameData& data, std::unique_ptr<Scene> first, GameSetup setup)
    : data_(data),
      setup_(std::move(setup)),
      flow_(std::make_unique<Flow>(data, std::move(first))),
      slots_(setup_.devstate_dir, setup_.start) {
    sync_song();
    sync_sounds(true);
}

void Game::update(const debug::KeyDown& keys, int due) {
    message_ttl_ = message_ttl_ > due ? message_ttl_ - due : 0;
    if (load_) {
        continue_load(keys);
        sync_song();
        return;
    }
    const debug::DebugActions a = debug_input_.update(keys, debug_);
    fast_ = a.fast;
    if (a.menu_closed) hold_pad_ = true;
    // Laden und Neustart zeigen genau den geladenen Stand: in diesem Durchlauf kein Logikbild mehr.
    const bool jumped = apply(a);
    if (jumped) sync_sounds(true);
    const bool still = jumped || debug_.menu || load_;
    run_steps(keys, still ? 0 : logic_steps(debug_.paused, a.step, a.fast, debug_.speed, due));
    sync_song();
}

bool Game::apply(const debug::DebugActions& a) {
    if (a.save) save_slot();
    if (a.remove) remove_slot();
    bool jumped = a.load && load_slot();
    // Enter im Menü auf einen leeren, kaputten oder fremden Platz: Menü bleibt offen, die Meldung steht im Titel.
    if (a.load && a.menu_closed && !jumped && !load_) debug_.menu = true;
    if (a.restart && !load_) {
        flow_->restart_scene();
        set_message(std::string("RESTART ") + flow_->scene().name());
        jumped = true;
    }
    return jumped;
}

void Game::run_steps(const debug::KeyDown& keys, int steps) {
    for (int i = 0; i < steps; ++i) {
        if (before_step_) before_step_(flow_->scene().frame());
        flow_->step(pad(keys));
        sync_sounds(false);
    }
}

std::uint16_t Game::pad(const debug::KeyDown& keys) {
    const std::uint16_t b = setup_.keys.buttons(keys);
    // Enter, S und die Pfeile sind im Menü belegt: was beim Schließen noch unten ist, bekommt das Spiel erst nach dem
    // Loslassen; neu gedrückte Tasten gehen sofort durch.
    if (hold_pad_) {
        held_pad_ = b;
        hold_pad_ = false;
    }
    held_pad_ &= b;
    return static_cast<std::uint16_t>(b & ~held_pad_);
}

void Game::save_slot() {
    const int slot = debug_.slot;
    const Scene& s = flow_->scene();
    const DevStateMeta meta{s.name(), s.info().map, s.frame(), setup_.logic_hz, local_time_text()};
    // Vorschau ohne ausgeblendete Ebenen und ohne Einblendung: so sah das Spiel aus.
    const bool file = slots_.save(slot, flow_->save(), meta, half_size(render(s.ppu())));
    set_message("SAVED " + slot_text(slot) + (file ? "" : " (NO FILE)"));
}

void Game::remove_slot() {
    const int slot = debug_.slot;
    set_message(slots_.remove(slot) ? "ERASED " + slot_text(slot) : slot_text(slot) + " EMPTY");
}

bool Game::load_slot() {
    const int slot = debug_.slot;
    if (const auto& mem = slots_.at(slot).memory) {
        flow_->load(*mem);
        set_message("LOADED " + slot_text(slot));
        return true;
    }
    // Nicht im Speicher: Datei eines früheren Laufs, nachgespielt ab demselben Start in einem eigenen Ablauf.
    std::vector<std::uint16_t> inputs;
    switch (slots_.read_inputs(slot, inputs)) {
        case SlotFile::Missing:
            set_message(slot_text(slot) + " EMPTY");
            return false;
        case SlotFile::Broken:
            set_message(slot_text(slot) + " FILE BROKEN");
            return false;
        case SlotFile::OtherStart:
            set_message(slot_text(slot) + " IS FOR START " + slots_.at(slot).start);
            return false;
        case SlotFile::Ok:
            break;
    }
    load_ = std::make_unique<PendingLoad>(
        PendingLoad{slot, std::make_unique<Flow>(data_, flow_->origin().clone()), Replay(std::move(inputs))});
    debug_.loading = true;
    debug_.menu = false;
    set_message("LOADING " + slot_text(slot));
    return false;
}

void Game::continue_load(const debug::KeyDown& keys) {
    const debug::DebugActions a = debug_input_.update(keys, debug_);
    const int slot = load_->slot;
    if (a.cancel) {
        load_.reset();
        debug_.loading = false;
        set_message("LOAD " + slot_text(slot) + " CANCELLED");
        return;
    }
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::duration<double, std::milli>(setup_.replay_budget_ms);
    Flow& f = *load_->flow;
    const bool done =
        load_->replay.advance([&f](std::uint16_t b) { f.step(b); }, [&deadline] { return Clock::now() >= deadline; });
    if (!done) return;
    flow_ = std::move(load_->flow);
    load_.reset();
    debug_.loading = false;
    hold_pad_ = true;
    slots_.keep(slot, flow_->save());  // das nächste Laden ist sofort
    sync_sounds(true);
    set_message("LOADED " + slot_text(slot) + " FROM FILE");
    log_line("Platz " + std::to_string(slot) + " nachgespielt: " + std::to_string(flow_->ticks()) + " Logikbilder");
}

void Game::set_message(std::string text) {
    message_ = std::move(text);
    message_ttl_ = kMessageSeconds * (setup_.logic_hz > 0 ? setup_.logic_hz : kDefaultLogicHz);
}

void Game::sync_song() {
    const int want = flow_->scene().song();
    if (want != song_) {
        song_ = want;
        if (setup_.play_song) setup_.play_song(want);
    }
    if (setup_.on_frame) setup_.on_frame(flow_->scene().frame());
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
    sounds_.sync(flow_->scene(), jumped, setup_.send_sound);
}

debug::OverlayInfo Game::overlay_info() const {
    const Scene& s = flow_->scene();
    const SceneInfo si = s.info();
    debug::OverlayInfo o;
    o.frame = s.frame();
    o.ticks = static_cast<long long>(flow_->ticks());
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
    o.speed = debug_.speed;
    o.hidden_layers = debug_.hidden_layers;
    o.slot = debug_.slot;
    o.message = message_;
    return o;
}

debug::SlotMenuView Game::menu_view() const {
    debug::SlotMenuView v;
    for (int slot = 1; slot <= debug::kDevSlots; ++slot) {
        const SlotRecord& r = slots_.at(slot);
        v.rows[static_cast<std::size_t>(slot - 1)] = {slot_label(slot, r), r.used(), slots_.loadable(slot)};
    }
    v.selected = debug_.slot;
    const SlotRecord& sel = slots_.at(debug_.slot);
    v.details = slot_details(sel, slots_.start());
    v.preview = sel.preview.width > 0 ? &sel.preview : nullptr;
    if (message_ttl_ > 0) v.message = message_;
    return v;
}

Image Game::picture() const {
    Image img = render(flow_->scene().ppu(), debug_.hidden_layers);
    if (load_) {
        debug::draw_progress(img, "LOADING " + slot_text(load_->slot), load_->replay.percent());
    } else if (debug_.menu) {
        debug::draw_slot_menu(img, menu_view());
    } else if (debug_.overlay) {
        debug::draw_overlay(img, overlay_info());
    } else if (message_ttl_ > 0 && !message_.empty()) {
        debug::draw_message(img, message_);
    }
    return img;
}

}  // namespace evermore::game
