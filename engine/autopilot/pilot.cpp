#include "autopilot/pilot.h"

#include <algorithm>
#include <cstdlib>
#include <vector>
#include "core/format.h"

#include "autopilot/map_picture.h"
#include "core/bytes.h"
#include "game/field_stage.h"
#include "game/menu_stages.h"
#include "menu/ring_lists.h"
#include "re/optional.h"
#include "scene/actors.h"
#include "scene/field_target.h"
#include "script/memory.h"
#include "sprite/actor_word.h"

namespace evermore {
namespace autopilot {
namespace {

constexpr std::uint16_t kIdle = 0;  // nichts gedrückt
constexpr int kTapFrames = 2;
// So lange muss etwas gelten, bis es zählt: Blenden und Skriptpausen gehen durch kurze ruhige Bilder.
constexpr int kSteadyFrames = 30;
constexpr int kReach = 2;         // so nah gilt eine Kartenstelle als erreicht
constexpr int kStuck = 6;         // Bilder ohne Bewegung, dann quer
constexpr int kSidestep = 10;     // so lange quer
constexpr int kLatticeStep = 8;   // Raster der Wegsuche in Kartenpixeln (der Fuß der Figur ist 15 breit)
constexpr int kReplanAfter = 20;  // Bilder ohne Bewegung, dann sucht goto den Weg neu
constexpr int kAimWidth = 4;      // so nah an einer Achse zählt als Linie mit dem Gegner
constexpr int kShootEvery = 40, kShootFrames = 3;
constexpr int kChargeFull = 0x400;                  // Angriffsleiste 100 % (ActorWord::Charge)
constexpr int kStrikeX = 24;                        // so weit neben einer Figur steht der Junge, wenn er sie anspricht
constexpr int kReachX = 32, kReachY = 32;           // so nah trifft der Schlag
constexpr int kLead = 8;                            // Bilder Vorhalt: so lange holt der Junge aus
constexpr int kNear = 48;                           // näher und in Bewegung: stehen bleiben, er läuft in den Schlag
constexpr int kEngage = 120;                        // weiter weg geht er dem Gegner entgegen
constexpr int kQuietFrames = 900;                   // no-enemies: die Raptoren kommen in Wellen
constexpr int kParked = 16;                         // versteckte Figuren liegen bei 8,8
constexpr int kKeepAway = 96;                       // Abstand, solange die Leiste lädt
constexpr int kStepAside = 16;                      // Probeschritt beim Ausweichen
constexpr int kTargetDrift = 8;                     // so weit darf das Ziel wandern, ehe neu gesucht wird
constexpr int kEnemyBerth = 40, kFigureBerth = 14;  // goto hält so viel Abstand zu Gegnern und anderen Figuren
constexpr int kReplanEvery = 45;                    // Figuren wandern: den Weg auffrischen
// Verliert so lange kein Gegner Lebenspunkte, stimmt die Stellung nicht: zurück zum Standort beim Kampfbeginn.
constexpr int kStalled = 480, kRegroup = 90;
// Eine Seite ist eingeblendet und lässt sich ansehen.
constexpr int kPageSettles = 60;
constexpr int kMenuRest = 20;
constexpr std::size_t kSeenLimit = 256;  // Schutz gegen eine Liste im Kreis
constexpr int kTargetTries = 3;          // B auf Targeting ohne Ziel, dann Ring zu
constexpr int kTargetWait = 60;          // Bilder auf dem Feld, bis neu geöffnet wird
// Werteblock einer Figur (+$60): Zeiger in Bank $8E, unter $2000 im Arbeitsspeicher; Byte +3 ist die Steuerart
// (scene/player.cpp: 0 Gegner).
constexpr std::uint32_t kRecordBank = 0x8E0000;
constexpr unsigned kRamRecords = 0x2000, kRecordType = 0x03;
constexpr std::uint8_t kTypeMonster = 0;

using Buttons = re::optional<std::uint16_t>;

constexpr std::uint16_t bits(Pad p) {
    return static_cast<std::uint16_t>(p);
}

std::uint16_t word_of(const ScriptMap& map, std::uint16_t figure, ActorWord field) {
    return peek_u16(map.script().mem, static_cast<std::size_t>(figure) + static_cast<std::size_t>(field));
}

const ScriptMap* map_of(const game::Scene& scene) {
    if (scene.kind() != game::SceneKind::Field) return nullptr;
    return static_cast<const game::FieldStage&>(scene).script_map();
}

// Der Spieler steuert: kein Ereignisskript läuft, eine Figur gehört ihm, das Bild ist hell, kein Menü ist offen.
bool in_control(const ScriptMap& map) {
    const Bytes mem = map.script().mem;
    return peek_u16(mem, script::kList) == 0 && peek_u16(mem, script::kPlayer) != 0 && !map.in_ring() &&
           mem[script::kBrightness] == script::kFullBrightness;
}

// Ein Gegner, der noch steht und sich angreifen lässt (versteckte zählen nicht).
bool is_enemy(const game::GameData& data, const ScriptMap& map, std::uint16_t figure) {
    if (figure >= actors::kBoy || word_of(map, figure, ActorWord::Hp) == 0) return false;
    if (word_of(map, figure, ActorWord::State) & kNotTargetable) return false;
    const unsigned at = (word_of(map, figure, ActorWord::Stats) + kRecordType) & 0xFFFF;
    const std::size_t file = hirom_to_file(kRecordBank | at);
    if (at >= kRamRecords) return file < data.rom().size() && data.rom()[file] == kTypeMonster;
    return map.script().mem[at] == kTypeMonster;
}

// Die angreifbaren Gegner der Karte. Außer Bild schläft ein Gegner in der Warteliste ($3DE1, $8FC4A9) und wacht erst
// auf, wenn man hingeht.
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

}  // namespace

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
    health_ = stalled_ = 0;
}

void Pilot::tap(std::uint16_t buttons, int rest) {
    tap_buttons_ = buttons;
    tap_hold_ = kTapFrames;
    tap_rest_ = rest;
}

Buttons Pilot::tapping() {
    if (tap_hold_ > 0) return --tap_hold_, tap_buttons_;
    if (tap_rest_ > 0) return --tap_rest_, std::uint16_t{0};
    return re::nullopt;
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

// Kontrolle zählt erst, wenn sie eine Weile anhält; alles andere sofort.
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
        case Verb::Press: {
            if (reached(goal_.condition, flow)) return re::nullopt;
            if (const Buttons held = tapping()) return held;
            // Beim Warten auf die Kontrolle nur tippen, solange ein Skript läuft: danach wäre es schon ein Angriff.
            if (goal_.condition.kind == Condition::Kind::Control && holds(goal_.condition, flow)) return kIdle;
            tap(bits(goal_.button), kMenuRest);
            return tapping();
        }
        case Verb::Name:
            return name_entry(flow);
        case Verb::Walk:
            return walk(flow);
        case Verb::Goto:
            return go(flow);
        case Verb::Ring:
            return ring(flow);
        case Verb::Weapon:
            return weapon(flow);
        case Verb::Fight:
            return fight(flow);
        case Verb::Expect:
        case Verb::Shot:
        case Verb::MapShot:
        case Verb::Step:
            return re::nullopt;  // der Aufrufer erledigt sie ohne Bild
    }
    return re::nullopt;
}

