#include "autopilot/pilot.h"

#include <algorithm>
#include <cstdlib>
#include <vector>
#include "core/format.h"

#include "autopilot/map_picture.h"
#include "autopilot/pilot_shared.h"
#include "core/bytes.h"
#include "game/field_stage.h"
#include "game/menu_stages.h"
#include "menu/ring_lists.h"
#include "scene/actors.h"
#include "scene/field_target.h"
#include "script/memory.h"
#include "sprite/actor_word.h"

namespace evermore::autopilot {
namespace {

constexpr int kTapFrames = 2;
constexpr int kStuck = 6;                           // frames without movement, then sideways
constexpr int kSidestep = 10;                       // sideways this long
constexpr int kLatticeStep = 8;                     // path search lattice in map pixels (the figure's foot is 15 wide)
constexpr int kFineStep = 4;                        // the second try, for ledges narrower than that
constexpr int kReplanAfter = 20;                    // frames without movement, then goto searches the way anew
constexpr int kAimWidth = 4;                        // this close on one axis counts as in line with the enemy
constexpr int kStrikeX = 24;                        // the boy stands this far beside a figure when talking to it
constexpr int kLead = 8;                            // frames of lead: that long the boy winds up
constexpr int kEngage = 120;                        // farther away he walks towards the enemy
constexpr int kPatience = 120;                      // so many frames for its charge, then he goes to it
constexpr int kQuietFrames = 900;                   // no-enemies: the raptors come in waves
constexpr int kParked = 16;                         // hidden figures lie at 8,8
constexpr int kKeepAway = 96;                       // distance while the gauge charges
constexpr int kStepAside = 16;                      // trial step when dodging
constexpr int kTargetDrift = 8;                     // the goal may move this far before searching again
constexpr int kEnemyBerth = 40, kFigureBerth = 14;  // goto keeps this much distance to enemies and other figures
constexpr int kReplanEvery = 45;                    // figures wander: refresh the way
// If no enemy loses hit points for this long, the position is wrong: back to where the fight began.
constexpr int kStalled = 480, kRegroup = 90;
constexpr std::size_t kSeenLimit = 256;  // guard against a list going in a circle
// Value block of a figure (+$60): pointer into bank $8E, below $2000 in work RAM; byte +3 is the control type
// (scene/player.cpp: 0 enemy).
constexpr std::uint32_t kRecordBank = 0x8E0000;
constexpr unsigned kRamRecords = 0x2000, kRecordType = 0x03;
constexpr std::uint8_t kTypeMonster = 0;

// An enemy that still stands and can be attacked (hidden ones do not count).
bool is_enemy(const game::GameData& data, const ScriptMap& map, std::uint16_t figure) {
    if (figure >= actors::kBoy || word_of(map, figure, ActorWord::Hp) == 0) return false;
    if (word_of(map, figure, ActorWord::State) & kNotTargetable) return false;
    const unsigned at = (word_of(map, figure, ActorWord::Stats) + kRecordType) & 0xFFFF;
    const std::size_t file = hirom_to_file(kRecordBank | at);
    if (at >= kRamRecords) return file < data.rom().size() && data.rom()[file] == kTypeMonster;
    return map.script().mem[at] == kTypeMonster;
}

bool inside(const TriggerArea& t, Point at) {
    return at.x >= t.x0 && at.x < t.x1 && at.y >= t.y0 && at.y < t.y1;
}

}  // namespace

std::vector<std::uint16_t> standing_enemies(const game::GameData& data, const ScriptMap& map) {
    std::vector<std::uint16_t> seen = map.figures();
    for (std::uint16_t f = peek_u16(map.script().mem, actors::kWaiting); f != 0 && seen.size() < kSeenLimit;
         f = word_of(map, f, ActorWord::Next))
        seen.push_back(f);
    const auto gone = [&](std::uint16_t f) {
        return !is_enemy(data, map, f) ||
               (word_of(map, f, ActorWord::X) <= kParked && word_of(map, f, ActorWord::Y) <= kParked);
    };
    seen.erase(std::remove_if(seen.begin(), seen.end(), gone), seen.end());
    return seen;
}

void Pilot::begin(const Goal& goal) {
    goal_ = goal;
    failure_.clear();
    picture_.clear();
    frames_ = steady_ = 0;
    tap_hold_ = tap_rest_ = 0;
    still_ = side_left_ = 0;
    flip_ = false;
    phase_ = inside_ = pages_ = lost_ = 0;
    since_shot_ = kShootEvery;
    path_.clear();
    path_at_ = 0;
    go_still_ = 0;
    home_ = {};
    turn_ = 0;
    health_ = stalled_ = waited_ = 0;
    patient_ = 0;
}

void Pilot::tap(std::uint16_t buttons, int rest) {
    tap_buttons_ = buttons;
    tap_hold_ = kTapFrames;
    tap_rest_ = rest;
}

Buttons Pilot::tapping() {
    if (tap_hold_ > 0) return --tap_hold_, tap_buttons_;
    if (tap_rest_ > 0) return --tap_rest_, std::uint16_t{0};
    return std::nullopt;
}

bool Pilot::holds(const Condition& c, const game::Flow& flow) const {
    const game::Scene& scene = flow.scene();
    const ScriptMap* map = map_of(scene);
    switch (c.kind) {
        case Condition::Kind::PressStart:
            return scene.kind() == game::SceneKind::Boot && !flow.film_running();
        case Condition::Kind::NameEntry:
            return scene.kind() == game::SceneKind::NameEntry || (map && map->name_input());
        case Condition::Kind::Control:
            return map && in_control(*map);
        case Condition::Kind::Choice:
            return map && map->choosing();
        case Condition::Kind::NoEnemies:
            return map && standing_enemies(data_, *map).empty();
        case Condition::Kind::Map:
            return scene.info().map == c.value;
        case Condition::Kind::Song:
            return scene.song() == c.value;
        case Condition::Kind::Word:
            return map && peek_u16(map->script().mem, c.address) == c.value;
        case Condition::Kind::Frames:
            return frames_ >= c.value;
    }
    return false;
}

// Control only counts once it lasts a while; everything else at once.
bool Pilot::reached(const Condition& c, const game::Flow& flow) {
    if (c.kind != Condition::Kind::Control && c.kind != Condition::Kind::NoEnemies) return holds(c, flow);
    steady_ = holds(c, flow) ? steady_ + 1 : 0;
    return steady_ >= (c.kind == Condition::Kind::Control ? kSteadyFrames : kQuietFrames);
}

Buttons Pilot::drive(const game::Flow& flow) {
    ++frames_;
    switch (goal_.verb) {
        case Verb::Wait:
            return reached(goal_.condition, flow) ? Buttons{} : Buttons{kIdle};
        case Verb::Press:
            return press(flow);
        case Verb::Name:
            return name_entry(flow);
        case Verb::Walk:
            return walk(flow);
        case Verb::Goto:
            return go(flow);
        case Verb::Cross:
            return cross(flow);
        case Verb::Talk:
            return talk(flow);
        case Verb::Ring:
            return ring(flow);
        case Verb::Weapon:
            return weapon(flow);
        case Verb::Trade:
            return trade(flow);
        case Verb::Use:
            return use(flow);
        case Verb::Heal:
            return heal(flow);
        case Verb::Fight:
            return fight(flow);
        case Verb::Expect:
        case Verb::Shot:
        case Verb::MapShot:
        case Verb::Step:
        case Verb::Only:
        case Verb::Avoid:
            return std::nullopt;  // the caller does these without a frame
    }
    return std::nullopt;
}

Buttons Pilot::press(const game::Flow& flow) {
    if (reached(goal_.condition, flow)) return std::nullopt;
    if (const Buttons held = tapping()) return held;
    // While waiting for control only tap while a script runs: afterwards it would already be an attack.
    if (goal_.condition.kind == Condition::Kind::Control && holds(goal_.condition, flow)) return kIdle;
    tap(bits(goal_.button), kMenuRest);
    return tapping();
}

// Move the cursor in the grid to the character, B sets it, START at the end (scene/name_entry.h).
Buttons Pilot::name_entry(const game::Flow& flow) {
    const game::Scene& scene = flow.scene();
    const ScriptMap* map = map_of(scene);
    const NameEntryState* open = scene.kind() == game::SceneKind::NameEntry
                                     ? &static_cast<const game::NameStage&>(scene).scene().logic()
                                 : map ? map->name_input()
                                       : nullptr;
    if (!open) {
        if (phase_ == 0) failure_ = "die Namenseingabe ist nicht offen";
        return std::nullopt;
    }
    const NameEntryState& state = *open;
    if (const Buttons held = tapping()) return held;
    if (!state.cursors_visible()) return kIdle;
    const std::vector<std::uint8_t>& typed = state.name();
    const std::string& want = goal_.name;
    if (typed.size() > want.size() || !std::equal(typed.begin(), typed.end(), want.begin())) {
        failure_ = "im Namensfeld steht etwas anderes als " + want;
        return std::nullopt;
    }
    if (typed.size() == want.size()) {
        phase_ = 1;
        tap(bits(Pad::Start), kMenuRest);
        return tapping();
    }
    const std::vector<std::uint8_t>& grid = data_.name_entry().chars;
    const auto found = std::find(grid.begin(), grid.end(), static_cast<std::uint8_t>(want[typed.size()]));
    if (found == grid.end()) {
        failure_ = "das Zeichenraster hat nicht jedes Zeichen von " + want;
        return std::nullopt;
    }
    const int index = static_cast<int>(found - grid.begin()), cursor = state.cursor();
    const int row = index / kNameGridCols, at_row = cursor / kNameGridCols;
    const int col = index % kNameGridCols, at_col = cursor % kNameGridCols;
    if (row != at_row)
        tap(bits(row > at_row ? Pad::Down : Pad::Up), 6);
    else if (col != at_col)
        tap(bits(col > at_col ? Pad::Right : Pad::Left), 6);
    else
        tap(bits(Pad::B), 10);
    return tapping();
}

std::uint16_t Pilot::move(const ScriptMap& map, Pad direction) {
    const std::uint16_t player = peek_u16(map.script().mem, script::kPlayer);
    const std::uint16_t x = word_of(map, player, ActorWord::X), y = word_of(map, player, ActorWord::Y);
    still_ = x == last_x_ && y == last_y_ ? still_ + 1 : 0;
    last_x_ = x;
    last_y_ = y;
    if (side_left_ > 0) return --side_left_, bits(side_);
    if (still_ < kStuck) return bits(direction);
    // Corner of an obstacle or the dog in the way: alternately to one side and to the other.
    flip_ = !flip_;
    const bool horizontal = direction == Pad::Left || direction == Pad::Right;
    side_ = horizontal ? (flip_ ? Pad::Up : Pad::Down) : (flip_ ? Pad::Left : Pad::Right);
    side_left_ = kSidestep;
    still_ = 0;
    return bits(side_);
}

Buttons Pilot::walk(const game::Flow& flow) {
    if (goal_.until && reached(goal_.condition, flow)) return std::nullopt;
    const ScriptMap* map = map_of(flow.scene());
    if (!map) {
        failure_ = "laufen ohne Karte mit Spielerfigur";
        return std::nullopt;
    }
    const std::uint16_t player = peek_u16(map->script().mem, script::kPlayer);
    const int dx = goal_.x - word_of(*map, player, ActorWord::X);
    const int dy = goal_.y - word_of(*map, player, ActorWord::Y);
    const bool off_x = std::abs(dx) > kReach, off_y = std::abs(dy) > kReach;
    if (!off_x && !off_y) return goal_.until ? Buttons{kIdle} : Buttons{};
    const bool along_x = goal_.x_first ? off_x : !off_y;
    if (along_x) return move(*map, dx > 0 ? Pad::Right : Pad::Left);
    return move(*map, dy > 0 ? Pad::Down : Pad::Up);
}

std::optional<Image> Pilot::map_image(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map) return std::nullopt;
    if (!tables_) tables_ = read_movement_tables(data_.rom());
    return map_picture(*map, *tables_, data_.rom());
}

