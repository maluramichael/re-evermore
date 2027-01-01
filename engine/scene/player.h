#pragma once
// Map characters with a player character: one frame of the character loop $8FAF5F (frame tick $0F38, each character's
// cell word, height, timer, control $8FCBB3, and animation tick $9080D2 with movement via $8FAD02), then step triggers
// ($8FB01E) and camera ($909E98). Address derivation: secret-of-evermore-re docs/movement.md. Implemented is what the
// first playable map (map 70) needs through the container: the player character with D-pad, run button, and B (talk,
// button trigger, attack), character collisions, NPCs that remain in their stand scripts, enemies (scene/monster), hits
// and reactions (scene/fight), and projectiles (scene/effects). Unsupported branches (carried characters, damage
// numbers, death) are counted by unsupported(); the character stays as it is there.
//
// Meaningful state lives in the scene's WRAM image (128 KB, $7E0000 at 0; during the intro, the script VM's memory,
// otherwise a separate map scene image): character blocks, camera, frame tick, button state, random state, and map
// settings, read where the game reads them. FieldActors holds ROM tables, steering, events and palette requests from
// the last pass, counts and locations of unsupported branches, an error (then it stops), and only during a call the
// image, map, button state, current character, and scratch values. Each call supplies the image so scene copies
// (snapshots) keep their own. scene/player_snes turns this into OAM and sprite VRAM. Calls do not throw: a broken
// character chain stops as a VM does.
#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "core/span.h"

#include "combat/data.h"
#include "core/bytes.h"
#include "scene/field_event.h"
#include "scene/fight.h"
#include "scene/pad.h"
#include "sprite/actor.h"
#include "sprite/anim.h"
#include "sprite/segments.h"
#include "sprite/sprite_rom.h"
#include "world/movement.h"
#include "world/path.h"

namespace evermore {

// Animation sound: command word for $8C8662, or with params the value for command $30 before it.
struct AnimSound {
    std::uint16_t value = 0;
    bool params = false;
    bool operator==(const AnimSound& o) const { return value == o.value && params == o.params; }
    bool operator!=(const AnimSound& o) const { return !(*this == o); }
};

// HUD character at the bottom ($8FC5DD boy left, $8FC619 dog right): metasprite and screen position, drawn directly
// before the display list.
struct HudFigure {
    bool visible = false;
    std::uint32_t metasprite = 0;
    std::uint16_t x = 0, y = 0;
    std::uint8_t attr = 0;
};

// Metasprites of the four coins in the order of the money at $0AC6, from the animation script $CA5D8C.
inline constexpr std::array<std::uint32_t, 4> kCoinSprites = {0xD146CA, 0xD146D1, 0xD146D8, 0xD146DF};
inline constexpr std::uint16_t kCoinPalette = 0xAAD0;                   // $8CEA20, $8E9FDD
inline constexpr std::uint16_t kPurseCoinX = 0x60, kPurseCoinY = 0xA2;  // beside the purse ($908D6C)

class FieldActors;
struct PathContext;  // scene/steering.h

// Enemy control types (character block +$03 is an offset in jump table $8FCB75).
inline constexpr std::uint8_t kEnemyWalker = 0x00;     // $8FD2F5: walks and attacks (Guardbots)
inline constexpr std::uint8_t kEnemyRooted = 0x08;     // $8FD6A5: rooted, attacks within range
inline constexpr std::uint8_t kEnemyFlyer = 0x0C;      // $8FD4A5: hovers, otherwise like $8FD2F5
inline constexpr std::uint8_t kEnemyCommanded = 0x0A;  // $8FD718: commanded character (village)
inline constexpr std::uint8_t kEnemyTarSkull = 0x0E;   // $8FD6BF: stands in the tar, strikes with its long neck

// Steering beyond buttons: scripts (WALK_REL $8FAA33/$8FAA84, WAIT_DEST) and dog following ($8F98E8, $8FA6D4)
// steer characters through WRAM control blocks ($3BC9 + X, indexes at +$6A, +$6C, +$98; for example flags $3C12+X,
// target $3C1C/$3C1E+X). FieldActors calls them at the original call sites; stepping, subpixels, collision, and pushing
// remain shared movement (animation script with opcode $42 via $8FAD02). The steering object handles arrival and
// waiting for it (WAIT_DEST) in its control blocks. block is the current character's block (copied to the image at
// the end of its turn); FieldActors::wram() provides the image.
class ActorSteering {
public:
    virtual ~ActorSteering() = default;
    // $8F9BC6 (+$6C >= 0, from $8FCCCA): set direction +$22 toward target (the original sets +$10 bit 11).
    // Then FieldActors chooses as in $8FCCD2: +$14 bit 11 runs ($908279), otherwise walks ($90824B).
    virtual void steer(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) = 0;
    // $8FA784: after each accepted step ($8FC2DF), for each control block at +$6A, +$6C, and (from $4E89) +$98.
    virtual void moved(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) = 0;
    // $8FD03D: the uncontrolled dog (type 6) with control block +$98, all steering (follow, rest); it
    // starts its own scripts through walk/run_script/start_action.
    virtual void partner(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) = 0;
    // Logic for an enemy of type type (kEnemy...). opcode is the command at its animation pointer ($8FCCBE).
    virtual void enemy(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint8_t type,
                       std::uint8_t opcode) = 0;
};

class FieldActors final : private AnimHost {
public:
    explicit FieldActors(evermore::span<const std::uint8_t> rom);
    // Steering for scripts and dog following (nullptr: these branches count as unsupported()). FieldActors does not own
    // it: it must outlive FieldActors and all its copies (scene snapshots copy the pointer too), or be unregistered
    // first with set_steering(nullptr).
    void set_steering(ActorSteering* steering) { steering_ = steering; }
    // Start character scripts as the original does: walk $90824B, run without charge check $908279, stand
    // $90828E, or an action table entry $908124. For steering.
    void walk(ActorBlock& b);
    void run_script(ActorBlock& b);
    void stand(ActorBlock& b);
    void start_action(ActorBlock& b, std::uint16_t entry);
    // $90811B: like start_action, but steering rests (+$10 bit 6) until the script releases it.
    void start_held(ActorBlock& b, std::uint16_t entry);
    // Word from character block +$60 (bank $8E: from the image below $2000, otherwise from ROM). For steering.
    std::uint16_t record(std::uint16_t stats, int offset) const;
    // $8FDD5D: the uncontrolled boy ($0B0B level) or dog ($0B0F) charges automatically up to this value.
    std::uint16_t partner_charge_limit(std::uint16_t address) const;
    // Image used by the current tick(), empty outside it. For steering.
    evermore::span<std::uint8_t> wram() const { return wram_; }
    std::uint16_t pad_held() const { return pad_.held(); }  // $0EC8 for this frame; for steering
    // Map and tables for path checks from control blocks; only during tick(). With an external map, also available
    // otherwise (scripts that move characters).
    PathContext path_context() const;
    PathContext path_context(const CollisionGrid& grid) const;

