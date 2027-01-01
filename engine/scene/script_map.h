#pragma once
// Scripted map: the main game loop ($8EE3EF), the script VM and its host (script::ScriptHost), shared by the intro
// (scene/intro) and the field scene (game/field_stage). The intro runs as a cutscene without input. On the map,
// buttons control the player character.
//
// Scene state includes VM memory (variables, slots, camera, brightness, text window structure, actor blocks), the
// map (Field), text windows (TextScreen), actors (ActorEngine, scene/actors.h), and sound commands with frame
// numbers. MapSnes (scene/map_snes) handles SNES output on behalf of this scene.
//
// Timing follows the original: one main loop pass per frame. Commands that wait for frames in the original suspend
// the script runner: frame waits ($80858C, $8085D8), text (one inner pass without the runner for each pause and
// slow glyph, $1438), and map changes (loader during forced blank). The engine omits the original's processing time
// for song uploads and loading (lost cycles in docs/plan.md).
//
// Frame number F follows the oracle (Mesen ppu.frameCount, PAL).
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/actors.h"
#include "scene/effect_script.h"
#include "scene/field.h"
#include "scene/field_page.h"
#include "scene/field_ring.h"
#include "scene/field_target.h"
#include "scene/flight.h"
#include "scene/flight_snes.h"
#include "scene/game_over.h"
#include "scene/game_over_snes.h"
#include "scene/leave_fade.h"
#include "scene/map_handover.h"
#include "scene/map_snes.h"
#include "scene/name_entry_snes.h"
#include "scene/page_snes.h"
#include "scene/pass_seam.h"
#include "scene/ring_snes.h"
#include "scene/sound_command.h"
#include "scene/text_screen.h"
#include "script/host.h"
#include "script/vm.h"
#include "text/font.h"
#include "text/window.h"
#include "text/window_snes.h"
#include "world/room.h"

namespace evermore {

class ScriptMap : public script::ScriptHost {
public:
    using RoomLookup = std::function<const Room*(int map)>;
    static constexpr std::uint16_t kSong = 0x0E4D;

    // Enter a map with memory (128 KiB, $7E0000 at 0, no running script), map from, and output as left by the
    // previous scene. rom, the maps from rooms, the ring menu tables and page backdrop, and the flight data must
    // all outlive this scene.
    ScriptMap(Bytes rom, RoomLookup rooms, span<const std::uint8_t> memory, const MapHandover& from, int frame,
              const menu::RingRom& ring_tables, const NameEntryData& menu_screen, const FlightData& flight_data);
    // Script commands point to the scene, so it cannot be copied (game/field_stage replays to make snapshots).
    ScriptMap(const ScriptMap&) = delete;
    ScriptMap& operator=(const ScriptMap&) = delete;
    PassSeam before_figures;  // Empty during play. Also runs at flight start ($0E72 = type), before setup.
    void teleport(int map, std::uint16_t x, std::uint16_t y);  // game/teleport.h; before the first step
    // Advance one frame. buttons contains pad bits (scene/pad.h). Without a player character they only end pauses
    // and button waits.
    void step(std::uint16_t buttons);
    int frame() const { return frame_; }
    // Escape pod flight ($99, script_map_flight.cpp): the map pauses and the flight runs one pass per frame,
    // exposed by flight().
    bool flying() const { return flight_.has_value(); }
    const Flight* flight() const { return flight_ ? &*flight_ : nullptr; }
    const NameEntryState* name_input() const { return naming_ ? &naming_->logic() : nullptr; }  // Script $7F
    // Game Over after the boy's death, otherwise nullptr. Phase Done ends the map.
    const GameOver* game_over() const { return over_ ? &*over_ : nullptr; }
    // START ends the demo: the fade out of the map loop, otherwise nullptr.
    const LeaveFade* leaving() const { return leaving_ ? &*leaving_ : nullptr; }
    const script::Vm& script() const { return vm_; }
    void recover_gaps();  // In game, a script gap ends the script, closes the window and releases the actors
                          // (script::Vm::gap)
    int map() const { return vm_.r16(script::kMap); }
    const Field& field() const { return *field_; }  // NOLINT(bugprone-unchecked-optional-access): map loaded
    const FieldSnes& field_snes() const { return out_.map(); }
    const TextWindow& text() const { return text_.main.content; }
    bool text_shown() const { return text_.main.open; }
    // Actors in draw chain $3DDF (address), in chain order.
    std::vector<std::uint16_t> figures() const;
    // The last frame's actor pass, including events and unimplemented branches.
    const FieldActors& actors() const { return actors_.figure_pass(); }
    FieldActors& actors() { return actors_.figure_pass(); }
    const std::vector<SoundCommand>& apu_commands() const { return apu_; }
    std::array<std::uint8_t, 4> layers() const { return out_.layers; }
    // What flies or shines at figures in the last pass ($90DBC1, $9081F0), for the display list and the wide picture.
    std::vector<ShotSprite> shot_sprites() const;
    const std::vector<SpriteDraw>& side_draws() const { return shown_side_draws_; }
    WideLayout wide_layout(int width) const;
    bool wide_spell_selection() const { return target_ && target_->wide(); }
    void set_spell_target_width(int width) { spell_target_width_ = width; }
    // An open or pending ring menu or one of its pages gets video frames without main loop passes.
    bool in_ring() const {
        return (ring_ && ring_->active()) || page_ || ring_after_message_ || FieldRing::requested(vm_.mem);
    }
    bool choosing() const { return choosing_.has_value(); }              // a text waits for an answer
    const FieldRing* ring() const { return ring_ ? &*ring_ : nullptr; }  // Null in cutscenes without a player
    std::uint16_t pointed_at() const { return target_ ? target_->target() : std::uint16_t{0}; }  // in a target choice
    // A regular map frame, excluding flight and menu frames (widescreen, scene/wide_view).
    bool plain_field() const { return !flight_ && !(page_ && page_->on_menu_screen()); }
    int song() const { return vm_.r16(kSong); }  // Current song (.spc number as in $0E4D), 0 = none
    // Frame F in SNES format (built at NMI, MapSnes::compose).
    const PpuState& ppu() const { return shown_; }
    // Map, output and text display at the end of the last pass, before NMI presents it.
    MapHandover handover() const;
    // Replay this scene. Returns nullptr while a command waits for frames or text is running, since commands refer
    // to them.
    std::unique_ptr<ScriptMap> copy() const;
    void set_save_ram(const Sram& ram, std::function<void(const Sram&)> saved);