std::string Pilot::triggers(const game::Flow& flow) const {
    const ScriptMap* map = map_of(flow.scene());
    if (!map) return {};
    std::string out;
    for (const TriggerKind kind : {TriggerKind::Step, TriggerKind::Button}) {
        out += kind == TriggerKind::Button ? "\nobject:" : "\nexit:";
        const std::vector<TriggerArea> areas = map_triggers(*map, data_.rom(), kind);
        for (std::size_t i = 0; i < areas.size(); ++i)
            out += evermore::format(" {}={},{}..{},{};", i, areas[i].x0, areas[i].y0, areas[i].x1, areas[i].y1);
    }
    return out;
}

bool Pilot::free_at(const ScriptMap& map, std::uint16_t player, Point at) {
    if (!tables_) tables_ = read_movement_tables(data_.rom());
    const evermore::span<const std::uint8_t> mem = map.script().mem;
    const MoveBounds bounds{peek_u16(mem, script::kMoveBounds), peek_u16(mem, script::kMoveBounds + 2),
                            peek_u16(mem, script::kMoveBounds + 4), peek_u16(mem, script::kMoveBounds + 6)};
    const CollisionGrid grid = map.grid();
    const MoveContext ctx{grid, *tables_, bounds, {}};
    const MoverKind kind = player == actors::kBoy ? MoverKind::Boy : MoverKind::Dog;
    return shape_free(at.x, at.y, word_of(map, player, ActorWord::Level), kind, ctx);
}

