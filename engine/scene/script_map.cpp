// Takt der Karte mit Skripten (scene/script_map.h): ein Bild ist ein NMI und ein Durchlauf der Hauptschleife
// $8EE3EF, außer wo ein Befehl selbst auf Bilder wartet.
#include <algorithm>
#include <utility>

#include "core/log_line.h"
#include "scene/charge_glow.h"
#include "scene/effect_script.h"
#include "scene/effects.h"
#include "scene/hud.h"
#include "scene/numbers.h"
#include "scene/pad.h"
#include "scene/party.h"
#include "scene/script_map.h"
#include "scene/steering.h"
#include "script/main_loop.h"
#include "script/ops.h"
#include "script/text_box.h"
#include "text/dialogue.h"

namespace evermore {

using script::u16;
using script::Vm;

namespace {
constexpr std::uint16_t kRunnerGuard = 0x1438;
constexpr std::uint16_t kPaletteHold = 0x22EB;
constexpr std::uint16_t kSkipFigures = kGameOverRequest;  // $FFFF: Durchlauf ohne Läufer und Figuren ($8EE41F)
constexpr std::uint32_t kLowHpSound = 0x8C87C0;           // number of the warning sound, a word of the sound table
constexpr std::uint16_t kSlotLevel = 9, kTriggerLevel = 0x2427;
// Sechs Steuerblöcke zu je acht Phasen ($8F97C8).
constexpr int kSearchSteps = 48;
// Stufe eines Skripts aus $8CD232 (Slot +9): der Anlass.
constexpr std::uint16_t kStruckLevel = 0x0100, kDeathLevel = 0x0200;
}  // namespace

ScriptMap::ScriptMap(Bytes rom, RoomLookup rooms, evermore::span<const std::uint8_t> memory, MapSnes out, int frame)
    : rom_(rom),
      vm_(rom),
      actors_(rom),
      out_(std::move(out)),
      font_(read_font(rom, 0)),
      ring_out_(rom),
      rooms_(std::move(rooms)),
      frame_(frame),
      last_figure_frame_(frame) {
    std::copy_n(memory.begin(), std::min(memory.size(), vm_.mem.size()), vm_.mem.begin());
    vm_.find_list_end();
    script::install_common_ops(vm_, *this);
    install_actor_ops(vm_, actors_);
    install_heal_op();
    vm_.choose = [this](std::uint16_t first) { return start_choice(first); };
    // Der Ortsname geht in den Spielstand und bleibt deshalb englisch: die .srm ist in allen Sprachen gleich.
    vm_.set_op(0x8C, [this](script::Vm& v) {  // SAVE_MENU ($8CE79B): Wort / 3 = Text mit dem Ort
        const int location = v.fetch16() / 3;
        if (!save_ram_)
            v.fail("Speichermenü ($8C) ohne Spielstände");
        else
            open_script_page(make_save_page(*save_ram_, text_raw(rom_, location), [this] { saved_(*save_ram_); }));
        return true;
    });
    vm_.set_op(0x63, [this](script::Vm&) {  // ALCHEMY_SCREEN ($8CE376)
        open_script_page(make_alchemy_page());
        return true;
    });
    vm_.set_op(0x7F, [this](script::Vm& v) {  // NAME_INPUT ($8CE57B): Operand 0 Junge, 3 Hund
        open_name_input(v.fetch16());
        return true;
    });
    actors_.grid = [this] { return grid(); };
    hear_figures();
}

void ScriptMap::hear_figures() {
    actors_.figure_pass().on_event([this](const FieldEvent& e) {
        if (plays_map()) start_event(e);
    });
}

ScriptMap::ScriptMap(Bytes rom, RoomLookup rooms, evermore::span<const std::uint8_t> memory, const MapHandover& from,
                     int frame, const menu::RingRom& ring_tables, const NameEntryData& menu_screen,
                     const FlightData& flight_data)
    : ScriptMap(rom, std::move(rooms), memory, from.out, frame) {
    flight_data_ = &flight_data;
    ring_.emplace(ring_tables, rom);
    page_out_.emplace(menu_screen, rom);
    room_ = &from.field.room();
    field_.emplace(from.field);
    text_ = from.text;
    shown_ = from.shown;
    player_ = true;
}

CollisionGrid ScriptMap::grid() const {
    if (!room_ || !field_)
        return {grid_before_.width, grid_before_.height, grid_before_.cells, grid_before_.stamps, grid_before_.base};
    return {room_->width, room_->height, field_->cells, room_->stamps, field_->record_base()};
}

std::vector<std::uint16_t> ScriptMap::figures() const {
    std::vector<std::uint16_t> out;
    for (std::uint16_t f = vm_.r16(actors::kChain); f != 0 && out.size() < actors::kNpcCount + 2u;
         f = vm_.r16(f + actors::w(ActorWord::Next)))
        out.push_back(f);
    return out;
}

MapHandover ScriptMap::handover() const {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the map is loaded.
    MapHandover h{*field_, out_, text_, shown_};
    h.out.queue_colors(actors_.pending_uploads());  // sonst käme mit dem nächsten NMI der folgenden Szene nichts an
    return h;
}

void ScriptMap::recover_gaps() {
    vm_.set_abandoned([this](script::Vm& vm, std::uint16_t entity, const std::string& what) {
        log_line("Skript abgebrochen: " + what);
        for (const std::uint16_t e : {entity, script::kBoyEntity, script::kDogEntity})
            if (e != 0) release_figure(vm, actors_, e);
        vm.mem[script::kBrightness] = script::kFullBrightness;
        if (text_.main.open) script::close_text_box(vm, *this);
        if (text_.second.open) script::close_purse(vm, *this);
    });
}

std::unique_ptr<ScriptMap> ScriptMap::copy() const {
    // Ein Flug unterbricht den Läufer ebenfalls (vm_.suspended()). Das Game Over spielt FieldStage nach.
    if (!waits_.empty() || writer_ || pass_rest_ || page_ || target_ || over_ || naming_ || vm_.suspended() || !field_)
        return nullptr;
    std::unique_ptr<ScriptMap> c(new ScriptMap(rom_, rooms_, vm_.mem, out_, frame_));
    c->vm_.copy_state(vm_);
    if (vm_.recovers()) c->recover_gaps();
    c->actors_.copy_state(actors_);
    c->hear_figures();  // the copied figures still report to this map
    c->grid_before_ = grid_before_;
    c->first_pass_frame_ = first_pass_frame_;
    c->text_ = text_;
    c->font_ = font_;
    c->room_ = room_;
    c->field_.emplace(*field_);
    c->nmi_ = nmi_;
    c->flight_data_ = flight_data_;
    c->player_ = player_;
    c->buttons_ = buttons_;
    c->apu_ = apu_;
    c->last_figure_frame_ = last_figure_frame_;
    c->shown_ = shown_;
    c->before_figures = before_figures;
    c->ring_ = ring_;
    c->ring_out_ = ring_out_;
    c->page_out_ = page_out_;
    c->ring_window_closing_ = ring_window_closing_;
    c->ring_after_message_ = ring_after_message_;
    c->effect_sprites_ = effect_sprites_;
    c->save_ram_ = save_ram_;
    c->sound_option_ = sound_option_;
    c->saved_ = saved_;
    return c;
}

void ScriptMap::set_save_ram(const Sram& ram, std::function<void(const Sram&)> saved) {
    save_ram_ = ram;
    sound_option_ = ram.sound_option();
    saved_ = std::move(saved);
}

void ScriptMap::compose() {
    if (flight_) {
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): mit flight_ gesetzt.
        flight_out_->compose(*flight_, vm_.mem[script::kBrightness], out_.figures().sprites(), shown_);
        return;
    }
    if (page_ && page_->on_menu_screen()) {
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): page_out_ ist mit ring_ gesetzt, nur sie öffnet Seiten.
        page_out_->compose(vm_.mem[script::kBrightness], shown_);
        out_.write_sprites(shown_);
        return;
    }
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the map is loaded.
    out_.compose(*field_, vm_.mem[script::kBrightness], text_, vm_.mem, shown_);
}

