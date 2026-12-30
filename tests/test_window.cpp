// Fenster, Anzeige und Hintergrundmodus (HANDBUCH.md Abschnitte 3 bis 7, 18, 22). Alles unsichtbar: Testfenster
// mit visible = false, Eingaben per Nachricht an genau dieses Fenster, nie SendInput oder SetCursorPos, Bilder aus
// dem eigenen Bildspeicher (offscreen). Mausfang (Abschnitt 8) entfällt: das Spiel hat keine Maus.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "check.h"
#include "core/background.h"
#include "platform/display.h"
#include "platform/presenter.h"
#include "platform/screen_mode.h"
#include "platform/window.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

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
    check(show_plan(true, false, true) == ShowPlan::TopNoActivate && show_plan(false, false, true) == ShowPlan::Hidden,
          "Zuschauerfenster: vorn ohne Aktivierung, versteckt bleibt versteckt");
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
        check(MonitorFromWindow(w.hwnd(), MONITOR_DEFAULTTONULL) == nullptr, "Fenster auf keinem Bildschirm");
        check(GetForegroundWindow() != w.hwnd(), "Fenster nicht im Vordergrund");
        check(GetActiveWindow() != w.hwnd(), "Fenster nicht aktiv");
    }
    set_background_mode(before);
}

EVERMORE_TEST(window_background_can_be_called_from_the_taskbar) {
    check(Window::is_taskbar_click(WM_ACTIVATE, WA_CLICKACTIVE), "Aktivieren ist ein Klick");
    check(!Window::is_taskbar_click(WM_ACTIVATE, WA_INACTIVE), "Deaktivieren nicht");
    check(
        Window::is_taskbar_click(WM_SYSCOMMAND, SC_RESTORE | 2) && Window::is_taskbar_click(WM_SYSCOMMAND, SC_MINIMIZE),
        "Wiederherstellen und Minimieren sind Klicks");
    check(!Window::is_taskbar_click(WM_SYSCOMMAND, SC_CLOSE), "Schließen nicht");
    const bool before = background_mode();
    set_background_mode(true);
    {
        WindowOptions o;
        o.client_w = 256;
        o.client_h = 224;
        Window w(o);
        w.pump();
        check(w.offscreen(), "Hintergrundfenster liegt außerhalb");
        w.reveal(false);
        check(w.offscreen() && MonitorFromWindow(w.hwnd(), MONITOR_DEFAULTTONULL) == nullptr,
              "Wegschicken ohne Wirkung");
        SendMessageW(w.hwnd(), WM_CLOSE, 0, 0);
        check(w.closed(), "X beendet ein nicht geholtes Fenster");
    }
    set_background_mode(before);
}

// ---- Anzeige (HANDBUCH.md Abschnitte 3, 5, 6, 7, 22) ----

EVERMORE_TEST(display_scale_table) {
    // Tabelle aus Abschnitt 22 (ganzzahlig an, Aufrunden erlaubt); gebrochene Werte auf drei Stellen.
    struct Row {
        int sw, sh;
        float snes, vga, xga;
    };
    const Row rows[] = {
        {800, 600, 2.679f, 1.0f, 0.781f}, {1280, 720, 3.0f, 1.5f, 0.938f},  {1366, 768, 3.0f, 1.6f, 1.0f},
        {1600, 900, 4.0f, 2.0f, 1.0f},    {1920, 1080, 5.0f, 2.0f, 1.406f}, {2000, 855, 4.0f, 1.781f, 1.0f},
        {2560, 1080, 5.0f, 2.0f, 1.406f}, {2560, 1440, 6.0f, 3.0f, 2.0f},   {3440, 1440, 6.0f, 3.0f, 2.0f},
        {3840, 2160, 10.0f, 4.0f, 3.0f},
    };
    int ok = 0;
    for (const Row& r : rows) {
        const float s = display_scale(r.sw, r.sh, 256, 224, true), v = display_scale(r.sw, r.sh, 640, 480, true),
                    x = display_scale(r.sw, r.sh, 1024, 768, true);
        const bool good =
            std::fabs(s - r.snes) < 0.001f && std::fabs(v - r.vga) < 0.001f && std::fabs(x - r.xga) < 0.001f;
        ok += good ? 1 : 0;
        check(good, std::to_string(r.sw) + "x" + std::to_string(r.sh) + ": " + std::to_string(s) + ", " +
                        std::to_string(v) + ", " + std::to_string(x));
    }
    check(ok == 10, "Tabelle Abschnitt 22 vollständig");
    check(display_scale(1920, 1080, 256, 224, true, false) == 4.0f, "ohne Aufrunden (HUD im Bild): 1080p Faktor 4");
    check(display_scale(1920, 1080, 256, 224, true, true, 3.0f) == 3.0f, "Obergrenze max_scale");
    const Rect r = display_rect(1920, 1080, 256, 224, 5.0f);
    check(r.x == 320 && r.y == -20 && r.w == 1280 && r.h == 1120,
          "Faktor 5 bei 1080p: oben und unten je 20 Zeilen weg");
}