std::vector<TriggerArea> Pilot::triggers_to_avoid(const ScriptMap& map) const {
    return avoid_triggers_ ? map_triggers(map, data_.rom(), TriggerKind::Step) : std::vector<TriggerArea>{};
}

std::vector<TriggerArea> Pilot::triggers_in_way(const ScriptMap& map, Point from, Point to) const {
    const bool fights = goal_.verb == Verb::Fight;
    std::vector<TriggerArea> triggers = triggers_to_avoid(map);
    triggers.erase(std::remove_if(triggers.begin(), triggers.end(),
                                  [&](const TriggerArea& t) { return inside(t, from) || (!fights && inside(t, to)); }),
                   triggers.end());
    return triggers;
}

std::vector<std::pair<Point, int>> Pilot::berths(const ScriptMap& map, Point from, Point to) const {
    std::vector<std::pair<Point, int>> avoid;
    for (const std::uint16_t figure : map.figures()) {
        if (figure == actors::kBoy || figure == actors::kDog) continue;
        const Point at{word_of(map, figure, ActorWord::X), word_of(map, figure, ActorWord::Y)};
        const int berth = is_enemy(data_, map, figure) ? kEnemyBerth : kFigureBerth;
        const auto near = [&](Point p) { return std::abs(p.x - at.x) < berth && std::abs(p.y - at.y) < berth; };
        if (!near(from) && !near(to)) avoid.emplace_back(at, berth);
    }
    return avoid;
}