void ScriptMap::step(std::uint16_t buttons) {
    buttons_ = buttons;
    ++frame_;
    if (naming_) return name_input_frame();
    // NMI am Bildanfang: was das vorige Bild in die Warteschlangen gestellt hat, geht ins VRAM, die Schatten in
    // die Register; das ist das Bild F. Beim Lied laden ist der NMI aus, die PPU behält das alte Bild.
    if (nmi_) {
        vm_.w16(script::kNmiCount, u16(vm_.r16(script::kNmiCount) + 1));
        store_pad_latch(vm_.mem, read_pad_latch(vm_.mem, buttons));  // Joypad-Abfrage $80847A
        out_.queue_colors(actors_.take_uploads());
        out_.nmi();
        compose();
    }
    if (frame_ < first_pass_frame_) return;  // Lader des neuen Spiels, Bild abgeschaltet
    if (over_) return game_over_frame();
    if (leaving_) return leave_frame();
    if (flight_) return flight_frame();
    if (pass_rest_) {
        const std::function<void()> rest = std::move(pass_rest_);
        pass_rest_ = nullptr;
        rest();
        return;
    }
    if (!waits_.empty()) {
        const Wait w = std::move(waits_.front());
        waits_.erase(waits_.begin());
        nmi_ = waits_.empty() || waits_.front().nmi;
        if (w.after) w.after();
        if (!waits_.empty()) return;
        if (closing_) return close_pass();
        if (opening_) return open_pass();
        continue_pass();
        return;
    }
    if (closing_) return close_pass();
    if (opening_) return open_pass();
    if (choosing_) return choice_pass();
    if (script_page_) return script_page_frame();
    if (writer_) return writer_frame();
    if (ring_pass()) return;
    if (start_leaves_demo()) return leave_frame();
    begin_pass();
    if (over_) return game_over_frame();
    vm_.run_slots();
    after_runner();
}

