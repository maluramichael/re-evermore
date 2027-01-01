#pragma once
// Character Engine for all scenes with map (Title, Intro, Player Scene): Character blocks in the WRAM image of the
// scene (memory of its script VM, $7E0000 at offset 0), side characters of $8E bytes from $7E3DE5 with free list $3DE3,
// waiting list $3DE1 and active chain $3DDF, Boy $4E89 and Dog $4F37 of $AE bytes; palette rows $127A, palette buffer
// $7E6187. Rebuilt from game code (addresses at functions); unsupported branches call fail and halt the scene VM
// instead of guessing. Derivation: secret-of-evermore-re docs/sprites.md, docs/movement.md.
//
// State with meaning lives in the WRAM image (one source of truth for scripts, figure updates, and display). This
// class contains only SNES output requests (CGRAM uploads) and access to the map (collision words).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "scene/effects.h"
#include "scene/player.h"
#include "scene/steering.h"
#include "script/host.h"
#include "script/memory.h"
#include "script/vm.h"
#include "sprite/actor.h"
#include "sprite/actor_word.h"
#include "sprite/sprite_rom.h"
#include "world/movement.h"

namespace evermore {

// Colors for the CGRAM queue ($8085FA): load a palette ($90CF5D) or apply a color blend ($97), in game order.
struct ObjColorUpload {
    int first = 0;
    std::vector<std::uint16_t> colors;
};

namespace actors {
constexpr std::uint16_t kNpcFirst = 0x3DE5, kNpcSize = 0x8E, kNpcCount = 30;
constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;
constexpr std::uint16_t kAnchorActive = 0x3D81;   // +$5E = $3DDF: active chain
constexpr std::uint16_t kAnchorWaiting = 0x3D83;  // +$5E = $3DE1: created, not yet displayed
constexpr std::uint16_t kAnchorFree = 0x3D85;     // +$5E = $3DE3: free list
constexpr std::uint16_t kChain = 0x3DDF, kWaiting = 0x3DE1, kFree = 0x3DE3;
constexpr std::uint16_t kLastNpc = 0x0341;
constexpr std::uint32_t kNpcRecords = 0x8EB55A;  // ROM: pointer for each figure number in bank $8E
constexpr std::uint16_t w(ActorWord f) {
    return static_cast<std::uint16_t>(f);
}

// Game variables
constexpr std::uint16_t kActiveCount = 0x1072, kWaitingCount = 0x1074, kNpcCount2 = 0x1076, kActiveLimit = 0x1078;
constexpr std::uint16_t kNpcLimit = 0x2435;  // spawners make no figure once $1076 reaches it
constexpr std::uint16_t kLagPasses = 0x107C, kSmoothPasses = 0x107E;
constexpr std::uint16_t kPalCache = 0x127A, kPalKeep = 0x1434;
constexpr std::uint16_t kPaletteOverrideBase = 0xA7D0;  // the palettes scripts name in $23CB, $23CD and $23CF
constexpr std::uint16_t kPalBuffer = script::kPaletteBuffer,
                        kFadeBuffer = 0x65F1;  // $7E6187: color 0; $7E65F1: blend target
constexpr std::uint16_t kSpawnLevel = 0x23DB, kSpawnHomeX = 0x23DF, kSpawnHomeY = 0x23E1, kSpawnField40 = 0x23DD;
constexpr std::uint16_t kSpawnField24 = 0x2533, kActionGate = 0x23D9;
constexpr std::uint16_t kPrioFlag = 0x23C1;
constexpr std::uint16_t kSpawnClearA = 0x15D4, kSpawnClearB = 0x08EA;  // $8FB0F4/$8FB0F7: zeroed on creation
constexpr std::uint16_t kNpcScriptA = 0x0EA4, kNpcScriptB = 0x0EAE, kNpcSlots = 5;
constexpr std::uint16_t kSightCursor = 0x0EBE;  // $8FDC4F: Pointer for vision check, initially $3DE5
constexpr std::uint16_t kIdleTimer = 0x1466;    // Timer, randomized by $8FB23E
// Lists that empty $8FB15D: $90D7EE (four words from $0ECC with stride $1B, $0F36), $90DC44 (Effect list,
// scene/effects), $8FDEBE (the spawners below).
constexpr std::uint16_t kFxStop = 0x0F36, kFxClear = 0x0ECC;
constexpr int kFxClearLast = 0x51, kFxClearStep = 0x1B;
// Spawners (actors_spawner.cpp, docs/slice/treibsand.md): 60 entries of $10 bytes, the one looked at last and the next
// free one; passes of the last and of the running lap through the list; what a new entry gets: how many figures it
// makes and the base of its waiting time.
constexpr std::uint16_t kSpawnCount = 0x2433, kSpawnWait = 0x2431, kSpawnerLap = 0x6183, kSpawnerLapNow = 0x6185;
constexpr std::uint16_t kSpawnerCursor = 0x0EC0, kSpawnerNext = 0x0EC2, kSpawnerFirst = 0x5DC3, kSpawnerSize = 0x10;
constexpr int kSpawnerTotal = 60;
constexpr std::uint16_t kLastBlockNext = kNpcFirst + (kNpcCount - 1) * kNpcSize + w(ActorWord::Next);    // $4E59
constexpr std::uint16_t kLastBlockState = kNpcFirst + (kNpcCount - 1) * kNpcSize + w(ActorWord::State);  // $4E0B

// Control blocks ($3BC9 + X) and the path of the dog
constexpr std::uint16_t kControlFree = 0x3BC7, kControlLink = 0x3BC9, kControlUsed = 0x3C14, kControlStep = 0x59;
constexpr std::uint16_t kMotionWaitSlot = 0x3C18, kMotionWaitBits = 0x3C1A;
constexpr std::uint16_t kFollowRead = 0x3BFF, kFollowWrite = 0x3C01, kFollowLast = 0x3BFC, kFollowCount = 0x3C10;
constexpr std::uint16_t kFollowFlags = 0x3C12, kFollowAt = 0x3BF9, kTrailPrev = 0x3BC6, kTrailLevel = 0x3BCA;
constexpr std::uint16_t kTargetX = 0x3C1C, kTargetY = 0x3C1E, kMotionStep = 0x3C16;  // Goal of script management
constexpr std::uint16_t kControlBlocksEnd = 6 * kControlStep;                        // $8F989E: six blocks
}  // namespace actors

// What the script commands name for a figure or its spawner: type record in bank $8E, place in pixels, bits for +$10.
struct NewFigure {
    std::uint16_t record = 0, x = 0, y = 0, flags = 0;
};

class ActorEngine {
public:
    explicit ActorEngine(Bytes rom);
    // The figure pass points to its own controller (steering_): it cannot be copied.
    ActorEngine(const ActorEngine&) = delete;
    ActorEngine& operator=(const ActorEngine&) = delete;