// Cursor im Raster zum Zeichen fahren, B setzt es, am Ende START (scene/name_entry.h).
Buttons Pilot::name_entry(const game::Flow& flow) {
    const game::Scene& scene = flow.scene();
    const ScriptMap* map = map_of(scene);
    const NameEntryState* open = scene.kind() == game::SceneKind::NameEntry
                                     ? &static_cast<const game::NameStage&>(scene).scene().logic()
                                 : map ? map->name_input()
                                       : nullptr;
    if (!open) {
        if (phase_ == 0) failure_ = "die Namenseingabe ist nicht offen";
        return re::nullopt;
    }
    const NameEntryState& state = *open;
    if (const Buttons held = tapping()) return held;
    if (!state.cursors_visible()) return kIdle;
    const std::vector<std::uint8_t>& typed = state.name();
    const std::string& want = goal_.name;
    if (typed.size() > want.size() || !std::equal(typed.begin(), typed.end(), want.begin())) {
        failure_ = "im Namensfeld steht etwas anderes als " + want;
        return re::nullopt;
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
        return re::nullopt;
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
    // Ecke eines Hindernisses oder der Hund im Weg: abwechselnd zur einen und zur anderen Seite.
    flip_ = !flip_;
    const bool horizontal = direction == Pad::Left || direction == Pad::Right;
    side_ = horizontal ? (flip_ ? Pad::Up : Pad::Down) : (flip_ ? Pad::Left : Pad::Right);
    side_left_ = kSidestep;
    still_ = 0;
    return bits(side_);
}

Buttons Pilot::walk(const game::Flow& flow) {
    if (goal_.until && reached(goal_.condition, flow)) return re::nullopt;
    const ScriptMap* map = map_of(flow.scene());
    if (!map) {
        failure_ = "laufen ohne Karte mit Spielerfigur";
        return re::nullopt;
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

re::optional<Image> Pilot::map_image(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map) return re::nullopt;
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

bool Pilot::plan(const ScriptMap& map, std::uint16_t player, Point to) {
    const evermore::span<const std::uint8_t> mem = map.script().mem;
    const Area area{peek_u16(mem, script::kMoveBounds), peek_u16(mem, script::kMoveBounds + 2),
                    peek_u16(mem, script::kMoveBounds + 4), peek_u16(mem, script::kMoveBounds + 6)};
    const Point from{word_of(map, player, ActorWord::X), word_of(map, player, ActorWord::Y)};
    const auto free = [&](int x, int y) { return free_at(map, player, {x, y}); };
    // Erst mit Abstand zu Gegnern und im Weg stehenden Figuren, findet sich so keiner, ohne.
    std::vector<std::pair<Point, int>> avoid;
    for (const std::uint16_t figure : map.figures()) {
        if (figure == actors::kBoy || figure == actors::kDog) continue;
        const Point at{word_of(map, figure, ActorWord::X), word_of(map, figure, ActorWord::Y)};
        const int berth = is_enemy(data_, map, figure) ? kEnemyBerth : kFigureBerth;
        const auto near = [&](Point p) { return std::abs(p.x - at.x) < berth && std::abs(p.y - at.y) < berth; };
        if (!near(from) && !near(to)) avoid.emplace_back(at, berth);
    }
    const auto clear = [&](int x, int y) {
        return free(x, y) && std::none_of(avoid.begin(), avoid.end(), [&](const std::pair<Point, int>& a) {
                   return std::abs(x - a.first.x) < a.second && std::abs(y - a.first.y) < a.second;
               });
    };
    auto path = find_path(clear, from, to, {kLatticeStep, area});
    if (!path) path = find_path(free, from, to, {kLatticeStep, area});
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
    // Steht die Figur trotz Weg (eine Figur klebt an ihr), reihum in eine Richtung freitreten und neu suchen.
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
        if (!plan(map, player, to)) return re::nullopt;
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
    // Die Zellmitten, von der Mitte des Auslösers nach außen.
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

// goto: dem gesuchten Weg Ecke für Ecke folgen.
Buttons Pilot::go(const game::Flow& flow) {
    if (goal_.until && reached(goal_.condition, flow)) return re::nullopt;
    const ScriptMap* map = map_of(flow.scene());
    if (!map) {
        failure_ = "gehen ohne Karte mit Spielerfigur";
        return re::nullopt;
    }
    const std::uint16_t player = peek_u16(map->script().mem, script::kPlayer);
    const int x = word_of(*map, player, ActorWord::X), y = word_of(*map, player, ActorWord::Y);
    if (goal_.figure >= 0) {  // Figuren wandern: das Ziel ist der Platz neben ihr, zuletzt zu ihr drehen
        const auto figure = static_cast<std::uint16_t>(actors::kNpcFirst + goal_.figure * actors::kNpcSize);
        const int dx = word_of(*map, figure, ActorWord::X) - x, dy = word_of(*map, figure, ActorWord::Y) - y;
        const bool row = std::abs(dx) >= std::abs(dy);
        if (std::abs(dx) <= kStrikeX && std::abs(dy) <= kStrikeX && in_control(*map)) {
            if (goal_.facing) return goal_.until ? Buttons{kIdle} : Buttons{};
            goal_.facing = true;
            const Pad face = row ? (dx > 0 ? Pad::Right : Pad::Left) : (dy > 0 ? Pad::Down : Pad::Up);
            return Buttons{bits(face)};
        }
        goal_.x = x + dx - (row ? (dx > 0 ? 16 : -16) : 0);
        goal_.y = y + dy - (row ? 0 : (dy > 0 ? 16 : -16));
    } else if (goal_.trigger < 0 && std::abs(goal_.x - x) <= kReach && std::abs(goal_.y - y) <= kReach)
        return goal_.until ? Buttons{kIdle} : Buttons{};
    if (!in_control(*map)) return kIdle;  // eine Szene läuft: abwarten, nicht gegen die Tür laufen
    if (goal_.trigger >= 0 && !aim_at_trigger(*map, player)) {
        failure_ = evermore::format("kein Weg zum Auslöser {} auf Karte {}", goal_.trigger, flow.scene().info().map);
        return re::nullopt;
    }
    const Buttons held = follow(*map, player, {goal_.x, goal_.y});
    if (!held)
        failure_ = evermore::format("kein Weg von {},{} nach {},{} auf Karte {}", x, y, goal_.x, goal_.y,
                                    flow.scene().info().map);
    return held;
}

bool Pilot::turn_to(const ScriptMap& map, menu::RingKind kind, std::uint16_t parameter) {
    const menu::Ring& ring = map.ring()->menu();
    if (ring.kind() != kind) return tap(bits(Pad::Down), kMenuRest), false;  // nächste Ringart
    if (data_.ring_tables().entry(ring.list().current()).parameter != parameter)
        return tap(bits(Pad::Right), kMenuRest), false;
    return true;
}

// phase_ 0: mit Y öffnen, zum Eintrag drehen, B. 1: die Seite bzw. die Zielwahl benutzen und mit Y zurück aufs Feld.
Buttons Pilot::ring(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !map->ring()) {
        failure_ = "kein Ringmenü ohne Spielerfigur";
        return re::nullopt;
    }
    const menu::Ring& menu = map->ring()->menu();
    const bool targeting = goal_.entry == menu::RingCommand::Targeting;
    const bool opened = map->in_ring() && (targeting ? menu.suspended() : !menu.active());
    inside_ = opened ? inside_ + 1 : 0;
    if (const Buttons held = tapping()) return held;
    // Ohne Ziel im Bild öffnet Targeting nicht (FieldTarget::start), und im offenen Ring steht das Spiel: Ring zu,
    // die Gegner herankommen lassen, neu öffnen.
    if (phase_ == 0 && lost_ >= kTargetTries && targeting) {
        if (map->in_ring()) {
            tap(bits(Pad::Y), 2 * kMenuRest);
        } else {
            lost_ = 0;
            tap(0, kTargetWait);
        }
        return tapping().value_or(kIdle);
    }
    if (phase_ == 0) {
        if (!map->in_ring())
            tap(bits(Pad::Y), kMenuRest);
        else if (menu.active() && turn_to(*map, menu::RingKind::Status, static_cast<std::uint16_t>(goal_.entry))) {
            tap(bits(Pad::B), kMenuRest);
            phase_ = 1;
        }
        return tapping().value_or(kIdle);
    }
    if (phase_ == 1) {
        // Ein B, während der Ring noch fliegt, geht wie bei einem Spieler verloren: dann noch einmal.
        if (!opened && menu.active()) phase_ = 0, ++lost_;
        if (inside_ < kPageSettles) return kIdle;
        // Weapon Skill: mit R durch die Waffenarten. Zielwahl: einmal zum nächsten Ziel.
        const int turns = goal_.entry == menu::RingCommand::WeaponSkill ? 2 : (targeting ? 1 : 0);
        if (pages_ < turns) {
            ++pages_;
            inside_ = 0;
            tap(bits(targeting ? Pad::Right : Pad::R), kMenuRest);
            return tapping();
        }
        picture_ = "ring-" + goal_.name;
        phase_ = 2;
        return kIdle;
    }
    steady_ = map->in_ring() ? 0 : steady_ + 1;
    if (steady_ >= kSteadyFrames) return re::nullopt;
    if (map->in_ring()) tap(bits(Pad::Y), 2 * kMenuRest);
    return tapping().value_or(kIdle);
}

// Waffenring: Bazooka (B öffnet den Munitionsring), dort B lädt die gewählte Munition und schließt.
Buttons Pilot::weapon(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map || !map->ring()) {
        failure_ = "kein Ringmenü ohne Spielerfigur";
        return re::nullopt;
    }
    const menu::Ring& menu = map->ring()->menu();
    if (const Buttons held = tapping()) return held;
    if (phase_ == 2 && menu.active() && menu.kind() == menu::RingKind::Ammo) phase_ = 1;  // B ging verloren
    if (phase_ == 2) {
        steady_ = map->in_ring() ? 0 : steady_ + 1;
        return steady_ >= kSteadyFrames ? Buttons{} : Buttons{kIdle};
    }
    if (!map->in_ring()) {
        tap(bits(Pad::Y), kMenuRest);
    } else if (!menu.active()) {
        return kIdle;
    } else if (phase_ == 1 && menu.kind() == menu::RingKind::Ammo) {
        picture_ = "ring-munition";
        tap(bits(Pad::B), kMenuRest);
        phase_ = 2;
        return kIdle;  // das Bild vor dem Druck
    } else if (menu.kind() != menu::RingKind::Ammo && turn_to(*map, menu::RingKind::Weapons, menu::kBazooka)) {
        picture_ = "ring-waffe";
        tap(bits(Pad::B), kMenuRest);
        phase_ = 1;
        return kIdle;
    }
    return tapping().value_or(kIdle);
}

// Wie ein Spieler: den nächsten angreifbaren Gegner suchen, mit der Bazooka aus der Linie schießen, sonst bei
// voller Leiste zuschlagen und danach wieder auf Abstand gehen.
Buttons Pilot::fight(const game::Flow& flow) {
    if (reached(goal_.condition, flow)) return re::nullopt;
    const ScriptMap* map = map_of(flow.scene());
    if (!map) {
        failure_ = "kämpfen ohne Karte mit Spielerfigur";
        return re::nullopt;
    }
    const std::uint16_t player = peek_u16(map->script().mem, script::kPlayer);
    const Point me{word_of(*map, player, ActorWord::X), word_of(*map, player, ActorWord::Y)};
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
    // Die nähere der beiden Schusslinien, über den gesuchten Weg um Hindernisse herum.
    Point first{px, enemy.y}, second{enemy.x, py};
    if (std::abs(dx) < std::abs(dy)) std::swap(first, second);
    for (const Point spot : {first, second})
        if (const Buttons held = follow(map, player, spot)) return *held;
    if (std::abs(dy) < std::abs(dx)) return move(map, dy > 0 ? Pad::Down : Pad::Up);
    return move(map, dx > 0 ? Pad::Right : Pad::Left);
}

// Nahkampf: der Gegner kommt. In seine Reihe stellen, abwarten, mit Vorhalt zuschlagen, bei leerer Leiste Abstand.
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
        return static_cast<std::uint16_t>(bits(face) | (since_shot_ < kShootFrames ? bits(Pad::B) : 0));
    }
    if ((step.x != 0 || step.y != 0) && std::abs(dx) + std::abs(dy) < kNear) return kIdle;
    const Point spot{std::abs(dx) > kEngage ? ahead.x - (dx > 0 ? kReachX : -kReachX) : me.x, ahead.y};
    if (std::abs(spot.x - me.x) <= kReach && std::abs(spot.y - me.y) <= kReach) return kIdle;
    return follow(map, player, spot).value_or(kIdle);
}