void ScriptMap::writer_frame() {
    text_step_ = advance_text();
    if (text_step_ == TextStep::Pass) return inner_pass();
    if (text_step_ == TextStep::Wait) return;
    writer_.reset();
    continue_pass();
}

// $8EE514, after a whole pass.
bool ScriptMap::start_leaves_demo() {
    if (!script::demo_running(vm_) || !script::title_exit_flags(vm_)) return false;
    leaving_.emplace(vm_.mem[script::kBrightness]);
    return true;
}

void ScriptMap::leave_frame() {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): only called with leaving_.
    const LeaveFade::Sound sound = leaving_->step(vm_.mem[script::kBrightness]);
    if (sound.volume) send_apu(kSoundVolume, *sound.volume);
    if (!sound.voices_off) return;
    send_apu(kSoundKeyOffAll, 0);
    send_apu(kSoundKeyOff, 0x8000);
}

void ScriptMap::begin_pass() {
    // $8EE3FB. Every pass does this in the original, not only those of the demo.
    if (script::demo_running(vm_)) script::poll_start(vm_, pressed(peek_u16(vm_.mem, kPadLatchAddress), Pad::Start));
    vm_.count_tick();
    pass_begins();
    // $8EE41F: der Junge ist im vorigen Durchlauf gefallen. Gelesen wird $143E nur hier (Bytesuche der ROM nach
    // absoluten, indizierten und langen Zugriffen), das Original wartet also auch auf den nächsten Durchlauf. Den gibt
    // es aus Pausen und Knopfwarten der Texte ($8CA5E2, $8CA62C), aber nicht aus den Bildwarten; ein angefordertes
    // Ringmenü geht vorher auf ($8EE4D9 vor $8EE514), wie hier ring_pass(). Abweichung am Ende mit Neuversuch: das
    // Original kehrt zurück ($8EE3EC: RTL) und beendet den unterbrochenen Text und Durchlauf bei schwarzem Bild, bevor
    // es die Karte verlässt ($8EE518); die Engine geht gleich weiter.
    const std::uint16_t down = vm_.r16(kGameOverRequest);
    if (!over_ && down != 0 && down != 0xFFFF) start_game_over();
}

void ScriptMap::after_runner() {
    // Unterbrochen: bei einem Text ruft der Setzer gleich den ersten inneren Durchlauf, ebenso ein auffahrendes
    // Fenster; bei einer Wartestelle endet das Bild hier. Sonst der Rest des Durchlaufs.
    if (vm_.suspended()) {
        if (writer_ && waits_.empty() && text_step_ == TextStep::Pass) inner_pass();
        if (opening_ && waits_.empty()) open_pass();
        if (choosing_ && waits_.empty()) inner_pass();
        return;
    }
    end_pass();
}

