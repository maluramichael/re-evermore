#pragma once
// The game's window, a thin class on re::Window of anvil: Win32 in window.cpp, SDL (macOS, Linux) in window_sdl.cpp.
// anvil has the window, background mode, full screen and the messages; here are the picture (platform/presenter with
// Direct3D 9 or GDI on Windows, platform/display.h, compose, elsewhere), the key state the game reads and posted keys.
#include <array>
#include <memory>
#include <optional>
#include <string>

#include "gfx/image.h"
#include "gfx/ppu.h"  // kSnesWidth, kSnesHeight
#include "platform/display.h"
#include "platform/os.h"
#include "re/window.h"

namespace evermore {

class Presenter;

struct WindowOptions {
    std::wstring title = L"re-evermore";
    int client_w = 0;  // 0: the largest whole multiple of 256x224 that fits the work area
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
    // Lage und Außenmaß (mit Rahmen) in echten Pixeln; leer: client_w und client_h in der Mitte.
    std::optional<Rect> bounds;
};

class Window {
public:
    explicit Window(const WindowOptions& options);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    HWND hwnd() const;
    // Verarbeitet anstehende Nachrichten. false, sobald das Fenster geschlossen wurde.
    bool pump();
    bool closed() const { return closed_; }
    void close();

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
    int toggles() const { return toggles_; }  // how often Alt+Enter has switched, counted in pump()

    // Losing the focus lets go of all keys, the Enter of Alt+Enter is none.
    bool key_down(int vk) const;
    // Presses or releases a key as if it came from the keyboard (test channel -keys, game/input.h). Counts at once.
    void post_key(int vk, bool down);

private:
    void redraw();
    bool modes_allowed() const;

    WindowOptions options_;
    Image image_;
    Image overlay_;
    re::perf::Display performance_;
    Rect rect_;
    bool closed_ = false;
    DisplayMode mode_ = DisplayMode::Window;
    int toggles_ = 0;
    std::array<bool, 256> keys_{};  // Windows: from the events of the window; SDL: keys set by post_key
    std::unique_ptr<re::Window> window_;
#ifdef _WIN32
    void create_presenter();
    void take_keys();
    std::unique_ptr<Presenter> presenter_;  // after window_: goes first and leaves an exclusive full screen
#else
    Image last_;  // the window picture shown last (read_back)
#endif
};

}  // namespace evermore
