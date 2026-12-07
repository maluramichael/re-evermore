// Ringmenü auf der Karte (scene/script_map.h): solange ein Ring offen ist, läuft die Hauptschleife $8EE3EF nicht.
// Je Videobild: ein Schritt des Rings, Kamera und Streaming ($90987B), Ring, HUD-Figur und Figuren ($8EAE85). Zähler
// $0B19, Zufall, Skripte, Figurenzüge, Kachelanimation, Farbzyklen und HUD-Kästen stehen; die Musik läuft weiter.
#include "scene/script_map.h"
#include "script/text_box.h"

namespace evermore {

// field_ ab load_map gesetzt; ring_ nur auf einer Karte mit Spielerfigur, und nur sie fordert den Ring an.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
bool ScriptMap::ring_pass() {
    if (!ring_) return false;
    if (ring_window_closing_) {
        // $8EA3BA wartet nach den Farben ein Bild und schließt dann das Titelfenster, $8CC920 baut eine angehaltene
        // Meldung wieder auf. Danach folgt ein Durchlauf ($8EE514): eine zweite Anforderung kommt erst danach dran.
        ring_window_closing_ = false;
        out_.text().close(text_.window, placement());
        script::resume_messages(vm_, *this);
        return false;
    }
    if (ring_->active()) {
        ring_frame(ring_->step(vm_.mem, buttons_), false);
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
    // Eine laufende Meldung geht vorher zu, dafür wartet das Original ein Bild ($8CC906 -> $8CB1AC).
    if (vm_.r16(script::kMessageTimer) & 0x7FFF)
        ring_after_message_ = owner;
    else
        open_ring(*owner);
    return true;
}

void ScriptMap::open_ring(menu::RingOwner owner) {
    script::hold_messages(vm_, *this);
    ring_frame(ring_->open(owner, vm_.mem, buttons_), true);
}

void ScriptMap::ring_frame(const menu::RingStep& step, bool opened) {
    if (step.sound != 0) play_sound(step.sound);  // $8C8662, Kommando $04
    if (opened) ring_out_.darken(*field_, out_);
    if (!ring_->active()) return close_ring();
    if (step.icons_loaded) ring_out_.load_palettes(*ring_, out_);
    if (step.window_opened) open_ring_title();
    if (step.title) {
        text_window_clear(text_.window);  // $8CB2F2
        ring_->write_title(text_.window, font_, vm_.mem);
        sync_text_to_vm();
    }
    actors_.follow_camera(vm_);
    sync_field_camera();
    FieldSnes& map_out = out_.map();
    map_out.set_window_mirror(out_.text().mirror_rows());
    map_out.stream(*field_);
    if (!step.drawn) return;
    ActorView view = FieldActors::view(vm_.mem);
    view.bg1_x = field_->layer_x[0];
    view.bg1_y = field_->layer_y[0];
    // Den Bildzähler $0100 führt die Engine nicht: das markierte Symbol blinkt nach der eigenen Bildnummer.
    const auto draws = ring_out_.draws(*ring_, vm_.mem, step.cursor, static_cast<std::uint16_t>(frame_));
    out_.figures().compose(vm_.mem, view, Field::kAnimChangesPerTick, draws, false);  // ohne Geschosse
}

void ScriptMap::open_ring_title() {
    FieldRing::setup_title_window(vm_.mem);
    sync_text_from_vm();
    text_window_clear(text_.window);
    out_.text().place(text_.window, placement());
    out_.text().frame(text_.window, placement());
}

void ScriptMap::close_ring() {
    ring_->leave(vm_.mem);
    ring_out_.restore(*field_, vm_.mem, out_);
    vm_.w16(script::kTextWindows + script::kTextState, 0);
    ring_window_closing_ = true;
}
// NOLINTEND(bugprone-unchecked-optional-access)

}  // namespace evermore
