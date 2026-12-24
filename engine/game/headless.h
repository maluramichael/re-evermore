#pragma once
// Kopfloses Vorspielen für -shot-at, -shots und -goto: ein Logikbild je Durchlauf, ohne Echtzeit und ohne Bild. Die
// Tasten des Testkanals gehen an ein eigenes, nie gezeigtes Fenster: derselbe Weg wie sonst (Fensternachrichten), aber
// ohne echte Tastatur und ohne Fokus, also bei gleichen Eingaben immer derselbe Stand.
#include "re/optional.h"

#include "game/game.h"
#include "game/input.h"
#include "platform/window.h"

namespace evermore {
namespace game {

// Höchstens so viele Durchläufe je Ziel, gut 30 Minuten Spiel mit 60 Hz.
constexpr int kMaxHeadlessSteps = 120000;

class HeadlessRun {
public:
    // script: der Testkanal -keys, hier als eigene Kopie. Das Original bleibt unberührt und schickt dem sichtbaren
    // Fenster beim Weiterspielen alles bis zum erreichten Bild nach, samt der noch gehaltenen Tasten.
    HeadlessRun(Game& game, const re::optional<KeyScript>& script);
    ~HeadlessRun();  // nimmt den Testkanal wieder vom Spiel
    HeadlessRun(const HeadlessRun&) = delete;
    HeadlessRun& operator=(const HeadlessRun&) = delete;

    // Spielt, bis die Szene Bild frame erreicht hat (sofort true, wenn sie schon dort ist). false, wenn frame vor dem
    // Bild liegt, bei dem dieser Lauf beginnt (nach -load, -goto, -start: das Bild gäbe es nur von einer anderen
    // Stelle), oder wenn es in kMaxHeadlessSteps Durchläufen nicht kommt.
    bool play_to(int frame);

private:
    Game& game_;
    int first_frame_;
    re::optional<KeyScript> script_;
    Window window_;
};

}  // namespace game
}  // namespace evermore
