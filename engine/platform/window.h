#pragma once
// Fenster der Engine (Win32 in window.cpp, macOS auf anvil::sdl in window_sdl.cpp): Hintergrundmodus (HANDBUCH.md
// Abschnitt 18), Startgröße nach Abschnitt 4 (größtes ganzes Vielfaches der SNES-Fläche 256x224, das samt Rahmen auf
// die Arbeitsfläche passt), Ausgabe über Direct3D 9 mit GDI als Rückfall (über die Schnittstelle platform/presenter,
// Abschnitt 3), Skalierung und Ränder nach Abschnitt 5 und 6, Fenster, randlos und exklusives Vollbild mit Alt+Enter
// nach Abschnitt 7. Auf macOS gibt es kein Direct3D und kein exklusives Vollbild: das Fenster rechnet das Bild selbst
// (platform/display.h, compose) und lässt es von anvil::sdl zeigen.
#include <array>
#include <memory>
#include <optional>
#include <string>

#include "gfx/image.h"
#include "gfx/ppu.h"  // kSnesWidth, kSnesHeight
#include "platform/display.h"
#include "platform/os.h"

#ifndef _WIN32
namespace re::sdl {
class Window;
}
#endif

namespace evermore {

class Presenter;

// Größtes ganzes k >= 1, mit dem k*virt plus Rahmen in die Arbeitsfläche passt. Reine Funktion, getestet.
int fitting_scale(int work_w, int work_h, int frame_w, int frame_h, int virt_w = kSnesWidth, int virt_h = kSnesHeight);

// Wie ein Fenster gezeigt wird. Reine Entscheidung, damit der Test sie ohne Fenster prüfen kann.
enum class ShowPlan {
    Hidden,            // gar nicht zeigen (Tests mit visible = false)
    Normal,            // normal zeigen und aktivieren
    BottomNoActivate,  // Hintergrundmodus: hinten, außerhalb der Bildschirme, ohne Aktivierung
    TopNoActivate,     // Zuschauerfenster: vorn, aber nicht dauerhaft, ohne Aktivierung
};
ShowPlan show_plan(bool visible, bool background, bool spectator = false);

#ifdef _WIN32
// Was Alt+Enter tun soll: true = zwischen Fenster und Vollbild umschalten. Nur beim ersten Druck (lParam Bit 30
// = Wiederholung), nur mit Alt (Bit 29), nie im Hintergrundmodus. Reine Funktion, getestet.
bool alt_enter_toggles(WPARAM wp, LPARAM lp, bool background);
// F10 ohne Alt (lParam Bit 29 aus): kommt als WM_SYSKEYDOWN/WM_SYSKEYUP, das Fenster behandelt es selbst statt
// DefWindowProc (dort öffnete es die Menüleiste und hielte die Hauptschleife an). Alt+F4 und Alt+F10 bleiben dort.
bool is_plain_f10(WPARAM wp, LPARAM lp);
#endif

struct WindowOptions {
    std::wstring title = L"re-evermore";
    int client_w = 0;  // 0: Startgröße nach fitting_scale
    int client_h = 0;
    bool visible = true;
    BorderMode border = BorderMode::Blur;
    bool integer_scale = true;
    // Aufrunden des Faktors erlaubt (Abschnitt 5): schneidet Bildränder ab. Aus, solange der Statusbereich im
    // SNES-Bild liegt und nicht getrennt am Schirmrand verankert ist.
    bool allow_crop = false;
    DisplayMode fullscreen = DisplayMode::Borderless;  // Ziel von Alt+Enter
    DisplayMode start_mode = DisplayMode::Window;
    std::string renderer = "auto";  // Name für make_presenter (platform/presenter.h)
    // Nur für unsichtbare Testfenster: Moduswechsel auch im Hintergrundmodus anwenden (unsichtbar, kein exklusives
    // Vollbild, das wird dann randlos durchgespielt).
    bool test_modes = false;
    // Zuschauerfenster (HANDBUCH.md Abschnitt 31): nimmt nie den Fokus, kein Vollbild, Alt+Enter wirkungslos,
    // zeichnet ohne Warten auf den Bildwechsel.
    bool spectator = false;
    // Lage und Außenmaß (mit Rahmen) in echten Pixeln; leer: client_w und client_h an der Stelle von Windows.
    std::optional<Rect> bounds;
};

class Window {
public:
    explicit Window(const WindowOptions& options);
    ~Window();  // macOS: in window_sdl.cpp, dort ist re::sdl::Window vollständig
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    HWND hwnd() const;
    ShowPlan plan() const { return plan_; }
    // Verarbeitet anstehende Nachrichten. false, sobald das Fenster geschlossen wurde.
    bool pump();
    bool closed() const { return closed_; }
    void close();
#ifdef _WIN32
    // Hintergrundfenster (außerhalb aller Bildschirme) auf den Hauptbildschirm holen oder wieder wegschicken, ohne den
    // Fokus zu nehmen. Ein Klick auf das Taskleistensymbol holt es, X schickt es zurück (HANDBUCH.md Abschnitt 18).
    void reveal(bool show);
    bool offscreen() const { return offscreen_; }
    // Meldet die Nachricht einen Klick auf das Taskleistensymbol (aktivieren, minimieren, wiederherstellen)?
    static bool is_taskbar_click(UINT msg, WPARAM wp);
#endif

