#pragma once
// Schaufenster (HANDBUCH.md Abschnitt 31, -showcase): derselbe Lauf wie autopilot::play, sichtbar in einer Kachel.
// Das Fenster nimmt nie den Fokus, bleibt nicht oben, kennt kein Vollbild und liest keine ini; echte Eingaben ändern
// den Lauf nicht, Esc und Schließen beenden ihn. Oben rechts stehen der Schritt des Wegs (step in der Route,
// docs/plan.md) und die Zahl der Hilfen, am Ende "fertig, Hilfen: n" für kShowcaseLinger Sekunden, dann endet der
// Lauf von selbst (mit hold erst beim Schließen). Ton nur auf
// ausdrücklichen Wunsch. Filme (Logo, Titel, Vorspann) laufen ohne Ton im Zeitraffer, damit man gleich das Spielen
// sieht; die Takte bleiben dieselben. Nach einem Klick ins Fenster (nur er holt den Fokus)
// verdoppeln + und halbieren - das Tempo, über kMaxShowcaseSpeed läuft er ungebremst ("max"). Bis 2x wird jedes
// Logikbild gezeichnet, darüber mit der Pause showcase_present_gap, damit das Zeichnen den Zeitraffer nicht bremst.
#include "platform/os.h"

#include <functional>
#include <string>
#include "re/optional.h"

#include "autopilot/autopilot.h"
#include "platform/display.h"

namespace evermore {
namespace autopilot {

constexpr int kMaxShowcaseSpeed = 128;
constexpr int kShowcaseUnlocked = 2 * kMaxShowcaseSpeed;  // die Stufe darüber: ungebremst
constexpr int kShowcaseFilmSpeed = 16;                    // Mindesttempo in Filmen: der Vorspann in rund 20 s
constexpr double kShowcaseLinger = 10;                    // Sekunden Schlussbild

struct ShowcaseOptions {
    re::optional<Rect> window;  // Außenmaß in echten Pixeln, leer: Startgröße der Engine
    int speed = 1;              // 1 = Echtzeit, bis kMaxShowcaseSpeed; kShowcaseUnlocked
    bool sound = false;         // nur mit speed 1: schneller liefe der Ton davon
    bool visible = true;        // false: Fenster bleibt versteckt (Tests)
    bool hold = false;          // am Ende offen bis Esc oder Schließen
    double linger = kShowcaseLinger;
    double quit_after = -1;  // nach so vielen Sekunden abbrechen, < 0: ohne Grenze
    // Prüfnaht: das Fenster, nachdem es steht.
    std::function<void(HWND)> opened;
};

// Sekunden je Logikbild; film: es läuft gerade eine Filmszene (game::Flow::film_running).
double showcase_frame_seconds(int logic_hz, const ShowcaseOptions& watch, bool film);
// Pause ab dem Ende des Zeichnens bis zum nächsten Bild: doppelt so lang, wie das letzte gekostet hat, mindestens
// 7 ms, höchstens 0,25 s (HANDBUCH.md Abschnitt 31). Ab Beginn gemessen wäre sie bei teuren Bildern schon um.
double showcase_present_gap(double draw_seconds);
// Tempo nach + (direction > 0) bzw. -: verdoppelt oder halbiert, 1 bis kMaxShowcaseSpeed und darüber ungebremst.
int showcase_speed_step(int speed, int direction);
// "4x" bzw. "max".
std::string speed_caption(int speed);
// Ob das Schlussbild since Sekunden nach dem Ende noch steht. Versteckt kann niemand schließen: hold zählt dort nicht.
bool lingering(const ShowcaseOptions& watch, double since);
// Die Einblendung oben rechts ins Bild.
void draw_caption(Image& img, const std::string& caption);
// Das gezeigte Bild: Spielbild mit der Einblendung oben rechts.
Image showcase_picture(const game::Game& game, const std::string& caption);
// Einblendung während des Laufs und an seinem Ende (result nennt, ob er ankam).
std::string step_caption(int step, int helps);
std::string end_caption(const Result& result);

// options.picture und options.log wie bei play; options.shown, options.finished und options.sound_device setzt der
// Lauf selbst.
Result showcase(const game::GameData& data, Options options, const ShowcaseOptions& watch);

}  // namespace autopilot
}  // namespace evermore