void ScriptMap::continue_pass() {
    // Nach einer Wartestelle oder einem fertigen Text kehrt der unterbrochene Befehl zurück, der Läufer macht weiter.
    vm_.resume();
    after_runner();
}

void ScriptMap::inner_pass() {
    // $8EE3EF aus dem Setzer: alles außer dem Läufer ($1438 gesetzt).
    vm_.w16(kRunnerGuard, 1);
    begin_pass();
    end_pass();
    vm_.w16(kRunnerGuard, 0);
}

// The map runs whole passes like in the game: figures with triggers, camera on the boy, path search. The demo of the
// title does, its scripts walk the boy over maps of the game.
bool ScriptMap::plays_map() const {
    return player_ || script::demo_running(vm_);
}

void ScriptMap::figure_pass() {
    // Figuren $8FAF5F (außer mit $143E = $FFFF, $8EE427). Der Verzug für den Zufallszug zählt die Bilder der Engine
    // seit dem vorigen Durchlauf; verlorene Takte des Originals gibt es hier nicht (docs/plan.md).
    if (vm_.r16(kSkipFigures) == 0xFFFF) return;
    if (before_figures) before_figures(vm_);
    if (equip_party(vm_, actors_)) {
        redraw_hp(script::kBoyEntity);
        redraw_hp(script::kDogEntity);
    }
    const int frames = std::max(1, frame_ - last_figure_frame_);
    if (plays_map()) {
        actors_.tick_player(vm_, buttons_, frames);
    } else {
        actors_.tick_standing(vm_, frames);
    }
    play_figure_sounds();
}

void ScriptMap::play_figure_sounds() {
    for (const AnimSound& s : actors_.figure_pass().take_sounds()) {
        if (s.params)
            send_apu(kSoundSfxParams, s.value);
        else
            play_sound(s.value);
    }
}

void ScriptMap::start_event(const FieldEvent& e) {
    // Tritt- und Knopfauslöser ($8CD241), Gespräch ($8CD232: Skript und Figur des Angesprochenen). Y und X fordern
    // das Ringmenü für den Anfang des nächsten Durchlaufs an.
    // $8CD232: ein Skript der Figur, im Slot +9 der Anlass.
    const auto start = [this](std::uint16_t script, std::uint16_t actor, std::uint16_t level) {
        const std::uint16_t slot = vm_.start(script, actor);
        if (slot) vm_.w16(slot + kSlotLevel, level);
    };
    switch (e.kind) {
        case FieldEvent::Kind::Step:
        case FieldEvent::Kind::Button:
            vm_.start(e.script, e.actor);
            break;
        case FieldEvent::Kind::Talk:
            start(vm_.r16(e.script + actors::w(ActorWord::NpcScript)), e.script, vm_.r16(kTriggerLevel));
            break;
        case FieldEvent::Kind::Ring:
            FieldRing::request(vm_.mem, e.actor);
            break;
        case FieldEvent::Kind::Struck:
            start(e.script, e.actor, kStruckLevel);
            break;
        case FieldEvent::Kind::Death:
            start(e.script, e.actor, kDeathLevel);
            break;
        case FieldEvent::Kind::Removed:
            actors_.release(vm_, e.actor);
            break;
        case FieldEvent::Kind::HudHp:
            redraw_hp(e.actor);
            break;
        case FieldEvent::Kind::Down:
            restore_party_palette(vm_, actors_, e.actor);
            break;
    }
}

void ScriptMap::redraw_hp(std::uint16_t figure) {
    const Field::Hud box = figure == script::kBoyEntity ? boy_hud(vm_.mem) : dog_hud(vm_.mem);
    if (box.on) out_.put_hud_hp(box);
}

// $8F950B (nicht in Durchläufen ohne Figuren, $8EE427).
void ScriptMap::glow_pass() {
    if (vm_.r16(kSkipFigures) == 0xFFFF) return;
    ChargeGlow glow = charge_glow(vm_.mem, actors_.rom());
    if (glow.colors) actors_.queue_colors(std::move(*glow.colors));
    if (glow.full_sound) play_sound(kChargeFullSound);
}

