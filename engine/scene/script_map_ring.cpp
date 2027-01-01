// Ring menu on the map (scene/script_map.h): an open ring or page pauses the main loop $8EE3EF. Each video frame
// advances the ring or target selection, updates the camera and streams tiles ($90987B), then draws the ring or
// arrow, the HUD figure and actors ($8EAE85). Counter $0B19, RNG, scripts, actor updates, tile animation, color
// cycles and HUD boxes are paused while music continues. A page replaces the entire frame (scene/field_page).
#include "core/format.h"
#include "scene/formula.h"
#include "scene/hud.h"
#include "scene/script_map.h"
#include "script/text_box.h"
#include "text/dialogue.h"

namespace evermore {
// field_ is set by load_map. ring_ is present only on a map with a player character, which alone requests the ring.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
bool ScriptMap::ring_pass() {
    if (!ring_) return false;
    if (page_) return page_frame();
    if (ring_window_closing_) {
        // $8EA3BA waits one frame after restoring the colors, then closes the title window. $8CC920 restores a
        // paused message. A pass follows ($8EE514) before a second request can be handled.
        ring_window_closing_ = false;
        out_.text().close(text_.main.content, placement(text_.main));
        script::resume_messages(vm_, *this);
        return false;
    }
    if (ring_->active()) {
        if (target_)
            target_frame();
        else
            ring_frame(ring_->step(vm_.mem, buttons_));
        return true;
    }
    if (ring_after_message_) {
        const menu::RingOwner owner = *ring_after_message_;
        ring_after_message_.reset();
        open_ring(owner);
        return true;
    }
    const std::optional<menu::RingOwner> owner = FieldRing::take_request(vm_.mem);
    if (!owner) return false;
    // Close any visible message first. The original waits one frame for this ($8CC906 -> $8CB1AC).
    if (vm_.r16(script::kMessageTimer) & 0x7FFF)
        ring_after_message_ = owner;
    else
        open_ring(*owner);
    return true;
}

void ScriptMap::open_ring(menu::RingOwner owner) {
    script::hold_messages(vm_, *this);
    const menu::RingStep step = ring_->open(owner, vm_.mem, buttons_);
    ring_out_.darken(*ring_, *field_, out_);
    ring_frame(step);
}

void ScriptMap::ring_frame(const menu::RingStep& step) {
    if (step.sound != 0) play_sound(step.sound);  // $8C8662, command $04
    if (step.outcome == menu::RingOutcome::Page) {
        // $8E92AE: a page leaves the ring without animation. Colors, enemies and $143C stay as they are until the
        // return.
        if (std::unique_ptr<Page> page = make_page(step.command)) {
            page_.emplace(std::move(page));
            return;
        }
    }
    // $8E9101: the purse is written before a sale of the last piece closes the ring.
    if (step.outcome == menu::RingOutcome::Buy || step.outcome == menu::RingOutcome::Sell)
        script::show_purse(vm_, *this);
    if (!ring_->active()) return close_ring();
    if (step.outcome == menu::RingOutcome::Targeting) {
        on_target_ = [](ScriptMap& map) { map.target_->remember_for_fight(map.vm_.mem); };
        return start_target(FieldTarget::kFightMode, vm_.r16(FieldTarget::kLastTarget));
    }
    if (step.outcome == menu::RingOutcome::UseItem) return start_item_target(step.parameter);
    if (step.outcome == menu::RingOutcome::CastFormula) return start_formula_target(step.parameter);
    if (step.icons_loaded) ring_out_.load_palettes(*ring_, out_);
    if (step.window_opened) open_ring_title();
    if (step.title) {
        text_window_clear(text_.main.content);  // $8CB2F2
        ring_->write_title(text_.main.content, font_, vm_.mem);
        sync_text_to_vm(text_.main);
    }
    // The engine uses its own frame number for the blinking icon in place of frame counter $0100.
    std::vector<SpriteDraw> draws;
    if (step.drawn) draws = ring_out_.draws(*ring_, vm_.mem, step.cursor, static_cast<std::uint16_t>(frame_));
    side_draws_.clear();
    standing_frame(draws, step.drawn);
}

void ScriptMap::standing_frame(evermore::span<const SpriteDraw> draws, bool compose_figures) {
    actors_.follow_camera(vm_);
    sync_field_camera();
    FieldSnes& map_out = out_.map();
    map_out.set_window_mirror(out_.text().mirror_rows());
    map_out.stream(*field_);
    if (!compose_figures) return;
    ActorView view = FieldActors::view(vm_.mem);
    view.bg1_x = field_->layer_x[0];
    view.bg1_y = field_->layer_y[0];
    out_.figures().compose(FieldActors::hud_draws(vm_.mem), FieldActors::actors(vm_.mem), view,
                           Field::kAnimChangesPerTick, draws, {});  // Without projectiles
}

// $8E8CA7: the selection starts at the figure that opened the ring. Without a free effect slot the ring goes on.
void ScriptMap::start_item_target(std::uint16_t item) {
    const std::optional<ItemUse> use = item_use(rom_, item);
    if (!use) actors_.figure_pass().note(evermore::format("item {} from the ring: effect not built ($8EA873)", item));
    if (!use || free_effect_slot(vm_.mem) == 0) return ring_frame(ring_->resume(vm_.mem));
    on_target_ = [use = *use](ScriptMap& map) {
        start_item_effect(map.vm_, use, map.vm_.r16(kRequestFigure), map.target_->target());
    };
    start_target(use->target_mode, vm_.r16(kRequestFigure));
}

// $8E890C: without the ingredients the ring just stays; without a free slot it comes back like from the target choice.
void ScriptMap::start_formula_target(std::uint16_t formula) {
    const std::optional<FormulaUse> use = formula_use(formula);
    if (!use) {
        actors_.figure_pass().note(evermore::format("formula {} from the ring: not built ($8EA777)", formula / 2));
        return ring_frame(ring_->resume(vm_.mem));
    }
    const menu::RingRom& tables = ring_->tables();
    if (menu::formula_uses(tables, menu::read_ring_inventory(tables, vm_.mem), formula) == 0)
        return ring_frame(ring_->refuse(vm_.mem));
    if (free_spell_slot(vm_.mem) == 0) return ring_frame(ring_->resume(vm_.mem));
    on_target_ = [use = *use, cost = tables.formula_cost(formula)](ScriptMap& map) {
        cast_formula(map.vm_, map.actors_, use, {cost, map.vm_.r16(kRequestFigure), map.target_->targets()});
    };
    start_target(use->target_mode, vm_.r16(FieldTarget::kLastTarget), true);
}

// $8E917A: the target arrow replaces the ring and cursor, and the title names the target.
void ScriptMap::start_target(std::uint16_t mode, std::uint16_t first, bool formula) {
    formula_target_ = formula;
    target_.emplace(rom_);
    out_.load_obj_palette(FieldTarget::kPaletteRow, FieldTarget::kPalette);
    const WideLayout layout = wide_layout(formula_target_ ? spell_target_width_ : 0);
    if (target_->start(vm_.mem, mode, first, layout)) return show_target(true);
    target_.reset();
    ring_frame(ring_->resume(vm_.mem));
}

void ScriptMap::target_frame() {
    const WideLayout layout = wide_layout(formula_target_ ? spell_target_width_ : 0);
    const FieldTarget::Step step = target_->step(vm_.mem, buttons_, layout);
    if (step.result == FieldTarget::Result::None) return show_target(step.changed);
    const bool cancelled = step.result == FieldTarget::Result::Cancelled;
    if (!cancelled) on_target_(*this);
    target_.reset();
    side_draws_.clear();
    ring_frame(cancelled ? ring_->resume(vm_.mem) : ring_->close_now(vm_.mem));
}

void ScriptMap::show_target(bool title) {
    if (title) {
        text_window_clear(text_.main.content);  // $8CB2F2
        TextWriter(text_.main.content, font_, target_->title(vm_.mem)).run();
        sync_text_to_vm(text_.main);
    }
    side_draws_ = target_->draws(vm_.mem);
    standing_frame(side_draws_, true);
    if (!formula_target_) side_draws_.clear();
}

bool ScriptMap::page_frame() {
    const PageContext context{rom_, ring_->tables(), font_, vm_.mem, &sound_option_};
    const PageFrameStep step = page_->step(context, vm_, buttons_);
    if (step.sound != 0) play_sound(step.sound);
    if (step.apu_cmd != 0) {
        send_apu(step.apu_cmd, step.apu_param);
        // The original writes $306000 to battery-backed RAM immediately.
        if (save_ram_) save_ram_->set_sound_option(sound_option_);
        if (save_ram_ && saved_) saved_(*save_ram_);
    }
    if (step.clear_sprites) out_.figures().compose_menu({});
    if (step.enter) page_out_->enter(shown_);
    if (step.show) {
        for (const PagePalette& p : page_->page().palettes()) out_.load_obj_palette(p.row, p.pointer);
        page_out_->show(page_->page().screen(), vm_.mem);
    }
    if (step.draw) out_.figures().compose_menu(step.sprites);
    if (!step.leave) return true;
    leave_page();
    return false;
}

// $8CE79B, $8CE376: fade out, show a menu page and return to the map. The command waits for the page to close.
void ScriptMap::open_script_page(std::unique_ptr<Page> page) {
    if (!ring_ || !page_out_) return vm_.fail("Menüseite eines Skripts ohne Menübild");
    page_.emplace(std::move(page));
    script_page_ = true;
    colors_before_page_ = out_.obj_colors();
    vm_.suspend();
}

void ScriptMap::script_page_frame() {
    if (page_frame()) return;
    script_page_ = false;
    continue_pass();
}

// $8EE08B through $8F87D4: rebuild map, window system and HUD, leave the ring and discard pending messages.
void ScriptMap::leave_page() {
    if (!script_page_) ring_->leave(vm_.mem);
    out_.return_from_menu(*field_, page_out_->ppu(), vm_.r16(script::kWindowStyleOption));
    if (script_page_)
        out_.queue_colors(
            {ObjColorUpload{ObjPaletteSnes::kFirstColor, {colors_before_page_.begin(), colors_before_page_.end()}}});
    else
        ring_out_.restore(*field_, vm_.mem, out_);
    for (const Field::Hud& box : {boy_hud(vm_.mem), dog_hud(vm_.mem)})
        if (box.on) out_.put_hud_box(box);
    script::reset_text_windows(vm_);  // $8CAED7
    page_.reset();
}

void ScriptMap::open_ring_title() {
    ScriptWindow& w = text_.main;
    FieldRing::setup_title_window(vm_.mem);
    sync_text_from_vm(w);
    text_window_clear(w.content);
    out_.text().place(w.content, placement(w));
    out_.text().frame(w.content, placement(w));
    if (ring_->menu().shop()) out_.text().fill(2, 2, 28, 2, kBg3HoleEntry);  // $8EA1BD: for the coin
}

void ScriptMap::close_ring() {
    ring_->leave(vm_.mem);
    ring_out_.restore(*field_, vm_.mem, out_);
    if (ring_->menu().shop()) return close_shop_windows();
    vm_.w16(script::kTextWindows + script::kTextState, 0);
    ring_window_closing_ = true;
}
// NOLINTEND(bugprone-unchecked-optional-access)

}  // namespace evermore
