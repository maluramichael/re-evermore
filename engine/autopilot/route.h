#pragma once
// Wegbeschreibung des Autopiloten: Abschnitte aus Textdateien (tests/playthrough/NN_name.route, zur Laufzeit gelesen,
// Änderungen ohne Neubau), je Zeile ein Ziel. '#' beginnt einen Kommentar. Am Ende jeder Zeile darf limit=<bilder>
// stehen, die Zeitgrenze des Ziels in Spielbildern (Vorgabe kDefaultLimit).
//
//   wait <bedingung>                  nichts drücken, bis die Bedingung gilt
//   press <taste> until <bedingung>   die Taste antippen, bis die Bedingung gilt
//   name <text>                       Namen im Zeichenraster eingeben und mit START bestätigen
//   walk <x> <y> [x|y] [until <bedingung>]
//                                     den Jungen zu den Kartenpixeln laufen, zuerst auf dieser Achse; mit until
//                                     ist das Ziel erreicht, sobald die Bedingung gilt (ein Ausgang der Karte)
//   goto <x> <y> | <wegpunkt> [until <bedingung>]
//                                     den Jungen mit Wegfindung zu den Kartenpixeln oder zum Wegpunkt laufen: der
//                                     Pilot sucht den Weg selbst um Hindernisse und Türen (autopilot/pathfind.h)
//   goto exit <n> | object <n> | figure <n> [until <bedingung>]
//                                     ebenso zum n-ten Trittauslöser (Ausgang) bzw. Knopfauslöser (Truhe, Hütte)
//                                     der Kartendaten; mapshot listet sie mit Nummer. figure: neben den n-ten
//                                     Figurenblock gehen (Figuren wandern) und zu ihm drehen
//   cross <x0> <y0> <x1> <y1>         over quicksand: to its edge (the first two), wait there until the hole it opens
//   is
//                                     shut again, then straight to the other side
//   talk <n>                          go to the n-th figure and press B until its talk begins
//   point <name> <x> <y>              Wegpunkt für goto (gilt ab dieser Zeile in allen Abschnitten)
//   ring <eintrag>                    Ringmenü: Eintrag des Statusrings öffnen und wieder verlassen
//                                     (player-status, weapon-skill, targeting, window-prefs, control-prefs)
//   weapon bazooka                    Ringmenü: Bazooka wählen und Munition laden
//   trade <item> [count]              in the open ring of a shop: buy or sell one of the item (petals, nectar), or up
//                                     to count of it while the talons last, and shut the ring
//   use <item>                        ring menu: the boy uses one of the item on himself
//   heal <item> <hp>                  from here to the end of the section: whenever the boy or the dog has fewer hit
//                                     points than hp on the way or in a fight, the item is used on them (ring menu)
//   avoid triggers                    from here to the end of the section goto goes around exits, scenes and quicksand
//                                     (step triggers) as long as there is another way
//   fight until <bedingung>           gegen die stehenden Gegner der Karte kämpfen, bis die Bedingung gilt
//   fight from <x> <y> <direction> until <condition>
//                                     a boss that stands: go to this place, or as near as the way into it is open, and
//                                     strike in the direction again and again, also while a script runs
//   expect <bedingung>                muss jetzt gelten
//   only <bedingung>                  gilt sie jetzt nicht, entfällt der Rest des Abschnitts (Verzweigung der
//   Geschichte) shot <name>                       Bild an dieser Wegmarke mapshot <name>                    Bild der
//   begehbaren Fläche der Karte mit Gitter, Spieler (grün) und Figuren (rot) step <n>                          ab hier
//   Slice-Schritt S<n> (docs/plan.md), nur für die Einblendung gap <meldung>                     bekannte Lücke dieses
//   Abschnitts, wortgleich wie die Engine sie meldet:
//                                     sie steht im Bericht, macht den Lauf aber nicht rot. Kommt sie nicht mehr,
//                                     wird er rot, damit die Zeile verschwindet. Mit Begründung als Kommentar.
//
// Bedingungen: press-start (Titel wartet auf START), name-entry, control (der Spieler steuert, kein Skript läuft),
// no-enemies (seit 15 s steht und wartet kein Gegner mehr), map <nr>, song <nr>, word <adresse hex> <wert> (Wort im
// Spielzustand), choice (a text waits for an answer), frames <n> (so viele Bilder vergangen).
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
    std::string line;     // wie in der Datei, mit Datei und Zeilennummer davor (für Meldungen)
    std::string name;     // Name (name), Bildname (shot)
    int x = 0, y = 0;     // walk, goto
    Point edge;           // cross: where to wait
    int value = 0;        // step; trade, use, heal: number of the item
    int trigger = -1;     // goto exit|object: Nummer des Auslösers, -1 ohne
    int count = 1;        // trade: at most so many; heal: below so many hit points
    bool object = false;  // goto object: Knopf- statt Trittauslöser
    int figure = -1;      // goto figure, talk: Nummer des Figurenblocks, -1 ohne
    bool facing = false;  // goto figure: davor angekommen und zu ihr gedreht
    bool x_first = true;
    bool stand = false;                                      // fight from: x, y the place, button the direction
    bool until = false;                                      // walk ... until: die Bedingung beendet das Laufen
    Pad button = Pad::B;                                     // press, fight from
    Condition condition;                                     // wait, press, fight, expect, walk ... until
    menu::RingCommand entry = menu::RingCommand::BoyStatus;  // ring
    int limit = kDefaultLimit;
};

struct Section {
    std::string name;  // Dateiname ohne Endung
    std::vector<Goal> goals;
    std::vector<std::string> known_gaps;
};

// Wegpunkte (point-Zeilen) nach Namen, Kartenpixel x und y.
using Points = std::map<std::string, std::pair<int, int>>;
// Ein Abschnitt aus seinem Text. Leer mit Fehlertext (Datei, Zeile, was falsch ist). points: die bekannten Wegpunkte,
// neue aus diesem Text kommen dazu; ohne Angabe gelten nur die des Textes.
std::optional<Section> parse_section(const std::string& name, std::string_view text, std::string& error,
                                     Points* shared = nullptr);
// Alle *.route des Ordners, nach Namen sortiert. Leer mit Fehlertext, auch ohne eine einzige Datei.
std::optional<std::vector<Section>> load_route(const std::filesystem::path& folder, std::string& error);

}  // namespace evermore::autopilot
