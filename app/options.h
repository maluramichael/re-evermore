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
    std::wstring error;       // nicht leer: Aufruf fehlerhaft
};

Options parse_options(const std::vector<std::wstring>& args);

}  // namespace evermore
