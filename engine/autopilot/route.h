#pragma once
// Route description of the autopilot: sections from text files (tests/playthrough/NN_name.route, read at run time,
// changes without a rebuild), one goal per line. '#' starts a comment. At the end of every line limit=<frames> may
// stand, the time limit of the goal in game frames (default kDefaultLimit).
//
//   wait <condition>                  press nothing until the condition holds
//   press <button> until <condition>  tap the button until the condition holds
//   name <text>                       enter a name in the character grid and confirm with START
//   walk <x> <y> [x|y] [until <condition>]
//                                     walk the boy to the map pixels, first along this axis; with until the goal
//                                     is reached as soon as the condition holds (an exit of the map)
//   goto <x> <y> | <waypoint> [until <condition>]
//                                     walk the boy with pathfinding to the map pixels or to the waypoint: the
//                                     pilot finds the way around obstacles and doors (autopilot/pathfind.h)
//   goto exit <n> | object <n> | figure <n> [until <condition>]
//                                     likewise to the n-th step trigger (exit) or button trigger (chest, hut)
//                                     of the map data; mapshot lists them with numbers. figure: walk beside the
//                                     n-th figure block (figures wander) and turn to it
//   cross <x0> <y0> <x1> <y1>         over quicksand: to its edge (the first two), wait there until the hole it opens
//   is
//                                     shut again, then straight to the other side
//   talk <n>                          go to the n-th figure and press B until its talk begins
//   point <name> <x> <y>              waypoint for goto (valid from this line on in all sections)
//   ring <entry>                      ring menu: open an entry of the status ring and leave again
//                                     (player-status, weapon-skill, targeting, window-prefs, control-prefs)
//   weapon bazooka                    ring menu: choose the bazooka and load ammo
//   trade <item> [count]              in the open ring of a shop: buy or sell one of the item (petals, nectar), or up
//                                     to count of it while the talons last, and shut the ring
//   use <item>                        ring menu: the boy uses one of the item on himself
//   heal <item> <hp>                  from here to the end of the section: whenever the boy or the dog has fewer hit
//                                     points than hp on the way or in a fight, the item is used on them (ring menu)
//   avoid triggers                    from here to the end of the section goto goes around exits, scenes and quicksand
//                                     (step triggers) as long as there is another way
//   fight until <condition>           fight the standing enemies of the map until the condition holds
//   fight from <x> <y> <direction> until <condition>
//                                     a boss that stands: go to this place, or as near as the way into it is open, and
//                                     strike in the direction again and again, also while a script runs
//   expect <condition>                must hold now
//   only <condition>                  if it does not hold now, the rest of the section is dropped (a branch of
//   the story) shot <name>                       picture at this waypoint mapshot <name>                    picture
//   of the walkable area of the map with grid, player (green) and figures (red) step <n>                       from
//   here slice step S<n> (docs/plan.md), only for the overlay gap <message>                     known gap of this
//   section, worded exactly as the engine reports it:
//                                     it is in the report but does not turn the run red. If it no longer comes,
//                                     the run turns red so that the line disappears. With the reason as a comment.
//
// Conditions: press-start (title waits for START), name-entry, control (the player controls, no script runs),
// no-enemies (no enemy has stood or waited for 15 s), map <nr>, song <nr>, word <address hex> <value> (word in
// the game state), choice (a text waits for an answer), frames <n> (that many frames gone by).
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "autopilot/pathfind.h"
#include "menu/ring.h"
#include "scene/pad.h"

namespace evermore::autopilot {

constexpr int kDefaultLimit = 3000;

enum class Verb : std::uint8_t {
    Wait,
    Press,
    Name,
    Walk,
    Goto,
    Cross,
    Talk,
    Ring,
    Weapon,
    Trade,
    Use,
    Heal,
    Fight,
    Expect,
    Only,
    Shot,
    MapShot,
    Step,
    Avoid
};

struct Condition {
    enum class Kind : std::uint8_t { PressStart, NameEntry, Control, Choice, NoEnemies, Map, Song, Word, Frames };
    Kind kind = Kind::Control;
    std::uint16_t address = 0;  // Word
    int value = 0;              // Map, Song, Word, Frames
};

struct Goal {
    Verb verb = Verb::Wait;
    std::string line;     // as in the file, with file and line number before it (for messages)
    std::string name;     // name (name), picture name (shot)
    int x = 0, y = 0;     // walk, goto
    Point edge;           // cross: where to wait
    int value = 0;        // step; trade, use, heal: number of the item
    int trigger = -1;     // goto exit|object: number of the trigger, -1 without
    int count = 1;        // trade: at most this many; heal: below this many hit points
    bool object = false;  // goto object: button instead of step trigger
    int figure = -1;      // goto figure, talk: number of the figure block, -1 without
    bool facing = false;  // goto figure: arrived in front of it and turned to it
    bool x_first = true;
    bool stand = false;                                      // fight from: x, y the place, button the direction
    bool until = false;                                      // walk ... until: the condition ends the walking
    Pad button = Pad::B;                                     // press, fight from
    Condition condition;                                     // wait, press, fight, expect, walk ... until
    menu::RingCommand entry = menu::RingCommand::BoyStatus;  // ring
    int limit = kDefaultLimit;
};

struct Section {
    std::string name;  // file name without extension
    std::vector<Goal> goals;
    std::vector<std::string> known_gaps;
};

// Waypoints (point lines) by name, map pixels x and y.
using Points = std::map<std::string, std::pair<int, int>>;
// A section from its text. Empty with an error text (file, line, what is wrong). points: the known waypoints, new
// ones from this text are added; without it only those of the text count.
std::optional<Section> parse_section(const std::string& name, std::string_view text, std::string& error,
                                     Points* shared = nullptr);
// All *.route of the folder, sorted by name. Empty with an error text, also without a single file.
std::optional<std::vector<Section>> load_route(const std::filesystem::path& folder, std::string& error);

}  // namespace evermore::autopilot
