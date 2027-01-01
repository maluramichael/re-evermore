#pragma once
// Chooses the controller buttons of the next frame for a goal of the route, like a player: it reads the state of
// the running scene (position, figures, ring, scripts) and never writes anything into it. The caller puts the
// buttons into the game (autopilot.h).
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "autopilot/map_picture.h"
#include "autopilot/pathfind.h"
#include "autopilot/route.h"
#include "game/flow.h"
#include "game/game_data.h"
#include "gfx/image.h"
#include "scene/script_map.h"
#include "world/movement.h"

namespace evermore::autopilot {

class Pilot {
public:
    // data must live longer (character grid, tables of the ring, value blocks of the figures).
    explicit Pilot(const game::GameData& data) : data_(data) {}
    Pilot(game::GameData&&) = delete;

    // New goal: everything remembered is dropped.
    void begin(const Goal& goal);
    // goto and fight go around the step triggers of the map (exits, scenes, quicksand) while there is another way.
    void avoid_triggers(bool on) { avoid_triggers_ = on; }
    // Buttons for the next frame; empty: the goal is reached.
    std::optional<std::uint16_t> drive(const game::Flow& flow);
    // The goal cannot be reached like this (e.g. a wrong name is already there), empty: nothing.
    const std::string& failure() const { return failure_; }
    // Waypoint in the middle of a goal (a page of the ring is up), to be fetched once; empty: none.
    std::string take_picture() { return std::exchange(picture_, {}); }
    // Picture of the walkable area of the map (mapshot); empty without a map with a player figure.
    std::optional<Image> map_image(const game::Flow& flow);
    // The triggers of the map with their numbers for goto exit|object, one line each.
    std::string triggers(const game::Flow& flow) const;
    // Someone in the party has fewer hit points than the heal goal allows, and there is an item left for them.
    // in_fight: also while a script runs beside the figure, a boss fight is one.
    bool needs(const Goal& heal, const game::Flow& flow, bool in_fight) const;
    // Does the condition hold now? (control and frames count over several frames, see drive.)
    bool holds(const Condition& c, const game::Flow& flow) const;

private:
    // Tap a button: hold briefly, then release, before deciding anew.
    void tap(std::uint16_t buttons, int rest);
    std::optional<std::uint16_t> tapping();
    bool reached(const Condition& c, const game::Flow& flow);