    // Scene map for collision words ($90981A); the scene sets this once its map is ready.
    std::function<CollisionGrid()> grid;

    // $8FB15D (new game, title): effect lists empty, all blocks in order on the free list, active chain $3DDF empty
    // (the waiting list $3DE1 remains), counters 0, control blocks free; one random draw for timer $1466.
    void reset_new(script::Vm& vm);
    // $8FB33F (CHANGE_MAP before the loader): Boy and Dog remain, side characters are freed, effect lists are empty.
    void reset_figures(script::Vm& vm);
    // $8FB1DA (map loader $908E95): active chain Dog, Boy; used list empty; blocks free; control blocks free.
    void reset_map(script::Vm& vm);
    // $90CBF4 (map loader via $90CBCD): clear the markers for the eight OBJ palette rows ($127A) and the CGRAM queue,
    // $13D4-$13F3 = 0 (Bedeutung offen).
    void reset_palettes(script::Vm& vm);

    // $8FB045: take a block from the free list ($8FB26F), initialize fields from its type ($8FB055), set its position
    // ($8FC279), show it ($8FC3A4), and assign palettes ($90CD19). flags: DP $08 ($3C: operand, $BA: 0).
    std::uint16_t make_figure(script::Vm& vm, const NewFigure& figure);
    // LOAD_NPC_B ($8CE0DA): make_figure, dann $0341 = Block.
    std::uint16_t create(script::Vm& vm, std::uint16_t record, std::uint16_t x, std::uint16_t y,
                         std::uint16_t flags = 0);
    // $8FDE42: the next free entry of the spawner list. No figure yet, spawner_ring makes it (actors_spawner.cpp).
    void add_spawner(script::Vm& vm, const NewFigure& figure);
    // $8FB055 for a block already on the waiting list: level from the collision word at the target, then init_fields,
    // position, show, and npc_palette.
    void spawn(script::Vm& vm, std::uint16_t e, std::uint16_t record, std::uint16_t x, std::uint16_t y,
               std::uint16_t flags);
    // $8FB055: initialize block fields from its type (record in bank $8E), home from $23DF/$23E1 or (x, y).
    void init_fields(script::Vm& vm, std::uint16_t e, std::uint16_t record, std::uint16_t x, std::uint16_t y,
                     std::uint16_t flags);
    // $8FB3E5 (TELEPORT_BOTH, map change): move Boy and Dog to (x, y), use the target level, restart their type
    // animation with one tick ($9080CE).
    void teleport_party(script::Vm& vm, std::uint16_t x, std::uint16_t y);
    // $8FC266: use the old level and the collision word at the target ($8FA8C5), then call set_position.
    void place(script::Vm& vm, std::uint16_t e, std::uint16_t x, std::uint16_t y);
    // $8FC279: set level, position, and cell fields (+$62, +$3A, +$3C), then the figure's control blocks ($8FA784).
    void set_position(script::Vm& vm, std::uint16_t e, std::uint16_t level, std::uint16_t x, std::uint16_t y);
    // $8FC3A4 for a new figure: add it to the active chain and use the animation at type + $32.
    void show(script::Vm& vm, std::uint16_t e);
    // SET_SPRITE ($8CE4B1): Aktion action mit Art kind.
    void set_sprite(script::Vm& vm, std::uint16_t e, std::uint16_t action, std::uint16_t kind);
    // $908124: entry in the action table $C4:0000 with direction variant; leave it if the script is already running.
    void set_animation(script::Vm& vm, std::uint16_t e, std::uint16_t entry);
    // $90817B: start the entry's animation script.
    void start_animation(script::Vm& vm, std::uint16_t e, std::uint16_t entry);
    // Game Over ($8EE2B9-$8EE2EA): input is disabled (+$10 bit 6), the animation loops (+$12 bit 8), use entry
    // as in set_animation and run one tick ($9080D2).
    void pose(script::Vm& vm, std::uint16_t e, std::uint16_t entry);
    // $90CD19: palettes from the type; $90CD7F assigns an effect row to the figure.
    void npc_palette(script::Vm& vm, std::uint16_t e);
    void entity_palette(script::Vm& vm, std::uint16_t e, std::uint16_t ptr);
    // $90CDA3: palette row for ptr: already present, loaded into a free row, or into the shared row 2 if none is free.
    int fx_palette(script::Vm& vm, std::uint16_t ptr);
    // $90CF5D: colors 1-15 of palette ptr in row row (palette buffer and CGRAM upload); the caller sets marker
    // $127A + 2 * row.
    void load_palette(script::Vm& vm, int row, std::uint16_t ptr);
    // $90CEB5: palette ptr into the shared row (2 or 3) unless it is there already. Figures that use row 2 go back to
    // their own row, except keeper.
    void share_palette_row(script::Vm& vm, int row, std::uint16_t ptr, std::uint16_t keeper = 0);
    // Upload one color through the CGRAM queue ($8085FA), index 0-255.
    void queue_color(int index, std::uint16_t color) { uploads_.push_back({index, {color}}); }
    void queue_colors(ObjColorUpload upload) { uploads_.push_back(std::move(upload)); }
    // $8F9828: figure's control block (+$6A, otherwise one from free list $3BC7 with holder e), reset path
    // ($8F98E8); $FFFF if none is free.
    std::uint16_t take_control(script::Vm& vm, std::uint16_t e);
    // $8FB28F: remove a figure. With holders (+$3E), it only leaves the active chain. Called after ?DEALLOC $9B
    // ($8CE134, decrement holder count) and when a defeated monster finishes its death animation.
    void release(script::Vm& vm, std::uint16_t e);
    // The script commands $92, $93 and $B9 with their operands (actors_fight.cpp).
    void damage_figure(script::Vm& vm);
    void kill_figure(script::Vm& vm);
    void push_figure(script::Vm& vm);
    // Color blend $97 for OBJ colors: write the result to $7E65F1 and enqueue CGRAM uploads.
    void color_fade(script::Vm& vm, const script::ScriptHost::ColorFade& f);

