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
//   Nur "hinten" reicht nicht: auf freiem Desktop blitzten die Testfenster auf (07.12.2026).
// - Kein Vollbild, Alt+Enter wirkungslos, keine Moduswechsel des Monitors.
// - Maus nie einfangen (kein ClipCursor), Mauszeiger nicht verstecken.
// - Kein Ton.
// - Keine MessageBox: Fehler nur ins Log und als Exitcode.
// - Einstellungsdatei (evermore.ini) nicht lesen und nicht schreiben, damit Testläufe reproduzierbar sind.
#include <cstdlib>
#include <cstring>

#include <windows.h>

namespace evermore {

// Linke obere Ecke der Fenster im Hintergrundmodus: dorthin legt Windows auch minimierte Fenster.
constexpr int kBackgroundPos = -32000;

inline bool background_mode() {
    char buf[8] = {};
    const DWORD n = GetEnvironmentVariableA("EVERMORE_BACKGROUND", buf, sizeof(buf));
    return n > 0 && n < sizeof(buf) && std::strcmp(buf, "0") != 0;
}

// Für -background: setzt die Variable im eigenen Prozess, Kindprozesse erben sie.
inline void set_background_mode(bool on) {
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", on ? "1" : nullptr);
}

}  // namespace evermore