    std::optional<std::uint16_t> press(const game::Flow& flow);
    std::optional<std::uint16_t> name_entry(const game::Flow& flow);
    std::optional<std::uint16_t> walk(const game::Flow& flow);
    std::optional<std::uint16_t> go(const game::Flow& flow);
    // goto a figure: turn towards it once it is in reach (d from the player to the figure).
    std::optional<std::uint16_t> face_figure(Point d);
    // goto a figure: the goal is the free side of it nearest to the player.
    void aim_beside_figure(const ScriptMap& map, std::uint16_t player, Point me, Point d);
    std::optional<std::uint16_t> cross(const game::Flow& flow);
    // cross, phase 1: strike whoever comes until the sand has settled and the way is clear
    // (d from the player to the edge).
    std::optional<std::uint16_t> wait_at_edge(const ScriptMap& map, std::uint16_t player, Point d);
    bool off_line(Point me) const;
    bool way_blocked(const ScriptMap& map) const;
    // A strike at an enemy beside the boy, without a step.
    std::uint16_t hit_in_reach(const ScriptMap& map, std::uint16_t player);
    bool faces_object(const ScriptMap& map) const;
    // B in this direction reaches a button trigger.
    bool object_ahead(const ScriptMap& map, std::uint16_t player, Pad direction) const;
    std::optional<std::uint16_t> talk(const game::Flow& flow);
    // goto exit|object: the goal from the trigger of the map, the first cell with a way; false without one.
    bool aim_at_trigger(const ScriptMap& map, std::uint16_t player);
    // The step triggers with avoid triggers, none without.
    std::vector<TriggerArea> triggers_to_avoid(const ScriptMap& map) const;
    // The figures besides boy and dog with the distance to keep from each, but none that stands at from or to.
    std::vector<std::pair<Point, int>> berths(const ScriptMap& map, Point from, Point to) const;
    // triggers_to_avoid without those at from, and at to unless the goal is a fight.
    std::vector<TriggerArea> triggers_in_way(const ScriptMap& map, Point from, Point to) const;
    bool plan(const ScriptMap& map, std::uint16_t player, Point to);
    // Can the figure stand at this spot on this level?
    bool free_at(const ScriptMap& map, std::uint16_t player, Point at);
    std::optional<std::uint16_t> ring(const game::Flow& flow);
    // The page or the target choice of the entry is in the picture: look at it, then phase 2.
    std::optional<std::uint16_t> ring_page(bool active, bool opened, bool targeting);
    std::optional<std::uint16_t> weapon(const game::Flow& flow);
    std::optional<std::uint16_t> trade(const game::Flow& flow);
    std::optional<std::uint16_t> use(const game::Flow& flow);
    std::optional<std::uint16_t> heal(const game::Flow& flow);
    // Who has to be healed first, 0 for nobody.
    std::uint16_t patient(const Goal& heal, const game::Flow& flow) const;
    // One of the item of the goal for this figure of the party; empty when it is used and the ring is shut.
    std::optional<std::uint16_t> use_on(const ScriptMap& map, std::uint16_t figure);
    std::optional<std::uint16_t> fight(const game::Flow& flow);
    // fight from: strike in one direction from the open spot (pilot_stand.cpp).
    std::uint16_t fight_from(const ScriptMap& map, std::uint16_t player);
    // The place of the goal while the way into it is open, else in front of what bars it.
    Point open_spot(const ScriptMap& map, std::uint16_t player);
    // Gun: into a line with the enemy; melee: close in with a full gauge, otherwise keep distance.
    std::uint16_t shoot(const ScriptMap& map, std::uint16_t player, Point enemy);
    std::uint16_t strike(const ScriptMap& map, std::uint16_t player, std::uint16_t target, Point enemy);
    std::uint16_t dodge(const ScriptMap& map, std::uint16_t player, Point enemy, Point step);
    // Next buttons on the way to to, searched anew if the goal moves or the figure stands; empty: no way.
    std::optional<std::uint16_t> follow(const ScriptMap& map, std::uint16_t player, Point to);
    // In the open ring turn to the entry with this parameter in ring type kind; true once it is chosen.
    bool turn_to(const ScriptMap& map, menu::RingKind kind, std::uint16_t parameter);
    // If the figure does not move from the spot, dodge sideways briefly.
    std::uint16_t move(const ScriptMap& map, Pad direction);

    const game::GameData& data_;
    Goal goal_;
    std::string failure_, picture_;
    int frames_ = 0;  // frames since begin
    int steady_ = 0;  // frames in a row in which the wanted thing holds
    std::uint16_t tap_buttons_ = 0;
    int tap_hold_ = 0, tap_rest_ = 0;
    // walk, fight
    std::uint16_t last_x_ = 0, last_y_ = 0;
    int still_ = 0, side_left_ = 0;
    Pad side_ = Pad::Up;
    bool flip_ = false;
    // goto, fight: corners of the way to path_to_, the next is path_[path_at_]
    Point path_to_, home_, last_;
    std::uint16_t target_ = 0;
    std::vector<Point> path_;
    std::size_t path_at_ = 0;
    bool avoid_triggers_ = false;
    int go_still_ = 0, path_age_ = 0, turn_ = 0;
    std::optional<MovementTables> tables_;
    // ring, weapon, trade, use
    int phase_ = 0, inside_ = 0, pages_ = 0, lost_ = 0;
    int owned_ = 0;              // trade, use, heal: pieces of the item before
    int purse_ = 0;              // trade: talons before
    std::uint16_t patient_ = 0;  // heal: who gets the item now, 0 for nobody
    // heal: when the boy and the dog got the last item, in ticks of the flow. Kept over goals.
    std::array<std::optional<std::uint64_t>, 2> dosed_;
    int since_shot_ = 0;            // fight
    int waited_ = 0;                // fight: frames with a loaded weapon and no enemy in reach
    int health_ = 0, stalled_ = 0;  // fight: hit points of all enemies and since when they stand
};

}  // namespace evermore::autopilot
