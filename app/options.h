#pragma once
// Kommandozeile der Engine. Reine Funktion, damit der Test sie ohne Prozess prüfen kann.
#include <string>
#include <vector>

namespace evermore {

struct Options {
    bool background = false;  // -background: Hintergrundmodus, setzt EVERMORE_BACKGROUND für Kindprozesse
    double quit_after = -1;   // -quit <s>: nach s Sekunden beenden (unbeaufsichtigte Läufe), setzt -background
    std::wstring rom;         // -rom <datei>: ROM prüfen; mit -check nur prüfen und beenden
    bool check_only = false;  // -check
    bool version = false;     // -version
    int room = 16;            // -room <id>: welche Karte gezeigt wird (0 bis 126), Vorgabe die Kathedrale
    std::wstring shot;        // -shot <datei.bmp>: ganze Karte als Bild speichern und beenden, setzt -background
    std::wstring error;       // nicht leer: Aufruf fehlerhaft
};

Options parse_options(const std::vector<std::wstring>& args);

}  // namespace evermore