bool Pilot::plan(const ScriptMap& map, std::uint16_t player, Point to) {
    const evermore::span<const std::uint8_t> mem = map.script().mem;
    const Area area{peek_u16(mem, script::kMoveBounds), peek_u16(mem, script::kMoveBounds + 2),
                    peek_u16(mem, script::kMoveBounds + 4), peek_u16(mem, script::kMoveBounds + 6)};
    const Point from{word_of(map, player, ActorWord::X), word_of(map, player, ActorWord::Y)};
    const auto free = [&](int x, int y) { return free_at(map, player, {x, y}); };
    // First with distance to enemies and figures in the way, if none is found that way, without.
    const std::vector<std::pair<Point, int>> avoid = berths(map, from, to);
    const auto clear = [&](int x, int y) {
        return free(x, y) && std::none_of(avoid.begin(), avoid.end(), [&](const std::pair<Point, int>& a) {
                   return std::abs(x - a.first.x) < a.second && std::abs(y - a.first.y) < a.second;
               });
    };
    // With avoid triggers around those too, except where the figure stands or goto wants to go.
    const bool fights = goal_.verb == Verb::Fight;
    const std::vector<TriggerArea> triggers = triggers_in_way(map, from, to);
    const auto quiet = [&](int x, int y) {
        return std::none_of(triggers.begin(), triggers.end(), [&](const TriggerArea& t) { return inside(t, {x, y}); });
    };
    std::optional<std::vector<Point>> path;
    if (avoid_triggers_) {  // an enemy in the way is less bad than quicksand
        path = find_path([&](int x, int y) { return clear(x, y) && quiet(x, y); }, from, to, {kLatticeStep, area});
        for (const int step : {kLatticeStep, kFineStep})
            if (!path)
                path = find_path([&](int x, int y) { return free(x, y) && quiet(x, y); }, from, to, {step, area});
        if (!path && fights) return false;  // no fight is worth it
    }
    if (!path) path = find_path(clear, from, to, {kLatticeStep, area});
    if (!path) path = find_path(free, from, to, {kLatticeStep, area});
    if (!path && avoid_triggers_) path = find_path(free, from, to, {kFineStep, area});
    if (!path) return false;
    path_age_ = 0;
    path_ = std::move(*path);
    path_at_ = 0;
    path_to_ = to;
    return true;
}