// $8F89FA-$8F8A1E: die Ladezeilen der sichtbaren Kästen, beim Jungen davor der Warnklang.
void ScriptMap::charge_rows() {
    for (const std::uint16_t figure : {script::kBoyEntity, script::kDogEntity}) {
        const Field::Hud box = figure == script::kBoyEntity ? boy_hud(vm_.mem) : dog_hud(vm_.mem);
        if (!box.on) continue;
        if (figure == script::kBoyEntity && low_hp_warning(vm_.mem)) {
            send_apu(kSoundSfxParams, 0);
            send_apu(kSoundSfx, vm_.rom16(kLowHpSound));
        }
        if (const auto row = charge_row(vm_.mem, figure)) out_.put_hud_charge(box, row->solid, row->percent);
    }
}

void ScriptMap::end_pass() {
    // Rest eines Durchlaufs nach dem Läufer: Figuren, Blende $8EE5AE, Lautstärke, HUD, Karte $90983E mit Kamera.
    figure_pass();
    last_figure_frame_ = frame_;
    glow_pass();
    script::step_fade(vm_);
    volume_step();
    // HUD $8F8979: aus, wenn es gezeichnet war, die Fläche leeren; an und noch nicht gezeichnet, $8F87D4.
    switch (hud_pass(vm_.mem)) {
        case HudDraw::None:
            break;
        case HudDraw::Clear:
            out_.clear_hud_area();
            break;
        case HudDraw::Draw:
            out_.clear_hud_area();
            return draw_hud_boxes(0);
    }
    charge_rows();
    finish_pass();
}

void ScriptMap::draw_hud_boxes(int next) {
    // $8F87D4: je Kasten (Junge, dann Hund) drei Zeilen aus der Vorlage, dann ein Bild Warten ($80858C); danach die
    // Zahlen beider Kästen und der Durchlauf geht weiter.
    for (; next < 2; ++next) {
        const Field::Hud box = next == 0 ? boy_hud(vm_.mem) : dog_hud(vm_.mem);
        if (!box.on) continue;
        out_.put_hud_frame(box);
        pass_rest_ = [this, next] { draw_hud_boxes(next + 1); };
        return;
    }
    redraw_hp(script::kBoyEntity);
    redraw_hp(script::kDogEntity);
    charge_rows();
    finish_pass();
}

// field_ ab load_map gesetzt, change_map prüft vorher.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
void ScriptMap::finish_pass() {
    field_->tick_objects();
    // Den Übertrag aus $90A6F4 in den Zufall baut die Engine nicht nach; der Zufall selbst hängt hier ohnehin an der
    // Leerlaufarbeit des Originals ($8F97C8, tests/test_intro.cpp).
    script::shake_camera(vm_);
    // $909E98: im Film fährt die Kamera nur auf die Ziele der Skripte, auf der Karte folgt sie auch der Figur.
    if (plays_map()) {
        actors_.follow_camera(vm_);
    } else {
        script::move_camera(vm_);
    }
    sync_field_camera();
    const int tile_changes = field_->tick_animation();
    if (const std::uint16_t skipped = vm_.r16(script::kFamiliesSkipped); skipped != vm_.r16(script::kFamiliesLoaded)) {
        field_->load_families(skipped);  // $90CBB8
        vm_.w16(script::kFamiliesLoaded, skipped);
    }
    // Farbzyklen $90D582, ausgesetzt, solange Bit 0 von $22EB steht ($90D58C).
    if (!(vm_.mem[kPaletteHold] & 1)) field_->tick_palettes();
    tick_effect_colors(vm_, actors_, *field_);
    FieldSnes& map_out = out_.map();
    map_out.set_window_mirror(out_.text().mirror_rows());  // Zellen unter dem Kartenrand lesen den BG3-Spiegel
    map_out.stream(*field_);
    map_out.stamp(*field_);
    map_out.sync(*field_);
    // Anzeigeliste ($8FC5B3, $8096BA, $808FED) nach Figuren und Kachelanimation.
    ActorView view = FieldActors::view(vm_.mem);
    view.bg1_x = field_->layer_x[0];
    view.bg1_y = field_->layer_y[0];
    // The list has the figures as they are before the effect scripts: a new palette of theirs shows one pass later.
    const std::vector<Actor> figures = FieldActors::actors(vm_.mem);
    const auto hud = FieldActors::hud_draws(vm_.mem);
    out_.apply_loader_output();
    std::vector<SpriteDraw> numbers = run_effect_scripts();  // particles and balls, then the damage numbers $90D800
    if (const auto color = tick_numbers(vm_.mem, actors_.rom(), numbers))
        actors_.queue_color(kNumberColorIndex, *color);
    message_pass([this, hud, figures, view, numbers = std::move(numbers), shots = shot_sprites(),
                  tiles_left = Field::kAnimChangesPerTick - tile_changes] {
        out_.figures().compose(hud, figures, view, tiles_left, actors_.bolt_draws(), shots, numbers);
        search_paths();
    });
}
// NOLINTEND(bugprone-unchecked-optional-access)