EVERMORE_TEST(display_mouse_back) {
    const Rect r = display_rect(1920, 1080, 256, 224, 4.0f);
    int vx = -1, vy = -1;
    check(to_virtual(r, 256, 224, r.x, r.y, vx, vy) && vx == 0 && vy == 0, "linke obere Ecke ist (0,0)");
    check(to_virtual(r, 256, 224, r.x + 4 * 100 + 3, r.y + 4 * 50 + 1, vx, vy) && vx == 100 && vy == 50,
          "Bildschirmpunkt zurück auf dieselbe Stelle");
    check(!to_virtual(r, 256, 224, r.x - 1, r.y, vx, vy), "Rand liegt außerhalb");
}

EVERMORE_TEST(display_choose_screen_mode) {
    const std::vector<ScreenMode> modes = {{1280, 720, 60}, {1920, 1080, 60}, {1920, 1080, 144}, {2560, 1440, 60}};
    check(choose_screen_mode(modes, 1920, 1080) == 2, "gleiche Größe, höchste Bildwiederholrate");
    check(choose_screen_mode(modes, 1900, 1000) == 2, "nächste Größe");
    check(choose_screen_mode({}, 640, 480) == -1, "keine Modi");
}

namespace {

Image test_frame() {
    Image f(256, 224);
    for (int y = 0; y < 224; ++y)
        for (int x = 0; x < 256; ++x)
            f.at(x, y) = 0xFF000000u | static_cast<std::uint32_t>(x) << 16 | static_cast<std::uint32_t>(y) << 8 |
                         static_cast<std::uint32_t>((x ^ y) & 255);
    return f;
}

int max_channel_diff(std::uint32_t a, std::uint32_t b) {
    int m = 0;
    for (int s = 0; s <= 16; s += 8)
        m = std::max(m, std::abs(static_cast<int>((a >> s) & 255) - static_cast<int>((b >> s) & 255)));
    return m;
}

// Zeit je Bild in 1920x1080, nur Zeichnen und mit Auslesen (das Spiel liest nie aus).
void measure(Presenter& p, const Image& frame, const char* name) {
    Image got;
    const Rect big = display_rect(1920, 1080, 256, 224, 4.0f);
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    const int frames = 30;
    double ms[2] = {};
    for (int with_read = 0; with_read < 2; ++with_read) {
        QueryPerformanceCounter(&t0);
        for (int i = 0; i < frames; ++i) {
            p.draw(frame, 1920, 1080, big, BorderMode::Blur);
            if (with_read) p.read_back(got);
        }
        QueryPerformanceCounter(&t1);
        ms[with_read] =
            1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(f.QuadPart) / frames;
    }
    std::printf("     %s: %.2f ms je Bild 1920x1080, %.2f ms mit Auslesen (%s)\n", name, ms[0], ms[1],
                p.describe().c_str());
}

// Zeichnet das Testbild offscreen mit der Ausgabe aus der Fabrik und vergleicht mit der Software-Referenz
// (display.h compose).
// required: GDI gibt es überall, fehlt es, ist das ein Fehler; Direct3D 9 darf fehlen (Sitzung ohne Grafikgerät,
// Runner), dann wird der Fall übersprungen.
void presenter_case(const char* renderer, const char* name, bool required) {
    std::unique_ptr<Presenter> p;
    try {
        p = make_presenter(renderer, nullptr);
    } catch (const std::exception& e) {
        const std::string why = std::string(name) + " nicht verfügbar (" + e.what() + ")";
        if (required) return check(false, why);
        return skip(why);
    }
    const std::string n = name;
    const Image frame = test_frame();
    const int tw = 1280, th = 720;  // Faktor 3, Ränder auf allen Seiten
    const Rect r = display_rect(tw, th, 256, 224, display_scale(tw, th, 256, 224, true, false));
    Image got;
    check(p->draw(frame, tw, th, r, BorderMode::Black) && p->read_back(got), n + ": gezeichnet und ausgelesen");
    const Image want = compose(frame, tw, th, r, BorderMode::Black);
    int bad = 0;
    for (std::size_t i = 0; i < want.pixels.size() && got.pixels.size() == want.pixels.size(); ++i)
        bad += got.pixels[i] != want.pixels[i] ? 1 : 0;
    check(got.width == tw && got.height == th && bad == 0,
          n + ": Bild und schwarze Ränder pixelgleich zur Software-Referenz (" + std::to_string(bad) + " anders)");
    check(r.x == 256 && r.y == 24 && got.at(r.x, r.y) == frame.at(0, 0) && got.at(r.x - 1, r.y) == 0xFF000000u,
          n + ": Bildkante genau bei (256,24)");
    // Unscharfe Ränder: bilinear gestreckt und abgedunkelt; gegen die Referenz höchstens 2 Stufen Rundung.
    check(p->draw(frame, tw, th, r, BorderMode::Blur) && p->read_back(got), n + ": Ränder unscharf gezeichnet");
    const Image blur = compose(frame, tw, th, r, BorderMode::Blur);
    int worst = 0;
    for (int y = 0; y < th; y += 7)
        for (int x = 0; x < tw; x += 5)
            if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h)
                worst = std::max(worst, max_channel_diff(got.at(x, y), blur.at(x, y)));
    check(worst <= 2, n + ": unscharfer Rand wie die Referenz (größte Abweichung " + std::to_string(worst) + ")");
    check(got.at(10, 360) != 0xFF000000u && max_channel_diff(got.at(10, 360), 0xFF000000u) < 128,
          n + ": Rand getönt und dunkler als der Inhalt");
    measure(*p, frame, name);
}