Buttons Pilot::follow(const ScriptMap& map, std::uint16_t player, Point to) {
    const int x = word_of(map, player, ActorWord::X), y = word_of(map, player, ActorWord::Y);
    go_still_ = x == last_x_ && y == last_y_ ? go_still_ + 1 : 0;
    last_x_ = static_cast<std::uint16_t>(x);
    last_y_ = static_cast<std::uint16_t>(y);
    // If the figure stands despite a way (one sticks to it), step free in one direction after another, search anew.
    if (go_still_ >= kReplanAfter) {
        constexpr Pad kTurns[] = {Pad::Left, Pad::Down, Pad::Right, Pad::Up};
        side_ = kTurns[turn_++ % 4];
        side_left_ = kSidestep;
        go_still_ = 0;
        path_.clear();
    }
    if (side_left_ > 0) return --side_left_, bits(side_);
    const bool drifted = std::abs(to.x - path_to_.x) > kTargetDrift || std::abs(to.y - path_to_.y) > kTargetDrift;
    if (path_.empty() || drifted || ++path_age_ >= kReplanEvery)
        if (!plan(map, player, to)) return std::nullopt;
    if (path_.empty()) return kIdle;
    while (path_at_ + 1 < path_.size() && std::abs(path_[path_at_].x - x) <= kReach &&
           std::abs(path_[path_at_].y - y) <= kReach)
        ++path_at_;
    const Point next = path_[path_at_];
    const int dx = next.x - x, dy = next.y - y;
    if (std::abs(dx) > kReach) return bits(dx > 0 ? Pad::Right : Pad::Left);
    if (std::abs(dy) > kReach) return bits(dy > 0 ? Pad::Down : Pad::Up);
    return kIdle;
}

bool Pilot::aim_at_trigger(const ScriptMap& map, std::uint16_t player) {
    const TriggerKind kind = goal_.object ? TriggerKind::Button : TriggerKind::Step;
    const std::vector<TriggerArea> areas = map_triggers(map, data_.rom(), kind);
    if (goal_.trigger >= static_cast<int>(areas.size())) return false;
    const TriggerArea& area = areas[static_cast<std::size_t>(goal_.trigger)];
    const int mx = (area.x0 + area.x1) / 2, my = (area.y0 + area.y1) / 2;
    // The cell centres, from the middle of the trigger outwards.
    std::vector<Point> cells;
    for (int y = area.y0 + 8; y < area.y1; y += 16)
        for (int x = area.x0 + 8; x < area.x1; x += 16) cells.push_back({x, y});
    std::stable_sort(cells.begin(), cells.end(), [&](Point a, Point b) {
        return std::abs(a.x - mx) + std::abs(a.y - my) < std::abs(b.x - mx) + std::abs(b.y - my);
    });
    for (const Point cell : cells) {
        if (!plan(map, player, cell)) continue;
        goal_.x = cell.x;
        goal_.y = cell.y;
        goal_.trigger = -1;
        return true;
    }
    return false;
}

