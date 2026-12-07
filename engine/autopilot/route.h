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
//   ring <eintrag>                    Ringmenü: Eintrag des Statusrings öffnen und wieder verlassen
//                                     (player-status, weapon-skill, targeting, window-prefs, control-prefs)
//   weapon bazooka                    Ringmenü: Bazooka wählen und Munition laden
//   fight until <bedingung>           gegen die stehenden Gegner der Karte kämpfen, bis die Bedingung gilt
//   expect <bedingung>                muss jetzt gelten
//   shot <name>                       Bild an dieser Wegmarke
//   step <n>                          ab hier Slice-Schritt S<n> (docs/plan.md), nur für die Einblendung
//   gap <meldung>                     bekannte Lücke dieses Abschnitts, wortgleich wie die Engine sie meldet:
//                                     sie steht im Bericht, macht den Lauf aber nicht rot. Kommt sie nicht mehr,
//                                     wird er rot, damit die Zeile verschwindet. Mit Begründung als Kommentar.
//
// Bedingungen: press-start (Titel wartet auf START), name-entry, control (der Spieler steuert, kein Skript läuft),
// map <nr>, song <nr>, word <adresse hex> <wert> (Wort im Spielzustand), frames <n> (so viele Bilder vergangen).
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "menu/ring.h"
#include "scene/pad.h"

namespace evermore::autopilot {

constexpr int kDefaultLimit = 3000;

enum class Verb : std::uint8_t { Wait, Press, Name, Walk, Ring, Weapon, Fight, Expect, Shot, Step };

struct Condition {
    enum class Kind : std::uint8_t { PressStart, NameEntry, Control, Map, Song, Word, Frames };
    Kind kind = Kind::Control;
    std::uint16_t address = 0;  // Word
    int value = 0;              // Map, Song, Word, Frames
};

struct Goal {
    Verb verb = Verb::Wait;
    std::string line;  // wie in der Datei, mit Datei und Zeilennummer davor (für Meldungen)
    std::string name;  // Name (name), Bildname (shot)
    int x = 0, y = 0;  // walk
    int value = 0;     // step
    bool x_first = true;
    bool until = false;                                      // walk ... until: die Bedingung beendet das Laufen
    Pad button = Pad::B;                                     // press
    Condition condition;                                     // wait, press, fight, expect, walk ... until
    menu::RingCommand entry = menu::RingCommand::BoyStatus;  // ring
    int limit = kDefaultLimit;
};

struct Section {
    std::string name;  // Dateiname ohne Endung
    std::vector<Goal> goals;
    std::vector<std::string> known_gaps;
};

// Ein Abschnitt aus seinem Text. Leer mit Fehlertext (Datei, Zeile, was falsch ist).
std::optional<Section> parse_section(const std::string& name, std::string_view text, std::string& error);
// Alle *.route des Ordners, nach Namen sortiert. Leer mit Fehlertext, auch ohne eine einzige Datei.
std::optional<std::vector<Section>> load_route(const std::filesystem::path& folder, std::string& error);

}  // namespace evermore::autopilot