// Die einfache Fassung von compose (je Pixel gerechnet): Vorlage für die schnelle mit Tabellen in display.cpp.
// Ohne Overlay; die Rechnung ist Zeile für Zeile die der Shader-Fassung.
// NOLINTNEXTLINE(readability-function-size): dieselben Parameter wie compose, damit der Vergleich eins zu eins ist
Image compose_naive(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border,
                    const Image* overlay) {
    Image out(target_w, target_h, 0xFF000000u);
    const Image src = border_source(frame);
    for (int y = 0; y < target_h; ++y) {
        for (int x = 0; x < target_w; ++x) {
            const int dx = x - r.x, dy = y - r.y;
            if (dx >= 0 && dy >= 0 && dx < r.w && dy < r.h) {
                out.at(x, y) = frame.at(dx * frame.width / r.w, dy * frame.height / r.h);
                continue;
            }
            if (border == BorderMode::Black) continue;
            // Bilinear wie der Sampler (Texelmitten bei +0,5), Rand geklemmt.
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(target_w) * kBorderW - 0.5f;
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(target_h) * kBorderH - 0.5f;
            const int u0 = static_cast<int>(std::floor(u)), v0 = static_cast<int>(std::floor(v));
            const float fu = u - static_cast<float>(u0), fv = v - static_cast<float>(v0);
            auto texel = [&](int tx, int ty, int shift) {
                tx = std::clamp(tx, 0, kBorderW - 1);
                ty = std::clamp(ty, 0, kBorderH - 1);
                return static_cast<float>((src.at(tx, ty) >> shift) & 255);
            };
            std::uint32_t p = 0xFF000000u;
            for (int shift = 0; shift <= 16; shift += 8) {
                const float c = (texel(u0, v0, shift) * (1 - fu) + texel(u0 + 1, v0, shift) * fu) * (1 - fv) +
                                (texel(u0, v0 + 1, shift) * (1 - fu) + texel(u0 + 1, v0 + 1, shift) * fu) * fv;
                p |= static_cast<std::uint32_t>(std::clamp(c * kBorderDim + 0.5f, 0.0f, 255.0f)) << shift;
            }
            out.at(x, y) = p;
        }
    }
    if (overlay && overlay->width == target_w && overlay->height == target_h) (void)overlay;
    return out;
}

}  // namespace