    // Control blocks ($3BC9 + X, scene/steering): $8F98AF, $8FA893, $8F98E8/$8FA6D4 for a figure in the VM image.
    void release_control(script::Vm& vm, std::uint16_t e);
    void stop_motion(script::Vm& vm, std::uint16_t e);
    void reset_follow(script::Vm& vm, std::uint16_t e, std::uint16_t x);
    // Move e to (x, y), directly ($8FAA84) or along a found path ($8FAA33); the running script may wait for it.
    void walk_to(script::Vm& vm, std::uint16_t e, std::uint16_t x, std::uint16_t y, bool direct);
    // WAIT_DEST for figure e ($8CD636): bits the running slot waits for, 0 = none.
    std::uint16_t wait_bits(script::Vm& vm, std::uint16_t e);

    // Figure pass without a player character (title, intro): delay counter and random draw ($8FDBFD, $8FDC7A), then
    // $8FAF5F from FieldActors (same loop as in the player scene) over VM memory, followed by lightning
    // ($90DE81, bolt_draws). frames: frames since the previous pass (counter $0100).
    void tick_standing(script::Vm& vm, int frames = 1);
    // Same pass with a player character (map): also provide held buttons and footstep triggers; events are available in
    // figure_pass().events(). Unsupported branches only increment FieldActors::unsupported; the figure stays in place.
    void tick_player(script::Vm& vm, std::uint16_t held, int frames = 1);
    // Camera $909E98 with the player character.
    void follow_camera(script::Vm& vm) { pass_.camera(vm.mem); }
    FieldActors& figure_pass() { return pass_; }
    const FieldActors& figure_pass() const { return pass_; }