    // One frame on WRAM image wram (throws if it is shorter than 128 KB): held as in $4218 (bits as Pad), grid
    // is the map with its collision words. Afterwards characters and camera are in the image, events in events().
    // This calls figures() and camera(); callers that handle palette requests themselves (ActorEngine) call them
    // separately.
    void tick(evermore::span<std::uint8_t> wram, std::uint16_t held, const CollisionGrid& grid);
    // Buttons, characters $8FAF5F, and step triggers $8FB01E.
    void figures(evermore::span<std::uint8_t> wram, std::uint16_t held, const CollisionGrid& grid);
    // Camera $909E98 ($BF/$C1, $0F3A, $59/$5B, $2401-$2407): script target or player character.
    void camera(evermore::span<std::uint8_t> wram);
    const std::vector<FieldEvent>& events() const { return events_; }
    // Called for every event right after the turn of its figure: the original starts the scripts and takes a beaten
    // monster out of the chain there, so the next figure already walks through its place.
    void on_event(std::function<void(const FieldEvent&)> happened) { happened_ = std::move(happened); }
    int unsupported() const { return unsupported_; }
    const std::string& last_unsupported() const { return last_unsupported_; }
    // Every distinct location since the scene began, in order of first occurrence.
    const std::vector<std::string>& gaps() const { return gaps_; }
    // Test and development switch (-godmode, autopilot): a hit that would kill the boy or dog
    // leaves them at 1 HP. Otherwise it changes nothing. spared() counts these hits.
    bool god_mode = false;
    void set_damage_cheat(DamageCheat cheat) { damage_cheat_ = cheat; }
    DamageCheat damage_cheat() const { return damage_cheat_; }
    int spared() const { return spared_; }
    // Image error (unterminated chain, image too short); tick() and pass() do nothing afterward.
    const std::string& error() const { return error_; }  // location of last unsupported branch
    // Count an unsupported branch (unsupported(), last_unsupported()); also used by steering.
    void note(std::string where) {
        ++unsupported_;
        if (std::find(gaps_.begin(), gaps_.end(), where) == gaps_.end()) gaps_.push_back(where);
        last_unsupported_ = std::move(where);
    }