EVERMORE_TEST(display_compose_matches_the_naive_version) {
    const Image frame = test_frame();
    struct Case {
        int w, h, scale;
        BorderMode border;
    };
    for (const Case c : {Case{1280, 720, 3, BorderMode::Blur}, Case{1920, 1080, 4, BorderMode::Blur},
                         Case{1000, 700, 2, BorderMode::Blur}, Case{600, 400, 1, BorderMode::Black}}) {
        const Rect r = display_rect(c.w, c.h, 256, 224, static_cast<float>(c.scale));
        const Image fast = compose(frame, c.w, c.h, r, c.border);
        const Image naive = compose_naive(frame, c.w, c.h, r, c.border, nullptr);
        check(fast.pixels == naive.pixels,
              "compose wie die einfache Fassung bei " + std::to_string(c.w) + "x" + std::to_string(c.h));
    }
    // Bild über den Rand hinaus (Zuschnitt): negative Ecke und Größe über das Ziel.
    const Rect crop = {-40, -20, 600, 500};
    check(compose(frame, 520, 450, crop, BorderMode::Blur).pixels ==
              compose_naive(frame, 520, 450, crop, BorderMode::Blur, nullptr).pixels,
          "compose wie die einfache Fassung bei zugeschnittenem Bild");
}

EVERMORE_TEST(display_gdi_readback) {
    presenter_case("gdi", "GDI", true);
}
EVERMORE_TEST(display_d3d9_readback) {
    presenter_case("d3d9", "Direct3D 9", false);
}

EVERMORE_TEST(display_presenter_factory) {
    check(known_presenter("auto") && known_presenter("d3d9") && known_presenter("gdi") && !known_presenter("vulkan"),
          "Namen der Fabrik");
    bool threw = false;
    try {
        make_presenter("vulkan", nullptr);
    } catch (const std::exception&) {
        threw = true;
    }
    check(threw, "unbekannte Ausgabe wirft");
    try {
        const auto p = make_presenter("auto", nullptr);  // Direct3D 9, sonst GDI
        check(!p->name().empty() && !p->lost(), "auto mit Rückfall: " + p->name());
    } catch (const std::exception& e) {
        check(false, std::string("auto ohne Ausgabe: ") + e.what());
    }
}

EVERMORE_TEST(window_present_offscreen) {
    WindowOptions o;
    o.visible = false;
    o.client_w = 1280;
    o.client_h = 720;
    o.border = BorderMode::Black;
    Window w(o);
    const Image frame = test_frame();
    w.present(frame);
    Image got;
    check(w.read_back(got), "Fensterbild ausgelesen (" + w.renderer() + ")");
    const Rect r = w.image_rect();
    check(r == Rect{256, 24, 768, 672}, "Bildrechteck 768x672 bei (256,24), Faktor 3");
    check(got.width == 1280 && got.height == 720 && got.at(256 + 3 * 10, 24 + 3 * 20) == frame.at(10, 20) &&
              got.at(255, 100) == 0xFF000000u,
          "Pixelprobe im Bild und schwarzer Rand");
    check(!IsWindowVisible(w.hwnd()), "Testfenster bleibt unsichtbar");
}