// $9198EE, called from $8EE465.
std::vector<SpriteDraw> ScriptMap::run_effect_scripts() {
    EffectScriptTick tick = tick_effect_scripts(vm_, actors_);
    for (const std::uint16_t id : tick.sounds) play_sound(id);
    for (const std::uint16_t figure : tick.hp_changed)
        if (figure >= script::kBoyEntity) redraw_hp(figure);
    if (!tick.unsupported.empty()) actors_.figure_pass().note(tick.unsupported);
    effect_sprites_ = std::move(tick.sprites);
    return std::move(tick.direct);
}

std::vector<ShotSprite> ScriptMap::shot_sprites() const {
    std::vector<ShotSprite> all = effect_sprites_;
    const std::vector<ShotSprite> flying = projectile_sprites(vm_.mem);
    all.insert(all.end(), flying.begin(), flying.end());
    return all;
}

void ScriptMap::message_pass(std::function<void()> then) {
    // $8CC7F9; Aufbauen und Schließen warten ein Bild, danach geht der Durchlauf mit der Anzeigeliste ($8096BA) weiter.
    const script::MessageStep step = script::step_messages(vm_);
    if (step == script::MessageStep::None) return then();
    pass_rest_ = [this, step, then = std::move(then)] {
        if (step == script::MessageStep::Show) {
            script::show_current_message(vm_, *this);
        } else {
            script::close_message_window(vm_, *this);
        }
        then();
    };
}

void ScriptMap::search_paths() {
    // $8F97C8 in der Leerlaufschleife: das Original sucht, solange das Bild Zeit lässt; die Engine macht je Durchlauf
    // eine volle Runde. Der Vorspann (kein Spieler) hat keine Wege.
    if (!plays_map()) return;
    const CollisionGrid map = grid();
    const PathContext path = actors_.figure_pass().path_context(map);
    ControlBlocks control(vm_.mem, &path);
    const auto& seam = actors_.figure_pass().idle_search;
    for (int i = 0; seam ? seam(vm_.mem, i) : i < kSearchSteps; ++i) control.search_next();
    if (!control.unsupported.empty()) actors_.figure_pass().note(control.unsupported);
}

// field_ ab load_map gesetzt, change_map prüft vorher.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
void ScriptMap::sync_field_camera() {
    // Parallaxe aus den Variablen, die Skripte und Lader setzen ($22FA/$22FB, $2417/$2419 = $2258 + $1BF/$1C1,
    // Grundwert $0F3A, Zuschlag $241B/$241D), dann die Lage der Ebenen zum Ausschnitt $59/$5B.
    field_->parallax = {vm_.mem[script::kParallaxX],    vm_.mem[script::kParallaxY],   vm_.r16(script::kParallaxSubX),
                        vm_.r16(script::kParallaxSubY), vm_.r16(script::kCamFraction), vm_.r16(script::kParallaxAddX),
                        vm_.r16(script::kParallaxAddY)};
    field_->set_camera(vm_.r16(script::kScrollX), vm_.r16(script::kScrollY));
}
// NOLINTEND(bugprone-unchecked-optional-access)

void ScriptMap::wait_frames(int n, bool nmi, const std::function<void()>& then) {
    if (n <= 0) {
        if (then) then();
        return;
    }
    for (int i = 0; i < n; ++i) waits_.push_back({nmi, i + 1 == n ? then : std::function<void()>{}});
    nmi_ = waits_.front().nmi;
    vm_.suspend();
}

}  // namespace evermore
