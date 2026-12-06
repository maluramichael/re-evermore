#pragma once
// Kommandozeile der Engine. Reine Funktion, damit der Test sie ohne Prozess prüfen kann.
#include <optional>
#include <string>
#include <vector>

#include "platform/display.h"
#include "world/room.h"

namespace evermore {

struct Options {
    bool background = false;    // -background: Hintergrundmodus, setzt EVERMORE_BACKGROUND für Kindprozesse
    double quit_after = -1;     // -quit <s>: nach s Sekunden beenden (unbeaufsichtigte Läufe), setzt -background
    std::wstring rom;           // -rom <datei>: ROM prüfen; mit -check nur prüfen und beenden
    bool check_only = false;    // -check
    bool version = false;       // -version
    int room = kCathedralRoom;  // -room <id>: welche Karte gezeigt wird (0 bis 126)
    std::wstring shot;          // -shot <datei.bmp>: ganze Karte als Bild speichern und beenden, setzt -background
    // Anzeige (HANDBUCH.md Abschnitt 5 bis 7). -mode window|borderless|exclusive: Startmodus und Ziel von Alt+Enter,
    // ohne -mode gilt der zuletzt gespeicherte; -borders blur|black; -integer on|off; -renderer d3d11|warp.
    std::optional<DisplayMode> mode;
    BorderMode border = BorderMode::Blur;
    bool integer_scale = true;
    std::string renderer = "d3d11";  // -renderer d3d11|warp (platform/presenter.h)
    std::wstring error;              // nicht leer: Aufruf fehlerhaft
};

Options parse_options(const std::vector<std::wstring>& args);

// Name eines Anzeigemodus wie auf der Kommandozeile und in evermore.ini ("window", "borderless", "exclusive").
std::optional<DisplayMode> parse_display_mode(const std::wstring& v);
const wchar_t* display_mode_name(DisplayMode m);

}  // namespace evermore