    // Test seam: called immediately before the effect list tick $90DE81 (IntroScene::set_bolt_rng).
    std::function<void(script::Vm&)> before_bolts;

    // Lightning $B5 ($8CEC1C): eight expressions (type, figure, start x/y/height, target x/y, lifetime); type $1A only.
    void spawn_bolt(script::Vm& vm);
    // Lightning draw commands from the end of the last figure pass ($90DE81), to draw before the display list.
    const std::vector<SpriteDraw>& bolt_draws() const { return bolt_draws_; }

    // Figures in active-chain order, for the display list.
    std::vector<Actor> actors(const script::Vm& vm) const;
    std::vector<ObjColorUpload> take_uploads();
    const std::vector<ObjColorUpload>& pending_uploads() const { return uploads_; }

    const SpriteRom& rom() const { return rom_; }
    // State from another engine using the same ROM (figure pass, lightning, color uploads): for scene copies.
    // The effect list lives in VM memory.
    void copy_state(const ActorEngine& from) {
        pass_ = from.pass_;
        pass_.set_steering(&steering_);
        bolt_draws_ = from.bolt_draws_;
        uploads_ = from.uploads_;
    }

private:
    bool lag_carry(script::Vm& vm, int frames);
    // $8FDD65: ten spawners per pass; returns the carry it ends with (actors_spawner.cpp).
    bool spawner_ring(script::Vm& vm);
    void back_to_spawner(script::Vm& vm, std::uint16_t e);
    void spawner_make(script::Vm& vm, std::uint16_t at, bool carry);
    void timer_random(script::Vm& vm);
    void sniff_random(script::Vm& vm, int frames);
    void pass_random(script::Vm& vm, int frames);
    // Visibility checks after the random draws ($8FDC4F, $8FC3A4).
    void sight_ring(script::Vm& vm);
    void check_sight(script::Vm& vm, std::uint16_t e);
    void apply_palette_requests(script::Vm& vm);
    void leave_row(script::Vm& vm, int row, std::uint16_t keeper);
    void after_figures(script::Vm& vm);
    void move_between(script::Vm& vm, std::uint16_t e, std::uint16_t from, std::uint16_t to);
    void free_npc(script::Vm& vm, std::uint16_t e);
    void reclaim_palettes(script::Vm& vm);
    std::uint16_t attribute_at(std::uint16_t x, std::uint16_t y) const;
    std::uint16_t level_at(std::uint16_t x, std::uint16_t y) const;
    // Word of a type record in bank $8E (rec + offset): from WRAM below $2000, otherwise from ROM.
    std::uint16_t record_word(const script::Vm& vm, std::uint16_t rec, unsigned offset) const;
    // Control blocks for figure e in the VM image; unsupported branches halt the VM.
    template <class F>
    void with_controls(script::Vm& vm, std::uint16_t e, F&& f);
    static bool visible_now(const script::Vm& vm, std::uint16_t e);
    // $8F98C7 auf +$6C ohne Wecken ($8FB2D5, $8FB3D8).
    void drop_motion(script::Vm& vm, std::uint16_t e);
    // $8FC4A9: move from the active chain to the waiting list.
    void deactivate(script::Vm& vm, std::uint16_t e);
    void clear_effects(script::Vm& vm);
    void reset_party_member(script::Vm& vm, std::uint16_t e, std::uint16_t entry);

