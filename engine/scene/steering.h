#pragma once
// Actor steering blocks ($3BC9 + X, six blocks of $59 bytes, free list $3BC7, owner $3C14 + X) hold scripted
// movement (WALK commands via $8FAA84, target $3C1C/$3C1E, direct with bit 9 in $3C12) and a companion's trail
// (+$98: 3 bytes per point, cell x, cell y and level, from $3BC9 + X to the end at $3BFF + X). An actor holds its
// blocks in +$6A, +$6C and, for the boy and dog, +$98. Based on $8F9866-$8FA8BC, with addresses at each function.
// Unimplemented branches report through unsupported and the scene stops its VM. Source: secret-of-evermore-re
// docs/movement.md, "Control blocks".
//
// State lives in the scene's WRAM image. During its turn in the actor pass, an actor's fields live in a working
// block (scene/player), otherwise in the image. FigureRef handles both.
#include <cstdint>
#include <optional>
#include <string>
#include "core/span.h"

#include "scene/player.h"
#include "sprite/actor_word.h"
#include "sprite/anim.h"
#include "world/path.h"

namespace evermore {

// Map used to check trails ($8F9EB6).
struct PathContext {
    const CollisionGrid& grid;
    const MovementTables& movement;
    const PathTables& path;
};

class FigureRef {
public:
    // block is the working block for actor address during its turn. Writes go there.
    FigureRef(evermore::span<std::uint8_t> wram, std::uint16_t address, ActorBlock* block = nullptr)
        : wram_(wram), address_(address), block_(block) {}
    std::uint16_t address() const { return address_; }
    std::uint16_t get(ActorWord w) const { return word(static_cast<std::size_t>(w)); }
    void set(ActorWord w, std::uint16_t v);
    std::uint16_t word(std::size_t at) const;  // Word at an arbitrary offset (e.g. +$17)

private:
    evermore::span<std::uint8_t> wram_;
    std::uint16_t address_;
    ActorBlock* block_;
};

class ControlBlocks {
public:
    // path is the map used for trail checks. Branches that need it report themselves as unimplemented if it is
    // absent.
    explicit ControlBlocks(evermore::span<std::uint8_t> wram, const PathContext* path = nullptr)
        : m_(wram), path_(path) {}

    // $8F9866: allocate the actor's movement block (+$6C if available, then a free block, then another actor's +$6A
    // block) and reset its trail. Return $FFFF if none is available.
    std::uint16_t take_motion(FigureRef& f);
    // $8F9828: allocate the +$6A block, taking one from the free list if needed, and reset its trail. Return $FFFF
    // if none is free.
    std::uint16_t take_path(FigureRef& f);
    // $8FAA84 (WALK_REL_BYTE $6E, WALK_REL_SUB $6F, WALK_ABS $73): go straight to (x, y). With trail (level at the
    // target), $8FAA33 ($6C, $6D, $9D) follows the path found to the target. Script slot can wait with WAIT_DEST.
    void walk_to(FigureRef& f, std::uint16_t slot, std::uint16_t x, std::uint16_t y,
                 std::optional<std::uint8_t> trail = std::nullopt);
    // $8F98AF: release the +$6A block.
    void release(FigureRef& f);
    // $8FA893: end movement (+$6C). If a script is waiting ($3C1A), set the bits in its slot.
    void stop_motion(FigureRef& f);
    // Release the +$6C block without waking a script ($8FB2D5, $8FB3D8).
    void drop_motion(FigureRef& f);
    // $8F98E8: reset trail x to the actor's cell, then $8FA6D4.
    void reset_follow(FigureRef& f, std::uint16_t x);
    // Record x as the last used block in DP $4E (figure_ram::kDpControl) and return it.
    std::uint16_t use(std::uint16_t x);
    // $8FA6D4: if the trail ends on target $3BF9, set bits 4-5 in $3C12. Otherwise clear bit 4.
    void follow_check(std::uint16_t x);
    // $8FA784: run for each of the actor's blocks after it moves (and after $8FC279).
    void moved(FigureRef& f, std::uint16_t x);
    // $8F9BC6 (+$6C >= 0, from $8FCCCA): direction +$22 and stride +$64 toward the target, +$10 bit 11.
    void steer(FigureRef& f, std::uint16_t x);
    // $8F9BD5: same without bit 11. Head straight (bit 9), follow the trail, or head toward the target while the
    // path is incomplete.
    void follow_trail(FigureRef& f, std::uint16_t x);
    // $8F9D6E: face point (tx, ty) in +$22. A remainder under 16 pixels becomes stride +$64 (0 at the target).
    // Return the carry left by the routine, which feeds RNG step $8FDBAB.
    bool face_point(FigureRef& f, std::uint16_t tx, std::uint16_t ty);
    // $8FAB43: while the path is incomplete, the actor randomly turns toward the target between animation steps.
    // Otherwise it stands still.
    void head_open(FigureRef& f, std::uint16_t tx, std::uint16_t ty);
    // $8FA73B: block x targets actor `target` (position, cell, level).
    void aim_at(const FigureRef& target, std::uint16_t x);
    // $8FA75B: block x targets point (tx, ty) on layer `level`.
    void aim_point(std::uint16_t x, std::uint16_t tx, std::uint16_t ty, std::uint8_t level);
    // $8FAABC: measure trail length up to limit cells (vertical steps count twice as much as horizontal ones).
    // within is false if the trail is longer. An incomplete path has length 0.
    struct TrailLength {
        bool within = true;
        std::uint8_t cells = 0;
    };
    TrailLength trail_length(std::uint16_t x, std::uint8_t limit) const;
    // $8F97C8: take the next block in order ($3BC3, phase $3BC5) and extend or smooth its trail. The original does
    // this as often as the time remaining in a frame allows.
    void search_next();
    // WAIT_DEST for an actor ($8CD62D, branch >= $2000) and script slot `slot`: bits to wait for (state 6). 0 means
    // only yield.
    std::uint16_t wait_bits(FigureRef& f, std::uint16_t slot);