    // $8FAF5F without buttons, triggers, or camera (title, intro): frame tick $0F38 and each character in the chain's
    // cell word, height, timer, control, and animation tick. tick() is pass() with buttons before, triggers and camera
    // after.
    void pass(evermore::span<std::uint8_t> wram, const CollisionGrid& grid);
    // $9080D2 outside the pass (for example after $9080CE): one animation tick for character address on wram. A tick
    // without an implementation is discarded and counted by unsupported().
    void animate(evermore::span<std::uint8_t> wram, const CollisionGrid& grid, std::uint16_t address);
    // $8FAEF9 outside of the pass: the level the figure would have at the spot, nothing when a wall, the edge of
    // the map or another figure is in the way.
    struct Spot {
        std::uint16_t figure = 0, x = 0, y = 0;
    };
    std::optional<std::uint16_t> free_level(evermore::span<std::uint8_t> wram, const CollisionGrid& grid,
                                            const Spot& spot);
    void set_walk_through_walls(bool on) { walk_through_walls_ = on; }
    void resolve_walls(evermore::span<std::uint8_t> wram, const CollisionGrid& grid);
    bool place_on_open_ground(evermore::span<std::uint8_t> wram, const CollisionGrid& grid, const Spot& spot);
    // Palettes requested by animation ticks during the last pass ($4B for $90CD7F; $49 and $4A with a fixed
    // row, $90CE9B and $90CEB5), in request order.
    struct PaletteRequest {
        std::uint16_t actor = 0, palette = 0;
        int row = -1;  // fixed OBJ row, -1: find a free one
    };
    const std::vector<PaletteRequest>& palette_requests() const { return palette_requests_; }
    // Animation sounds ($2E, $3F, $40) since last retrieval, including those from animate(), in order.
    std::vector<AnimSound> take_sounds() { return std::exchange(sounds_, {}); }

    // $9082D8: attack by character address (ammo, facing, action), on its working block; only during a pass.
    void attack(std::uint16_t address, ActorBlock& b);
    // Idle loop test seam ($8F97C8), empty in the game: whether pathfinding continues after done steps in this pass.
    // How far the original gets depends on available CPU time, as does its random state; the game searches a fixed
    // number of steps per pass (scene/script_map).
    std::function<bool(evermore::span<const std::uint8_t> wram, int done)> idle_search;

    // ROM combat data, nullptr with test data that lacks combat banks.
    const combat::CombatRom* combat_rom() const { return combat_ ? &*combat_ : nullptr; }

    // For rendering from the image: map camera ($59, $5B), subpixels $0F3A (also the base value for parallax,
    // Field), characters in chain order for the display list, layer positions, and HUD character.
    static std::uint16_t camera_x(Bytes wram);
    static std::uint16_t camera_y(Bytes wram);
    static std::vector<Actor> actors(Bytes wram);
    static ActorView view(Bytes wram);
    // Boy, then dog.
    static std::array<HudFigure, 2> hud_figures(Bytes wram);
    // The coin beside the purse, while a script shows it.
    static HudFigure purse_coin(Bytes wram);
    // Both together, in the order they are drawn.
    static std::array<HudFigure, 3> hud_draws(Bytes wram);
    static std::uint32_t coin_sprite(Bytes wram);  // coin of the area's currency ($2348), 0 without one

private:
    std::uint16_t r16(std::size_t at) const;
    void w16(std::size_t at, std::uint16_t v);
    ActorBlock load(std::uint16_t address) const;
    void store(std::uint16_t address, const ActorBlock& before, const ActorBlock& after);
    bool attach(evermore::span<std::uint8_t> wram, const CollisionGrid& grid);
    void run_chain();
    void finish_animation(std::uint16_t address, ActorBlock& b, const AnimTick& tick);

