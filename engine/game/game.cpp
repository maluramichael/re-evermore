#include "game/game.h"

#include <windows.h>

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
// Anteil des Lesens an der Ladeanzeige in Prozent, der Rest ist das Nachspielen.
constexpr int kReadShare = 20;

std::string slot_text(int slot) {
    return "SLOT " + std::to_string(slot);
}

}  // namespace

Game::Game(const GameData& data, std::unique_ptr<Scene> first, GameSetup setup)
    : data_(data),
      setup_(std::move(setup)),
      flow_(std::make_unique<Flow>(data, std::move(first), setup_.intro_seam)),
      slots_(setup_.devstate_dir, setup_.start, setup_.rom) {
    flow_->set_map_seam(setup_.map_seam);
    if (setup_.skip_intro) flow_->skip_film();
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
    if (film_skip_requested(keys)) {
        skip_film();
        set_message("SKIPPED");
    }
    const debug::KeyDown seen = [this, &keys](int vk) { return !(vk == VK_ESCAPE && esc_consumed_) && keys(vk); };
    const debug::DebugActions a = debug_input_.update(seen, debug_);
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

bool Game::film_skip_requested(const debug::KeyDown& keys) {
    const bool down = keys(VK_ESCAPE);
    const bool pressed = down && !esc_down_;
    esc_down_ = down;
    if (!down) esc_consumed_ = false;
    if (!pressed || debug_.menu || !flow_->film_running()) return false;
    esc_consumed_ = true;
    return true;
}

// Nach dem Überspringen gilt der Ton wie nach einem Sprung (Laden): das Lied der neuen Stelle startet neu (sync_song),
// die Kommandos des übersprungenen Films gelten als geschickt.
void Game::skip_film() {
    flow_->skip_film();
    sync_sounds(true);
}

void Game::run_steps(const debug::KeyDown& keys, int steps) {
    for (int i = 0; i < steps; ++i) {
        if (before_step_) before_step_(flow_->scene().frame());
        const SceneKind before = flow_->scene().kind();
        flow_->step(pad(keys));
        // Ein neuer Film beginnt (Namenseingabe -> Vorspann): mit der Einstellung gleich zu Ende spielen.
        if (setup_.skip_intro && flow_->scene().kind() != before && flow_->film_running())
            skip_film();
        else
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
    switch (slots_.save(slot, flow_->save(), meta, half_size(render(s.ppu())))) {
        case SlotSave::Saved:
            return set_message("SAVED " + slot_text(slot));
        case SlotSave::NoFile:
            return set_message("SAVED " + slot_text(slot) + " (NO FILE)");
        case SlotSave::TooLong:
            return set_message(slot_text(slot) + " TOO LONG TO SAVE");
    }
}

void Game::remove_slot() {
    const int slot = debug_.slot;
    switch (slots_.remove(slot)) {
        case SlotErase::Erased:
            return set_message("ERASED " + slot_text(slot));
        case SlotErase::Empty:
            return set_message(slot_text(slot) + " EMPTY");
        case SlotErase::Failed:
            return set_message(slot_text(slot) + " NOT ERASED (FILE IN USE)");
    }
}

bool Game::load_slot() {
    const int slot = debug_.slot;
    if (const auto& mem = slots_.at(slot).memory) {
        flow_->load(*mem);
        set_message("LOADED " + slot_text(slot));
        return true;
    }
    // Nicht im Speicher: Datei eines früheren Laufs, nachgespielt ab demselben Start in einem eigenen Ablauf.
    auto reader = std::make_unique<DevStateReader>();
    switch (slots_.open_file(slot, *reader)) {
        case SlotFile::Missing:
            set_message(slot_text(slot) + " EMPTY");
            return false;
        case SlotFile::Broken:
            set_message(slot_text(slot) + " FILE BROKEN");
            return false;
        case SlotFile::OtherStart:
            set_message(slot_text(slot) + " IS FOR START " + slots_.at(slot).start);
            return false;
        case SlotFile::OtherRom:
            set_message(slot_text(slot) + " IS FOR ANOTHER ROM");
            return false;
        case SlotFile::Ok:
            break;
    }
    load_ = std::make_unique<PendingLoad>(
        PendingLoad{slot, std::make_unique<Flow>(data_, flow_->origin().clone(), setup_.intro_seam), std::move(reader),
                    std::nullopt});
    debug_.loading = true;
    debug_.menu = false;
    set_message("LOADING " + slot_text(slot));
    return false;
}  // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks): unique_ptr besitzt

void Game::continue_load(const debug::KeyDown& keys) {
    const debug::DebugActions a = debug_input_.update(keys, debug_);
    const int slot = load_->slot;
    if (a.cancel) return end_load("LOAD " + slot_text(slot) + " CANCELLED");
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::duration<double, std::milli>(setup_.replay_budget_ms);
    const auto stop = [&deadline] { return Clock::now() >= deadline; };
    if (!load_->replay) {
        const auto status = load_->reader->advance(stop);
        if (status == DevStateReader::Status::Broken) return end_load(slot_text(slot) + " FILE BROKEN");
        if (status == DevStateReader::Status::Reading) return;
        load_->replay.emplace(load_->reader->take().inputs);
        load_->reader.reset();
        if (stop()) return;
    }
    Flow& f = *load_->flow;
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): der Block darüber legt replay an oder kehrt zurück.
    if (!load_->replay->advance([&f](std::uint16_t b) { f.step(b); }, stop)) return;
    flow_ = std::move(load_->flow);
    slots_.keep(slot, flow_->save());  // das nächste Laden ist sofort
    sync_sounds(true);
    log_line("Platz " + std::to_string(slot) + " nachgespielt: " + std::to_string(flow_->ticks()) + " Logikbilder");
    end_load("LOADED " + slot_text(slot) + " FROM FILE");
}

// Laden fertig oder abgebrochen: wie nach dem Menü gehen gehaltene Pad-Tasten erst nach dem Loslassen ans Spiel (auch
// Esc und die beim Laden gedrückten).
void Game::end_load(std::string message) {
    load_.reset();
    debug_.loading = false;
    hold_pad_ = true;
    set_message(std::move(message));
}

int Game::load_percent() const {
    if (!load_) return 100;
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): dieselbe Zeile prüft replay.
    if (load_->replay) return kReadShare + load_->replay->percent() * (100 - kReadShare) / 100;
    return load_->reader->percent() * kReadShare / 100;
}

