// Fenster und Hintergrundmodus (HANDBUCH.md Abschnitte 4, 18, 22). Alles unsichtbar: Testfenster mit
// visible = false, Eingaben per Nachricht an genau dieses Fenster, nie SendInput oder SetCursorPos.
#include <windows.h>

#include <string>

#include "check.h"
#include "core/background.h"
#include "platform/window.h"

using namespace evermore;
using evermore::test::check;

EVERMORE_TEST(window_fitting_scale) {
    // Arbeitsfläche abzüglich Taskleiste, Rahmen eines Fensters bei 100 % (16x39 px).
    check(fitting_scale(1920, 1040, 16, 39) == 4, "1080p: Faktor 4 (1024x896)");
    check(fitting_scale(2560, 1400, 16, 39) == 6, "1440p: Faktor 6 (1536x1344)");
    check(fitting_scale(3840, 2120, 16, 39) == 9, "2160p: Faktor 9 (2304x2016)");
    check(fitting_scale(1280, 680, 16, 39) == 2, "720p: Faktor 2 (512x448)");
    check(fitting_scale(200, 150, 16, 39) == 1, "zu klein: nie unter 1");
    check(fitting_scale(640, 480, 0, 0, 640, 480) == 1, "eigene virtuelle Fläche");
}

EVERMORE_TEST(window_show_plan) {
    check(show_plan(false, false) == ShowPlan::Hidden, "unsichtbar bleibt unsichtbar");
    check(show_plan(false, true) == ShowPlan::Hidden, "unsichtbar auch im Hintergrundmodus");
    check(show_plan(true, false) == ShowPlan::Normal, "sichtbar ohne Hintergrundmodus: normal");
    check(show_plan(true, true) == ShowPlan::BottomNoActivate, "Hintergrundmodus: hinten, ohne Aktivierung");
}

EVERMORE_TEST(window_invisible_lifecycle) {
    WindowOptions o;
    o.visible = false;
    o.client_w = 256 * 3;
    o.client_h = 224 * 3;
    Window w(o);
    check(w.hwnd() != nullptr, "Fenster angelegt");
    check(!IsWindowVisible(w.hwnd()), "Testfenster unsichtbar");
    check(GetForegroundWindow() != w.hwnd(), "Testfenster nicht im Vordergrund");
    RECT r = {};
    GetClientRect(w.hwnd(), &r);
    check(r.right == 768 && r.bottom == 672,
          "Zeichenfläche 768x672, ist " + std::to_string(r.right) + "x" + std::to_string(r.bottom));
    MINMAXINFO mm = {};
    SendMessageW(w.hwnd(), WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&mm));
    check(mm.ptMaxTrackSize.x == 16384 && mm.ptMaxTrackSize.y == 16384, "Größengrenze 16384 (4K-Aufnahmen)");
    check(w.pump(), "läuft vor WM_CLOSE");
    SendMessageW(w.hwnd(), WM_CLOSE, 0, 0);
    check(!w.pump() && w.closed(), "WM_CLOSE beendet");
}

EVERMORE_TEST(window_background_shows_behind) {
    // Im Hintergrundmodus wird ein sichtbares Fenster gezeigt, aber nie aktiviert (Pflichtfall 10, Abschnitt 22).
    const bool before = background_mode();
    set_background_mode(true);
    {
        WindowOptions o;
        o.client_w = 256;
        o.client_h = 224;
        Window w(o);
        w.pump();
        check(w.plan() == ShowPlan::BottomNoActivate, "Plan: hinten ohne Aktivierung");
        check(IsWindowVisible(w.hwnd()) != FALSE, "Fenster gezeigt");
        check(GetForegroundWindow() != w.hwnd(), "Fenster nicht im Vordergrund");
        check(GetActiveWindow() != w.hwnd(), "Fenster nicht aktiv");
    }
    set_background_mode(before);
}