    CollisionGrid grid() const;  // Map collision grid, also used by autopilot pathfinding
    // ScriptHost
    void music(std::uint8_t id) override;
    void sound(std::uint8_t id) override;
    void volume_fade(bool in) override;
    void music_volume(std::uint8_t volume) override;
    void music_tempo(std::uint16_t tempo) override;
    void set_object(int index, std::uint16_t target, bool immediate) override;
    void set_tile_animation(int group, std::uint16_t start, std::uint16_t end) override;
    int object_count() const override;
    bool object_at_target(int index) const override;
    void screen_off(std::function<void()> then) override;
    void wait_frame(std::function<void()> then) override;
    void camera_placed() override;
    void clear_window(int width, int height, std::function<void()> then) override;
    void text_box() override;
    void open_window() override;
    void show_text(int id) override;
    void set_font(int index) override;
    void clear_text() override;
    void close_window(std::function<void()> then) override;
    void show_message(std::uint32_t entry) override;
    void open_purse() override;
    void show_purse(std::uint32_t amount) override;
    void close_purse() override;
    bool open_shop_ring(std::uint16_t keeper, bool sell) override;
    void set_layers(std::array<std::uint8_t, 4> v) override;
    void color_fade(const ColorFade& f) override;
    void cycle_colors(const ColorCycle& c) override;
    void cast_spell(const SpellCast& c) override;
    void change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) override;
    void mode7_flight() override;

protected:
    // No map yet. The intro and new game start here and load it with load_map.
    ScriptMap(Bytes rom, RoomLookup rooms, span<const std::uint8_t> memory, MapSnes out, int frame);
    void loader_hud();  // $9092B1: loader HUD (boxes, HP, charge bar)
    // At the start of each pass (after $0B19++, before the script runner).
    virtual void pass_begins() {}
    // Output of map loader $908E95 used by scripts, camera and renderer.
    void load_map(int map, FieldCarry carry, span<const std::uint8_t> vram_before);
    void compose();

    Bytes rom_;
    script::Vm vm_;
    ActorEngine actors_;
    MapSnes out_;
    GridBefore grid_before_;
    int first_pass_frame_ = 0;  // The main loop is paused before this frame (new game loader)

private:
    struct Wait {
        bool nmi = true;              // NMI runs this frame (off during song loading)
        std::function<void()> after;  // After this frame and before the next
    };
    enum class TextStep : std::uint8_t { Pass, Wait, Done };

