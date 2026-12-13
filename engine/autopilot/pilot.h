#pragma once
// Wählt für ein Ziel der Route die Controller-Tasten des nächsten Bildes, wie ein Spieler: es liest den Zustand der
// laufenden Szene (Lage, Figuren, Ring, Skripte) und schreibt nie etwas hinein. Die Tasten bringt der Aufrufer ins
// Spiel (autopilot.h).
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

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
    // data muss länger leben (Zeichenraster, Tabellen des Rings, Werteblöcke der Figuren).
    explicit Pilot(const game::GameData& data) : data_(data) {}
    Pilot(game::GameData&&) = delete;

    // Neues Ziel: alles Gemerkte fällt.
    void begin(const Goal& goal);
    // Tasten für das nächste Bild; leer: das Ziel ist erreicht.
    std::optional<std::uint16_t> drive(const game::Flow& flow);
    // Das Ziel ist so nicht erreichbar (z. B. falscher Name steht schon da), leer: nichts.
    const std::string& failure() const { return failure_; }
    // Wegmarke mitten in einem Ziel (eine Seite des Rings steht), einmal abzuholen; leer: keine.
    std::string take_picture() { return std::exchange(picture_, {}); }
    // Bild der begehbaren Fläche der Karte (mapshot); leer ohne Karte mit Spielerfigur.
    std::optional<Image> map_image(const game::Flow& flow);
    // Gilt die Bedingung jetzt? (control und frames zählen über mehrere Bilder, siehe drive.)
    bool holds(const Condition& c, const game::Flow& flow) const;

private:
    // Taste antippen: kurz halten, dann loslassen, bevor neu entschieden wird.
    void tap(std::uint16_t buttons, int rest);
    std::optional<std::uint16_t> tapping();
    bool reached(const Condition& c, const game::Flow& flow);

    std::optional<std::uint16_t> name_entry(const game::Flow& flow);
    std::optional<std::uint16_t> walk(const game::Flow& flow);
    std::optional<std::uint16_t> go(const game::Flow& flow);
    // Weg zum Ziel des Ziels neu suchen (goto); false, wenn es keinen gibt.
    bool plan(const ScriptMap& map, std::uint16_t player);
    std::optional<std::uint16_t> ring(const game::Flow& flow);
    std::optional<std::uint16_t> weapon(const game::Flow& flow);
    std::optional<std::uint16_t> fight(const game::Flow& flow);
    // Im offenen Ring zum Eintrag mit diesem Parameter in der Ringart kind drehen; true, wenn er gewählt ist.
    bool turn_to(const ScriptMap& map, menu::RingKind kind, std::uint16_t parameter);
    // Läuft die Figur nicht vom Fleck, kurz quer ausweichen.
    std::uint16_t move(const ScriptMap& map, Pad direction);

    const game::GameData& data_;
    Goal goal_;
    std::string failure_, picture_;
    int frames_ = 0;  // Bilder seit begin
    int steady_ = 0;  // Bilder in Folge, in denen das Gesuchte gilt
    std::uint16_t tap_buttons_ = 0;
    int tap_hold_ = 0, tap_rest_ = 0;
    // walk, fight
    std::uint16_t last_x_ = 0, last_y_ = 0;
    int still_ = 0, side_left_ = 0;
    Pad side_ = Pad::Up;
    bool flip_ = false;
    // goto: Ecken des Wegs, die nächste ist path_[path_at_]
    std::vector<Point> path_;
    std::size_t path_at_ = 0;
    int go_still_ = 0;
    std::optional<MovementTables> tables_;
    // ring, weapon
    int phase_ = 0, inside_ = 0, pages_ = 0, lost_ = 0;
    int since_shot_ = 0;  // fight
};

}  // namespace evermore::autopilot