void Game::set_message(std::string text) {
    message_ = std::move(text);
    message_ttl_ = kMessageSeconds * (setup_.logic_hz > 0 ? setup_.logic_hz : kDefaultLogicHz);
}

void Game::restore(const std::vector<std::uint16_t>& inputs, int slot) {
    flow_->replay(inputs);
    if (slot > 0) {
        slots_.keep(slot, flow_->save());
        debug_.slot = slot;
    }
    sync_sounds(true);
    sync_song();
}

void Game::unmute() {
    setup_.muted = false;
    song_ = -1;
    sync_sounds(true);
    sync_song();
}

void Game::sync_song() {
    if (setup_.muted) return;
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
    const std::function<void(const SoundCommand&)> silent;
    sounds_.sync(flow_->scene(), jumped, setup_.muted ? silent : setup_.send_sound);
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
    v.details = slot_details(sel, slots_.start(), slots_.rom());
    v.preview = sel.preview.width > 0 ? &sel.preview : nullptr;
    if (message_ttl_ > 0) v.message = message_;
    return v;
}

Image Game::picture() const {
    Image img = render(flow_->scene().ppu(), debug_.hidden_layers);
    if (load_) {
        debug::draw_progress(img, "LOADING " + slot_text(load_->slot), load_percent());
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