    void step(ActorBlock& block, std::int8_t operand) override;
    void stop(ActorBlock& block) override;
    std::uint16_t random(bool carry) override {
        bool out = false;
        return rng(carry, out);
    }
    // Attack and hit handling during and before the animation tick (player_combat.cpp).
    bool strike(ActorBlock& attacker, const AnimStrike& box) override;
    bool launch(ActorBlock& owner, const AnimLaunch& shot) override;
    bool sound(std::uint16_t command) override;
    bool idle_timer() override;
    evermore::span<std::uint8_t> segment_slot(std::uint16_t address) override {
        return segments::slot_at(wram_, address);
    }
    std::optional<std::uint16_t> flight_height() override { return r16(0x0E98); }
    bool sound_params(std::uint16_t value) override;
    std::optional<bool> end_on_ground(ActorBlock& block) override;
    bool die(ActorBlock& block) override;
    bool gone(ActorBlock& block, bool script, bool monster) override;
    void defer(const FieldEvent& event);
    void report_events();
    std::optional<std::uint16_t> partner_word(std::uint16_t partner, ActorWord field) override;
    Fight fight() { return {wram_, rom_, combat_rom(), damage_cheat_}; }
    DamageCheat damage_cheat_ = DamageCheat::Off;
    void hit_reactions(std::uint16_t address, ActorBlock& b);
    // Apply effects recorded during the tick; a discarded tick (complete false) discards them.
    void finish_effects(bool complete, ActorBlock& b);

    void request_palettes(std::uint16_t address, const AnimTick& t);
    void wake(const AnimTick& t);
    void prelude(ActorBlock& b);
    void control(std::uint16_t address, ActorBlock& b);
    void charge_up(std::uint16_t address, ActorBlock& b);
    void steer_by_block(std::uint16_t address, ActorBlock& b, std::uint16_t control);
    void control_by_type(std::uint16_t address, ActorBlock& b, std::uint16_t controlled);
    void charge_partner(std::uint16_t address, ActorBlock& b);
    void player_input(ActorBlock& b);
    void keep_charging(ActorBlock& b);
    void release_charge(ActorBlock& b);
    enum class BPress : std::uint8_t { Idle, Continue, Direction, Done };
    BPress press_b(ActorBlock& b);
    void charge_attack(ActorBlock& b);
    void directions(ActorBlock& b);
    void idle(ActorBlock& b);
    bool talk_search(const ActorBlock& b);
    void note_trigger(std::uint16_t x, std::uint16_t y, std::uint16_t level);
    bool button_trigger(const ActorBlock& b);  // true: a trigger was there
    void step_trigger(const ActorBlock& b);
    bool find_trigger(std::uint32_t list, int bytes, int x, int y, std::uint16_t& script) const;
    void run(ActorBlock& b);
    void do_move(ActorBlock& b, int distance, int facing);
    static void apply_position(ActorBlock& b, const Mover& m);
    enum class LandingSearch : std::uint8_t { Cells, Pixels };
    bool place_on_open_ground(const Spot& spot, LandingSearch search = LandingSearch::Pixels);
    void catch_up_dog();
    bool walk_through_walls_ = false;
    bool player_movement_ = false;
    Mover mover(const ActorBlock& b) const;
    enum class PositionCheck : std::uint8_t { Movement, Landing };
    MoveContext move_context(const ActorBlock& self, PositionCheck check = PositionCheck::Movement);
    struct Target {
        int x, y;
        std::uint16_t level;
        bool landing = false;
    };
    bool actor_free(const ActorBlock& self, Target to);
    bool runs_into(const ActorBlock& self, const ActorBlock& o, Target to) const;
    std::uint16_t rng(bool carry_in, bool& carry_out);
    void follow_camera();

    SpriteRom rom_;
    MovementTables tables_;
    PathTables paths_;
    // Only during tick(): image, map, buttons ($0104/$0EC8, written back to image at the end), current character ($4C),
    // and DP $10 ($1466 before reroll).
    evermore::span<std::uint8_t> wram_;
    const CollisionGrid* grid_ = nullptr;
    PadLatch pad_;
    std::uint16_t current_ = 0;
    std::uint16_t saved_idle_ = 0;
    bool idle_carry_ = false;  // C flag along the path from $8FCD1D to $8FCE40

    std::optional<combat::CombatRom> combat_;
    std::vector<FieldEvent> events_;
    std::function<void(const FieldEvent&)> happened_;
    std::size_t reported_ = 0;  // number already sent to happened_
    std::vector<PaletteRequest> palette_requests_;
    std::vector<AnimSound> sounds_;
    int unsupported_ = 0;
    std::string last_unsupported_;
    std::vector<std::string> gaps_;
    int spared_ = 0;
    std::string error_;
    ActorSteering* steering_ = nullptr;
    std::vector<std::uint16_t> pending_moved_;  // control blocks from the current tick for ActorSteering::moved
    std::vector<std::function<void(ActorBlock&)>> pending_effects_;  // $47, $4C, $2E des laufenden Takts
};

}  // namespace evermore