// goto: follow the found way corner by corner.
Buttons Pilot::go(const game::Flow& flow) {
    if (goal_.until && reached(goal_.condition, flow)) return std::nullopt;
    const ScriptMap* map = map_of(flow.scene());
    if (!map) {
        failure_ = "gehen ohne Karte mit Spielerfigur";
        return std::nullopt;
    }
    const std::uint16_t player = peek_u16(map->script().mem, script::kPlayer);
    const int x = word_of(*map, player, ActorWord::X), y = word_of(*map, player, ActorWord::Y);
    if (goal_.figure >= 0) {  // figures wander: the goal is the spot beside it, turn to it at last
        const auto figure = static_cast<std::uint16_t>(actors::kNpcFirst + goal_.figure * actors::kNpcSize);
        const Point d{word_of(*map, figure, ActorWord::X) - x, word_of(*map, figure, ActorWord::Y) - y};
        if (std::abs(d.x) <= kStrikeX && std::abs(d.y) <= kStrikeX && in_control(*map)) return face_figure(d);
        aim_beside_figure(*map, player, {x, y}, d);
    } else if (goal_.trigger < 0 && std::abs(goal_.x - x) <= kReach && std::abs(goal_.y - y) <= kReach)
        return goal_.until ? Buttons{kIdle} : Buttons{};
    if (!in_control(*map)) return kIdle;  // a scene is running: wait, do not walk against the door
    if (goal_.trigger >= 0 && !aim_at_trigger(*map, player)) {
        failure_ = evermore::format("kein Weg zum Auslöser {} auf Karte {}", goal_.trigger, flow.scene().info().map);
        return std::nullopt;
    }
    const Buttons held = follow(*map, player, {goal_.x, goal_.y});
    if (!held)
        failure_ = evermore::format("kein Weg von {},{} nach {},{} auf Karte {}", x, y, goal_.x, goal_.y,
                                    flow.scene().info().map);
    return held;
}

Buttons Pilot::face_figure(Point d) {
    if (goal_.facing) return goal_.until ? Buttons{kIdle} : Buttons{};
    goal_.facing = true;
    const bool row = std::abs(d.x) >= std::abs(d.y);
    const Pad face = row ? (d.x > 0 ? Pad::Right : Pad::Left) : (d.y > 0 ? Pad::Down : Pad::Up);
    return Buttons{bits(face)};
}

void Pilot::aim_beside_figure(const ScriptMap& map, std::uint16_t player, Point me, Point d) {
    const bool row = std::abs(d.x) >= std::abs(d.y);
    const int step_x = d.x > 0 ? 16 : -16, step_y = d.y > 0 ? 16 : -16;
    const Point nearest{me.x + d.x - (row ? step_x : 0), me.y + d.y - (row ? 0 : step_y)};
    const Point across{me.x + d.x - (row ? 0 : step_x), me.y + d.y - (row ? step_y : 0)};
    // Something may stand on the nearest side (the fire of the inn): then the side across.
    const Point spot = free_at(map, player, nearest) || !free_at(map, player, across) ? nearest : across;
    goal_.x = spot.x;
    goal_.y = spot.y;
}

// B would search a pot or gourd instead when the figure is a step too far away ($8FAC35 looks 16 pixels ahead).
bool Pilot::faces_object(const ScriptMap& map) const {
    constexpr int kUp = 0, kRight = 6, kDown = 8;  // ActorWord::Facing up to kRight looks right
    const std::uint16_t player = peek_u16(map.script().mem, script::kPlayer);
    const int facing = word_of(map, player, ActorWord::Facing);
    if (facing == kUp || facing == kDown) return object_ahead(map, player, facing == kUp ? Pad::Up : Pad::Down);
    return object_ahead(map, player, facing <= kRight ? Pad::Right : Pad::Left);
}