// Quer zur Laufrichtung weg, sonst in die Gegenrichtung.
std::uint16_t Pilot::dodge(const ScriptMap& map, std::uint16_t player, Point enemy, Point step) {
    const Point me{word_of(map, player, ActorWord::X), word_of(map, player, ActorWord::Y)};
    const int dx = enemy.x - me.x, dy = enemy.y - me.y;
    if (std::abs(dx) + std::abs(dy) >= kKeepAway) return kIdle;
    const bool row = std::abs(step.x) >= std::abs(step.y);  // er läuft waagerecht: nach oben oder unten
    const Pad away = row ? (dy > 0 ? Pad::Up : Pad::Down) : (dx > 0 ? Pad::Left : Pad::Right);
    const Pad over = row ? (dy > 0 ? Pad::Down : Pad::Up) : (dx > 0 ? Pad::Right : Pad::Left);
    for (const Pad p : {away, over}) {
        const Point at{me.x + (p == Pad::Right  ? kStepAside
                               : p == Pad::Left ? -kStepAside
                                                : 0),
                       me.y + (p == Pad::Down ? kStepAside
                               : p == Pad::Up ? -kStepAside
                                              : 0)};
        if (free_at(map, player, at)) return bits(p);
    }
    return kIdle;
}

}  // namespace autopilot
}  // namespace evermore
