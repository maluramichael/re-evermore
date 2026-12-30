#pragma once
// Hintergrundmodus für Testläufe, während jemand am Rechner arbeitet oder spielt (HANDBUCH.md Abschnitt 18).
// Vorlage: re-playbook/templates/engine/background.h (aus re-sacredgold engine/core/background.h).
//
// Ein: Umgebungsvariable EVERMORE_BACKGROUND=1 (jeder Wert außer leer und "0") oder Option -background; die App
// setzt die Variable dann selbst (set_background_mode), damit gestartete Kindprozesse (Setup -> Engine,
// Test -> Engine) sie erben. -quit und andere unbeaufsichtigte Läufe setzen sie auch.
//
// Wirkung, überall wo die Engine sonst Vordergrund nähme:
// - Fenster: ohne Aktivierung hinter allen anderen und außerhalb aller Bildschirme (SetWindowPos(HWND_BOTTOM,
//   kBackgroundPos, ..., SWP_NOACTIVATE | SWP_SHOWWINDOW) statt ShowWindow, siehe platform/window.cpp), kein Fokus.
//   Nur "hinten" reicht nicht: auf freiem Desktop blitzten die Testfenster auf.
// - Kein Vollbild, Alt+Enter wirkungslos, keine Moduswechsel des Monitors.
// - Maus nie einfangen (kein ClipCursor), Mauszeiger nicht verstecken.
// - Kein Ton.
// - Keine MessageBox: Fehler nur ins Log und als Exitcode.
// - Einstellungsdatei (evermore.ini) nicht lesen und nicht schreiben, damit Testläufe reproduzierbar sind.
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

namespace evermore {

constexpr const char* kBackgroundEnv = "EVERMORE_BACKGROUND";

// Linke obere Ecke der Fenster im Hintergrundmodus: dorthin legt Windows auch minimierte Fenster.
constexpr int kBackgroundPos = -32000;

inline bool background_mode() {
#ifdef _WIN32
    char buf[8] = {};
    const DWORD n = GetEnvironmentVariableA(kBackgroundEnv, buf, sizeof(buf));
    return n > 0 && n < sizeof(buf) && std::strcmp(buf, "0") != 0;
#else
    const char* v = std::getenv(kBackgroundEnv);
    return v != nullptr && *v != '\0' && std::strcmp(v, "0") != 0;
#endif
}

// Für -background: setzt die Variable im eigenen Prozess, Kindprozesse erben sie.
inline void set_background_mode(bool on) {
#ifdef _WIN32
    // Not SetEnvironmentVariableA: std::getenv, which anvil reads (re/background.h), would keep the old value.
    _putenv_s(kBackgroundEnv, on ? "1" : "");
#elif defined(__APPLE__) || defined(__linux__)
    if (on)
        setenv(kBackgroundEnv, "1", 1);
    else
        unsetenv(kBackgroundEnv);
#endif
}

}  // namespace evermore