    WindowPlacement placement(const ScriptWindow& w) const { return window_placement(vm_.mem, w.record); }
    void sync_field_camera();
    void request_loader_output();
    void begin_pass();
    void end_pass();
    void hear_figures();
    void figure_pass();
    void start_event(const FieldEvent& event);
    void glow_pass();
    void charge_rows();
    void redraw_hp(std::uint16_t figure);
    void finish_pass();
    // Ring menu (script_map_ring.cpp): true if the ring owns this frame.
    bool ring_pass();
    void open_ring(menu::RingOwner owner);
    void ring_frame(const menu::RingStep& step);
    // A frame without a pass: camera and streaming, with compose_figures, draws, the HUD figure and actors.
    void standing_frame(span<const SpriteDraw> draws, bool compose_figures);
    void open_ring_title();
    void close_ring();
    void open_second_window();
    void close_shop_windows();
    std::vector<SpriteDraw> run_effect_scripts();
    void start_target(std::uint16_t mode, std::uint16_t first, bool formula = false);
    void start_item_target(std::uint16_t item);
    void start_formula_target(std::uint16_t formula);
    void target_frame();
    void show_target(bool title);
    // One status page frame. Returns false if the page returned to the field on this frame.
    bool page_frame();
    void leave_page();
    void message_pass(std::function<void()> then);
    // Flight (script_map_flight.cpp): one pass of its loop and the return to the map.
    void flight_frame();
    void leave_flight();
    void restore_after_flight(int box);
    void open_name_input(std::uint16_t operand);  // $7F (script_map_naming.cpp), the command waits until input ends
    void name_input_frame();
    void search_paths();
    // Death (script_map_death.cpp): heal command $95, Game Over setup and one step per frame.
    void install_heal_op();
    void start_game_over();
    void lay_down();
    void game_over_frame();
    bool start_leaves_demo();
    void leave_frame();
    void play_figure_sounds();
    void draw_hud_boxes(int next);
    void inner_pass();
    void continue_pass();
    void after_runner();
    void wait_frames(int n, bool nmi, const std::function<void()>& then);
    // One step of closing or opening a framed window (script_map_text.cpp).
    void close_pass();
    void open_pass();
    bool start_choice(int first);
    void open_script_page(std::unique_ptr<Page> page);
    void script_page_frame();
    void wait_frame();
    void writer_frame();  // One frame while the text writer runs
    void choice_pointer(bool shown);
    void choice_pass();
    TextStep advance_text();
    TextStep run_writer();
    // Wait for a button during text ($8CA605, $8CA66A).
    TextStep wait_for_button();
    bool take_confirm();
    bool framed_window(const ScriptWindow& w) const;
    void more_mark(bool shown);
    void sync_text_from_vm(ScriptWindow& w);
    void sync_text_to_vm(const ScriptWindow& w);
    void send_apu(std::uint8_t cmd, std::uint16_t param);
    void play_sound(std::uint16_t command);
    void volume_step();

    Font font_;
    TextScreen text_;                // Script text windows. writer, choice and rolling belong to the main window.
    std::optional<FieldRing> ring_;  // Only present with a player character
    RingSnes ring_out_;
    int spell_target_width_ = 0;
    bool formula_target_ = false;
    std::vector<SpriteDraw> side_draws_, shown_side_draws_;
    std::optional<FieldTarget> target_;                  // Target selection while the ring is paused
    std::function<void(ScriptMap&)> on_target_;          // what the choice of target_ starts
    std::vector<ShotSprite> effect_sprites_;             // of the last pass
    std::optional<FieldPage> page_;                      // Status page opened from the ring
    std::optional<PageSnes> page_out_;                   // Set together with ring_
    std::optional<menu::RingOwner> ring_after_message_;  // waits for the frame that closes a message ($8CC906)
    bool ring_window_closing_ = false;                   // The title window leaves the tilemap on the next frame
    RoomLookup rooms_;
    const Room* room_ = nullptr;
    std::optional<Field> field_;
    std::optional<TextWriter> writer_;
    int pause_left_ = 0;
    std::optional<TextStop> button_wait_;
    std::optional<WindowClosing> closing_;
    std::optional<ChoiceInput> choosing_;
    // Save menu ($8C), with its own copy of the saves for replaying saves in snapshots. saved_ reports the result.
    std::optional<Sram> save_ram_;
    std::uint8_t sound_option_ = 1;  // $306000 even without saves. Control Prefs displays and toggles it.
    std::function<void(const Sram&)> saved_;
    bool script_page_ = false;  // The open page belongs to a script command instead of the ring
    std::array<std::uint16_t, 128> colors_before_page_{};  // Map OBJ colors to restore when returning to the field
    std::optional<int> opening_;                           // Number of rows to add next while a framed window opens
    const FlightData* flight_data_ = nullptr;              // Only present with a player character
    std::optional<Flight> flight_;
    std::optional<FlightSnes> flight_out_;  // Set together with flight_
    std::optional<NameEntryScene> naming_;
    std::uint16_t naming_buffer_ = 0;  // Name buffer in VM memory for the active name prompt
    std::optional<GameOver> over_;
    std::optional<GameOverSnes> over_out_;  // Set with over_ unless the screen was blank on death
    std::optional<LeaveFade> leaving_;
    int clear_waits_ = 0;
    TextStep text_step_ = TextStep::Done;
    std::vector<Wait> waits_;  // Pending frame waits, next one first
    // Remainder of a pass after a frame wait outside the script runner (HUD boxes, $8F87D4 -> $80858C).
    std::function<void()> pass_rest_;
    bool nmi_ = true;
    bool player_ = false;  // True for button control on the map, false for a cutscene without input (intro)
    bool plays_map() const;
    std::uint16_t buttons_ = 0;
    std::vector<SoundCommand> apu_;
    int frame_ = 0;
    int last_figure_frame_ = 0;  // Frame of the previous actor pass (delay counter $8FDBFD)
    PpuState shown_;
};

}  // namespace evermore