    std::string unsupported;  // Location of the first unimplemented branch

private:
    std::uint16_t r16(unsigned a) const;
    void w16(unsigned a, std::uint16_t v);
    std::uint16_t claim(FigureRef& f, ActorWord slot, std::uint16_t x, bool from_free);
    void free_block(std::uint16_t x);
    void arrive(FigureRef& f, std::uint16_t x);
    void trail_step(FigureRef& f, std::uint16_t x);
    void note(const char* where);
    void set_low(FigureRef& f, ActorWord w, std::uint8_t v);
    void halt(FigureRef& f);
    void head_along(FigureRef& f, std::uint16_t x);
    PathCell point(unsigned at) const;  // Point at $3BC9 + at
    PathWalker walker(std::uint16_t holder) const;
    // Pathfinding (trail_search.cpp)
    void extend(FigureRef& f, std::uint16_t x);
    void greedy(FigureRef& f, std::uint16_t x);
    void follow_wall(FigureRef& f, std::uint16_t x, PathCell at);
    void append(std::uint16_t& end, const PathCell& at);
    void commit(std::uint16_t x, std::uint16_t end);
    void drop_point(std::uint16_t x, std::uint16_t at);
    void insert_point(std::uint16_t x, std::uint16_t at);
    std::uint16_t leg(unsigned from, unsigned to) const;
    void smooth_setup(std::uint16_t x);
    bool load_legs(std::uint16_t x, std::uint16_t at);
    void smooth(FigureRef& f, std::uint16_t x);
    bool smooth_middle(FigureRef& f, std::uint16_t x);
    bool smooth_first(std::uint16_t x, std::uint16_t holder);

    evermore::span<std::uint8_t> m_;
    const PathContext* path_ = nullptr;
};

// An actor with a combat target (+$24) at offset (dx, dy) reloads ($8FDB76), attacks when lined up ($8FD97B,
// $8FD9F5), or moves closer ($8FDA17). Enemies (scene/monster.cpp) and the dog ($8FD087) share this logic.
struct Engagement {
    std::uint16_t dx = 0, dy = 0;
    bool charged = false;
};
void engage_target(FieldActors& actors, std::uint16_t actor, ActorBlock& block, ControlBlocks& control,
                   const Engagement& e);

// Steering for the actor pass (FieldActors::set_steering), from the steering blocks, the dog's companion logic
// ($8FD03D, scene/partner.cpp), and enemy logic ($8FD2F5, scene/monster.cpp).
class ScriptSteering final : public ActorSteering {
public:
    void steer(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) override;
    void moved(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) override;
    void partner(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) override;
    // Enemy logic (scene/monster.cpp).
    void enemy(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint8_t type,
               std::uint8_t opcode) override;
};

}  // namespace evermore