    // Zeigt ein Bild (z. B. 256x224 aus dem Renderer), skaliert nach Abschnitt 5, Ränder nach Abschnitt 6.
    // overlay (optional): Menü in Fensterauflösung (client_size), mit Alpha über das Bild gelegt; bleibt bis zum
    // nächsten Aufruf.
    void present(const Image& image, const Image* overlay = nullptr);
    // Frames per second on top of the window picture (re/perf.h), off until someone sets a level. present() counts
    // the frames.
    re::perf::Display& performance() { return performance_; }
    // Größe der Zeichenfläche in Pixeln.
    Size client_size() const;
    // Ränder und ganzzahlige Skalierung im laufenden Fenster ändern (Menü, #3769).
    void set_border(BorderMode border);
    void set_integer_scale(bool on);
    // Letztes gezeichnetes Fensterbild (Größe der Zeichenfläche), für -shot und Bildtests. false ohne Bild.
    bool read_back(Image& out);
    // Breitbild (#3726): Breite der Zeichenfläche in SNES-Pixeln beim Faktor, den das Fenster für die Fläche 256x224
    // wählt (Fenstergröße durch Faktor); so breit darf das Bild sein, damit es die Breite ausfüllt. 256 ohne
    // Zeichenfläche.
    int wide_width() const;
    // Lage des Bildes in der Zeichenfläche beim letzten Zeichnen.
    Rect image_rect() const { return rect_; }
    // "Direct3D 9" oder "GDI".
    std::string renderer() const;

    DisplayMode mode() const { return mode_; }
    void set_mode(DisplayMode mode);
    int toggles() const { return toggles_; }  // wie oft Alt+Enter umgeschaltet hat

    // Tastenzustand aus WM_KEYDOWN/WM_KEYUP (macOS: SDL-Tasten); Fokusverlust löscht alle Tasten, Alt+Enter setzt
    // keine.
    bool key_down(int vk) const;
    // Eine Taste so drücken oder loslassen, als käme sie von der Tastatur (Testkanal -keys, game/input.h): unter
    // Windows als WM_KEYDOWN/WM_KEYUP (F10 als Systemtaste), der Tastenzustand stimmt danach sofort.
    void post_key(int vk, bool down);

private:
#ifdef _WIN32
    static LRESULT CALLBACK static_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT proc(UINT msg, WPARAM wp, LPARAM lp);
    bool background_message(UINT msg, WPARAM wp);
    void show_for_plan();  // erstes Zeigen nach plan_
#endif
    void redraw();
    bool modes_allowed() const;

    WindowOptions options_;
    Image image_;
    Image overlay_;
    re::perf::Display performance_;
    Rect rect_;
    ShowPlan plan_ = ShowPlan::Hidden;
    bool closed_ = false;
    DisplayMode mode_ = DisplayMode::Window;
    int toggles_ = 0;
    std::array<bool, 256> keys_{};  // Windows: aus den Nachrichten; macOS: von post_key gesetzte Tasten
#ifdef _WIN32
    HWND hwnd_ = nullptr;
    std::unique_ptr<Presenter> presenter_;
    bool offscreen_ = false;    // Hintergrundfenster außerhalb aller Bildschirme
    bool revealed_ = false;     // per Taskleiste geholt: X schickt es zurück, statt den Lauf zu beenden
    bool force_close_ = false;  // close() im Programm beendet immer
    WINDOWPLACEMENT placement_ = {};
#else
    std::unique_ptr<re::sdl::Window> sdl_;
    Image last_;  // das zuletzt gezeigte Fensterbild (read_back)
#endif
};

}  // namespace evermore
