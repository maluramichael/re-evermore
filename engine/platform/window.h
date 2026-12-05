#pragma once
// Win32-Fenster der Engine. M0: leeres Fenster mit Hintergrundmodus (HANDBUCH.md Abschnitt 18), Startgröße nach
// Abschnitt 4 (größtes ganzes Vielfaches der SNES-Fläche 256x224, das samt Rahmen auf die Arbeitsfläche passt).
// Renderer, Vollbild, Alt+Enter und Mausfang kommen mit M2.
#include <windows.h>

#include <string>

#include "gfx/image.h"

namespace evermore {

// SNES-Bildfläche, virtuelle Fläche der Engine.
constexpr int kSnesWidth = 256;
constexpr int kSnesHeight = 224;

// Größtes ganzes k >= 1, mit dem k*virt plus Rahmen in die Arbeitsfläche passt. Reine Funktion, getestet.
int fitting_scale(int work_w, int work_h, int frame_w, int frame_h, int virt_w = kSnesWidth, int virt_h = kSnesHeight);

// Wie ein Fenster gezeigt wird. Reine Entscheidung, damit der Test sie ohne Fenster prüfen kann.
enum class ShowPlan {
    Hidden,            // gar nicht zeigen (Tests mit visible = false)
    Normal,            // normal zeigen und aktivieren
    BottomNoActivate,  // Hintergrundmodus: hinter allen anderen, ohne Aktivierung
};
ShowPlan show_plan(bool visible, bool background);

struct WindowOptions {
    std::wstring title = L"re-evermore";
    int client_w = 0;  // 0: Startgröße nach fitting_scale
    int client_h = 0;
    bool visible = true;
};

class Window {
public:
    explicit Window(const WindowOptions& options);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    HWND hwnd() const { return hwnd_; }
    ShowPlan plan() const { return plan_; }
    // Verarbeitet anstehende Nachrichten. false, sobald das Fenster geschlossen wurde.
    bool pump();
    bool closed() const { return closed_; }
    void close();
    // Zeigt ein Bild, ganzzahlig skaliert und mittig, Rest schwarz (M2-Vorschau über GDI; Renderer folgt).
    void present(const Image& image);

private:
    static LRESULT CALLBACK static_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT proc(UINT msg, WPARAM wp, LPARAM lp);

    void paint(HDC dc);

    HWND hwnd_ = nullptr;
    Image image_;
    ShowPlan plan_ = ShowPlan::Hidden;
    bool closed_ = false;
};

}  // namespace evermore