bool Pilot::object_ahead(const ScriptMap& map, std::uint16_t player, Pad direction) const {
    constexpr int kAhead = 16;
    Point at{word_of(map, player, ActorWord::X), word_of(map, player, ActorWord::Y)};
    if (direction == Pad::Up || direction == Pad::Down)
        at.y += direction == Pad::Up ? -kAhead : kAhead;
    else
        at.x += direction == Pad::Right ? kAhead : -kAhead;
    const std::vector<TriggerArea> areas = map_triggers(map, data_.rom(), TriggerKind::Button);
    return std::any_of(areas.begin(), areas.end(), [at](const TriggerArea& a) { return inside(a, at); });
}

// Figures wander, a B beside them is lost: follow and press again until a script takes over.
Buttons Pilot::talk(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (map && phase_ == 1 && !in_control(*map)) return std::nullopt;
    if (const Buttons held = tapping()) return held;
    const Buttons held = go(flow);
    if (map && !failure_.empty()) {  // out of reach for now, the figure walks on
        failure_.clear();
        return kIdle;
    }
    if (held || !map) return held;
    goal_.facing = false;
    if (faces_object(*map)) return kIdle;
    phase_ = 1;
    tap(bits(Pad::B), kMenuRest);
    return tapping();
}

// Like a player: find the nearest attackable enemy, shoot out of line with the bazooka, otherwise strike with a
// full gauge and then keep distance again.
Buttons Pilot::fight(const game::Flow& flow) {
    if (reached(goal_.condition, flow)) return std::nullopt;
    const ScriptMap* map = map_of(flow.scene());
    if (!map) {
        failure_ = "kämpfen ohne Karte mit Spielerfigur";
        return std::nullopt;
    }
    const std::uint16_t player = peek_u16(map->script().mem, script::kPlayer);
    const Point me{word_of(*map, player, ActorWord::X), word_of(*map, player, ActorWord::Y)};
    if (goal_.stand) return fight_from(*map, player);
    if (home_ == Point{}) home_ = me;
    std::vector<Point> enemies;
    Point nearest;
    int best = -1, health = 0;
    std::uint16_t target = 0;
    for (const std::uint16_t figure : standing_enemies(data_, *map)) {
        const Point at{word_of(*map, figure, ActorWord::X), word_of(*map, figure, ActorWord::Y)};
        enemies.push_back(at);
        health += word_of(*map, figure, ActorWord::Hp);
        const int distance = std::abs(at.x - me.x) + std::abs(at.y - me.y);
        if (best >= 0 && distance >= best) continue;
        best = distance;
        nearest = at;
        target = figure;
    }
    ++since_shot_;
    stalled_ = health == health_ ? stalled_ + 1 : 0;
    health_ = health;
    if (stalled_ >= kStalled + kRegroup) stalled_ = 0;
    if (enemies.empty() || stalled_ >= kStalled) return follow(*map, player, home_).value_or(kIdle);
    if (peek_u16(map->script().mem, menu::kEquippedWeapon) == menu::kBazooka) return shoot(*map, player, nearest);
    return strike(*map, player, target, nearest);
}

