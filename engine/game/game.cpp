#include "game/game.h"

#include "platform/os.h"

#include <chrono>
#include <utility>

#include "core/log_line.h"
#include "game/clock.h"
#include "gfx/ppu_render.h"

namespace evermore::game {
namespace {

// This long a message is visible without the overlay, in seconds of logic ticks (counted in due ticks, which
// also run on while paused and in the menu).
constexpr int kMessageSeconds = 2;
// Share of reading in the loading display in percent, the rest is the replay.
constexpr int kReadShare = 20;
// First frame of the logo scene, right after power on.
constexpr int kFirstBootFrame = 1;

// These score cues run against fixed PAL script waits. The script owns the length of each use.
constexpr int kVictorySong = 26;
constexpr int kInnSong = 27;
constexpr int kShockSong = 40;  // $95CD5E, $98BD73 and other scene transitions
constexpr int kItemSong = 61;

bool timed_cue(int song) {
    return song == kVictorySong || song == kInnSong || song == kShockSong || song == kItemSong;
}

std::string slot_text(int slot) {
    return "SLOT " + std::to_string(slot);
}

const char* replay_error(const Scene& scene, const DevStateMeta& meta) {
    if (meta.scene.empty() || !meta.map.has_value() || meta.frame < 0) return "REPLAY HAS NO END STATE";
    if (scene.name() != meta.scene || scene.info().map != meta.map || scene.frame() != meta.frame)
        return "REPLAY MISMATCH";
    return nullptr;
}

}  // namespace

Game::Game(const GameData& data, std::unique_ptr<Scene> first, GameSetup setup)
    : data_(data),
      setup_(std::move(setup)),
      flow_(std::make_unique<Flow>(data, std::move(first), setup_.intro_seam)),
      slots_(setup_.devstate_dir, setup_.start, setup_.rom) {
    flow_->set_map_seam(setup_.map_seam, setup_.search_seam);
    flow_->set_god_mode(setup_.god_mode);
    debug_input_.set_menu_key(setup_.keys.menu());
    if (setup_.skip_intro) flow_->skip_film();
    jumped();
}

void Game::update(const debug::KeyDown& keys, int due, const GamepadReader& read) {
    message_ttl_ = message_ttl_ > due ? message_ttl_ - due : 0;
    if (load_) {
        continue_load(keys);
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
    // Load and restart show exactly the loaded state: no logic frame more in this pass.
    const bool moved = apply(a);
    if (moved) jumped();
    const bool still = moved || debug_.menu || load_;
    run_steps(keys, still ? 0 : logic_steps(debug_.paused, a.step, a.fast, debug_.speed, due), read);
}

bool Game::apply(const debug::DebugActions& a) {
    if (a.save) save_slot();
    if (a.remove) remove_slot();
    bool moved = a.load && load_slot();
    // Enter in the menu on an empty, broken or foreign slot: menu stays open, the message is in the title.
    if (a.load && a.menu_closed && !moved && !load_) debug_.menu = true;
    if (a.restart && !load_) {
        flow_->restart_scene();
        set_message(std::string("RESTART ") + flow_->scene().name());
        moved = true;
    }
    return moved;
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

bool Game::teleport(int map, Kit kit) {
    const std::string name = "MAP " + std::to_string(map);
    const Room* room = data_.room(map);
    if (load_ || !room) {
        set_message(name + " NOT READABLE");
        return false;
    }
    const auto* here =
        flow_->scene().kind() == SceneKind::Field ? static_cast<const FieldStage*>(&flow_->scene()) : nullptr;
    if (here && !here->script_map()) here = nullptr;  // map view of -room
    const FieldStage* from = kit == Kit::NewGame ? nullptr : here;
    if (!from) {
        if (!new_game_) new_game_ = new_game_stage(data_);
        from = new_game_.get();
    }
    if (!from) {
        set_message("NO NEW GAME FOR " + name);
        return false;
    }
    auto next = teleport_stage(data_, *from, *room, kit);
    if (!next) {
        set_message("NO WAY TO " + name);
        return false;
    }
    flow_->teleport(std::move(next));
    debug_.menu = false;
    hold_pad_ = true;  // Enter is also a pad key
    jumped();
    set_message("TELEPORT TO " + name);
    return true;
}

void Game::use_party_cheat(PartyCheat cheat, const char* confirmation) {
    if (!loading() && flow_->use_party_cheat(cheat)) set_message(confirmation);
}

void Game::set_alchemy_place(std::size_t place, int choice) {
    if (!loading()) flow_->set_alchemy_place(place, choice);
}

void Game::restart_game() {
    if (load_) end_load(std::string());
    flow_->replay({});
    debug_.menu = false;
    jumped();
    set_message("RESTART");
}

void Game::skip_film() {
    flow_->skip_film();
    jumped();
}

void Game::jumped() {
    cue_phase_ = -1;
    sync_sounds(true);
    // At the start of the logo (start without skipping, restart there) the sound powers on anew like the original.
    const Scene& at = flow_->scene();
    if (SoundSink* s = sink()) s->reset(at.kind() == SceneKind::Boot && at.frame() == kFirstBootFrame);
    song_ = -1;
    sync_song();
}

void Game::run_steps(const debug::KeyDown& keys, int steps, const GamepadReader& read) {
    const bool hushed = fast_ || debug_.speed > 1;
    if (hushed) cue_phase_ = -1;
    for (int i = 0; i < steps; ++i) {
        SoundSink* const sound = sink();
        if (sound && hold_cue(*sound)) {
            sound->step(hushed);
            continue;
        }
        if (before_step_) before_step_(flow_->scene().frame());
        const SceneKind before = flow_->scene().kind();
        flow_->step(pad(keys, read));
        // A new movie begins (name entry -> intro): with the setting play it to the end at once. Not the demo:
        // only who waits on the title gets there, and skipping it would lead back to the title at once.
        const SceneKind now = flow_->scene().kind();
        if (setup_.skip_intro && now != before && now != SceneKind::Demo && flow_->film_running()) {
            skip_film();
            continue;
        }
        // The order of the original: the commands before a change of song, the song, the commands after it (the script
        // waits there until the song is loaded). Then the sound goes on.
        sync_sounds(false);
        sync_song();
        if (sound) sound->step(hushed);
    }
}

bool Game::hold_cue(const SoundSink& sound) {
    if (cue_phase_ < 0) return false;
    const Scene& scene = flow_->scene();
    if (scene.kind() != SceneKind::Field || !static_cast<const FieldStage&>(scene).script_running()) {
        cue_phase_ = -1;
        return false;
    }
    // $8CDABF blocks field passes during a song upload. Keep advancing audio so the queued start can arrive.
    if (sound.song_loading()) return true;
    const int hz = setup_.logic_hz > 0 ? setup_.logic_hz : kDefaultLogicHz;
    if (hz <= kPalLogicHz) return false;
    cue_phase_ += kPalLogicHz;
    if (cue_phase_ < hz) return true;
    cue_phase_ -= hz;
    return false;
}

std::uint16_t Game::pad(const debug::KeyDown& keys, const GamepadReader& read) {
    std::uint16_t b = setup_.keys.buttons(keys);
    if (read) b |= gamepad_buttons(read());
    // Enter, S and the arrows are taken in the menu: what is still down on closing goes to the game only after
    // release; newly pressed keys go through at once.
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
    // Preview without hidden layers and without overlay: that is how the game looked.
    const bool noclip = flow_->walk_through_walls();
    const bool memory_only = flow_->memory_only() || flow_->god_mode() != setup_.god_mode || noclip;
    Sram card = data_.card();
    const GameData::ReplayCard replay_card(data_, card);
    Snapshot snap = flow_->save();
    if (noclip && snap.scene->kind() == SceneKind::Field)
        static_cast<FieldStage&>(*snap.scene).set_walk_through_walls(false);
    snap.memory_only = memory_only;
    switch (slots_.save(slot, std::move(snap), meta, half_size(render(s.ppu())))) {
        case SlotSave::Saved:
            return set_message("SAVED " + slot_text(slot));
        case SlotSave::MemoryOnly:
            return set_message("SAVED " + slot_text(slot) + " IN MEMORY");
        case SlotSave::NoFile:
            return set_message(slot_text(slot) + " NOT SAVED (WRITE FAILED)");
        case SlotSave::TooLong:
            return set_message(slot_text(slot) + " TOO LONG TO SAVE");
        case SlotSave::Unreplayable:
            return set_message(slot_text(slot) + " CANNOT SAVE THIS RUN");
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
        Sram card = data_.card();
        const GameData::ReplayCard replay_card(data_, card);
        flow_->load(*mem);
        set_message("LOADED " + slot_text(slot));
        return true;
    }
    // Not in memory: file of an earlier run, replayed from the same start in a flow of its own.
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
    const DevStateMeta meta = reader->state().meta;
    load_ = std::make_unique<PendingLoad>(
        PendingLoad{slot, replay_flow(), std::move(reader), std::nullopt, meta, data_.card()});
    debug_.loading = true;
    debug_.menu = false;
    set_message("LOADING " + slot_text(slot));
    return false;
}  // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks): owned by unique_ptr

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
    const char* error = nullptr;
    {
        const GameData::ReplayCard replay_card(data_, load_->card);
        Flow& f = *load_->flow;
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the reader above initializes replay before reaching here.
        if (!load_->replay->advance([&f](std::uint16_t b) { f.step(b); }, stop)) return;
        error = replay_error(f.scene(), load_->meta);
        if (!error) accept_replay(std::move(load_->flow), slot);
    }
    if (error) return end_load(slot_text(slot) + " " + error);
    log_line("Platz " + std::to_string(slot) + " nachgespielt: " + std::to_string(flow_->ticks()) + " Logikbilder");
    end_load("LOADED " + slot_text(slot) + " FROM FILE");
}

// Loading finished or aborted: as after the menu, held pad buttons go to the game only after release (also Esc
// and those pressed during loading).
void Game::end_load(std::string message) {
    load_.reset();
    debug_.loading = false;
    hold_pad_ = true;
    set_message(std::move(message));
}

int Game::load_percent() const {
    if (!load_) return 100;
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the same line checks replay.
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
    jumped();
}

std::unique_ptr<Flow> Game::replay_flow() const {
    auto candidate = std::make_unique<Flow>(data_, flow_->origin().clone(), setup_.intro_seam);
    candidate->set_god_mode(setup_.god_mode);
    return candidate;
}

void Game::accept_replay(std::unique_ptr<Flow> candidate, int slot) {
    if (slot > 0) {
        slots_.keep(slot, candidate->save());
        debug_.slot = slot;
    }
    candidate->set_spell_target_width(flow_->spell_target_width());
    candidate->set_max_damage(flow_->max_damage());
    candidate->set_walk_through_walls(flow_->walk_through_walls());
    candidate->set_god_mode(flow_->god_mode());
    flow_ = std::move(candidate);
    jumped();
}

const char* Game::restore_slot(const DevState& state, int slot) {
    Sram card = data_.card();
    const GameData::ReplayCard replay_card(data_, card);
    auto candidate = replay_flow();
    candidate->replay(state.inputs);
    if (const char* error = replay_error(candidate->scene(), state.meta)) return error;
    accept_replay(std::move(candidate), slot);
    return nullptr;
}

void Game::unmute() {
    setup_.muted = false;
    jumped();
}

void Game::sync_song() {
    want_song(flow_->scene().song());
}

void Game::want_song(int want) {
    if (want == song_) return;
    cue_phase_ = -1;
    song_ = want;
    if (SoundSink* s = sink()) s->song(want);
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
    std::function<void(const SoundCommand&)> send;  // empty without sound; the commands still count as sent
    if (SoundSink* s = sink())
        send = [this, s](const SoundCommand& c) {
            // An effect after the change needs the data of the new song: under the old one the driver reads page 0 as
            // the sound and overwrites its own variables.
            if (c.song) want_song(c.song);
            if (c.cmd == kSoundKeyOffAll) cue_phase_ = -1;
            s->command(c);
            if (c.start_song == 0) return;
            if (c.start_song == song_)
                s->restart_song(song_);
            else
                want_song(c.start_song);
            if (!fast_ && debug_.speed <= 1 && timed_cue(c.start_song) && flow_->scene().kind() == SceneKind::Field)
                cue_phase_ = 0;
        };
    sounds_.sync(flow_->scene(), jumped, send);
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

void Game::set_god_mode(bool on) {
    if (flow_->god_mode() != on) flow_->require_memory_slot();
    flow_->set_god_mode(on);
}

void Game::disable_cheats() {
    set_god_mode(false);
    set_max_damage(false);
    set_walk_through_walls(false);
    set_spell_target_width(0);
    set_speed(1);
    set_overlay(false);
}

Image Game::picture(const WideSpec& spec) const {
    std::optional<Image> wide;
    if (spec.width > kSnesWidth) wide = flow_->scene().wide_picture(spec, debug_.hidden_layers);
    Image img = wide ? std::move(*wide) : render(flow_->scene().ppu(), debug_.hidden_layers);
    if (load_) {
        debug::draw_progress(img, "LOADING " + slot_text(load_->slot), load_percent());
    } else if (debug_.menu) {
        if (!external_menu_) debug::draw_slot_menu(img, menu_view());
    } else if (debug_.overlay) {
        debug::draw_overlay(img, overlay_info());
    } else if (message_ttl_ > 0 && !message_.empty()) {
        debug::draw_message(img, message_);
    }
    return img;
}

}  // namespace evermore::game