EVERMORE_TEST(window_modes_and_alt_enter) {
    check(alt_enter_toggles(VK_RETURN, 1 << 29, false), "Alt+Enter schaltet");
    check(!alt_enter_toggles(VK_RETURN, (1 << 29) | (1 << 30), false), "gehalten: nicht nochmal");
    check(!alt_enter_toggles(VK_RETURN, 0, false), "Enter ohne Alt schaltet nicht");
    check(!alt_enter_toggles(VK_RETURN, 1 << 29, true), "Hintergrundmodus: wirkungslos");

    const bool before = background_mode();
    set_background_mode(true);
    {
        // Ohne Test-Schalter bleibt im Hintergrundmodus alles im Fenster.
        WindowOptions o;
        o.visible = false;
        o.client_w = 512;
        o.client_h = 448;
        Window w(o);
        SendMessageW(w.hwnd(), WM_SYSKEYDOWN, VK_RETURN, 1 << 29);
        check(w.mode() == DisplayMode::Window && w.toggles() == 0, "Hintergrundmodus: Alt+Enter wirkungslos");
    }
    {
        WindowOptions o;
        o.visible = false;
        o.client_w = 512;
        o.client_h = 448;
        o.test_modes = true;
        Window w(o);
        SendMessageW(w.hwnd(), WM_SYSKEYDOWN, VK_RETURN, 1 << 29);
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(w.hwnd(), MONITOR_DEFAULTTONEAREST), &mi);
        RECT wr = {};
        GetWindowRect(w.hwnd(), &wr);
        const LONG_PTR style = GetWindowLongPtrW(w.hwnd(), GWL_STYLE);
        check(w.mode() == DisplayMode::Borderless && w.toggles() == 1, "Alt+Enter: randlos");
        check((style & WS_POPUP) && !(style & WS_CAPTION), "randlos: WS_POPUP ohne Titelleiste");
        check(EqualRect(&wr, &mi.rcMonitor) != FALSE, "randlos: Lage gleich rcMonitor");
        SendMessageW(w.hwnd(), WM_SYSKEYDOWN, VK_RETURN, (1 << 29) | (1 << 30));
        check(w.mode() == DisplayMode::Borderless && w.toggles() == 1, "gehalten: kein zweites Umschalten");
        check(SendMessageW(w.hwnd(), WM_SYSCHAR, VK_RETURN, 1 << 29) == 0, "WM_SYSCHAR mit Enter verschluckt");
        check(!w.key_down(VK_RETURN), "Enter von Alt+Enter ist keine Taste");
        SendMessageW(w.hwnd(), WM_SYSKEYDOWN, VK_RETURN, 1 << 29);
        RECT cr = {};
        GetClientRect(w.hwnd(), &cr);
        check(w.mode() == DisplayMode::Window && (GetWindowLongPtrW(w.hwnd(), GWL_STYLE) & WS_CAPTION) &&
                  cr.right == 512 && cr.bottom == 448,
              "zurück ins Fenster mit alter Zeichenfläche 512x448, ist " + std::to_string(cr.right) + "x" +
                  std::to_string(cr.bottom));
        w.set_mode(DisplayMode::Exclusive);
        check(w.mode() == DisplayMode::Borderless, "exklusiv im Test nur randlos durchgespielt");
        check(!IsWindowVisible(w.hwnd()), "Testfenster bleibt unsichtbar");
        // Eingaben: Enter allein ist eine Taste, Fokusverlust löscht alle Tasten (auch Alt).
        SendMessageW(w.hwnd(), WM_KEYDOWN, VK_RETURN, 0);
        SendMessageW(w.hwnd(), WM_SYSKEYDOWN, VK_MENU, 1 << 29);
        check(w.key_down(VK_RETURN) && w.key_down(VK_MENU), "Enter allein und Alt sind Tasten");
        SendMessageW(w.hwnd(), WM_KILLFOCUS, 0, 0);
        check(!w.key_down(VK_RETURN) && !w.key_down(VK_MENU), "Fokusverlust löscht alle Tasten");
    }
    set_background_mode(before);
}