    SpriteRom rom_;
    ScriptSteering steering_;
    FieldActors pass_;
    std::vector<SpriteDraw> bolt_draws_;
    std::vector<ObjColorUpload> uploads_;
};

// For display only (widescreen, #3844): visible figures on waiting list $3DE1. The original shows them only at the edge
// of its viewport; one never shown before is at the first pose of its script, but a runner or flyer is omitted (#3979),
// because it has not woken up yet and would otherwise stand still. This does not change game state.
std::vector<Actor> parked_actors(evermore::span<const std::uint8_t> wram, const SpriteRom& rom);

// Figure script commands installed on the engine: $20, $2A, $2B, $3F, $42, $43, $6C-$6F, $73-$77, $78, $92, $9B,
// $9C, $9D, $A9, $B9, $BA, $C0, and WAIT_DEST for a figure. The engine must outlive the handlers.
void install_actor_ops(script::Vm& vm, ActorEngine& engine);
// Movement commands $6C-$6F, $73, $9D ($8CDE11-$8CDEAD), and WAIT_DEST for a figure (actors_walk.cpp).
void install_walk_ops(script::Vm& vm, ActorEngine& engine);
// Hold, release, and turn figures (scene/actors_hold.cpp).
void install_hold_ops(script::Vm& vm, ActorEngine& engine);
// Damage and push (scene/actors_fight.cpp).
void install_fight_ops(script::Vm& vm, ActorEngine& engine);
// Release from $2B ($8FCCE2) outside a script.
void release_figure(script::Vm& vm, ActorEngine& engine, std::uint16_t entity);

}  // namespace evermore