std::uint16_t Pilot::shoot(const ScriptMap& map, std::uint16_t player, Point enemy) {
    const int px = word_of(map, player, ActorWord::X), py = word_of(map, player, ActorWord::Y);
    const int dx = enemy.x - px, dy = enemy.y - py;
    const bool row = std::abs(dy) <= kAimWidth, column = std::abs(dx) <= kAimWidth;
    if (row || column) {
        const Pad face = row ? (dx > 0 ? Pad::Right : Pad::Left) : (dy > 0 ? Pad::Down : Pad::Up);
        if (since_shot_ >= kShootEvery) since_shot_ = 0;
        return static_cast<std::uint16_t>(bits(face) | (since_shot_ < kShootFrames ? bits(Pad::B) : 0));
    }
    // The nearer of the two lines of fire, over the found way around obstacles.
    Point first{px, enemy.y}, second{enemy.x, py};
    if (std::abs(dx) < std::abs(dy)) std::swap(first, second);
    for (const Point spot : {first, second})
        if (const Buttons held = follow(map, player, spot)) return *held;
    if (std::abs(dy) < std::abs(dx)) return move(map, dy > 0 ? Pad::Down : Pad::Up);
    return move(map, dx > 0 ? Pad::Right : Pad::Left);
}

// Melee: the enemy comes. Stand in its row, wait, strike with lead, with an empty gauge keep distance.
std::uint16_t Pilot::strike(const ScriptMap& map, std::uint16_t player, std::uint16_t target, Point enemy) {
    const Point me{word_of(map, player, ActorWord::X), word_of(map, player, ActorWord::Y)};
    const Point step = target == target_ ? Point{enemy.x - last_.x, enemy.y - last_.y} : Point{};
    target_ = target;
    last_ = enemy;
    const Point ahead{enemy.x + step.x * kLead, enemy.y + step.y * kLead};
    const int dx = ahead.x - me.x, dy = ahead.y - me.y;
    if (word_of(map, player, ActorWord::Charge) < kChargeFull) return dodge(map, player, enemy, step);
    if (std::abs(dx) <= kReachX && std::abs(dy) <= kReachY) {
        const Pad face = std::abs(dy) > std::abs(dx) ? (dy > 0 ? Pad::Down : Pad::Up) : dx > 0 ? Pad::Right : Pad::Left;
        if (since_shot_ >= kShootEvery) since_shot_ = 0;
        waited_ = 0;
        return static_cast<std::uint16_t>(bits(face) | (since_shot_ < kShootFrames ? bits(Pad::B) : 0));
    }
    // Maggots and flowers do not charge.
    if (++waited_ > kPatience) return follow(map, player, enemy).value_or(kIdle);
    if ((step.x != 0 || step.y != 0) && std::abs(dx) + std::abs(dy) < kNear) return kIdle;
    const Point spot{std::abs(dx) > kEngage ? ahead.x - (dx > 0 ? kReachX : -kReachX) : me.x, ahead.y};
    if (std::abs(spot.x - me.x) <= kReach && std::abs(spot.y - me.y) <= kReach) return kIdle;
    return follow(map, player, spot).value_or(kIdle);
}

// Away across its running direction, otherwise the opposite way.
std::uint16_t Pilot::dodge(const ScriptMap& map, std::uint16_t player, Point enemy, Point step) {
    const Point me{word_of(map, player, ActorWord::X), word_of(map, player, ActorWord::Y)};
    const int dx = enemy.x - me.x, dy = enemy.y - me.y;
    if (std::abs(dx) + std::abs(dy) >= kKeepAway) return kIdle;
    const bool row = std::abs(step.x) >= std::abs(step.y);  // it runs horizontally: up or down
    const Pad away = row ? (dy > 0 ? Pad::Up : Pad::Down) : (dx > 0 ? Pad::Left : Pad::Right);
    const Pad over = row ? (dy > 0 ? Pad::Down : Pad::Up) : (dx > 0 ? Pad::Right : Pad::Left);
    const std::vector<TriggerArea> triggers = triggers_to_avoid(map);
    for (const Pad p : {away, over}) {
        const Point at{me.x + (p == Pad::Right  ? kStepAside
                               : p == Pad::Left ? -kStepAside
                                                : 0),
                       me.y + (p == Pad::Down ? kStepAside
                               : p == Pad::Up ? -kStepAside
                                              : 0)};
        const bool scene =
            std::any_of(triggers.begin(), triggers.end(), [at](const TriggerArea& t) { return inside(t, at); });
        if (!scene && free_at(map, player, at)) return bits(p);
    }
    return kIdle;
}

}  // namespace evermore::autopilot