EVERMORE_TEST(window_wide_width_and_wide_picture_fill_the_width) {
    // Breitbild (#3726): Breite in SNES-Pixeln = Zeichenfläche durch den Faktor der Fläche 256x224.
    for (const auto& [cw, ch, want] :
         {std::tuple{1280, 720, 426}, {1920, 1080, 480}, {768, 672, 256}, {2560, 1440, 426}}) {
        WindowOptions o;
        o.visible = false;
        o.client_w = cw;
        o.client_h = ch;
        Window w(o);
        check(w.wide_width() == want, std::to_string(cw) + "x" + std::to_string(ch) + ": Breite " +
                                          std::to_string(w.wide_width()) + ", erwartet " + std::to_string(want));
        w.present(Image(w.wide_width(), kSnesHeight, 0xFF808080u));
        const Rect r = w.image_rect();
        check(r.w <= cw && r.w > cw - 2 * (cw / w.wide_width()) && r.x >= 0,
              "das breite Bild füllt die Breite: " + std::to_string(r.w) + " von " + std::to_string(cw));
    }
}

EVERMORE_TEST(window_overlay_is_blended_over_the_scaled_picture) {
    // Menü in Fensterauflösung (#3769): Alpha 0 lässt das Bild, 255 ersetzt es, dazwischen wird gemischt; Direct3D und
    // die Software-Referenz (compose) liefern dasselbe.
    WindowOptions o;
    o.visible = false;
    o.client_w = 512;
    o.client_h = 448;
    Window w(o);
    const Image frame(kSnesWidth, kSnesHeight, 0xFF204060u);
    Image overlay(512, 448, 0x00000000u);
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 100; ++x) overlay.at(x, y) = 0xFFFF0000u;  // deckend rot
    for (int y = 100; y < 200; ++y)
        for (int x = 0; x < 100; ++x) overlay.at(x, y) = 0x80FFFFFFu;  // halb weiß
    w.present(frame, &overlay);
    Image got;
    check(w.read_back(got) && got.width == 512 && got.height == 448, "Fensterbild gelesen");
    check(got.at(10, 10) == 0xFFFF0000u, "deckend: der Punkt der Überlagerung");
    check(got.at(300, 300) == 0xFF204060u, "Alpha 0: das Bild");
    const Image want = compose(frame, 512, 448, w.image_rect(), BorderMode::Blur, &overlay);
    int differing = 0;
    for (int y = 0; y < 448; ++y)
        for (int x = 0; x < 512; ++x) {
            const std::uint32_t a = got.at(x, y), b = want.at(x, y);
            for (int shift = 0; shift <= 16; shift += 8)
                differing += std::abs(static_cast<int>((a >> shift) & 255) - static_cast<int>((b >> shift) & 255)) > 1;
        }
    check(differing == 0,
          "Direct3D und Software-Referenz höchstens um 1 je Kanal verschieden (" + std::to_string(differing) + ")");
}

// F10 ohne Alt kommt als Systemtaste (WM_SYSKEYDOWN); das Fenster behandelt sie selbst und gibt sie nicht an
// DefWindowProc (dort öffnete F10 die Menüleiste und hielte die Schleife an).
EVERMORE_TEST(window_plain_f10_stays_with_the_window) {
    WindowOptions o;
    o.visible = false;
    Window w(o);
    check(SendMessageW(w.hwnd(), WM_SYSKEYDOWN, VK_F10, 1) == 0 && w.key_down(VK_F10), "F10 is a key");
    check(SendMessageW(w.hwnd(), WM_SYSKEYUP, VK_F10, static_cast<LPARAM>(0xC0000001u)) == 0 && !w.key_down(VK_F10),
          "and is let go");
    w.post_key(VK_F10, true);
    check(w.key_down(VK_F10), "posted: down at once");
    w.post_key(VK_F10, false);
    check(!w.key_down(VK_F10) && w.pump(), "up at once, no system menu");
    SendMessageW(w.hwnd(), WM_KEYDOWN, VK_ESCAPE, 1);
    check(w.pump() && w.key_down(VK_ESCAPE), "Esc is a key, it does not close the window");
    check(is_plain_f10(VK_F10, 1) && !is_plain_f10(VK_F10, 1 << 29) && !is_plain_f10(VK_F4, 1 << 29),
          "F10 ohne Alt bleibt beim Fenster, Alt+F10 und Alt+F4 gehen an DefWindowProc");
}
